//! Installed primitives
//! ====================
//!
//! The managed helper installer and its typed Workbench handlers.
//! The client verifies the loaded helper with `EWC_Ping` before dispatch.

mod helper;
mod workbench;
mod world_save;

pub use helper::{Helper, HelperInstallError, WorldBindingResponse, install_helper};
pub use workbench::{WbPing, WbQuit};
pub(crate) use world_save::{BoundWorldSaveExpectation, BoundWorldSaveStatus};

/// The add-on project ID and conventional directory name below an add-on root.
pub const ADDON_DIR_NAME: &str = "DuctWorkbenchHelper";

/// The add-on GUID passed through Workbench's `-addons` launch argument.
pub const HELPER_ADDON_GUID: &str = "4D74249D90703F46";

/// Protocol version reported by the helper's ping handler.
pub const HELPER_PROTOCOL_VERSION: &str = "5.1";

/// Ownership manifest stored inside the installed add-on directory.
pub const MANIFEST_FILE_NAME: &str = "duct-helper.manifest.json";
