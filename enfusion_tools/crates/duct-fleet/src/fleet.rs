mod error;
mod execution;
mod model;

use std::{
    collections::{HashMap, hash_map::Entry},
    fmt::{self, Display, Formatter},
    hash::Hash,
    num::NonZeroU32,
    sync::{Arc, Mutex, MutexGuard, PoisonError},
    time::Instant,
};

use thiserror::Error;
use tokio::{
    sync::{OwnedSemaphorePermit, Semaphore},
    time::timeout_at,
};

pub use error::*;
pub use execution::*;
pub use model::*;

/// Calls that can wait for one target at a time.
const MAX_QUEUED_CALLS: usize = 16;

/// A launched process the fleet can retain.
pub trait Process {
    /// What snapshots give callers to work with the process, such as a
    /// connection to it or a handle that stops it. Read once, when the process
    /// is registered.
    type Identity: Clone;
    type Err;

    /// The host's own name for this launch.
    fn launch_id(&self) -> &str;
    fn identity(&self) -> Self::Identity;
    fn pid(&self) -> NonZeroU32;
    fn has_exited(&mut self) -> Result<bool, Self::Err>;
}

/// Tracks which session controls which process. Clones share one state.
pub struct Fleet<K, P: Process, C> {
    state: Arc<Mutex<State<K, P, C>>>,
}

/// Authority over one launch in progress. Registering its process or settling
/// the failed launch consumes it.
#[must_use = "a dropped reservation holds its claims forever"]
pub struct Reservation<K> {
    id: ReservationId,
    pub owner: SessionId,
    pub target: K,
}

/// Identifies one launch and the process it started.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Hash)]
pub struct ReservationId(u64);

/// Holds a target's gate while the caller proves the process is still usable.
/// Dropping it changes nothing.
#[must_use = "commit the transition or drop it without changing control"]
pub struct ControllerTransition<K, P: Process, C> {
    fleet: Fleet<K, P, C>,
    target: K,
    incarnation: ReservationId,
    session: SessionId,
    _permit: OwnedSemaphorePermit,
}

struct State<K, P: Process, C> {
    next_id: u64,
    sessions: HashMap<SessionId, SessionRecord>,
    reservations: HashMap<ReservationId, ReservationRecord<K, C>>,
    targets: HashMap<K, TargetRecord<K, P, C>>,
}

struct SessionRecord {
    client_info: Option<String>,
    closed: bool,
}

struct ReservationRecord<K, C> {
    snapshot: ReservationSnapshot<K>,
    held: Held<K, C>,
}

struct TargetRecord<K, P: Process, C> {
    snapshot: TargetSnapshot<K, P::Identity>,
    held: Held<K, C>,
    process: P,
    /// Taken by the active call or by a controller transition.
    gate: Arc<Semaphore>,
    queue: Arc<Semaphore>,
}

/// What a launch holds until it fails or its process exits.
struct Held<K, C> {
    /// No other target can hold these.
    claims: Vec<C>,
    /// Targets of the same session can share these.
    shared: Vec<K>,
}

impl<K, P: Process, C> Default for Fleet<K, P, C> {
    fn default() -> Self {
        Self {
            state: Arc::new(Mutex::new(State {
                next_id: 1,
                sessions: HashMap::new(),
                reservations: HashMap::new(),
                targets: HashMap::new(),
            })),
        }
    }
}

impl<K, P: Process, C> Clone for Fleet<K, P, C> {
    fn clone(&self) -> Self {
        Self {
            state: Arc::clone(&self.state),
        }
    }
}

impl<K, P: Process, C> Fleet<K, P, C> {
    fn lock_state(&self) -> MutexGuard<'_, State<K, P, C>> {
        self.state.lock().unwrap_or_else(PoisonError::into_inner)
    }
}

impl<K: Eq + Hash + Clone, P: Process, C: PartialEq> Fleet<K, P, C> {
    pub fn register_session(&self, registration: SessionRegistration) -> Result<(), FleetErr> {
        match self.lock_state().sessions.entry(registration.id) {
            Entry::Occupied(existing) => Err(FleetErr::SessionExists {
                session: existing.key().clone(),
            }),
            Entry::Vacant(vacant) => {
                vacant.insert(SessionRecord {
                    client_info: registration.client_info,
                    closed: false,
                });
                Ok(())
            }
        }
    }

    /// Replace a live session's client description, including the copy each
    /// of its controllers holds.
    pub fn describe_session(&self, session: &SessionId, client_info: &str) -> Result<(), FleetErr> {
        let mut state = self.lock_state();
        state.live_session(session)?.client_info = Some(client_info.to_owned());
        for controller in state.controllers_of(session) {
            controller.client_info = Some(client_info.to_owned());
        }
        Ok(())
    }

    /// End a session. Its launches continue and its targets become orphaned.
    pub fn close_session(&self, session: &SessionId) -> Result<(), FleetErr> {
        let mut state = self.lock_state();
        state.live_session(session)?.closed = true;
        for controller in state.controllers_of(session) {
            controller.liveness = ControllerLiveness::Orphaned;
        }
        Ok(())
    }

    #[must_use]
    pub fn live_sessions(&self) -> Vec<SessionRegistration> {
        self.lock_state()
            .sessions
            .iter()
            .filter(|(_, session)| !session.closed)
            .map(|(id, session)| SessionRegistration {
                id: id.clone(),
                client_info: session.client_info.clone(),
            })
            .collect()
    }

    /// Reserve a target, its claims and its shared keys in one decision. No
    /// other target can hold the same claims. Only targets of the same session
    /// can hold the same shared keys.
    pub fn reserve_launch(
        &self,
        session: &SessionId,
        target: K,
        claims: Vec<C>,
        shared: Vec<K>,
    ) -> Result<Reservation<K>, ReserveLaunchErr<K>> {
        let mut state = self.lock_state();
        state.live_session(session)?;
        if state.holdings().any(|(held, ..)| *held == target) {
            return Err(FleetErr::ReservationConflict.into());
        }
        let conflict = state
            .holdings()
            .filter(|(_, holder, _)| *holder != session)
            .find_map(|(target, holder, held)| {
                let claim = shared.iter().find(|key| held.shared.contains(key))?;
                Some((claim.clone(), target.clone(), holder.clone()))
            });
        if let Some((claim, target, holder)) = conflict {
            let client_info = state.sessions[&holder].client_info.clone();
            return Err(ReserveLaunchErr::SharedClaim {
                claim,
                target,
                holder,
                client_info,
            });
        }
        if state
            .holdings()
            .any(|(_, _, held)| held.claims.iter().any(|claim| claims.contains(claim)))
        {
            return Err(FleetErr::ReservationConflict.into());
        }
        let id = ReservationId(state.next_id);
        state.next_id = id.0.checked_add(1).expect("reservation IDs exhausted");
        state.reservations.insert(
            id,
            ReservationRecord {
                snapshot: ReservationSnapshot {
                    id,
                    owner: session.clone(),
                    target: target.clone(),
                    quarantine: None,
                },
                held: Held { claims, shared },
            },
        );
        Ok(Reservation {
            id,
            owner: session.clone(),
            target,
        })
    }

    /// Release a launch that left no process running.
    #[expect(
        clippy::needless_pass_by_value,
        reason = "settling ends the reservation"
    )]
    pub fn settle_failed_reservation(&self, reservation: Reservation<K>) -> ReservationId {
        self.lock_state().take_reservation(&reservation);
        reservation.id
    }

    /// Record why a launch's outcome is unknown. Its claims stay held.
    pub fn quarantine_reservation(&self, reservation: &Reservation<K>, reason: String) {
        self.lock_state()
            .reservations
            .get_mut(&reservation.id)
            .expect("a held reservation stays registered")
            .snapshot
            .quarantine = Some(reason);
    }

    /// Retain a launched process. The session that owns the launch by now
    /// becomes its controller, orphaned if that session has closed.
    #[expect(
        clippy::needless_pass_by_value,
        reason = "registering ends the reservation"
    )]
    pub fn register_process(&self, reservation: Reservation<K>, process: P) {
        let mut state = self.lock_state();
        let ReservationRecord { snapshot, held } = state.take_reservation(&reservation);
        let owner = &state.sessions[&snapshot.owner];
        let controller = ControllerSnapshot {
            client_info: owner.client_info.clone(),
            liveness: if owner.closed {
                ControllerLiveness::Orphaned
            } else {
                ControllerLiveness::Live
            },
            session: snapshot.owner,
        };
        let record = TargetRecord {
            snapshot: TargetSnapshot {
                key: snapshot.target.clone(),
                process: RetainedProcessSnapshot {
                    launch_id: process.launch_id().to_owned(),
                    identity: process.identity(),
                    pid: process.pid(),
                    reservation: snapshot.id,
                },
                controller,
                active_call: false,
            },
            held,
            process,
            gate: Arc::new(Semaphore::new(1)),
            queue: Arc::new(Semaphore::new(MAX_QUEUED_CALLS)),
        };
        state.targets.insert(snapshot.target, record);
    }

    #[must_use]
    pub fn target(&self, key: &K) -> Option<TargetSnapshot<K, P::Identity>> {
        let state = self.lock_state();
        state.targets.get(key).map(|record| record.snapshot.clone())
    }

    #[must_use]
    pub fn targets(&self) -> Vec<TargetSnapshot<K, P::Identity>> {
        let state = self.lock_state();
        state
            .targets
            .values()
            .map(|record| record.snapshot.clone())
            .collect()
    }

    #[must_use]
    pub fn reservations(&self) -> Vec<ReservationSnapshot<K>> {
        let state = self.lock_state();
        state
            .reservations
            .values()
            .map(|record| record.snapshot.clone())
            .collect()
    }

    /// Release and return a target whose process has exited. An active call
    /// keeps its target, so check again when the call ends.
    pub fn observe_exit(
        &self,
        target: &K,
    ) -> Result<Option<TargetSnapshot<K, P::Identity>>, P::Err> {
        let mut state = self.lock_state();
        let Some(record) = state.targets.get_mut(target) else {
            return Ok(None);
        };
        if record.snapshot.active_call || !record.process.has_exited()? {
            return Ok(None);
        }
        let record = state.targets.remove(target);
        drop(state);
        Ok(record.map(|record| record.snapshot))
    }

    /// Wait for a target's active call before a session takes the target over.
    pub async fn prepare_controller_transition(
        &self,
        session: &SessionId,
        target: &K,
        deadline: Instant,
    ) -> Result<ControllerTransition<K, P, C>, FleetErr> {
        let (incarnation, gate) = {
            let state = self.lock_state();
            let record = state
                .targets
                .get(target)
                .ok_or(FleetErr::ProcessUnavailable)?;
            (
                record.snapshot.process.reservation,
                Arc::clone(&record.gate),
            )
        };
        let permit = timeout_at(deadline.into(), gate.acquire_owned())
            .await
            .map_err(|_| FleetErr::Deadline)?
            .expect("nothing closes a target's gate");
        Ok(ControllerTransition {
            fleet: self.clone(),
            target: target.clone(),
            incarnation,
            session: session.clone(),
            _permit: permit,
        })
    }
}

impl<K: Eq + Hash + Clone, P: Process, C> ControllerTransition<K, P, C> {
    /// Adopt all of a departed session's targets and pending launches in one registry write.
    /// A busy sibling leaves every controller in place. The caller can retry when its call ends.
    pub fn commit_orphaned_session(self, departed: &SessionId) -> Result<Vec<K>, FleetErr> {
        let mut state = self.fleet.lock_state();
        let client_info = state.live_session(&self.session)?.client_info.clone();
        let belongs = |controller: &ControllerSnapshot| {
            controller.session == *departed && controller.liveness == ControllerLiveness::Orphaned
        };
        let selected = state
            .targets
            .get(&self.target)
            .filter(|record| record.snapshot.process.reservation == self.incarnation)
            .ok_or(FleetErr::ProcessUnavailable)?;
        if !belongs(&selected.snapshot.controller) {
            return Err(FleetErr::ControllerRequired);
        }
        if state
            .targets
            .values()
            .any(|record| record.snapshot.active_call && belongs(&record.snapshot.controller))
        {
            return Err(FleetErr::Busy);
        }
        let controller = ControllerSnapshot {
            session: self.session,
            client_info,
            liveness: ControllerLiveness::Live,
        };
        let mut others = Vec::new();
        for (key, record) in &mut state.targets {
            if belongs(&record.snapshot.controller) {
                record.snapshot.controller = controller.clone();
                if *key != self.target {
                    others.push(key.clone());
                }
            }
        }
        for pending in state.reservations.values_mut() {
            if pending.snapshot.owner == *departed {
                pending.snapshot.owner = controller.session.clone();
                others.push(pending.snapshot.target.clone());
            }
        }
        drop(state);
        Ok(others)
    }
}

impl<K: Eq + Hash, P: Process, C> State<K, P, C> {
    fn live_session(&mut self, session: &SessionId) -> Result<&mut SessionRecord, FleetErr> {
        self.sessions
            .get_mut(session)
            .filter(|record| !record.closed)
            .ok_or_else(|| FleetErr::SessionClosed {
                session: session.clone(),
            })
    }

    fn controllers_of(
        &mut self,
        session: &SessionId,
    ) -> impl Iterator<Item = &mut ControllerSnapshot> {
        self.targets
            .values_mut()
            .map(|record| &mut record.snapshot.controller)
            .filter(move |controller| controller.session == *session)
    }

    /// Every target that is launching or running, who holds it and what it holds.
    fn holdings(&self) -> impl Iterator<Item = (&K, &SessionId, &Held<K, C>)> {
        let launching = self
            .reservations
            .values()
            .map(|r| (&r.snapshot.target, &r.snapshot.owner, &r.held));
        let running = self
            .targets
            .values()
            .map(|t| (&t.snapshot.key, &t.snapshot.controller.session, &t.held));
        launching.chain(running)
    }

    fn take_reservation(&mut self, reservation: &Reservation<K>) -> ReservationRecord<K, C> {
        self.reservations
            .remove(&reservation.id)
            .expect("a held reservation stays registered")
    }

    /// The target, if `call` can use it now.
    fn admissible(
        &mut self,
        target: &K,
        call: &Call,
    ) -> Result<&mut TargetRecord<K, P, C>, FleetErr> {
        if call.deadline <= Instant::now() {
            return Err(FleetErr::Deadline);
        }
        let through_orphan = call.access == AccessClass::Write
            && call.caller_liveness == ControllerLiveness::Orphaned;
        if !through_orphan {
            self.live_session(&call.caller)?;
        }
        let record = self
            .targets
            .get_mut(target)
            .filter(|record| record.snapshot.process.reservation == call.incarnation)
            .ok_or(FleetErr::ProcessUnavailable)?;
        let controller = &record.snapshot.controller;
        let controls =
            controller.session == call.caller && controller.liveness == call.caller_liveness;
        if call.access == AccessClass::Write && !controls {
            return Err(FleetErr::ControllerRequired);
        }
        Ok(record)
    }
}

#[cfg(test)]
#[expect(
    clippy::arithmetic_side_effects,
    reason = "test deadlines are seconds away"
)]
mod tests {
    use std::{convert::Infallible, time::Duration};

    use super::*;

    const TARGET: &str = "target";
    const PORT: u16 = 2001;

    type TestFleet = Fleet<&'static str, FakeProcess, u16>;

    struct FakeProcess {
        exited: bool,
    }

    impl Process for FakeProcess {
        type Identity = ();
        type Err = Infallible;

        fn launch_id(&self) -> &'static str {
            "launch"
        }
        fn identity(&self) {}
        fn pid(&self) -> NonZeroU32 {
            NonZeroU32::MIN
        }
        fn has_exited(&mut self) -> Result<bool, Infallible> {
            Ok(self.exited)
        }
    }

    fn session(fleet: &TestFleet, name: &str) -> SessionId {
        let id = SessionId::new(name).expect("valid session ID");
        fleet
            .register_session(SessionRegistration {
                id: id.clone(),
                client_info: Some(format!("{name} client")),
            })
            .expect("register session");
        id
    }

    fn reserve(fleet: &TestFleet, owner: &SessionId) -> Reservation<&'static str> {
        fleet
            .reserve_launch(owner, TARGET, vec![PORT], vec![])
            .expect("reserve target")
    }

    fn call(fleet: &TestFleet, caller: &SessionId, access: AccessClass) -> Call {
        Call {
            incarnation: fleet
                .target(&TARGET)
                .expect("running target")
                .process
                .reservation,
            caller: caller.clone(),
            caller_liveness: ControllerLiveness::Live,
            access,
            deadline: Instant::now() + Duration::from_secs(5),
        }
    }

    async fn lease(
        fleet: &TestFleet,
        call: Call,
    ) -> Result<ExecutionLease<&'static str, FakeProcess, u16>, FleetErr> {
        fleet.admit(&TARGET, call)?.acquire().await
    }

    #[test]
    fn a_launch_holds_its_target_and_claims_until_it_is_settled_or_exits() {
        let fleet = TestFleet::default();
        let owner = session(&fleet, "owner");
        let refused = |target, port| {
            matches!(
                fleet.reserve_launch(&owner, target, vec![port], vec![]),
                Err(ReserveLaunchErr::Fleet(FleetErr::ReservationConflict))
            )
        };

        let failed = reserve(&fleet, &owner);
        assert!(refused(TARGET, 2002) && refused("other", PORT));
        fleet.settle_failed_reservation(failed);

        let uncertain = reserve(&fleet, &owner);
        fleet.quarantine_reservation(&uncertain, "launch worker panicked".into());
        assert!(refused(TARGET, 2002) && refused("other", PORT));
        fleet.settle_failed_reservation(uncertain);

        let launched = reserve(&fleet, &owner);
        fleet.register_process(launched, FakeProcess { exited: true });
        assert!(refused(TARGET, 2002) && refused("other", PORT));
        assert!(fleet.observe_exit(&TARGET).expect("observe").is_some());

        let _released = reserve(&fleet, &owner);
    }

    #[test]
    fn a_launch_outlives_the_session_that_started_it() {
        let fleet = TestFleet::default();
        let owner = session(&fleet, "owner");
        let reservation = reserve(&fleet, &owner);
        fleet.close_session(&owner).expect("close owner");

        fleet.register_process(reservation, FakeProcess { exited: false });

        let controller = fleet.target(&TARGET).expect("running target").controller;
        assert_eq!(controller.session, owner);
        assert_eq!(controller.liveness, ControllerLiveness::Orphaned);
    }

    #[test]
    fn a_shared_claim_refuses_another_session() {
        let fleet = TestFleet::default();
        let owner = session(&fleet, "owner");
        let other = session(&fleet, "other");
        let share = |session, target, port| {
            fleet.reserve_launch(session, target, vec![port], vec!["folder"])
        };
        let _first = share(&owner, "one", 1).expect("reserve first target");
        let _second = share(&owner, "two", 2).expect("the same session can share");

        assert!(matches!(
            share(&other, "three", 3),
            Err(ReserveLaunchErr::SharedClaim { claim: "folder", holder, client_info, .. })
                if holder == owner && client_info.as_deref() == Some("owner client")
        ));
    }

    #[tokio::test]
    async fn only_the_controller_writes() {
        let fleet = TestFleet::default();
        let owner = session(&fleet, "owner");
        let other = session(&fleet, "other");
        fleet.register_process(reserve(&fleet, &owner), FakeProcess { exited: false });

        let write = call(&fleet, &owner, AccessClass::Write);
        drop(lease(&fleet, write.clone()).await.expect("owner writes"));
        let read = call(&fleet, &other, AccessClass::Read);
        drop(lease(&fleet, read).await.expect("another session reads"));
        assert!(matches!(
            lease(&fleet, call(&fleet, &other, AccessClass::Write)).await,
            Err(FleetErr::ControllerRequired)
        ));

        fleet.close_session(&owner).expect("close owner");
        assert!(matches!(
            lease(&fleet, write.clone()).await,
            Err(FleetErr::SessionClosed { .. })
        ));
        let mut orphaned = Call {
            caller_liveness: ControllerLiveness::Orphaned,
            ..write
        };
        drop(
            lease(&fleet, orphaned.clone())
                .await
                .expect("a closed session writes through the controller it left"),
        );
        orphaned.access = AccessClass::Read;
        assert!(matches!(
            lease(&fleet, orphaned).await,
            Err(FleetErr::SessionClosed { .. })
        ));
    }

    #[tokio::test]
    async fn an_active_call_keeps_its_target_and_a_stale_call_never_runs_on_a_replacement() {
        let fleet = TestFleet::default();
        let owner = session(&fleet, "owner");
        fleet.register_process(reserve(&fleet, &owner), FakeProcess { exited: true });
        let stale = call(&fleet, &owner, AccessClass::Read);
        let waiting = fleet.admit(&TARGET, stale.clone()).expect("admit call");

        let active = lease(&fleet, stale.clone()).await.expect("run call");
        assert!(fleet.observe_exit(&TARGET).expect("observe").is_none());
        drop(active);
        assert!(fleet.observe_exit(&TARGET).expect("observe").is_some());

        fleet.register_process(reserve(&fleet, &owner), FakeProcess { exited: false });
        assert!(matches!(
            waiting.acquire().await,
            Err(FleetErr::ProcessUnavailable)
        ));
        assert!(matches!(
            lease(&fleet, stale).await,
            Err(FleetErr::ProcessUnavailable)
        ));
        assert!(!fleet.target(&TARGET).expect("replacement").active_call);
    }

    #[tokio::test]
    async fn waiting_calls_are_bounded_and_a_cancelled_wait_frees_its_place() {
        let fleet = TestFleet::default();
        let owner = session(&fleet, "owner");
        fleet.register_process(reserve(&fleet, &owner), FakeProcess { exited: false });
        let read = call(&fleet, &owner, AccessClass::Read);
        let active = lease(&fleet, read.clone()).await.expect("run call");

        let wait = || {
            let admitted = fleet.admit(&TARGET, read.clone()).expect("admit call");
            tokio::spawn(async move { admitted.acquire().await.map(drop) })
        };
        let waiting: Vec<_> = (0..MAX_QUEUED_CALLS).map(|_| wait()).collect();
        tokio::task::yield_now().await;
        assert!(matches!(
            lease(&fleet, read.clone()).await,
            Err(FleetErr::QueueFull)
        ));

        waiting[0].abort();
        tokio::task::yield_now().await;
        let replacement = wait();
        tokio::task::yield_now().await;
        drop(active);
        for call in waiting.into_iter().skip(1).chain([replacement]) {
            call.await.expect("waiting task").expect("run waiting call");
        }
        assert!(!fleet.target(&TARGET).expect("target").active_call);
    }

    #[tokio::test]
    async fn a_successor_adopts_everything_once_every_call_ends() {
        let fleet = TestFleet::default();
        let departed = session(&fleet, "departed");
        let successor = session(&fleet, "successor");
        fleet.register_process(reserve(&fleet, &departed), FakeProcess { exited: false });
        let sibling = fleet
            .reserve_launch(&departed, "sibling", vec![2002], vec![])
            .expect("reserve sibling");
        fleet.register_process(sibling, FakeProcess { exited: false });
        let launching = fleet
            .reserve_launch(&departed, "launching", vec![2003], vec![])
            .expect("reserve launch");
        let adopt = async || {
            let deadline = Instant::now() + Duration::from_secs(5);
            fleet
                .prepare_controller_transition(&successor, &"sibling", deadline)
                .await?
                .commit_orphaned_session(&departed)
        };

        assert!(matches!(adopt().await, Err(FleetErr::ControllerRequired)));

        let active = lease(&fleet, call(&fleet, &departed, AccessClass::Read)).await;
        fleet.close_session(&departed).expect("close session");
        assert!(matches!(adopt().await, Err(FleetErr::Busy)));
        assert!(
            fleet
                .targets()
                .iter()
                .all(|t| t.controller.session == departed)
        );

        drop(active);
        let mut others = adopt().await.expect("adopt after the call");
        others.sort_unstable();
        assert_eq!(others, ["launching", TARGET]);
        fleet.register_process(launching, FakeProcess { exited: false });
        assert!(fleet.targets().iter().all(|t| {
            t.controller.session == successor && t.controller.liveness == ControllerLiveness::Live
        }));
    }
}
