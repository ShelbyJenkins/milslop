//! duct-ops-enfusion - Report field formatting
//! ==========================================

use std::path::Path;

use enfusion_logistics::launch::EnginePath;
use jiff::Timestamp;

use crate::Refusal;

pub fn timestamp(time: Timestamp) -> String {
    time.strftime("%Y-%m-%dT%H:%M:%S%.3fZ").to_string()
}

pub fn path_text(path: &Path) -> Result<String, Refusal> {
    path.to_str().ok_or(Refusal::NonUnicodePath)?;
    Ok(EnginePath::plain(path))
}
