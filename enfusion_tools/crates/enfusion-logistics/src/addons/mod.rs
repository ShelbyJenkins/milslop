//! enfusion-logistics - Add-on content
//! =========================
//!
//! Add-on identity, local projects, installed inventory, the vendored store,
//! and the optional remote Workshop surface.

mod id;
pub mod inventory;
pub mod project;
pub mod store;
mod version;
#[cfg(feature = "workshop")]
pub mod workshop;

pub use id::{ModId, ModIdErr};
pub use version::{AddonVersion, AddonVersionErr};
