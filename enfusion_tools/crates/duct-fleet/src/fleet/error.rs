use super::*;

#[derive(Debug, Error)]
pub enum FleetErr {
    #[error("invalid session ID")]
    InvalidSessionId,
    #[error("session '{session}' is already registered")]
    SessionExists { session: SessionId },
    #[error("session '{session}' is closed")]
    SessionClosed { session: SessionId },
    #[error("the target or one of its claims is already held")]
    ReservationConflict,
    #[error("target has no retained process")]
    ProcessUnavailable,
    #[error("the operation requires a live controller")]
    ControllerRequired,
    #[error("target is busy with another call")]
    Busy,
    #[error("target queue reached its limit of {}", MAX_QUEUED_CALLS)]
    QueueFull,
    #[error("operation deadline elapsed before admission")]
    Deadline,
}

#[derive(Debug, Error)]
pub enum ReserveLaunchErr<K> {
    #[error(transparent)]
    Fleet(#[from] FleetErr),
    #[error("claim {claim:?} is held by target {target:?} for session '{holder}'")]
    SharedClaim {
        claim: K,
        target: K,
        holder: SessionId,
        client_info: Option<String>,
    },
}
