use super::*;
use std::{
    io,
    net::{Ipv4Addr, TcpListener},
    process::Stdio,
};

use clap::Parser;

use duct_ops_enfusion::{
    game::Script,
    state::{ProjectProfile, WorkbenchUse},
};
use enfusion_logistics::{
    Acquire, DEFAULT_NET_API_PORT, EndpointConfig, EngineRole, LaunchErr, LaunchOrigin,
    ProcessState, ProjectRef, StopErr, WorkbenchEndpoints,
    launch::{
        RunningRun, WorkbenchOptions, WorkbenchSession,
        arguments::{addons::Addons, scripting::VmErrorMode, workbench as wb},
        runtime::host,
        workbench::{ModuleLoad, ModuleOpen},
    },
};
use enfusion_workbench_client::{
    ADDON_DIR_NAME, HELPER_ADDON_GUID, ReadinessTier, ReadinessTiming, WorkbenchConnect, cli::Cli,
    install_helper,
};
use tokio::{io::AsyncWriteExt, process::Command};
use windows_sys::Win32::System::Threading::CREATE_NO_WINDOW;

pub struct ManagedWorkbench {
    run: RunningRun,
    connection: Connection,
    _checkout_locks: Vec<std::fs::File>,
}

#[derive(Clone)]
pub struct Connection {
    pub workbench: Arc<enfusion_workbench_client::Workbench>,
    pub console: PathBuf,
    pub plan: Arc<LaunchPlan>,
    project_id: String,
    pub port: NonZeroU16,
    pub start: Arc<WorkbenchStart>,
    pub creation_time: Option<u64>,
}

impl Connection {
    pub async fn execute_script(
        &self,
        launch: String,
        script: Script,
    ) -> Result<CallToolResult, WorkbenchErr> {
        let binding = self
            .workbench
            .observe_world_binding(Instant::now() + Duration::from_secs(10))
            .await
            .map_err(|e| WorkbenchErr::refused("world-binding-failed", e))?;
        if !binding.in_play_mode {
            return Err(WorkbenchErr::refused(
                "not-in-play",
                "Start Workbench Play before running a script.",
            ));
        }
        let id = LaunchId::parse(launch)
            .map_err(|e| WorkbenchErr::refused("script-target-unavailable", e))?;
        let console = self.console.clone();
        let outcome = task::spawn_blocking(move || script.execute(&id, &console))
            .await
            .map_err(|e| WorkbenchErr::refused("script-outcome-unknown", e))?
            .map_err(|e| WorkbenchErr::refused(e.code(), e))?;
        Ok(crate::tools::Tools::ops_report(json!(outcome)))
    }

    pub fn accepts(&self, addons: &Acquire) -> bool {
        match addons {
            Acquire::Refuse => true,
            Acquire::Update => false,
            Acquire::Exact(pins) => {
                let revisions = self.plan.addon_versions();
                pins.iter()
                    .all(|(id, version)| revisions.get(id) == Some(version))
            }
        }
    }
}

pub struct WorkbenchLaunch {
    pub plan: LaunchPlan,
    pub folders: Vec<PathBuf>,
    pub port: NonZeroU16,
}

pub struct ProjectSession<'plan> {
    pub session: WorkbenchSession<'plan>,
    project_id: &'plan str,
    world: Option<String>,
}

impl WorkbenchLaunch {
    fn free_port() -> Result<NonZeroU16, WorkbenchErr> {
        loop {
            let address = TcpListener::bind((Ipv4Addr::LOCALHOST, 0))
                .and_then(|probe| probe.local_addr())
                .map_err(WorkbenchErr::start)?;
            let port = NonZeroU16::new(address.port()).expect("the OS assigned a port");
            // Workbench can hold a wildcard listener even when a loopback bind succeeded.
            if port != DEFAULT_NET_API_PORT
                && !host::tcp_listeners()
                    .map_err(WorkbenchErr::start)?
                    .iter()
                    .any(|listener| listener.port == port)
            {
                return Ok(port);
            }
        }
    }

    fn project(row: &host::EngineProcess) -> Option<PathBuf> {
        let argv = row.evidence.as_ref()?;
        argv.project_path()?.canonicalize().ok()
    }

    pub fn external_pid(
        path: &Path,
        owned: Option<NonZeroU32>,
    ) -> Result<Option<NonZeroU32>, WorkbenchErr> {
        let mut unidentified = None;
        for row in host::engine_processes().map_err(WorkbenchErr::start)? {
            if !row.process.is_workbench() || Some(row.process.pid) == owned {
                continue;
            }
            let pid = row.process.pid;
            match Self::project(&row) {
                Some(other) if other != path => {}
                Some(_) => return Ok(Some(pid)),
                None => unidentified = Some(pid),
            }
        }
        if let Some(pid) = unidentified {
            return Err(WorkbenchErr::refused(
                "workbench-project-unknown",
                format!("Cannot identify the project open in Workbench PID {pid}"),
            ));
        }
        Ok(None)
    }

    pub fn check_project(path: &Path, owned: Option<NonZeroU32>) -> Result<(), WorkbenchErr> {
        if let Some(pid) = Self::external_pid(path, owned)? {
            return Err(WorkbenchErr::refused(
                "external-workbench",
                format!(
                    "Workbench PID {pid} already has {} open",
                    EnginePath::plain(path)
                ),
            ));
        }
        Ok(())
    }

    /// End the Workbench a panicked launch left behind. The panic dropped its handle,
    /// so its parent and project identify it.
    pub fn end_abandoned(path: &Path, panic: impl Display) -> WorkbenchErr {
        let rows = loop {
            match host::engine_processes() {
                Ok(rows) => break rows,
                Err(_) => std::thread::sleep(Duration::from_secs(1)),
            }
        };
        let abandoned = rows.iter().find(|row| {
            row.process.is_workbench()
                && row.process.parent_pid == NonZeroU32::new(std::process::id())
                && Self::project(row).as_deref() == Some(path)
        });
        if let Some(pid) = abandoned.map(|row| row.process.pid)
            && let Err(error) = host::stop_workbench_pid(pid, None)
        {
            return WorkbenchErr::Cleanup {
                pid,
                message: format!("{panic}. Could not verify launch cleanup: {error}"),
            };
        }
        WorkbenchErr::start(panic)
    }

    pub fn prepare(path: &Path, addons: Acquire) -> Result<Self, WorkbenchErr> {
        Self::check_project(path, None)?;
        let profile = ProjectProfile::Workbench
            .directory(path)
            .map_err(WorkbenchErr::start)?;
        install_helper(&profile.join("addons").join(ADDON_DIR_NAME))
            .map_err(WorkbenchErr::start)?;
        Script::install(&profile).map_err(WorkbenchErr::start)?;
        let plan = AddonStore::discover_for_project(path)
            .map_err(WorkbenchErr::start)?
            .prepare_in_profile(
                EngineRole::Workbench,
                ProjectRef::Gproj(path.to_owned()),
                addons,
                profile,
            )
            .map_err(WorkbenchErr::start)?;
        let folders = WorkbenchUse::checkout_folders(&plan).cloned().collect();
        Ok(Self {
            plan,
            folders,
            port: Self::free_port()?,
        })
    }
}

impl<'plan> ProjectSession<'plan> {
    pub fn new(
        plan: &'plan LaunchPlan,
        owner: &str,
        start: &WorkbenchStart,
        mut options: WorkbenchOptions,
    ) -> Result<Self, WorkbenchErr> {
        let project_id = plan
            .target_identity()
            .id
            .as_deref()
            .ok_or_else(|| WorkbenchErr::start("the project file has no ID"))?;
        let origin = LaunchOrigin::mcp(owner).map_err(WorkbenchErr::start)?;
        options.presentation.no_sound = start.no_sound;
        let mut session = WorkbenchSession::new(plan, origin)
            .map_err(WorkbenchErr::start)?
            .with_options(options);
        let world = start.world.as_ref().map(|path| {
            let path = path.replace('\\', "/");
            if path.starts_with('$') {
                path
            } else {
                format!("${project_id}:{path}")
            }
        });
        if let Some(path) = &world {
            let mut module = ModuleOpen::new(wb::WbModule::WorldEditor);
            module.load = Some(ModuleLoad::World(
                wb::Load::try_from(path.clone()).map_err(WorkbenchErr::start)?,
            ));
            session = session.with_module(module);
        }
        Ok(Self {
            session,
            project_id,
            world,
        })
    }
}

impl ManagedWorkbench {
    pub fn launch(
        plan: LaunchPlan,
        port: NonZeroU16,
        owner: &SessionId,
        start: WorkbenchStart,
    ) -> Result<Self, WorkbenchErr> {
        let locks = WorkbenchUse::Editor
            .lock(&plan)
            .map_err(WorkbenchErr::start)?;
        let mut options = WorkbenchOptions {
            addons: Some(
                Addons::try_from(vec![
                    HELPER_ADDON_GUID.to_owned(),
                    Script::HELPER.to_string(),
                ])
                .expect("valid bundled helper GUID"),
            ),
            ..Default::default()
        };
        options.scripting.vm_error_mode = Some(VmErrorMode::LogOnly);
        let ProjectSession {
            session,
            project_id,
            world,
        } = ProjectSession::new(&plan, owner.as_str(), &start, options)?;
        let endpoints = WorkbenchEndpoints::new(
            EndpointConfig::EnabledOnPort(port),
            EndpointConfig::Disabled,
        )
        .expect("only the NET API endpoint is enabled");
        let timing = ReadinessTiming::new(
            Duration::from_secs(120),
            Duration::from_millis(250),
            Duration::from_secs(10),
        )
        .expect("valid managed helper readiness timing");
        let connect = WorkbenchConnect::new(
            endpoints,
            project_id,
            plan.target_gproj(),
            ReadinessTier::ManagedHelper,
            timing,
        )
        .map_err(WorkbenchErr::start)?;
        let (report, mut run) = session
            .with_endpoints(endpoints)
            .run_held()
            .map_err(|error| {
                let addon = duct_ops_enfusion::addons::WorkshopRevision::startup(&plan, &error);
                let mut refusal = WorkbenchErr::from(error);
                if let WorkbenchErr::Refused {
                    addon: selected, ..
                } = &mut refusal
                {
                    *selected = addon;
                }
                refusal
            })?;
        let ready = tokio::runtime::Handle::current().block_on(async {
            let (workbench, _) = connect.connect(&mut run).await.map_err(|e| e.to_string())?;
            if let Some(path) = world {
                let binding = workbench
                    .observe_world_binding(Instant::now() + timing.deadline())
                    .await
                    .map_err(|e| e.to_string())?;
                if !binding.has_world
                    || !binding
                        .editor_world_path
                        .replace('\\', "/")
                        .eq_ignore_ascii_case(&path)
                {
                    return Err(format!(
                        "World Editor did not load {path} (bound to '{}')",
                        binding.editor_world_path
                    ));
                }
            }
            Ok(workbench)
        });
        let workbench = ready.map_err(|error| match run.stop_force() {
            Ok(_) => WorkbenchErr::start(error),
            Err(cleanup) => WorkbenchErr::cleanup(error, cleanup),
        })?;
        let creation_time = run.creation_time();
        Ok(Self {
            run,
            _checkout_locks: locks,
            connection: Connection {
                workbench: Arc::new(workbench),
                console: report.console_log,
                start: Arc::new(start),
                project_id: project_id.to_owned(),
                plan: Arc::new(plan),
                port,
                creation_time,
            },
        })
    }
}

impl From<LaunchErr> for WorkbenchErr {
    fn from(error: LaunchErr) -> Self {
        match error {
            LaunchErr::Cleanup { failure, cleanup } => Self::cleanup(failure, cleanup),
            other => Self::start(other),
        }
    }
}

impl Process for ManagedWorkbench {
    type Identity = Connection;
    type Err = StopErr;

    fn launch_id(&self) -> &str {
        self.run.launch_id()
    }
    fn identity(&self) -> Connection {
        self.connection.clone()
    }
    fn pid(&self) -> NonZeroU32 {
        self.run.pid()
    }
    fn has_exited(&mut self) -> Result<bool, StopErr> {
        Ok(matches!(self.run.state()?, ProcessState::Exited { .. }))
    }
}

impl Connection {
    pub(super) fn parse(
        &self,
        pid: NonZeroU32,
        path: &Path,
        argv: Vec<String>,
    ) -> Result<WorkbenchCommand, clap::Error> {
        let prefix = [
            "enfusion-workbench.exe".to_owned(),
            "--pid".into(),
            pid.to_string(),
            "--port".into(),
            self.port.to_string(),
            "--project-id".into(),
            self.project_id.clone(),
            "--gproj".into(),
            EnginePath::plain(path),
        ];
        let argv: Vec<_> = prefix.into_iter().chain(argv).collect();
        let cli = Cli::try_parse_from(&argv)?;
        Ok(WorkbenchCommand::Cli {
            argv,
            access: if cli.changes_workbench() {
                AccessClass::Write
            } else {
                AccessClass::Read
            },
            configuration: cli.script_configuration().map(str::to_owned),
        })
    }
}

pub(super) async fn run_command(argv: &[String]) -> Result<(Value, bool), WorkbenchErr> {
    let failed = |e: io::Error| WorkbenchErr::refused("workbench-command-failed", e);
    let input = serde_json::to_vec(argv).expect("strings serialize to JSON");
    // Process exit releases the UIA startup slot even when its COM thread is stuck.
    let mut child = Command::new(std::env::current_exe().map_err(failed)?)
        .arg("--workbench-command")
        .creation_flags(CREATE_NO_WINDOW)
        .stdin(Stdio::piped())
        .stdout(Stdio::piped())
        .stderr(Stdio::piped())
        .kill_on_drop(true)
        .spawn()
        .map_err(failed)?;
    let mut stdin = child.stdin.take().expect("the command input is piped");
    stdin.write_all(&input).await.map_err(failed)?;
    drop(stdin);
    let reason = match child.wait_with_output().await {
        Ok(output) => match serde_json::from_slice(&output.stdout) {
            Ok(report) if matches!(output.status.code(), Some(0 | 1)) => {
                return Ok((report, output.status.success()));
            }
            Ok(_) => output.status.to_string(),
            Err(error) => format!(
                "{} ({error}) {}",
                output.status,
                String::from_utf8_lossy(&output.stderr).trim()
            ),
        },
        Err(error) => error.to_string(),
    };
    let reason = format!(
        "Lost the Workbench command report. Inspect the editor before retrying. {}",
        reason.trim_end()
    );
    Ok((json!({"state":"unresolved","reason":reason}), false))
}
