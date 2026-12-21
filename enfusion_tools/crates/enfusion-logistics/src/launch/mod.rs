//! enfusion-logistics - Launch planning and execution
//! =========================================
//!
//! Validated launch plans and arguments, role-specific sessions, and the
//! shared runtime that supervises their processes and attributed evidence.

pub mod arguments;
pub mod dedicated;
pub(crate) mod engine_path;
pub mod error;
pub mod game;
pub mod markers;
pub mod options;
pub mod outcome;
pub mod plan;
pub mod readiness;
pub mod runtime;
pub mod workbench;

pub use dedicated::{DedicatedOptions, DedicatedSession, DedicatedSessionReport, HostSettings};
pub use engine_path::EnginePath;
pub use error::{LaunchErr, PreflightErr, ReadinessErr, SpawnErr, StopErr};
pub use game::{
    ClientTarget, ConnectionValidation, GameMode, GameOptions, GameSession, GameSessionReport,
    JoinOptions, ListenOptions, MissionRef, MissionSelectErr, ServerIdentity,
};
pub use markers::{
    EffectiveProfile, EffectiveSettings, LaunchMarkers, LaunchOrigin, LaunchOriginErr,
    LibraryLaunchRole, McpSessionId,
};
pub use outcome::{GameOutcome, ProcessState, StopOutcome, WorkbenchStartup};
pub use plan::{
    Acquire, AddonProvenance, LaunchPlan, LaunchProfile, PlannedAddon, PrepareErr, ProjectErr,
    ProjectRef,
};
pub use readiness::{ReadinessTimeout, ReadinessTimeoutErr};
pub use runtime::{LaunchId, RunAttachment, RunningRun, find_run};
pub use workbench::{
    BuildDataJob, BuildDataReport, DEFAULT_LSP_PORT, DEFAULT_NET_API_PORT, EndpointConfig,
    EndpointsCollideErr, JobReport, LocalizationBuildJob, ModuleLoad, ModuleOpen, NavmeshJob,
    PackJob, PublishJob, ValidateJob, ValidateReport, ValidateVerdict, WorkbenchEndpoints,
    WorkbenchFatalSignal, WorkbenchOptions, WorkbenchSession, WorkbenchSessionReport,
};
