//! duct-fleet
//! ==========
//!
//! Use one [`Fleet`] to coordinate clients that share long-running processes.
//! A session reserves a target and any exclusive resources it needs before
//! starting a process. The host implements [`Process`] and supplies the keys
//! the fleet compares. The fleet never opens ports or launches programs.
//!
//! # Reserve a target and a port
//!
//! Here a target is a name and each claim is a TCP port. Two different
//! targets cannot reserve the same port in this fleet. The host supplies
//! a shared fleet parameterized by its process type `P`.
//!
//! ```no_run
//! use duct_fleet::{Fleet, FleetErr, Process, ReservationSnapshot, SessionId, SessionRegistration};
//!
//! fn reserve_worker<P: Process>(
//!     fleet: &Fleet<String, P, u16>,
//! ) -> Result<ReservationSnapshot<String>, FleetErr> {
//!     let id = SessionId::new("client-1")?;
//!     fleet.register_session(SessionRegistration {
//!         id: id.clone(),
//!         agent_name: None,
//!         client_info: None,
//!         client_pid: None,
//!     })?;
//!     fleet.reserve_launch(&id, "worker".into(), [8080])
//! }
//! ```
//!
//! Keep [`ReservationSnapshot::capability`] until the launcher reports its
//! result. Pass it to [`Fleet::register_process`] on success. Only call
//! [`Fleet::settle_failed_reservation`] when you know no process started.
//! If the outcome is uncertain, [`Fleet::quarantine_reservation`] keeps
//! the claims held while the host investigates.
//!
//! See [`api`] for call admission, controller transfer and shutdown. Host
//! adapters own all I/O and interpret the target and claim keys. The fleet
//! compares keys without depending on any adapter.

pub mod api;
mod internal;

pub use api::*;

// Granted authority: values the fleet hands back that carry rights or
// obligations, and the errors those grants can refuse with.
pub use internal::{
    AdmittedCall, CallOutcome, ControllerTransition, ControllerTransitionAdmission,
    ControllerTransitionResult, ExecutionAccess, ExecutionLease, ExecutionSuccess, FleetErr,
    HeldSlot, ProcessGuard, ProcessOpErr, RegisterProcessErr, RejectedProcess,
    ReservationCapability, ReserveLaunchErr,
};

// Observation-only projections: snapshots, identities, and outcome
// taxonomy for status and diagnostics. Holding one never grants authority.
pub use internal::{
    ActiveCallSnapshot, CallFailureKind, CallId, ControllerLiveness, ControllerSnapshot,
    ExitObservation, FailedReservationSnapshot, InstanceGeneration, PendingReservationSnapshot,
    ProcessId, QuarantineSnapshot, ReservationId, ReservationSnapshot, RetainedProcessSnapshot,
    SessionLiveness, SessionSnapshot, StopRequestOutcome, TargetPhase, TargetSnapshot,
};
