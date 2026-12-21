use std::{
    fs, io,
    net::SocketAddr,
    num::{NonZeroU16, NonZeroU32},
    path::Path,
    str::FromStr,
};

use enfusion_logistics::{
    Acquire, AddonStore, EngineRole, LaunchErr, LaunchOrigin, LaunchPlan, ModId, ProjectRef,
    ReadinessTimeout,
    launch::{
        ClientTarget, DedicatedOptions, DedicatedSession, GameMode, GameOptions, GameSession,
        JoinOptions, ListenOptions, MissionRef, RunningRun,
        arguments::{display::MaxFps, scripting::VmErrorMode, session::ConnectTarget},
    },
};
use serde::Serialize;

use super::{GameRole, Script};
use crate::{Refusal, addons::AbsolutePath, report::path_text, state::ProjectProfile};

#[derive(Clone, Debug)]
pub struct GameProject(AbsolutePath);

impl FromStr for GameProject {
    type Err = io::Error;

    fn from_str(value: &str) -> Result<Self, Self::Err> {
        let path: AbsolutePath = value.parse()?;
        if value.chars().any(char::is_control) || !Self::is_project(path.as_ref()) {
            return Err(io::Error::new(
                io::ErrorKind::InvalidInput,
                "expected a .gproj path without control characters",
            ));
        }
        Ok(Self(path))
    }
}

impl GameProject {
    fn is_project(path: &Path) -> bool {
        path.extension()
            .is_some_and(|ext| ext.eq_ignore_ascii_case("gproj"))
    }
}

#[derive(Clone, Copy, Serialize)]
pub struct ServerAddress(pub(super) SocketAddr);

impl std::fmt::Display for ServerAddress {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        self.0.fmt(f)
    }
}

impl FromStr for ServerAddress {
    type Err = &'static str;

    fn from_str(value: &str) -> Result<Self, Self::Err> {
        let address: SocketAddr = value.parse().map_err(|_| "expected a server IP:port")?;
        if address.port() == 0 || address.ip().is_unspecified() {
            return Err("expected a specific server IP and a port from 1 to 65535");
        }
        Ok(Self(address))
    }
}

#[derive(Clone, Copy)]
pub enum LaunchMode<'a> {
    Standalone {
        mission: Option<&'a MissionRef>,
        no_sound: bool,
    },
    ListenServer {
        mission: Option<&'a MissionRef>,
        no_sound: bool,
        script_console: bool,
    },
    Dedicated {
        mission: Option<&'a MissionRef>,
        script_console: bool,
    },
    Join {
        address: ServerAddress,
        interactive: bool,
        no_sound: bool,
        script_console: bool,
    },
}

#[derive(Serialize)]
#[serde(tag = "state", rename = "started")]
pub struct Started {
    project: Project,
    addon_versions: std::collections::BTreeMap<ModId, enfusion_logistics::AddonVersion>,
    #[serde(flatten)]
    target: Target,
    pid: NonZeroU32,
    #[serde(skip_serializing_if = "Option::is_none")]
    process_creation_time: Option<u64>,
    waited_ms: u128,
    launch_id: String,
    profile: String,
    #[serde(skip_serializing_if = "Option::is_none")]
    bind_port: Option<NonZeroU16>,
    #[serde(skip)]
    pub running: RunningRun,
}

#[derive(Serialize)]
#[serde(rename_all = "snake_case")]
enum Target {
    Mission(String),
    Address(ServerAddress),
}

#[derive(Serialize)]
struct Project {
    gproj: String,
    guid: ModId,
}

impl LaunchMode<'_> {
    #[must_use]
    pub const fn interactive(self) -> bool {
        matches!(self, Self::Join { interactive, .. } if interactive)
    }

    #[must_use]
    pub const fn role(self) -> GameRole {
        match self {
            Self::Standalone { .. } => GameRole::Standalone,
            Self::ListenServer { .. } => GameRole::ListenServer,
            Self::Dedicated { .. } => GameRole::Dedicated,
            Self::Join { .. } => GameRole::Join,
        }
    }

    fn prepare(
        self,
        project: &GameProject,
        addons: Acquire,
    ) -> Result<(LaunchPlan, String, bool), Refusal> {
        let path = project.0.as_ref();
        let canonical = fs::canonicalize(path).map_err(|source| Refusal::GameProject {
            path: path.to_owned(),
            source,
        })?;
        let (role, console) = match self {
            Self::Standalone { .. } => (EngineRole::Game, true),
            Self::ListenServer { script_console, .. } | Self::Join { script_console, .. } => {
                (EngineRole::Game, script_console)
            }
            Self::Dedicated { script_console, .. } => (EngineRole::Dedicated, script_console),
        };
        let profile = ProjectProfile::Game(self.role()).directory(&canonical)?;
        if console {
            Script::install(&profile).map_err(Refusal::ScriptHelper)?;
        }
        let profile_text = path_text(&profile)?;
        let plan = AddonStore::discover_for_project(&canonical)?.prepare_in_profile(
            role,
            ProjectRef::Gproj(canonical),
            addons,
            profile,
        )?;
        Ok((plan, profile_text, console))
    }
}

impl Started {
    pub fn start_with_addons(
        mode: LaunchMode<'_>,
        project: &GameProject,
        budget: Option<ReadinessTimeout>,
        max_fps: Option<MaxFps>,
        origin: LaunchOrigin,
        addons: Acquire,
    ) -> Result<Self, Refusal> {
        let (plan, profile_text, console) = mode.prepare(project, addons)?;
        let project = Project {
            gproj: path_text(plan.target_gproj())?,
            guid: plan.target().id,
        };
        let select_mission = |mission: Option<&MissionRef>| -> Result<_, Refusal> {
            let mission = mission
                .cloned()
                .map_or_else(|| MissionRef::auto(&plan), Ok)?;
            Ok((Target::Mission(mission.as_str().to_owned()), mission))
        };
        let start_error = |source| match crate::addons::WorkshopRevision::startup(&plan, &source) {
            Some(addon) => Refusal::GameStartAddon {
                source,
                addon: Box::new(addon),
            },
            None => Refusal::GameStart(source),
        };
        let helper = console.then_some(Script::HELPER);
        let scripting = || enfusion_logistics::launch::options::ScriptOptions {
            vm_error_mode: console.then_some(VmErrorMode::LogOnly),
            ..Default::default()
        };
        let start_client = |game_mode, no_sound, origin, target| -> Result<_, Refusal> {
            let mut options = GameOptions {
                helper,
                scripting: scripting(),
                ..Default::default()
            };
            options.presentation.no_sound = no_sound;
            options.presentation.max_fps = max_fps;
            let mut session = GameSession::new(&plan, game_mode, origin)
                .map_err(LaunchErr::from)?
                .with_options(options);
            if let Some(budget) = budget {
                session = session.with_budget(budget);
            }
            let (report, run) = session.run_held().map_err(start_error)?;
            Ok((run, report.waited, target, None))
        };
        let (running, waited, target, bind_port) = match mode {
            LaunchMode::Dedicated { mission, .. } => {
                let (target, mission) = select_mission(mission)?;
                let defaults = DedicatedOptions::default();
                let options = DedicatedOptions {
                    helper,
                    scripting: scripting(),
                    max_fps: max_fps.or(defaults.max_fps),
                    ..defaults
                };
                let mut session = DedicatedSession::new(&plan, mission, origin)
                    .map_err(LaunchErr::from)?
                    .with_options(options);
                if let Some(budget) = budget {
                    session = session.with_budget(budget);
                }
                let (report, run) = session.run_held().map_err(start_error)?;
                (run, report.waited, target, Some(report.bind_port))
            }
            LaunchMode::Standalone { mission, no_sound }
            | LaunchMode::ListenServer {
                mission, no_sound, ..
            } => {
                let (target, mission) = select_mission(mission)?;
                let game_mode = if matches!(mode, LaunchMode::Standalone { .. }) {
                    GameMode::Client(ClientTarget::Mission(mission))
                } else {
                    GameMode::ListenServer {
                        mission,
                        options: ListenOptions::default(),
                    }
                };
                start_client(game_mode, no_sound, origin, target)?
            }
            LaunchMode::Join {
                address, no_sound, ..
            } => {
                let game_mode = GameMode::Join {
                    target: ConnectTarget::Endpoint(address.0),
                    options: JoinOptions::default(),
                };
                start_client(game_mode, no_sound, origin, Target::Address(address))?
            }
        };
        Ok(Self {
            project,
            addon_versions: plan.addon_versions(),
            target,
            pid: running.pid(),
            process_creation_time: running.creation_time(),
            waited_ms: waited.as_millis(),
            launch_id: running.launch_id().to_owned(),
            profile: profile_text,
            bind_port,
            running,
        })
    }
}
