//! duct-fleet - API
//! ================
//!
//! The surface a consumer must read to integrate, in dependency order of a
//! working integration:
//!
//! - Register callers as sessions ([`SessionRegistration`] ->
//!   [`Fleet::register_session`]); identity is an opaque validated
//!   [`SessionId`], optionally carrying an [`AgentName`].
//! - Reserve a target and its exclusive claims before launching
//!   ([`Fleet::reserve_launch`]). [`Fleet::reserve_launch_sharing`] also
//!   accepts keys shared by targets under one controller. Hold the returned
//!   `ReservationCapability`. Settle a launch that provably created no
//!   process with a [`NoProcessVerdict`], or hand the created process to
//!   [`Fleet::register_process`], which retains it and installs the owner
//!   as controller. The process arrives as your implementation of the
//!   [`Process`] contract, whose `try_wait` reports exit as a
//!   [`ProcessExitStatus`].
//! - Describe each operation as a [`Call`] with a validated
//!   [`AdmissionRule`], then [`Fleet::admit`] and `AdmittedCall::acquire`
//!   it. Work runs under an `ExecutionLease` that must record exactly one
//!   typed outcome; dropping it records cancellation, and an unknown
//!   outcome quarantines the target until a controller reconciles it.
//! - Transfer control between sessions through
//!   [`Fleet::prepare_controller_transition`] and the returned
//!   `ControllerTransition` guard; takeover of a live controller must be
//!   explicitly [`ControllerTakeover::Authorized`].
//! - Stop and release through [`StopIntent`], [`Fleet::request_stop`], and
//!   [`Fleet::observe_exit`]; claims release only when the retained handle
//!   proves exit.
//!
//! Everything defined in this file is a value the consumer constructs or a
//! contract the consumer implements: the vocabulary that must be understood
//! before the first call compiles. Types the fleet merely hands back --
//! granted authority such as capabilities, leases, and transition guards,
//! the error enums, and the observation-only snapshots -- are documented at
//! their definitions and re-exported at the crate root; they matter when a
//! result is read or passed along, not when learning the surface. [`Fleet`]
//! itself is the one re-export here: it is the entry point every method in
//! the walkthrough hangs off, defined alongside the scheduler machinery
//! that its privacy boundary contains.

use std::{
    fmt::{self, Display, Formatter},
    num::NonZeroU32,
    time::{Duration, Instant},
};

use crate::internal::{ControllerLiveness, FleetErr};

/// The registry itself: session liveness, admission, reservations,
/// controller ownership, retained-process lifecycle, and exactly-once call
/// outcomes over opaque product keys `K` (targets) and `C` (claims).
pub use crate::internal::Fleet;

/// Bounded policy configuration retained by the generic core.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct FleetLimits {
    pub max_instance_queue: usize,
}

impl Default for FleetLimits {
    fn default() -> Self {
        Self {
            max_instance_queue: 16,
        }
    }
}

/// Opaque caller-session identity.
#[derive(Debug, Clone, PartialEq, Eq, Hash, PartialOrd, Ord)]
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

/// Optional human-facing identity associated with one live session.
#[derive(Debug, Clone, PartialEq, Eq, Hash, PartialOrd, Ord)]
pub struct AgentName(String);

impl AgentName {
    pub fn new(value: impl Into<String>) -> Result<Self, FleetErr> {
        let value = value.into();
        if value.is_empty() || value.trim() != value || value.chars().any(char::is_control) {
            return Err(FleetErr::InvalidAgentName);
        }
        Ok(Self(value))
    }

    #[must_use]
    pub fn as_str(&self) -> &str {
        &self.0
    }
}

impl Display for AgentName {
    fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
        self.0.fmt(formatter)
    }
}

/// Transport registration data for one fleet session.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct SessionRegistration {
    pub id: SessionId,
    pub agent_name: Option<AgentName>,
    pub client_info: Option<String>,
    /// Optional caller-reported process id used only for status attribution.
    pub client_pid: Option<NonZeroU32>,
}

/// Definitive launcher verdict proving that no process authority exists.
///
/// Constructing this value is an explicit trust-boundary assertion. An
/// uncertain spawn must not be represented by this type.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct NoProcessVerdict {
    diagnosis: String,
}

impl NoProcessVerdict {
    pub fn new(diagnosis: impl Into<String>) -> Result<Self, FleetErr> {
        let diagnosis = diagnosis.into();
        if diagnosis.is_empty()
            || diagnosis.trim() != diagnosis
            || diagnosis.chars().any(char::is_control)
        {
            return Err(FleetErr::InvalidNoProcessVerdict);
        }
        Ok(Self { diagnosis })
    }

    #[must_use]
    pub fn diagnosis(&self) -> &str {
        &self.diagnosis
    }
}

/// The retained-process contract fleet lifecycle policy holds.
#[expect(
    async_fn_in_trait,
    reason = "the settled fleet process contract has three asynchronous stop operations"
)]
pub trait Process: Send + 'static {
    type Identity: Clone + Send + Sync + 'static;
    type Err: std::error::Error + Send + Sync + 'static;
    type StopOutcome: Send + 'static;

    fn launch_id(&self) -> &str;
    fn identity(&self) -> Self::Identity;
    fn pid(&self) -> NonZeroU32;
    fn try_wait(&mut self) -> Result<Option<ProcessExitStatus>, Self::Err>;
    async fn stop_graceful(&mut self, timeout: Duration) -> Result<Self::StopOutcome, Self::Err>;
    async fn stop_escalating(&mut self) -> Result<Self::StopOutcome, Self::Err>;
    async fn stop_force(&mut self) -> Result<Self::StopOutcome, Self::Err>;
}

/// Product-neutral exit observation.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub struct ProcessExitStatus {
    pub code: Option<i32>,
}

/// Admission strength of one operation.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum AccessClass {
    Read,
    Session,
    Write,
    Lifecycle,
}

impl AccessClass {
    #[must_use]
    pub const fn requires_controller(self) -> bool {
        !matches!(self, Self::Read)
    }
}

/// Name of one mutually-exclusive target sub-resource.
#[derive(Debug, Clone, PartialEq, Eq, Hash, PartialOrd, Ord)]
pub struct SlotName(String);

impl SlotName {
    pub fn new(value: impl Into<String>) -> Result<Self, FleetErr> {
        let value = value.into();
        if value.is_empty()
            || !value
                .bytes()
                .all(|byte| byte.is_ascii_alphanumeric() || matches!(byte, b'-' | b'_'))
        {
            return Err(FleetErr::InvalidSlotName);
        }
        Ok(Self(value))
    }

    #[must_use]
    pub fn as_str(&self) -> &str {
        &self.0
    }
}

impl Display for SlotName {
    fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
        self.0.fmt(formatter)
    }
}

/// Monotonic context counters associated with one retained target.
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq, Hash)]
pub struct Epochs {
    pub instance: u64,
    pub document: u64,
    pub compile: u64,
}

impl Epochs {
    #[must_use]
    pub fn checked_apply(self, bumps: EpochBumps) -> Option<Self> {
        Some(Self {
            instance: if bumps.instance {
                self.instance.checked_add(1)?
            } else {
                self.instance
            },
            document: if bumps.document {
                self.document.checked_add(1)?
            } else {
                self.document
            },
            compile: if bumps.compile {
                self.compile.checked_add(1)?
            } else {
                self.compile
            },
        })
    }
}

/// Epoch changes proved by a completed operation.
#[derive(Debug, Clone, Copy, Default, PartialEq, Eq, Hash)]
pub struct EpochBumps {
    pub instance: bool,
    pub document: bool,
    pub compile: bool,
}

impl EpochBumps {
    pub const NONE: Self = Self {
        instance: false,
        document: false,
        compile: false,
    };

    #[must_use]
    pub const fn union(self, other: Self) -> Self {
        Self {
            instance: self.instance || other.instance,
            document: self.document || other.document,
            compile: self.compile || other.compile,
        }
    }

    #[must_use]
    pub const fn is_empty(self) -> bool {
        !self.instance && !self.document && !self.compile
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub enum AdmissionModifier {
    LongDuration,
    FastLane,
    HoldsSlot(SlotName),
    AtomicGroup,
    Bumps(EpochBumps),
    SessionDependent,
    HostMutating,
    Gated,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct AdmissionRule {
    access: AccessClass,
    long_duration: bool,
    fast_lane: bool,
    slot: Option<SlotName>,
    atomic_group: bool,
    bumps: EpochBumps,
    session_dependent: bool,
    host_mutating: bool,
    gated: bool,
}

impl AdmissionRule {
    pub fn new(
        access: AccessClass,
        modifiers: impl IntoIterator<Item = AdmissionModifier>,
    ) -> Result<Self, FleetErr> {
        let mut rule = Self::plain(access);
        for modifier in modifiers {
            match modifier {
                AdmissionModifier::LongDuration => rule.long_duration = true,
                AdmissionModifier::FastLane => rule.fast_lane = true,
                AdmissionModifier::HoldsSlot(slot) => {
                    if rule.slot.replace(slot).is_some() {
                        return Err(FleetErr::InvalidRule {
                            reason: "an operation may hold at most one named slot".to_owned(),
                        });
                    }
                }
                AdmissionModifier::AtomicGroup => rule.atomic_group = true,
                AdmissionModifier::Bumps(bumps) => rule.bumps = rule.bumps.union(bumps),
                AdmissionModifier::SessionDependent => rule.session_dependent = true,
                AdmissionModifier::HostMutating => rule.host_mutating = true,
                AdmissionModifier::Gated => rule.gated = true,
            }
        }
        rule.validate()?;
        Ok(rule)
    }

    #[must_use]
    pub const fn plain(access: AccessClass) -> Self {
        Self {
            access,
            long_duration: false,
            fast_lane: false,
            slot: None,
            atomic_group: false,
            bumps: EpochBumps::NONE,
            session_dependent: false,
            host_mutating: false,
            gated: false,
        }
    }

    pub fn validate(&self) -> Result<(), FleetErr> {
        if self.fast_lane && !matches!(self.access, AccessClass::Read) {
            return Err(FleetErr::InvalidRule {
                reason: "fast-lane operations must use read access".to_owned(),
            });
        }
        if self.fast_lane
            && (self.long_duration
                || self.slot.is_some()
                || self.atomic_group
                || !self.bumps.is_empty()
                || self.host_mutating)
        {
            return Err(FleetErr::InvalidRule {
                reason: "fast-lane cannot wait, hold resources, mutate the host, or bump epochs"
                    .to_owned(),
            });
        }
        if self.session_dependent && !matches!(self.access, AccessClass::Read) {
            return Err(FleetErr::InvalidRule {
                reason: "session-dependent is valid only for read access".to_owned(),
            });
        }
        if self.host_mutating && !matches!(self.access, AccessClass::Lifecycle) {
            return Err(FleetErr::InvalidRule {
                reason: "host-mutating operations must use lifecycle access".to_owned(),
            });
        }
        if matches!(self.access, AccessClass::Read) && !self.bumps.is_empty() {
            return Err(FleetErr::InvalidRule {
                reason: "read operations cannot bump epochs".to_owned(),
            });
        }
        Ok(())
    }

    #[must_use]
    pub const fn access(&self) -> AccessClass {
        self.access
    }
    #[must_use]
    pub const fn long_duration(&self) -> bool {
        self.long_duration
    }
    #[must_use]
    pub const fn fast_lane(&self) -> bool {
        self.fast_lane
    }
    #[must_use]
    pub fn slot(&self) -> Option<&SlotName> {
        self.slot.as_ref()
    }
    #[must_use]
    pub const fn atomic_group(&self) -> bool {
        self.atomic_group
    }
    #[must_use]
    pub const fn bumps(&self) -> EpochBumps {
        self.bumps
    }
    #[must_use]
    pub const fn session_dependent(&self) -> bool {
        self.session_dependent
    }
    #[must_use]
    pub const fn host_mutating(&self) -> bool {
        self.host_mutating
    }
    #[must_use]
    pub const fn gated(&self) -> bool {
        self.gated
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Call {
    operation: String,
    caller: SessionId,
    caller_liveness: ControllerLiveness,
    deadline: Instant,
    rule: AdmissionRule,
    gate_open: bool,
    observed_epochs: Option<Epochs>,
}

impl Call {
    pub fn new(
        operation: impl Into<String>,
        caller: SessionId,
        deadline: Instant,
        rule: AdmissionRule,
    ) -> Result<Self, FleetErr> {
        let operation = operation.into();
        if operation.is_empty()
            || operation.trim() != operation
            || operation.chars().any(char::is_control)
        {
            return Err(FleetErr::InvalidRule {
                reason: "operation names must be non-empty, trimmed, and printable".to_owned(),
            });
        }
        rule.validate()?;
        Ok(Self {
            operation,
            caller,
            caller_liveness: ControllerLiveness::Live,
            deadline,
            rule,
            gate_open: false,
            observed_epochs: None,
        })
    }

    /// An orphaned caller is a closed session acting through the controller it left.
    /// It skips the live-session check, so it needs controller access.
    pub fn with_caller_liveness(mut self, liveness: ControllerLiveness) -> Result<Self, FleetErr> {
        if liveness == ControllerLiveness::Orphaned && !self.rule.access().requires_controller() {
            return Err(FleetErr::InvalidRule {
                reason: "an orphaned caller acts only through controller access".to_owned(),
            });
        }
        self.caller_liveness = liveness;
        Ok(self)
    }
    #[must_use]
    pub const fn with_gate_open(mut self) -> Self {
        self.gate_open = true;
        self
    }
    #[must_use]
    pub const fn with_observed_epochs(mut self, epochs: Epochs) -> Self {
        self.observed_epochs = Some(epochs);
        self
    }
    #[must_use]
    pub fn operation(&self) -> &str {
        &self.operation
    }
    #[must_use]
    pub const fn caller(&self) -> &SessionId {
        &self.caller
    }
    #[must_use]
    pub const fn caller_liveness(&self) -> ControllerLiveness {
        self.caller_liveness
    }
    #[must_use]
    pub const fn deadline(&self) -> Instant {
        self.deadline
    }
    #[must_use]
    pub const fn rule(&self) -> &AdmissionRule {
        &self.rule
    }
    #[must_use]
    pub const fn gate_open(&self) -> bool {
        self.gate_open
    }
    #[must_use]
    pub const fn observed_epochs(&self) -> Option<Epochs> {
        self.observed_epochs
    }
}

/// Whether a controller transition may replace another live session.
///
/// The named intent keeps ordinary reconnects and explicitly authorized
/// takeovers distinct at every internal call site.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub enum ControllerTakeover {
    Refuse,
    Authorized,
}

/// Stop policy recorded while a launch is still booting.
#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum StopIntent {
    Graceful {
        timeout: Duration,
    },
    /// Ask for a graceful exit, then terminate after the product's bounded
    /// grace policy. This is one transition so a timeout cannot strand the
    /// target in `StopRequested` before escalation receives authority.
    Escalating,
    Force,
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn invalid_modifier_combinations_are_rejected() {
        assert!(
            AdmissionRule::new(
                AccessClass::Write,
                [AdmissionModifier::FastLane, AdmissionModifier::AtomicGroup],
            )
            .is_err()
        );
        assert!(
            AdmissionRule::new(
                AccessClass::Read,
                [AdmissionModifier::Bumps(EpochBumps {
                    instance: true,
                    document: false,
                    compile: false
                })],
            )
            .is_err()
        );
    }
}
