//! duct-ops-enfusion - Engine log sessions and filtered windows
//! ============================================================

mod catalog;
mod crash;
mod entries;
mod read;
mod redact;
mod scan;

use std::{io, num::NonZeroUsize, path::Path, str::FromStr};

use enfusion_logistics::{LogSignal, SessionLog};
use jiff::Timestamp;
use serde::Serialize;

use crate::{
    Refusal,
    addons::AbsolutePath,
    report::{path_text, timestamp},
};
use catalog::{Catalog, Order, Session};
pub(crate) use redact::redact;

pub use catalog::{Gap, LogProfile, Role};
pub use crash::CrashEvidence;
pub use entries::{Entry, Filter, FilterMode, Level, Levels, LogKind, Pattern};
pub use read::LogRead;
pub use scan::{ListedLogs, ListedSession, LogFile, LogScan, ScannedLog, ScannedSession};

/// A positive request bound checked before an operation starts.
#[derive(Clone, Copy, Debug)]
pub struct Limit<const MAX: usize>(NonZeroUsize);

impl<const MAX: usize> FromStr for Limit<MAX> {
    type Err = String;

    fn from_str(value: &str) -> Result<Self, Self::Err> {
        value
            .parse::<NonZeroUsize>()
            .ok()
            .filter(|n| n.get() <= MAX)
            .map(Self)
            .ok_or_else(|| format!("expected an integer from 1 to {MAX}"))
    }
}
