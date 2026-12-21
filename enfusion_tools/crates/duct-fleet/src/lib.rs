//! duct-fleet
//! ==========
//!
//! Product-neutral fleet policy and retained-process ownership: session
//! registry and liveness, admission rules, per-target serial gates with
//! bounded queues and named slots, epochs with stale-context checks,
//! reservations, controller ownership and transfer, retained process
//! lifecycle, and exactly-once call outcomes over opaque product keys.
//!
//! The surface a consumer must read to integrate is *defined* in [`api`] --
//! every value you construct and the contract you implement -- and
//! re-exported here; start there. The types the fleet hands back (granted
//! authority, errors, and observation-only snapshots) are defined under
//! `internal` and re-exported below: they are public because results carry
//! them, not because integration starts with them.
//!
//! # Dependency direction
//!
//! Product adapters depend on this crate. This crate must never depend on an
//! adapter, name a product concept, perform host I/O, or inspect an opaque
//! target/claim key. The boundary is mechanical: searching this crate for
//! adapter vocabulary must find nothing.
//!
//! # Visibility policy
//!
//! Restricted visibility (`pub(crate)`, `pub(super)`) is not used. Items are
//! either `pub` or private, and the public API is exactly what [`api`]
//! defines plus the re-exports below; scheduler internals stay private by
//! module structure, with code that shares them living in the defining
//! module's subtree. The controller-transition prepare/commit sequence and
//! quarantine-by-reservation entry points are deliberately public: an
//! adapter in another crate performs the same prepare, prove, and commit
//! steps, and the crate has no external consumers yet to hold a narrower
//! commitment to.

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
