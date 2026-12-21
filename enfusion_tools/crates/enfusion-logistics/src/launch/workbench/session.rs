//! enfusion-logistics - The Workbench session
//! =======================================
//!
//! The interactive Workbench session: the live-proven recipe
//! (`LAUNCH_ARGS.md` §1) driven from a launch plan. The plan's emitted
//! roots include the game install's `addons` directory: the assumption
//! that the Workbench engine searches it implicitly was refuted live
//! 2026-08-15 — omitting it refused dependency initialization on the
//! base-game GUID, exactly as §1a recorded — and the fix landed in the
//! planning layer's root classification, which now emits that root for
//! this role.
//!
//! # Settings are one choice
//!
//! A session's settings source is a single value: the engine registry
//! (the default), a caller's own `-forcesettings` file, or a **managed
//! endpoint file** this crate generates from a typed
//! [`WorkbenchEndpoints`]. One field holds the choice, so two
//! `-forcesettings` on one argv is unrepresentable rather than
//! validated away.
//!
//! # Readiness is process readiness
//!
//! Log-side readiness (`Workbench startup took:`) proves application
//! init completed. When a world was requested, the session also waits for
//! its world-loaded marker. It then checks the retained child handle and
//! returns it to the caller. NET API, LSP, script-compilation, and helper
//! readiness belong to the client that owns those conversations. The finite
//! headless jobs live in [`crate::launch`], not here: they settle on an exit
//! code, and `-wbsilent` cannot be spelled on a session that intends to keep
//! a window.

use std::{
    ffi::OsString,
    io::Write,
    num::{NonZeroU16, NonZeroU32},
    path::{Path, PathBuf},
    process::{Command, Stdio},
    time::Duration,
};

use crate::{EngineRole, LaunchPlan, LaunchProfile, default_profile_dir};

use crate::launch::{
    arguments::workbench as wb,
    engine_path::EnginePath,
    error::{LaunchErr, PreflightErr, ReadinessErr},
    markers::LaunchOrigin,
    outcome::{ProcessState, StopOutcome},
    readiness::ReadinessTimeout,
    runtime::{
        log::LogSignal,
        supervise::{
            LaunchId, POLL_INTERVAL, RunningRun, StopStyle, Supervised, Watch,
            await_verdict_or_cleanup, cleanup_readiness_failure, ensure_machine, ensure_plan_role,
            ensure_ports_free, ensure_profile_free, ensure_qualified, inspect_path,
            readiness_state,
        },
    },
};

use super::{
    ModuleLoad, ModuleOpen, WorkbenchOptions,
    endpoint::{self, WorkbenchEndpoints},
};

/// The product folder the Workbench's default profile lives under.
const WORKBENCH_PRODUCT: &str = "ArmaReforgerWorkbench";

/// A cold resource-database rebuild can legitimately dominate startup, so
/// the default sits near the ceiling.
const DEFAULT_BUDGET: ReadinessTimeout = match ReadinessTimeout::new(Duration::from_secs(300)) {
    Ok(budget) => budget,
    Err(_) => panic!("the default budget sits inside the floor and ceiling"),
};

/// Terminal findings that continue to condemn the run after the initial
/// startup marker, including while a requested world is being loaded.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum WorkbenchFatalSignal {
    /// The engine emitted its crash signature.
    Crashed,
    /// Required add-on dependencies could not be resolved.
    AddonDependencyFailure,
    /// An Enforce Script module failed to compile.
    ScriptModuleCompileFailure,
    /// The engine could not initialize Gamelib.
    GamelibInitFailure,
    /// The engine could not initialize the game runtime.
    GameInitFailed,
}

impl WorkbenchFatalSignal {
    #[must_use]
    pub const fn from_log_signal(signal: LogSignal) -> Option<Self> {
        match signal {
            LogSignal::Crashed => Some(Self::Crashed),
            LogSignal::AddonDependencyFailure => Some(Self::AddonDependencyFailure),
            LogSignal::ScriptModuleCompileFailure => Some(Self::ScriptModuleCompileFailure),
            LogSignal::GamelibInitFailure => Some(Self::GamelibInitFailure),
            LogSignal::GameInitFailed => Some(Self::GameInitFailed),
            LogSignal::CliParams
            | LogSignal::WorldLoaded
            | LogSignal::UnknownApiFunc
            | LogSignal::ApiCallFailed
            | LogSignal::CrashReporterStarted
            | LogSignal::ScriptError
            | LogSignal::StartupComplete
            | LogSignal::GameEnteredMenu
            | LogSignal::GameWorldNotFound
            | LogSignal::GameAddonMissing
            | LogSignal::GameMissionLoaded
            | LogSignal::MilSlopHostStarted
            | LogSignal::GameNoGameMode
            | LogSignal::ServerAddonsReady
            | LogSignal::JoinConnectFailed
            | LogSignal::JoinAddressMissing => None,
        }
    }

    const fn log_signal(self) -> LogSignal {
        match self {
            Self::Crashed => LogSignal::Crashed,
            Self::AddonDependencyFailure => LogSignal::AddonDependencyFailure,
            Self::ScriptModuleCompileFailure => LogSignal::ScriptModuleCompileFailure,
            Self::GamelibInitFailure => LogSignal::GamelibInitFailure,
            Self::GameInitFailed => LogSignal::GameInitFailed,
        }
    }
}

const WORKBENCH_FATAL: &[LogSignal] = &[
    WorkbenchFatalSignal::Crashed.log_signal(),
    WorkbenchFatalSignal::AddonDependencyFailure.log_signal(),
    WorkbenchFatalSignal::ScriptModuleCompileFailure.log_signal(),
    WorkbenchFatalSignal::GamelibInitFailure.log_signal(),
    WorkbenchFatalSignal::GameInitFailed.log_signal(),
];

/// Where a session's settings come from — exactly one place.
#[derive(Debug)]
enum SettingsChoice {
    /// No `-forcesettings`: the engine reads and writes the registry.
    EngineRegistry,
    /// A caller-supplied settings file, passed through unread.
    CallerFile(wb::ForceSettings),
    /// A file this crate generates from typed endpoint configuration and
    /// preflights before spawn.
    Managed(WorkbenchEndpoints),
}

/// What an initialized Workbench launch reports.
#[derive(Debug)]
pub struct WorkbenchSessionReport {
    /// The spawned process.
    pub pid: NonZeroU32,
    /// The launch-id token this run's argv and log carry.
    pub launch_id: String,
    /// The run's own log, located by launch-id attribution.
    pub console_log: PathBuf,
    /// Elapsed time from spawn through startup and any requested world load.
    pub startup_waited: Duration,
    /// Whether the process outlived the verdict.
    pub process: ProcessState,
    /// How the run was settled; absent when it was held instead.
    pub stop: Option<StopOutcome>,
}

/// One Workbench launch, checked against its plan at construction.
#[derive(Debug)]
pub struct WorkbenchSession<'plan> {
    plan: &'plan LaunchPlan,
    options: WorkbenchOptions,
    settings: SettingsChoice,
    module: Option<ModuleOpen>,
    origin: LaunchOrigin,
    budget: ReadinessTimeout,
}

impl<'plan> WorkbenchSession<'plan> {
    /// Accept a plan prepared for the Workbench role whose executable is the
    /// launch-qualified Workbench image.
    ///
    /// `origin` labels the run's argv with who claimed the launch
    /// (`-ductLaunchOrigin`, written beside the launch id). It is taken here
    /// rather than offered as an option because a caller is always in a
    /// position to say who it is, and a run that reaches the host unlabelled
    /// is indistinguishable from one this crate never started. Attribution
    /// only — never authority: see [`crate::launch::markers`].
    pub fn new(plan: &'plan LaunchPlan, origin: LaunchOrigin) -> Result<Self, PreflightErr> {
        ensure_plan_role(plan, EngineRole::Workbench)?;
        ensure_qualified(EngineRole::Workbench, plan.executable())?;
        ensure_machine(plan)?;
        Ok(Self {
            plan,
            options: WorkbenchOptions::default(),
            settings: SettingsChoice::EngineRegistry,
            module: None,
            origin,
            budget: DEFAULT_BUDGET,
        })
    }

    /// Open a module interactively on startup — the trailing
    /// `-wbModule … -run` block. When the block loads a world, readiness
    /// settles on the World Editor's own world-loaded line instead of
    /// the startup marker.
    #[must_use]
    pub fn with_module(mut self, module: ModuleOpen) -> Self {
        self.module = Some(module);
        self
    }

    /// Replace the proven-baseline options.
    #[must_use]
    pub fn with_options(mut self, options: WorkbenchOptions) -> Self {
        self.options = options;
        self
    }

    /// Use a caller-supplied `-forcesettings` file, replacing whatever
    /// settings source was previously chosen.
    #[must_use]
    pub fn with_settings_file(mut self, settings: wb::ForceSettings) -> Self {
        self.settings = SettingsChoice::CallerFile(settings);
        self
    }

    /// Manage the NET API and LSP endpoints for this launch, replacing
    /// whatever settings source was previously chosen: generate the
    /// settings file and refuse held ports at preflight. The caller that
    /// retains the process proves endpoint and protocol readiness.
    #[must_use]
    pub fn with_endpoints(mut self, endpoints: WorkbenchEndpoints) -> Self {
        self.settings = SettingsChoice::Managed(endpoints);
        self
    }

    /// Replace the default readiness budget.
    #[must_use]
    pub const fn with_budget(mut self, budget: ReadinessTimeout) -> Self {
        self.budget = budget;
        self
    }

    /// Spawn the Workbench, wait for startup, and settle the child.
    pub fn run(&self) -> Result<WorkbenchSessionReport, LaunchErr> {
        let (mut report, mut supervised) = self.launch()?;
        // The Workbench has a window; ask it to close before
        // terminating.
        let stop = supervised.stop(StopStyle::CloseThenKill {
            grace: crate::launch::runtime::stop_policy::StopPolicy::DEFAULT_GRACE,
        })?;
        report.process = supervised.state()?;
        report.stop = Some(stop);
        Ok(report)
    }

    /// Spawn the Workbench, wait for startup, and hand the running child back.
    pub fn run_held(&self) -> Result<(WorkbenchSessionReport, RunningRun), LaunchErr> {
        let (report, supervised) = self.launch()?;
        let launch_id = LaunchId::from_token(&report.launch_id);
        Ok((report, RunningRun::new(supervised, &launch_id)))
    }

    /// The full argv: the plan's values, the options, the settings
    /// choice, the plan's profile, the launch markers, and last the
    /// module block — the engine hands everything behind the selector
    /// to that module.
    ///
    /// The plan keeps canonical path identity while the shared launch-path
    /// projection gives every engine role its plain argv spelling.
    fn compose_args(&self, prepared: &PreparedSettings, launch_id: &LaunchId) -> Vec<OsString> {
        let mut args: Vec<OsString> = vec![
            "-gproj".into(),
            EnginePath::plain(self.plan.target_gproj()).into(),
            "-addonsDir".into(),
            self.plan.addons_dir_argument().into(),
        ];
        self.options.push_args(&mut args);
        if let Some(settings_arg) = prepared.argument() {
            args.push("-forcesettings".into());
            args.push(settings_arg);
        }
        if let LaunchProfile::Directory(dir) = self.plan.profile() {
            args.push("-profile".into());
            args.push(EnginePath::plain(dir).into());
        }
        args.push(launch_id.argument().into());
        // The origin rides with the launch id, and both stay ahead of
        // the module block — the engine hands everything behind the
        // selector to that module.
        args.push(self.origin.argument().into());
        if let Some(module) = &self.module {
            module.push_args(&mut args);
        }
        args
    }

    fn launch(&self) -> Result<(WorkbenchSessionReport, Supervised), LaunchErr> {
        ensure_machine(self.plan)?;
        let profile_dir = self.prepare_profile()?;
        ensure_profile_free(&profile_dir)?;

        let launch_id = LaunchId::generate();
        let prepared = self.prepare_settings(&profile_dir, &launch_id)?;
        let args = self.compose_args(&prepared, &launch_id);

        let mut command = Command::new(self.plan.executable());
        command
            .current_dir(self.plan.working_dir())
            .args(&args)
            .stdout(Stdio::null())
            .stderr(Stdio::null());

        let mut supervised = Supervised::spawn(&mut command, self.plan.executable())?;
        let watch = Watch {
            profile_dir,
            token: launch_id.token(),
            settles: &[LogSignal::StartupComplete],
            fatal: WORKBENCH_FATAL,
        };

        let (_finding, console_log) =
            await_verdict_or_cleanup(&mut supervised, &watch, self.budget)?;
        require_initial_viability(&mut supervised, &console_log, !self.options.exit_after_init)?;

        // A world open climbs one more rung: the World Editor's own
        // world-loaded line, which the engine writes to error.log or
        // console.log depending on the run (live 2026-08-16), so the
        // rung scans both.
        if let Some(open) = &self.module
            && matches!(open.load, Some(ModuleLoad::World(_)))
            && let Err(error) = await_world_loaded(&mut supervised, &console_log, self.budget)
        {
            return Err(cleanup_readiness_failure(&mut supervised, error));
        }

        let startup_waited = supervised.waited();
        let state = match readiness_state(&mut supervised, Some(&console_log)) {
            Ok(state) => state,
            Err(error) => return Err(cleanup_readiness_failure(&mut supervised, error)),
        };
        if let ProcessState::Exited { code } = state
            && !self.options.exit_after_init
        {
            return Err(ReadinessErr::ExitedAfterReadiness {
                pid: supervised.pid,
                milestone: "Workbench startup",
                code,
                console_log,
            }
            .into());
        }
        let report = WorkbenchSessionReport {
            pid: supervised.pid,
            launch_id: launch_id.token().to_string(),
            console_log,
            startup_waited,
            process: state,
            stop: None,
        };
        Ok((report, supervised))
    }

    /// Resolve and create the profile directory the launch writes into.
    /// Planning layer may return a prospective default path before the
    /// Workbench has ever run, while the occupancy preflight needs a
    /// canonical path that exists.
    fn prepare_profile(&self) -> Result<PathBuf, PreflightErr> {
        let dir = match self.plan.profile() {
            LaunchProfile::EngineDefault => default_profile_dir(WORKBENCH_PRODUCT)
                .map_err(|_| PreflightErr::DefaultProfileNotFound),
            LaunchProfile::Directory(dir) => Ok(dir.clone()),
        }?;
        std::fs::create_dir_all(&dir).map_err(|source| PreflightErr::ProfileUnusable {
            path: dir.clone(),
            source,
        })?;
        Ok(dir)
    }

    /// Turn the settings choice into what the launch needs: the argv
    /// value, and for a managed launch the preflighted, written file.
    fn prepare_settings(
        &self,
        profile_dir: &Path,
        launch_id: &LaunchId,
    ) -> Result<PreparedSettings, PreflightErr> {
        match &self.settings {
            SettingsChoice::EngineRegistry => Ok(PreparedSettings::EngineRegistry),
            SettingsChoice::CallerFile(settings) => {
                // This-machine preflight, same as the plan's paths: the
                // engine would not fail loudly on a missing file.
                let argument = Path::new(settings.0.as_str());
                let checked = if argument.is_absolute() {
                    argument.to_path_buf()
                } else {
                    // `Command` gives the Workbench the plan's working
                    // directory, so this is the directory the engine will
                    // resolve a relative `-forcesettings` value against.
                    self.plan.working_dir().join(argument)
                };
                let Some(metadata) = inspect_path(&checked, "settings file")? else {
                    return Err(PreflightErr::SettingsFileMissing { path: checked });
                };
                if !metadata.is_file() {
                    return Err(PreflightErr::SettingsFileNotAFile { path: checked });
                }
                Ok(PreparedSettings::CallerFile(settings.0.as_str().into()))
            }
            SettingsChoice::Managed(endpoints) => {
                let claims: Vec<NonZeroU16> = endpoints
                    .net_api_port()
                    .into_iter()
                    .chain(endpoints.lsp_port())
                    .collect();
                ensure_ports_free(&claims)?;
                let path = endpoint::settings_file_path(profile_dir, launch_id.token());
                endpoint::sweep_stale_settings(profile_dir, &path).map_err(|source| {
                    PreflightErr::SettingsCleanupFailed {
                        profile: profile_dir.to_path_buf(),
                        source,
                    }
                })?;
                let generated = endpoints.settings_content();
                let mut file = std::fs::OpenOptions::new()
                    .write(true)
                    .create_new(true)
                    .open(&path)
                    .map_err(|source| PreflightErr::SettingsUnwritable {
                        path: path.clone(),
                        source,
                    })?;
                file.write_all(generated.as_bytes()).map_err(|source| {
                    PreflightErr::SettingsUnwritable {
                        path: path.clone(),
                        source,
                    }
                })?;
                Ok(PreparedSettings::Managed(path))
            }
        }
    }
}

/// What [`WorkbenchSession::prepare_settings`] produced for the launch.
enum PreparedSettings {
    EngineRegistry,
    CallerFile(OsString),
    Managed(PathBuf),
}

impl PreparedSettings {
    /// The `-forcesettings` value to put on the argv, when there is one.
    fn argument(&self) -> Option<OsString> {
        match self {
            Self::EngineRegistry => None,
            Self::CallerFile(path) => Some(path.clone()),
            Self::Managed(path) => Some(EnginePath::plain(path).into()),
        }
    }
}

/// Wait for the World Editor's world-loaded line after log-side
/// readiness. [`crate::launch::runtime::log::session_findings`] owns the lesson that the
/// line's file varies run to run, so the scan is its answer, not a
/// re-read here.
fn await_world_loaded(
    supervised: &mut Supervised,
    console_log: &Path,
    budget: ReadinessTimeout,
) -> Result<(), ReadinessErr> {
    loop {
        ensure_viable(
            supervised,
            console_log,
            "the World Editor world-load marker",
            true,
        )?;
        let loaded = crate::launch::runtime::log::session_findings(console_log)
            .iter()
            .any(|artifact| {
                matches!(&artifact.scan, crate::launch::runtime::log::ArtifactScan::Scanned(findings)
                    if findings.iter().any(|finding| finding.signal == LogSignal::WorldLoaded))
            });
        if loaded {
            return Ok(());
        }
        if supervised.waited() >= budget.duration() {
            return Err(ReadinessErr::TimedOut {
                pid: supervised.pid,
                waited: supervised.waited(),
                budget,
                console_log: Some(console_log.to_path_buf()),
            });
        }
        std::thread::sleep(POLL_INTERVAL);
    }
}

/// Keep later readiness rungs honest: the startup marker is a claim about the
/// past, so every poll rechecks both the owned handle and all terminal session
/// findings before accepting a later success signal.
fn ensure_viable(
    supervised: &mut Supervised,
    console_log: &Path,
    milestone: &'static str,
    require_running: bool,
) -> Result<(), ReadinessErr> {
    for artifact in crate::launch::runtime::log::session_findings(console_log) {
        match artifact.scan {
            crate::launch::runtime::log::ArtifactScan::Scanned(findings) => {
                if let Some(finding) = findings
                    .into_iter()
                    .find(|finding| WORKBENCH_FATAL.contains(&finding.signal))
                {
                    return Err(ReadinessErr::FatalLogSignal {
                        pid: supervised.pid,
                        finding: Box::new(finding),
                        console_log: artifact.path,
                    });
                }
            }
            crate::launch::runtime::log::ArtifactScan::Missing => {}
            crate::launch::runtime::log::ArtifactScan::Unreadable { message } => {
                return Err(ReadinessErr::LogUnreadable {
                    pid: supervised.pid,
                    path: artifact.path,
                    source: std::io::Error::other(message),
                });
            }
        }
    }
    if let ProcessState::Exited { code } = readiness_state(supervised, Some(console_log))?
        && require_running
    {
        return Err(ReadinessErr::ExitedAfterReadiness {
            pid: supervised.pid,
            milestone,
            code,
            console_log: console_log.to_path_buf(),
        });
    }
    Ok(())
}

/// Apply the common failure cleanup to the post-startup cross-log check.
fn require_initial_viability(
    supervised: &mut Supervised,
    console_log: &Path,
    require_running: bool,
) -> Result<(), LaunchErr> {
    ensure_viable(
        supervised,
        console_log,
        "Workbench startup",
        require_running,
    )
    .map_err(|failure| cleanup_readiness_failure(supervised, failure))
}
