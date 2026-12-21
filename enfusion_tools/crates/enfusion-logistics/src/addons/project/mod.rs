//! enfusion-logistics - Add-on projects
//! ==========================
//!
//! `.gproj` identity, dependency resolution, and local mission enumeration.

mod dependencies;
mod gproj;
mod missions;

pub(crate) use dependencies::{ChooseLocation, resolve_with_chooser};
pub use dependencies::{
    DependencyFinding, DependencyResolution, ResolvedDependency, choose_location,
    resolve_dependencies,
};
pub(crate) use gproj::MAX_GPROJ_BYTES;
pub use gproj::{GprojIdentity, GprojReadErr, read_gproj_text};
pub(crate) use missions::MAX_MISSION_BYTES;
pub use missions::{MissionScanErr, enumerate_missions};
