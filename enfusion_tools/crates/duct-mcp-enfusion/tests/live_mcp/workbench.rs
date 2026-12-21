use super::*;
use clap::CommandFactory;
use enfusion_workbench_client::cli::Cli;
use std::{os::windows::ffi::OsStrExt, ptr};

use duct_ops_enfusion::state::ProjectProfile;
use enfusion_logistics::{
    EffectiveProfile, EffectiveSettings, Installation, LaunchMarkers, LaunchOrigin, SessionLog,
    default_profile_dir,
    launch::{
        EnginePath,
        runtime::{
            host,
            log::{ArtifactScan, LogSignal, SessionLogContents, SessionSweepErr},
        },
    },
    testkit::{
        fixtures::{self, ScratchFixture},
        live_serial,
    },
};
use windows_sys::Win32::{
    Foundation::{HANDLE_FLAG_INHERIT, HWND, LPARAM, SetHandleInformation},
    System::{
        JobObjects::{AssignProcessToJobObject, CreateJobObjectW, IsProcessInJob},
        StationsAndDesktops::{
            CloseDesktop, DESKTOP_READOBJECTS, EnumDesktopWindows, HDESK, OpenDesktopW,
            OpenInputDesktop,
        },
        Threading::{
            CreateProcessW, GetCurrentProcess, GetExitCodeProcess, PROCESS_INFORMATION,
            STARTF_USESTDHANDLES, STARTUPINFOW,
        },
    },
    UI::WindowsAndMessaging::{
        GW_OWNER, GWL_STYLE, GetWindow, GetWindowLongW, GetWindowThreadProcessId, IsWindowVisible,
        IsZoomed, WS_MAXIMIZEBOX,
    },
};

struct Desktop(HDESK);

impl Desktop {
    fn windows(&self, pid: u32) -> io::Result<(usize, Option<bool>)> {
        unsafe extern "system" fn count(window: HWND, data: LPARAM) -> i32 {
            // SAFETY: EnumDesktopWindows calls synchronously with our count and a valid window.
            let (pid, count, main_maximized) =
                unsafe { &mut *(data as *mut (u32, usize, Option<bool>)) };
            let mut owner = 0;
            if unsafe { GetWindowThreadProcessId(window, &mut owner) } != 0
                && owner == *pid
                && unsafe { IsWindowVisible(window) } != 0
            {
                *count += 1;
                if main_maximized.is_none()
                    && unsafe { GetWindow(window, GW_OWNER) }.is_null()
                    && unsafe { GetWindowLongW(window, GWL_STYLE) } as u32 & WS_MAXIMIZEBOX != 0
                {
                    *main_maximized = Some(unsafe { IsZoomed(window) } != 0);
                }
            }
            1
        }
        let mut result = (pid, 0usize, None);
        // SAFETY: self owns the desktop and result outlives every callback.
        if self.0.is_null()
            || unsafe { EnumDesktopWindows(self.0, Some(count), (&raw mut result) as LPARAM) } == 0
        {
            return Err(io::Error::last_os_error());
        }
        Ok((result.1, result.2))
    }

    fn named(name: &str) -> Self {
        let name: Vec<_> = name.encode_utf16().chain([0]).collect();
        // SAFETY: the name is terminated and the open requests enumeration access only.
        Self(unsafe { OpenDesktopW(name.as_ptr(), 0, 0, DESKTOP_READOBJECTS) })
    }

    fn check(pipe: &str, pid: u32) -> Result {
        assert!(
            Self::named(&format!("Duct-{pipe}")).windows(pid)?.0 > 0,
            "no visible Workbench window on its host's desktop"
        );
        // SAFETY: the open requests enumeration access only.
        let active = Self(unsafe { OpenInputDesktop(0, 0, DESKTOP_READOBJECTS) });
        assert_eq!(active.windows(pid)?.0, 0);
        Ok(())
    }
}

impl Drop for Desktop {
    fn drop(&mut self) {
        if !self.0.is_null() {
            // SAFETY: this is the handle returned by our OpenDesktopW or OpenInputDesktop.
            unsafe { CloseDesktop(self.0) };
        }
    }
}

struct TestJob(OwnedHandle);

impl TestJob {
    fn enter() -> Result<Self> {
        // SAFETY: null parameters create an unnamed job with the default security descriptor.
        let job = unsafe { CreateJobObjectW(ptr::null(), ptr::null()) };
        if job.is_null() {
            return Err(io::Error::last_os_error().into());
        }
        let job = Self(unsafe { OwnedHandle::from_raw_handle(job) });
        // Ordinary descendants inherit this job. It permits no breakaway and has no kill-on-close limit.
        if unsafe { AssignProcessToJobObject(job.0.as_raw_handle(), GetCurrentProcess()) } == 0 {
            return Err(io::Error::last_os_error().into());
        }
        Ok(job)
    }

    fn contains(&self, process: &impl AsRawHandle) -> Result<bool> {
        let mut member = 0;
        // SAFETY: both handles stay live and member receives the membership result.
        if unsafe { IsProcessInJob(process.as_raw_handle(), self.0.as_raw_handle(), &mut member) }
            == 0
        {
            return Err(io::Error::last_os_error().into());
        }
        Ok(member != 0)
    }
}

struct WorkbenchCli<'a> {
    binary: PathBuf,
    pipe: &'a str,
    fixture: &'a ScratchFixture,
    pid: u32,
    port: u64,
}

impl WorkbenchCli<'_> {
    fn build() -> Result<PathBuf> {
        let build = Command::new("cargo")
            .current_dir(env!("CARGO_MANIFEST_DIR"))
            .args([
                "build",
                "--locked",
                "-p",
                "enfusion-workbench-client",
                "--features",
                "cli",
                "--bin",
                "enfusion-workbench",
                "--message-format=json-render-diagnostics",
            ])
            .output()?;
        assert!(
            build.status.success(),
            "{}",
            String::from_utf8_lossy(&build.stderr)
        );
        let executable = String::from_utf8(build.stdout)?
            .lines()
            .filter_map(|line| serde_json::from_str::<Value>(line).ok())
            .find(|artifact| {
                artifact["target"]["name"] == "enfusion-workbench"
                    && artifact["executable"].is_string()
            })
            .ok_or("cargo did not return the Workbench CLI executable")?;
        Ok(executable["executable"].as_str().unwrap().into())
    }

    fn check_list(list: &Value) -> Result {
        let tools = list["tools"].as_array().unwrap();
        let tool = |name| tools.iter().find(|tool| tool["name"] == name).unwrap();
        let workbench = tool("workbench");
        let props = &workbench["inputSchema"]["properties"];
        let keys: HashSet<_> = props
            .as_object()
            .unwrap()
            .keys()
            .map(String::as_str)
            .filter(|key| *key != "gproj")
            .collect();
        let cli = Cli::command();
        // The search tool offers the resources command.
        let commands = || {
            cli.get_subcommands()
                .filter(|cmd| cmd.get_name() != "resources")
        };
        let expected: HashSet<_> = commands()
            .map(|cmd| cmd.get_name().replace('-', "_"))
            .chain(["open".into(), "show".into(), "execute_script".into()])
            .collect();
        assert_eq!(keys, expected.iter().map(String::as_str).collect());
        for command in commands() {
            assert_eq!(
                props[command.get_name().replace('-', "_")]["description"],
                command.get_about().unwrap().to_string()
            );
        }
        let radius = &props["world_query_radius"];
        assert_eq!(radius["required"], json!(["center", "radius"]));
        let args = &radius["properties"];
        assert_eq!(args["center"]["type"], "string");
        assert_eq!(args["radius"], json!({"type":"number"}));
        assert_eq!(args["limit"]["type"], "integer");
        assert_eq!(args["limit"]["default"], 50);
        assert_eq!(
            args["scope"],
            json!({"type":"string","enum":["all","static","dynamic"],"default":"all"})
        );
        assert_eq!(args["require_object"]["type"], "boolean");
        assert_eq!(args["require_object"]["default"], false);
        let trace = &props["world_query_trace"];
        assert_eq!(trace["required"], json!(["start", "end"]));
        let args = &trace["properties"];
        assert_eq!(args["box_min"]["type"], "string");
        assert_eq!(args["sphere"]["type"], "number");
        assert_eq!(args["target_layers"]["type"], "integer");
        assert_eq!(args["targets"]["type"], "array");
        assert_eq!(
            args["targets"]["items"],
            json!({"type":"string","enum":["entities","terrain","ocean"]})
        );
        assert_eq!(args["targets"]["default"], json!(["entities", "terrain"]));
        let selection = &props["selection_set"];
        assert!(selection.get("required").is_none());
        assert_eq!(
            selection["properties"]["ids"],
            json!({"type":"array","items":{"type":"string"}})
        );
        Ok(())
    }

    fn run(&self, arguments: &[&str]) -> Result<(u32, String, String)> {
        let stdout = self.fixture.addons_root().join("cli.stdout");
        let stderr = self.fixture.addons_root().join("cli.stderr");
        let out_file = fs::File::create(&stdout)?;
        let err_file = fs::File::create(&stderr)?;
        let mut desktop: Vec<_> = format!("WinSta0\\Duct-{}\0", self.pipe)
            .encode_utf16()
            .collect();
        let executable: Vec<_> = self.binary.as_os_str().encode_wide().chain([0]).collect();
        // These fixture arguments need Windows quoting only for spaces.
        assert!(
            arguments
                .iter()
                .all(|arg| !arg.contains('"') && !arg.ends_with('\\'))
        );
        let arguments: String = arguments.iter().map(|arg| format!(" \"{arg}\"")).collect();
        let mut args: Vec<_> = format!(
            "\"{}\" --pid {} --port {} --project-id {} --gproj \"{}\"{arguments}\0",
            self.binary.display(),
            self.pid,
            self.port,
            self.fixture.project_id(),
            EnginePath::plain(self.fixture.gproj())
        )
        .encode_utf16()
        .collect();
        let startup = STARTUPINFOW {
            cb: size_of::<STARTUPINFOW>() as u32,
            lpDesktop: desktop.as_mut_ptr(),
            dwFlags: STARTF_USESTDHANDLES,
            hStdOutput: out_file.as_raw_handle(),
            hStdError: err_file.as_raw_handle(),
            ..Default::default()
        };
        let mut child = PROCESS_INFORMATION::default();
        for file in [&out_file, &err_file] {
            // SAFETY: the suite owns both scratch streams and keeps them open through creation.
            if unsafe {
                SetHandleInformation(
                    file.as_raw_handle(),
                    HANDLE_FLAG_INHERIT,
                    HANDLE_FLAG_INHERIT,
                )
            } == 0
            {
                return Err(io::Error::last_os_error().into());
            }
        }
        // SAFETY: the desktop name, argv, startup fields and handles are live for CreateProcessW.
        if unsafe {
            CreateProcessW(
                executable.as_ptr(),
                args.as_mut_ptr(),
                ptr::null(),
                ptr::null(),
                1,
                CREATE_NO_WINDOW,
                ptr::null(),
                ptr::null(),
                &startup,
                &mut child,
            )
        } == 0
        {
            return Err(io::Error::last_os_error().into());
        }
        // SAFETY: successful creation transferred both handles.
        let process = unsafe { OwnedHandle::from_raw_handle(child.hProcess) };
        drop(unsafe { OwnedHandle::from_raw_handle(child.hThread) });
        assert!(Process::exited(&process, Duration::from_secs(60))?);
        let mut code = 0;
        if unsafe { GetExitCodeProcess(process.as_raw_handle(), &mut code) } == 0 {
            return Err(io::Error::last_os_error().into());
        }
        Ok((
            code,
            fs::read_to_string(stdout)?,
            fs::read_to_string(stderr)?,
        ))
    }

    fn compare(&self, agent: &mut Agent, argv: &[&str], args: Value) -> Result<Value> {
        let (code, stdout, stderr) = self.run(argv)?;
        let operation = argv[0].replace('-', "_");
        let (actual, failed) = agent.call_report(
            "workbench",
            json!({"gproj":self.fixture.gproj_argument(),(operation):args}),
            LIMIT,
        )?;
        assert_eq!(failed, code != 0, "{argv:?}: {actual}, {stderr}");
        if stdout.is_empty() {
            assert_eq!(code, 1, "{argv:?}: {stderr}");
            assert_eq!(
                actual,
                json!({"state":"refused","code":"workbench-command-failed","message":stderr})
            );
        } else {
            assert_eq!(actual, serde_json::from_str::<Value>(&stdout)?, "{argv:?}");
        }
        Ok(actual)
    }
}

struct OwnedWorkbench(Process);

struct DefaultLogs {
    sessions: Vec<SessionLog>,
    backup: PathBuf,
}

impl DefaultLogs {
    fn preserve(profile: &Path) -> Result<Self> {
        let sessions = match SessionLog::enumerate(profile) {
            Ok(logs) => logs,
            Err(SessionSweepErr::NoLogsRoot { .. }) => Vec::new(),
            Err(e) => return Err(e.into()),
        };
        let backup = env::temp_dir().join(format!("duct-mcp-owner-logs-{}", std::process::id()));
        fs::create_dir(&backup)?;
        for (index, log) in sessions.iter().enumerate() {
            Self::link_tree(log.session_dir(), &backup.join(index.to_string()))?;
        }
        Ok(Self { sessions, backup })
    }

    // Workbench can rotate an older session at startup. Link its files into scratch until it returns.
    fn link_tree(source: &Path, destination: &Path) -> io::Result<()> {
        fs::create_dir(destination)?;
        for entry in fs::read_dir(source)? {
            let entry = entry?;
            let to = destination.join(entry.file_name());
            let kind = entry.file_type()?;
            if kind.is_dir() {
                Self::link_tree(&entry.path(), &to)?;
            } else if kind.is_file() {
                fs::hard_link(entry.path(), &to)
                    .or_else(|_| fs::copy(entry.path(), to).map(|_| ()))?;
            } else {
                return Err(io::Error::other(
                    "unexpected entry in a Workbench log folder",
                ));
            }
        }
        Ok(())
    }

    fn restore_rotated(&self) -> io::Result<()> {
        for (index, log) in self.sessions.iter().enumerate() {
            if !log.session_dir().try_exists()? {
                Self::link_tree(&self.backup.join(index.to_string()), log.session_dir())?;
            }
        }
        Ok(())
    }

    fn shown_log(
        &self,
        profile: &Path,
        project: &Path,
        origin: &LaunchOrigin,
    ) -> Result<Option<(SessionLog, String)>> {
        let logs = match SessionLog::enumerate(profile) {
            Ok(logs) => logs,
            Err(SessionSweepErr::NoLogsRoot { .. }) => return Ok(None),
            Err(e) => return Err(e.into()),
        };
        let mut found = None;
        for log in logs.into_iter().filter(|log| !self.sessions.contains(log)) {
            let SessionLogContents::Parsed(report) = log.inspect().contents else {
                continue;
            };
            let Some(entry) = report.invocations.iter().find(|e| {
                e.gproj.len() == 1
                    && e.gproj[0].canonicalize().ok().as_deref() == Some(project)
                    && LaunchMarkers::from_command_line(e.raw()).origin.as_ref() == Some(origin)
                    && e.profile.is_empty()
            }) else {
                continue;
            };
            let [token] = entry.launch_ids.as_slice() else {
                return Err("ambiguous shown launch ID".into());
            };
            let directory = log.session_dir().canonicalize()?;
            assert!(
                [profile.parent().unwrap().join("logs"), profile.join("logs")]
                    .iter()
                    .filter_map(|p| p.canonicalize().ok())
                    .any(|root| Some(root.as_path()) == directory.parent())
            );
            assert!(
                found.replace((log, token.clone())).is_none(),
                "multiple shown logs"
            );
        }
        Ok(found)
    }
}

impl Drop for DefaultLogs {
    fn drop(&mut self) {
        if self.restore_rotated().is_ok() {
            let _ = fs::remove_dir_all(&self.backup);
        }
    }
}

struct ShownWorkbench {
    process: OwnedWorkbench,
    log: Option<PathBuf>,
}

impl ShownWorkbench {
    fn verify(
        shown: &Value,
        fixture: &ScratchFixture,
        default_profile: &Path,
        logs: &DefaultLogs,
        origin: &LaunchOrigin,
        pipe: &str,
    ) -> Result<Self> {
        let pid = u32::try_from(shown["pid"].as_u64().ok_or("missing shown PID")?)?;
        let handle = Process::owned(pid, Installation::resolve()?.workbench()?.path())?;
        let row = host::engine_processes()?
            .into_iter()
            .find(|r| r.process.pid.get() == pid && r.process.is_workbench())
            .ok_or("shown Workbench absent")?;
        let evidence = row.evidence.ok_or("shown command line unreadable")?;
        assert_eq!(
            evidence.project_path().unwrap().canonicalize()?,
            fixture.gproj()
        );
        assert_eq!(evidence.markers.origin.as_ref(), Some(origin));
        let token = evidence
            .markers
            .launch_id
            .as_deref()
            .ok_or("missing shown launch ID")?;
        let mut owned = Self {
            process: OwnedWorkbench(handle),
            log: None,
        };
        let (log, log_token) = logs
            .shown_log(default_profile, fixture.gproj(), origin)?
            .ok_or("no new default-profile log for the shown launch ID")?;
        assert_eq!(token, log_token);
        owned.log = Some(log.session_dir().to_owned());
        assert_eq!(evidence.profile, EffectiveProfile::EngineDefault);
        assert_eq!(evidence.settings, EffectiveSettings::EngineRegistry);
        let argv = evidence.redacted_arguments();
        let world = format!(
            "${}:{}",
            fixture.project_id(),
            fixtures::SAVE_TARGET_WORLD_REL
        );
        assert_eq!(
            &argv[1..],
            [
                "-gproj",
                &EnginePath::plain(fixture.gproj()),
                "-addonsDir",
                &argv[4],
                "-noSound",
                &format!("-ductLaunchId={token}"),
                &origin.argument(),
                "-wbModule=WorldEditor",
                "-run",
                "-load",
                &world
            ]
        );
        let addons_root = fixture.addons_root().canonicalize()?;
        assert!(argv[4].split(',').any(|p| {
            Path::new(p)
                .canonicalize()
                .is_ok_and(|root| root == addons_root)
        }));
        assert!(log.findings().iter().any(|artifact| matches!(&artifact.scan, ArtifactScan::Scanned(findings)
            if findings.iter().any(|f| f.signal == LogSignal::WorldLoaded && f.line.to_lowercase().contains(&world.to_lowercase())))));
        assert_eq!(
            Desktop::named("HiddenTests").windows(pid)?.1,
            Some(true),
            "suite desktop main window"
        );
        assert_eq!(Desktop::named(&format!("Duct-{pipe}")).windows(pid)?.0, 0);
        // SAFETY: this handle only enumerates the owner's input desktop.
        assert_eq!(
            Desktop(unsafe { OpenInputDesktop(0, 0, DESKTOP_READOBJECTS) })
                .windows(pid)?
                .0,
            0
        );
        let endpoints = host::workbench_endpoint_status()?
            .into_iter()
            .find(|e| e.pid.get() == pid)
            .ok_or("missing shown endpoints")?;
        let ports: Vec<_> = host::tcp_listeners()?
            .into_iter()
            .filter(|e| e.pid == Some(row.process.pid))
            .map(|e| e.port)
            .collect();
        println!(
            "Shown PID {pid}, argv {argv:?}, NET API {:?}, TCP listeners {ports:?}.",
            endpoints.net_api
        );
        println!(
            "Shown log {} contains {:?}.",
            log.session_dir().display(),
            fs::read_dir(log.session_dir())?
                .map(|e| e.map(|entry| entry.file_name()))
                .collect::<io::Result<Vec<_>>>()?
        );
        Ok(owned)
    }

    fn finish(&mut self) -> Result {
        if !Process::exited(&self.process.0.handle, Duration::ZERO)? {
            self.process.0.kill()?;
        }
        if let Some(log) = &self.log {
            fs::remove_dir_all(log)?;
            self.log = None;
        }
        Ok(())
    }
}

impl Drop for ShownWorkbench {
    fn drop(&mut self) {
        let _ = self.finish();
    }
}

impl Process {
    fn workbenches(&self) -> Result<Vec<u32>> {
        Ok(host::engine_processes()?
            .into_iter()
            .filter(|row| {
                row.process.is_workbench()
                    && row
                        .process
                        .parent_pid
                        .is_some_and(|pid| pid.get() == self.pid)
            })
            .map(|row| row.process.pid.get())
            .collect())
    }
}

impl OwnedWorkbench {
    fn from_open(
        opened: &Value,
        project: &Path,
        profile: &Path,
        host: &Process,
        pipe: &str,
    ) -> Result<Self> {
        let pid = u32::try_from(opened["pid"].as_u64().ok_or("missing PID")?)?;
        let rows = host::engine_processes()?;
        let row = rows
            .iter()
            .find(|r| r.process.pid.get() == pid)
            .ok_or("reported process absent")?;
        assert!(row.process.is_workbench());
        assert_eq!(row.process.parent_pid.unwrap().get(), host.pid);
        let evidence = row.evidence.as_ref().unwrap();
        assert_eq!(evidence.project_path().unwrap().canonicalize()?, project);
        assert!(matches!(
            evidence.markers.origin,
            Some(LaunchOrigin::Mcp { .. })
        ));
        let wb = Self(Process::owned(
            pid,
            Installation::resolve()?.workbench()?.path(),
        )?);
        let EffectiveProfile::Explicit(used_profile) = &evidence.profile else {
            return Err("Workbench did not receive its managed profile".into());
        };
        assert_eq!(
            Path::new(used_profile).canonicalize()?,
            profile.canonicalize()?
        );
        Desktop::check(pipe, pid)?;
        Ok(wb)
    }
}

impl Agent {
    fn workbench(&mut self, key: &str, gproj: &str, timeout: Duration) -> Result<Value> {
        self.call("workbench", json!({"gproj":gproj,(key):{}}), timeout)
    }

    fn folder_refused(&mut self, gproj: &str, folder: &str, project: &str, holder: &str) -> Result {
        let refusal = self.workbench("open", gproj, LIMIT)?;
        assert_eq!(refusal["code"], "workbench-folder-held", "{refusal}");
        assert_eq!(
            refusal["message"],
            format!(
                "Folder {folder} is held by the Workbench for {project} controlled by {holder}"
            )
        );
        Ok(())
    }
}

impl Drop for OwnedWorkbench {
    fn drop(&mut self) {
        if matches!(Process::exited(&self.0.handle, Duration::ZERO), Ok(false)) {
            let _ = self.0.kill();
        }
    }
}

#[test]
#[ignore = "opens fixture Workbenches with DUCT_TALE_RUN_LIVE_WORKBENCH=1"]
fn project_lifecycle() -> Result {
    if !enabled() {
        return Ok(());
    }
    let _serial = live_serial();
    assert_eq!(
        duct_mcp_enfusion::EndpointName::current_desktop()?,
        r"WinSta0\HiddenTests",
        "show must run through the suite's hidden desktop launcher"
    );
    let job = TestJob::enter()?;
    let binary = WorkbenchCli::build()?;
    let fixture = ScratchFixture::install_with_companions(
        "mcp",
        fixtures::ASSETS_PROJECT_ID,
        &[fixtures::CORE_PROJECT_ID, fixtures::MISSIONS_PROJECT_ID],
    )?;
    let gproj = EnginePath::plain(fixture.gproj());
    let world = fixtures::SAVE_TARGET_WORLD_REL;
    fs::write(
        fixture.project_file("Worlds/DTF_LayerParent.ent"),
        "SubScene {\n Parent \"{A701424D70022078}worlds/MP/MpTest/MpTest_Basic.ent\"\n}\n",
    )?;
    fs::write(
        fixture.project_file(fixtures::SAVE_TARGET_WORLD_REL),
        "SubScene {\n Parent \"{76AE2D30E18295BD}Worlds/DTF_LayerParent.ent\"\n}\n",
    )?;
    let layer = fixture.project_file("Worlds/DTF_SaveTarget_Layers/default.layer");
    fs::create_dir(layer.parent().unwrap())?;
    fs::write(
        &layer,
        "GenericEntity DTF_ShowTarget {\n coords 114 2 106\n}\n",
    )?;
    let profile = ProjectProfile::Workbench.directory(fixture.gproj())?;
    let core = fixtures::CORE_PROJECT_ID;
    let core_dir = fixture.addons_root().join(core).canonicalize()?;
    let core_folder = EnginePath::plain(&core_dir);
    let core_path = core_dir.join(format!("{core}.gproj")).canonicalize()?;
    let core_gproj = EnginePath::plain(&core_path);
    let core_profile = ProjectProfile::Workbench.directory(&core_path)?;
    let missions = fixtures::MISSIONS_PROJECT_ID;
    let missions_path = fixture
        .addons_root()
        .join(missions)
        .join(format!("{missions}.gproj"))
        .canonicalize()?;
    let missions_profile = ProjectProfile::Workbench.directory(&missions_path)?;
    assert!(
        !profile.exists() && !core_profile.exists(),
        "the scratch project's profile must be new"
    );
    let (endpoint, _log) = pipe("workbench");
    let mut a = Agent::proxy(&endpoint)?;
    let mut b = Agent::proxy(&endpoint)?;
    a.initialize(Instant::now())?;
    b.initialize(Instant::now())?;
    WorkbenchCli::check_list(&a.list()?)?;
    for (args, reason) in [
        (json!({"gproj":gproj}), "No workbench operation"),
        (
            json!({"gproj":gproj,"status":{},"close":{}}),
            "Multiple workbench operations: close, status",
        ),
        (
            json!({"gproj":gproj,"missing":{}}),
            "Unknown workbench operation 'missing'",
        ),
    ] {
        assert!(a.invalid("workbench", args)?.contains(reason));
    }
    let owner = Process::host(&endpoint)?;
    assert!(job.contains(&a.process)?);
    assert!(!job.contains(&owner.handle)?);
    for invalid in [
        json!({"open":{}}),
        json!({"gproj":17,"open":{}}),
        json!({"gproj":"relative.gproj","open":{}}),
        json!({"gproj":gproj,"open":{"port":5775}}),
    ] {
        a.send(json!({"jsonrpc":"2.0","id":1,"method":"tools/call","params":{"name":"workbench","arguments":invalid}}))?;
        assert_eq!(a.reply()?["error"]["code"], -32602);
    }
    for row in host::engine_processes()?
        .into_iter()
        .filter(|r| r.process.is_workbench())
    {
        let project = row
            .evidence
            .and_then(|argv| argv.project_path())
            .ok_or("existing Workbench project is unknown")?
            .canonicalize()?;
        assert!(
            project != fixture.gproj() && project != core_path,
            "a fixture project is already open"
        );
    }
    let original = fs::read(fixture.gproj())?;
    fs::write(fixture.gproj(), "GameProject {}")?;
    let failed = a.workbench("open", &gproj, LIMIT)?;
    assert_eq!(failed["code"], "start-failed", "{failed}");
    assert!(owner.workbenches()?.is_empty());
    fs::write(fixture.gproj(), original)?;
    for id in [1, 2] {
        a.send(json!({"jsonrpc":"2.0","id":id,"method":"tools/call","params":{"name":"workbench","arguments":{"gproj":gproj,"open":{"world":world}}}}))?;
    }
    let (first_id, first, first_failed) = a.tool_reply(Duration::from_secs(440))?;
    assert!(!first_failed, "{first}");
    assert_ne!(
        first["state"],
        "refused",
        "{first}. Profile: {}",
        profile.display()
    );
    let (second_id, second, second_failed) = a.tool_reply(LIMIT)?;
    assert!(!second_failed, "{second}");
    assert_ne!(first_id, second_id);
    let (opened, shared) = if first["state"] == "opened" {
        (first, second)
    } else {
        (second, first)
    };
    assert_eq!(shared["state"], "already_open", "{shared}");
    assert_eq!(shared["pid"], opened["pid"]);
    assert_eq!(shared["port"], opened["port"]);
    assert_eq!(
        opened["state"],
        "opened",
        "{opened}. Profile: {}",
        profile.display()
    );
    let wb = OwnedWorkbench::from_open(&opened, fixture.gproj(), &profile, &owner, &endpoint)?;
    let pid = wb.0.pid;
    let port = opened["port"].as_u64().ok_or("missing port")?;
    assert!(!job.contains(&wb.0.handle)?);
    assert_ne!(port, 5775);
    assert_eq!(
        opened["project"],
        json!({"gproj":gproj,"guid":fixtures::ASSETS_ADDON_GUID})
    );
    assert!(opened["waited_ms"].is_u64());
    assert_eq!(opened["access"], "control");
    let holder = opened["holder"].as_str().unwrap();
    assert!(holder.contains(&format!("live-mcp-{}", a.process.id())));
    let cli = WorkbenchCli {
        binary,
        pipe: &endpoint,
        fixture: &fixture,
        pid,
        port,
    };
    let expected = cli.compare(&mut b, &["status"], json!({}))?;
    assert_eq!(a.workbench("status", &gproj, LIMIT)?, expected);
    for (argv, fields) in [
        (vec!["status", "--bogus"], json!({"status":{"bogus":true}})),
        (vec!["entity-get"], json!({"entity_get":{}})),
        (
            vec!["editor-status", "unknown"],
            json!({"editor_status":{"editor":"unknown"}}),
        ),
    ] {
        let (code, stdout, stderr) = cli.run(&argv)?;
        assert_eq!(code, 2);
        assert!(stdout.is_empty());
        let mut args = fields;
        args["gproj"] = json!(gproj);
        assert_eq!(a.invalid("workbench", args)?, stderr);
    }
    let editor = cli.compare(
        &mut b,
        &["editor-status", "world"],
        json!({"editor":"world"}),
    )?;
    assert!(
        editor.to_string().contains(fixtures::SAVE_TARGET_WORLD_REL),
        "{editor}"
    );
    let listed = cli.compare(
        &mut b,
        &["entity-list", "--query", "DTF_Parent", "--limit", "2"],
        json!({"query":"DTF_Parent","limit":2}),
    )?;
    let rows = listed["result"]["entities"].as_array().unwrap();
    assert_eq!(rows.len(), 2, "{listed}");
    let ids = [
        rows[0]["id"].as_str().unwrap(),
        rows[1]["id"].as_str().unwrap(),
    ];
    assert_eq!(
        cli.compare(&mut b, &["entity-get", ids[0]], json!({"id":ids[0]}))?["result"]["state"],
        "found"
    );
    assert_eq!(
        cli.compare(
            &mut b,
            &[
                "world-query-radius",
                "-2 0 1",
                "5",
                "--scope",
                "static",
                "--require-object"
            ],
            json!({"center":"-2 0 1","radius":5,"scope":"static","require_object":true})
        )?["result"]["state"],
        "listed"
    );
    assert_eq!(
        cli.compare(
            &mut b,
            &["world-query-radius", "0 0 0", "-1"],
            json!({"center":"0 0 0","radius":-1})
        )?["result"]["state"],
        "refused"
    );
    let no_object = cli.compare(
        &mut b,
        &["resource-info", "{invalid"],
        json!({"address":"{invalid"}),
    )?;
    assert_eq!(no_object["code"], "workbench-command-failed");

    let before = cli.compare(&mut b, &["selection-get"], json!({}))?;
    let change = json!({"gproj":gproj,"selection_set":{"ids":ids}});
    let denied = b.call("workbench", change.clone(), LIMIT)?;
    assert_eq!(denied["code"], "workbench-controlled");
    assert!(denied["message"].as_str().unwrap().contains(holder));
    assert_eq!(b.workbench("selection_get", &gproj, LIMIT)?, before);
    let selected = a.call("workbench", change, LIMIT)?;
    assert_eq!(selected["result"]["state"], "selected", "{selected}");
    let after = b.workbench("selection_get", &gproj, LIMIT)?;
    assert_eq!(after["result"], selected["result"]["selection"]);
    assert_ne!(before["result"], after["result"]);
    assert_eq!(
        cli.compare(
            &mut a,
            &["selection-set", ids[0], ids[1]],
            json!({"ids":ids})
        )?["result"]["state"],
        "already"
    );
    for (agent, access) in [(&mut a, "control"), (&mut b, "read_only")] {
        let shared = agent.call(
            "workbench",
            json!({"gproj":gproj,"open":{"world":"DoesNotExist.ent"}}),
            LIMIT,
        )?;
        assert_eq!(shared["state"], "already_open", "{shared}");
        assert_eq!(shared["pid"], pid);
        assert_eq!(shared["port"], port);
        assert_eq!(shared["access"], access);
        assert_eq!(shared["holder"], holder);
    }
    assert_eq!(b.workbench("status", &gproj, LIMIT)?, expected);
    let denied = b.workbench("close", &gproj, LIMIT)?;
    assert_eq!(denied["code"], "workbench-controlled", "{denied}");
    assert!(denied["message"].as_str().unwrap().contains(holder));
    assert!(!Process::exited(&wb.0.handle, Duration::ZERO)?);
    assert_eq!(b.workbench("show", &gproj, LIMIT)?, denied);
    let project_pids: Vec<_> = host::engine_processes()?
        .into_iter()
        .filter(|row| {
            row.process.is_workbench()
                && row
                    .evidence
                    .as_ref()
                    .and_then(|argv| argv.project_path())
                    .and_then(|p| p.canonicalize().ok())
                    .as_deref()
                    == Some(fixture.gproj())
        })
        .map(|row| row.process.pid.get())
        .collect();
    assert_eq!(project_pids, [pid]);
    assert_eq!(owner.workbenches()?, [pid]);
    assert_eq!(a.workbench("open", &gproj, LIMIT)?["holder"], holder);

    let (other, _other_log) = pipe("foreign");
    let mut foreign = Agent::proxy(&other)?;
    foreign.initialize(Instant::now())?;
    let observer = Process::host(&other)?;
    let denied = foreign.workbench("open", &gproj, LIMIT)?;
    assert_eq!(denied["code"], "external-workbench", "{denied}");
    assert!(
        denied["message"]
            .as_str()
            .unwrap()
            .contains(&pid.to_string())
    );
    assert_eq!(foreign.workbench("show", &gproj, LIMIT)?, denied);
    assert_eq!(
        foreign.workbench("status", &gproj, LIMIT)?["code"],
        "workbench-not-open"
    );
    assert!(observer.workbenches()?.is_empty());
    foreign.close()?;
    assert!(Process::exited(&observer.handle, LIMIT)?);
    b.folder_refused(&core_gproj, &core_folder, &gproj, holder)?;
    assert_eq!(owner.workbenches()?, [pid]);

    let core_open = a.workbench("open", &core_gproj, Duration::from_secs(440))?;
    assert_eq!(core_open["state"], "opened", "{core_open}");
    assert_eq!(core_open["access"], "control");
    assert_eq!(core_open["holder"], holder);
    assert_eq!(core_open["project"]["gproj"], core_gproj);
    let core_wb =
        OwnedWorkbench::from_open(&core_open, &core_path, &core_profile, &owner, &endpoint)?;
    let core_pid = core_wb.0.pid;
    let core_port = core_open["port"].as_u64().ok_or("missing Core port")?;
    assert_ne!(core_pid, pid);
    assert_ne!(core_port, port);
    assert_ne!(core_port, 5775);
    assert!(!job.contains(&core_wb.0.handle)?);
    assert_eq!(a.workbench("status", &gproj, LIMIT)?, expected);
    let status = a.workbench("status", &core_gproj, LIMIT)?;
    assert_eq!(status["pid"], core_pid);
    assert_eq!(status["port"], core_port);
    assert_eq!(status["project_id"], core);
    a.close()?;
    let end = Instant::now() + LIMIT;
    loop {
        let denied = b.workbench("close", &core_gproj, LIMIT)?;
        assert_eq!(denied["code"], "workbench-controlled", "{denied}");
        let reason = denied["message"].as_str().unwrap();
        assert!(reason.contains(holder));
        if reason.contains("has left") {
            assert!(reason.contains("workbench open"));
            break;
        }
        assert!(Instant::now() < end, "{denied}");
        thread::sleep(Duration::from_millis(30));
    }
    assert!(!Process::exited(&wb.0.handle, Duration::ZERO)?);
    assert!(!Process::exited(&core_wb.0.handle, Duration::ZERO)?);
    let adopted = b.workbench("open", &core_gproj, LIMIT)?;
    assert_eq!(adopted["state"], "taken_over", "{adopted}");
    assert_eq!(adopted["other_projects"], json!([gproj]));
    assert_eq!(adopted["access"], "control");
    assert_eq!(adopted["project"], core_open["project"]);
    assert_eq!(adopted["pid"], core_pid);
    assert_eq!(adopted["port"], core_port);
    let successor = adopted["holder"].as_str().unwrap();
    assert!(successor.contains(&format!("live-mcp-{}", b.process.id())));
    let reused = b.workbench("open", &gproj, LIMIT)?;
    assert_eq!(reused["state"], "already_open");
    assert_eq!(reused["access"], "control");
    assert_eq!(reused["pid"], pid);
    assert_eq!(reused["holder"], successor);
    let default_profile = default_profile_dir("ArmaReforgerWorkbench")?;
    let default_holder = host::engine_processes()?.into_iter().find(|r| {
        r.process.is_workbench()
            && r.evidence.as_ref().is_some_and(|argv| match &argv.profile {
                EffectiveProfile::EngineDefault => true,
                EffectiveProfile::Explicit(path) => Path::new(path)
                    .canonicalize()
                    .is_ok_and(|p| Some(p) == default_profile.canonicalize().ok()),
                EffectiveProfile::Indeterminate => false,
            })
    });
    let name = "DTF_ShownEdit";
    let listed = b.call(
        "workbench",
        json!({"gproj":gproj,"entity_list":{"query":"DTF_ShowTarget"}}),
        LIMIT,
    )?;
    let [entity] = listed["result"]["entities"].as_array().unwrap().as_slice() else {
        panic!("expected one editable fixture entity: {listed}");
    };
    let edited = b.call(
        "workbench",
        json!({"gproj":gproj,"entity_rename":{"id":entity["id"],"name":name}}),
        LIMIT,
    )?;
    assert_eq!(edited["result"]["state"], "renamed", "{edited}");
    assert!(!fs::read_to_string(&layer)?.contains(name));
    let logs = default_holder
        .is_none()
        .then(|| DefaultLogs::preserve(&default_profile))
        .transpose()?;
    let reply = b.call(
        "workbench",
        json!({"gproj":gproj,"show":{"world":world}}),
        Duration::from_secs(440),
    );
    if let Some(logs) = &logs {
        logs.restore_rotated()?;
    }
    let shown = reply?;
    assert!(Process::exited(&wb.0.handle, Duration::ZERO)?);
    let session = successor
        .rsplit_once("(session ")
        .unwrap()
        .1
        .strip_suffix(')')
        .unwrap();
    let origin = LaunchOrigin::mcp(session)?;
    let mut shown_workbench = if let Some(external) = default_holder {
        let pid = external.process.pid;
        assert_eq!(shown["code"], "start-failed", "{shown}");
        let reason = shown["message"].as_str().unwrap();
        assert!(
            reason.contains("already in use") && reason.contains(&format!("(pid {pid})")),
            "{shown}"
        );
        assert_eq!(
            b.workbench("status", &gproj, LIMIT)?["code"],
            "workbench-not-open"
        );
        println!(
            "Default profile occupied. The launch library refused the shown launch for PID {pid}."
        );
        None
    } else {
        let logs = logs.as_ref().unwrap();
        if shown["code"] == "start-failed"
            && let Some((log, token)) =
                logs.shown_log(&default_profile, fixture.gproj(), &origin)?
            && host::engine_processes()?.iter().all(|row| {
                row.evidence
                    .as_ref()
                    .is_some_and(|args| args.markers.launch_id.as_deref() != Some(&token))
            })
        {
            fs::remove_dir_all(log.session_dir())?;
        }
        assert_eq!(shown["state"], "shown", "{shown}");
        let owned =
            ShownWorkbench::verify(&shown, &fixture, &default_profile, logs, &origin, &endpoint)?;
        let shown_pid = owned.process.0.pid;
        assert_ne!(shown_pid, pid);
        assert_eq!(shown["project"], opened["project"]);
        assert!(shown["waited_ms"].is_u64());
        let mut closed = shown["closed"].clone();
        let saved = closed["result"]["saved"].take();
        assert_eq!(
            closed,
            json!({"pid":pid,"port":port,"project_id":fixture.project_id(),
            "result":{"state":"exited","exit_code":0,"saved":null,"removed_auto_saves":[]}})
        );
        assert!(
            saved[0]["changed_files"]
                .as_array()
                .unwrap()
                .contains(&json!(EnginePath::plain(&layer.canonicalize()?))),
            "{saved}"
        );
        assert!(fs::read_to_string(&layer)?.contains(name));
        for (operation, code) in [
            ("open", "external-workbench"),
            ("status", "workbench-not-open"),
            ("show", "external-workbench"),
        ] {
            let refusal = b.workbench(operation, &gproj, LIMIT)?;
            assert_eq!(refusal["code"], code, "{refusal}");
            assert!(
                refusal["message"]
                    .as_str()
                    .unwrap()
                    .contains(&format!("PID {shown_pid}"))
            );
        }
        Some(owned)
    };
    let mut third = Agent::proxy(&endpoint)?;
    third.initialize(Instant::now())?;
    third.folder_refused(
        &EnginePath::plain(&missions_path),
        &core_folder,
        &core_gproj,
        successor,
    )?;
    let departure = Instant::now();
    b.close()?;
    third.close()?;
    assert!(!Process::exited(&core_wb.0.handle, Duration::from_secs(3))?);
    assert!(Process::exited(
        &core_wb.0.handle,
        Duration::from_secs(120)
    )?);
    assert!(departure.elapsed() >= Duration::from_secs(30));
    assert!(Process::exited(&owner.handle, LIMIT)?);
    let events = Process::log(&endpoint)?;
    let shows: Vec<_> = events
        .iter()
        .filter(|e| e["message"] == "workbench shown")
        .collect();
    if let Some(shown) = &mut shown_workbench {
        assert!(!Process::exited(&shown.process.0.handle, Duration::ZERO)?);
        assert_eq!(
            shows,
            [
                &json!({"message":"workbench shown","gproj":gproj,"pid":shown.process.0.pid,"session":session})
            ]
        );
        shown.finish()?;
        println!(
            "Default profile free. The shown Workbench survived the proxies and host. The suite terminated it and removed its log folder."
        );
    } else {
        assert!(shows.is_empty());
    }
    assert!(events.iter().any(|event| event["message"] == "tool call"
        && event["tool"] == "workbench"
        && event["operation"] == "selection_set"
        && event["state"] == "selected"));
    let takeovers: Vec<_> = events
        .iter()
        .filter(|e| e["message"] == "workbench takeover")
        .collect();
    assert_eq!(takeovers.len(), 1);
    let takeover = takeovers[0];
    assert_eq!(takeover["pid"], core_pid);
    assert_eq!(takeover["gproj"], core_gproj);
    for (field, identity) in [("from_session", holder), ("to_session", successor)] {
        assert!(identity.ends_with(&format!("(session {})", takeover[field].as_str().unwrap())));
    }
    let closes: Vec<_> = events
        .iter()
        .filter(|e| e["message"] == "workbench host close")
        .collect();
    assert_eq!(closes.len(), 1);
    assert_eq!(closes[0]["gproj"], core_gproj);
    assert_eq!(closes[0]["pid"], core_pid);
    let receipt: Value = serde_json::from_str(closes[0]["result"].as_str().unwrap())?;
    assert_eq!(
        receipt,
        json!({"pid":core_pid, "port":core_port, "project_id":core,
        "result":{"state":"exited","exit_code":0,"saved":[],"removed_auto_saves":[]}})
    );
    for message in ["workbench opened", "workbench closed", "workbench exited"] {
        assert_eq!(
            events
                .iter()
                .filter(|e| e["message"] == message && e["pid"] == pid && e["gproj"] == gproj)
                .count(),
            1
        );
    }
    let root = duct_ops_enfusion::state::directory()?
        .join("profiles")
        .canonicalize()?;
    for profile in [&profile, &core_profile] {
        let sessions = SessionLog::enumerate(profile)?;
        let sessions: Vec<_> = sessions
            .iter()
            .filter(|s| s.session_dir().starts_with(profile.join("logs")))
            .collect();
        assert_eq!(
            sessions.len(),
            1,
            "one engine launch in the scratch profile"
        );
        for line in fs::read_to_string(sessions[0].console_log())?
            .lines()
            .filter(|line| line.contains("(W):") || line.contains("(E):"))
        {
            println!("{line}");
        }
    }
    for profile in [profile, core_profile, missions_profile] {
        let scratch = profile.canonicalize()?;
        assert_eq!(scratch.parent(), Some(root.as_path()));
        fs::remove_dir_all(scratch)?;
    }
    println!(
        "Assets {pid}:{port} and Core {core_pid}:{core_port} ran together. {holder} handed both to {successor}. The host closed Core."
    );
    Ok(())
}
