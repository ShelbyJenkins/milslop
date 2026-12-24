//! Runs one call at a time on each target.

use super::*;

/// A call that may run once the calls ahead of it finish.
#[must_use = "acquire the admitted call to run it"]
pub struct AdmittedCall<K, P: Process, C> {
    fleet: Fleet<K, P, C>,
    target: K,
    call: Call,
    gate: Arc<Semaphore>,
    queue: Arc<Semaphore>,
}

/// Exclusive use of a target. Dropping it ends the call.
#[must_use = "dropping the lease ends the call"]
pub struct ExecutionLease<K: Eq + Hash, P: Process, C> {
    fleet: Fleet<K, P, C>,
    target: K,
    _permit: OwnedSemaphorePermit,
}

impl<K: Eq + Hash + Clone, P: Process, C> Fleet<K, P, C> {
    /// Check that a call can use its target, without starting it.
    pub fn admit(&self, target: &K, call: Call) -> Result<AdmittedCall<K, P, C>, FleetErr> {
        let mut state = self.lock_state();
        let record = state.admissible(target, &call)?;
        Ok(AdmittedCall {
            fleet: self.clone(),
            target: target.clone(),
            call,
            gate: Arc::clone(&record.gate),
            queue: Arc::clone(&record.queue),
        })
    }
}

impl<K: Eq + Hash, P: Process, C> AdmittedCall<K, P, C> {
    /// Wait for the calls ahead of this one, up to its deadline, then start it.
    pub async fn acquire(self) -> Result<ExecutionLease<K, P, C>, FleetErr> {
        let permit = if let Ok(permit) = Arc::clone(&self.gate).try_acquire_owned() {
            permit
        } else {
            let _queued = self.queue.try_acquire().map_err(|_| FleetErr::QueueFull)?;
            let gate = Arc::clone(&self.gate).acquire_owned();
            timeout_at(self.call.deadline.into(), gate)
                .await
                .map_err(|_| FleetErr::Deadline)?
                .expect("nothing closes a target's gate")
        };
        // The target or its controller can have changed during the wait.
        let mut state = self.fleet.lock_state();
        let record = state.admissible(&self.target, &self.call)?;
        debug_assert!(!record.snapshot.active_call, "the gate admits one call");
        record.snapshot.active_call = true;
        drop(state);
        Ok(ExecutionLease {
            fleet: self.fleet,
            target: self.target,
            _permit: permit,
        })
    }
}

impl<K: Eq + Hash, P: Process, C> Drop for ExecutionLease<K, P, C> {
    fn drop(&mut self) {
        // An active call keeps its target, so this is still the one it was admitted to.
        if let Some(record) = self.fleet.lock_state().targets.get_mut(&self.target) {
            record.snapshot.active_call = false;
        }
    }
}
