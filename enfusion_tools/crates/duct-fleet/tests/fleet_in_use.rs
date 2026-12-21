//! The crate driven exactly as a consumer drives it: opaque keys, a
//! fixture process, and only the public API. Each test is one consumer
//! story; assertions ride on the story rather than restating internals the
//! in-crate suite already proves.

#![expect(
    clippy::expect_used,
    clippy::panic,
    reason = "integration fixtures fail fast when the surface under test refuses a step the story requires"
)]
#![expect(
    clippy::significant_drop_tightening,
    reason = "the stories deliberately hold leases, guards, and scripts across the transitions under test"
)]

use std::{
    convert::Infallible,
    num::NonZeroU32,
    sync::{Arc, Mutex},
    time::{Duration, Instant},
};

use duct_fleet::{
    AccessClass, AdmissionModifier, AdmissionRule, AgentName, Call, ControllerLiveness,
    ControllerTakeover, ControllerTransitionAdmission, EpochBumps, ExecutionAccess, ExecutionLease,
    ExitObservation, Fleet, FleetErr, FleetLimits, NoProcessVerdict, Process, ProcessExitStatus,
    ProcessId, RegisterProcessErr, SessionId, SessionRegistration, SlotName, StopIntent,
    StopRequestOutcome, TargetPhase,
};

/// Opaque product key the fleet must never inspect.
#[derive(Clone, Debug, PartialEq, Eq, Hash)]
struct TargetKey(&'static str);

/// Exclusive launch resources in a second collision domain.
#[derive(Clone, Debug, PartialEq, Eq, Hash)]
enum Claim {
    Port(u16),
    Profile(&'static str),
}

type TestFleet = Fleet<TargetKey, TestProcess, Claim>;
type TestLease = ExecutionLease<TargetKey, TestProcess, Claim>;

/// Shared handle a test keeps after handing its process to the fleet: it can
/// end the process from outside and read back which stop calls arrived.
#[derive(Clone, Default)]
struct ProcessScript {
    exit: Arc<Mutex<Option<ProcessExitStatus>>>,
    stops: Arc<Mutex<Vec<&'static str>>>,
}

impl ProcessScript {
    fn exit_now(&self, code: i32) {
        *self.exit.lock().expect("script lock") = Some(ProcessExitStatus { code: Some(code) });
    }

    fn stops(&self) -> Vec<&'static str> {
        self.stops.lock().expect("script lock").clone()
    }
}

struct TestProcess {
    launch_id: String,
    pid: ProcessId,
    script: ProcessScript,
}

fn test_process(launch_id: &str) -> (TestProcess, ProcessScript) {
    let script = ProcessScript::default();
    (
        TestProcess {
            launch_id: launch_id.to_owned(),
            pid: NonZeroU32::new(4242).expect("non-zero fixture pid"),
            script: script.clone(),
        },
        script,
    )
}

impl TestProcess {
    fn record_stop(&self, kind: &'static str) {
        self.script.stops.lock().expect("script lock").push(kind);
        self.script.exit_now(0);
    }
}

impl Process for TestProcess {
    type Identity = ProcessId;
    type Err = Infallible;
    type StopOutcome = &'static str;

    fn launch_id(&self) -> &str {
        &self.launch_id
    }

    fn identity(&self) -> ProcessId {
        self.pid
    }

    fn pid(&self) -> NonZeroU32 {
        self.pid
    }

    fn try_wait(&mut self) -> Result<Option<ProcessExitStatus>, Infallible> {
        Ok(*self.script.exit.lock().expect("script lock"))
    }

    async fn stop_graceful(&mut self, _timeout: Duration) -> Result<&'static str, Infallible> {
        self.record_stop("graceful");
        Ok("graceful")
    }

    async fn stop_escalating(&mut self) -> Result<&'static str, Infallible> {
        self.record_stop("escalating");
        Ok("escalating")
    }

    async fn stop_force(&mut self) -> Result<&'static str, Infallible> {
        self.record_stop("force");
        Ok("force")
    }
}

fn register(fleet: &TestFleet, name: &str) -> SessionId {
    let id = SessionId::new(name).expect("valid fixture session id");
    fleet
        .register_session(SessionRegistration {
            id: id.clone(),
            agent_name: Some(AgentName::new(format!("{name}-agent")).expect("valid agent name")),
            client_info: Some("integration fixture".to_owned()),
            client_pid: None,
        })
        .expect("register fixture session");
    id
}

async fn retain(
    fleet: &TestFleet,
    session: &SessionId,
    key: &TargetKey,
    launch_id: &str,
    claims: impl IntoIterator<Item = Claim>,
) -> ProcessScript {
    let reservation = fleet
        .reserve_launch(session, key.clone(), claims)
        .expect("reserve fixture target");
    let (process, script) = test_process(launch_id);
    fleet
        .register_process(&reservation.capability, process)
        .await
        .expect("register fixture process");
    script
}

fn deadline() -> Instant {
    Instant::now()
        .checked_add(Duration::from_secs(5))
        .expect("test deadline fits the clock")
}

const DOCUMENT: EpochBumps = EpochBumps {
    instance: false,
    document: true,
    compile: false,
};

fn write_call(caller: &SessionId, operation: &str, bumps: EpochBumps) -> Call {
    let rule = AdmissionRule::new(AccessClass::Write, [AdmissionModifier::Bumps(bumps)])
        .expect("valid write rule");
    Call::new(operation, caller.clone(), deadline(), rule).expect("valid write call")
}

fn fast_read_call(caller: &SessionId, operation: &str) -> Call {
    let rule = AdmissionRule::new(AccessClass::Read, [AdmissionModifier::FastLane])
        .expect("valid fast-lane rule");
    Call::new(operation, caller.clone(), deadline(), rule).expect("valid read call")
}

async fn acquired(fleet: &TestFleet, key: &TargetKey, call: Call) -> TestLease {
    match fleet
        .admit(key, call)
        .expect("admit call")
        .acquire()
        .await
        .expect("acquire lease")
    {
        ExecutionAccess::Acquired(lease) => lease,
        ExecutionAccess::Cached(_) => panic!("expected the serial gate, not a cached snapshot"),
    }
}

#[tokio::test]
async fn a_consumer_drives_one_target_from_reservation_to_released_claims() {
    let fleet = TestFleet::new();
    let alpha = register(&fleet, "alpha");
    let key = TargetKey("project-a");

    let reservation = fleet
        .reserve_launch(
            &alpha,
            key.clone(),
            [Claim::Port(2001), Claim::Profile("p1")],
        )
        .expect("reserve target and claims");
    assert_eq!(fleet.reservations().len(), 1);
    let roundtrip = fleet
        .reservation(&reservation.capability)
        .expect("capability resolves its own reservation");
    assert_eq!(roundtrip.owner, alpha);

    let (process, script) = test_process("run-1");
    let retained = fleet
        .register_process(&reservation.capability, process)
        .await
        .expect("register launched process");
    assert_eq!(retained.phase, TargetPhase::Running);
    let snapshot = fleet.target(&key).expect("retained target is observable");
    let controller = snapshot.controller.expect("owner becomes controller");
    assert_eq!(controller.session, alpha);
    assert_eq!(controller.liveness, ControllerLiveness::Live);

    // While the lease runs, status shows the active call; success bumps the
    // declared epoch and clears it.
    let lease = acquired(&fleet, &key, write_call(&alpha, "world.save", DOCUMENT)).await;
    let active = fleet
        .target(&key)
        .expect("target")
        .active_call
        .expect("active call is visible while held");
    assert_eq!(active.operation, "world.save");
    let success = lease.record_success().expect("record success");
    assert_eq!(success.epochs.document, 1);
    assert!(fleet.target(&key).expect("target").active_call.is_none());

    // The guard hands back the retained process itself.
    assert_eq!(
        fleet.process(&key).await.expect("guard").launch_id(),
        "run-1"
    );

    // Held resources stay exclusive until exit is proved, then everything
    // releases together.
    assert!(matches!(
        fleet.reserve_launch(&alpha, TargetKey("other"), [Claim::Port(2001)]),
        Err(FleetErr::ReservationConflict { .. })
    ));
    assert!(matches!(
        fleet.reserve_launch(&alpha, key.clone(), []),
        Err(FleetErr::TargetActive { .. })
    ));
    script.exit_now(0);
    assert!(matches!(
        fleet.observe_exit(&key).await.expect("observe exit"),
        ExitObservation::Exited(ProcessExitStatus { code: Some(0) })
    ));
    assert!(fleet.target(&key).is_none());
    fleet
        .reserve_launch(&alpha, key, [Claim::Port(2001)])
        .expect("exit released the target and its claims");
}

#[tokio::test]
async fn reservations_refuse_conflicts_and_settle_only_with_authority() {
    let fleet = TestFleet::new();
    let alpha = register(&fleet, "alpha");
    let key = TargetKey("project-a");

    let reservation = fleet
        .reserve_launch(&alpha, key.clone(), [Claim::Profile("shared")])
        .expect("first reservation");
    assert!(matches!(
        fleet.reserve_launch(&alpha, key.clone(), []),
        Err(FleetErr::TargetReserved { .. })
    ));
    assert!(matches!(
        fleet.reserve_launch(&alpha, TargetKey("project-b"), [Claim::Profile("shared")]),
        Err(FleetErr::ReservationConflict { .. })
    ));

    // A capability minted by a different fleet proves nothing here, even
    // though its numeric id collides.
    let foreign_fleet = TestFleet::new();
    let foreign_session = register(&foreign_fleet, "foreign");
    let foreign = foreign_fleet
        .reserve_launch(&foreign_session, TargetKey("project-a"), [])
        .expect("foreign reservation");
    assert_eq!(foreign.id, reservation.id);
    assert!(matches!(
        fleet.reservation(&foreign.capability),
        Err(FleetErr::ReservationUnauthorized { .. })
    ));

    // An empty launch id is refused before retention and the process comes
    // back to its caller.
    let (nameless, _script) = test_process("");
    let Err(RegisterProcessErr::Rejected(rejected)) = fleet
        .register_process(&reservation.capability, nameless)
        .await
    else {
        panic!("an empty launch id must be rejected before retention")
    };
    assert!(matches!(
        rejected.source(),
        FleetErr::InvalidLaunchId { .. }
    ));
    let (_, returned) = rejected.into_parts();
    assert_eq!(returned.launch_id(), "");

    // Only a definitive no-process verdict settles, and it frees everything.
    assert!(matches!(
        NoProcessVerdict::new(""),
        Err(FleetErr::InvalidNoProcessVerdict)
    ));
    let settled = fleet
        .settle_failed_reservation(
            &reservation.capability,
            NoProcessVerdict::new("launcher exited before spawn").expect("valid verdict"),
        )
        .expect("settle failed launch");
    assert_eq!(settled.reservation, reservation.id);
    assert!(fleet.reservations().is_empty());
    fleet
        .reserve_launch(&alpha, key, [Claim::Profile("shared")])
        .expect("settlement released the target and claim");

    // The spent capability now authorizes nothing.
    let (late, _script) = test_process("late");
    assert!(matches!(
        fleet.register_process(&reservation.capability, late).await,
        Err(RegisterProcessErr::Rejected(_))
    ));
}

#[tokio::test]
async fn the_serial_gate_queues_writes_bounds_the_queue_and_degrades_fast_reads() {
    let fleet = TestFleet::with_limits(FleetLimits {
        max_instance_queue: 1,
    });
    let alpha = register(&fleet, "alpha");
    let key = TargetKey("project-a");
    retain(&fleet, &alpha, &key, "run-1", []).await;

    let held = acquired(
        &fleet,
        &key,
        write_call(&alpha, "world.save", EpochBumps::NONE),
    )
    .await;

    // A fast-lane read never waits: it degrades to the retained snapshot.
    match fleet
        .admit(&key, fast_read_call(&alpha, "status"))
        .expect("admit fast read")
        .acquire()
        .await
        .expect("fast read never errors on a busy gate")
    {
        ExecutionAccess::Cached(snapshot) => {
            assert_eq!(snapshot.process.phase, TargetPhase::Running);
        }
        ExecutionAccess::Acquired(_) => panic!("a held gate cannot be acquired by the fast lane"),
    }

    // One waiter fits the configured queue; the next is refused, not parked.
    let waiter = fleet
        .admit(&key, write_call(&alpha, "queued.save", EpochBumps::NONE))
        .expect("admit queued write");
    let queued = tokio::spawn(async move { waiter.acquire().await });
    tokio::task::yield_now().await;
    let overflow = fleet
        .admit(&key, write_call(&alpha, "overflow.save", EpochBumps::NONE))
        .expect("admission itself is not the queue");
    assert!(matches!(
        overflow.acquire().await,
        Err(FleetErr::QueueFull { limit: 1 })
    ));

    // A deadline already in the past never enters the building.
    let expired = Call::new(
        "expired.save",
        alpha.clone(),
        Instant::now(),
        AdmissionRule::plain(AccessClass::Write),
    )
    .expect("valid call shape");
    assert!(matches!(
        fleet.admit(&key, expired),
        Err(FleetErr::Deadline)
    ));

    // Releasing the gate lets the queued waiter run to completion.
    let _completion = held.record_success().expect("record holder success");
    let lease = queued
        .await
        .expect("queued task completes")
        .expect("queued waiter acquires after release");
    match lease {
        ExecutionAccess::Acquired(lease) => {
            let _completion = lease.record_success().expect("record waiter success");
        }
        ExecutionAccess::Cached(_) => panic!("a plain write acquires the gate"),
    }
}

#[tokio::test]
async fn a_sibling_completion_stales_a_queued_call() {
    let fleet = TestFleet::new();
    let alpha = register(&fleet, "alpha");
    let key = TargetKey("project-a");
    retain(&fleet, &alpha, &key, "run-1", []).await;

    let held = acquired(&fleet, &key, write_call(&alpha, "first.save", DOCUMENT)).await;
    // Admitted while the sibling still runs: the epoch snapshot is captured
    // now and never refreshed behind the caller's back.
    let queued = fleet
        .admit(&key, write_call(&alpha, "second.save", DOCUMENT))
        .expect("admit while sibling holds the gate");
    let _completion = held.record_success().expect("sibling completes");

    assert!(matches!(
        queued.acquire().await,
        Err(FleetErr::StaleEpochs { .. })
    ));

    // A fresh admission observes the new epochs and proceeds.
    let lease = acquired(&fleet, &key, write_call(&alpha, "second.save", DOCUMENT)).await;
    assert_eq!(lease.record_success().expect("record").epochs.document, 2);
}

#[tokio::test]
async fn an_unknown_outcome_quarantines_until_the_controller_reconciles() {
    let fleet = TestFleet::new();
    let alpha = register(&fleet, "alpha");
    let key = TargetKey("project-a");
    retain(&fleet, &alpha, &key, "run-1", []).await;

    let lease = acquired(&fleet, &key, write_call(&alpha, "world.save", DOCUMENT)).await;
    lease
        .record_unknown("reply lost mid-flight")
        .expect("record unknown");
    let quarantine = fleet
        .target(&key)
        .expect("target")
        .quarantine
        .expect("unknown outcomes quarantine the target");
    assert_eq!(quarantine.reason, "reply lost mid-flight");

    // Ordinary work is refused; the fast lane still serves the snapshot so
    // status can explain the refusal.
    assert!(matches!(
        fleet.admit(&key, write_call(&alpha, "world.save", DOCUMENT)),
        Err(FleetErr::Quarantined { .. })
    ));
    match fleet
        .admit(&key, fast_read_call(&alpha, "status"))
        .expect("fast lane admits under quarantine")
        .acquire()
        .await
        .expect("fast lane serves the snapshot")
    {
        ExecutionAccess::Cached(snapshot) => assert!(snapshot.quarantine.is_some()),
        ExecutionAccess::Acquired(_) => panic!("quarantine must not hand out the gate"),
    }

    // Only the live controller may declare the target reconciled.
    let beta = register(&fleet, "beta");
    assert!(matches!(
        fleet.clear_quarantine(&beta, &key),
        Err(FleetErr::ControllerRequired)
    ));
    assert!(
        fleet
            .clear_quarantine(&alpha, &key)
            .expect("controller reconciles")
    );
    assert!(
        !fleet
            .clear_quarantine(&alpha, &key)
            .expect("second clear is a no-op")
    );

    // Dropping a lease records a cancellation and applies no declared bumps.
    let epochs_before = fleet.target(&key).expect("target").epochs;
    drop(acquired(&fleet, &key, write_call(&alpha, "abandoned.save", DOCUMENT)).await);
    let after = fleet.target(&key).expect("target");
    assert_eq!(after.epochs, epochs_before);
    let (kind, _) = after.last_failure.expect("cancellation is recorded");
    assert_eq!(kind, duct_fleet::CallFailureKind::Cancelled);
}

#[tokio::test]
async fn controller_transfer_is_explicit_and_close_orphans_control() {
    let fleet = TestFleet::new();
    let alpha = register(&fleet, "alpha");
    let beta = register(&fleet, "beta");
    let key = TargetKey("project-a");
    retain(&fleet, &alpha, &key, "run-1", []).await;

    // A second session's writes collide with the live controller.
    assert!(matches!(
        fleet.admit(&key, write_call(&beta, "world.save", DOCUMENT)),
        Err(FleetErr::ControllerCollision { .. })
    ));

    // An ordinary reconnect refuses to displace a live controller...
    match fleet
        .prepare_controller_transition(&beta, &key, ControllerTakeover::Refuse, deadline())
        .await
        .expect("prepare transition")
    {
        ControllerTransitionAdmission::Collision(holder) => assert_eq!(holder.session, alpha),
        ControllerTransitionAdmission::Ready(_) => {
            panic!("a live controller must not be displaced without authorization")
        }
    }

    // ...while an authorized takeover commits and names who it displaced.
    let ControllerTransitionAdmission::Ready(transition) = fleet
        .prepare_controller_transition(&beta, &key, ControllerTakeover::Authorized, deadline())
        .await
        .expect("prepare authorized transition")
    else {
        panic!("authorized takeover proceeds")
    };
    let result = transition.commit().expect("commit takeover");
    assert_eq!(result.controller.session, beta);
    assert_eq!(
        result
            .adopted_from
            .expect("prior controller is named")
            .session,
        alpha
    );
    assert!(matches!(
        fleet.admit(&key, write_call(&alpha, "world.save", DOCUMENT)),
        Err(FleetErr::ControllerCollision { .. })
    ));

    // Closing the controlling session orphans control instead of freeing it
    // silently; an ordinary reconnect may then adopt the target.
    fleet
        .close_session(&beta)
        .expect("close controller session");
    assert_eq!(
        fleet
            .target(&key)
            .expect("target")
            .controller
            .expect("controller record survives close")
            .liveness,
        ControllerLiveness::Orphaned
    );
    assert!(matches!(
        fleet.admit(&key, write_call(&beta, "world.save", DOCUMENT)),
        Err(FleetErr::SessionClosed { .. })
    ));
    let ControllerTransitionAdmission::Ready(transition) = fleet
        .prepare_controller_transition(&alpha, &key, ControllerTakeover::Refuse, deadline())
        .await
        .expect("prepare reconnect")
    else {
        panic!("an orphaned controller does not collide")
    };
    assert_eq!(
        transition
            .commit()
            .expect("adopt orphan")
            .controller
            .session,
        alpha
    );
}

#[tokio::test]
async fn stop_intents_defer_through_registration_and_stop_running_targets() {
    let fleet = TestFleet::new();
    let alpha = register(&fleet, "alpha");
    let beta = register(&fleet, "beta");

    // A stop that arrives while the launch is still booting is recorded and
    // executed the moment the process registers.
    let booting = TargetKey("booting");
    let reservation = fleet
        .reserve_launch(&alpha, booting.clone(), [])
        .expect("reserve booting target");
    assert!(matches!(
        fleet
            .request_stop(&alpha, &booting, StopIntent::Escalating)
            .await
            .expect("record deferred stop"),
        StopRequestOutcome::Deferred { reservation: id } if id == reservation.id
    ));
    let (process, script) = test_process("boot-1");
    let retained = fleet
        .register_process(&reservation.capability, process)
        .await
        .expect("register executes the deferred stop");
    assert_eq!(retained.phase, TargetPhase::StopRequested);
    assert_eq!(script.stops(), vec!["escalating"]);
    assert!(matches!(
        fleet.observe_exit(&booting).await.expect("observe"),
        ExitObservation::Exited(_)
    ));

    // A running target stops only on its owner's or controller's authority.
    let running = TargetKey("running");
    let script = retain(&fleet, &alpha, &running, "run-2", []).await;
    assert!(matches!(
        fleet.request_stop(&beta, &running, StopIntent::Force).await,
        Err(duct_fleet::ProcessOpErr::Fleet(
            FleetErr::ControllerRequired
        ))
    ));
    assert!(script.stops().is_empty());
    let outcome = fleet
        .request_stop(
            &alpha,
            &running,
            StopIntent::Graceful {
                timeout: Duration::from_secs(2),
            },
        )
        .await
        .expect("owner stops the target");
    assert!(matches!(outcome, StopRequestOutcome::Stopped("graceful")));
    assert_eq!(
        fleet.target(&running).expect("target").process.phase,
        TargetPhase::StopRequested
    );
    assert!(matches!(
        fleet.admit(&running, write_call(&alpha, "world.save", DOCUMENT)),
        Err(FleetErr::ProcessUnavailable)
    ));
    assert!(matches!(
        fleet.observe_exit(&running).await.expect("observe"),
        ExitObservation::Exited(_)
    ));
    assert!(fleet.target(&running).is_none());
}

#[tokio::test]
async fn a_held_slot_survives_its_reply_and_refuses_rivals() {
    let fleet = TestFleet::new();
    let alpha = register(&fleet, "alpha");
    let key = TargetKey("project-a");
    retain(&fleet, &alpha, &key, "run-1", []).await;

    let capture = SlotName::new("capture").expect("valid slot name");
    let slot_call = |operation: &str| {
        let rule = AdmissionRule::new(
            AccessClass::Write,
            [AdmissionModifier::HoldsSlot(capture.clone())],
        )
        .expect("valid slot rule");
        Call::new(operation, alpha.clone(), deadline(), rule).expect("valid slot call")
    };

    // Success hands the slot back to composition instead of releasing it
    // with the reply.
    let lease = acquired(&fleet, &key, slot_call("capture.begin")).await;
    let success = lease.record_success().expect("record success");
    let held = success
        .held_slot
        .expect("the named slot outlives the reply");
    assert_eq!(held.name(), &capture);

    // The serial gate is free again, but the slot still refuses rivals.
    assert!(matches!(
        fleet
            .admit(&key, slot_call("capture.rival"))
            .expect("admit rival")
            .acquire()
            .await,
        Err(FleetErr::SlotBusy { .. })
    ));
    held.release();
    let _completion = acquired(&fleet, &key, slot_call("capture.after-release"))
        .await
        .record_success()
        .expect("slot is free after release");
}
