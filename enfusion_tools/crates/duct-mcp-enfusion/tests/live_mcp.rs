#![cfg(windows)]

#[path = "live_mcp/ops.rs"]
mod ops;
#[path = "live_mcp/windows.rs"]
mod platform;
#[path = "live_mcp/workbench.rs"]
mod workbench;

use std::{
    collections::HashSet,
    env, fs,
    io::{self, BufRead, BufReader, Write},
    os::windows::{
        ffi::OsStringExt,
        io::{AsRawHandle, FromRawHandle, OwnedHandle},
        process::CommandExt,
    },
    path::{Path, PathBuf},
    process::{Child, Command, Stdio},
    sync::mpsc::{self, Receiver, RecvTimeoutError},
    thread,
    time::{Duration, Instant, SystemTime, UNIX_EPOCH},
};

use serde_json::{Value, json};
use windows_sys::Win32::{
    Foundation::{WAIT_OBJECT_0, WAIT_TIMEOUT},
    System::{
        Pipes::GetNamedPipeServerProcessId,
        Threading::{
            CREATE_NO_WINDOW, OpenProcess, PROCESS_QUERY_LIMITED_INFORMATION, PROCESS_SYNCHRONIZE,
            PROCESS_TERMINATE, QueryFullProcessImageNameW, TerminateProcess, WaitForSingleObject,
        },
    },
};

type Result<T = ()> = std::result::Result<T, Box<dyn std::error::Error>>;
const PROXY: &str = env!("CARGO_BIN_EXE_duct-tale-enfusion-mcp-proxy");
const HOST: &str = env!("CARGO_BIN_EXE_duct-tale-enfusion-host");
const INSTALLATION: &str = "installation";
const HOST_STATUS: &str = "host";
const LIMIT: Duration = Duration::from_secs(12);
const CLOSE: Duration = Duration::from_millis(300);

struct Agent {
    process: Child,
    stdout: Receiver<io::Result<String>>,
}

impl Agent {
    fn proxy(pipe: &str) -> Result<Self> {
        Self::spawn(Command::new(PROXY).args(["--pipe", pipe]))
    }

    fn spawn(command: &mut Command) -> Result<Self> {
        // Test agents must not report the session of the agent running the suite.
        let mut process = command
            .env_remove("CLAUDE_CODE_HOST_SESSION_ID")
            .env_remove("CLAUDE_CODE_SESSION_ID")
            .creation_flags(CREATE_NO_WINDOW)
            .stdin(Stdio::piped())
            .stdout(Stdio::piped())
            .stderr(Stdio::piped())
            .spawn()?;
        let output = process.stdout.take().unwrap();
        let (tx, stdout) = mpsc::channel();
        thread::spawn(move || {
            for line in BufReader::new(output).lines() {
                if tx.send(line).is_err() {
                    break;
                }
            }
        });
        Ok(Self { process, stdout })
    }

    fn send(&mut self, message: Value) -> Result {
        writeln!(self.process.stdin.as_mut().unwrap(), "{message}")?;
        Ok(())
    }

    fn reply(&self) -> Result<Value> {
        Ok(serde_json::from_str(&self.stdout.recv_timeout(LIMIT)??)?)
    }

    fn initialize(&mut self, start: Instant) -> Result<Duration> {
        self.send(json!({"jsonrpc":"2.0","id":"open","method":"initialize","params":{
            "protocolVersion":"2025-11-25","capabilities":{},"clientInfo":{"name":format!("live-mcp-{}", self.process.id()),"version":"1"}}}))?;
        let reply = self.reply()?;
        let elapsed = start.elapsed();
        assert_eq!(reply["id"], "open", "{reply}");
        assert_eq!(reply["result"]["protocolVersion"], "2025-11-25", "{reply}");
        assert_eq!(
            reply["result"]["serverInfo"]["name"],
            "duct-tale-enfusion-host"
        );
        self.send(json!({"jsonrpc":"2.0","method":"notifications/initialized"}))?;
        Ok(elapsed)
    }

    fn list(&mut self) -> Result<Value> {
        self.send(json!({"jsonrpc":"2.0","id":2,"method":"tools/list"}))?;
        let mut reply = self.reply()?;
        assert_eq!(reply["id"], 2, "{reply}");
        let list = reply["result"].take();
        let tools = list["tools"].as_array().ok_or("missing tool list")?;
        assert_eq!(tools.len(), 7);
        for name in [
            "status",
            "workbench",
            "game",
            "addons",
            "logs",
            "search",
            "camera",
        ] {
            let tool = tools.iter().find(|tool| tool["name"] == name).ok_or(name)?;
            assert_eq!(tool.as_object().unwrap().len(), 3, "{tool}");
            let schema = &tool["inputSchema"];
            assert_eq!(schema.as_object().unwrap().len(), 4);
            assert_eq!(schema["type"], "object");
            assert_eq!(schema["additionalProperties"], false);
            if matches!(name, "workbench" | "camera") {
                assert_eq!(schema["required"], json!(["gproj"]));
                assert_eq!(schema["properties"]["gproj"]["type"], "string");
            } else {
                assert_eq!(schema["required"], json!([]));
            }
        }
        Ok(list)
    }

    fn invalid(&mut self, tool: &str, args: Value) -> Result<String> {
        self.send(json!({"jsonrpc":"2.0","id":"invalid","method":"tools/call","params":{"name":tool,"arguments":args}}))?;
        let reply = self.reply()?;
        assert_eq!(reply["id"], "invalid");
        assert_eq!(reply["error"]["code"], -32602, "{reply}");
        assert!(reply.get("result").is_none());
        Ok(reply["error"]["message"]
            .as_str()
            .ok_or("missing parser message")?
            .into())
    }

    fn request(&mut self, id: Value, operation: &str) -> Result {
        self.send(
            json!({"jsonrpc":"2.0","id":id,"method":"tools/call","params":{
            "name":"status","arguments":{(operation):{}}}}),
        )
    }

    fn status(&mut self, operation: &str) -> Result<Value> {
        self.call("status", json!({(operation):{}}), LIMIT)
    }

    fn call(&mut self, tool: &str, args: Value, timeout: Duration) -> Result<Value> {
        let (value, failed) = self.call_report(tool, args, timeout)?;
        assert_eq!(
            failed,
            value["state"] == "refused"
                || value["result"]["state"] == "unresolved"
                || value.get("workbench_crash").is_some(),
            "{value}"
        );
        Ok(value)
    }

    fn call_report(&mut self, tool: &str, args: Value, timeout: Duration) -> Result<(Value, bool)> {
        self.send(json!({"jsonrpc":"2.0","id":tool,"method":"tools/call","params":{"name":tool,"arguments":args}}))?;
        let (id, value, failed) = self.tool_reply(timeout)?;
        assert_eq!(id, tool);
        Ok((value, failed))
    }

    fn tool_reply(&self, timeout: Duration) -> Result<(Value, Value, bool)> {
        let reply: Value = serde_json::from_str(&self.stdout.recv_timeout(timeout)??)?;
        let result = &reply["result"];
        let value = &result["structuredContent"];
        assert!(value.is_object(), "{reply}");
        let content = result["content"].as_array().unwrap();
        assert_eq!(content.len(), 1);
        assert_eq!(content[0]["type"], "text");
        assert_eq!(
            serde_json::from_str::<Value>(content[0]["text"].as_str().unwrap())?,
            *value
        );
        Ok((
            reply["id"].clone(),
            value.clone(),
            result["isError"].as_bool().ok_or("missing isError")?,
        ))
    }

    fn close(&mut self) -> Result<Duration> {
        let start = Instant::now();
        self.process.stdin.take();
        assert!(Process::exited(&self.process, CLOSE)?);
        assert_eq!(self.process.wait()?.code(), Some(0));
        assert!(matches!(
            self.stdout
                .recv_timeout(CLOSE.saturating_sub(start.elapsed())),
            Err(RecvTimeoutError::Disconnected)
        ));
        let elapsed = start.elapsed();
        assert!(elapsed < CLOSE, "stdio close took {elapsed:?}");
        Ok(elapsed)
    }
}

impl Drop for Agent {
    fn drop(&mut self) {
        self.process.stdin.take();
        if self.process.try_wait().is_ok_and(|exit| exit.is_none()) {
            let _ = self.process.kill();
            let _ = self.process.wait();
        }
    }
}

struct Process {
    pid: u32,
    handle: OwnedHandle,
}

impl Process {
    fn log(pipe: &str) -> Result<Vec<Value>> {
        let prefix = format!("pipe-{pipe}.");
        let mut paths = Vec::new();
        for entry in fs::read_dir(duct_ops_enfusion::state::directory()?.join("logs"))? {
            let entry = entry?;
            if entry.file_name().to_string_lossy().starts_with(&prefix) {
                paths.push(entry.path());
            }
        }
        paths.sort();
        let mut events = Vec::new();
        for path in paths {
            for line in fs::read_to_string(path)?.lines() {
                let mut record: Value = serde_json::from_str(line)?;
                let mut fields = record["fields"].take();
                assert_eq!(
                    record,
                    json!({"timestamp": record["timestamp"], "level":"INFO", "fields":null})
                );
                if fields["message"] == "tool call" {
                    let duration = fields.as_object_mut().unwrap().remove("duration_ms");
                    assert!(
                        duration
                            .and_then(|ms| ms.as_f64())
                            .is_some_and(|ms| ms >= 0.0)
                    );
                }
                events.push(fields);
            }
        }
        Ok(events)
    }

    fn on_pipe(name: &str, image: &Path) -> Result<Self> {
        let pipe = fs::OpenOptions::new()
            .read(true)
            .write(true)
            .open(format!(r"\\.\pipe\{name}"))?;
        let mut pid = 0;
        // SAFETY: the live client handle pins this pipe instance and pid is writable.
        if unsafe { GetNamedPipeServerProcessId(pipe.as_raw_handle(), &mut pid) } == 0 {
            return Err(io::Error::last_os_error().into());
        }
        Self::owned(pid, image)
    }

    fn host(pipe: &str) -> Result<Self> {
        Self::on_pipe(pipe, Path::new(HOST))
    }

    fn owned(pid: u32, image: &Path) -> Result<Self> {
        // SAFETY: pid came from our unique pipe or our wrapper. The image is checked before any stop.
        let raw = unsafe {
            OpenProcess(
                PROCESS_SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE,
                0,
                pid,
            )
        };
        if raw.is_null() {
            return Err(io::Error::last_os_error().into());
        }
        let handle = unsafe { OwnedHandle::from_raw_handle(raw) };
        let mut path = vec![0u16; 32768];
        let mut len = path.len() as u32;
        // SAFETY: handle is live and len describes the writable UTF-16 buffer.
        if unsafe { QueryFullProcessImageNameW(raw, 0, path.as_mut_ptr(), &mut len) } == 0 {
            return Err(io::Error::last_os_error().into());
        }
        let actual = PathBuf::from(std::ffi::OsString::from_wide(&path[..len as usize]));
        assert_eq!(actual.canonicalize()?, image.canonicalize()?);
        Ok(Self { pid, handle })
    }

    fn exited(handle: &impl AsRawHandle, within: Duration) -> io::Result<bool> {
        // SAFETY: the borrowed process handle stays open for the wait.
        match unsafe { WaitForSingleObject(handle.as_raw_handle(), within.as_millis() as u32) } {
            WAIT_OBJECT_0 => Ok(true),
            WAIT_TIMEOUT => Ok(false),
            _ => Err(io::Error::last_os_error()),
        }
    }

    fn kill(&self) -> Result {
        // SAFETY: this retained handle identifies the verified process even if a PID is later reused.
        if unsafe { TerminateProcess(self.handle.as_raw_handle(), 1) } == 0 {
            return Err(io::Error::last_os_error().into());
        }
        assert!(Self::exited(&self.handle, LIMIT)?);
        Ok(())
    }
}

fn enabled() -> bool {
    env::var("DUCT_TALE_RUN_LIVE_WORKBENCH").is_ok_and(|gate| gate == "1")
}

/// Removes the log files of the hosts a test started on one pipe.
struct HostLog(String);

impl Drop for HostLog {
    fn drop(&mut self) {
        let Ok(directory) = duct_ops_enfusion::state::directory() else {
            return;
        };
        let Ok(entries) = fs::read_dir(directory.join("logs")) else {
            return;
        };
        for entry in entries.flatten() {
            if entry.file_name().to_string_lossy().starts_with(&self.0) {
                let _ = fs::remove_file(entry.path());
            }
        }
    }
}

fn pipe(label: &str) -> (String, HostLog) {
    let name = format!(
        "duct-mcp-{}-{label}-{}",
        std::process::id(),
        SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .unwrap()
            .as_nanos()
    );
    let log = HostLog(format!("pipe-{name}."));
    (name, log)
}

fn ops_cli(args: &[&str]) -> Result<Value> {
    let cli = Command::new("cargo")
        .current_dir(env!("CARGO_MANIFEST_DIR"))
        .args([
            "run",
            "--quiet",
            "--locked",
            "-p",
            "duct-ops-enfusion",
            "--features",
            "cli",
            "--bin",
            "duct-ops",
            "--",
        ])
        .args(args)
        .output()?;
    let expected: Value = serde_json::from_slice(&cli.stdout)
        .map_err(|e| format!("duct-ops: {e}: {}", String::from_utf8_lossy(&cli.stderr)))?;
    assert_eq!(
        cli.status.code(),
        Some(i32::from(expected["state"] == "refused"))
    );
    Ok(expected)
}

#[test]
#[ignore = "starts private MCP processes with DUCT_TALE_RUN_LIVE_WORKBENCH=1"]
fn sharing_shutdown_and_cold_start() -> Result {
    if !enabled() {
        return Ok(());
    }
    let expected = ops_cli(&["status", "installation"])?;
    let (pipe, _log) = pipe("share");
    let start = Instant::now();
    let mut first = Agent::proxy(&pipe)?;
    let cold = first.initialize(start)?;
    assert!(
        cold < Duration::from_secs(10),
        "cold initialize took {cold:?}"
    );
    let host = Process::host(&pipe)?;
    let mut second = Agent::proxy(&pipe)?;
    second.initialize(Instant::now())?;
    for agent in [&mut first, &mut second] {
        agent.list()?;
        assert_eq!(agent.status(INSTALLATION)?, expected);
    }
    let mut expected_host = ops_cli(&["status", "host"])?;
    let mut actual_host = first.status(HOST_STATUS)?;
    for report in [&mut expected_host, &mut actual_host] {
        if report["state"] == "observed" {
            let observed_at = report.as_object_mut().unwrap().remove("observed_at");
            assert!(observed_at.is_some_and(|value| value.is_string()));
            // The endpoints of a Workbench nobody here started come from the observer's registry.
            // The host runs outside the agent application's container and reads another view of it.
            for instance in report["workbench"]["instances"].as_array_mut().unwrap() {
                if instance["origin"] == "external" {
                    instance.as_object_mut().unwrap().remove("endpoint");
                }
            }
        }
    }
    assert_eq!(actual_host, expected_host);
    first.send(
        json!({"jsonrpc":"2.0","id":4,"method":"tools/call","params":{
        "name":"status","arguments":{(INSTALLATION):{"private":"must stay out of the log"}}}}),
    )?;
    let invalid = first.reply()?;
    assert_eq!(invalid["id"], 4);
    assert_eq!(invalid["error"]["code"], -32602);
    assert!(
        Command::new(HOST)
            .args(["--pipe", &pipe])
            .status()?
            .success()
    );
    let census = Command::new("powershell.exe").args(["-NoProfile", "-NonInteractive", "-Command",
        &format!("$ErrorActionPreference='Stop'; (Get-CimInstance Win32_Process -Filter \"Name = 'duct-tale-enfusion-host.exe'\" | Where-Object {{ $_.CommandLine.Contains('{pipe}') }}).ProcessId")]).output()?;
    assert!(
        census.status.success(),
        "{}",
        String::from_utf8_lossy(&census.stderr)
    );
    assert_eq!(
        String::from_utf8(census.stdout)?.trim(),
        host.pid.to_string()
    );
    let close = first.close()?;
    assert_eq!(second.status(INSTALLATION)?, expected);
    assert_eq!(Process::host(&pipe)?.pid, host.pid);
    let last = second.close()?;
    assert!(Process::exited(&host.handle, LIMIT)?);
    let mut events = Process::log(&pipe)?.into_iter();
    assert_eq!(events.next(), Some(json!({"message":"host started"})));
    assert_eq!(events.next_back(), Some(json!({"message":"host exited"})));
    let mut calls: Vec<_> = events.collect();
    for agent in [&first, &second] {
        let client = format!("live-mcp-{}", agent.process.id());
        let session: Vec<_> = calls
            .extract_if(.., |event| event["client"] == client)
            .collect();
        let id = session
            .first()
            .map_or(Value::Null, |event| event["session"].clone());
        assert!(id.is_string(), "{session:?}");
        assert_eq!(
            session,
            [
                json!({"message":"session opened","session":id,"client":client,"version":"1"}),
                json!({"message":"session closed","session":id,"client":client,"version":"1"}),
            ]
        );
    }
    let installation = json!({"message":"tool call","tool":"status","operation":INSTALLATION,"state":expected["state"]});
    assert_eq!(
        calls,
        [
            installation.clone(),
            installation.clone(),
            json!({"message":"tool call","tool":"status","operation":HOST_STATUS,"state":expected_host["state"]}),
            json!({"message":"tool call","tool":"status","operation":INSTALLATION,"state":"error"}),
            installation,
        ]
    );
    println!(
        "host {} initialized in {cold:?}, first EOF+exit {close:?}, last EOF+exit {last:?}\n\
         Installation JSON matched the CLI. Host JSON matched apart from observed_at. Both sessions matched the private log.",
        host.pid
    );
    Ok(())
}

#[test]
#[ignore = "replaces a private MCP host with DUCT_TALE_RUN_LIVE_WORKBENCH=1"]
fn restart() -> Result {
    if !enabled() {
        return Ok(());
    }
    let (pipe, _log) = pipe("restart");
    let mut agent = Agent::proxy(&pipe)?;
    agent.initialize(Instant::now())?;
    let host = Process::host(&pipe)?;
    let expected = agent.status(INSTALLATION)?;
    host.kill()?;
    assert_eq!(agent.status(INSTALLATION)?, expected);
    let replacement = Process::host(&pipe)?;
    assert_ne!(replacement.pid, host.pid);
    println!(
        "proxy {}: host {} -> {}",
        agent.process.id(),
        host.pid,
        replacement.pid
    );
    let mut arriving = Agent::proxy(&pipe)?;
    agent.close()?;
    arriving.initialize(Instant::now())?;
    assert_eq!(arriving.status(INSTALLATION)?, expected);
    let final_host = Process::host(&pipe)?;
    arriving.close()?;
    assert!(Process::exited(&replacement.handle, LIMIT)?);
    assert!(Process::exited(&final_host.handle, LIMIT)?);
    Ok(())
}

#[test]
#[ignore = "holds two real tool replies at the pipe with DUCT_TALE_RUN_LIVE_WORKBENCH=1"]
fn lost_in_flight_replies() -> Result {
    if !enabled() {
        return Ok(());
    }
    use tokio::{
        io::{AsyncBufRead, AsyncBufReadExt, AsyncWrite, AsyncWriteExt, BufReader},
        net::windows::named_pipe::{ClientOptions, ServerOptions},
    };
    async fn relay_line(
        from: &mut (impl AsyncBufRead + Unpin),
        to: &mut (impl AsyncWrite + Unpin),
    ) -> io::Result<String> {
        let mut frame = String::new();
        if from.read_line(&mut frame).await? == 0 {
            return Err(io::ErrorKind::UnexpectedEof.into());
        }
        to.write_all(frame.as_bytes()).await?;
        Ok(frame)
    }
    let (backend, _backend_log) = pipe("upstream");
    let (front, _front_log) = pipe("held-replies");
    let mut starter = Agent::proxy(&backend)?;
    starter.initialize(Instant::now())?;
    let host = Process::host(&backend)?;
    let expected = starter.status(INSTALLATION)?;
    let (listen, listening) = mpsc::channel();
    let (hold, held) = mpsc::channel();
    let (release, released) = mpsc::channel();
    let endpoint = format!(r"\\.\pipe\{front}");
    let target = format!(r"\\.\pipe\{backend}");
    let bridge = thread::spawn(move || -> io::Result<()> {
        tokio::runtime::Builder::new_current_thread()
            .enable_all()
            .build()?
            .block_on(async {
                let front = ServerOptions::new()
                    .first_pipe_instance(true)
                    .create(&endpoint)?;
                listen.send(()).unwrap();
                front.connect().await?;
                let mut client = BufReader::new(front);
                let mut upstream = BufReader::new(ClientOptions::new().open(&target)?);
                let mut frame = String::new();
                let mut opening = Vec::new();
                // Forward the real handshake, then both real calls. Hold their replies until the host dies.
                for method in [
                    "initialize",
                    "notifications/initialized",
                    "tools/call",
                    "tools/call",
                ] {
                    let frame = relay_line(&mut client, &mut upstream).await?;
                    assert_eq!(serde_json::from_str::<Value>(&frame)?["method"], method);
                    if method != "tools/call" {
                        opening.push(frame);
                    }
                    if method == "initialize" {
                        relay_line(&mut upstream, &mut client).await?;
                    }
                }
                let mut replies = Vec::new();
                for _ in 0..2 {
                    frame.clear();
                    upstream.read_line(&mut frame).await?;
                    replies.push(serde_json::from_str::<Value>(&frame)?);
                }
                let next = ServerOptions::new().create(endpoint)?;
                hold.send(replies).unwrap();
                released.recv_timeout(LIMIT).map_err(io::Error::other)?;
                drop(client);
                drop(upstream);
                next.connect().await?;
                let mut client = BufReader::new(next);
                let mut upstream = BufReader::new(ClientOptions::new().open(target)?);
                for (i, original) in opening.iter().enumerate() {
                    assert_eq!(
                        &relay_line(&mut client, &mut upstream).await?,
                        original,
                        "handshake frame changed on replay"
                    );
                    if i == 0 {
                        relay_line(&mut upstream, &mut client).await?;
                    }
                }
                relay_line(&mut client, &mut upstream).await?;
                relay_line(&mut upstream, &mut client).await?;
                assert_eq!(client.read_line(&mut frame).await?, 0);
                Ok(())
            })
    });
    listening.recv_timeout(LIMIT)?;
    let mut agent = Agent::proxy(&front)?;
    agent.initialize(Instant::now())?;
    let ids = HashSet::from([json!(7), json!("open")]);
    for id in &ids {
        agent.request(id.clone(), INSTALLATION)?;
    }
    let replies = held.recv_timeout(LIMIT)?;
    for reply in replies {
        assert_eq!(reply["result"]["structuredContent"], expected);
    }
    host.kill()?;
    assert_eq!(starter.status(INSTALLATION)?, expected);
    let replacement = Process::host(&backend)?;
    assert_ne!(host.pid, replacement.pid);
    release.send(())?;
    let mut lost = HashSet::new();
    for _ in 0..2 {
        let reply = agent.reply()?;
        assert_eq!(reply["error"]["code"], -32000, "{reply}");
        let message = reply["error"]["message"].as_str().unwrap();
        assert!(
            message.contains("host restarted")
                && message.contains("outcome of the call is unknown")
        );
        lost.insert(reply["id"].clone());
    }
    assert_eq!(lost, ids);
    assert_eq!(agent.status(INSTALLATION)?, expected);
    agent.close()?;
    starter.close()?;
    bridge.join().unwrap()?;
    assert!(Process::exited(&replacement.handle, LIMIT)?);
    Ok(())
}

#[test]
#[ignore = "ends two owned starter trees with DUCT_TALE_RUN_LIVE_WORKBENCH=1"]
fn starter_tree() -> Result {
    if !enabled() {
        return Ok(());
    }
    for graceful in [false, true] {
        let (pipe, _log) = pipe(if graceful { "graceful" } else { "immediate" });
        let script = format!(
            "$ErrorActionPreference='Stop'; $s=[Diagnostics.ProcessStartInfo]::new('.\\duct-tale-enfusion-mcp-proxy.exe','--pipe {pipe}'); $s.UseShellExecute=$false; $p=[Diagnostics.Process]::Start($s); [Console]::Error.WriteLine($p.Id); $p.WaitForExit(); [Threading.Thread]::Sleep(30000)"
        );
        let mut starter = Agent::spawn(
            Command::new("powershell.exe")
                .current_dir(Path::new(PROXY).parent().unwrap())
                .args(["-NoProfile", "-NonInteractive", "-Command", &script]),
        )?;
        starter.initialize(Instant::now())?;
        let mut pid = String::new();
        BufReader::new(starter.process.stderr.take().unwrap()).read_line(&mut pid)?;
        let child = Process::owned(pid.trim().parse()?, Path::new(PROXY))?;
        let host = Process::host(&pipe)?;
        let mut witness = Agent::proxy(&pipe)?;
        witness.initialize(Instant::now())?;
        let expected = witness.status(INSTALLATION)?;
        if graceful {
            starter.process.stdin.take();
            thread::sleep(CLOSE);
        }
        assert_eq!(Process::exited(&child.handle, Duration::ZERO)?, graceful);
        assert!(starter.process.try_wait()?.is_none());
        let kill = Command::new("taskkill.exe")
            .args(["/T", "/F", "/PID", &starter.process.id().to_string()])
            .output()?;
        assert!(
            kill.status.success(),
            "{}",
            String::from_utf8_lossy(&kill.stderr)
        );
        assert!(
            Process::exited(&starter.process, LIMIT)? && Process::exited(&child.handle, LIMIT)?
        );
        assert_eq!(witness.status(INSTALLATION)?, expected);
        assert_eq!(Process::host(&pipe)?.pid, host.pid);
        println!(
            "graceful={graceful}: root {}, proxy {}, host {} survived",
            starter.process.id(),
            child.pid,
            host.pid
        );
        witness.close()?;
        assert!(Process::exited(&host.handle, LIMIT)?);
    }
    Ok(())
}

struct Siblings(PathBuf);

impl Drop for Siblings {
    fn drop(&mut self) {
        for exe in [PROXY, HOST] {
            let _ = fs::remove_file(self.0.join(Path::new(exe).file_name().unwrap()));
        }
        let _ = fs::remove_dir(&self.0);
    }
}

#[test]
#[ignore = "restores a missing host executable with DUCT_TALE_RUN_LIVE_WORKBENCH=1"]
fn missing_host_recovers() -> Result {
    if !enabled() {
        return Ok(());
    }
    let (pipe, _log) = pipe("missing");
    let folder = env::temp_dir().join(&pipe);
    fs::create_dir(&folder)?;
    let siblings = Siblings(folder);
    let proxy = siblings.0.join(Path::new(PROXY).file_name().unwrap());
    let host = siblings.0.join(Path::new(HOST).file_name().unwrap());
    fs::copy(PROXY, &proxy)?;
    let mut starter = Agent::proxy(&pipe)?;
    starter.initialize(Instant::now())?;
    let original = Process::host(&pipe)?;
    let mut agent = Agent::spawn(Command::new(proxy).args(["--pipe", &pipe]))?;
    agent.initialize(Instant::now())?;
    starter.close()?;
    let expected = agent.status(INSTALLATION)?;
    original.kill()?;
    agent.request(json!(3), INSTALLATION)?;
    let refusal = agent.reply()?;
    assert_eq!(refusal["id"], 3);
    let reason = refusal["error"]["message"].as_str().unwrap();
    assert!(
        reason.contains(host.to_str().unwrap()) && reason.contains("os error 2"),
        "{reason}"
    );
    fs::copy(HOST, &host)?;
    assert_eq!(agent.status(INSTALLATION)?, expected);
    let replacement = Process::on_pipe(&pipe, &host)?;
    println!("proxy {} recovered from: {reason}", agent.process.id());
    agent.close()?;
    assert!(Process::exited(&replacement.handle, LIMIT)?);
    Ok(())
}
