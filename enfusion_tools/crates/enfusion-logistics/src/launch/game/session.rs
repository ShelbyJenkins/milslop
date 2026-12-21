//! Game client, listen server and join sessions share the profile and add-on roots
//! resolved by the launch plan. See `LAUNCH_ARGS.md` §8.

use std::{
    ffi::OsString,
    num::NonZeroU32,
    path::PathBuf,
    process::{Command, Stdio},
    time::Duration,
};

use crate::{EngineRole, LaunchPlan, LaunchProfile, default_profile_dir};

use crate::launch::{
    arguments::session::ConnectTarget,
    engine_path::EnginePath,
    error::{LaunchErr, PreflightErr, ReadinessErr},
    game::{GameOptions, JoinOptions, ListenOptions, MissionRef},
    markers::LaunchOrigin,
    outcome::{GameOutcome, ProcessState, StopOutcome},
    readiness::ReadinessTimeout,
    runtime::{
        log::LogSignal,
        supervise::{
            LaunchId, RunningRun, StopStyle, Supervised, Watch, await_verdict_or_cleanup,
            cleanup_readiness_failure, ensure_machine, ensure_plan_role, ensure_profile_free,
            ensure_qualified, readiness_state,
        },
    },
};

/// The product folder the game client's default profile lives under.
const CLIENT_PRODUCT: &str = "ArmaReforger";

/// What the client-mode run is asked to reach.
#[derive(Clone, Debug, Eq, PartialEq)]
pub enum ClientTarget {
    /// Load a mission and reach its playing state. Expected outcome:
    /// [`GameOutcome::MissionLoaded`], measured at ~15 s warm.
    Mission(MissionRef),
    /// Boot to the main menu with the target add-on loaded. Expected
    /// outcome: [`GameOutcome::WorldLoadedNoGameMode`], ~4.5 s warm.
    Menu,
}

/// Which of the game executable's mutually exclusive modes this launch
/// runs.
///
/// An enum so the exclusivity is structural: `-world`, `-server`, and
/// `-client` cannot appear together because no value of this type
/// carries more than one of them, and the options only a host or only a
/// joiner can use live inside their variants.
#[derive(Clone, Debug, Eq, PartialEq)]
pub enum GameMode {
    /// A standalone local run: menu or mission, no replication.
    Client(ClientTarget),
    /// A listen server: hosts and plays in one process (`-server`).
    ListenServer {
        mission: MissionRef,
        options: ListenOptions,
    },
    /// Join a running server over replication (`-client`).
    Join {
        target: ConnectTarget,
        options: JoinOptions,
    },
}

impl GameMode {
    /// Each mode has exactly one expected terminal outcome.
    const fn expected(&self) -> GameOutcome {
        match self {
            Self::Client(ClientTarget::Menu) => GameOutcome::WorldLoadedNoGameMode,
            Self::Client(ClientTarget::Mission(_))
            | Self::ListenServer { .. }
            | Self::Join { .. } => GameOutcome::MissionLoaded,
        }
    }

    /// Warm measurements plus generous cold-start headroom; reporting a
    /// broken launch late is the cheaper mistake.
    #[expect(
        clippy::panic,
        reason = "the two literal default budgets are compile-reviewed to remain within ReadinessTimeout bounds"
    )]
    const fn default_budget(&self) -> ReadinessTimeout {
        let budget = match self {
            Self::Client(ClientTarget::Menu) => Duration::from_secs(60),
            Self::Client(ClientTarget::Mission(_))
            | Self::ListenServer { .. }
            | Self::Join { .. } => Duration::from_secs(120),
        };
        match ReadinessTimeout::new(budget) {
            Ok(budget) => budget,
            Err(_) => panic!("the default budgets sit inside the floor and ceiling"),
        }
    }

    /// The signals that condemn this mode's run. Join alone can fail on
    /// connection signatures; matching them on other modes would invent
    /// failure paths those modes cannot reach.
    const fn fatal(&self) -> &'static [LogSignal] {
        match self {
            Self::Client(_) | Self::ListenServer { .. } => {
                &[LogSignal::Crashed, LogSignal::GameInitFailed]
            }
            Self::Join { .. } => &[
                LogSignal::Crashed,
                LogSignal::GameInitFailed,
                LogSignal::JoinConnectFailed,
                LogSignal::JoinAddressMissing,
            ],
        }
    }
}

/// What a settled game run reports.
#[derive(Debug)]
pub struct GameSessionReport {
    /// The spawned process.
    pub pid: NonZeroU32,
    /// The launch-id token this run's argv and log carry.
    pub launch_id: String,
    /// The outcome the run reached — always the expected one; anything
    /// else returns as an error.
    pub outcome: GameOutcome,
    /// Whether the process outlived the verdict.
    pub process: ProcessState,
    /// The run's own log, located by launch-id attribution.
    pub console_log: PathBuf,
    /// Elapsed time from spawn to verdict.
    pub waited: Duration,
    /// How the run was settled; absent when it was held instead.
    pub stop: Option<StopOutcome>,
}

/// One game-executable launch, checked against the plan at construction.
#[derive(Debug)]
pub struct GameSession<'plan> {
    plan: &'plan LaunchPlan,
    mode: GameMode,
    options: GameOptions,
    origin: LaunchOrigin,
    budget: ReadinessTimeout,
}

impl<'plan> GameSession<'plan> {
    /// Accept a plan prepared for the game role whose executable is the
    /// launch-qualified client image; refuse anything else before a
    /// process exists.
    ///
    /// `origin` labels the run's argv with who claimed the launch
    /// (`-ductLaunchOrigin`, written beside the launch id). It is taken here
    /// rather than offered as an option because a caller is always in a
    /// position to say who it is, and a run that reaches the host unlabelled
    /// is indistinguishable from one this crate never started. Attribution
    /// only — never authority: see [`crate::launch::markers`].
    pub fn new(
        plan: &'plan LaunchPlan,
        mode: GameMode,
        origin: LaunchOrigin,
    ) -> Result<Self, PreflightErr> {
        ensure_plan_role(plan, EngineRole::Game)?;
        ensure_qualified(EngineRole::Game, plan.executable())?;
        Ok(Self {
            plan,
            budget: mode.default_budget(),
            mode,
            options: GameOptions::default(),
            origin,
        })
    }

    /// Replace the proven-baseline options.
    #[must_use]
    pub fn with_options(mut self, options: GameOptions) -> Self {
        self.options = options;
        self
    }

    /// Replace the mode's default readiness budget.
    #[must_use]
    pub const fn with_budget(mut self, budget: ReadinessTimeout) -> Self {
        self.budget = budget;
        self
    }

    /// Spawn, wait for the verdict, and settle the child.
    pub fn run(&self) -> Result<GameSessionReport, LaunchErr> {
        let (mut report, mut running) = self.launch()?;
        let stop = running.supervised_stop()?;
        report.process = running.state()?;
        report.stop = Some(stop);
        Ok(report)
    }

    /// Spawn, wait for the verdict, and hand the running child back.
    ///
    /// The caller holds the only handle; dropping it leaves the process
    /// running and only addressable through
    /// [`crate::launch::runtime::find_run`]-style attribution.
    pub fn run_held(&self) -> Result<(GameSessionReport, RunningRun), LaunchErr> {
        let (report, held) = self.launch()?;
        Ok((report, held.into_running()))
    }

    /// The full argv: shared options, the plan's values, the mode's own
    /// selector and options, the plan's profile, and the launch markers.
    fn compose_args(&self, launch_id: &LaunchId) -> Vec<OsString> {
        let mut args: Vec<OsString> = Vec::new();
        self.options.push_args(&mut args);
        if self.plan.loads_checkout() {
            // The game never reads `.meta` files itself: without a current resource database, a
            // checkout's resources fail their GUID lookups (`LAUNCH_ARGS.md` §3).
            args.push("-createDB".into());
        }
        args.push("-addonsDir".into());
        args.push(self.plan.addons_dir_argument().into());
        args.push("-addons".into());
        args.push(self.plan.game_addons_argument(self.options.helper).into());
        match &self.mode {
            GameMode::Client(ClientTarget::Menu) => {}
            GameMode::Client(ClientTarget::Mission(mission)) => {
                args.push("-world".into());
                args.push(mission.as_str().into());
            }
            GameMode::ListenServer { mission, options } => {
                args.push("-server".into());
                args.push(mission.as_str().into());
                options.push_args(&mut args);
            }
            GameMode::Join { target, options } => {
                args.push("-client".into());
                args.push(target.to_string().into());
                options.push_args(&mut args);
            }
        }
        if let LaunchProfile::Directory(dir) = self.plan.profile() {
            args.push("-profile".into());
            args.push(EnginePath::plain(dir).into());
        }
        args.push(launch_id.argument().into());
        args.push(self.origin.argument().into());
        args
    }

    fn launch(&self) -> Result<(GameSessionReport, Held), LaunchErr> {
        ensure_machine(self.plan)?;
        let profile_dir = match self.plan.profile() {
            LaunchProfile::EngineDefault => default_profile_dir(CLIENT_PRODUCT)
                .map_err(|_| PreflightErr::DefaultProfileNotFound)?,
            LaunchProfile::Directory(dir) => dir.clone(),
        };
        // Planning layer's stable default-profile API can return the
        // prospective known-folder location before the product has ever run.
        // Occupancy compares canonical paths, so make that location real just
        // as we do an explicit profile.
        std::fs::create_dir_all(&profile_dir).map_err(|source| PreflightErr::ProfileUnusable {
            path: profile_dir.clone(),
            source,
        })?;
        ensure_profile_free(&profile_dir)?;

        let launch_id = LaunchId::generate();
        let args = self.compose_args(&launch_id);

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
            settles: &[
                LogSignal::GameMissionLoaded,
                LogSignal::GameNoGameMode,
                LogSignal::GameEnteredMenu,
                LogSignal::GameWorldNotFound,
                LogSignal::GameAddonMissing,
            ],
            fatal: self.mode.fatal(),
        };

        let (finding, console_log) =
            await_verdict_or_cleanup(&mut supervised, &watch, self.budget)?;
        #[expect(
            clippy::expect_used,
            reason = "the caller's Watch settles only on the five configured game outcome signals"
        )]
        let observed = GameOutcome::from_signal(finding.signal)
            .expect("the watch settles only on the game outcome signals");

        let expected = self.mode.expected();
        let state = match readiness_state(&mut supervised, Some(&console_log)) {
            Ok(state) => state,
            Err(error) => return Err(cleanup_readiness_failure(&mut supervised, error)),
        };
        if observed != expected {
            let error = ReadinessErr::GameUnexpected {
                pid: supervised.pid,
                state,
                observed,
                expected,
                console_log: Some(console_log),
            };
            return Err(cleanup_readiness_failure(&mut supervised, error));
        }
        if let ProcessState::Exited { code } = state {
            return Err(ReadinessErr::GameExitedAfterOutcome {
                pid: supervised.pid,
                observed,
                code,
                console_log: Some(console_log),
            }
            .into());
        }

        let report = GameSessionReport {
            pid: supervised.pid,
            launch_id: launch_id.token().to_string(),
            outcome: observed,
            process: state,
            console_log,
            waited: supervised.waited(),
            stop: None,
        };
        Ok((
            report,
            Held {
                supervised,
                launch_id,
            },
        ))
    }
}

/// A verdict-settled child not yet stopped or handed out.
struct Held {
    supervised: Supervised,
    launch_id: LaunchId,
}

impl Held {
    fn supervised_stop(&mut self) -> Result<StopOutcome, crate::StopErr> {
        // The client has a window; ask it to close before terminating.
        self.supervised.stop(StopStyle::CloseThenKill {
            grace: crate::launch::runtime::stop_policy::StopPolicy::DEFAULT_GRACE,
        })
    }

    fn state(&mut self) -> Result<ProcessState, crate::StopErr> {
        self.supervised.state()
    }

    fn into_running(self) -> RunningRun {
        RunningRun::new(self.supervised, &self.launch_id)
    }
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    reason = "game-policy tests use a lexically valid mission fixture to reach every mode"
)]
mod tests {
    use std::net::{IpAddr, Ipv4Addr};

    use super::*;

    fn mission() -> MissionRef {
        MissionRef::explicit("{ECC61978EDCC2B5A}Missions/23_Campaign.conf")
            .expect("the fixture reference is lexically valid")
    }

    #[test]
    fn each_game_mode_owns_its_expected_outcome_budget_and_fatal_signals() {
        let menu = GameMode::Client(ClientTarget::Menu);
        assert_eq!(menu.expected(), GameOutcome::WorldLoadedNoGameMode);
        assert_eq!(menu.default_budget().duration(), Duration::from_secs(60));
        assert_eq!(
            menu.fatal(),
            &[LogSignal::Crashed, LogSignal::GameInitFailed]
        );

        for mode in [
            GameMode::Client(ClientTarget::Mission(mission())),
            GameMode::ListenServer {
                mission: mission(),
                options: ListenOptions::default(),
            },
        ] {
            assert_eq!(mode.expected(), GameOutcome::MissionLoaded);
            assert_eq!(mode.default_budget().duration(), Duration::from_secs(120));
            assert_eq!(
                mode.fatal(),
                &[LogSignal::Crashed, LogSignal::GameInitFailed]
            );
        }

        let join = GameMode::Join {
            target: ConnectTarget::Address(IpAddr::V4(Ipv4Addr::LOCALHOST)),
            options: JoinOptions::default(),
        };
        assert_eq!(join.expected(), GameOutcome::MissionLoaded);
        assert_eq!(join.default_budget().duration(), Duration::from_secs(120));
        assert_eq!(
            join.fatal(),
            &[
                LogSignal::Crashed,
                LogSignal::GameInitFailed,
                LogSignal::JoinConnectFailed,
                LogSignal::JoinAddressMissing,
            ]
        );
    }
}
