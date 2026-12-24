//! enfusion-logistics - Arma Reforger installation, content, and runtime control
//! ==================================================================
//!
//! The crate resolves Reforger installations, manages Workshop add-ons,
//! prepares validated launch plans, and supervises the game client,
//! dedicated server, and Enfusion Workbench.
//!
//! # List installed Workshop add-ons
//!
//! [`Inventory::scan`] reads a local add-on directory without launching the
//! game or contacting the Workshop. Check [`Inventory::issues`] even when
//! the scan found add-ons. An unreadable entry can leave the list incomplete.
//!
//! ```no_run
//! use enfusion_logistics::Inventory;
//!
//! let inventory = Inventory::scan("profile/addons");
//! for addon in inventory.addons() {
//!     println!("{} {} {}", addon.id(), addon.name(), addon.version());
//! }
//! for issue in inventory.issues() {
//!     eprintln!("{}: {}", issue.path.display(), issue.message);
//! }
//! ```
//!
//! # Launching Reforger
//!
//! A [`LaunchPlan`] is the boundary between resolution and execution. It
//! carries the resolved executable, project, add-on roots, and profile.
//! Role-specific sessions in [`launch`] recheck the host, compose engine
//! arguments from validated types in [`launch::arguments`], retain the
//! spawned process handle, and require attributed readiness evidence.
//!
//! Every add-on capability keys on [`ModId`], the sixteen-digit hexadecimal
//! identifier the Workshop assigns to a published add-on.
//!
//! The optional `pak` module retains structural archive provenance and
//! exact virtual paths while reading, extracting, or writing Enfusion PAKs.
//!
//! The optional `game_data` module binds a validated game installation to
//! Reforger-specific packed-content lookup and source-corpus preparation.
//!
//! An [`Installation`] snapshot carries the game, dedicated-server, and
//! Enfusion Workbench roles ([`GameBinary`], [`ServerBinary`],
//! [`WorkbenchBinary`]) together with the Steam evidence behind them, so
//! content management and runtime control use the same executable evidence.
//!
//! Core APIs accept explicit evidence such as paths and executables.
//! Convenience constructors resolve binaries through [`steamapps_scan`],
//! whose public types this crate re-exports as [`steam`] so consumers need no
//! direct dependency on it.
//!
//! Host and log inspection are read-only. Raw command-line access is explicit
//! because engine arguments can carry credentials; ordinary debug and CLI
//! representations are redacted.

mod host_path;

pub mod addons;
#[cfg(feature = "game-data")]
pub mod game_data;
pub mod installation;
pub mod launch;
#[cfg(feature = "pak")]
pub mod pak;
pub mod resource;
#[cfg(any(test, feature = "testkit"))]
pub mod testkit;

pub use bytesize::ByteSize;
pub use installation::steam;

#[cfg(feature = "workshop")]
pub use addons::workshop::{
    AcquisitionErr, AcquisitionReport, AcquisitionState, AddonMetadata, AddonRequest,
    DEFAULT_METADATA_CACHE_CAPACITY, DEFAULT_METADATA_CACHE_TTL, Downloader, DurationRole,
    Freshness, LookupSubject, MetadataErr, MetadataLookup, SearchHit, SearchPage, SearchQuery,
    SortOrder, TargetRole, WORKSHOP_URL, WorkshopAuthor, WorkshopClient, WorkshopDependency,
    WorkshopScenario,
};
pub use addons::{
    AddonVersion, AddonVersionErr, ModId, ModIdErr,
    inventory::{
        AddonLocation, DependencyWarning, GprojCandidates, GprojLocation, InstalledAddon,
        InstalledDependency, Inventory, InventoryIssue, InventoryIssueKind, LookupErr,
        RemovalOutcome, RemovalReport, RemovalState, RemoveErr, SERVER_DATA_FILE_NAME,
        find_gproj_candidates,
    },
    project::{
        DependencyFinding, DependencyResolution, GprojIdentity, GprojReadErr, MissionScanErr,
        ResolvedDependency, choose_location, enumerate_missions, read_gproj_text,
        resolve_dependencies,
    },
    store::{AcquiredContent, AddonStore, StoreDisposition, StoreErr},
};

pub use installation::{
    ClientPathErr, ClientWorkshop, EngineRole, GameBinary, InstallErr, Installation,
    REFORGER_APP_ID, REFORGER_SERVER_APP_ID, REFORGER_TOOLS_APP_ID, ReforgerGame, ReforgerServer,
    ReforgerWorkbench, ResolvedRole, RoleDetail, ServerBinary, WorkbenchBinary,
    default_profile_dir, documents_candidates, documents_folder,
};

pub use launch::{
    arguments::ParamErr,
    error::{LaunchErr, PreflightErr, ReadinessErr, SpawnErr, StopErr},
    markers::{
        EffectiveProfile, EffectiveSettings, LaunchMarkers, LaunchOrigin, LaunchOriginErr,
        LibraryLaunchRole, McpSessionId,
    },
    outcome::{GameOutcome, ProcessState, StopOutcome, WorkbenchStartup},
    plan::{
        Acquire, AddonProvenance, LaunchPlan, LaunchProfile, PlannedAddon, PrepareErr, ProjectErr,
        ProjectRef,
    },
    readiness::{ReadinessTimeout, ReadinessTimeoutErr},
    runtime::{
        host::{
            ArgvEvidence, CrashReporterSweep, EmergencyStop, EndpointAttribution, EndpointSource,
            EndpointUnknown, EngineProcess, StopByPidErr, SweptReporter, UnsweptCrashReporter,
            WorkbenchEndpointStatus, WorkbenchMachineDefaults, stop_game_pid,
        },
        log::{
            ArtifactFindings, ArtifactOrigin, ArtifactScan, CliParamsField, CliParamsFinding,
            CliParamsInvocation, CliParamsIssue, CliParamsReport, CrashArtifacts, LogFinding,
            LogSignal, LogWindow, SessionArtifact, SessionLog, SessionLogContents,
            SessionLogInspection, SessionSweepErr, UnpreservedArtifact, read_window,
            session_findings,
        },
        process::{GameProcessKind, LiveProcess, PortHolder, TcpListenerEntry},
    },
    workbench::{
        DEFAULT_LSP_PORT, DEFAULT_NET_API_PORT, EndpointConfig, EndpointsCollideErr,
        WorkbenchEndpoints,
    },
};
