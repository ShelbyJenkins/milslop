//! How long a launch may wait for its own log to say what it did.
//!
//! # Why the roles share one budget type instead of one outcome type each
//!
//! The launch roles share a verdict vocabulary —
//! [`crate::launch::outcome::GameOutcome`] serves the client, the listen
//! server, and the dedicated server alike, because one engine writes all
//! three logs — but they do not share a timescale. Two enums with identical
//! variants would buy nothing; a budget that cannot tell a 4.5-second menu
//! boot from a cold resource-database rebuild would either kill the slow
//! launch or wait ten minutes to call the fast one broken.
//!
//! # The measurements
//!
//! | Role | Measured | Source |
//! |---|---|---|
//! | Game mission load | ~15 s | `LAUNCH_ARGS.md` §8.5 |
//! | Game menu boot | ~4.5 s | `LAUNCH_ARGS.md` §8.5 |
//! | Workbench init | ~7 s warm (fixture project) | live 2026-08-15, launcher live suite |
//! | Dedicated server ready marker | ~4.5 s warm | live 2026-08-16, launcher live suite (`dedicated ready after` print) |
//!
//! Every capture behind these is a warm run on one machine. A cold start that
//! has to build shaders or rebuild a resource database is legitimately slower
//! than anything observed, so a budget should sit far above its measurement:
//! one tight enough to be exceeded by a slow success would kill working
//! launches, and reporting a broken launch late is the cheaper mistake.

use std::time::Duration;

/// How long a launch may wait for its own log to say what it did.
///
/// A newtype rather than a bare [`Duration`] so that "bounded" is a property
/// of the value instead of a check every caller has to remember, and so a
/// budget cannot be passed where a poll interval is wanted.
///
/// # Bounds
///
/// The value is meant to sit within a floor and a ceiling, each of which
/// exists for its own reason:
///
/// - **Floor, 5 s.** Shorter than any observed boot. §8.5 timed a warm menu
///   boot at ~4.5 s and a warm mission at ~15 s, so a budget under this could
///   not be met by a launch that was working perfectly — accepting one means
///   reporting healthy runs as failures and force-stopping them.
/// - **Ceiling, 10 min.** The wait is not free: a pending launch holds its
///   profile lease for its whole duration, so an unbounded budget lets one
///   caller keep a profile hostage indefinitely.
///
/// A request outside those bounds should be **refused**, not clamped —
/// see [`ReadinessTimeoutErr`]. Clamping silently would be worse: a caller
/// that asked for 2 seconds is reasoning about something, and quietly giving
/// them 5 leaves them to explain a result their own timeout should have
/// prevented.
#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct ReadinessTimeout(Duration);

impl ReadinessTimeout {
    /// Shorter than any observed boot; a budget below this fails working
    /// runs.
    pub const FLOOR: Duration = Duration::from_secs(5);

    /// A pending launch holds its profile for the whole wait; a budget
    /// above this lets one caller keep it hostage.
    pub const CEILING: Duration = Duration::from_secs(10 * 60);

    /// Accept a budget within the floor and ceiling, refusing anything
    /// outside them rather than clamping.
    pub const fn new(budget: Duration) -> Result<Self, ReadinessTimeoutErr> {
        if budget.as_millis() < Self::FLOOR.as_millis() {
            return Err(ReadinessTimeoutErr::TooShort { requested: budget });
        }
        if budget.as_millis() > Self::CEILING.as_millis() {
            return Err(ReadinessTimeoutErr::TooLong { requested: budget });
        }
        Ok(Self(budget))
    }

    /// The budgeted wait.
    #[must_use]
    pub const fn duration(self) -> Duration {
        self.0
    }
}

/// Why a requested readiness budget was refused.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq, thiserror::Error)]
pub enum ReadinessTimeoutErr {
    #[error(
        "a readiness budget of {requested:.1?} is shorter than the floor; no observed launch has \
         ever settled that fast, so this would fail working runs"
    )]
    TooShort { requested: Duration },

    #[error(
        "a readiness budget of {requested:.1?} exceeds the ceiling; a pending launch holds its \
         profile lease for the whole wait"
    )]
    TooLong { requested: Duration },
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    reason = "timeout-boundary tests use successful construction as an assertion oracle"
)]
mod tests {
    use super::*;

    #[test]
    fn budgets_outside_the_floor_and_ceiling_refuse_rather_than_clamp() {
        assert!(matches!(
            ReadinessTimeout::new(Duration::from_secs(2)),
            Err(ReadinessTimeoutErr::TooShort { .. })
        ));
        assert!(matches!(
            ReadinessTimeout::new(Duration::from_secs(11 * 60)),
            Err(ReadinessTimeoutErr::TooLong { .. })
        ));
        let budget = ReadinessTimeout::new(Duration::from_secs(60)).expect("inside the bounds");
        assert_eq!(budget.duration(), Duration::from_secs(60));
        ReadinessTimeout::new(ReadinessTimeout::FLOOR).expect("the floor is inclusive");
        ReadinessTimeout::new(ReadinessTimeout::CEILING).expect("the ceiling is inclusive");
    }
}
