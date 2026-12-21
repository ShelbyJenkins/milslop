//! UI Automation action api
//! ========================
//!
//! Workbench editor and dialog primitives use the process-scoped UI
//! Automation worker. Each primitive observes or acts on a single target.

pub mod editors;
pub(crate) mod modals;
