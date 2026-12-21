//! enfusion-logistics - Steam discovery evidence
//! ====================================
//!
//! The generic Steam inventory and diagnostic types surfaced by this crate.

pub use steamapps_scan::{
    AppInstall, AppMetadata, AttemptOutcome, ContentSignalErr, Diagnostic, DiagnosticKind,
    DiagnosticSeverity, Discovery, DiscoveryAttempt, DiscoverySource, DiscoveryStage,
    DiscoveryState, ExecutableMatch, ExecutablePath, ExecutableQuery, ExecutableTarget,
    FileVersion, InstallDir, InstalledDepot, LibraryRoot, MAX_STEAM_METADATA_BYTES, ManifestPath,
    MatchCardinality, MatchCompleteness, MatchErr, MatchReport, QueryErr, RelativeExecutablePath,
    StateFlags, SteamContentSignal, SteamInventory, SteamRoot, ValidationErr, ValidationErrKind,
    VersionErr,
};
