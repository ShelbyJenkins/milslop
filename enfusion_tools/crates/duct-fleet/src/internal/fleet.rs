//! In-memory fleet implementation over opaque product keys.

use std::{
    collections::HashMap,
    fmt,
    hash::Hash,
    num::NonZeroU64,
    ops::{Deref, DerefMut},
    sync::{Arc, Mutex, MutexGuard},
    time::{Instant, SystemTime},
};

use tokio::{
    sync::{Mutex as AsyncMutex, OwnedMutexGuard, OwnedSemaphorePermit, Semaphore},
    time::{Instant as TokioInstant, timeout_at},
};

use super::{
    ActiveCallSnapshot, CallFailureKind, CallId, ControllerLiveness, ControllerSnapshot,
    ExitObservation, FailedReservationSnapshot, FleetErr, PendingReservationSnapshot, ProcessOpErr,
    QuarantineSnapshot, ReservationId, ReservationSnapshot, ReserveLaunchErr,
    RetainedProcessSnapshot, SessionLiveness, SessionSnapshot, StopRequestOutcome, TargetPhase,
    TargetSnapshot,
};
use crate::api::{
    Call, ControllerTakeover, Epochs, FleetLimits, NoProcessVerdict, Process, SessionId,
    SessionRegistration, StopIntent,
};

#[cfg(test)]
use super::ProcessId;
#[cfg(test)]
use crate::api::{
    AccessClass, AdmissionModifier, AdmissionRule, EpochBumps, ProcessExitStatus, SlotName,
};

mod execution;

pub use execution::{
    AdmittedCall, CallOutcome, ExecutionAccess, ExecutionLease, ExecutionSuccess, HeldSlot,
};

/// Pre-retention rejection returns the authoritative process to its caller.
pub struct RejectedProcess<P: Process> {
    source: FleetErr,
    process: P,
}

impl<P: Process> RejectedProcess<P> {
    #[must_use]
    pub fn source(&self) -> &FleetErr {
        &self.source
    }

    #[must_use]
    pub fn into_parts(self) -> (FleetErr, P) {
        (self.source, self.process)
    }
}

impl<P: Process> fmt::Debug for RejectedProcess<P> {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        formatter
            .debug_struct("RejectedProcess")
            .field("source", &self.source)
            .field("process", &std::any::type_name::<P>())
            .finish()
    }
}

/// Registration failures distinguish an unretained, returned process from a
/// stop failure that occurred only after fleet retained the process.
pub enum RegisterProcessErr<P: Process> {
    Rejected(RejectedProcess<P>),
    Retained(P::Err),
}

impl<P: Process> fmt::Debug for RegisterProcessErr<P> {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::Rejected(rejected) => rejected.fmt(formatter),
            Self::Retained(source) => formatter.debug_tuple("Retained").field(source).finish(),
        }
    }
}

impl<P: Process> fmt::Display for RegisterProcessErr<P> {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        match self {
            Self::Rejected(rejected) => rejected.source.fmt(formatter),
            Self::Retained(source) => source.fmt(formatter),
        }
    }
}

impl<P: Process> std::error::Error for RegisterProcessErr<P> {}

/// Generic guard over the one retained process allocation.
///
/// Constructed only by [`Fleet::process`] and [`Fleet::process_by_launch_id`];
/// the constructor stays private to this module so a guard always wraps the
/// fleet's own retained allocation.
pub struct ProcessGuard<P> {
    guard: OwnedMutexGuard<P>,
}

impl<P> ProcessGuard<P> {
    fn new(guard: OwnedMutexGuard<P>) -> Self {
        Self { guard }
    }
}

impl<P> fmt::Debug for ProcessGuard<P> {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        formatter
            .debug_struct("ProcessGuard")
            .field("process", &std::any::type_name::<P>())
            .finish_non_exhaustive()
    }
}

impl<P> Deref for ProcessGuard<P> {
    type Target = P;

    fn deref(&self) -> &Self::Target {
        &self.guard
    }
}

impl<P> DerefMut for ProcessGuard<P> {
    fn deref_mut(&mut self) -> &mut Self::Target {
        &mut self.guard
    }
}

/// Unforgeable in-process authority over one pending launch reservation.
///
/// Minting and verification stay private to this module; unforgeability is
/// exactly the property a public constructor would destroy.
#[derive(Clone)]
pub struct ReservationCapability {
    id: ReservationId,
    seal: Arc<()>,
}

impl ReservationCapability {
    fn new(id: ReservationId, seal: Arc<()>) -> Self {
        Self { id, seal }
    }

    #[must_use]
    pub const fn id(&self) -> ReservationId {
        self.id
    }

    fn authorizes(&self, id: ReservationId, seal: &Arc<()>) -> bool {
        self.id == id && Arc::ptr_eq(&self.seal, seal)
    }
}

impl fmt::Debug for ReservationCapability {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        formatter
            .debug_struct("ReservationCapability")
            .field("id", &self.id)
            .finish_non_exhaustive()
    }
}

impl PartialEq for ReservationCapability {
    fn eq(&self, other: &Self) -> bool {
        self.id == other.id && Arc::ptr_eq(&self.seal, &other.seal)
    }
}

impl Eq for ReservationCapability {}

/// Product-neutral registry and lifecycle owner.
///
/// `K` is target identity and `C` is any additional collision domain. Fleet
/// compares and clones them but never inspects either value.
pub struct Fleet<K, P: Process, C = K> {
    inner: Arc<Inner<K, P, C>>,
}

/// Result of waiting for an exact target's serial gate before a controller
/// decision.
pub enum ControllerTransitionAdmission<K, P: Process, C = K> {
    /// The caller owns the gate and may run its final target proof before
    /// committing the controller change.
    Ready(ControllerTransition<K, P, C>),
    /// Another live controller blocks an ordinary reconnect. The snapshot is
    /// captured while the target gate is held.
    Collision(ControllerSnapshot),
}

/// Exclusive, incarnation-bound authority to commit one controller change.
/// Dropping it makes no state change.
#[must_use = "prove the target and commit the controller transition, or drop without changing control"]
pub struct ControllerTransition<K, P: Process, C = K> {
    fleet: Fleet<K, P, C>,
    target: K,
    incarnation: ReservationId,
    session: SessionId,
    takeover: ControllerTakeover,
    _permit: OwnedSemaphorePermit,
}

/// Controller state written by a committed transition, plus the bounded
/// prior-controller evidence when one was replaced.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ControllerTransitionResult {
    pub controller: ControllerSnapshot,
    pub adopted_from: Option<ControllerSnapshot>,
}

impl<K, P: Process, C> Clone for Fleet<K, P, C> {
    fn clone(&self) -> Self {
        Self {
            inner: Arc::clone(&self.inner),
        }
    }
}

struct Inner<K, P: Process, C> {
    limits: FleetLimits,
    state: Mutex<State<K, P, C>>,
    host_gate: Arc<Semaphore>,
}

struct State<K, P: Process, C> {
    next_id: u64,
    sessions: HashMap<SessionId, SessionRecord>,
    agents: HashMap<crate::api::AgentName, SessionId>,
    reservations: HashMap<ReservationId, ReservationRecord<K, C>>,
    target_owners: HashMap<K, ReservationId>,
    claim_owners: HashMap<C, ReservationId>,
    targets: HashMap<K, TargetRecord<K, P, C>>,
}

struct SessionRecord {
    registration: SessionRegistration,
    liveness: SessionLiveness,
    registered_at: SystemTime,
    last_activity_at: SystemTime,
}

struct ReservationRecord<K, C> {
    owner: SessionId,
    target: K,
    claims: Vec<C>,
    shared: Vec<K>,
    stop_intent: Option<StopIntent>,
    quarantine: Option<QuarantineSnapshot>,
    seal: Arc<()>,
}

struct TargetRecord<K, P: Process, C> {
    owner: SessionId,
    reservation: ReservationId,
    claims: Vec<C>,
    shared: Vec<K>,
    process: Arc<AsyncMutex<P>>,
    identity: P::Identity,
    launch_id: String,
    pid: super::ProcessId,
    phase: TargetPhase,
    controller: Option<ControllerSnapshot>,
    active_call: Option<ActiveCallSnapshot>,
    epochs: Epochs,
    quarantine: Option<QuarantineSnapshot>,
    last_failure: Option<(CallFailureKind, String)>,
    gate: Arc<Semaphore>,
    queued_calls: usize,
    slot_gates: HashMap<crate::api::SlotName, Arc<Semaphore>>,
}

impl<K, P: Process, C> TargetRecord<K, P, C> {
    fn require_stop_authority(&self, session: &SessionId) -> Result<(), FleetErr> {
        if self.phase != TargetPhase::Running {
            return Err(FleetErr::ProcessUnavailable);
        }
        if self.owner == *session
            || self.controller.as_ref().is_some_and(|controller| {
                controller.session == *session && controller.liveness == ControllerLiveness::Live
            })
        {
            Ok(())
        } else {
            Err(FleetErr::ControllerRequired)
        }
    }
}

impl<K: Eq + Hash + Clone, P: Process, C: Eq + Hash + Clone> Default for Fleet<K, P, C> {
    fn default() -> Self {
        Self::new()
    }
}

impl<K: Eq + Hash + Clone, P: Process, C: Eq + Hash + Clone> Fleet<K, P, C> {
    #[must_use]
    pub fn new() -> Self {
        Self::with_limits(FleetLimits::default())
    }

    #[must_use]
    pub fn with_limits(limits: FleetLimits) -> Self {
        Self {
            inner: Arc::new(Inner {
                limits,
                state: Mutex::new(State {
                    next_id: 1,
                    sessions: HashMap::new(),
                    agents: HashMap::new(),
                    reservations: HashMap::new(),
                    target_owners: HashMap::new(),
                    claim_owners: HashMap::new(),
                    targets: HashMap::new(),
                }),
                host_gate: Arc::new(Semaphore::new(1)),
            }),
        }
    }

    #[must_use]
    pub fn limits(&self) -> FleetLimits {
        self.inner.limits
    }

    pub fn register_session(
        &self,
        registration: SessionRegistration,
    ) -> Result<SessionSnapshot, FleetErr> {
        let now = SystemTime::now();
        let mut state = self.lock_state();
        if state.sessions.contains_key(&registration.id) {
            return Err(FleetErr::SessionExists {
                session: registration.id,
            });
        }
        if let Some(agent) = &registration.agent_name
            && let Some(holder) = state.agents.get(agent)
        {
            return Err(FleetErr::AgentConflict {
                agent: agent.clone(),
                holder: holder.clone(),
            });
        }
        if let Some(agent) = &registration.agent_name {
            state.agents.insert(agent.clone(), registration.id.clone());
        }
        let snapshot = SessionSnapshot {
            id: registration.id.clone(),
            agent_name: registration.agent_name.clone(),
            client_info: registration.client_info.clone(),
            client_pid: registration.client_pid,
            liveness: SessionLiveness::Live,
            registered_at: now,
            last_activity_at: now,
        };
        state.sessions.insert(
            registration.id.clone(),
            SessionRecord {
                registration,
                liveness: SessionLiveness::Live,
                registered_at: now,
                last_activity_at: now,
            },
        );
        Ok(snapshot)
    }

    pub fn touch_session(&self, session: &SessionId) -> Result<SessionSnapshot, FleetErr> {
        let mut state = self.lock_state();
        let record = state.live_session_mut(session)?;
        record.last_activity_at = SystemTime::now();
        Ok(record.snapshot())
    }

    /// Replace a live session's client description, including the copy each
    /// of its controllers holds.
    pub fn describe_session(
        &self,
        session: &SessionId,
        client_info: String,
    ) -> Result<SessionSnapshot, FleetErr> {
        let mut state = self.lock_state();
        let snapshot = {
            let record = state.live_session_mut(session)?;
            record.registration.client_info = Some(client_info);
            record.snapshot()
        };
        for target in state.targets.values_mut() {
            if let Some(controller) = &mut target.controller
                && controller.session == *session
            {
                controller.client_info.clone_from(&snapshot.client_info);
            }
        }
        drop(state);
        Ok(snapshot)
    }

    pub fn close_session(&self, session: &SessionId) -> Result<SessionSnapshot, FleetErr> {
        let mut state = self.lock_state();
        let agent = {
            let record = state.live_session_mut(session)?;
            record.liveness = SessionLiveness::Closed;
            record.last_activity_at = SystemTime::now();
            record.registration.agent_name.clone()
        };
        if let Some(agent) = agent {
            state.agents.remove(&agent);
        }
        for target in state.targets.values_mut() {
            if let Some(controller) = &mut target.controller
                && controller.session == *session
            {
                controller.liveness = ControllerLiveness::Orphaned;
            }
        }
        Ok(state
            .sessions
            .get(session)
            .expect("closed session remains retained")
            .snapshot())
    }

    /// Return every session that can still authorize calls, ordered by its
    /// opaque server-generated identity.
    #[must_use]
    pub fn live_sessions(&self) -> Vec<SessionSnapshot> {
        let state = self.lock_state();
        let mut sessions = state
            .sessions
            .values()
            .filter(|record| record.liveness == SessionLiveness::Live)
            .map(SessionRecord::snapshot)
            .collect::<Vec<_>>();
        sessions.sort_by(|left, right| left.id.cmp(&right.id));
        sessions
    }

    pub fn reserve_launch(
        &self,
        session: &SessionId,
        target: K,
        claims: impl IntoIterator<Item = C>,
    ) -> Result<ReservationSnapshot<K>, FleetErr> {
        self.reserve_launch_sharing(session, target, claims, Vec::new())
            .map_err(|error| match error {
                ReserveLaunchErr::Fleet(error) => error,
                ReserveLaunchErr::SharedClaim { reservation, .. } => {
                    FleetErr::ReservationConflict {
                        holder: reservation,
                    }
                }
            })
    }

    /// Reserve exclusive resources and session-shared keys in one admission decision.
    pub fn reserve_launch_sharing(
        &self,
        session: &SessionId,
        target: K,
        claims: impl IntoIterator<Item = C>,
        shared: Vec<K>,
    ) -> Result<ReservationSnapshot<K>, ReserveLaunchErr<K>> {
        let mut state = self.lock_state();
        state.require_live_session(session)?;
        if let Some(holder) = state.target_owners.get(&target) {
            let error = if state.targets.contains_key(&target) {
                FleetErr::TargetActive { holder: *holder }
            } else {
                FleetErr::TargetReserved { holder: *holder }
            };
            return Err(error.into());
        }
        if let Some((claim, key, reservation, owner)) =
            state.shared_conflict(session, &target, &shared)
        {
            return Err(ReserveLaunchErr::SharedClaim {
                claim: claim.clone(),
                target: key.clone(),
                reservation,
                holder: owner.clone(),
                client_info: state
                    .sessions
                    .get(owner)
                    .and_then(|s| s.registration.client_info.clone()),
            });
        }
        let mut unique_claims = Vec::new();
        for claim in claims {
            if unique_claims.contains(&claim) {
                continue;
            }
            if let Some(holder) = state.claim_owners.get(&claim) {
                return Err(FleetErr::ReservationConflict { holder: *holder }.into());
            }
            unique_claims.push(claim);
        }
        let id = ReservationId::new(state.allocate_id("reservation")?);
        let seal = Arc::new(());
        let capability = ReservationCapability::new(id, Arc::clone(&seal));
        state.target_owners.insert(target.clone(), id);
        for claim in &unique_claims {
            state.claim_owners.insert(claim.clone(), id);
        }
        state.reservations.insert(
            id,
            ReservationRecord {
                owner: session.clone(),
                target: target.clone(),
                claims: unique_claims,
                shared,
                stop_intent: None,
                quarantine: None,
                seal,
            },
        );
        Ok(ReservationSnapshot {
            id,
            capability,
            owner: session.clone(),
            target,
            stop_intent: None,
            quarantine: None,
        })
    }

    /// Settle a reservation only after the launcher definitively reports that
    /// it created no process. Unknown spawn outcomes deliberately have no
    /// settlement value and therefore retain every claim.
    pub fn settle_failed_reservation(
        &self,
        capability: &ReservationCapability,
        verdict: NoProcessVerdict,
    ) -> Result<FailedReservationSnapshot<K>, FleetErr> {
        let mut state = self.lock_state();
        let reservation = capability.id();
        let pending = state
            .reservations
            .get(&reservation)
            .ok_or(FleetErr::ReservationUnknown { reservation })?;
        if !capability.authorizes(reservation, &pending.seal) {
            return Err(FleetErr::ReservationUnauthorized { reservation });
        }
        let pending = state
            .reservations
            .remove(&reservation)
            .expect("owner-validated reservation remains registered");
        if state.target_owners.get(&pending.target) == Some(&reservation) {
            state.target_owners.remove(&pending.target);
        }
        for claim in pending.claims {
            if state.claim_owners.get(&claim) == Some(&reservation) {
                state.claim_owners.remove(&claim);
            }
        }
        Ok(FailedReservationSnapshot {
            reservation,
            owner: pending.owner,
            target: pending.target,
            verdict,
        })
    }

    pub fn quarantine_reservation(
        &self,
        capability: &ReservationCapability,
        reason: impl Into<String>,
    ) -> Result<PendingReservationSnapshot<K>, FleetErr> {
        let reason = reason.into();
        let reservation = capability.id();
        let mut state = self.lock_state();
        let pending = state
            .reservations
            .get_mut(&reservation)
            .ok_or(FleetErr::ReservationUnknown { reservation })?;
        if !capability.authorizes(reservation, &pending.seal) {
            return Err(FleetErr::ReservationUnauthorized { reservation });
        }
        pending.quarantine = Some(QuarantineSnapshot {
            reason,
            since: SystemTime::now(),
        });
        Ok(PendingReservationSnapshot {
            id: reservation,
            owner: pending.owner.clone(),
            target: pending.target.clone(),
            stop_intent: pending.stop_intent,
            quarantine: pending.quarantine.clone(),
        })
    }

    /// Conservatively quarantine a pending reservation by stable ID.
    ///
    /// This narrow supervisor seam does not grant registration or settlement
    /// authority. It exists so a host can retain claims after a task panic
    /// without obtaining the reservation capability from status enumeration.
    pub fn quarantine_reservation_by_id(
        &self,
        reservation: ReservationId,
        reason: impl Into<String>,
    ) -> Result<PendingReservationSnapshot<K>, FleetErr> {
        let mut state = self.lock_state();
        let pending = state
            .reservations
            .get_mut(&reservation)
            .ok_or(FleetErr::ReservationUnknown { reservation })?;
        pending.quarantine = Some(QuarantineSnapshot {
            reason: reason.into(),
            since: SystemTime::now(),
        });
        Ok(PendingReservationSnapshot {
            id: reservation,
            owner: pending.owner.clone(),
            target: pending.target.clone(),
            stop_intent: pending.stop_intent,
            quarantine: pending.quarantine.clone(),
        })
    }

    /// Retain and diagnose a process whose adapter-side verdict or follow-up
    /// transition is uncertain. Claims remain held until exit or explicit
    /// controller reconciliation.
    pub fn quarantine_target(
        &self,
        target: &K,
        reason: impl Into<String>,
    ) -> Result<TargetSnapshot<K, P::Identity>, FleetErr> {
        let mut state = self.lock_state();
        let record = state
            .targets
            .get_mut(target)
            .ok_or(FleetErr::ProcessUnavailable)?;
        record.quarantine = Some(QuarantineSnapshot {
            reason: reason.into(),
            since: SystemTime::now(),
        });
        Ok(TargetSnapshot {
            key: target.clone(),
            process: RetainedProcessSnapshot {
                launch_id: record.launch_id.clone(),
                identity: record.identity.clone(),
                pid: record.pid,
                reservation: record.reservation,
                phase: record.phase,
            },
            controller: record.controller.clone(),
            active_call: record.active_call.clone(),
            epochs: record.epochs,
            quarantine: record.quarantine.clone(),
            last_failure: record.last_failure.clone(),
        })
    }

    /// Resolve one pending reservation only through its authority capability.
    pub fn reservation(
        &self,
        capability: &ReservationCapability,
    ) -> Result<ReservationSnapshot<K>, FleetErr> {
        let reservation = capability.id();
        let state = self.lock_state();
        let pending = state
            .reservations
            .get(&reservation)
            .ok_or(FleetErr::ReservationUnknown { reservation })?;
        if !capability.authorizes(reservation, &pending.seal) {
            return Err(FleetErr::ReservationUnauthorized { reservation });
        }
        Ok(ReservationSnapshot {
            id: reservation,
            capability: capability.clone(),
            owner: pending.owner.clone(),
            target: pending.target.clone(),
            stop_intent: pending.stop_intent,
            quarantine: pending.quarantine.clone(),
        })
    }

    /// Register a launcher verdict and then execute any stop intent recorded
    /// while startup was in progress.
    ///
    /// Every rejection before insertion returns `P`. Once inserted, an error
    /// can only be a process error and the controlling handle remains retained.
    #[expect(
        clippy::too_many_lines,
        reason = "one state-lock transaction validates and transfers process ownership before deferred stop"
    )]
    pub async fn register_process(
        &self,
        capability: &ReservationCapability,
        process: P,
    ) -> Result<RetainedProcessSnapshot<P::Identity>, RegisterProcessErr<P>> {
        let reservation = capability.id();
        let launch_id = process.launch_id().to_owned();
        let identity = process.identity();
        let pid = process.pid();

        let (cell, stop_intent) = {
            let mut state = self.lock_state();
            let Some(pending) = state.reservations.get(&reservation) else {
                return Err(RegisterProcessErr::Rejected(RejectedProcess {
                    source: FleetErr::ReservationUnknown { reservation },
                    process,
                }));
            };
            if !capability.authorizes(reservation, &pending.seal) {
                return Err(RegisterProcessErr::Rejected(RejectedProcess {
                    source: FleetErr::ReservationUnauthorized { reservation },
                    process,
                }));
            }
            if launch_id.is_empty() {
                return Err(RegisterProcessErr::Rejected(RejectedProcess {
                    source: FleetErr::InvalidLaunchId { reservation },
                    process,
                }));
            }
            if state
                .targets
                .values()
                .any(|record| record.launch_id == launch_id)
            {
                return Err(RegisterProcessErr::Rejected(RejectedProcess {
                    source: FleetErr::LaunchIdAmbiguous {
                        launch_id: launch_id.clone(),
                    },
                    process,
                }));
            }
            let pending = state
                .reservations
                .remove(&reservation)
                .expect("validated reservation remains registered");
            let owner_session = state
                .sessions
                .get(&pending.owner)
                .expect("reservation owner remains registered")
                .snapshot();
            let controller = ControllerSnapshot {
                session: pending.owner.clone(),
                agent_name: owner_session.agent_name,
                client_info: owner_session.client_info,
                description: None,
                liveness: match owner_session.liveness {
                    SessionLiveness::Live => ControllerLiveness::Live,
                    SessionLiveness::Closed => ControllerLiveness::Orphaned,
                },
                claimed_at: SystemTime::now(),
                last_activity_at: owner_session.last_activity_at,
            };
            let target = pending.target.clone();
            let stop_intent = pending.stop_intent;
            let cell = Arc::new(AsyncMutex::new(process));
            let previous = state.targets.insert(
                target,
                TargetRecord {
                    owner: pending.owner,
                    reservation,
                    claims: pending.claims,
                    shared: pending.shared,
                    process: Arc::clone(&cell),
                    identity: identity.clone(),
                    launch_id: launch_id.clone(),
                    pid,
                    phase: if stop_intent.is_some() {
                        TargetPhase::StopRequested
                    } else {
                        TargetPhase::Running
                    },
                    controller: Some(controller),
                    active_call: None,
                    epochs: Epochs::default(),
                    quarantine: None,
                    last_failure: None,
                    gate: Arc::new(Semaphore::new(1)),
                    queued_calls: 0,
                    slot_gates: HashMap::new(),
                },
            );
            debug_assert!(
                previous.is_none(),
                "reserved target must not already be active"
            );
            (cell, stop_intent)
        };

        if let Some(intent) = stop_intent {
            let mut process = Arc::clone(&cell).lock_owned().await;
            match intent {
                StopIntent::Graceful { timeout } => process.stop_graceful(timeout).await,
                StopIntent::Escalating => process.stop_escalating().await,
                StopIntent::Force => process.stop_force().await,
            }
            .map_err(RegisterProcessErr::Retained)?;
        }

        Ok(RetainedProcessSnapshot {
            launch_id,
            identity,
            pid,
            reservation,
            phase: if stop_intent.is_some() {
                TargetPhase::StopRequested
            } else {
                TargetPhase::Running
            },
        })
    }

    /// Stop a retained process or record the request against its booting
    /// reservation. A retained stop waits for the per-instance execution
    /// lease and revalidates the exact incarnation before changing phase.
    /// No reservation is released by this transition.
    pub async fn request_stop(
        &self,
        session: &SessionId,
        target: &K,
        intent: StopIntent,
    ) -> Result<StopRequestOutcome<P::StopOutcome>, ProcessOpErr<P::Err>> {
        let (gate, incarnation) = {
            let mut state = self.lock_state();
            state.require_live_session(session)?;
            let Some(reservation) = state.target_owners.get(target).copied() else {
                return Err(FleetErr::ProcessUnavailable.into());
            };
            if let Some(pending) = state.reservations.get_mut(&reservation) {
                if pending.owner != *session {
                    return Err(FleetErr::ReservationUnauthorized { reservation }.into());
                }
                pending.stop_intent = Some(intent);
                return Ok(StopRequestOutcome::Deferred { reservation });
            }
            let target = state
                .targets
                .get(target)
                .ok_or(FleetErr::ProcessUnavailable)?;
            if target.reservation != reservation {
                return Err(FleetErr::ProcessUnavailable.into());
            }
            target.require_stop_authority(session)?;
            (Arc::clone(&target.gate), target.reservation)
        };

        let _instance_permit = gate
            .acquire_owned()
            .await
            .map_err(|_| FleetErr::ProcessUnavailable)?;
        let process_cell = {
            let state = self.lock_state();
            state.require_live_session(session)?;
            let target = state
                .targets
                .get(target)
                .ok_or(FleetErr::ProcessUnavailable)?;
            if target.reservation != incarnation {
                return Err(FleetErr::ProcessUnavailable.into());
            }
            target.require_stop_authority(session)?;
            Arc::clone(&target.process)
        };
        let mut process = Arc::clone(&process_cell).lock_owned().await;
        {
            let mut state = self.lock_state();
            state.require_live_session(session)?;
            let target = state
                .targets
                .get_mut(target)
                .ok_or(FleetErr::ProcessUnavailable)?;
            if target.reservation != incarnation || !Arc::ptr_eq(&target.process, &process_cell) {
                return Err(FleetErr::ProcessUnavailable.into());
            }
            target.require_stop_authority(session)?;
            target.phase = TargetPhase::StopRequested;
        }
        let outcome = match intent {
            StopIntent::Graceful { timeout } => process.stop_graceful(timeout).await,
            StopIntent::Escalating => process.stop_escalating().await,
            StopIntent::Force => process.stop_force().await,
        }
        .map_err(ProcessOpErr::Process)?;
        Ok(StopRequestOutcome::Stopped(outcome))
    }

    pub async fn process(&self, target: &K) -> Result<ProcessGuard<P>, FleetErr> {
        let cell = {
            let state = self.lock_state();
            let record = state
                .targets
                .get(target)
                .ok_or(FleetErr::ProcessUnavailable)?;
            if record.phase == TargetPhase::Exited {
                return Err(FleetErr::ProcessUnavailable);
            }
            Arc::clone(&record.process)
        };
        Ok(ProcessGuard::new(cell.lock_owned().await))
    }

    pub async fn request_stop_by_launch_id(
        &self,
        session: &SessionId,
        launch_id: &str,
        intent: StopIntent,
    ) -> Result<StopRequestOutcome<P::StopOutcome>, ProcessOpErr<P::Err>> {
        let target = self.target_key_for_launch_id(launch_id)?;
        self.request_stop(session, &target, intent).await
    }

    pub async fn observe_exit_by_launch_id(
        &self,
        launch_id: &str,
    ) -> Result<ExitObservation, ProcessOpErr<P::Err>> {
        let target = self.target_key_for_launch_id(launch_id)?;
        self.observe_exit(&target).await
    }

    #[must_use]
    pub fn target(&self, key: &K) -> Option<TargetSnapshot<K, P::Identity>> {
        self.lock_state()
            .targets
            .get(key)
            .map(|target| TargetSnapshot {
                key: key.clone(),
                process: RetainedProcessSnapshot {
                    launch_id: target.launch_id.clone(),
                    identity: target.identity.clone(),
                    pid: target.pid,
                    reservation: target.reservation,
                    phase: target.phase,
                },
                controller: target.controller.clone(),
                active_call: target.active_call.clone(),
                epochs: target.epochs,
                quarantine: target.quarantine.clone(),
                last_failure: target.last_failure.clone(),
            })
    }

    /// Product-neutral pending launch state for host status composition.
    #[must_use]
    pub fn reservations(&self) -> Vec<PendingReservationSnapshot<K>> {
        let state = self.lock_state();
        state
            .reservations
            .iter()
            .map(|(id, pending)| PendingReservationSnapshot {
                id: *id,
                owner: pending.owner.clone(),
                target: pending.target.clone(),
                stop_intent: pending.stop_intent,
                quarantine: pending.quarantine.clone(),
            })
            .collect()
    }

    /// Product-neutral retained target state for host status composition.
    #[must_use]
    pub fn targets(&self) -> Vec<TargetSnapshot<K, P::Identity>> {
        let state = self.lock_state();
        state
            .targets
            .iter()
            .map(|(key, target)| TargetSnapshot {
                key: key.clone(),
                process: RetainedProcessSnapshot {
                    launch_id: target.launch_id.clone(),
                    identity: target.identity.clone(),
                    pid: target.pid,
                    reservation: target.reservation,
                    phase: target.phase,
                },
                controller: target.controller.clone(),
                active_call: target.active_call.clone(),
                epochs: target.epochs,
                quarantine: target.quarantine.clone(),
                last_failure: target.last_failure.clone(),
            })
            .collect()
    }

    pub async fn process_by_launch_id(&self, launch_id: &str) -> Result<ProcessGuard<P>, FleetErr> {
        let cell = {
            let state = self.lock_state();
            let mut matches = state
                .targets
                .values()
                .filter(|record| record.launch_id == launch_id);
            let first = matches.next().ok_or_else(|| FleetErr::LaunchIdUnknown {
                launch_id: launch_id.to_owned(),
            })?;
            if matches.next().is_some() {
                return Err(FleetErr::LaunchIdAmbiguous {
                    launch_id: launch_id.to_owned(),
                });
            }
            if first.phase == TargetPhase::Exited {
                return Err(FleetErr::ProcessUnavailable);
            }
            Arc::clone(&first.process)
        };
        Ok(ProcessGuard::new(cell.lock_owned().await))
    }

    /// Release target and claim reservations only after the retained handle
    /// proves exit. Observation errors leave ownership unchanged.
    pub async fn observe_exit(&self, target: &K) -> Result<ExitObservation, ProcessOpErr<P::Err>> {
        let cell = {
            let state = self.lock_state();
            state
                .targets
                .get(target)
                .map(|record| Arc::clone(&record.process))
                .ok_or(FleetErr::ProcessUnavailable)?
        };
        let exit = {
            let mut process = Arc::clone(&cell).lock_owned().await;
            process.try_wait().map_err(ProcessOpErr::Process)?
        };
        let Some(exit) = exit else {
            return Ok(ExitObservation::Running);
        };

        let mut state = self.lock_state();
        let same_process = state
            .targets
            .get(target)
            .is_some_and(|record| Arc::ptr_eq(&record.process, &cell));
        if same_process {
            if let Some(record) = state.targets.get_mut(target)
                && record.active_call.is_some()
            {
                record.phase = TargetPhase::Exited;
                return Ok(ExitObservation::Exited(exit));
            }
            let record = state
                .targets
                .remove(target)
                .expect("observed retained target remains registered");
            state.target_owners.remove(target);
            for claim in record.claims {
                if state.claim_owners.get(&claim) == Some(&record.reservation) {
                    state.claim_owners.remove(&claim);
                }
            }
        }
        Ok(ExitObservation::Exited(exit))
    }

    pub fn target_key_for_launch_id(&self, launch_id: &str) -> Result<K, FleetErr> {
        let state = self.lock_state();
        let mut matches = state
            .targets
            .iter()
            .filter(|(_, record)| record.launch_id == launch_id);
        let (target, _) = matches.next().ok_or_else(|| FleetErr::LaunchIdUnknown {
            launch_id: launch_id.to_owned(),
        })?;
        if matches.next().is_some() {
            return Err(FleetErr::LaunchIdAmbiguous {
                launch_id: launch_id.to_owned(),
            });
        }
        Ok(target.clone())
    }

    /// Test-only immediate claim seam for constructing retained-call
    /// fixtures. Production controller changes must use
    /// [`Self::prepare_controller_transition`] so proof and commit share the
    /// exact target gate.
    #[cfg(test)]
    fn claim_controller(
        &self,
        session: &SessionId,
        target: &K,
        description: Option<String>,
    ) -> Result<ControllerSnapshot, FleetErr> {
        let now = SystemTime::now();
        let mut state = self.lock_state();
        let session_record = state.require_live_session(session)?.snapshot();
        let target = state
            .targets
            .get_mut(target)
            .ok_or(FleetErr::ProcessUnavailable)?;
        if target.phase != TargetPhase::Running {
            return Err(FleetErr::ProcessUnavailable);
        }
        if let Some(controller) = &target.controller
            && controller.liveness == ControllerLiveness::Live
            && controller.session != *session
        {
            return Err(FleetErr::ControllerCollision {
                holder: controller.session.clone(),
            });
        }
        if let Some(active) = &target.active_call {
            return Err(FleetErr::Busy {
                active: Box::new(active.clone()),
            });
        }
        let controller = ControllerSnapshot {
            session: session.clone(),
            agent_name: session_record.agent_name,
            client_info: session_record.client_info,
            description,
            liveness: ControllerLiveness::Live,
            claimed_at: now,
            last_activity_at: now,
        };
        target.controller = Some(controller.clone());
        Ok(controller)
    }

    /// Wait for an exact retained target's serial gate, then decide whether
    /// the caller may become controller without changing state yet.
    ///
    /// The returned guard keeps the gate through the caller's final process,
    /// endpoint, and readiness proof. Its commit rechecks the target
    /// incarnation and controller under the registry lock, so a stale
    /// pre-wait snapshot cannot authorize a transfer.
    pub async fn prepare_controller_transition(
        &self,
        session: &SessionId,
        target: &K,
        takeover: ControllerTakeover,
        deadline: Instant,
    ) -> Result<ControllerTransitionAdmission<K, P, C>, FleetErr>
    where
        K: Send + Sync + 'static,
        C: Send + 'static,
    {
        if deadline <= Instant::now() {
            return Err(FleetErr::Deadline);
        }
        let (incarnation, gate) = {
            let state = self.lock_state();
            state.require_live_session(session)?;
            let record = state
                .targets
                .get(target)
                .ok_or(FleetErr::ProcessUnavailable)?;
            if record.phase != TargetPhase::Running {
                return Err(FleetErr::ProcessUnavailable);
            }
            if let Some(quarantine) = &record.quarantine {
                return Err(FleetErr::Quarantined {
                    quarantine: Box::new(quarantine.clone()),
                });
            }
            (record.reservation, Arc::clone(&record.gate))
        };
        let permit = timeout_at(TokioInstant::from_std(deadline), gate.acquire_owned())
            .await
            .map_err(|_| FleetErr::Deadline)?
            .map_err(|_| FleetErr::ProcessUnavailable)?;

        let collision = {
            let state = self.lock_state();
            state.require_live_session(session)?;
            let record = state
                .targets
                .get(target)
                .ok_or(FleetErr::ProcessUnavailable)?;
            if record.reservation != incarnation || record.phase != TargetPhase::Running {
                return Err(FleetErr::ProcessUnavailable);
            }
            if let Some(quarantine) = &record.quarantine {
                return Err(FleetErr::Quarantined {
                    quarantine: Box::new(quarantine.clone()),
                });
            }
            if let Some(active) = &record.active_call {
                return Err(FleetErr::Busy {
                    active: Box::new(active.clone()),
                });
            }
            record.controller.as_ref().and_then(|controller| {
                (controller.liveness == ControllerLiveness::Live
                    && controller.session != *session
                    && takeover == ControllerTakeover::Refuse)
                    .then(|| controller.clone())
            })
        };
        if let Some(controller) = collision {
            return Ok(ControllerTransitionAdmission::Collision(controller));
        }
        Ok(ControllerTransitionAdmission::Ready(ControllerTransition {
            fleet: self.clone(),
            target: target.clone(),
            incarnation,
            session: session.clone(),
            takeover,
            _permit: permit,
        }))
    }

    /// Begin the admitted call against exactly the incarnation it was
    /// admitted for. The check lives under the same lock that records the
    /// active call, so a target released and re-registered under the same key
    /// refuses the stale call instead of executing against the replacement.
    fn begin_call(
        &self,
        target: &K,
        incarnation: ReservationId,
        call: &Call,
    ) -> Result<ActiveCallSnapshot, FleetErr> {
        let now = Instant::now();
        if call.deadline() <= now {
            return Err(FleetErr::Deadline);
        }
        let mut state = self.lock_state();
        if call.caller_liveness() == ControllerLiveness::Live {
            state.require_live_session(call.caller())?;
        }
        let id = CallId::new(state.allocate_id("call")?);
        let target = state
            .targets
            .get_mut(target)
            .ok_or(FleetErr::ProcessUnavailable)?;
        if target.reservation != incarnation {
            return Err(FleetErr::ProcessUnavailable);
        }
        if target.phase != TargetPhase::Running {
            return Err(FleetErr::ProcessUnavailable);
        }
        if let Some(observed) = call.observed_epochs()
            && observed != target.epochs
        {
            return Err(FleetErr::StaleEpochs {
                observed,
                current: target.epochs,
            });
        }
        if let Some(quarantine) = &target.quarantine {
            return Err(FleetErr::Quarantined {
                quarantine: Box::new(quarantine.clone()),
            });
        }
        if call.rule().access().requires_controller()
            && !target.controller.as_ref().is_some_and(|controller| {
                controller.session == *call.caller()
                    && controller.liveness == call.caller_liveness()
            })
        {
            return Err(FleetErr::ControllerRequired);
        }
        if let Some(active) = &target.active_call {
            return Err(FleetErr::Busy {
                active: Box::new(active.clone()),
            });
        }
        let active = ActiveCallSnapshot {
            id,
            operation: call.operation().to_owned(),
            caller: call.caller().clone(),
            started_at: SystemTime::now(),
            started: now,
            deadline: call.deadline(),
            access: call.rule().access(),
        };
        target.active_call = Some(active.clone());
        Ok(active)
    }

    fn finish_call(
        &self,
        target: &K,
        call: CallId,
        outcome: CallOutcome,
        declared_bumps: crate::api::EpochBumps,
    ) -> Result<Epochs, FleetErr> {
        let mut state = self.lock_state();
        let target = state
            .targets
            .get_mut(target)
            .ok_or(FleetErr::ProcessUnavailable)?;
        if target.active_call.as_ref().map(|active| active.id) != Some(call) {
            return Err(FleetErr::OutcomeRecorded);
        }
        let bumps = outcome.bumps(declared_bumps);
        let Some(epochs) = target.epochs.checked_apply(bumps) else {
            // A possibly committed external mutation cannot be represented by
            // wrapped or silently unchanged epochs. Settle the active call in
            // an explicitly uncertain state and require reconciliation.
            let diagnosis = "epoch counter overflow prevented durable outcome recording".to_owned();
            target.last_failure = Some((CallFailureKind::Unknown, diagnosis.clone()));
            target.quarantine = Some(QuarantineSnapshot {
                reason: diagnosis,
                since: SystemTime::now(),
            });
            target.active_call = None;
            return Err(FleetErr::EpochOverflow);
        };
        target.last_failure = outcome
            .failure()
            .map(|(kind, diagnosis)| (kind, diagnosis.to_owned()));
        if let CallOutcome::Unknown { diagnosis } = outcome {
            target.quarantine = Some(QuarantineSnapshot {
                reason: diagnosis,
                since: SystemTime::now(),
            });
        }
        target.active_call = None;
        target.epochs = epochs;
        Ok(epochs)
    }

    /// Clear uncertainty only through an explicit controller reconciliation.
    pub fn clear_quarantine(&self, session: &SessionId, target: &K) -> Result<bool, FleetErr> {
        let mut state = self.lock_state();
        state.require_live_session(session)?;
        let target = state
            .targets
            .get_mut(target)
            .ok_or(FleetErr::ProcessUnavailable)?;
        if !target.controller.as_ref().is_some_and(|controller| {
            controller.session == *session && controller.liveness == ControllerLiveness::Live
        }) {
            return Err(FleetErr::ControllerRequired);
        }
        Ok(target.quarantine.take().is_some())
    }

    fn lock_state(&self) -> MutexGuard<'_, State<K, P, C>> {
        self.inner
            .state
            .lock()
            .unwrap_or_else(std::sync::PoisonError::into_inner)
    }
}

impl<K: Eq + Hash + Clone, P: Process, C: Eq + Hash + Clone> ControllerTransition<K, P, C> {
    /// Adopt all of a departed session's targets and pending launches in one registry write.
    /// A busy sibling leaves every controller in place. The caller can retry when its call ends.
    pub fn commit_orphaned_session(self, departed: &SessionId) -> Result<Vec<K>, FleetErr> {
        let mut state = self.fleet.lock_state();
        let successor = &state.require_live_session(&self.session)?.registration;
        let selected = state
            .targets
            .get(&self.target)
            .ok_or(FleetErr::ProcessUnavailable)?;
        if selected.reservation != self.incarnation || selected.phase != TargetPhase::Running {
            return Err(FleetErr::ProcessUnavailable);
        }
        let belongs = |controller: &ControllerSnapshot| {
            controller.session == *departed && controller.liveness == ControllerLiveness::Orphaned
        };
        if !selected.controller.as_ref().is_some_and(belongs) {
            return Err(FleetErr::ControllerRequired);
        }
        if let Some(active) = state
            .targets
            .values()
            .filter(|target| target.controller.as_ref().is_some_and(belongs))
            .find_map(|target| target.active_call.as_ref())
        {
            return Err(FleetErr::Busy {
                active: Box::new(active.clone()),
            });
        }
        let now = SystemTime::now();
        let controller = ControllerSnapshot {
            session: self.session,
            agent_name: successor.agent_name.clone(),
            client_info: successor.client_info.clone(),
            description: None,
            liveness: ControllerLiveness::Live,
            claimed_at: now,
            last_activity_at: now,
        };
        let mut others = Vec::new();
        for (key, target) in &mut state.targets {
            if target.controller.as_ref().is_some_and(belongs) {
                target.controller = Some(controller.clone());
                if *key != self.target {
                    others.push(key.clone());
                }
            }
        }
        for pending in state
            .reservations
            .values_mut()
            .filter(|p| p.owner == *departed)
        {
            pending.owner = controller.session.clone();
            others.push(pending.target.clone());
        }
        drop(state);
        Ok(others)
    }

    /// Atomically install or refresh the caller as controller after the
    /// caller's proof has succeeded under this guard.
    pub fn commit(self) -> Result<ControllerTransitionResult, FleetErr> {
        let now = SystemTime::now();
        let mut state = self.fleet.lock_state();
        let session_record = state.require_live_session(&self.session)?.snapshot();
        if let Some((_, _, holder, _)) = state
            .targets
            .get(&self.target)
            .and_then(|r| state.shared_conflict(&self.session, &self.target, &r.shared))
        {
            return Err(FleetErr::ReservationConflict { holder });
        }
        let record = state
            .targets
            .get_mut(&self.target)
            .ok_or(FleetErr::ProcessUnavailable)?;
        if record.reservation != self.incarnation || record.phase != TargetPhase::Running {
            return Err(FleetErr::ProcessUnavailable);
        }
        if let Some(quarantine) = &record.quarantine {
            return Err(FleetErr::Quarantined {
                quarantine: Box::new(quarantine.clone()),
            });
        }
        if let Some(active) = &record.active_call {
            return Err(FleetErr::Busy {
                active: Box::new(active.clone()),
            });
        }

        if let Some(controller) = &mut record.controller
            && controller.liveness == ControllerLiveness::Live
            && controller.session == self.session
        {
            controller.agent_name = session_record.agent_name;
            controller.client_info = session_record.client_info;
            controller.last_activity_at = now;
            return Ok(ControllerTransitionResult {
                controller: controller.clone(),
                adopted_from: None,
            });
        }

        let prior = record.controller.clone();
        if let Some(controller) = &prior
            && controller.liveness == ControllerLiveness::Live
            && controller.session != self.session
            && self.takeover == ControllerTakeover::Refuse
        {
            return Err(FleetErr::ControllerCollision {
                holder: controller.session.clone(),
            });
        }
        let adopted_from = prior.filter(|controller| controller.session != self.session);
        let controller = ControllerSnapshot {
            session: self.session,
            agent_name: session_record.agent_name,
            client_info: session_record.client_info,
            description: None,
            liveness: ControllerLiveness::Live,
            claimed_at: now,
            last_activity_at: now,
        };
        record.controller = Some(controller.clone());
        Ok(ControllerTransitionResult {
            controller,
            adopted_from,
        })
    }
}

impl<K: PartialEq, P: Process, C> State<K, P, C> {
    fn shared_conflict<'a>(
        &'a self,
        session: &SessionId,
        target: &K,
        requested: &'a [K],
    ) -> Option<(&'a K, &'a K, ReservationId, &'a SessionId)> {
        if requested.is_empty() {
            return None;
        }
        let pending = self
            .reservations
            .iter()
            .map(|(id, r)| (&r.target, *id, &r.owner, &r.shared));
        let retained = self.targets.iter().map(|(key, r)| {
            let holder = r.controller.as_ref().map_or(&r.owner, |c| &c.session);
            (key, r.reservation, holder, &r.shared)
        });
        pending
            .chain(retained)
            .filter(|(key, _, owner, _)| *key != target && *owner != session)
            .find_map(|(key, id, owner, held)| {
                requested
                    .iter()
                    .find(|claim| held.contains(claim))
                    .map(|claim| (claim, key, id, owner))
            })
    }
}

impl<K, P: Process, C> State<K, P, C> {
    fn allocate_id(&mut self, counter: &'static str) -> Result<NonZeroU64, FleetErr> {
        let id = NonZeroU64::new(self.next_id).ok_or(FleetErr::CounterExhausted { counter })?;
        self.next_id = self
            .next_id
            .checked_add(1)
            .ok_or(FleetErr::CounterExhausted { counter })?;
        Ok(id)
    }

    fn require_live_session(&self, session: &SessionId) -> Result<&SessionRecord, FleetErr> {
        let record = self
            .sessions
            .get(session)
            .ok_or_else(|| FleetErr::SessionUnknown {
                session: session.clone(),
            })?;
        if record.liveness == SessionLiveness::Closed {
            return Err(FleetErr::SessionClosed {
                session: session.clone(),
            });
        }
        Ok(record)
    }

    fn live_session_mut(&mut self, session: &SessionId) -> Result<&mut SessionRecord, FleetErr> {
        let record = self
            .sessions
            .get_mut(session)
            .ok_or_else(|| FleetErr::SessionUnknown {
                session: session.clone(),
            })?;
        if record.liveness == SessionLiveness::Closed {
            return Err(FleetErr::SessionClosed {
                session: session.clone(),
            });
        }
        Ok(record)
    }
}

impl SessionRecord {
    fn snapshot(&self) -> SessionSnapshot {
        SessionSnapshot {
            id: self.registration.id.clone(),
            agent_name: self.registration.agent_name.clone(),
            client_info: self.registration.client_info.clone(),
            client_pid: self.registration.client_pid,
            liveness: self.liveness,
            registered_at: self.registered_at,
            last_activity_at: self.last_activity_at,
        }
    }
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    clippy::panic,
    clippy::significant_drop_tightening,
    reason = "fleet tests fail fast while extracting fixture states and deliberately hold leases, permits, and queued futures across the transitions under test"
)]
mod tests {
    use std::{
        convert::Infallible,
        sync::atomic::{AtomicUsize, Ordering},
        time::Duration,
    };

    use super::*;
    use crate_forbidden_in_core_tests::FakeProcess;

    // A nested module alias keeps production core free of absolute crate paths;
    // the fake itself remains local and performs no host I/O.
    mod crate_forbidden_in_core_tests {
        use super::*;

        pub struct FakeProcess {
            launch_id: String,
            pid: ProcessId,
            stops: Arc<AtomicUsize>,
            exited: bool,
        }

        impl FakeProcess {
            pub fn new(launch_id: &str, stops: Arc<AtomicUsize>) -> Self {
                Self {
                    launch_id: launch_id.to_owned(),
                    pid: ProcessId::new(42).expect("non-zero fake PID"),
                    stops,
                    exited: false,
                }
            }

            pub fn exited(launch_id: &str) -> Self {
                let mut process = Self::new(launch_id, Arc::new(AtomicUsize::new(0)));
                process.exited = true;
                process
            }
        }

        impl Process for FakeProcess {
            type Identity = ProcessId;
            type Err = Infallible;
            type StopOutcome = ();

            fn launch_id(&self) -> &str {
                &self.launch_id
            }

            fn identity(&self) -> Self::Identity {
                self.pid
            }

            fn pid(&self) -> ProcessId {
                self.pid
            }

            fn try_wait(&mut self) -> Result<Option<ProcessExitStatus>, Self::Err> {
                Ok(self.exited.then_some(ProcessExitStatus { code: Some(0) }))
            }

            async fn stop_graceful(
                &mut self,
                _timeout: Duration,
            ) -> Result<Self::StopOutcome, Self::Err> {
                self.stops.fetch_add(1, Ordering::SeqCst);
                Ok(())
            }

            async fn stop_escalating(&mut self) -> Result<Self::StopOutcome, Self::Err> {
                self.stops.fetch_add(1, Ordering::SeqCst);
                Ok(())
            }

            async fn stop_force(&mut self) -> Result<Self::StopOutcome, Self::Err> {
                self.stops.fetch_add(1, Ordering::SeqCst);
                Ok(())
            }
        }
    }

    fn session() -> SessionId {
        SessionId::new("test-session").expect("valid session")
    }

    fn fleet() -> Fleet<String, FakeProcess, String> {
        let fleet = Fleet::new();
        let id = session();
        fleet
            .register_session(SessionRegistration {
                id,
                agent_name: None,
                client_info: None,
                client_pid: None,
            })
            .expect("register fake session");
        fleet
    }

    fn register(fleet: &Fleet<String, FakeProcess, String>, id: &str) -> SessionId {
        let id = SessionId::new(id).expect("valid session");
        fleet
            .register_session(SessionRegistration {
                id: id.clone(),
                agent_name: None,
                client_info: None,
                client_pid: None,
            })
            .expect("register fake session");
        id
    }

    #[tokio::test]
    async fn launch_id_comes_only_from_the_process_verdict() {
        let fleet = fleet();
        let reservation = fleet
            .reserve_launch(&session(), "target".to_owned(), ["claim".to_owned()])
            .expect("reserve target");
        let snapshot = fleet
            .register_process(
                &reservation.capability,
                FakeProcess::new("launcher-owned", Arc::new(AtomicUsize::new(0))),
            )
            .await
            .expect("retain verdict");

        assert_eq!(snapshot.launch_id, "launcher-owned");
        assert_eq!(snapshot.reservation, reservation.id);
        let controller = fleet
            .target(&"target".to_owned())
            .expect("retained target")
            .controller
            .expect("launch origin controls retained target");
        assert_eq!(controller.session, session());
        assert_eq!(controller.liveness, ControllerLiveness::Live);
    }

    #[tokio::test]
    async fn launch_origin_closed_during_boot_becomes_orphaned_controller() {
        let fleet = fleet();
        let reservation = fleet
            .reserve_launch(&session(), "target".to_owned(), ["claim".to_owned()])
            .expect("reserve target");
        fleet
            .close_session(&session())
            .expect("close launch origin during boot");

        fleet
            .register_process(
                &reservation.capability,
                FakeProcess::new("launcher-owned", Arc::new(AtomicUsize::new(0))),
            )
            .await
            .expect("server-held capability retains verdict");

        let controller = fleet
            .target(&"target".to_owned())
            .expect("retained target")
            .controller
            .expect("closed origin remains recorded as controller");
        assert_eq!(controller.session, session());
        assert_eq!(controller.liveness, ControllerLiveness::Orphaned);
    }

    #[test]
    fn status_projection_cannot_mint_capability_for_supervisor_quarantine() {
        let fleet = fleet();
        let reservation = fleet
            .reserve_launch(&session(), "target".to_owned(), ["claim".to_owned()])
            .expect("reserve target");
        let observed = fleet
            .reservations()
            .into_iter()
            .find(|pending| pending.id == reservation.id)
            .expect("observe reservation");

        let quarantined = fleet
            .quarantine_reservation_by_id(observed.id, "launch supervisor panicked")
            .expect("conservative supervisor quarantine");
        assert_eq!(quarantined.id, reservation.id);
        assert_eq!(
            quarantined.quarantine.expect("quarantine diagnosis").reason,
            "launch supervisor panicked"
        );
    }

    #[test]
    fn a_shared_claim_refuses_another_session() {
        let fleet = fleet();
        let other = register(&fleet, "other");
        let shared = vec!["same-claim".to_owned()];
        fleet
            .reserve_launch_sharing(&session(), "one".to_owned(), [], shared.clone())
            .expect("reserve first target");
        fleet
            .reserve_launch_sharing(&session(), "two".to_owned(), [], shared.clone())
            .expect("the same session can share the claim");
        let error = fleet
            .reserve_launch_sharing(&other, "three".to_owned(), [], shared)
            .expect_err("reject colliding claim");

        assert!(matches!(
            error,
            ReserveLaunchErr::SharedClaim { holder, .. } if holder == session()
        ));
    }

    #[test]
    fn capability_can_settle_after_owner_disconnect_and_release_all_claims() {
        let fleet = fleet();
        let other = register(&fleet, "other-session");
        let reservation = fleet
            .reserve_launch(&session(), "target".to_owned(), ["claim".to_owned()])
            .expect("reserve target and claim");
        let verdict = NoProcessVerdict::new("launcher failed before spawn")
            .expect("valid definitive verdict");

        fleet.close_session(&session()).expect("disconnect owner");
        let settled = fleet
            .settle_failed_reservation(&reservation.capability, verdict.clone())
            .expect("server-held capability settles after disconnect");
        assert_eq!(settled.target, "target");
        let error = fleet
            .settle_failed_reservation(&reservation.capability, verdict)
            .expect_err("settled capability is stale");
        assert!(matches!(error, FleetErr::ReservationUnknown { .. }));
        fleet
            .reserve_launch(&other, "target".to_owned(), ["claim".to_owned()])
            .expect("released target and claim can be reserved again");
    }

    #[tokio::test]
    async fn boot_stop_is_deferred_and_runs_as_soon_as_the_process_arrives() {
        let fleet = fleet();
        let reservation = fleet
            .reserve_launch(&session(), "target".to_owned(), ["claim".to_owned()])
            .expect("reserve target");
        let deferred = fleet
            .request_stop(&session(), &"target".to_owned(), StopIntent::Force)
            .await
            .expect("record stop intent");
        assert_eq!(
            deferred,
            StopRequestOutcome::Deferred {
                reservation: reservation.id
            }
        );

        let stops = Arc::new(AtomicUsize::new(0));
        fleet
            .register_process(
                &reservation.capability,
                FakeProcess::new("launcher-owned", Arc::clone(&stops)),
            )
            .await
            .expect("retain verdict and stop");
        assert_eq!(stops.load(Ordering::SeqCst), 1);
    }

    #[tokio::test]
    async fn stop_requested_target_refuses_new_operation_authority() {
        let fleet = retained_fleet(FleetLimits::default()).await;
        let target = "target".to_owned();
        fleet
            .request_stop(&session(), &target, StopIntent::Force)
            .await
            .expect("request stop");

        assert!(matches!(
            fleet.admit(&target, read_call("late-operation")),
            Err(FleetErr::ProcessUnavailable)
        ));
    }

    #[tokio::test]
    async fn retained_stop_waits_for_the_active_execution_lease() {
        let (fleet, stops) = retained_fleet_with_stops(FleetLimits::default()).await;
        let target = "target".to_owned();
        let lease = match fleet
            .admit(&target, read_call("active-operation"))
            .expect("admit active operation")
            .acquire()
            .await
            .expect("acquire active operation")
        {
            ExecutionAccess::Acquired(lease) => lease,
            ExecutionAccess::Cached(_) => panic!("ordinary read must not use cache"),
        };

        let owner = session();
        let mut stop = Box::pin(fleet.request_stop(&owner, &target, StopIntent::Force));
        tokio::select! {
            biased;
            outcome = &mut stop => panic!("stop bypassed the active execution lease: {outcome:?}"),
            () = tokio::task::yield_now() => {}
        }
        assert_eq!(stops.load(Ordering::SeqCst), 0);
        assert_eq!(
            fleet
                .target(&target)
                .expect("retained target")
                .process
                .phase,
            TargetPhase::Running
        );

        let _ = lease.record_success().expect("finish active operation");
        assert_eq!(
            stop.await.expect("stop after lease release"),
            StopRequestOutcome::Stopped(())
        );
        assert_eq!(stops.load(Ordering::SeqCst), 1);
    }

    #[tokio::test]
    async fn queued_stop_cannot_retarget_a_replacement_incarnation() {
        let fleet = fleet();
        let target = "target".to_owned();
        let first = fleet
            .reserve_launch(&session(), target.clone(), ["claim".to_owned()])
            .expect("reserve first incarnation");
        fleet
            .register_process(&first.capability, FakeProcess::exited("first-launch"))
            .await
            .expect("retain first incarnation");
        let lease = match fleet
            .admit(&target, read_call("active-operation"))
            .expect("admit active operation")
            .acquire()
            .await
            .expect("acquire active operation")
        {
            ExecutionAccess::Acquired(lease) => lease,
            ExecutionAccess::Cached(_) => panic!("ordinary read must not use cache"),
        };

        let owner = session();
        let mut stale_stop = Box::pin(fleet.request_stop(&owner, &target, StopIntent::Force));
        tokio::select! {
            biased;
            outcome = &mut stale_stop => panic!("stop bypassed the active execution lease: {outcome:?}"),
            () = tokio::task::yield_now() => {}
        }

        assert!(matches!(
            fleet
                .observe_exit(&target)
                .await
                .expect("observe first exit"),
            ExitObservation::Exited(_)
        ));
        let _ = lease.record_success().expect("finish active operation");
        fleet
            .observe_exit(&target)
            .await
            .expect("release first incarnation");

        let replacement_stops = Arc::new(AtomicUsize::new(0));
        let second = fleet
            .reserve_launch(&session(), target.clone(), ["claim".to_owned()])
            .expect("reserve replacement incarnation");
        fleet
            .register_process(
                &second.capability,
                FakeProcess::new("second-launch", Arc::clone(&replacement_stops)),
            )
            .await
            .expect("retain replacement incarnation");

        assert!(matches!(
            stale_stop.await,
            Err(ProcessOpErr::Fleet(FleetErr::ProcessUnavailable))
        ));
        let replacement = fleet.target(&target).expect("replacement remains retained");
        assert_eq!(replacement.process.reservation, second.id);
        assert_eq!(replacement.process.phase, TargetPhase::Running);
        assert_eq!(replacement_stops.load(Ordering::SeqCst), 0);
    }

    #[tokio::test]
    async fn orphaned_controller_cannot_be_reclaimed_during_an_active_execution() {
        let fleet = retained_fleet(FleetLimits::default()).await;
        let target = "target".to_owned();
        let successor = register(&fleet, "successor-session");
        let lease = match fleet
            .admit(&target, read_call("active-operation"))
            .expect("admit active operation")
            .acquire()
            .await
            .expect("acquire active operation")
        {
            ExecutionAccess::Acquired(lease) => lease,
            ExecutionAccess::Cached(_) => panic!("ordinary read must not use cache"),
        };
        fleet.close_session(&session()).expect("orphan controller");

        let active = match fleet.claim_controller(&successor, &target, None) {
            Err(FleetErr::Busy { active }) => active,
            other => panic!("expected active-call refusal, got {other:?}"),
        };
        assert_eq!(active.operation, "active-operation");
        assert_eq!(active.caller, session());
        let rejected = fleet
            .target(&target)
            .expect("retained target after refusal");
        let controller = rejected
            .controller
            .expect("orphaned controller is preserved");
        assert_eq!(controller.session, session());
        assert_eq!(controller.liveness, ControllerLiveness::Orphaned);

        let _ = lease.record_success().expect("finish active operation");
        let controller = fleet
            .claim_controller(&successor, &target, None)
            .expect("claim orphaned controller after lease release");
        assert_eq!(controller.session, successor);
    }

    #[tokio::test]
    async fn stale_registration_returns_the_unretained_process() {
        let fleet = fleet();
        let reservation = fleet
            .reserve_launch(&session(), "target".to_owned(), ["claim".to_owned()])
            .expect("reserve target");
        fleet
            .settle_failed_reservation(
                &reservation.capability,
                NoProcessVerdict::new("clean pre-spawn failure").expect("valid verdict"),
            )
            .expect("settle reservation");
        let stops = Arc::new(AtomicUsize::new(0));
        let error = fleet
            .register_process(
                &reservation.capability,
                FakeProcess::new("still-owned", Arc::clone(&stops)),
            )
            .await
            .expect_err("reject stale reservation");
        let rejected = match error {
            RegisterProcessErr::Rejected(rejected) => rejected,
            RegisterProcessErr::Retained(source) => match source {},
        };
        let (source, process) = rejected.into_parts();
        assert!(matches!(source, FleetErr::ReservationUnknown { .. }));
        assert_eq!(process.launch_id(), "still-owned");
        assert_eq!(stops.load(Ordering::SeqCst), 0);
    }

    #[tokio::test]
    async fn observed_exit_defers_removal_for_active_call_and_refuses_new_authority() {
        let fleet = fleet();
        let target = "target".to_owned();
        let reservation = fleet
            .reserve_launch(&session(), target.clone(), ["claim".to_owned()])
            .expect("reserve target");
        fleet
            .register_process(
                &reservation.capability,
                FakeProcess::exited("launcher-owned"),
            )
            .await
            .expect("retain verdict");
        let call = read_call("status");
        let active = fleet
            .begin_call(&target, reservation.id, &call)
            .expect("begin active call");

        assert!(matches!(
            fleet.observe_exit(&target).await.expect("observe exit"),
            ExitObservation::Exited(_)
        ));
        assert_eq!(
            fleet
                .target(&target)
                .expect("retained during active call")
                .process
                .phase,
            TargetPhase::Exited
        );
        assert!(matches!(
            fleet.process(&target).await,
            Err(FleetErr::ProcessUnavailable)
        ));
        let stop = fleet
            .request_stop(&session(), &target, StopIntent::Force)
            .await;
        assert!(matches!(
            stop,
            Err(ProcessOpErr::Fleet(FleetErr::ProcessUnavailable))
        ));
        fleet
            .finish_call(&target, active.id, CallOutcome::Success, EpochBumps::NONE)
            .expect("finish active call");
        fleet.observe_exit(&target).await.expect("finalize exit");
        assert!(fleet.target(&target).is_none());
    }

    #[tokio::test]
    async fn stale_incarnation_cannot_begin_a_call_against_a_reregistered_target() {
        let fleet = fleet();
        let target = "target".to_owned();
        let first = fleet
            .reserve_launch(&session(), target.clone(), ["claim".to_owned()])
            .expect("reserve first incarnation");
        fleet
            .register_process(&first.capability, FakeProcess::exited("first-launch"))
            .await
            .expect("retain first incarnation");
        fleet
            .observe_exit(&target)
            .await
            .expect("reap exited first incarnation");

        let second = fleet
            .reserve_launch(&session(), target.clone(), ["claim".to_owned()])
            .expect("reserve replacement incarnation");
        fleet
            .register_process(
                &second.capability,
                FakeProcess::new("second-launch", Arc::new(AtomicUsize::new(0))),
            )
            .await
            .expect("retain replacement incarnation");

        assert!(matches!(
            fleet.begin_call(&target, first.id, &read_call("stale")),
            Err(FleetErr::ProcessUnavailable)
        ));
        let active = fleet
            .begin_call(&target, second.id, &read_call("current"))
            .expect("current incarnation admits");
        fleet
            .finish_call(&target, active.id, CallOutcome::Success, EpochBumps::NONE)
            .expect("finish current call");
    }

    #[tokio::test]
    async fn unknown_outcome_bumps_epochs_and_quarantines_until_reconciled() {
        let fleet = fleet();
        let target = "target".to_owned();
        let reservation = fleet
            .reserve_launch(&session(), target.clone(), ["claim".to_owned()])
            .expect("reserve target");
        fleet
            .register_process(
                &reservation.capability,
                FakeProcess::new("launcher-owned", Arc::new(AtomicUsize::new(0))),
            )
            .await
            .expect("retain verdict");
        fleet
            .claim_controller(&session(), &target, None)
            .expect("claim controller");

        let bumps = EpochBumps {
            instance: false,
            document: true,
            compile: false,
        };
        let rule = AdmissionRule::new(AccessClass::Write, [AdmissionModifier::Bumps(bumps)])
            .expect("valid write rule");
        let call = Call::new(
            "save",
            session(),
            Instant::now() + Duration::from_secs(1),
            rule,
        )
        .expect("valid save call")
        .with_observed_epochs(Epochs::default());
        let active = fleet
            .begin_call(&target, reservation.id, &call)
            .expect("admit save");
        let epochs = fleet
            .finish_call(
                &target,
                active.id,
                CallOutcome::Unknown {
                    diagnosis: "dispatch outcome cannot be proved".to_owned(),
                },
                bumps,
            )
            .expect("record unknown outcome");
        assert_eq!(epochs.document, 1);

        let rejected = Call::new(
            "status",
            session(),
            Instant::now() + Duration::from_secs(1),
            AdmissionRule::plain(AccessClass::Read),
        )
        .expect("valid status call");
        let error = fleet
            .begin_call(&target, reservation.id, &rejected)
            .expect_err("quarantine blocks later admission");
        assert!(matches!(error, FleetErr::Quarantined { .. }));
        assert!(
            fleet
                .clear_quarantine(&session(), &target)
                .expect("reconcile quarantine")
        );
        fleet
            .begin_call(&target, reservation.id, &rejected)
            .expect("admit after reconciliation");
    }

    async fn retained_fleet(limits: FleetLimits) -> Fleet<String, FakeProcess, String> {
        retained_fleet_with_stops(limits).await.0
    }

    async fn retained_fleet_with_stops(
        limits: FleetLimits,
    ) -> (Fleet<String, FakeProcess, String>, Arc<AtomicUsize>) {
        let fleet = Fleet::with_limits(limits);
        register(&fleet, "test-session");
        let reservation = fleet
            .reserve_launch(&session(), "target".to_owned(), ["claim".to_owned()])
            .expect("reserve target");
        let stops = Arc::new(AtomicUsize::new(0));
        fleet
            .register_process(
                &reservation.capability,
                FakeProcess::new("launcher-owned", Arc::clone(&stops)),
            )
            .await
            .expect("retain process");
        (fleet, stops)
    }

    fn read_call(operation: &str) -> Call {
        let deadline = Instant::now()
            .checked_add(Duration::from_secs(5))
            .expect("the five-second test deadline fits Instant");
        Call::new(
            operation,
            session(),
            deadline,
            AdmissionRule::plain(AccessClass::Read),
        )
        .expect("valid read call")
    }

    #[tokio::test]
    async fn bounded_queue_cancellation_releases_its_count() {
        let fleet = retained_fleet(FleetLimits {
            max_instance_queue: 1,
        })
        .await;
        let target = "target".to_owned();
        let first = match fleet
            .admit(&target, read_call("first"))
            .expect("admit first")
            .acquire()
            .await
            .expect("acquire first")
        {
            ExecutionAccess::Acquired(lease) => lease,
            ExecutionAccess::Cached(_) => panic!("ordinary read must not use cache"),
        };

        let second = fleet
            .admit(&target, read_call("second"))
            .expect("admit second");
        let waiting = tokio::spawn(async move { second.acquire().await });
        tokio::task::yield_now().await;
        assert_eq!(
            fleet
                .lock_state()
                .targets
                .get(&target)
                .expect("retained target")
                .queued_calls,
            1
        );
        let third = fleet
            .admit(&target, read_call("third"))
            .expect("admit third")
            .acquire()
            .await;
        assert!(matches!(third, Err(FleetErr::QueueFull { limit: 1 })));

        waiting.abort();
        let _ = waiting.await;
        tokio::task::yield_now().await;
        assert_eq!(
            fleet
                .lock_state()
                .targets
                .get(&target)
                .expect("retained target")
                .queued_calls,
            0
        );
        drop(first);
    }

    #[tokio::test]
    async fn queued_call_rechecks_immutable_observed_epochs_after_gate() {
        let fleet = retained_fleet(FleetLimits::default()).await;
        let target = "target".to_owned();
        fleet
            .claim_controller(&session(), &target, None)
            .expect("claim controller");
        let bumps = EpochBumps {
            instance: false,
            document: true,
            compile: false,
        };
        let rule = AdmissionRule::new(AccessClass::Write, [AdmissionModifier::Bumps(bumps)])
            .expect("valid write rule");
        let make_call = |name: &str| {
            Call::new(
                name,
                session(),
                Instant::now() + Duration::from_secs(5),
                rule.clone(),
            )
            .expect("valid write call")
        };
        let first = match fleet
            .admit(&target, make_call("first"))
            .expect("admit first")
            .acquire()
            .await
            .expect("acquire first")
        {
            ExecutionAccess::Acquired(lease) => lease,
            ExecutionAccess::Cached(_) => panic!("write cannot use cache"),
        };
        let second = fleet
            .admit(&target, make_call("second"))
            .expect("capture epochs before first completion");
        let success = first.record_success().expect("commit first write");
        assert_eq!(success.epochs.document, 1);
        let Err(error) = second.acquire().await else {
            panic!("post-gate epoch recheck must reject stale call")
        };
        assert!(matches!(error, FleetErr::StaleEpochs { .. }));
    }

    #[tokio::test]
    async fn epoch_overflow_settles_unknown_and_quarantines() {
        let fleet = retained_fleet(FleetLimits::default()).await;
        let target = "target".to_owned();
        fleet
            .claim_controller(&session(), &target, None)
            .expect("claim controller");
        fleet
            .lock_state()
            .targets
            .get_mut(&target)
            .expect("retained target")
            .epochs
            .document = u64::MAX;
        let bumps = EpochBumps {
            instance: false,
            document: true,
            compile: false,
        };
        let call = Call::new(
            "overflow",
            session(),
            Instant::now() + Duration::from_secs(1),
            AdmissionRule::new(AccessClass::Write, [AdmissionModifier::Bumps(bumps)])
                .expect("valid write rule"),
        )
        .expect("valid call")
        .with_observed_epochs(Epochs {
            instance: 0,
            document: u64::MAX,
            compile: 0,
        });
        let incarnation = fleet
            .target(&target)
            .expect("retained target")
            .process
            .reservation;
        let active = fleet
            .begin_call(&target, incarnation, &call)
            .expect("start call");
        assert!(matches!(
            fleet.finish_call(&target, active.id, CallOutcome::Success, bumps),
            Err(FleetErr::EpochOverflow)
        ));
        let snapshot = fleet.target(&target).expect("retained target");
        assert!(snapshot.active_call.is_none());
        assert_eq!(snapshot.epochs.document, u64::MAX);
        assert!(matches!(
            snapshot.last_failure,
            Some((CallFailureKind::Unknown, ref diagnosis))
                if diagnosis == "epoch counter overflow prevented durable outcome recording"
        ));
        assert_eq!(
            snapshot
                .quarantine
                .expect("overflow uncertainty must quarantine")
                .reason,
            "epoch counter overflow prevented durable outcome recording"
        );
    }

    #[tokio::test]
    async fn successful_slot_lease_outlives_reply_until_explicit_release() {
        let fleet = retained_fleet(FleetLimits::default()).await;
        let target = "target".to_owned();
        let slot = SlotName::new("document").expect("valid slot");
        let rule = AdmissionRule::new(
            AccessClass::Read,
            [AdmissionModifier::HoldsSlot(slot.clone())],
        )
        .expect("valid slot rule");
        let make_call = |name: &str| {
            Call::new(
                name,
                session(),
                Instant::now() + Duration::from_secs(1),
                rule.clone(),
            )
            .expect("valid slot call")
        };
        let lease = match fleet
            .admit(&target, make_call("first"))
            .expect("admit first")
            .acquire()
            .await
            .expect("acquire first")
        {
            ExecutionAccess::Acquired(lease) => lease,
            ExecutionAccess::Cached(_) => panic!("slot call cannot use cache"),
        };
        let success = lease.record_success().expect("record success");
        let held = success.held_slot.expect("slot survives reply");
        assert_eq!(held.name(), &slot);
        let blocked = fleet
            .admit(&target, make_call("blocked"))
            .expect("admit blocked")
            .acquire()
            .await;
        assert!(matches!(blocked, Err(FleetErr::SlotBusy { .. })));
        held.release();
        let released = fleet
            .admit(&target, make_call("released"))
            .expect("admit released")
            .acquire()
            .await;
        assert!(matches!(released, Ok(ExecutionAccess::Acquired(_))));
    }

    #[tokio::test]
    async fn quarantined_fast_lane_uses_cache_even_when_gate_is_free() {
        let fleet = retained_fleet(FleetLimits::default()).await;
        let target = "target".to_owned();
        fleet
            .lock_state()
            .targets
            .get_mut(&target)
            .expect("retained target")
            .quarantine = Some(QuarantineSnapshot {
            reason: "unknown outcome".to_owned(),
            since: SystemTime::now(),
        });
        let call = Call::new(
            "status",
            session(),
            Instant::now() + Duration::from_secs(1),
            AdmissionRule::new(AccessClass::Read, [AdmissionModifier::FastLane])
                .expect("valid fast lane"),
        )
        .expect("valid status call");
        assert!(matches!(
            fleet
                .admit(&target, call)
                .expect("admit fast lane")
                .acquire()
                .await
                .expect("cache status"),
            ExecutionAccess::Cached(_)
        ));
    }
}
