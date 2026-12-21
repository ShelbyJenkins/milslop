//! duct-ops-enfusion - Operation refusals
//! ======================================

use std::{io, num::NonZeroU32, path::PathBuf};

use enfusion_logistics::{
    AcquisitionErr, GprojReadErr, InstallErr, LaunchErr, LookupErr, MetadataErr, ModId, PrepareErr,
    RemoveErr, StopByPidErr, StoreErr, launch::MissionSelectErr, pak::PakExtractErr,
};
use serde::{Serialize, Serializer, ser::SerializeStruct};
use thiserror::Error;

/// A command that could not produce its operation report.
#[derive(Debug, Error)]
pub enum Refusal {
    #[error("could not resolve game project '{}': {source}", path.display())]
    GameProject { path: PathBuf, source: io::Error },
    #[error("could not resolve the game profile directory: {0}")]
    GameDirectory(#[source] StoreErr),
    #[error("could not install the script console: {0}")]
    ScriptHelper(#[source] io::Error),
    #[error("the game is no longer running or was started by a different caller")]
    ScriptTarget,
    #[error(
        "Retail has no script console. For diagnostic multiplayer, enable script_console on the host and all clients."
    )]
    ScriptDisabled,
    #[error("could not dispatch the script: {0}")]
    ScriptDispatch(#[source] io::Error),
    #[error("could not prepare game add-ons: {0}")]
    GamePreparation(#[from] PrepareErr),
    #[error("could not select a mission: {0}")]
    Mission(#[from] MissionSelectErr),
    #[error("could not start game: {}", crate::logs::redact(&.0.to_string()))]
    GameStart(#[from] LaunchErr),
    #[error("retail join failed: {0}")]
    Retail(String),
    #[error("could not start game: {}", crate::logs::redact(&source.to_string()))]
    GameStartAddon {
        source: LaunchErr,
        addon: Box<crate::addons::WorkshopRevision>,
    },
    #[error("could not identify the game run: {0}")]
    GameLookup(#[source] io::Error),
    #[error("{count} live engine processes carry the launch ID")]
    GameAmbiguous { count: usize },
    #[error("pid {pid} runs '{image}', which does not match the requested role")]
    GameRole { pid: NonZeroU32, image: String },
    #[error("pid {pid} does not claim the supplied profile")]
    GameProfile { pid: NonZeroU32 },
    #[error("could not stop the game run: {0}")]
    GameStop(#[from] StopByPidErr),
    #[error("could not read engine processes: {0}")]
    EngineProcesses(#[source] io::Error),
    #[error("could not attribute Workbench endpoints: {0}")]
    WorkbenchEndpoints(#[source] io::Error),
    #[error("could not lock Workbench files: {0}")]
    WorkbenchLock(#[source] io::Error),
    #[error("Workbench or an add-on publication is using {0}")]
    WorkbenchBusy(String),
    #[error("could not resolve the Reforger installation: {0}")]
    Installation(#[from] InstallErr),
    #[error("a report path is not valid Unicode")]
    NonUnicodePath,
    #[error("log artifact '{path}' is not a discovered console.log or error.log{detail}")]
    ArtifactNotDiscovered { path: String, detail: String },
    #[error("log artifact '{path}' belongs to {matches} discovered sessions")]
    ArtifactAmbiguous { path: String, matches: usize },
    #[error("log artifact '{path}' resolves outside the discovered session's log files")]
    ArtifactOutsideSession { path: String },
    #[error("could not read log artifact '{path}': {source}")]
    ArtifactRead { path: String, source: io::Error },
    #[error("{active} live log sessions exceed the requested maximum of {maximum}")]
    LiveSessionLimit { active: usize, maximum: usize },
    #[error("could not discover the add-on inventory: {0}")]
    Inventory(#[from] StoreErr),
    #[error("could not read project '{path}': {source}")]
    ProjectRead { path: String, source: GprojReadErr },
    #[error("Workshop request failed: {0}")]
    Workshop(#[from] MetadataErr),
    #[error("Workshop add-on {0} was not found. First publication requires Workbench.")]
    Unpublished(ModId),
    #[error("{0}")]
    Publish(String),
    #[error("could not acquire add-on: {0}")]
    Acquisition(#[from] AcquisitionErr),
    #[error("could not select removal root: {0}")]
    RemovalRoot(#[from] RemoveErr),
    #[error("could not select an installed copy: {0}")]
    Lookup(#[from] LookupErr),
    #[error("'{path}' is add-on {found}, requested {requested}")]
    IdentityMismatch {
        path: String,
        requested: ModId,
        found: ModId,
    },
    #[error("could not unpack add-on: {0}")]
    Unpack(#[from] PakExtractErr),
    #[error("could not identify the installed game content: {0}")]
    GameContent(#[from] enfusion_logistics::steam::ContentSignalErr),
    #[error("could not resolve the source corpus directory: {0}")]
    CorpusDirectory(#[source] StoreErr),
    #[error("could not prepare the source corpus: {0}")]
    SourceCorpus(#[from] enfusion_logistics::game_data::SourceCorpusErr),
}

impl Refusal {
    #[must_use]
    pub const fn code(&self) -> &'static str {
        match self {
            Self::GameDirectory(_) | Self::GamePreparation(_) | Self::ScriptHelper(_) => {
                "project-preparation-failed"
            }
            Self::Mission(MissionSelectErr::NoMissions { .. }) => "no-missions-to-select",
            Self::Mission(MissionSelectErr::Ambiguous { .. }) => "mission-ambiguous",
            Self::Mission(_) => "mission-selection-failed",
            Self::GameStart(_) | Self::GameStartAddon { .. } | Self::Retail(_) => "start-failed",
            Self::GameLookup(_) => "run-lookup-failed",
            Self::ScriptTarget => "script-target-unavailable",
            Self::ScriptDisabled => "script-console-disabled",
            Self::ScriptDispatch(_) => "script-dispatch-failed",
            Self::GameAmbiguous { .. } => "launch-id-ambiguous",
            Self::GameRole { .. } => "process-role-mismatch",
            Self::GameProfile { .. } => "profile-mismatch",
            Self::GameStop(_) => "process-stop-failed",
            Self::EngineProcesses(_) => "engine-process-observation-failed",
            Self::WorkbenchEndpoints(_) => "workbench-endpoint-observation-failed",
            Self::WorkbenchLock(_) => "workbench-lock-failed",
            Self::WorkbenchBusy(_) => "workbench-busy",
            Self::Installation(_) => "installation-unresolved",
            Self::NonUnicodePath => "non-unicode-path",
            Self::ArtifactNotDiscovered { .. } => "artifact-not-discovered",
            Self::ArtifactAmbiguous { .. } => "artifact-ambiguous",
            Self::ArtifactOutsideSession { .. } => "artifact-outside-session",
            Self::ArtifactRead { .. } => "artifact-read-failed",
            Self::LiveSessionLimit { .. } => "live-session-limit-exceeded",
            Self::Inventory(_) => "addon-inventory-unavailable",
            Self::GameProject { .. } | Self::ProjectRead { .. } => "project-unreadable",
            Self::Workshop(_) => "workshop-request-failed",
            Self::Publish(_) => "publish-refused",
            Self::Unpublished(_) | Self::Acquisition(AcquisitionErr::UnknownAddon { .. }) => {
                "addon-unpublished"
            }
            Self::Acquisition(_) => "download-failed",
            Self::RemovalRoot(RemoveErr::UnknownRoot { .. }) => "root-not-scanned",
            Self::RemovalRoot(RemoveErr::ResolveRoot { .. }) => "remove-root-unresolved",
            Self::Lookup(LookupErr::NotInstalled { .. } | LookupErr::PathNotInstalled { .. }) => {
                "addon-not-installed"
            }
            Self::Lookup(LookupErr::Ambiguous { .. }) => "addon-ambiguous",
            Self::Lookup(LookupErr::ResolvePath { .. }) => "addon-path-unresolved",
            Self::IdentityMismatch { .. } => "addon-id-mismatch",
            Self::Unpack(PakExtractErr::OutputExists { .. }) => "destination-exists",
            Self::Unpack(_) => "unpack-failed",
            Self::GameContent(_) => "game-content-unresolved",
            Self::CorpusDirectory(_) | Self::SourceCorpus(_) => "corpus-preparation-failed",
        }
    }
}

impl Serialize for Refusal {
    fn serialize<S: Serializer>(&self, serializer: S) -> Result<S::Ok, S::Error> {
        let (field_count, addon) = if let Self::GameStartAddon { addon, .. } = self {
            (4, Some(addon))
        } else {
            (3, None)
        };
        let mut result = serializer.serialize_struct("Refusal", field_count)?;
        result.serialize_field("state", "refused")?;
        result.serialize_field("code", self.code())?;
        result.serialize_field("message", &self.to_string())?;
        if let Some(addon) = addon {
            result.serialize_field("workshop_addon", addon)?;
        }
        result.end()
    }
}
