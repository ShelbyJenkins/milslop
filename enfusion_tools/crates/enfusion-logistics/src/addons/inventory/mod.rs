//! enfusion-logistics - Local Workshop inventory and removal
//! ==========================================================
//!
//! Workshop roots are scanned independently and produce a non-lossy
//! inventory. Complete downloads are read from `ServerData.json`; partial,
//! corrupt, unreadable, and unsafe entries remain visible as diagnostics.
//! Removal can target only locations retained by that inventory snapshot.

mod model;
mod removal;
mod scan;

use std::{
    collections::BTreeSet,
    ffi::OsStr,
    fs::{self, File},
    io::{self, ErrorKind, Read},
    path::{Path, PathBuf},
};

use crate::{
    AddonVersion, ModId,
    addons::project::{GprojIdentity, read_gproj_text},
};
use thiserror::Error;

pub(crate) use model::DependencyDiagnostics;
pub use model::{AddonLocation, GprojLocation, InstalledAddon, InstalledDependency, LookupErr};
pub use removal::{DependencyWarning, RemovalOutcome, RemovalReport, RemovalState, RemoveErr};
pub use scan::{GprojCandidates, InventoryIssue, InventoryIssueKind, find_gproj_candidates};

/// Name of the local manifest written after a Workshop revision is installed.
pub const SERVER_DATA_FILE_NAME: &str = "ServerData.json";

/// Defensive maximum for a local Workshop manifest.
const MAX_SERVER_DATA_BYTES: u64 = 1024 * 1024;
/// Optional UTF-8 byte-order mark accepted on a local manifest.
const UTF8_BYTE_ORDER_MARK: &[u8] = b"\xef\xbb\xbf";

/// Complete add-ons and retained diagnostics from one scan of explicit roots.
#[derive(Clone, Debug, Eq, PartialEq, serde::Serialize)]
pub struct Inventory {
    roots: Vec<PathBuf>,
    addons: Vec<InstalledAddon>,
    gproj_locations: Vec<GprojLocation>,
    issues: Vec<InventoryIssue>,
}
