//! enfusion-logistics - Acquisition model
//! ===========================================
//!
//! Typed requests, reports, states, and failures form the public boundary
//! around dedicated-server acquisition.

use std::{
    fmt::{self, Display, Formatter},
    io,
    path::{Path, PathBuf},
    time::Duration,
};

use crate::{AddonVersion, ClientPathErr, InstalledAddon, InventoryIssue, MetadataErr, ModId};
use thiserror::Error;

/// One explicitly requested Workshop add-on and optional revision pin.
#[derive(Clone, Debug, Eq, Ord, PartialEq, PartialOrd, serde::Serialize)]
pub struct AddonRequest {
    id: ModId,
    #[serde(skip_serializing_if = "Option::is_none")]
    version: Option<AddonVersion>,
}

impl AddonRequest {
    /// Request the latest published revision of an add-on.
    #[must_use]
    pub const fn latest(id: ModId) -> Self {
        Self { id, version: None }
    }

    /// Request one exact published revision of an add-on.
    #[must_use]
    pub const fn pinned(id: ModId, version: AddonVersion) -> Self {
        Self {
            id,
            version: Some(version),
        }
    }

    /// Requested add-on identity.
    #[must_use]
    pub const fn id(&self) -> ModId {
        self.id
    }

    /// Optional exact revision pin.
    #[must_use]
    pub const fn version(&self) -> Option<&AddonVersion> {
        self.version.as_ref()
    }
}

/// Final process and filesystem evidence from one acquisition attempt.
#[derive(Clone, Debug, Eq, PartialEq, serde::Serialize)]
pub struct AcquisitionReport {
    /// Overall acquisition outcome.
    pub state: AcquisitionState,
    /// Explicit caller requests.
    pub requested: Vec<AddonRequest>,
    /// Exact revisions used for completion checks and server configuration.
    pub resolved: Vec<AddonRequest>,
    /// Canonical directory passed to `-addonDownloadDir`.
    pub download_directory: PathBuf,
    /// Canonical `addons` child containing installed revisions.
    pub addons_dir: PathBuf,
    /// Whether this call needed to start the dedicated server.
    pub process_started: bool,
    /// Dedicated-server exit code when it exited before termination.
    #[serde(skip_serializing_if = "Option::is_none")]
    pub process_status: Option<i32>,
    /// Requested and transitively required revisions found complete.
    pub installed: Vec<InstalledAddon>,
    /// Revisions that newly appeared or changed during this call.
    pub arrived: Vec<InstalledAddon>,
    /// Known requested or transitive requirements still missing.
    pub pending: Vec<AddonRequest>,
    /// Partial-state diagnostics from the final target scan.
    pub inventory_issues: Vec<InventoryIssue>,
    /// Retained run directory containing config and process output on failure.
    #[serde(skip_serializing_if = "Option::is_none")]
    pub artifacts: Option<PathBuf>,
    /// Supervision, termination, or cleanup detail when present.
    #[serde(skip_serializing_if = "Option::is_none")]
    pub message: Option<String>,
}

/// Overall state of a dedicated-server acquisition.
#[derive(Clone, Copy, Debug, Eq, PartialEq, serde::Serialize)]
#[serde(rename_all = "snake_case")]
pub enum AcquisitionState {
    /// Every known requested and transitive requirement is complete.
    Complete,
    /// The dedicated server exited before all requirements completed.
    ServerExited,
    /// The configured timeout expired with requirements pending.
    TimedOut,
    /// Installed manifests required incompatible versions of one identity.
    RequirementConflict,
    /// The child process could no longer be supervised safely.
    SupervisionFailed,
}

/// Failure before a supervised acquisition could produce a report.
#[derive(Debug, Error)]
pub enum AcquisitionErr {
    /// The conventional game-client target could not be resolved.
    #[error("could not resolve client Workshop directory: {0}")]
    ClientPath(#[source] ClientPathErr),
    /// Workshop metadata could not resolve a latest-version request.
    #[error("could not resolve acquisition revision: {0}")]
    Metadata(#[source] MetadataErr),
    /// A latest-version request named no published add-on.
    #[error("Workshop add-on {id} does not exist")]
    UnknownAddon {
        /// Missing Workshop identity.
        id: ModId,
    },
    /// The dedicated-server executable was missing or unsafe.
    #[error(fmt = fmt_server_path)]
    ServerPath {
        /// Rejected executable path.
        path: PathBuf,
        /// Filesystem failure when present.
        source: Option<io::Error>,
        /// Validation detail.
        message: String,
    },
    /// A scratch, download, or add-ons directory was unavailable or unsafe.
    #[error(fmt = fmt_directory)]
    Directory {
        /// Directory role.
        role: TargetRole,
        /// Rejected directory path.
        path: PathBuf,
        /// Filesystem failure when present.
        source: Option<io::Error>,
        /// Validation detail.
        message: String,
    },
    /// Scratch and download boundaries overlap.
    #[error(fmt = fmt_overlapping_roots)]
    OverlappingRoots {
        /// Canonical target passed to `-addonDownloadDir`.
        download_directory: PathBuf,
        /// Canonical scratch root.
        scratch_root: PathBuf,
    },
    /// The same add-on identity appeared more than once in one request.
    #[error("add-on {id} appears more than once in the request")]
    DuplicateRequest {
        /// Repeated identity.
        id: ModId,
    },
    /// A timeout or polling duration violated its invariant.
    #[error("invalid {role} duration: {value:?}")]
    InvalidDuration {
        /// Duration role.
        role: DurationRole,
        /// Rejected value.
        value: Duration,
    },
    /// A per-run scratch directory could not be allocated.
    #[error("could not allocate a run below '{scratch_root}': {source}")]
    CreateRun {
        /// Intended scratch root.
        scratch_root: PathBuf,
        /// Last filesystem failure.
        source: io::Error,
    },
    /// A UDP bind port could not be allocated for the throwaway server.
    #[error("could not allocate UDP port: {0}")]
    AllocatePort(#[source] io::Error),
    /// The throwaway server configuration could not be serialized.
    #[error("could not serialize server configuration: {0}")]
    SerializeConfig(#[source] serde_json::Error),
    /// The throwaway server configuration could not be written.
    #[error("could not write '{path}': {source}")]
    WriteConfig {
        /// Configuration path.
        path: PathBuf,
        /// Filesystem failure.
        source: io::Error,
    },
    /// A process output capture could not be created.
    #[error("could not create '{path}': {source}")]
    CreateOutput {
        /// Output path.
        path: PathBuf,
        /// Filesystem failure.
        source: io::Error,
    },
    /// A process output capture could not be reopened for supervision.
    #[error("could not read process output '{path}': {source}")]
    OpenOutput {
        /// Output path.
        path: PathBuf,
        /// Filesystem failure.
        source: io::Error,
    },
    /// The dedicated server could not be spawned.
    #[error("could not start dedicated server '{executable}': {source}")]
    Spawn {
        /// Validated executable path.
        executable: PathBuf,
        /// Process creation failure.
        source: io::Error,
    },
}

impl AcquisitionErr {
    fn fmt_path_failure(
        formatter: &mut Formatter<'_>,
        role: &str,
        path: &Path,
        message: &str,
        source: Option<&io::Error>,
    ) -> fmt::Result {
        if let Some(source) = source {
            write!(
                formatter,
                "invalid {role} '{}': {message}: {source}",
                path.display()
            )
        } else {
            write!(formatter, "invalid {role} '{}': {message}", path.display())
        }
    }
}

#[expect(
    clippy::ref_option,
    reason = "thiserror formatter hooks receive references to enum fields"
)]
fn fmt_server_path(
    path: &Path,
    source: &Option<io::Error>,
    message: &str,
    formatter: &mut Formatter<'_>,
) -> fmt::Result {
    AcquisitionErr::fmt_path_failure(
        formatter,
        "server executable",
        path,
        message,
        source.as_ref(),
    )
}

#[expect(
    clippy::ref_option,
    clippy::trivially_copy_pass_by_ref,
    reason = "thiserror formatter hooks receive references to enum fields"
)]
fn fmt_directory(
    role: &TargetRole,
    path: &Path,
    source: &Option<io::Error>,
    message: &str,
    formatter: &mut Formatter<'_>,
) -> fmt::Result {
    let role = role.to_string();
    AcquisitionErr::fmt_path_failure(formatter, &role, path, message, source.as_ref())
}

fn fmt_overlapping_roots(
    download_directory: &Path,
    scratch_root: &Path,
    formatter: &mut Formatter<'_>,
) -> fmt::Result {
    write!(
        formatter,
        "download directory '{}' and scratch root '{}' overlap",
        download_directory.display(),
        scratch_root.display()
    )
}

/// Filesystem role associated with an acquisition directory failure.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum TargetRole {
    /// Caller-selected scratch root.
    Scratch,
    /// Caller-selected `-addonDownloadDir` target.
    Download,
    /// `addons` child below the download target.
    Addons,
}

impl Display for TargetRole {
    fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
        formatter.write_str(match self {
            Self::Scratch => "scratch root",
            Self::Download => "download directory",
            Self::Addons => "add-ons directory",
        })
    }
}

/// Timing role associated with an invalid acquisition duration.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum DurationRole {
    /// Whole acquisition deadline.
    Timeout,
    /// Filesystem and process sampling interval.
    PollInterval,
}

impl Display for DurationRole {
    fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
        formatter.write_str(match self {
            Self::Timeout => "acquisition timeout",
            Self::PollInterval => "poll interval",
        })
    }
}
