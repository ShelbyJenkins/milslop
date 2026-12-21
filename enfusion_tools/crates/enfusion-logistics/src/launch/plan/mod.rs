//! enfusion-logistics - Launch preflight over the vendored store
//! ==================================================================
//!
//! [`crate::AddonStore::prepare`] turns the two things only a caller knows — which
//! binary role it is about to spawn and which project it means — into the
//! complete add-on contour of that launch: the executable, the working
//! directory, the emitted `-addonsDir` roots, and per-GUID proof that the
//! dependency graph is complete. Everything filesystem-shaped about a
//! launch lives here; the caller's remaining jobs are session policy and
//! process supervision.
//!
//! The engine sees the project's own root, the selected Workshop roots
//! and any dev tree that supplies a bare `.gproj` dependency. Dev projects
//! stay live-editable. The engine installation supplies the base-game roots.
//!
//! Workshop selection resolves installed revisions offline by default.
//! An explicit update changes the game client's installation. Exact pins
//! select private revisions for the launch. The final graph walk checks
//! the directories visible to the engine after this selection.

mod model;
mod project;

use std::{
    fs,
    path::{Path, PathBuf},
};

use thiserror::Error;

use crate::{
    EngineRole,
    addons::{
        AddonVersion, ModId,
        inventory::{GprojCandidates, Inventory, find_gproj_candidates},
        project::{
            DependencyFinding, GprojIdentity, GprojReadErr, MAX_GPROJ_BYTES, read_gproj_text,
        },
        store::{StoreDisposition, StoreErr},
    },
    installation::InstallErr,
};

pub(crate) use model::LaunchPlanParts;
pub use model::{Acquire, AddonProvenance, LaunchPlan, LaunchProfile, PlannedAddon, PrepareErr};
pub(crate) use project::ResolvedTarget;
pub use project::{ProjectErr, ProjectRef};
