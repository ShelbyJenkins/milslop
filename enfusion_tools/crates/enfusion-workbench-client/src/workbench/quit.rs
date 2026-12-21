//! Workbench shutdown with verified save preconditions and retained process
//! evidence.

mod editor;

use std::{
    io,
    path::PathBuf,
    time::{Duration, Instant},
};

use enfusion_logistics::launch::runtime::host::ProcessExitWatch;
use serde::{Deserialize, Serialize};
use serde_json::json;
use thiserror::Error;
use tokio::time::{sleep, timeout};

use super::{uia::is_input_indicator, *};
use crate::{
    SaveAllErr, SavedEditorDocument,
    workbench::workflows::{
        AutoSave, SaveAllRun, SessionWorld, VerifiedSave, WorkbenchMutation, cancel_new_prompts,
        check_no_pending_mutation, is_workbench_notification,
    },
};

pub use editor::{EditorCloseOutcome, EditorCloseTarget};

const CLOSE_OBSERVATION: Duration = Duration::from_secs(8);
const CLOSE_ACTION: Duration = Duration::from_secs(8);
const CLOSE_EXIT: Duration = Duration::from_mins(2);

#[derive(Debug, Error)]
pub enum WorkbenchCloseErr {
    #[error(transparent)]
    Save(#[from] SaveAllErr),
}

/// A close attempt and any independently verified saves.
#[derive(Debug, Serialize)]
#[serde(tag = "state", rename_all = "snake_case")]
pub enum WorkbenchCloseOutcome {
    Exited {
        exit_code: i32,
        saved: Vec<SavedEditorDocument>,
        removed_auto_saves: Vec<String>,
    },
    Unresolved {
        saved: Vec<SavedEditorDocument>,
        reason: String,
        #[serde(skip_serializing_if = "Vec::is_empty")]
        pending_records: Vec<PathBuf>,
    },
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct SavedSessionExitReply {
    status: String,
    code: String,
    message: String,
    confirm_token: String,
    #[serde(with = "crate::IntBool")]
    dispatch_attempted: bool,
}

impl WorkbenchInspection<'_> {
    /// Save supported documents before requesting native graceful shutdown.
    /// Verify every covered file bundle again after exit.
    pub async fn close_after_save(&mut self) -> Result<WorkbenchCloseOutcome, WorkbenchCloseErr> {
        let pid = self.process_id();
        let created = self.process_creation();
        let mutation = WorkbenchMutation::acquire(pid, created).map_err(SaveAllErr::from)?;
        check_no_pending_mutation(pid, created).map_err(SaveAllErr::from)?;
        let uia = WorkbenchUia::for_inventory(pid).map_err(SaveAllErr::from)?;
        let mut verified = match self.save_all_reserved(&mutation, &uia).await? {
            SaveAllRun::Verified(verified) => verified,
            SaveAllRun::Unresolved {
                saved,
                reason,
                pending_records,
            } => {
                return Ok(WorkbenchCloseOutcome::Unresolved {
                    saved,
                    reason,
                    pending_records,
                });
            }
        };
        Ok(match self.exit_verified(&uia, &mut verified).await {
            Ok(removed_auto_saves) => WorkbenchCloseOutcome::Exited {
                exit_code: 0,
                saved: verified.saved,
                removed_auto_saves,
            },
            Err(reason) => WorkbenchCloseOutcome::Unresolved {
                saved: verified.saved,
                reason,
                pending_records: Vec::new(),
            },
        })
    }

    async fn exit_verified(
        &self,
        uia: &WorkbenchUia,
        verified: &mut VerifiedSave,
    ) -> Result<Vec<String>, String> {
        let close = verified.prepare_session(self, uia).await?;
        wait_for_saved_windows(uia, &close.manager, &close.editors).await?;
        verified.verify_files()?;
        self.check_endpoint().map_err(|err| err.to_string())?;
        check_no_pending_mutation(self.process_id(), self.process_creation())
            .map_err(|err| err.to_string())?;
        let watched = ProcessExitWatch::attach(self.process_id(), self.process_creation())
            .map_err(|err| format!("could not retain the exact Workbench process: {err}"))?;
        let mut events = uia.subscribe().map_err(|err| err.to_string())?;
        let token = format!(
            "{}-{}-{}",
            self.process_id(),
            self.process_creation(),
            close.generation
        );
        let dispatch = self
            .guarded_client()
            .call::<_, SavedSessionExitReply>(
                "EWC_Quit",
                json!({
                    "action":"exit-saved-session",
                    "confirmToken":token,
                    "expectedRuntimeGeneration":close.generation,
                    "expectedWorldPath":close.world.path(),
                    "expectedUnnamedWorld":close.world == SessionWorld::Unnamed,
                    "expectedPrefabEdit":close.world == SessionWorld::PrefabEdit,
                    "expectedResourceSlots":close.resource_slots,
                    "expectedResourceDocument":close.resource_document,
                }),
                Some(CLOSE_ACTION),
            )
            .await;
        let uncertain = match dispatch {
            Ok(reply) if reply.confirm_token != token => {
                return Err("the native exit acknowledgement changed identity".into());
            }
            Ok(reply)
                if reply.status == "ok" && reply.code.is_empty() && reply.dispatch_attempted =>
            {
                None
            }
            Ok(reply) => {
                return Err(format!(
                    "the native exit was refused ({}). {}",
                    reply.code, reply.message
                ));
            }
            Err(error) if error.outcome_uncertain() => Some(error.to_string()),
            Err(error) => return Err(error.to_string()),
        };
        let Ok(code) = timeout(CLOSE_EXIT, wait_for_exact_exit(&watched)).await else {
            let reason = uncertain.unwrap_or_else(|| {
                "the retained Workbench process did not exit before the deadline".into()
            });
            return Err(cancel_new_prompts(uia, &mut events, reason).await);
        };
        let code = code.map_err(|err| err.to_string())?;
        verified.verify_files().map_err(|err| {
            format!(
                "Workbench exited with code {code}. Could not verify the files after exit. {err}"
            )
        })?;
        if code != 0 {
            return Err(format!(
                "the retained Workbench process exited with code {code}"
            ));
        }
        while let Some(event) = events.try_next().map_err(|err| err.to_string())? {
            if matches!(event.event(), UiaEvent::ModalOpened(_)) {
                return Err("Workbench opened a prompt during File > Exit".into());
            }
        }
        Ok(verified.remove_auto_saves(self.project_root(), &AutoSave::ALL))
    }
}

pub(super) async fn wait_for_saved_windows(
    uia: &WorkbenchUia,
    root: &WindowSnapshot,
    editors: &[WindowSnapshot],
) -> Result<(), String> {
    let expected = std::iter::once(root).chain(editors);
    timeout(CLOSE_OBSERVATION, async {
        loop {
            let windows = uia.observe_windows().await.map_err(|err| err.to_string())?;
            if expected.clone().any(|window| !windows.contains(window)) {
                return Err("a verified Workbench window changed".into());
            }

            let mut notification = false;
            for window in windows.iter().filter(|window| !is_input_indicator(window)) {
                if expected.clone().any(|candidate| candidate == window) {
                    continue;
                }
                if !is_workbench_notification(window) {
                    return Err(format!(
                        "unexpected Workbench window '{}' after save verification",
                        window.title()
                    ));
                }
                notification = true;
            }
            if !notification {
                return Ok(());
            }
            sleep(Duration::from_millis(80)).await;
        }
    })
    .await
    .map_err(|_| "the verified Workbench window inventory did not settle".to_owned())?
}

async fn wait_for_exact_exit(watch: &ProcessExitWatch) -> io::Result<i32> {
    loop {
        if let Some(code) = watch.exit_code()? {
            return Ok(code);
        }
        sleep(Duration::from_millis(60)).await;
    }
}

/// One editor document whose state must be considered before a
/// ready-Workbench quit.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct QuitDocument {
    pub destination: Option<PathBuf>,
    pub kind: QuitDocumentKind,
    pub state: QuitDocumentState,
}

#[derive(Clone, Debug, Eq, PartialEq)]
pub enum QuitDocumentKind {
    World,
    Prefab,
    Unsupported(String),
}

#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub enum QuitDocumentState {
    Clean,
    VerifiedClean,
    PotentiallyDirty,
    Failed,
    Uncertain,
}

/// Whether the caller's document inventory covers every open editor.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub enum DocumentInventoryState {
    Complete,
    Incomplete,
}

#[derive(Debug, Error)]
pub enum QuitDispatchRequestErr {
    #[error("the tracked document inventory is incomplete")]
    IncompleteDocumentInventory,
    #[error("tracked document {index} has no destination and requires Save As")]
    UnnamedDocument { index: usize },
    #[error("tracked document {index} has unsupported kind '{kind}'")]
    UnsupportedDocument { index: usize, kind: String },
    #[error("tracked document {index} is not verified clean ({state:?})")]
    DocumentNotClean {
        index: usize,
        state: QuitDocumentState,
    },
    #[error("the quit confirmation token is empty or contains control characters")]
    InvalidConfirmToken,
    #[error("the quit deadline elapsed before dispatch")]
    Deadline,
}

/// Validated preconditions for a non-escalating ready-Workbench quit.
///
/// Constructed inside the client after establishing the session's close
/// preconditions. Callers cannot declare a document list sufficient to quit.
#[derive(Debug)]
pub struct QuitDispatchRequest<'a> {
    deadline: Instant,
    _documents: &'a [QuitDocument],
    confirm_token: &'a str,
}

#[cfg(test)]
impl<'a> QuitDispatchRequest<'a> {
    fn new(
        deadline: Instant,
        document_inventory: DocumentInventoryState,
        documents: &'a [QuitDocument],
        confirm_token: &'a str,
    ) -> Result<Self, QuitDispatchRequestErr> {
        if document_inventory != DocumentInventoryState::Complete {
            return Err(QuitDispatchRequestErr::IncompleteDocumentInventory);
        }
        for (index, document) in documents.iter().enumerate() {
            if document.destination.is_none() {
                return Err(QuitDispatchRequestErr::UnnamedDocument { index });
            }
            if let QuitDocumentKind::Unsupported(kind) = &document.kind {
                return Err(QuitDispatchRequestErr::UnsupportedDocument {
                    index,
                    kind: kind.clone(),
                });
            }
            if !matches!(
                document.state,
                QuitDocumentState::Clean | QuitDocumentState::VerifiedClean
            ) {
                return Err(QuitDispatchRequestErr::DocumentNotClean {
                    index,
                    state: document.state,
                });
            }
        }
        if confirm_token.is_empty() || confirm_token.chars().any(char::is_control) {
            return Err(QuitDispatchRequestErr::InvalidConfirmToken);
        }
        if deadline.saturating_duration_since(Instant::now()).is_zero() {
            return Err(QuitDispatchRequestErr::Deadline);
        }
        Ok(Self {
            deadline,
            _documents: documents,
            confirm_token,
        })
    }
}

#[derive(Debug, Error)]
pub enum WorkbenchQuitErr {
    #[error("the quit deadline elapsed before dispatch")]
    Deadline,
    #[error(transparent)]
    EndpointIdentity(#[from] EndpointIdentityErr),
    #[error(transparent)]
    Workbench(#[from] CallErr),
    #[error("Workbench quit echoed a different confirmation token")]
    ConfirmationMismatch,
    #[error("the retained process could not be inspected after quit dispatch: {diagnosis}")]
    ProcessUninspectable { diagnosis: String },
}

#[derive(Clone, Debug)]
pub struct WorkbenchQuitEvidence {
    pub response: Option<WbQuit>,
    pub dispatch: WorkbenchDispatchEvidence,
}

/// Result of the helper dispatch before the retained handle is reconciled.
#[derive(Debug)]
pub enum WorkbenchQuitDispatch {
    AwaitingExit {
        evidence: WorkbenchQuitEvidence,
    },
    CleanFailure {
        evidence: Option<WorkbenchQuitEvidence>,
        source: WorkbenchQuitErr,
    },
    CommittedButUnverified {
        evidence: WorkbenchQuitEvidence,
        source: WorkbenchQuitErr,
    },
    Unknown {
        evidence: Option<WorkbenchQuitEvidence>,
        source: WorkbenchQuitErr,
    },
}

impl WorkbenchQuitDispatch {
    #[must_use]
    pub const fn commit(&self) -> MutationCommit {
        match self {
            Self::AwaitingExit { .. } | Self::CommittedButUnverified { .. } => {
                MutationCommit::CommittedButUnverified
            }
            Self::CleanFailure { .. } => MutationCommit::CleanFailure,
            Self::Unknown { .. } => MutationCommit::Unknown,
        }
    }

    #[must_use]
    pub fn reconcile(self, process: QuitProcessObservation) -> WorkbenchQuitOutcome {
        let (evidence, dispatch_failure) = match self {
            Self::CleanFailure { evidence, source } => {
                return WorkbenchQuitOutcome::CleanFailure { evidence, source };
            }
            Self::AwaitingExit { evidence } => (Some(evidence), None),
            Self::CommittedButUnverified { evidence, source } => (Some(evidence), Some(source)),
            Self::Unknown { evidence, source } => (evidence, Some(source)),
        };
        match process {
            QuitProcessObservation::Exited { code } => {
                WorkbenchQuitOutcome::Exited { code, evidence }
            }
            QuitProcessObservation::StillRunning { waited } => match (evidence, dispatch_failure) {
                (Some(evidence), None) => {
                    WorkbenchQuitOutcome::GracefulTimedOut { waited, evidence }
                }
                (Some(evidence), Some(source)) => {
                    WorkbenchQuitOutcome::CommittedButUnverified { evidence, source }
                }
                (None, Some(source)) => WorkbenchQuitOutcome::Unknown {
                    evidence: None,
                    source,
                },
                #[expect(
                    clippy::unreachable,
                    reason = "a successful dispatch always carries evidence; the arm states that invariant"
                )]
                (None, None) => unreachable!("a successful dispatch always carries evidence"),
            },
            QuitProcessObservation::Uninspectable { diagnosis } => WorkbenchQuitOutcome::Unknown {
                evidence,
                source: WorkbenchQuitErr::ProcessUninspectable { diagnosis },
            },
        }
    }
}

/// Exact-handle observation made after quit dispatch by the process
/// custodian: the launcher's retained run on the boot path, or host
/// evidence by pid where the custodian holds one.
#[derive(Clone, Debug, Eq, PartialEq)]
pub enum QuitProcessObservation {
    Exited { code: Option<i32> },
    StillRunning { waited: Duration },
    Uninspectable { diagnosis: String },
}

/// Final ready-Workbench quit classification.
#[derive(Debug)]
pub enum WorkbenchQuitOutcome {
    Exited {
        code: Option<i32>,
        evidence: Option<WorkbenchQuitEvidence>,
    },
    GracefulTimedOut {
        waited: Duration,
        evidence: WorkbenchQuitEvidence,
    },
    CleanFailure {
        evidence: Option<WorkbenchQuitEvidence>,
        source: WorkbenchQuitErr,
    },
    CommittedButUnverified {
        evidence: WorkbenchQuitEvidence,
        source: WorkbenchQuitErr,
    },
    Unknown {
        evidence: Option<WorkbenchQuitEvidence>,
        source: WorkbenchQuitErr,
    },
}

impl WorkbenchQuitOutcome {
    #[must_use]
    pub const fn commit(&self) -> MutationCommit {
        match self {
            Self::Exited { .. } => MutationCommit::Committed,
            Self::GracefulTimedOut { .. } | Self::CommittedButUnverified { .. } => {
                MutationCommit::CommittedButUnverified
            }
            Self::CleanFailure { .. } => MutationCommit::CleanFailure,
            Self::Unknown { .. } => MutationCommit::Unknown,
        }
    }
}

impl Workbench {
    pub async fn quit(&self, request: QuitDispatchRequest<'_>) -> WorkbenchQuitDispatch {
        self.inner.dispatch_quit(request).await
    }
}

impl ProvenWorkbench {
    async fn dispatch_quit(&self, request: QuitDispatchRequest<'_>) -> WorkbenchQuitDispatch {
        if request
            .deadline
            .saturating_duration_since(Instant::now())
            .is_zero()
        {
            return WorkbenchQuitDispatch::CleanFailure {
                evidence: None,
                source: WorkbenchQuitErr::Deadline,
            };
        }
        let identity = self.identity();
        let client = self.client();
        let endpoint_before = match observe_endpoint_identity(client, identity) {
            Ok(observation) => observation,
            Err(source) => {
                return WorkbenchQuitDispatch::CleanFailure {
                    evidence: None,
                    source: source.into(),
                };
            }
        };
        let confirm_token = request.confirm_token.to_string();
        let result = WbQuit::try_quit(client, &confirm_token)
            .await
            .map(|response| (response, confirm_token));
        let (endpoint_after, endpoint_failure) = match observe_endpoint_identity(client, identity) {
            Ok(observation) if observation == endpoint_before => (Some(observation), None),
            Ok(observation) => (
                Some(observation),
                Some(EndpointIdentityErr::ChangedAcrossDispatch),
            ),
            Err(source) => (None, Some(source)),
        };
        let dispatch_evidence = WorkbenchDispatchEvidence {
            endpoint_before,
            endpoint_after,
        };
        match result {
            Ok((response, expected_token)) if response.confirm_token() == expected_token => {
                let evidence = WorkbenchQuitEvidence {
                    response: Some(response),
                    dispatch: dispatch_evidence,
                };
                if let Some(source) = endpoint_failure {
                    WorkbenchQuitDispatch::CommittedButUnverified {
                        evidence,
                        source: source.into(),
                    }
                } else {
                    WorkbenchQuitDispatch::AwaitingExit { evidence }
                }
            }
            Ok((response, _)) => WorkbenchQuitDispatch::CommittedButUnverified {
                evidence: WorkbenchQuitEvidence {
                    response: Some(response),
                    dispatch: dispatch_evidence,
                },
                source: endpoint_failure.map_or(
                    WorkbenchQuitErr::ConfirmationMismatch,
                    WorkbenchQuitErr::EndpointIdentity,
                ),
            },
            Err(source) => {
                let transport_unknown = source.outcome_uncertain();
                let workbench_source = WorkbenchQuitErr::Workbench(source);
                let unknown = transport_unknown || endpoint_failure.is_some();
                let source =
                    endpoint_failure.map_or(workbench_source, WorkbenchQuitErr::EndpointIdentity);
                let evidence = Some(WorkbenchQuitEvidence {
                    response: None,
                    dispatch: dispatch_evidence,
                });
                if unknown {
                    WorkbenchQuitDispatch::Unknown { evidence, source }
                } else {
                    WorkbenchQuitDispatch::CleanFailure { evidence, source }
                }
            }
        }
    }
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    reason = "quit tests fail fast while extracting validated fixture identities and results"
)]
mod tests {
    use std::num::{NonZeroU16, NonZeroU32};

    use super::*;

    fn fixture_identity() -> WorkbenchIdentity {
        WorkbenchIdentity::new(
            NonZeroU32::new(1).expect("nonzero fixture pid"),
            "00000000-0000-0000-0000-000000000001".to_string(),
        )
    }

    fn clear_dispatch_evidence() -> WorkbenchDispatchEvidence {
        let identity = fixture_identity();
        let endpoint = EndpointIdentityObservation {
            pid: identity.pid(),
            launch_id: identity.launch_id().to_string(),
            port: NonZeroU16::new(5775).expect("nonzero fixture port"),
        };
        WorkbenchDispatchEvidence {
            endpoint_before: endpoint.clone(),
            endpoint_after: Some(endpoint),
        }
    }

    #[test]
    fn quit_request_refuses_unsafe_document_states() {
        let dirty = [QuitDocument {
            destination: Some(PathBuf::from("Target.ent")),
            kind: QuitDocumentKind::World,
            state: QuitDocumentState::PotentiallyDirty,
        }];
        assert!(matches!(
            QuitDispatchRequest::new(
                Instant::now()
                    .checked_add(Duration::from_secs(1))
                    .expect("the fixture deadline fits in an Instant"),
                DocumentInventoryState::Complete,
                &dirty,
                "quit-1",
            ),
            Err(QuitDispatchRequestErr::DocumentNotClean {
                state: QuitDocumentState::PotentiallyDirty,
                ..
            })
        ));
    }

    #[test]
    fn exact_exit_can_reconcile_an_unknown_quit_dispatch() {
        let outcome = WorkbenchQuitDispatch::Unknown {
            evidence: None,
            source: WorkbenchQuitErr::Deadline,
        }
        .reconcile(QuitProcessObservation::Exited { code: Some(0) });
        assert!(matches!(
            &outcome,
            WorkbenchQuitOutcome::Exited { code: Some(0), .. }
        ));
        assert_eq!(outcome.commit(), MutationCommit::Committed);
    }

    #[test]
    fn acknowledged_quit_with_positive_liveness_is_a_non_escalating_timeout() {
        let outcome = WorkbenchQuitDispatch::AwaitingExit {
            evidence: WorkbenchQuitEvidence {
                response: Some(WbQuit::acknowledged("quit-1")),
                dispatch: clear_dispatch_evidence(),
            },
        }
        .reconcile(QuitProcessObservation::StillRunning {
            waited: Duration::from_secs(10),
        });
        assert!(matches!(
            &outcome,
            WorkbenchQuitOutcome::GracefulTimedOut { .. }
        ));
        assert_eq!(outcome.commit(), MutationCommit::CommittedButUnverified);
    }
}
