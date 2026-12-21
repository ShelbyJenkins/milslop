//! enfusion-logistics - Dedicated-server launches
//! =====================================
//!
//! Config-driven hosting options and supervised dedicated-server sessions.

mod admins;
pub(crate) mod config;
mod options;
mod session;
pub(crate) mod udp;

pub use admins::{AdminId, Admins};
pub use options::DedicatedOptions;
#[cfg(unix)]
pub use session::{ConsoleCopyErr, ServedExit, Serving};
pub use session::{DedicatedSession, DedicatedSessionReport, HostSettings};
