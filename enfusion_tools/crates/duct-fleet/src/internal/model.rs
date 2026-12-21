//! Identities minted by the fleet and the observation-only projections it
//! hands back. The vocabulary a consumer constructs lives in [`crate::api`].

use std::{
    fmt::{self, Display, Formatter},
    num::{NonZeroU32, NonZeroU64},
    time::{Duration, Instant, SystemTime},
};

use super::ReservationCapability;
use crate::api::{
    AccessClass, AgentName, Epochs, NoProcessVerdict, ProcessExitStatus, SessionId, StopIntent,
};

macro_rules! monotonic_id {
    ($name:ident) => {
        #[derive(Debug, Clone, Copy, PartialEq, Eq, Hash, PartialOrd, Ord)]
        pub struct $name(NonZeroU64);

        impl $name {
            pub const MIN: Self = Self(NonZeroU64::MIN);

            #[must_use]
            pub const fn new(value: NonZeroU64) -> Self {
                Self(value)
            }

            #[must_use]
            pub const fn get(self) -> NonZeroU64 {
                self.0
            }
        }

        impl Display for $name {
            fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
                self.0.fmt(formatter)
            }
        }
    };
}

monotonic_id!(ReservationId);
monotonic_id!(CallId);
monotonic_id!(InstanceGeneration);

/// Whether a registered session may still authorize state transitions.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum SessionLiveness {
    Live,
    Closed,
}

/// Owned session projection.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct SessionSnapshot {
    pub id: SessionId,
    pub agent_name: Option<AgentName>,
    pub client_info: Option<String>,
    /// Optional caller-reported process id used only for status attribution.
    pub client_pid: Option<NonZeroU32>,
    pub liveness: SessionLiveness,
    pub registered_at: SystemTime,
    pub last_activity_at: SystemTime,
}

/// Whether an existing controller can still authorize work.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum ControllerLiveness {
    Live,
    Orphaned,
}

/// Owned controller projection.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ControllerSnapshot {
    pub session: SessionId,
    pub agent_name: Option<AgentName>,
    pub client_info: Option<String>,
    pub description: Option<String>,
    pub liveness: ControllerLiveness,
    pub claimed_at: SystemTime,
    pub last_activity_at: SystemTime,
}

/// Diagnostic facts for the call occupying a target's serial gate.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ActiveCallSnapshot {
    pub id: CallId,
    pub operation: String,
    pub caller: SessionId,
    pub started_at: SystemTime,
    pub started: Instant,
    pub deadline: Instant,
    pub access: AccessClass,
}

impl ActiveCallSnapshot {
    #[must_use]
    pub fn remaining(&self, now: Instant) -> Duration {
        self.deadline.saturating_duration_since(now)
    }
}

/// Terminal non-success category retained for diagnosis.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum CallFailureKind {
    Failed,
    Unverified,
    Unknown,
    Cancelled,
}

/// Reason and start time of a target quarantine.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct QuarantineSnapshot {
    pub reason: String,
    pub since: SystemTime,
}

/// Stable process identifier proved by a retained handle.
pub type ProcessId = NonZeroU32;

/// Product-neutral lifecycle phase for a reserved or retained target.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum TargetPhase {
    Reserved,
    Running,
    StopRequested,
    Exited,
}

/// Process facts captured only from the process implementation at verdict.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct RetainedProcessSnapshot<I> {
    pub launch_id: String,
    pub identity: I,
    pub pid: ProcessId,
    pub reservation: ReservationId,
    pub phase: TargetPhase,
}

/// Reservation created before any spawn attempt begins.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ReservationSnapshot<K> {
    pub id: ReservationId,
    pub capability: ReservationCapability,
    pub owner: SessionId,
    pub target: K,
    pub stop_intent: Option<StopIntent>,
    pub quarantine: Option<QuarantineSnapshot>,
}

/// Observation-only state for one pending launch reservation.
///
/// This projection deliberately excludes [`ReservationCapability`]. Reading
/// status must never grant authority to register or settle the launch.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct PendingReservationSnapshot<K> {
    pub id: ReservationId,
    pub owner: SessionId,
    pub target: K,
    pub stop_intent: Option<StopIntent>,
    pub quarantine: Option<QuarantineSnapshot>,
}

/// Explicitly settled reservation for a launch that produced no process.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct FailedReservationSnapshot<K> {
    pub reservation: ReservationId,
    pub owner: SessionId,
    pub target: K,
    pub verdict: NoProcessVerdict,
}

/// Product-neutral target state suitable for later status composition.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct TargetSnapshot<K, I> {
    pub key: K,
    pub process: RetainedProcessSnapshot<I>,
    pub controller: Option<ControllerSnapshot>,
    pub active_call: Option<ActiveCallSnapshot>,
    pub epochs: Epochs,
    pub quarantine: Option<QuarantineSnapshot>,
    pub last_failure: Option<(CallFailureKind, String)>,
}

/// Result of a stop request against either a booting or retained target.
#[derive(Debug, PartialEq, Eq)]
pub enum StopRequestOutcome<O> {
    Deferred { reservation: ReservationId },
    Stopped(O),
}

/// Result of non-blocking exit observation.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ExitObservation {
    Running,
    Exited(ProcessExitStatus),
}
