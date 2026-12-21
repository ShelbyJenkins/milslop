//! The private Workbench handle and its retained identity.

use std::{num::NonZeroU32, sync::Mutex};

use super::*;

/// How much a mutating operation proved about its remote commit point.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub enum MutationCommit {
    CleanFailure,
    Committed,
    CommittedButUnverified,
    Unknown,
}

/// Identity retained from the exact launcher-proven Workbench process.
#[derive(Clone, Debug, PartialEq, Eq)]
pub struct WorkbenchIdentity {
    pid: NonZeroU32,
    launch_id: String,
}

impl WorkbenchIdentity {
    pub(crate) fn new(pid: NonZeroU32, launch_id: String) -> Self {
        Self { pid, launch_id }
    }

    #[must_use]
    pub const fn pid(&self) -> NonZeroU32 {
        self.pid
    }

    #[must_use]
    pub fn launch_id(&self) -> &str {
        &self.launch_id
    }
}

/// A live, identity-proven, script-ready Workbench with protocol and UI
/// Automation calling authority.
///
/// Not `Clone`, and only the connect workflows mint one (via
/// [`Self::assemble`], after their readiness proofs), so holding it is
/// the authority to dispatch mutations at that Workbench. The public
/// [`crate::Workbench`] singleton wraps exactly one of these; workflow
/// functions unwrap it and pass this value inward.
#[derive(Debug)]
pub struct ProvenWorkbench {
    identity: WorkbenchIdentity,
    client: WbClient,
    uia: Mutex<Option<WorkbenchUia>>,
}

impl ProvenWorkbench {
    /// Trust boundary: callers must hold a fresh readiness proof for
    /// `identity` before assembling. The client must carry the same retained
    /// identity so no call made through this handle can skip attribution.
    pub(crate) fn assemble(identity: WorkbenchIdentity, client: WbClient) -> Self {
        assert_eq!(
            client.retained_identity(),
            Some(&identity),
            "a proven Workbench requires an identity-guarded client for the same retained run"
        );
        Self {
            identity,
            client,
            uia: Mutex::new(None),
        }
    }

    /// The NET API half of this Workbench's calling authority.
    #[must_use]
    pub const fn client(&self) -> &WbClient {
        &self.client
    }

    /// The UI Automation half: the shared event/observation service for
    /// this Workbench process, started on first use and cached by this
    /// proven handle.
    pub fn uia(&self) -> Result<WorkbenchUia, UiaStartErr> {
        let mut cached = match self.uia.lock() {
            Ok(cached) => cached,
            Err(poisoned) => poisoned.into_inner(),
        };
        if let Some(service) = cached.as_ref() {
            debug_assert_eq!(
                service.process_id(),
                self.identity.pid(),
                "a proven Workbench may cache UI Automation only for its own pid"
            );
            return Ok(service.clone());
        }
        let started = WorkbenchUia::start(self.identity.pid())?;
        *cached = Some(started.clone());
        Ok(started)
    }

    #[must_use]
    pub const fn identity(&self) -> &WorkbenchIdentity {
        &self.identity
    }
}
