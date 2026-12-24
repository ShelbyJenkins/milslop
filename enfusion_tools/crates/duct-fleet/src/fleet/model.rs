use super::*;

/// One client connection. A client that reconnects gets a new ID.
#[derive(Debug, Clone, PartialEq, Eq, Hash)]
pub struct SessionId(String);

impl SessionId {
    pub fn new(value: impl Into<String>) -> Result<Self, FleetErr> {
        let value = value.into();
        if value.is_empty() || value.trim() != value || value.chars().any(char::is_control) {
            return Err(FleetErr::InvalidSessionId);
        }
        Ok(Self(value))
    }

    #[must_use]
    pub fn as_str(&self) -> &str {
        &self.0
    }
}

impl Display for SessionId {
    fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
        self.0.fmt(formatter)
    }
}

#[derive(Debug, Clone)]
pub struct SessionRegistration {
    pub id: SessionId,
    /// How the client describes itself. Snapshots and conflicts repeat it.
    pub client_info: Option<String>,
}

/// One operation on a target.
#[derive(Debug, Clone)]
pub struct Call {
    /// The launch the caller saw. The call never runs on its replacement.
    pub incarnation: ReservationId,
    pub caller: SessionId,
    /// An orphaned caller is a closed session writing through the controller it left.
    pub caller_liveness: ControllerLiveness,
    pub access: AccessClass,
    pub deadline: Instant,
}

/// Any live session can read. Only the controller can write.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum AccessClass {
    Read,
    Write,
}

#[derive(Debug, Clone)]
pub struct TargetSnapshot<K, I> {
    pub key: K,
    pub process: RetainedProcessSnapshot<I>,
    pub controller: ControllerSnapshot,
    pub active_call: bool,
}

/// Process facts read once, when the process was registered.
#[derive(Debug, Clone)]
pub struct RetainedProcessSnapshot<I> {
    pub launch_id: String,
    pub identity: I,
    pub pid: NonZeroU32,
    pub reservation: ReservationId,
}

#[derive(Debug, Clone)]
pub struct ControllerSnapshot {
    pub session: SessionId,
    pub client_info: Option<String>,
    pub liveness: ControllerLiveness,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ControllerLiveness {
    Live,
    /// The controlling session closed, so another can take over.
    Orphaned,
}

/// A launch in progress. Unlike [`Reservation`], it grants no authority.
#[derive(Debug, Clone)]
pub struct ReservationSnapshot<K> {
    pub id: ReservationId,
    pub owner: SessionId,
    pub target: K,
    /// Why nobody knows whether a process is running. The claims stay held.
    pub quarantine: Option<String>,
}
