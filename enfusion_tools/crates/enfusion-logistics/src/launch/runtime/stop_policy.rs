//! enfusion-logistics - Stop policy
//! ======================
//!
//! Shared process-stop timing for supervised handles and emergency PID stops.

use std::time::Duration;

pub enum StopPolicy {}

impl StopPolicy {
    /// Grace period before a close request escalates to termination.
    ///
    /// Live validation shows that graceful exit is supported but not
    /// guaranteed, so the wait is bounded when a process ignores the request.
    pub const DEFAULT_GRACE: Duration = Duration::from_secs(10);

    /// How long the Linux dedicated server gets to save and exit after
    /// SIGTERM before SIGKILL. Whatever supervises the launcher must allow
    /// longer than this, or it kills both before the server finishes.
    #[cfg(not(windows))]
    pub const DEDICATED_GRACE: Duration = Duration::from_secs(90);
}
