//! duct-ops - Live CLI suite
//! =========================

#![cfg(windows)]
#![expect(
    clippy::indexing_slicing,
    clippy::panic_in_result_fn,
    clippy::print_stderr,
    reason = "live tests propagate host errors, assert JSON fields by name and log each command's output"
)]

use std::{
    error::Error,
    fmt::Write as _,
    fs,
    io::{self, Read},
    net::{Ipv4Addr, TcpListener},
    num::NonZeroU16,
    path::{Path, PathBuf},
    process::{Child, Command, Output, Stdio},
    sync::mpsc,
    thread,
    time::{Duration, Instant},
};

use enfusion_logistics::{
    Acquire, AddonStore, ByteSize, CliParamsReport, EffectiveProfile, EndpointConfig, EngineRole,
    GameProcessKind, Installation, LaunchOrigin, LiveProcess, ProcessState, ProjectRef,
    WorkbenchEndpoints,
    launch::{
        EnginePath, LaunchId, find_run,
        runtime::{RunningRun, host},
        workbench::WorkbenchSession,
    },
    testkit::{
        fixtures::{self, ScratchFixture},
        live_enabled,
    },
};
use serde_json::{Value, json};
use sha2::{Digest as _, Sha256};

type TestResult<T = ()> = Result<T, Box<dyn Error>>;
const WORKSHOP_ID: &str = "5614E482B37103E5"; // Bohemia Interactive's Sample Mod - Modded Script

fn cli(command: &str) -> io::Result<Output> {
    Command::new(env!("CARGO_BIN_EXE_duct-ops"))
        .args(["status", command])
        .output()
}

fn result(command: &str, state: &str, output: &Output) -> TestResult<Value> {
    let stdout = std::str::from_utf8(&output.stdout)?;
    let stderr = String::from_utf8_lossy(&output.stderr);
    eprintln!(
        "{command}: exit={:?} stdout={} stderr={stderr}",
        output.status.code(),
        stdout.trim_end()
    );
    assert_eq!(output.status.code(), Some(i32::from(state == "refused")));
    let report: Value = serde_json::from_str(stdout)?;
    assert_eq!(report["state"], state);
    Ok(report)
}

fn observe_listening_workbench(run: &mut RunningRun, port: NonZeroU16) -> TestResult<Output> {
    let start = Instant::now();
    loop {
        if host::tcp_listeners()?
            .iter()
            .any(|row| row.pid == Some(run.pid()) && row.port == port && row.loopback_reachable)
        {
            return Ok(cli("host")?);
        }
        if !matches!(run.state()?, ProcessState::Running)
            || start.elapsed() >= Duration::from_secs(120)
        {
            return Err(format!("Workbench {} did not listen on {port}", run.pid()).into());
        }
        thread::sleep(Duration::from_millis(250));
    }
}

#[test]
#[ignore = "starts one Workbench on the runner's private desktop with DUCT_TALE_RUN_LIVE_WORKBENCH=1"]
fn status_host_and_logs() -> TestResult {
    if !live_enabled() {
        return Ok(());
    }
    let fixture = ScratchFixture::install_with_companions(
        "ops",
        fixtures::ASSETS_PROJECT_ID,
        &fixtures::ASSETS_DEPENDENCIES,
    )?;
    let scratch = tempfile::Builder::new().prefix("dt-ops-").tempdir()?;
    let profile = scratch.path().join("workbench");
    fs::create_dir(&profile)?;
    let plan = AddonStore::discover()?.prepare_in_profile(
        EngineRole::Workbench,
        ProjectRef::Gproj(fixture.gproj().to_path_buf()),
        Acquire::Refuse,
        profile.clone(),
    )?;
    let listener = TcpListener::bind((Ipv4Addr::LOCALHOST, 0))?;
    let port = NonZeroU16::new(listener.local_addr()?.port()).ok_or("OS assigned port zero")?;
    let endpoints = WorkbenchEndpoints::new(
        EndpointConfig::EnabledOnPort(port),
        EndpointConfig::Disabled,
    )?;
    drop(listener);
    let (launch, mut run) =
        WorkbenchSession::new(&plan, LaunchOrigin::library("duct-ops-live-test")?)?
            .with_endpoints(endpoints)
            .run_held()?;
    let pid = run.pid();
    let output = observe_listening_workbench(&mut run, port);
    let logs = observe_log_commands(&profile, &launch.console_log, fixture.project_dir());
    run.stop_force()?;
    let report = result("status host", "observed", &output?)?;
    let stamp = report["observed_at"]
        .as_str()
        .ok_or("missing observation time")?;
    let _: jiff::Timestamp = stamp.parse()?;
    assert_eq!(stamp.len(), 24);
    assert!(stamp.ends_with('Z'));
    let instance = report["workbench"]["instances"]
        .as_array()
        .ok_or("missing Workbench inventory")?
        .iter()
        .find(|row| row["pid"] == json!(pid))
        .ok_or("missing owned Workbench PID")?;
    assert_eq!(instance["target"], "workbench");
    assert_eq!(
        instance["image"],
        plan.executable()
            .file_name()
            .and_then(|name| name.to_str())
            .ok_or("missing executable name")?
    );
    assert_eq!(instance["parent_pid"], std::process::id());
    assert_eq!(instance["origin"], "library");
    assert_eq!(instance["gproj"], EnginePath::plain(fixture.gproj()));
    assert_eq!(
        instance["profile"],
        json!({"kind":"explicit", "path":EnginePath::plain(&profile), "absolute":true})
    );
    assert_eq!(
        instance["endpoint"],
        json!({"net_api":{"state":"serving","port":port}, "lsp":{"state":"disabled"}})
    );
    let (line, outputs) = logs?;
    check_log_commands(&launch.console_log, &launch.launch_id, line, &outputs)
}

fn observe_log_commands(
    profile: &Path,
    console: &Path,
    unrelated: &Path,
) -> TestResult<(usize, [Output; 5])> {
    let params = CliParamsReport::parse(&fs::read_to_string(console)?);
    let line = params
        .invocations
        .first()
        .ok_or("missing Workbench command line")?
        .line_number;
    let log_command = |name, args: &[&str]| {
        Command::new(env!("CARGO_BIN_EXE_duct-ops"))
            .current_dir(profile)
            .args(["logs", name])
            .args(args)
            .output()
    };
    let selected = ["--profile", "workbench=.", "--profile", "workbench=."];
    let other_profile = format!("workbench={}", EnginePath::plain(unrelated));
    let console = fs::canonicalize(console)?;
    let relative = console.strip_prefix(fs::canonicalize(profile)?)?;
    let outputs = [
        log_command("list", &selected)?,
        log_command("list", &["--max-sessions", "100"])?,
        log_command(
            "scan",
            &[
                "--profile",
                "workbench=.",
                "--levels",
                "info",
                "--pattern",
                "ENGINE",
                "--max-entries",
                "3",
            ],
        )?,
        log_command(
            "read",
            &[
                "--profile",
                "workbench=.",
                "--path",
                relative.to_str().ok_or("invalid log path")?,
                "--signatures-only",
                "--pattern",
                "cLi PaRaMs:",
                "--from-line",
                &line.to_string(),
                "--max-lines",
                "2",
            ],
        )?,
        log_command(
            "read",
            &[
                "--profile",
                &other_profile,
                "--path",
                relative.to_str().ok_or("invalid log path")?,
            ],
        )?,
    ];
    Ok((line, outputs))
}

fn check_log_commands(
    console: &Path,
    launch_id: &str,
    line: usize,
    outputs: &[Output; 5],
) -> TestResult {
    let [list, discovered, scan, read, refusal] = outputs;
    let console = EnginePath::plain(console);
    let owned = |report: &Value| {
        report["sessions"]
            .as_array()
            .and_then(|rows| {
                rows.iter().position(|row| {
                    row["role"] == "workbench" && row["console_log"]["path"] == console
                })
            })
            .ok_or("missing owned log session")
    };
    let listed = result("logs list --profile", "listed", list)?;
    assert_eq!(listed["total_sessions"], 1);
    let discovered = result("logs list (discovered)", "listed", discovered)?;
    for report in [listed, discovered] {
        let session = &report["sessions"][owned(&report)?];
        assert_eq!(session["console_log"]["status"], "scanned");
        assert!(
            session["console_log"]["line_count"]
                .as_u64()
                .is_some_and(|n| n > 0)
        );
        assert_eq!(
            session["error_log"]["path"],
            EnginePath::plain(&Path::new(&console).with_file_name("error.log"))
        );
    }
    let report = result("logs scan", "scanned", scan)?;
    let entries = report["sessions"][owned(&report)?]["entries"]
        .as_array()
        .ok_or("missing scanned entries")?;
    assert_eq!(entries.len(), 3);
    assert!(
        entries
            .iter()
            .any(|e| e["level"] == "info" && e.get("signal").is_none())
    );
    assert!(entries.iter().all(|e| {
        e["line"]
            .as_str()
            .is_some_and(|s| s.to_uppercase().contains("ENGINE"))
    }));
    assert_eq!(
        report["total_entries"]
            .as_u64()
            .and_then(|n| n.checked_sub(3)),
        report["omitted_entries"].as_u64()
    );
    let report = result("logs read", "retrieved", read)?;
    assert_eq!(report["role"], "workbench");
    assert_eq!(report["log"]["path"], console);
    assert_eq!(report["log"]["status"], "scanned");
    assert_eq!(report["from_line"], line);
    assert_eq!(report["scanned_line_count"], 2);
    assert_eq!(report["next_line"], line.saturating_add(2));
    assert_eq!(report["entries"].as_array().map(Vec::len), Some(1));
    let entry = &report["entries"][0];
    assert_eq!(entry["log"], "console");
    assert_eq!(entry["line_number"], line);
    assert_eq!(entry["signal"], "cli_params");
    let text = entry["line"]
        .as_str()
        .ok_or("missing redacted command line")?;
    assert!(text.contains("[REDACTED]") && !text.contains(launch_id));
    let report = result("logs read (outside sources)", "refused", refusal)?;
    assert_eq!(report["code"], "artifact-not-discovered");
    Ok(())
}

#[test]
#[ignore = "reads the host Steam installation with DUCT_TALE_RUN_LIVE_WORKBENCH=1"]
fn status_installation() -> TestResult {
    if !live_enabled() {
        return Ok(());
    }
    let report = result("status installation", "resolved", &cli("installation")?)?;
    let installation = Installation::resolve()?;
    for (name, role) in [
        ("game", EngineRole::Game),
        ("server", EngineRole::Dedicated),
        ("workbench", EngineRole::Workbench),
    ] {
        let detail = installation.detail(role);
        let app_id = detail.app_id();
        let slot = &report[name];
        let role = match detail.resolved() {
            Ok(role) => role,
            Err(cause) => {
                assert_eq!(slot, &json!({"app_id":app_id, "message":cause.to_string()}));
                continue;
            }
        };
        let mut expected = json!({
            "app_id":app_id,
            "install_dir":EnginePath::plain(role.install_dir()),
            "path":EnginePath::plain(role.path()),
            "build":role.build().ok().map(|signal| json!({"scheme":signal.scheme(),"value":signal.value()})),
            "version":role.version().ok().flatten().and_then(|v| v.product_version.as_deref()),
        });
        if let Some(addons) = role.addons_dir() {
            expected["addons_dir"] = json!(EnginePath::plain(addons));
        }
        let failures: Vec<_> = role
            .build()
            .err()
            .map(ToString::to_string)
            .into_iter()
            .chain(role.version().err().map(ToString::to_string))
            .collect();
        if !failures.is_empty() {
            expected["detail_failures"] = json!(failures);
        }
        assert_eq!(slot, &expected, "{name} installation");
    }
    let mut diagnostics = Vec::new();
    for diagnostic in installation.install_diagnostics() {
        let mut expected = serde_json::to_value(diagnostic)?;
        if let Some(path) = &diagnostic.path {
            expected["path"] = json!(EnginePath::plain(path));
        }
        diagnostics.push(expected);
    }
    assert_eq!(
        report.get("install_diagnostics"),
        (!diagnostics.is_empty())
            .then(|| json!(diagnostics))
            .as_ref()
    );
    Ok(())
}

fn addon_command(cwd: &Path, name: &str, args: &[&str]) -> Command {
    let mut command = Command::new(env!("CARGO_BIN_EXE_duct-ops"));
    command.current_dir(cwd).args(["addons", name]).args(args);
    command
}

fn addon_result(cwd: &Path, name: &str, args: &[&str], state: &str) -> TestResult<Value> {
    result(
        &format!("addons {name}"),
        state,
        &addon_command(cwd, name, args).output()?,
    )
}

#[test]
#[ignore = "reads a scratch project and host add-on roots through the live runner"]
fn addons_for_project() -> TestResult {
    if !live_enabled() {
        return Ok(());
    }
    let fixture = ScratchFixture::install_with_companions(
        "ops-deps",
        fixtures::ASSETS_PROJECT_ID,
        &fixtures::ASSETS_DEPENDENCIES,
    )?;
    let report = addon_result(
        fixture.project_dir(),
        "for-project",
        &["--gproj", "DuctFixtureAssets.gproj", "--addon-dir", ".."],
        "resolved",
    )?;
    let base = "58D0FB3206B6F859";
    let core = "AEF5CA82948186C8";
    assert_eq!(report["id"], fixtures::ASSETS_PROJECT_ID);
    assert_eq!(report["guid"], fixtures::ASSETS_ADDON_GUID);
    assert_eq!(report["declared_dependencies"], json!([base, core]));
    let core_dir = fixture.addons_root().join(fixtures::CORE_PROJECT_ID);
    let resolved = report["resolved_dependencies"]
        .as_array()
        .ok_or("missing dependencies")?;
    assert!(resolved.contains(&json!({"guid":core, "source":"gproj", "path":EnginePath::plain(&fs::canonicalize(core_dir)?)})));
    let findings = report["findings"].as_array().ok_or("missing findings")?;
    assert!(
        resolved.iter().any(|dep| dep["guid"] == base)
            || findings.iter().any(|f| f["guid"] == base
                && matches!(f["kind"].as_str(), Some("ambiguous" | "missing")))
    );
    assert_eq!(report["blocked"], !findings.is_empty());
    Ok(())
}

fn observe_downloader(command: &mut Child) -> io::Result<Option<LiveProcess>> {
    loop {
        let server = host::live_processes()?.into_iter().find(|p| {
            p.is_dedicated_server() && p.parent_pid.is_some_and(|pid| pid.get() == command.id())
        });
        if server.is_some() || command.try_wait()?.is_some() {
            return Ok(server);
        }
        thread::sleep(Duration::from_millis(25));
    }
}

fn download_into(target: &Path) -> TestResult<Value> {
    let mut command = addon_command(
        target,
        "download",
        &["--mod-id", WORKSHOP_ID, "--target-directory", "."],
    )
    .stdout(Stdio::piped())
    .stderr(Stdio::piped())
    .spawn()?;
    let observed = observe_downloader(&mut command);
    let output = command.wait_with_output()?;
    let observed = observed?;
    if let Some(server) = &observed {
        assert!(
            !host::live_processes()?.contains(server),
            "downloader child is still running"
        );
        eprintln!(
            "download child {} {} ended, parent {:?}",
            server.image, server.pid, server.parent_pid
        );
    }
    let report = result("addons download", "complete", &output)?;
    assert!(
        observed.is_some(),
        "never observed the downloader's dedicated-server child"
    );
    assert_eq!(report["process_started"], true);
    assert_eq!(
        report["download_directory"],
        EnginePath::plain(&fs::canonicalize(target)?)
    );
    assert_eq!(report["requested"], json!([{"id":WORKSHOP_ID}]));
    assert_eq!(report["pending"], json!([]));
    assert!(report.get("message").is_none() && report.get("artifacts").is_none());
    Ok(report)
}

fn listed_addon(report: &Value) -> TestResult<Option<&Value>> {
    Ok(report["addons"]
        .as_array()
        .ok_or("missing installed list")?
        .iter()
        .find(|entry| entry["id"] == WORKSHOP_ID))
}

fn listed_scratch_copy<'a>(
    report: &'a Value,
    path: &Value,
    also_on_host: bool,
) -> TestResult<Option<&'a Value>> {
    let Some(entry) = listed_addon(report)? else {
        return Ok(None);
    };
    if let Some(locations) = entry.get("locations") {
        return Ok(locations
            .as_array()
            .ok_or("missing locations")?
            .iter()
            .find(|copy| &copy["path"] == path));
    }
    // A single-copy entry omits its path. The empty-scratch scan identifies a host copy.
    Ok((!also_on_host).then_some(entry))
}

fn check_extraction(report: &Value, root: &Path, source: &Path) -> TestResult {
    assert_eq!(report["id"], WORKSHOP_ID);
    assert_eq!(report["source"], EnginePath::plain(source));
    assert_eq!(report["root"], EnginePath::plain(&fs::canonicalize(root)?));
    let mut directories = vec![root.to_owned()];
    let mut sizes = Vec::new();
    while let Some(directory) = directories.pop() {
        for entry in fs::read_dir(directory)? {
            let entry = entry?;
            let metadata = entry.metadata()?;
            if metadata.is_dir() {
                directories.push(entry.path());
            } else {
                sizes.push(metadata.len());
            }
        }
    }
    assert_eq!(report["file_count"], sizes.len());
    let total_bytes = sizes.into_iter().sum();
    assert!(total_bytes > 0, "the extracted fixture must contain data");
    assert_eq!(
        report["total_bytes"],
        ByteSize::b(total_bytes).display().si().to_string()
    );
    Ok(())
}

fn check_workshop_catalog(target: &Path, copy: &Value) -> TestResult {
    let info = addon_result(
        target,
        "info",
        &["--mod-id", WORKSHOP_ID, "--addon-dir", "addons"],
        "found",
    )?;
    assert_eq!(info["metadata"]["id"], WORKSHOP_ID);
    assert_eq!(info["metadata"]["current_version"], copy["version"]);
    assert!(
        info["installed"]
            .as_array()
            .ok_or("missing installed copies")?
            .contains(copy)
    );
    let version = copy["version"].as_str().ok_or("missing copy version")?;
    let pinned = addon_result(
        target,
        "info",
        &["--mod-id", WORKSHOP_ID, "--version", version],
        "found",
    )?;
    assert_eq!(pinned["metadata"]["requested_version"], copy["version"]);
    let name = info["metadata"]["name"]
        .as_str()
        .ok_or("missing Workshop name")?;
    let search = addon_result(target, "search", &["--text", name], "found")?;
    assert!(
        search["results"]
            .as_array()
            .ok_or("missing search hits")?
            .iter()
            .any(|hit| hit["id"] == WORKSHOP_ID)
    );
    Ok(())
}

#[test]
#[ignore = "downloads, inspects, extracts and removes one Workshop add-on under fresh scratch roots"]
fn addons_workshop() -> TestResult {
    if !live_enabled() {
        return Ok(());
    }
    let download = tempfile::Builder::new()
        .prefix("dt-ops-download-")
        .tempdir()?;
    let unpack = tempfile::Builder::new()
        .prefix("dt-ops-unpack-")
        .tempdir()?;
    let target = download.path();
    let root = target.join("addons");
    fs::create_dir(&root)?;
    let scan = ["--addon-dir", "addons"];
    let before = addon_result(target, "installed", &scan, "listed")?;
    let also_on_host = listed_addon(&before)?.is_some();
    let acquired = download_into(target)?;
    let copy = &acquired["arrived"][0];
    let copy_path = Path::new(copy["path"].as_str().ok_or("missing download path")?);
    let canonical_copy = fs::canonicalize(copy_path)?;
    assert_eq!(
        canonical_copy.parent(),
        Some(fs::canonicalize(&root)?.as_path())
    );
    assert_eq!(acquired["installed"], json!([copy]));
    assert_eq!(
        acquired["resolved"],
        json!([{"id":WORKSHOP_ID, "version":copy["version"]}])
    );

    let listed = addon_result(target, "installed", &scan, "listed")?;
    let listed_copy = listed_scratch_copy(&listed, &copy["path"], also_on_host)?
        .ok_or("scratch copy missing from installed list")?;
    for field in ["name", "version", "corrupted", "dependencies"] {
        assert_eq!(listed_copy[field], copy[field], "{field}");
    }
    check_workshop_catalog(target, copy)?;

    let destination = unpack.path().join("extracted");
    let unpack_args = [
        "--mod-id",
        WORKSHOP_ID,
        "--addon-dir",
        "addons",
        "--path",
        copy_path.to_str().ok_or("invalid copy path")?,
        "--target-directory",
        destination.to_str().ok_or("invalid extraction path")?,
    ];
    let extracted = addon_result(target, "unpack", &unpack_args, "extracted")?;
    check_extraction(&extracted, &destination, &canonical_copy)?;
    let refusal = addon_result(target, "unpack", &unpack_args, "refused")?;
    assert_eq!(refusal["code"], "destination-exists");
    let remove_args = [
        "--mod-id",
        WORKSHOP_ID,
        "--addon-dir",
        "addons",
        "--root",
        "addons",
    ];
    let removed = addon_result(target, "remove", &remove_args, "removed")?;
    assert_eq!(removed["id"], WORKSHOP_ID);
    assert_eq!(
        removed["outcomes"],
        json!([{"path":copy["path"], "state":"removed"}])
    );
    assert!(!copy_path.try_exists()?);
    let after = addon_result(target, "installed", &scan, "listed")?;
    assert!(listed_scratch_copy(&after, &copy["path"], also_on_host)?.is_none());
    let absent = addon_result(target, "remove", &remove_args, "not_installed")?;
    assert_eq!(absent["outcomes"], json!([]));
    Ok(())
}

#[test]
#[ignore = "checks CLI usage errors and the Workshop query refusal through the live runner"]
fn addons_invalid_arguments() -> TestResult {
    if !live_enabled() {
        return Ok(());
    }
    let cwd = std::env::current_dir()?;
    for (name, args) in [
        ("info", vec!["--mod-id", "ABC"]),
        ("info", vec!["--mod-id", WORKSHOP_ID, "--version", " 1"]),
        ("for-project", vec!["--gproj", ""]),
        ("for-project", vec![]),
        ("search", vec!["--page", "0"]),
    ] {
        let output = addon_command(&cwd, name, &args).output()?;
        assert_eq!(output.status.code(), Some(2), "{name} {args:?}");
        assert!(output.stdout.is_empty() && !output.stderr.is_empty());
    }
    let refusal = addon_result(&cwd, "search", &["--tag", " "], "refused")?;
    assert_eq!(refusal["code"], "workshop-request-failed");
    assert!(
        refusal["message"]
            .as_str()
            .is_some_and(|m| m.ends_with("a tag is empty"))
    );
    Ok(())
}

#[test]
#[ignore = "fetches Bohemia's scripts and prepares the installed game's source corpus"]
fn search_prepare() -> TestResult {
    if !live_enabled() {
        return Ok(());
    }
    let local = std::env::var_os("LOCALAPPDATA").ok_or("LOCALAPPDATA is missing")?;
    let sources = Path::new(&local).join("duct-tale-enfusion/source-corpus/sources");
    for run in 1..=2 {
        let start = Instant::now();
        let output = Command::new(env!("CARGO_BIN_EXE_duct-ops"))
            .args(["search", "prepare"])
            .output()?;
        let elapsed = start.elapsed();
        let stdout = std::str::from_utf8(&output.stdout)?;
        let stderr = String::from_utf8_lossy(&output.stderr);
        eprintln!(
            "search prepare run {run} ({elapsed:.3?}): {} stderr={stderr}",
            stdout.trim_end()
        );
        assert_eq!(output.status.code(), Some(0));
        assert!(stderr.is_empty());
        let report: Value = serde_json::from_str(stdout)?;
        assert!(
            report["state"] == "reused" || (run == 1 && report["state"] == "built"),
            "unexpected state on run {run}: {}",
            report["state"]
        );
        // Bohemia's repository can be ahead of the installed game.
        let commit = Command::new("git")
            .current_dir(sources.join("repository"))
            .args(["show", "-s", "--format=%B", "HEAD"])
            .output()?;
        assert!(
            commit.status.success(),
            "{}",
            String::from_utf8_lossy(&commit.stderr)
        );
        assert_eq!(
            report["corpus_identity"],
            std::str::from_utf8(&commit.stdout)?.trim_end()
        );
        let stamp = report["checked_at"].as_str().ok_or("missing check time")?;
        let _: jiff::Timestamp = stamp.parse()?;
        assert!(stamp.len() == 24 && stamp.ends_with('Z'));
        for (field, directory) in [
            ("bohemia_repository", "repository"),
            ("extracted_pak_repository", "generation"),
        ] {
            let root = report["source_roots"][field].as_str().ok_or(field)?;
            let expected = fs::canonicalize(sources.join(directory))?;
            assert_eq!(root, EnginePath::plain(&expected));
            let git = Command::new("git")
                .current_dir(root)
                .args(["rev-parse", "--show-toplevel"])
                .output()?;
            assert!(
                git.status.success(),
                "{}",
                String::from_utf8_lossy(&git.stderr)
            );
            assert_eq!(
                fs::canonicalize(std::str::from_utf8(&git.stdout)?.trim_end())?,
                expected
            );
        }
    }
    Ok(())
}

#[test]
#[ignore = "checks log argument parsing through the live runner"]
fn logs_invalid_arguments() -> TestResult {
    if !live_enabled() {
        return Ok(());
    }
    for args in [
        &["list", "--profile", "client=."][..],
        &["list", "--profile", "workbench="],
        &["list", "--max-sessions", "0"],
        &["list", "--max-sessions", "101"],
        &["scan", "--max-entries", "1001"],
        &["scan", "--levels", "info,info"],
        &["scan", "--levels", "warning", "--signatures-only"],
        &["scan", "--pattern", ""],
        &["read", "--path", "console.log", "--from-line", "0"],
        &["read", "--path", "console.log", "--max-lines", "1001"],
    ] {
        let output = Command::new(env!("CARGO_BIN_EXE_duct-ops"))
            .arg("logs")
            .args(args)
            .output()?;
        assert_eq!(output.status.code(), Some(2), "{args:?}");
        assert!(output.stdout.is_empty() && !output.stderr.is_empty());
    }
    Ok(())
}

/// `ScratchFixture` owns a unique project. Its role profile also identifies the child
/// for cleanup if the start command emits a malformed report.
struct GameRun {
    profile: PathBuf,
    kind: GameProcessKind,
    role: &'static str,
}

impl GameRun {
    fn new(role: &'static str, fixture: &ScratchFixture) -> TestResult<Self> {
        let canonical = fs::canonicalize(fixture.gproj())?;
        let key = canonical
            .to_str()
            .ok_or("non-Unicode fixture path")?
            .to_lowercase();
        let mut digest = String::new();
        for byte in Sha256::digest(key) {
            let _ = write!(digest, "{byte:02x}");
        }
        let profile = AddonStore::platform_state_dir()?
            .join("duct-tale-enfusion")
            .join("profiles")
            .join(format!("{role}-{digest}"));
        assert!(!profile.try_exists()?, "fixture profile must be fresh");
        let kind = if role == "dedicated" {
            GameProcessKind::DedicatedServer
        } else {
            GameProcessKind::Client
        };
        Ok(Self {
            profile,
            kind,
            role,
        })
    }

    fn stop(&self, role: &str, id: &str) -> io::Result<Output> {
        Command::new(env!("CARGO_BIN_EXE_duct-ops"))
            .args(["game", role, "stop", "--launch-id", id, "--profile"])
            .arg(&self.profile)
            .output()
    }

    fn cleanup(&self) -> TestResult {
        if !self.profile.try_exists()? {
            return Ok(());
        }
        let profile = fs::canonicalize(&self.profile)?;
        for row in host::engine_processes()? {
            if row.process.game_kind() != Some(self.kind) {
                continue;
            }
            let Some(evidence) = row.evidence else {
                continue;
            };
            if let EffectiveProfile::Explicit(dir) = evidence.profile
                && fs::canonicalize(dir).is_ok_and(|path| path == profile)
            {
                let id = LaunchId::parse(
                    evidence
                        .markers
                        .launch_id
                        .ok_or("missing fixture launch ID")?,
                )?;
                let pid = row.process.pid;
                let created = host::process_creation_time(pid)
                    .ok_or("fixture process creation time unavailable")?;
                let _pin = host::ProcessExitWatch::attach(pid, created)?;
                let found = find_run(&id, &self.profile)?;
                let [only] = found.live.as_slice() else {
                    return Err("fixture launch ID is ambiguous or gone".into());
                };
                if only.process.pid != pid {
                    return Err("fixture process identity changed".into());
                }
                host::stop_game_pid(pid, self.kind)?;
            }
        }
        Ok(())
    }
}

impl Drop for GameRun {
    fn drop(&mut self) {
        if let Err(cause) = self.cleanup() {
            eprintln!("{} fixture cleanup failed: {cause}", self.role);
        }
    }
}

const BASE_MISSION: &str = "{ECC61978EDCC2B5A}Missions/23_Campaign.conf";

fn game_lifecycle(role: &'static str) -> TestResult {
    let fixture = ScratchFixture::install_with_companions(
        "ops-game",
        fixtures::ASSETS_PROJECT_ID,
        &fixtures::ASSETS_DEPENDENCIES,
    )?;
    let run = GameRun::new(role, &fixture)?;
    let mut start = Command::new(env!("CARGO_BIN_EXE_duct-ops"));
    start
        .args(["game", role, "start", "--gproj"])
        .arg(fixture.gproj())
        .args(["--mission", BASE_MISSION]);
    let target = if run.kind == GameProcessKind::Client {
        require_service_station()?;
        start.arg("--no-sound");
        "game_client"
    } else {
        "dedicated_server"
    };
    let (parent, output) = collect_start(&mut start)?;
    let started = result(&format!("game {role} start"), "started", &output)?;
    let id = started["launch_id"].as_str().ok_or("missing launch ID")?;
    let token = LaunchId::parse(id)?;
    assert_eq!(started["profile"], EnginePath::plain(&run.profile));
    assert_eq!(started["mission"], BASE_MISSION);
    assert_eq!(started["project"]["guid"], fixtures::ASSETS_ADDON_GUID);
    assert_eq!(
        fs::canonicalize(
            started["project"]["gproj"]
                .as_str()
                .ok_or("missing project path")?
        )?,
        fs::canonicalize(fixture.gproj())?
    );
    assert!(started["waited_ms"].is_u64());
    let attached = find_run(&token, &run.profile)?;
    let [engine] = attached.live.as_slice() else {
        return Err("expected one live fixture launch after CLI exit".into());
    };
    let pid = engine.process.pid;
    assert_eq!(started["pid"], json!(pid));
    assert_eq!(
        engine.process.parent_pid.map(std::num::NonZeroU32::get),
        Some(parent)
    );
    let console = attached
        .console_log
        .ok_or("missing attributed console.log")?;
    let after_exit = fs::metadata(&console)?.len();
    if run.kind == GameProcessKind::Client {
        assert!(
            engine
                .evidence
                .as_ref()
                .ok_or("missing engine argv")?
                .redacted_arguments()
                .iter()
                .any(|arg| arg == "-noSound")
        );
        assert!(started.get("bind_port").is_none());
    } else {
        assert!(
            started["bind_port"]
                .as_u64()
                .is_some_and(|port| (1..=65535).contains(&port))
        );
        let wrong = result(
            "game standalone stop on dedicated",
            "refused",
            &run.stop("standalone", id)?,
        )?;
        assert_eq!(wrong["code"], "process-role-mismatch");
    }
    check_running_game(target, pid, &run.profile, &console)?;
    check_log_growth(role, &console, after_exit)?;
    let stopped = result(
        &format!("game {role} stop"),
        "stopped",
        &run.stop(role, id)?,
    )?;
    assert_eq!(stopped["pid"], json!(pid));
    match stopped["outcome"].as_str() {
        Some("closed_gracefully" | "ended_concurrently") => assert!(stopped["waited_ms"].is_u64()),
        Some("force_killed") => assert!(stopped.get("waited_ms").is_none()),
        _ => return Err("unexpected stop outcome".into()),
    }
    let live = find_run(&token, &run.profile)?.live;
    assert!(live.is_empty(), "fixture launch is still running: {live:?}");
    result(
        &format!("game {role} stop again"),
        "already_stopped",
        &run.stop(role, id)?,
    )?;
    fs::remove_dir_all(&run.profile)?;
    Ok(())
}

fn check_running_game(
    target: &str,
    pid: std::num::NonZeroU32,
    profile: &Path,
    console: &Path,
) -> TestResult {
    let status = result("status host", "observed", &cli("host")?)?;
    assert!(
        status["game"]["processes"]
            .as_array()
            .ok_or("missing game processes")?
            .iter()
            .any(|p| p["pid"] == json!(pid) && p["target"] == target && p["origin"] == "cli")
    );
    let listed = Command::new(env!("CARGO_BIN_EXE_duct-ops"))
        .args(["logs", "list", "--profile"])
        .arg(format!("{target}={}", EnginePath::plain(profile)))
        .output()?;
    let logs = result("logs list", "listed", &listed)?;
    assert!(
        logs["sessions"]
            .as_array()
            .ok_or("missing sessions")?
            .iter()
            .any(|s| s["console_log"]["path"] == EnginePath::plain(console))
    );
    Ok(())
}

fn collect_start(command: &mut Command) -> io::Result<(u32, Output)> {
    fn drain(mut pipe: impl Read + Send + 'static) -> mpsc::Receiver<io::Result<Vec<u8>>> {
        let (send, receive) = mpsc::channel();
        thread::spawn(move || {
            let mut bytes = Vec::new();
            let result = pipe.read_to_end(&mut bytes).map(|_| bytes);
            let _ = send.send(result);
        });
        receive
    }
    let mut child = command
        .stdout(Stdio::piped())
        .stderr(Stdio::piped())
        .spawn()?;
    let stdout = drain(
        child
            .stdout
            .take()
            .ok_or_else(|| io::Error::other("missing stdout pipe"))?,
    );
    let stderr = drain(
        child
            .stderr
            .take()
            .ok_or_else(|| io::Error::other("missing stderr pipe"))?,
    );
    let status = child.wait()?;
    // A leaked pipe must let the test unwind and stop its engine.
    let eof = |pipe: mpsc::Receiver<io::Result<Vec<u8>>>| {
        pipe.recv_timeout(Duration::from_secs(3))
            .map_err(io::Error::other)?
    };
    Ok((
        child.id(),
        Output {
            status,
            stdout: eof(stdout)?,
            stderr: eof(stderr)?,
        },
    ))
}

fn check_log_growth(role: &str, console: &Path, after_exit: u64) -> TestResult {
    let since = Instant::now();
    while fs::metadata(console)?.len() == after_exit && since.elapsed() < Duration::from_secs(20) {
        thread::sleep(Duration::from_millis(250));
    }
    let later = fs::metadata(console)?.len();
    assert!(
        later > after_exit,
        "{role} console did not grow after CLI exit"
    );
    eprintln!("{role} console bytes after start exited: {after_exit} -> {later}");
    Ok(())
}

fn require_service_station() -> TestResult {
    use windows_sys::Win32::System::StationsAndDesktops::{
        GetProcessWindowStation, GetUserObjectInformationW, UOI_NAME,
    };
    let mut name = [0_u16; 256];
    let mut needed = 0;
    let bytes = u32::try_from(size_of_val(&name))?;
    // SAFETY: Windows owns the returned station handle for this process.
    let handle = unsafe { GetProcessWindowStation() };
    // SAFETY: name and needed are writable for the duration of the query.
    if unsafe {
        GetUserObjectInformationW(
            handle,
            UOI_NAME,
            name.as_mut_ptr().cast(),
            bytes,
            &raw mut needed,
        )
    } == 0
    {
        return Err(io::Error::last_os_error().into());
    }
    let (name, _) = name.split_at(
        name.iter()
            .position(|unit| *unit == 0)
            .ok_or("unterminated station name")?,
    );
    let station = String::from_utf16(name)?;
    assert!(
        station.starts_with("Service-"),
        "client requires the non-interactive service station, found {station}"
    );
    eprintln!("muted client test station: {station}");
    Ok(())
}

#[test]
#[ignore = "launches two muted game clients in sequence on the service station"]
fn game_client_roles() -> TestResult {
    if !live_enabled() {
        return Ok(());
    }
    game_lifecycle("standalone")?;
    game_lifecycle("listen-server")
}

#[test]
#[ignore = "launches and stops a dedicated server"]
fn game_dedicated() -> TestResult {
    if !live_enabled() {
        return Ok(());
    }
    game_lifecycle("dedicated")
}

#[test]
#[ignore = "checks mission selection and game CLI argument errors"]
fn game_arguments() -> TestResult {
    if !live_enabled() {
        return Ok(());
    }
    let fixture = ScratchFixture::install_with_companions(
        "ops-missions",
        fixtures::MISSIONS_PROJECT_ID,
        &fixtures::MISSIONS_DEPENDENCIES,
    )?;
    let run = GameRun::new("dedicated", &fixture)?;
    let output = Command::new(env!("CARGO_BIN_EXE_duct-ops"))
        .args(["game", "dedicated", "start", "--gproj"])
        .arg(fixture.gproj())
        .output()?;
    let refused = result("game dedicated start without mission", "refused", &output)?;
    assert_eq!(refused["code"], "mission-ambiguous");
    let message = refused["message"]
        .as_str()
        .ok_or("missing ambiguity message")?
        .replace('\\', "/");
    for candidate in fixtures::MISSION_RELS {
        assert!(message.contains(candidate), "{message}");
    }
    assert!(!run.profile.try_exists()?);
    for args in [
        &["dedicated", "start"][..],
        &["dedicated", "start", "--gproj", "file.txt"],
        &[
            "dedicated",
            "start",
            "--gproj",
            "bad.gproj",
            "--timeout-ms",
            "4999",
        ],
        &[
            "dedicated",
            "start",
            "--gproj",
            "bad.gproj",
            "--timeout-ms",
            "600001",
        ],
        &[
            "dedicated",
            "start",
            "--gproj",
            "bad.gproj",
            "--mission",
            "",
        ],
        &["dedicated", "start", "--gproj", "bad.gproj", "--no-sound"],
        &["dedicated", "stop", "--launch-id", "bad", "--profile", "."],
        &["standalone", "stop"],
        &["listen-server", "stop", "--profile", "."],
    ] {
        let output = Command::new(env!("CARGO_BIN_EXE_duct-ops"))
            .arg("game")
            .args(args)
            .output()?;
        assert_eq!(output.status.code(), Some(2), "{args:?}");
        assert!(output.stdout.is_empty() && !output.stderr.is_empty());
    }
    Ok(())
}
