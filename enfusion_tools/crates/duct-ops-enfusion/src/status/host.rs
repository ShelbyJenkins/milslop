//! duct-ops-enfusion - Host status
//! ==============================

use std::{
    num::{NonZeroU16, NonZeroU32},
    path::Path,
};

use enfusion_logistics::{
    ArgvEvidence, EffectiveProfile, EndpointAttribution, EndpointUnknown, EngineProcess,
    GameProcessKind, LaunchOrigin,
    launch::{EnginePath, runtime::host},
};
use jiff::Timestamp;
use serde::Serialize;

use crate::{Refusal, report::timestamp};

#[derive(Debug, Serialize)]
#[serde(tag = "state", rename = "observed")]
pub struct HostStatus {
    pub observed_at: String,
    pub game: GameStatus,
    pub workbench: WorkbenchStatus,
}

#[derive(Debug, Serialize)]
pub struct GameStatus {
    pub processes: Vec<GameProcess>,
}

#[derive(Debug, Serialize)]
pub struct GameProcess {
    pub target: GameTarget,
    #[serde(flatten)]
    pub process: ProcessFacts,
}

#[derive(Clone, Copy, Debug, Eq, Ord, PartialEq, PartialOrd, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum GameTarget {
    GameClient,
    DedicatedServer,
}

#[derive(Debug, Serialize)]
pub struct WorkbenchStatus {
    pub instances: Vec<WorkbenchInstance>,
}

#[derive(Debug, Serialize)]
#[serde(tag = "target", rename = "workbench")]
pub struct WorkbenchInstance {
    #[serde(flatten)]
    pub process: ProcessFacts,
    pub endpoint: Endpoints,
}

#[derive(Debug, Serialize)]
pub struct ProcessFacts {
    pub pid: NonZeroU32,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub parent_pid: Option<NonZeroU32>,
    pub image: String,
    pub origin: Origin,
    pub profile: Profile,
    /// Absolute project path when argv names exactly one .gproj.
    pub gproj: Option<String>,
}

#[derive(Clone, Copy, Debug, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum Origin {
    Mcp,
    Library,
    Cli,
    External,
    Unavailable,
}

#[derive(Debug, Serialize)]
#[serde(tag = "kind", rename_all = "snake_case")]
pub enum Profile {
    EngineDefault,
    Explicit { path: String, absolute: bool },
    Indeterminate,
    Unavailable,
}

#[derive(Debug, Serialize)]
pub struct Endpoints {
    #[serde(with = "Endpoint")]
    pub net_api: EndpointAttribution,
    #[serde(with = "Endpoint")]
    pub lsp: EndpointAttribution,
}

#[derive(Serialize)]
#[serde(
    remote = "EndpointAttribution",
    tag = "state",
    rename_all = "snake_case"
)]
enum Endpoint {
    Disabled,
    Serving {
        port: NonZeroU16,
    },
    NotServing {
        port: NonZeroU16,
    },
    Unknown {
        #[serde(with = "UnknownReason")]
        reason: EndpointUnknown,
    },
}

#[derive(Serialize)]
#[serde(remote = "EndpointUnknown", rename_all = "snake_case")]
enum UnknownReason {
    ArgvUnreadable,
    SettingsClaimAmbiguous,
    SettingsFileUnreadable,
    PortUnreadable,
}

impl HostStatus {
    /// Observe recognized game processes and the listeners attributed to each Workbench.
    pub fn observe() -> Result<Self, Refusal> {
        let processes = host::engine_processes().map_err(Refusal::EngineProcesses)?;
        let instances = host::workbench_endpoints_for(&processes)
            .map_err(Refusal::WorkbenchEndpoints)?
            .map(|(row, status)| WorkbenchInstance {
                process: ProcessFacts::from(row),
                endpoint: Endpoints {
                    net_api: status.net_api,
                    lsp: status.lsp,
                },
            })
            .collect();

        let mut games: Vec<_> = processes
            .iter()
            .filter_map(|row| {
                let target = match row.process.game_kind()? {
                    GameProcessKind::Client => GameTarget::GameClient,
                    GameProcessKind::DedicatedServer => GameTarget::DedicatedServer,
                };
                Some(GameProcess {
                    target,
                    process: ProcessFacts::from(row),
                })
            })
            .collect();
        games.sort_by_key(|game| (game.target, game.process.pid));
        Ok(Self {
            observed_at: timestamp(Timestamp::now()),
            game: GameStatus { processes: games },
            workbench: WorkbenchStatus { instances },
        })
    }
}

impl From<&EngineProcess> for ProcessFacts {
    fn from(row: &EngineProcess) -> Self {
        let evidence = row.evidence.as_ref();
        let origin = match evidence.map(|argv| argv.markers.origin.as_ref()) {
            Some(Some(LaunchOrigin::Mcp { .. })) => Origin::Mcp,
            Some(Some(LaunchOrigin::Library { .. })) => Origin::Library,
            Some(Some(LaunchOrigin::Cli)) => Origin::Cli,
            Some(None) => Origin::External,
            None => Origin::Unavailable,
        };
        let profile = match evidence.map(|argv| &argv.profile) {
            Some(EffectiveProfile::EngineDefault) => Profile::EngineDefault,
            Some(EffectiveProfile::Explicit(path)) => Profile::Explicit {
                path: EnginePath::plain(Path::new(path)),
                absolute: Path::new(path).is_absolute(),
            },
            Some(EffectiveProfile::Indeterminate) => Profile::Indeterminate,
            None => Profile::Unavailable,
        };
        Self {
            pid: row.process.pid,
            parent_pid: row.process.parent_pid,
            image: row.process.image.clone(),
            origin,
            profile,
            gproj: evidence
                .and_then(ArgvEvidence::project_path)
                .as_deref()
                .map(EnginePath::plain),
        }
    }
}
