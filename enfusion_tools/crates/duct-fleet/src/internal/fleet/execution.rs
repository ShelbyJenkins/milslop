//! Cancellation-safe bounded acquisition and typed call completion.

use std::{fmt, hash::Hash, sync::Arc};

use tokio::{
    sync::{OwnedSemaphorePermit, Semaphore, TryAcquireError},
    time::{Instant as TokioInstant, timeout_at},
};

use super::Fleet;
use crate::{
    Call, CallFailureKind, CallId, ControllerLiveness, EpochBumps, Epochs, FleetErr, Process,
    ReservationId, SlotName, TargetPhase, TargetSnapshot,
};

/// Terminal result committed through an execution lease.
#[derive(Debug, Clone, PartialEq, Eq)]
pub enum CallOutcome {
    Success,
    Failed { diagnosis: String },
    Cancelled { diagnosis: String },
    Unverified { diagnosis: String },
    Unknown { diagnosis: String },
}

impl CallOutcome {
    #[must_use]
    pub const fn bumps(&self, declared: EpochBumps) -> EpochBumps {
        match self {
            Self::Success | Self::Unverified { .. } | Self::Unknown { .. } => declared,
            Self::Failed { .. } | Self::Cancelled { .. } => EpochBumps::NONE,
        }
    }

    #[must_use]
    pub fn failure(&self) -> Option<(CallFailureKind, &str)> {
        match self {
            Self::Success => None,
            Self::Failed { diagnosis } => Some((CallFailureKind::Failed, diagnosis)),
            Self::Cancelled { diagnosis } => Some((CallFailureKind::Cancelled, diagnosis)),
            Self::Unverified { diagnosis } => Some((CallFailureKind::Unverified, diagnosis)),
            Self::Unknown { diagnosis } => Some((CallFailureKind::Unknown, diagnosis)),
        }
    }
}

/// Immutable admission snapshot captured before any wait begins.
#[must_use = "acquire the admitted call or drop it before it enters the queue"]
pub struct AdmittedCall<K, P: Process, C = K> {
    fleet: Fleet<K, P, C>,
    target: K,
    incarnation: ReservationId,
    call: Call,
    gate: Arc<Semaphore>,
    slot: Option<(SlotName, Arc<Semaphore>)>,
}

impl<K: fmt::Debug, P: Process, C> fmt::Debug for AdmittedCall<K, P, C> {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        formatter
            .debug_struct("AdmittedCall")
            .field("target", &self.target)
            .field("incarnation", &self.incarnation)
            .field("call", &self.call)
            .finish_non_exhaustive()
    }
}

/// Fast-lane reads degrade to a retained-state snapshot when the serial gate
/// is occupied instead of entering the queue.
#[expect(
    clippy::large_enum_variant,
    reason = "both variants are consumed immediately; boxing the lease would allocate on every admitted call"
)]
pub enum ExecutionAccess<K: Eq + Hash + Clone, P: Process, C: Eq + Hash + Clone = K> {
    Acquired(ExecutionLease<K, P, C>),
    Cached(TargetSnapshot<K, P::Identity>),
}

/// Exclusive execution ownership. Dropping without a typed completion records
/// cancellation and clears the active-call projection.
#[must_use = "record a typed outcome; drop records cancellation"]
pub struct ExecutionLease<K: Eq + Hash + Clone, P: Process, C: Eq + Hash + Clone = K> {
    fleet: Fleet<K, P, C>,
    target: K,
    call: CallId,
    bumps: EpochBumps,
    instance_permit: Option<OwnedSemaphorePermit>,
    slot_name: Option<SlotName>,
    slot_permit: Option<OwnedSemaphorePermit>,
    host_permit: Option<OwnedSemaphorePermit>,
    recorded: bool,
}

/// Successful completion plus any named slot intentionally held past reply.
#[must_use]
pub struct ExecutionSuccess {
    pub epochs: Epochs,
    pub held_slot: Option<HeldSlot>,
}

/// A named-slot permit whose lifetime is explicitly completed or abandoned by
/// composition after the reply that acquired it.
#[must_use = "release or abandon the held slot when the external operation settles"]
pub struct HeldSlot {
    name: SlotName,
    permit: Option<OwnedSemaphorePermit>,
}

impl HeldSlot {
    #[must_use]
    pub fn name(&self) -> &SlotName {
        &self.name
    }

    pub fn release(mut self) {
        drop(self.permit.take());
    }

    pub fn abandon(mut self) {
        drop(self.permit.take());
    }
}

impl<K: fmt::Debug + Eq + Hash + Clone, P: Process, C: Eq + Hash + Clone> fmt::Debug
    for ExecutionLease<K, P, C>
{
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        formatter
            .debug_struct("ExecutionLease")
            .field("target", &self.target)
            .field("call", &self.call)
            .field("recorded", &self.recorded)
            .finish_non_exhaustive()
    }
}

impl<K: Eq + Hash + Clone, P: Process, C: Eq + Hash + Clone> Fleet<K, P, C> {
    /// Resolve a call to one immutable target incarnation without waiting.
    pub fn admit(&self, target: &K, mut call: Call) -> Result<AdmittedCall<K, P, C>, FleetErr> {
        if call.deadline() <= std::time::Instant::now() {
            return Err(FleetErr::Deadline);
        }
        if call.rule().gated() && !call.gate_open() {
            return Err(FleetErr::GateClosed {
                operation: call.operation().to_owned(),
            });
        }
        if call.caller_liveness() == ControllerLiveness::Live {
            self.touch_session(call.caller())?;
        }
        let mut state = self.lock_state();
        let record = state
            .targets
            .get_mut(target)
            .ok_or(FleetErr::ProcessUnavailable)?;
        if record.phase != TargetPhase::Running {
            return Err(FleetErr::ProcessUnavailable);
        }
        if call.rule().access().requires_controller() {
            match &record.controller {
                Some(controller)
                    if controller.liveness == call.caller_liveness()
                        && controller.session == *call.caller() => {}
                Some(controller) if controller.liveness == ControllerLiveness::Live => {
                    return Err(FleetErr::ControllerCollision {
                        holder: controller.session.clone(),
                    });
                }
                _ => return Err(FleetErr::ControllerRequired),
            }
        }
        if !call.rule().fast_lane()
            && let Some(quarantine) = &record.quarantine
        {
            return Err(FleetErr::Quarantined {
                quarantine: Box::new(quarantine.clone()),
            });
        }
        if call.observed_epochs().is_none() {
            call = call.with_observed_epochs(record.epochs);
        }
        let slot = call.rule().slot().map(|name| {
            let gate = Arc::clone(
                record
                    .slot_gates
                    .entry(name.clone())
                    .or_insert_with(|| Arc::new(Semaphore::new(1))),
            );
            (name.clone(), gate)
        });
        Ok(AdmittedCall {
            fleet: self.clone(),
            target: target.clone(),
            incarnation: record.reservation,
            call,
            gate: Arc::clone(&record.gate),
            slot,
        })
    }
}

impl<K: Eq + Hash + Clone, P: Process, C: Eq + Hash + Clone> AdmittedCall<K, P, C> {
    pub async fn acquire(self) -> Result<ExecutionAccess<K, P, C>, FleetErr> {
        let slot_permit = self
            .slot
            .as_ref()
            .map(|(name, gate)| {
                Arc::clone(gate)
                    .try_acquire_owned()
                    .map_err(|source| match source {
                        TryAcquireError::NoPermits => FleetErr::SlotBusy { slot: name.clone() },
                        TryAcquireError::Closed => FleetErr::ProcessUnavailable,
                    })
            })
            .transpose()?;

        if self.call.rule().fast_lane() {
            let instance_permit = match Arc::clone(&self.gate).try_acquire_owned() {
                Ok(permit) => permit,
                Err(TryAcquireError::NoPermits) => {
                    return self
                        .fleet
                        .target(&self.target)
                        .map(ExecutionAccess::Cached)
                        .ok_or(FleetErr::ProcessUnavailable);
                }
                Err(TryAcquireError::Closed) => return Err(FleetErr::ProcessUnavailable),
            };
            if let Some(snapshot) = self.fleet.target(&self.target)
                && snapshot.quarantine.is_some()
            {
                drop(instance_permit);
                return Ok(ExecutionAccess::Cached(snapshot));
            }
            return self
                .start(instance_permit, slot_permit, None)
                .map(ExecutionAccess::Acquired);
        }

        let instance_permit = match Arc::clone(&self.gate).try_acquire_owned() {
            Ok(permit) => permit,
            Err(TryAcquireError::Closed) => return Err(FleetErr::ProcessUnavailable),
            Err(TryAcquireError::NoPermits) => {
                let queue = QueueSlot::reserve(&self)?;
                let permit = timeout_at(
                    TokioInstant::from_std(self.call.deadline()),
                    Arc::clone(&self.gate).acquire_owned(),
                )
                .await
                .map_err(|_| FleetErr::Deadline)?
                .map_err(|_| FleetErr::ProcessUnavailable)?;
                drop(queue);
                permit
            }
        };

        // Host-mutating calls always hold the instance gate before they wait
        // for the machine-global gate.
        let host_permit = if self.call.rule().host_mutating() {
            Some(
                timeout_at(
                    TokioInstant::from_std(self.call.deadline()),
                    Arc::clone(&self.fleet.inner.host_gate).acquire_owned(),
                )
                .await
                .map_err(|_| FleetErr::Deadline)?
                .map_err(|_| FleetErr::ProcessUnavailable)?,
            )
        } else {
            None
        };
        self.start(instance_permit, slot_permit, host_permit)
            .map(ExecutionAccess::Acquired)
    }

    fn start(
        self,
        instance_permit: OwnedSemaphorePermit,
        slot_permit: Option<OwnedSemaphorePermit>,
        host_permit: Option<OwnedSemaphorePermit>,
    ) -> Result<ExecutionLease<K, P, C>, FleetErr> {
        let bumps = self.call.rule().bumps();
        let slot_name = self.slot.as_ref().map(|(name, _)| name.clone());
        let active = self
            .fleet
            .begin_call(&self.target, self.incarnation, &self.call)?;
        Ok(ExecutionLease {
            fleet: self.fleet,
            target: self.target,
            call: active.id,
            bumps,
            instance_permit: Some(instance_permit),
            slot_name,
            slot_permit,
            host_permit,
            recorded: false,
        })
    }
}

struct QueueSlot<K: Eq + Hash + Clone, P: Process, C: Eq + Hash + Clone> {
    fleet: Fleet<K, P, C>,
    target: K,
    incarnation: ReservationId,
}

impl<K: Eq + Hash + Clone, P: Process, C: Eq + Hash + Clone> QueueSlot<K, P, C> {
    fn reserve(admitted: &AdmittedCall<K, P, C>) -> Result<Self, FleetErr> {
        let mut state = admitted.fleet.lock_state();
        let record = state
            .targets
            .get_mut(&admitted.target)
            .ok_or(FleetErr::ProcessUnavailable)?;
        if record.reservation != admitted.incarnation {
            return Err(FleetErr::ProcessUnavailable);
        }
        let limit = admitted.fleet.inner.limits.max_instance_queue;
        if record.queued_calls >= limit {
            return Err(FleetErr::QueueFull { limit });
        }
        record.queued_calls += 1;
        Ok(Self {
            fleet: admitted.fleet.clone(),
            target: admitted.target.clone(),
            incarnation: admitted.incarnation,
        })
    }
}

impl<K: Eq + Hash + Clone, P: Process, C: Eq + Hash + Clone> Drop for QueueSlot<K, P, C> {
    fn drop(&mut self) {
        let mut state = self.fleet.lock_state();
        let Some(record) = state.targets.get_mut(&self.target) else {
            return;
        };
        if record.reservation != self.incarnation {
            return;
        }
        record.queued_calls = record
            .queued_calls
            .checked_sub(1)
            .expect("queue reservation must be released exactly once");
    }
}

impl<K: Eq + Hash + Clone, P: Process, C: Eq + Hash + Clone> ExecutionLease<K, P, C> {
    pub fn record_success(mut self) -> Result<ExecutionSuccess, FleetErr> {
        let epochs = self.finish(CallOutcome::Success)?;
        let held_slot = self.slot_permit.take().map(|permit| HeldSlot {
            name: self
                .slot_name
                .take()
                .expect("a held slot permit always has its typed name"),
            permit: Some(permit),
        });
        Ok(ExecutionSuccess { epochs, held_slot })
    }

    pub fn record_failure(mut self, diagnosis: impl Into<String>) -> Result<Epochs, FleetErr> {
        self.finish(CallOutcome::Failed {
            diagnosis: diagnosis.into(),
        })
    }

    pub fn record_unverified(mut self, diagnosis: impl Into<String>) -> Result<Epochs, FleetErr> {
        self.finish(CallOutcome::Unverified {
            diagnosis: diagnosis.into(),
        })
    }

    pub fn record_unknown(mut self, diagnosis: impl Into<String>) -> Result<Epochs, FleetErr> {
        self.finish(CallOutcome::Unknown {
            diagnosis: diagnosis.into(),
        })
    }

    fn finish(&mut self, outcome: CallOutcome) -> Result<Epochs, FleetErr> {
        let result = self
            .fleet
            .finish_call(&self.target, self.call, outcome, self.bumps);
        self.recorded = result.is_ok();
        result
    }
}

impl<K: Eq + Hash + Clone, P: Process, C: Eq + Hash + Clone> Drop for ExecutionLease<K, P, C> {
    fn drop(&mut self) {
        if !self.recorded {
            let _ = self.fleet.finish_call(
                &self.target,
                self.call,
                CallOutcome::Cancelled {
                    diagnosis: "execution lease dropped before outcome recording".to_owned(),
                },
                self.bumps,
            );
        }
        drop(self.host_permit.take());
        drop(self.slot_permit.take());
        drop(self.instance_permit.take());
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn uncertain_outcomes_conservatively_apply_declared_bumps() {
        let declared = EpochBumps {
            instance: false,
            document: true,
            compile: true,
        };
        for outcome in [
            CallOutcome::Unverified {
                diagnosis: "reply lost".to_owned(),
            },
            CallOutcome::Unknown {
                diagnosis: "state disagrees".to_owned(),
            },
        ] {
            assert_eq!(outcome.bumps(declared), declared);
        }
    }
}
