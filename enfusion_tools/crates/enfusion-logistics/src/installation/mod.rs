//! enfusion-logistics - Reforger executable roles
//! ==================================================
//!
//! Arma Reforger game, dedicated-server, and Enfusion Workbench executable
//! roles resolved over the generic [`steamapps_scan`] inventory.
//! Product-specific executable queries and typed binary roles; raw Steam
//! and match reports remain available for non-lossy diagnostics.
//!
//! [`Installation`] is an immutable snapshot. It exposes no interior
//! mutability and no refresh method: refreshing is calling
//! [`Installation::resolve`] again and replacing the value. Callers that
//! share a snapshot across tasks own that caching policy themselves.

mod client;
mod discovery;
mod model;
mod role;
pub mod steam;

pub use client::{
    ClientPathErr, ClientWorkshop, default_profile_dir, documents_candidates, documents_folder,
};
pub use discovery::{
    GameBinary, Installation, REFORGER_APP_ID, REFORGER_SERVER_APP_ID, REFORGER_TOOLS_APP_ID,
    ReforgerGame, ReforgerServer, ReforgerWorkbench, ServerBinary, WorkbenchBinary,
};
pub use model::{InstallErr, ResolvedRole, RoleDetail};
pub use role::EngineRole;
