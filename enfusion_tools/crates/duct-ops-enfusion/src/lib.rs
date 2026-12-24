//! duct-ops-enfusion
//! ================
//!
//! Start and stop games, inspect Reforger status and logs, manage add-ons and prepare game sources.
//! Enable the `cli` feature to build the `duct-ops` command.
//!
//! # Locate a dedicated server
//!
//! [`status::InstallationStatus::resolve`] checks the game, server and Workbench
//! independently. Check the slot you need before using its executable path.
//!
//! ```no_run
//! use duct_ops_enfusion::status::{InstallationStatus, RoleSlot};
//!
//! match InstallationStatus::resolve()?.server {
//!     RoleSlot::Resolved(server) => println!("{}", server.path),
//!     RoleSlot::Unresolved { message, .. } => eprintln!("{message}"),
//! }
//! # Ok::<(), duct_ops_enfusion::Refusal>(())
//! ```

pub mod addons;
#[cfg(feature = "cli")]
pub mod cli;
pub mod game;
pub mod logs;
mod refusal;
mod report;
pub mod search;
pub mod state;
pub mod status;

pub use refusal::Refusal;
