mod camera;
mod diagnostics;
mod orphans;
mod process;
mod show;

use std::{
    fmt::Display,
    num::{NonZeroU16, NonZeroU32},
    path::{Path, PathBuf},
    sync::Arc,
    time::{Duration, Instant},
};

use duct_fleet::{
    AccessClass, AdmissionRule, Call, ControllerLiveness, ExecutionAccess, ExecutionLease,
    ExitObservation, Fleet, FleetErr, NoProcessVerdict, Process, RegisterProcessErr, ReservationId,
    ReservationSnapshot, ReserveLaunchErr, SessionId, TargetSnapshot,
};
use enfusion_logistics::{
    Acquire, AddonStore, LaunchPlan, StopErr,
    launch::{EnginePath, LaunchId, runtime::host},
};
use rmcp::{ErrorData, model::CallToolResult};
use serde::{Deserialize, Serialize};
use serde_json::{Value, json};
use tokio::{
    sync::{Mutex, watch},
    task,
};
use tracing::info;

pub use camera::{CameraCommand, Screenshot};
use orphans::OrphanCloses;
use process::{Connection, ManagedWorkbench, WorkbenchLaunch};

#[derive(Serialize, Deserialize)]
pub struct WorkbenchStart {
    pub world: Option<String>,
    pub no_sound: bool,
    pub addons: Acquire,
}

impl WorkbenchStart {
    pub const DEFAULT_NO_SOUND: bool = true;
}

pub enum WorkbenchCommand {
    Cli {
        argv: Vec<String>,
        access: AccessClass,
        configuration: Option<String>,
    },
    Camera(CameraCommand),
    ExecuteScript(duct_ops_enfusion::game::Script),
}

#[derive(Clone)]
pub struct Workbenches {
    pub fleet: Fleet<PathBuf, ManagedWorkbench, NonZeroU16>,
    preparing: Arc<Mutex<()>>,
    showing: watch::Sender<Option<PathBuf>>,
    orphans: Arc<OrphanCloses>,
    verdict: watch::Sender<()>,
}

#[derive(Debug)]
pub enum WorkbenchErr {
    Refused {
        code: &'static str,
        message: String,
        addon: Option<duct_ops_enfusion::addons::WorkshopRevision>,
    },
    Cleanup {
        pid: NonZeroU32,
        message: String,
    },
}

impl WorkbenchErr {
    fn refused(code: &'static str, message: impl Display) -> Self {
        Self::Refused {
            code,
            message: message.to_string(),
            addon: None,
        }
    }

    fn start(message: impl Display) -> Self {
        Self::refused("start-failed", message)
    }

    fn cleanup(cause: impl Display, cleanup: StopErr) -> Self {
        let pid = match cleanup {
            StopErr::Inspect { pid, .. }
            | StopErr::Terminate { pid, .. }
            | StopErr::Reap { pid, .. } => pid,
        };
        Self::Cleanup {
            pid,
            message: format!("{cause}. Could not verify launch cleanup: {cleanup}"),
        }
    }

    fn absent(path: &Path) -> Self {
        Self::refused(
            "workbench-not-open",
            format!("The host has no Workbench for {}", EnginePath::plain(path)),
        )
    }

    pub fn report(self) -> CallToolResult {
        let (code, message, addon) = match self {
            Self::Refused {
                code,
                message,
                addon,
            } => (code, message, addon),
            Self::Cleanup { message, .. } => ("launch-cleanup-unverified", message, None),
        };
        let mut report = json!({"state":"refused","code":code,"message":message});
        if let Some(addon) = addon {
            report["workshop_addon"] = json!(addon);
        }
        CallToolResult::structured_error(report)
    }
}

impl From<FleetErr> for WorkbenchErr {
    fn from(error: FleetErr) -> Self {
        Self::refused("workbench-admission-failed", error)
    }
}

impl Default for Workbenches {
    fn default() -> Self {
        Self {
            fleet: Fleet::new(),
            preparing: Arc::default(),
            showing: watch::channel(None).0,
            orphans: Arc::default(),
            verdict: watch::channel(()).0,
        }
    }
}

impl Workbenches {
    pub fn occupied(&self) -> bool {
        self.showing.borrow().is_some()
            || !self.fleet.targets().is_empty()
            || !self.fleet.reservations().is_empty()
    }

    pub async fn reap(&self) {
        for target in self.fleet.targets() {
            if let Err(error) = self.observe(&target.key).await {
                tracing::warn!(gproj = %EnginePath::plain(&target.key), ?error, "could not check Workbench exit");
            } else {
                self.close_if_due(&target.key);
            }
        }
    }

    async fn observe(&self, path: &PathBuf) -> Result<(), WorkbenchErr> {
        if let Some(target) = self.fleet.target(path)
            && target.active_call.is_none()
            && let ExitObservation::Exited(_) = self
                .fleet
                .observe_exit(path)
                .await
                .map_err(|e| WorkbenchErr::refused("workbench-observation-failed", e))?
        {
            self.orphans.forget(target.process.reservation);
            // A crash leaves its reporter waiting on a dialog on the host's hidden desktop.
            let (pid, created) = (target.process.pid, target.process.identity.creation_time);
            let reporters = task::spawn_blocking(move || host::sweep_crash_reporters(pid, created))
                .await
                .unwrap_or_else(|join| Err(std::io::Error::other(join)));
            info!(gproj = %EnginePath::plain(path), pid = pid.get(), crash_reporters = ?reporters, "workbench exited");
            self.verdict.send_replace(());
        }
        Ok(())
    }

    pub async fn open(
        &self,
        session: &SessionId,
        path: PathBuf,
        options: WorkbenchStart,
    ) -> Result<CallToolResult, WorkbenchErr> {
        let start = Instant::now();
        let path = path.canonicalize().map_err(WorkbenchErr::start)?;
        let mut verdict = self.verdict.subscribe();
        loop {
            let preparing = self.preparing.clone().lock_owned().await;
            if self.showing.borrow().as_ref() == Some(&path) {
                drop(preparing);
                verdict
                    .changed()
                    .await
                    .expect("the host owns the verdict sender");
                continue;
            }
            self.observe(&path).await?;
            let occupied = if let Some(target) = self.fleet.target(&path) {
                if !target.process.identity.accepts(&options.addons) {
                    return Err(WorkbenchErr::refused(
                        "workbench-revision-conflict",
                        "Close this Workbench before starting it with different add-on revisions or updating its dependencies",
                    ));
                }
                let holder = target
                    .controller
                    .as_ref()
                    .expect("a managed launch has a controller");
                if holder.liveness == ControllerLiveness::Live && target.active_call.is_none() {
                    return Ok(CallToolResult::structured(Self::opened(
                        &target,
                        session,
                        "already_open",
                        start,
                    )));
                }
                Some((target.process.reservation, holder.session.clone()))
            } else if let Some(other) = self
                .fleet
                .reservations()
                .into_iter()
                .find(|r| r.target == path)
            {
                if let Some(reason) = &other.quarantine {
                    return Err(WorkbenchErr::refused(
                        "launch-cleanup-unverified",
                        &reason.reason,
                    ));
                }
                Some((other.id, other.owner))
            } else {
                None
            };
            if let Some((id, owner)) = occupied {
                drop(preparing);
                if let Some(report) = self.take_over(&path, id, &owner, session, start).await? {
                    return Ok(CallToolResult::structured(report));
                }
                verdict
                    .changed()
                    .await
                    .expect("the host owns the verdict sender");
                continue;
            }
            let project = path.clone();
            let addons = options.addons.clone();
            let (launch, preparing) = task::spawn_blocking(move || {
                WorkbenchLaunch::prepare(&project, addons).map(|plan| (plan, preparing))
            })
            .await
            .map_err(WorkbenchErr::start)??;
            let WorkbenchLaunch {
                plan,
                folders,
                port,
            } = launch;
            let reservation =
                self.fleet
                    .reserve_launch_sharing(session, path.clone(), [port], folders);
            drop(preparing);
            let reservation = match reservation {
                Ok(reservation) => reservation,
                Err(ReserveLaunchErr::SharedClaim {
                    claim,
                    target,
                    holder,
                    client_info,
                    ..
                }) => {
                    return Err(WorkbenchErr::refused(
                        "workbench-folder-held",
                        format!(
                            "Folder {} is held by the Workbench for {} controlled by {}",
                            EnginePath::plain(&claim),
                            EnginePath::plain(&target),
                            Self::holder(&holder, client_info.as_deref())
                        ),
                    ));
                }
                Err(ReserveLaunchErr::Fleet(
                    FleetErr::ReservationConflict { .. }
                    | FleetErr::TargetActive { .. }
                    | FleetErr::TargetReserved { .. },
                )) => continue,
                Err(ReserveLaunchErr::Fleet(error)) => return Err(error.into()),
            };
            let manager = self.clone();
            // The reservation and boot verdict outlive the requesting pipe.
            return tokio::spawn(async move {
                let result = manager
                    .launch(&reservation, plan, port, options, start)
                    .await;
                manager.verdict.send_replace(());
                result
            })
            .await
            .map_err(WorkbenchErr::start)?;
        }
    }

    async fn launch(
        &self,
        reservation: &ReservationSnapshot<PathBuf>,
        plan: LaunchPlan,
        port: NonZeroU16,
        options: WorkbenchStart,
        start: Instant,
    ) -> Result<CallToolResult, WorkbenchErr> {
        let owner = reservation.owner.clone();
        let boot =
            task::spawn_blocking(move || ManagedWorkbench::launch(plan, port, &owner, options))
                .await;
        let capability = &reservation.capability;
        let verdict = match boot {
            Ok(Ok(process)) => match self.fleet.register_process(capability, process).await {
                Ok(registered) => {
                    info!(gproj = %EnginePath::plain(&reservation.target), pid = registered.pid.get(), "workbench opened");
                    let target = self.ready(&reservation.target)?;
                    return Ok(CallToolResult::structured(Self::opened(
                        &target,
                        &reservation.owner,
                        "opened",
                        start,
                    )));
                }
                Err(RegisterProcessErr::Rejected(rejected)) => {
                    let (cause, mut process) = rejected.into_parts();
                    match process.stop_force().await {
                        Ok(_) => WorkbenchErr::start(cause),
                        Err(cleanup) => WorkbenchErr::cleanup(cause, cleanup),
                    }
                }
                Err(RegisterProcessErr::Retained(error)) => return Err(WorkbenchErr::start(error)),
            },
            Ok(Err(error)) => error,
            Err(error) => {
                self.fleet
                    .quarantine_reservation(capability, error.to_string())?;
                return Err(WorkbenchErr::start(error));
            }
        };
        match &verdict {
            WorkbenchErr::Refused { code, .. } => {
                self.fleet
                    .settle_failed_reservation(capability, NoProcessVerdict::new(*code)?)?;
                self.orphans.forget(reservation.id);
            }
            WorkbenchErr::Cleanup { pid, message } => {
                self.fleet
                    .quarantine_reservation(capability, message.clone())?;
                let (pid, manager, capability) = (*pid, self.clone(), capability.clone());
                tokio::spawn(async move {
                    while !host::live_processes()
                        .is_ok_and(|rows| rows.iter().all(|r| r.pid != pid))
                    {
                        tokio::time::sleep(Duration::from_secs(1)).await;
                    }
                    let _ = manager.fleet.settle_failed_reservation(
                        &capability,
                        NoProcessVerdict::new("process exited").expect("printable verdict"),
                    );
                    manager.orphans.forget(capability.id());
                    manager.verdict.send_replace(());
                });
            }
        }
        Err(verdict)
    }

    fn holder(session: &SessionId, client_info: Option<&str>) -> String {
        match client_info {
            Some(client) => format!("{client} (session {session})"),
            None => session.to_string(),
        }
    }

    fn opened(
        target: &TargetSnapshot<PathBuf, Connection>,
        session: &SessionId,
        state: &str,
        start: Instant,
    ) -> Value {
        let controller = target
            .controller
            .as_ref()
            .expect("a managed launch has a controller");
        let access = if controller.session == *session {
            "control"
        } else {
            "read_only"
        };
        json!({
            "state":state, "project":{"gproj":EnginePath::plain(&target.key),"guid":target.process.identity.plan.target().id},
            "addon_versions":target.process.identity.plan.addon_versions(),
            "pid":target.process.pid,"port":target.process.identity.port,"waited_ms":start.elapsed().as_millis(),
            "access":access,"holder":Self::holder(&controller.session, controller.client_info.as_deref()),
        })
    }

    pub async fn command(
        &self,
        session: &SessionId,
        path: PathBuf,
        definition: &clap::Command,
        argv: Vec<String>,
    ) -> Result<CallToolResult, ErrorData> {
        let target = path
            .canonicalize()
            .ok()
            .and_then(|key| self.fleet.target(&key));
        let invalid = |error: clap::Error| ErrorData::invalid_params(error.to_string(), None);
        let Some(target) = target else {
            // A malformed command remains a parser error even without a managed process.
            definition
                .clone()
                .try_get_matches_from(argv)
                .map_err(invalid)?;
            if let Ok(project) = path.canonicalize() {
                let external =
                    task::spawn_blocking(move || WorkbenchLaunch::external_pid(&project, None))
                        .await
                        .map_err(|e| ErrorData::internal_error(e.to_string(), None))?;
                if let Ok(Some(pid)) = external {
                    return Ok(WorkbenchErr::refused("workbench-not-open", format!(
                        "The host has no Workbench for {}. Workbench PID {pid} has it open externally", EnginePath::plain(&path)
                    )).report());
                }
            }
            return Ok(WorkbenchErr::absent(&path).report());
        };
        let cli = target
            .process
            .identity
            .parse(target.process.pid, &target.key, argv)
            .map_err(invalid)?;
        Ok(self
            .run_admitted(
                session,
                ControllerLiveness::Live,
                &target,
                definition.get_name(),
                cli,
            )
            .await
            .unwrap_or_else(WorkbenchErr::report))
    }

    pub async fn managed_command(
        &self,
        session: &SessionId,
        project: PathBuf,
        name: &str,
        command: WorkbenchCommand,
    ) -> CallToolResult {
        let Some(target) = project
            .canonicalize()
            .ok()
            .and_then(|path| self.fleet.target(&path))
        else {
            return WorkbenchErr::absent(&project).report();
        };
        self.run_admitted(session, ControllerLiveness::Live, &target, name, command)
            .await
            .unwrap_or_else(WorkbenchErr::report)
    }

    async fn run_admitted(
        &self,
        session: &SessionId,
        liveness: ControllerLiveness,
        original: &TargetSnapshot<PathBuf, Connection>,
        name: &str,
        command: WorkbenchCommand,
    ) -> Result<CallToolResult, WorkbenchErr> {
        let path = original.key.clone();
        let reservation = original.process.reservation;
        let access = match &command {
            WorkbenchCommand::Cli { access, .. } => *access,
            WorkbenchCommand::ExecuteScript(_) => AccessClass::Write,
            WorkbenchCommand::Camera(camera) if camera.changes_view() => AccessClass::Write,
            _ => AccessClass::Read,
        };
        self.observe(&path).await?;
        let target = self
            .fleet
            .target(&path)
            .filter(|t| t.process.reservation == reservation)
            .ok_or_else(|| WorkbenchErr::absent(&path))?;
        let call = Call::new(
            name,
            session.clone(),
            Instant::now() + Duration::from_secs(120),
            AdmissionRule::plain(access),
        )?
        .with_caller_liveness(liveness)?;
        let controller = target
            .controller
            .expect("a managed launch has a controller");
        let controls = controller.session == *session && controller.liveness == liveness;
        let controlled = move || {
            WorkbenchErr::controlled(
                &controller.session,
                controller.client_info.as_deref(),
                controller.liveness,
            )
        };
        let admitted = self.fleet.admit(&path, call).map_err(|error| match error {
            FleetErr::ControllerCollision { .. } | FleetErr::ControllerRequired => controlled(),
            FleetErr::ProcessUnavailable => WorkbenchErr::absent(&path),
            other => other.into(),
        })?;
        let ExecutionAccess::Acquired(lease) =
            admitted.acquire().await.map_err(|error| match error {
                FleetErr::ProcessUnavailable => WorkbenchErr::absent(&path),
                other => other.into(),
            })?
        else {
            unreachable!("Workbench operations require an execution lease")
        };
        let manager = self.clone();
        let connection = target.process.identity;
        let launch_id = target.process.launch_id;
        let pid = original.process.pid;
        let name = name.to_owned();
        tokio::spawn(async move {
            let result = match command {
                WorkbenchCommand::Cli {
                    argv,
                    configuration,
                    ..
                } => Self::dispatch(argv, configuration, &lease, &connection).await,
                // A preceding capture can fail to restore while this read waits for the lease.
                WorkbenchCommand::Camera(_)
                    if !controls && connection.workbench.camera_restore_pending() =>
                {
                    Err(controlled())
                }
                WorkbenchCommand::Camera(command) => command
                    .run(connection.workbench.clone(), &path)
                    .await
                    .map(|report| (report, None)),
                WorkbenchCommand::ExecuteScript(script) => connection
                    .execute_script(launch_id, script)
                    .await
                    .map(|report| (report, None)),
            };
            let succeeded = result
                .as_ref()
                .is_ok_and(|(report, _)| report.is_error != Some(true));
            if succeeded {
                let _ = lease.record_success()?;
            } else {
                lease.record_failure(&name)?;
            }
            let observation = manager.observe(&path).await;
            manager.verdict.send_replace(());
            observation?;
            if succeeded
                && manager
                    .fleet
                    .target(&path)
                    .is_none_or(|t| t.process.reservation != reservation)
            {
                info!(gproj = %EnginePath::plain(&path), pid = pid.get(), "workbench closed");
            }
            let (report, failure) = result?;
            Ok(match failure {
                Some(failure) => failure.annotate(report, path, name, connection.start).await,
                None => report,
            })
        })
        .await
        .map_err(|e| WorkbenchErr::refused("workbench-command-failed", e))?
    }

    /// Requires the lease `run_admitted` takes with the access the command's marker chose.
    async fn dispatch(
        argv: Vec<String>,
        configuration: Option<String>,
        _lease: &ExecutionLease<PathBuf, ManagedWorkbench, NonZeroU16>,
        connection: &Connection,
    ) -> Result<(CallToolResult, Option<diagnostics::ScriptFailure>), WorkbenchErr> {
        let (report, success) = process::run_command(&argv).await?;
        if success {
            return Ok((CallToolResult::structured(report), None));
        }
        let failure = match configuration {
            Some(config) => diagnostics::ScriptFailure::capture(&report, config, connection).await,
            None => None,
        };
        Ok((CallToolResult::structured_error(report), failure))
    }
}
