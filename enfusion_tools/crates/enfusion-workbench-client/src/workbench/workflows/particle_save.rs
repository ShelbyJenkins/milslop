//! Save a dirty unnamed Particle effect through its attributed resource picker.

pub(super) mod attempt;
pub(super) mod destination;
mod status;

use std::{
    io,
    num::NonZeroU32,
    path::{Path, PathBuf},
    time::Duration,
};

use enfusion_logistics::launch::EnginePath;
use serde::{Deserialize, Serialize};
use serde_json::{Value, json};
use thiserror::Error;
use tokio::{
    sync::oneshot,
    task::JoinHandle,
    time::{Instant, sleep, timeout, timeout_at},
};

use crate::{
    CallErr, EditorEndpoint, EditorWatch, EditorWatchErr, InspectErr, ModalContext,
    ResourceFileDialog, TransportErr, UiaEventErr, UiaStartErr, WbClient, WindowObservationErr,
    WindowSnapshot, WorkbenchInspection, WorkbenchUia,
    primitives::{WbPing, uia::editors::ParticleEditor},
    workbench::{observe_windows_on_worker, runs_as_created},
};

use self::{attempt::Attempt, destination::Destination};
use super::{
    PromptCancelErr, WorkbenchMutation, WorkbenchMutationErr, cancel_new_prompts,
    is_workbench_notification,
};

pub use destination::DestinationErr;
pub use status::{ParticleSaveFiles, ParticleSavePicker, ParticleSaveStatus};

const PRT_SAVE: &str = "EWC_ParticleSave";
const DIRTY_UNNAMED: &str = "Particle Editor - Unnamed Effect*";
const PICKER_TITLE: &str = "Save particle effect";
const OBSERVATION_BUDGET: Duration = Duration::from_secs(4);
const SAVE_BUDGET: Duration = Duration::from_secs(20);
const CANCEL_BUDGET: Duration = Duration::from_secs(4);
const POLL_INTERVAL: Duration = Duration::from_millis(80);

#[derive(Debug, Error)]
pub enum ParticleSaveAsErr {
    #[error(transparent)]
    Mutation(#[from] WorkbenchMutationErr),
    #[error(transparent)]
    Inspection(#[from] InspectErr),
    #[error(transparent)]
    Destination(#[from] DestinationErr),
    #[error("Save As requires one visible Particle Editor with a dirty unnamed effect")]
    DirtyUnnamedRequired,
    #[error("a Workbench prompt is already active")]
    ExistingPrompt,
    #[error(transparent)]
    Prompt(#[from] PromptCancelErr),
    #[error("Workbench changed before the Save As request")]
    WorkbenchChanged,
    #[error("Workbench UI Automation did not report the editor before the deadline")]
    ObservationDeadline,
    #[error("a previous Particle save requires reconciliation. Pending record is {record}", record = .record.display())]
    AlreadyPending { record: PathBuf },
    #[error("a previous World save requires reconciliation; pending record is {record}", record = .record.display())]
    WorldPending { record: PathBuf },
    #[error("could not locate the local Workbench save record directory")]
    RecordDirectory,
    #[error("could not write the pending Workbench save record at {record}: {source}", record = .record.display())]
    Record {
        record: PathBuf,
        #[source]
        source: io::Error,
    },
    #[error("could not read the pending Workbench save record at {record}: {source}", record = .record.display())]
    ReadRecord {
        record: PathBuf,
        #[source]
        source: io::Error,
    },
    #[error("the pending Particle save record changed during observation")]
    RecordChanged,
    #[error(transparent)]
    Connection(#[from] CallErr),
    #[error(transparent)]
    UiaStart(#[from] UiaStartErr),
    #[error(transparent)]
    Window(#[from] WindowObservationErr),
    #[error(transparent)]
    Watch(#[from] EditorWatchErr),
    #[error(transparent)]
    Events(#[from] UiaEventErr),
}

#[derive(Debug, Serialize)]
#[serde(tag = "state", rename_all = "snake_case")]
pub enum ParticleSaveAsOutcome {
    Saved {
        destination: String,
        #[serde(skip_serializing_if = "Option::is_none")]
        settled_record: Option<PathBuf>,
    },
    Cancelled {
        reason: String,
        #[serde(skip_serializing_if = "Option::is_none")]
        settled_record: Option<PathBuf>,
    },
    Pending {
        record: PathBuf,
        reason: String,
    },
}

pub(super) enum ParticleSaveCompletion {
    Saved {
        destination: String,
        settled_record: Option<PathBuf>,
        fingerprint: [[u8; 32]; 2],
    },
    Cancelled {
        reason: String,
        settled_record: Option<PathBuf>,
    },
    Pending {
        record: PathBuf,
        reason: String,
    },
}

enum NativeDispatchErr {
    Unsent(CallErr),
    Unverified(&'static str),
}

#[derive(Deserialize)]
struct NativeEffectSave {
    #[serde(with = "crate::IntBool")]
    saved: bool,
}

pub(super) async fn save_particle_effect(client: &WbClient) -> Result<bool, CallErr> {
    let reply: NativeEffectSave = client
        .helper()
        .call_current(PRT_SAVE, json!({"action": "save", "path": ""}))
        .await?;
    Ok(reply.saved)
}

impl From<ParticleSaveCompletion> for ParticleSaveAsOutcome {
    fn from(completion: ParticleSaveCompletion) -> Self {
        match completion {
            ParticleSaveCompletion::Saved {
                destination,
                settled_record,
                ..
            } => Self::Saved {
                destination,
                settled_record,
            },
            ParticleSaveCompletion::Cancelled {
                reason,
                settled_record,
            } => Self::Cancelled {
                reason,
                settled_record,
            },
            ParticleSaveCompletion::Pending { record, reason } => Self::Pending { record, reason },
        }
    }
}

pub fn check_no_pending_save(pid: NonZeroU32, created: u64) -> Result<(), ParticleSaveAsErr> {
    Attempt::available_record(pid, created).map(|_| ())
}

pub fn check_no_pending_mutation(pid: NonZeroU32, created: u64) -> Result<(), ParticleSaveAsErr> {
    check_no_pending_save(pid, created)?;
    Attempt::available_world_record(pid, created).map(|_| ())
}

impl WorkbenchInspection<'_> {
    /// Save the selected process's dirty unnamed effect into a fresh project path.
    /// A pending outcome retains a record that blocks a repeat save on this process.
    pub async fn particle_save_as(
        &mut self,
        destination: &Path,
    ) -> Result<ParticleSaveAsOutcome, ParticleSaveAsErr> {
        let mutation = WorkbenchMutation::acquire(self.process_id(), self.process_creation())?;
        check_no_pending_mutation(self.process_id(), self.process_creation())?;
        let destination =
            Destination::resolve(self.project_root(), self.project_id(), destination)?;
        destination.verify_new_save_access()?;
        let uia = WorkbenchUia::start(self.process_id())?;
        let mut opened = uia.subscribe()?;
        let mut outcome = self
            .save_prepared_particle(&uia, &destination, None, None, &mutation)
            .await?
            .into();
        if let ParticleSaveAsOutcome::Pending { reason, .. }
        | ParticleSaveAsOutcome::Cancelled { reason, .. } = &mut outcome
        {
            *reason = cancel_new_prompts(&uia, &mut opened, std::mem::take(reason)).await;
        }
        Ok(outcome)
    }

    pub(super) async fn save_prepared_particle(
        &self,
        uia: &WorkbenchUia,
        destination: &Destination,
        expected_editor: Option<&WindowSnapshot>,
        expected_world: Option<&WindowSnapshot>,
        _mutation: &WorkbenchMutation,
    ) -> Result<ParticleSaveCompletion, ParticleSaveAsErr> {
        let pid = self.process_id();
        let created = self.process_creation();
        if uia.process_id() != pid {
            return Err(ParticleSaveAsErr::WorkbenchChanged);
        }
        let record = Attempt::available_record(pid, created)?;
        destination.verify_new_save_access()?;
        let client = self.guarded_client();
        WbPing::try_ping(&client).await?;

        let initial = timeout(OBSERVATION_BUDGET, uia.observe_windows())
            .await
            .map_err(|_| ParticleSaveAsErr::ObservationDeadline)??;
        let editor = particle_window(&initial)
            .filter(|editor| editor.title() == DIRTY_UNNAMED && !editor.runtime_id().is_empty())
            .ok_or(ParticleSaveAsErr::DirtyUnnamedRequired)?;
        if expected_editor.is_some_and(|expected| editor != expected)
            || expected_world.is_some_and(|expected| !initial.contains(expected))
        {
            return Err(ParticleSaveAsErr::WorkbenchChanged);
        }
        if initial
            .iter()
            .any(|window| !window.enabled() || super::is_workbench_prompt(window))
        {
            return Err(ParticleSaveAsErr::ExistingPrompt);
        }
        let endpoint = EditorEndpoint::new(uia, editor.handle())
            .map_err(|_| ParticleSaveAsErr::WorkbenchChanged)?;
        let watch = EditorWatch::new(uia, editor.handle())?;
        let mut context = watch.context()?;
        if !self.same_process() {
            return Err(ParticleSaveAsErr::WorkbenchChanged);
        }
        destination.verify_new_save_access()?;

        let deadline = Instant::now()
            .checked_add(SAVE_BUDGET)
            .ok_or(ParticleSaveAsErr::ObservationDeadline)?;
        let attempt = Attempt::begin(record, pid, created, destination.path())?;
        let native = if endpoint.permits_private_particle_save(created) {
            if let Err(err) = endpoint
                .open_particle_save_inactive(editor.clone(), created, deadline.into_std())
                .await
            {
                let reason = err.to_string();
                return Ok(if err.may_have_posted() {
                    pending(attempt, reason)
                } else {
                    ParticleSaveCompletion::Cancelled {
                        reason,
                        settled_record: attempt.settle(),
                    }
                });
            }
            None
        } else {
            match trigger_native_save(client, deadline).await {
                Ok(native) => Some(native),
                Err(NativeDispatchErr::Unsent(source)) => {
                    return match attempt.settle() {
                        None => Err(source.into()),
                        Some(record) => Ok(ParticleSaveCompletion::Pending {
                            record,
                            reason: source.to_string(),
                        }),
                    };
                }
                Err(NativeDispatchErr::Unverified(reason)) => {
                    return Ok(pending(attempt, reason));
                }
            }
        };

        let operation = ParticleSave {
            inspection: self,
            destination,
            uia,
            initial: &initial,
            editor,
            deadline,
        };
        let result = match operation.wait_for_picker(&mut context).await {
            Ok(picker) => operation.resolve_picker(picker).await,
            Err(reason) => Err(reason),
        };
        if let Some(native) = native {
            native.abort();
        }
        Ok(match result {
            Ok(Finished::Saved(fingerprint)) => ParticleSaveCompletion::Saved {
                destination: EnginePath::plain(destination.path()),
                settled_record: attempt.settle(),
                fingerprint,
            },
            Ok(Finished::Cancelled(reason)) => ParticleSaveCompletion::Cancelled {
                reason,
                settled_record: attempt.settle(),
            },
            Err(reason) => pending(attempt, reason),
        })
    }
}

async fn trigger_native_save(
    client: WbClient,
    deadline: Instant,
) -> Result<JoinHandle<Result<Value, CallErr>>, NativeDispatchErr> {
    let (sent, dispatched) = oneshot::channel();
    let mut native = tokio::spawn(async move {
        client
            .call_raw_with_flush(PRT_SAVE, json!({"action":"save", "path":""}), None, sent)
            .await
    });
    let reason = match timeout_at(deadline, dispatched).await {
        Ok(Ok(())) => return Ok(native),
        Ok(Err(_)) => {
            if let Ok(Ok(Err(source))) = timeout_at(deadline, &mut native).await
                && definitely_not_sent(&source)
            {
                return Err(NativeDispatchErr::Unsent(source));
            }
            "the native save could not be attributed to a flushed request"
        }
        Err(_) => "the native save did not prove dispatch before the deadline",
    };
    native.abort();
    Err(NativeDispatchErr::Unverified(reason))
}

enum Finished {
    Saved([[u8; 32]; 2]),
    Cancelled(String),
}

/// Why a picker was not accepted.
struct Refusal {
    reason: String,
    /// The destination holds files this save did not write.
    occupied: bool,
}

impl From<String> for Refusal {
    fn from(reason: String) -> Self {
        Self {
            reason,
            occupied: false,
        }
    }
}

struct ParticleSave<'a, 'c> {
    inspection: &'a WorkbenchInspection<'c>,
    destination: &'a Destination,
    uia: &'a WorkbenchUia,
    initial: &'a [WindowSnapshot],
    editor: &'a WindowSnapshot,
    deadline: Instant,
}

impl ParticleSave<'_, '_> {
    async fn resolve_picker(&self, picker: ResourceFileDialog) -> Result<Finished, String> {
        let target = picker.event().window().clone();
        if let Err(refusal) = self.fill_picker(&picker, &target).await {
            // Nothing was accepted, so Cancel leaves the effect unsaved. It gets
            // its own budget because the refusal may be the elapsed deadline.
            let closing = Self {
                deadline: Instant::now()
                    .checked_add(CANCEL_BUDGET)
                    .map_or(self.deadline, |end| self.deadline.max(end)),
                ..*self
            };
            let cancelled = async {
                closing
                    .step(picker.cancel_before(closing.deadline.into_std()))
                    .await?;
                closing.observe_cancel(&target, refusal.occupied).await
            };
            return match cancelled.await {
                Ok(()) => Ok(Finished::Cancelled(refusal.reason)),
                Err(error) => Err(format!("{}. {error}", refusal.reason)),
            };
        }
        let project = self.inspection.project_id();
        let filename = self.destination.picker_filename();
        let deadline = self.deadline.into_std();

        // The picker may complete before the native socket returns, or before
        // UI Automation reports that the invocation completed.
        let pid = self.inspection.process_id();
        let created = self.inspection.process_creation();
        let destination = self.destination.clone();
        let initial = self.initial.to_vec();
        let editor = self.editor.clone();
        let expected_picker = target.clone();
        let action = self
            .step(
                picker.accept_before(project, filename, deadline, move |automation| {
                    let windows =
                        observe_windows_on_worker(automation, pid).map_err(|e| e.to_string())?;
                    require_observed_windows(
                        &windows,
                        &initial,
                        &expected_picker,
                        SaveObservation::BeforeAccept,
                    )?;
                    require_active_picker(&windows, &editor, &expected_picker)?;
                    if !runs_as_created(pid, created) {
                        return Err("the Workbench process changed before accepting Save As".into());
                    }
                    destination
                        .verify_new_save_access()
                        .map_err(|e| e.to_string())
                }),
            )
            .await;
        self.observe_save(&target, action.err()).await
    }

    /// Point the picker at the destination, leaving it open and unaccepted.
    async fn fill_picker(
        &self,
        picker: &ResourceFileDialog,
        target: &WindowSnapshot,
    ) -> Result<(), Refusal> {
        self.require_active_picker(target).await?;
        let deadline = self.deadline.into_std();
        self.step(picker.select_project(self.inspection.project_id(), deadline))
            .await?;
        self.step(picker.set_file_name_before(self.destination.picker_filename(), deadline))
            .await?;
        self.require_active_picker(target).await?;
        self.destination
            .verify_new_save_access()
            .map_err(|error| Refusal {
                occupied: matches!(error, DestinationErr::Occupied { .. }),
                reason: error.to_string(),
            })
    }

    async fn wait_for_picker(
        &self,
        context: &mut ModalContext<'_>,
    ) -> Result<ResourceFileDialog, String> {
        loop {
            if !self.inspection.same_process() {
                return Err("the Workbench process changed while opening the picker".into());
            }
            self.uia
                .request_window_refresh()
                .map_err(|e| e.to_string())?;
            if let Some(caught) = context.try_any_modal().map_err(|e| e.to_string())? {
                let window = caught.event().window();
                if window.title() != PICKER_TITLE
                    || window.owner() != Some(self.editor.handle())
                    || caught.event().related_editors() != [self.editor.handle()]
                    || self
                        .initial
                        .iter()
                        .any(|previous| previous.handle() == window.handle())
                {
                    return Err(format!(
                        "Workbench opened an unexpected prompt: {}",
                        window.title()
                    ));
                }
                return caught
                    .into_resource_file_dialog()
                    .map_err(|e| e.to_string());
            }
            self.pause().await?;
        }
    }

    async fn require_active_picker(&self, picker: &WindowSnapshot) -> Result<(), String> {
        let windows = self.windows(picker, SaveObservation::BeforeAccept).await?;
        require_active_picker(&windows, self.editor, picker)
    }

    async fn observe_save(
        &self,
        picker: &WindowSnapshot,
        action_error: Option<String>,
    ) -> Result<Finished, String> {
        loop {
            let windows = self.windows(picker, SaveObservation::AfterAccept).await?;
            let editor = self.require_editor(&windows)?;
            if !windows.iter().any(|window| same_window(window, picker))
                && editor.enabled()
                && editor.title() == self.destination.expected_clean_title()
                && let Some(fingerprint) = self
                    .destination
                    .saved_fingerprint()
                    .map_err(|e| e.to_string())?
            {
                return Ok(Finished::Saved(fingerprint));
            }
            self.pause()
                .await
                .map_err(|reason| action_error.clone().unwrap_or(reason))?;
        }
    }

    /// The picker is gone, the same editor is enabled with its effect still
    /// dirty and unnamed, and the destination is free. Other windows do not
    /// change that, so they are left to the caller.
    async fn observe_cancel(&self, picker: &WindowSnapshot, occupied: bool) -> Result<(), String> {
        loop {
            let windows = self.windows(picker, SaveObservation::AfterCancel).await?;
            let editor = self.require_editor(&windows)?;
            if editor.enabled()
                && editor.title() == DIRTY_UNNAMED
                && !windows.iter().any(|window| same_window(window, picker))
                && (occupied || self.destination.verify_available().is_ok())
            {
                return Ok(());
            }
            self.pause().await?;
        }
    }

    async fn windows(
        &self,
        picker: &WindowSnapshot,
        stage: SaveObservation,
    ) -> Result<Vec<WindowSnapshot>, String> {
        let windows = loop {
            match timeout_at(self.deadline, self.uia.observe_windows()).await {
                Ok(Ok(windows)) => break windows,
                // A picker can disappear between native enumeration and UIA capture.
                Ok(Err(WindowObservationErr::Capture { window, .. }))
                    if window == picker.handle()
                        || !matches!(stage, SaveObservation::BeforeAccept) =>
                {
                    self.pause().await?;
                }
                Ok(Err(error)) => return Err(error.to_string()),
                Err(_) => return Err("the Workbench Save As deadline elapsed".into()),
            }
        };
        if !self.inspection.same_process() {
            return Err("the Workbench process changed before Save As could settle".into());
        }
        if !matches!(stage, SaveObservation::AfterCancel) {
            require_observed_windows(&windows, self.initial, picker, stage)?;
        }
        Ok(windows)
    }

    fn require_editor<'a>(
        &self,
        windows: &'a [WindowSnapshot],
    ) -> Result<&'a WindowSnapshot, String> {
        particle_window(windows)
            .filter(|window| same_window(window, self.editor))
            .ok_or_else(|| {
                "the original Particle Editor is no longer the sole observed editor".into()
            })
    }

    async fn step<T, E: std::fmt::Display>(
        &self,
        action: impl Future<Output = Result<T, E>>,
    ) -> Result<T, String> {
        timeout_at(self.deadline, action)
            .await
            .map_err(|_| String::from("the Workbench Save As deadline elapsed"))?
            .map_err(|e| e.to_string())
    }

    async fn pause(&self) -> Result<(), String> {
        timeout_at(self.deadline, sleep(POLL_INTERVAL))
            .await
            .map_err(|_| {
                "the Workbench Save As outcome could not be verified before the deadline".into()
            })
    }
}

#[derive(Clone, Copy)]
enum SaveObservation {
    BeforeAccept,
    AfterAccept,
    AfterCancel,
}

fn require_active_picker(
    windows: &[WindowSnapshot],
    editor: &WindowSnapshot,
    picker: &WindowSnapshot,
) -> Result<(), String> {
    let is_original_dirty = particle_window(windows)
        .is_some_and(|window| same_window(window, editor) && window.title() == DIRTY_UNNAMED);
    if !is_original_dirty
        || !windows.iter().any(|window| {
            same_window(window, picker)
                && window.title() == PICKER_TITLE
                && window.owner() == Some(editor.handle())
        })
    {
        return Err("the original dirty effect or its Save As picker changed".into());
    }
    Ok(())
}

fn require_observed_windows(
    windows: &[WindowSnapshot],
    initial: &[WindowSnapshot],
    picker: &WindowSnapshot,
    stage: SaveObservation,
) -> Result<(), String> {
    if let Some(window) = windows.iter().find(|window| {
        if same_window(window, picker)
            || (matches!(stage, SaveObservation::AfterAccept) && is_workbench_notification(window))
        {
            return false;
        }
        super::is_workbench_prompt(window)
            || !initial.iter().any(|previous| same_window(window, previous))
    }) {
        return Err(format!(
            "an unexpected Workbench window appeared during Save As: '{}' ({}; {})",
            window.title(),
            window.automation_id(),
            window.class_name(),
        ));
    }
    Ok(())
}

fn particle_window(windows: &[WindowSnapshot]) -> Option<&WindowSnapshot> {
    let mut windows = windows
        .iter()
        .filter(|window| window.automation_id() == ParticleEditor::ROOT_AUTOMATION_ID);
    let editor = windows.next()?;
    windows.next().is_none().then_some(editor)
}

fn same_window(current: &WindowSnapshot, observed: &WindowSnapshot) -> bool {
    current.handle() == observed.handle()
        && current.process_id() == observed.process_id()
        && current.runtime_id() == observed.runtime_id()
        && current.automation_id() == observed.automation_id()
}

pub(super) const fn definitely_not_sent(error: &CallErr) -> bool {
    matches!(
        error,
        CallErr::EndpointIdentityBefore { .. }
            | CallErr::Transport(
                TransportErr::ConnectFailed { .. }
                    | TransportErr::ConnectTimedOut { .. }
                    | TransportErr::OutboundFrameTooLarge { .. }
            )
    )
}

fn pending(attempt: Attempt, reason: impl Into<String>) -> ParticleSaveCompletion {
    ParticleSaveCompletion::Pending {
        record: attempt.into_record(),
        reason: reason.into(),
    }
}
