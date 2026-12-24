//! duct-fleet
//! ==========
//!
//! Shares long-running processes between client sessions.
//!
//! A session reserves a target before launching its process, then controls the
//! running process. Other sessions can read it. When the controlling session
//! closes, another can take over everything it held.
//!
//! The host launches and stops the processes. The [`Fleet`] only compares the
//! targets `K` and claims `C` it is given. Here a target is a name and each
//! claim is a TCP port.
//!
//! ```no_run
//! use std::{
//!     io,
//!     num::NonZeroU32,
//!     process::{Child, Command},
//!     time::{Duration, Instant},
//! };
//!
//! use duct_fleet::{
//!     AccessClass, Call, ControllerLiveness, Fleet, Process, SessionId, SessionRegistration,
//! };
//!
//! struct Worker(Child);
//!
//! impl Process for Worker {
//!     type Identity = ();
//!     type Err = io::Error;
//!
//!     fn launch_id(&self) -> &str {
//!         "worker-1"
//!     }
//!     fn identity(&self) {}
//!     fn pid(&self) -> NonZeroU32 {
//!         NonZeroU32::new(self.0.id()).expect("a child process has a PID")
//!     }
//!     fn has_exited(&mut self) -> io::Result<bool> {
//!         Ok(self.0.try_wait()?.is_some())
//!     }
//! }
//!
//! # async fn run() -> Result<(), Box<dyn std::error::Error>> {
//! let fleet = Fleet::<String, Worker, u16>::default();
//! let session = SessionId::new("client-1")?;
//! fleet.register_session(SessionRegistration {
//!     id: session.clone(),
//!     client_info: None,
//! })?;
//!
//! let target = "worker".to_owned();
//! let reservation = fleet.reserve_launch(&session, target.clone(), vec![8080], vec![])?;
//! match Command::new("worker").arg("--port=8080").spawn() {
//!     Ok(child) => fleet.register_process(reservation, Worker(child)),
//!     Err(error) => {
//!         fleet.settle_failed_reservation(reservation);
//!         return Err(error.into());
//!     }
//! }
//!
//! let running = fleet.target(&target).expect("the worker was just registered");
//! let call = Call {
//!     incarnation: running.process.reservation,
//!     caller: session,
//!     caller_liveness: ControllerLiveness::Live,
//!     access: AccessClass::Write,
//!     deadline: Instant::now() + Duration::from_secs(10),
//! };
//! let lease = fleet.admit(&target, call)?.acquire().await?;
//! // Talk to the worker here. Other calls wait until the lease is dropped.
//! drop(lease);
//!
//! // Once the worker has stopped, this releases its name and port.
//! fleet.observe_exit(&target)?;
//! # Ok(())
//! # }
//! ```

#[expect(
    clippy::expect_used,
    clippy::indexing_slicing,
    reason = "the fleet's own records always hold what these look up"
)]
mod fleet;

pub use fleet::{
    AccessClass, AdmittedCall, Call, ControllerLiveness, ControllerSnapshot, ControllerTransition,
    ExecutionLease, Fleet, FleetErr, Process, Reservation, ReservationId, ReservationSnapshot,
    ReserveLaunchErr, RetainedProcessSnapshot, SessionId, SessionRegistration, TargetSnapshot,
};
