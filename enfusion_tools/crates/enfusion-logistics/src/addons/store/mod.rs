//! enfusion-logistics - The vendored add-on store
//! ===================================================
//!
//! Workshop-enabled launches mount each selected revision from its own
//! root. Vendoring verifies the staged GUID and revision before publishing
//! the directory with a rename. Existing engines retain their selected paths.
//!
//! The store holds an [`Installation`] snapshot and the discovered client
//! Workshop directory. Both are captured at construction; [`refresh`]
//! re-derives them after a Steam move. [`host_inventory`] is the one
//! derivation of "what add-on content exists on this host" — the tool
//! surface and the launch preflight both read it, so they cannot disagree.
//!
//! [`refresh`]: AddonStore::refresh
//! [`host_inventory`]: AddonStore::host_inventory

mod acquired;
mod checkout;
mod index;
mod prepare;
#[cfg(feature = "workshop")]
mod revisions;
mod vendor;

use std::{
    collections::BTreeMap,
    ffi::OsStr,
    fs,
    io::{self, ErrorKind},
    path::{Path, PathBuf},
    sync::atomic::{AtomicU64, Ordering},
};

use thiserror::Error;

use crate::{
    EngineRole,
    addons::{
        ModId,
        inventory::{AddonLocation, InstalledAddon, Inventory},
        project::{ChooseLocation, DependencyFinding, ResolvedDependency, resolve_with_chooser},
    },
    installation::{ClientPathErr, ClientWorkshop, InstallErr, Installation, default_profile_dir},
    launch::plan::{
        Acquire, AddonProvenance, LaunchPlan, LaunchPlanParts, LaunchProfile, PlannedAddon,
        PrepareErr, ProjectRef, ResolvedTarget,
    },
};

use index::StoreIndex;
use vendor::Vendor;

pub use acquired::AcquiredContent;
pub use vendor::{StoreDisposition, StoreErr};

/// Application directory name below the platform state directory.
///
/// Shared with the MCP host's own application-data derivation; the two
/// must agree on one directory or the host and this crate would vendor
/// into different stores.
const APPLICATION_DIR: &str = "duct-tale";

/// Store subdirectory holding in-flight vendoring trees.
///
/// Entries are staged here and renamed into the store root in one step, so
/// a crash can leave debris only below this directory. Stale children are
/// ignored rather than swept implicitly because another process may own one.
const STAGING_DIR: &str = ".staging";

/// Attempts to allocate an operation-owned staging child before refusing.
const STAGING_ATTEMPTS: u64 = 1024;

/// Per-process component of unique staging names.
static STAGING_SEQUENCE: AtomicU64 = AtomicU64::new(0);

/// The planning layer-owned add-on store.
///
/// Constructed once and reused; every mutation keeps the in-memory index
/// in step with the directory, which is correct because this crate is the
/// store's only writer. External tampering is [`Self::refresh`]'s problem,
/// not something every read defends against.
#[derive(Debug)]
pub struct AddonStore {
    root: PathBuf,
    installation: Installation,
    client_workshop: Option<ClientWorkshop>,
    extra_sources: Vec<PathBuf>,
    index: StoreIndex,
}
