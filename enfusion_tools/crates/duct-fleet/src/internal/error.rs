//! Failures owned by product-neutral fleet policy.

use thiserror::Error;

use super::{ActiveCallSnapshot, QuarantineSnapshot, ReservationId};
use crate::api::{AgentName, Epochs, SessionId, SlotName};

#[derive(Debug, Error)]
pub enum ReserveLaunchErr<K> {
    #[error(transparent)]
    Fleet(#[from] FleetErr),
    #[error("claim {claim:?} is held by target {target:?} for session '{holder}'")]
    SharedClaim {
        claim: K,
        target: K,
        reservation: ReservationId,
        holder: SessionId,
        client_info: Option<String>,
    },
}

#[derive(Debug, Error)]
pub enum FleetErr {
    #[error("invalid admission rule: {reason}")]
    InvalidRule { reason: String },
    #[error("invalid session ID")]
    InvalidSessionId,
    #[error("invalid agent name")]
    InvalidAgentName,
    #[error("invalid slot name")]
    InvalidSlotName,
    #[error("session '{session}' is already registered")]
    SessionExists { session: SessionId },
    #[error("session '{session}' is unknown")]
    SessionUnknown { session: SessionId },
    #[error("session '{session}' is closed")]
    SessionClosed { session: SessionId },
    #[error("agent '{agent}' is already held by session '{holder}'")]
    AgentConflict { agent: AgentName, holder: SessionId },
    #[error("target is reserved by reservation {holder}")]
    TargetReserved { holder: ReservationId },
    #[error("target already has a retained process under reservation {holder}")]
    TargetActive { holder: ReservationId },
    #[error("a requested launch resource is already held by reservation {holder}")]
    ReservationConflict { holder: ReservationId },
    #[error("reservation {reservation} is unknown")]
    ReservationUnknown { reservation: ReservationId },
    #[error("reservation {reservation} is not authorized by the supplied caller or capability")]
    ReservationUnauthorized { reservation: ReservationId },
    #[error("a no-process launcher verdict requires a non-empty printable diagnosis")]
    InvalidNoProcessVerdict,
    #[error("the process supplied by reservation {reservation} has an empty launch ID")]
    InvalidLaunchId { reservation: ReservationId },
    #[error("target has no retained process")]
    ProcessUnavailable,
    #[error("launch ID '{launch_id}' is not retained")]
    LaunchIdUnknown { launch_id: String },
    #[error("launch ID '{launch_id}' identifies more than one retained process")]
    LaunchIdAmbiguous { launch_id: String },
    #[error("session '{holder}' already controls the target")]
    ControllerCollision { holder: SessionId },
    #[error("the operation requires a live controller")]
    ControllerRequired,
    #[error("target is busy with call {active:?}")]
    Busy { active: Box<ActiveCallSnapshot> },
    #[error("target queue reached its configured limit of {limit}")]
    QueueFull { limit: usize },
    #[error("named slot '{slot}' is busy")]
    SlotBusy { slot: SlotName },
    #[error("operation '{operation}' is disabled by configuration")]
    GateClosed { operation: String },
    #[error("target is quarantined: {quarantine:?}")]
    Quarantined { quarantine: Box<QuarantineSnapshot> },
    #[error("operation deadline elapsed before admission")]
    Deadline,
    #[error("observed epochs {observed:?} are stale; current epochs are {current:?}")]
    StaleEpochs { observed: Epochs, current: Epochs },
    #[error("fleet {counter} identity space is exhausted")]
    CounterExhausted { counter: &'static str },
    #[error("epoch counter overflow")]
    EpochOverflow,
    #[error("call outcome was already recorded")]
    OutcomeRecorded,
}

/// A process operation can fail in fleet policy before reaching the process
/// or in the process itself while the authoritative handle remains retained.
#[derive(Debug, Error)]
pub enum ProcessOpErr<E: std::error::Error + 'static> {
    #[error(transparent)]
    Fleet(#[from] FleetErr),
    #[error(transparent)]
    Process(E),
}
