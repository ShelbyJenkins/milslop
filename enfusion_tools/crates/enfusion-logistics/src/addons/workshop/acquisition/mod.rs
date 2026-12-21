//! enfusion-logistics - Acquisition through the dedicated server
//! =============================================================
//!
//! The Arma Reforger dedicated server is the sanctioned headless Workshop
//! downloader. Acquisition resolves requested revisions, validates a target,
//! then supervises one operation-owned server run to a typed report.

mod acquire;
mod model;
mod run;

pub use acquire::Downloader;
pub use model::{
    AcquisitionErr, AcquisitionReport, AcquisitionState, AddonRequest, DurationRole, TargetRole,
};
