//! enfusion-logistics - Test support
//! =======================
//!
//! Vendored fixture projects, live-suite guards, and crate-local deterministic constructors.

#[cfg(feature = "testkit")]
pub mod fixtures;
#[cfg(feature = "testkit")]
mod live;
#[cfg(test)]
pub(crate) mod unit;

#[cfg(feature = "testkit")]
pub use live::{LIVE_GATE_VAR, live_enabled, live_serial, scratch_profile};
