//! The path every Workbench change runs through.
//!
//! An operation implements [`Change`]: what it requires, its one helper call
//! and its own check of the result. [`WorkbenchInspection::change`] runs the
//! rest: the reservation, the pending-save and prompt checks, the call under
//! a prompt watch and the outcome.

use std::{num::NonZeroI64, pin::pin, time::Duration};

use serde::{Serialize, de::DeserializeOwned};
use thiserror::Error;
use tokio::time::timeout;

use enfusion_logistics::launch::EnginePath;

use crate::{
    CallErr, CaughtModal, InspectErr, ParticleSaveAsErr, UiaEventErr, UiaStartErr,
    WindowObservationErr, WindowSnapshot, WorkbenchInspection, WorkbenchMutationErr, WorkbenchUia,
    primitives::{WbPing, uia::modals::PromptAnswer},
    workbench::workflows::{
        WorkbenchMutation, check_no_pending_mutation, is_workbench_prompt, new_prompt_notes,
    },
};

const WINDOW_BUDGET: Duration = Duration::from_secs(4);
// Full-screen Play can spend tens of seconds servicing the ordinary UIA checks.
const PLAY_WINDOW_BUDGET: Duration = Duration::from_mins(2);
const PROMPT_POLL: Duration = Duration::from_millis(250);
const RESOURCE_MANAGER: &str = "Arma4WorkbenchApp.ResourceManagerMain";

/// A failure before the change was sent. Workbench was not changed.
#[derive(Debug, Error)]
pub enum ChangeErr {
    #[error(transparent)]
    Reservation(#[from] WorkbenchMutationErr),
    #[error(transparent)]
    PendingSave(#[from] ParticleSaveAsErr),
    #[error(transparent)]
    Inspect(#[from] InspectErr),
    #[error(transparent)]
    Call(#[from] CallErr),
    #[error(transparent)]
    UiaStart(#[from] UiaStartErr),
    #[error(transparent)]
    Events(#[from] UiaEventErr),
    #[error("Workbench's windows could not be observed, so a prompt would go unseen")]
    Unobserved,
    #[error("the Workbench prompt '{title}' is open")]
    Prompt { title: String },
    #[error("a Workbench window is blocked")]
    Blocked,
}

/// How a change ended.
#[derive(Debug, Serialize)]
#[serde(untagged)]
pub enum Outcome<D> {
    /// The operation's own account of the verified result.
    Done(D),
    NotDone(NotDone),
}

impl<D> Outcome<D> {
    #[must_use]
    pub const fn is_done(&self) -> bool {
        matches!(self, Self::Done(_))
    }
}

#[derive(Debug, Serialize)]
#[serde(tag = "state", rename_all = "snake_case")]
pub enum NotDone {
    /// Workbench refused before it changed anything.
    Refused { code: String, message: String },
    /// Workbench may have changed. `reason` says what was not established.
    Unresolved { reason: String },
}

/// What must hold in Workbench before a change is sent. Each needs the
/// helper add-on.
#[derive(Clone, Copy, Debug)]
pub enum Requires {
    /// Edit mode or Play.
    Helper,
    /// Outside Play.
    Editing,
    Playing,
    /// Outside Play, with a World open for editing in the World Editor.
    WorldEdit,
}

impl Requires {
    async fn check(
        self,
        inspection: &WorkbenchInspection<'_>,
    ) -> Result<Result<Facts, NotDone>, ChangeErr> {
        let refused = |code: &str, message: &str| {
            Ok(Err(NotDone::Refused {
                code: code.into(),
                message: message.into(),
            }))
        };
        let ping = match WbPing::try_ping(&inspection.guarded_client()).await {
            Ok(ping) => ping,
            Err(CallErr::Rejected { code, message, .. }) => {
                return refused(&code.unwrap_or_default(), &message);
            }
            Err(error) => return Err(error.into()),
        };
        match (self, ping.mode() == "game") {
            (Self::Editing | Self::WorldEdit, true) => {
                return refused("playing", "Workbench is in Play");
            }
            (Self::Playing, false) => return refused("not-playing", "Workbench is not in Play"),
            (Self::Helper | Self::Editing | Self::WorldEdit, false)
            | (Self::Helper | Self::Playing, true) => {}
        }
        let world_path = if matches!(self, Self::WorldEdit) {
            let binding = inspection.guarded_client().helper().world_binding().await?;
            if !binding.has_world_editor || !binding.has_api {
                return refused("world-editor-unavailable", "the World Editor is not open");
            }
            if !binding.has_world {
                return refused("no-world", "no World is open in the World Editor");
            }
            if binding.is_prefab_edit_mode {
                return refused(
                    "prefab-edit-mode",
                    "the World Editor is in prefab edit mode",
                );
            }
            binding.editor_world_path
        } else {
            String::new()
        };
        Ok(Ok(Facts {
            generation: ping.runtime_generation(),
            project_id: inspection.project_id().to_owned(),
            project_file: EnginePath::plain(inspection.project_file()).replace('\\', "/"),
            world_path,
        }))
    }
}

/// What the path established while it checked [`Requires`].
#[derive(Debug)]
pub struct Facts {
    generation: NonZeroI64,
    project_id: String,
    project_file: String,
    world_path: String,
}

impl Facts {
    /// The helper generation a guarded handler must still be running as.
    #[must_use]
    pub const fn generation(&self) -> NonZeroI64 {
        self.generation
    }

    #[must_use]
    pub fn project_id(&self) -> &str {
        &self.project_id
    }

    /// The selected `.gproj` in the spelling Workbench compares.
    #[must_use]
    pub fn project_file(&self) -> &str {
        &self.project_file
    }

    /// The World that [`Requires::WorldEdit`] found open. An unnamed World
    /// has an empty path.
    #[must_use]
    pub fn world_path(&self) -> &str {
        &self.world_path
    }
}

/// What the path does when Workbench opens a prompt during the call.
pub trait PromptPolicy<C: ?Sized>: sealed::Sealed {
    /// The prompts the call for `change` opens. The path answers each once.
    fn answers(_change: &C) -> Vec<PromptAnswer> {
        Vec::new()
    }
}

/// The operation opens no prompt. One that opens anyway is cancelled when
/// Cancel is known to keep unsaved work, and the change ends unresolved.
#[derive(Debug)]
pub struct NoPrompt;

impl<C: ?Sized> PromptPolicy<C> for NoPrompt {}

/// The operation's call can open known prompts, which the path answers.
/// Every other prompt is treated as under [`NoPrompt`].
#[derive(Debug)]
pub struct AnswersPrompt;

/// The result of [`Change::prepare`].
#[derive(Debug)]
pub enum Planned<P, D> {
    Send(P),
    /// The result is known without sending the change.
    Already(D),
    /// A read the change starts from was refused. Nothing is sent.
    NotDone(NotDone),
}

/// One change to a Workbench session.
pub trait Change: Sync {
    /// The helper handler that performs the change.
    const HANDLER: &'static str;
    const REQUIRES: Requires;

    type Prompts: PromptPolicy<Self>;
    type Request: Serialize + Send;
    type Reply: DeserializeOwned + Send + Sync;
    /// What `prepare` established for the request and the later check.
    type Plan: Send + Sync;
    type Done: Serialize + Send;
    /// A refusal of the caller's input.
    type Err: From<ChangeErr> + Send;

    /// The longest the call may take before its reply is lost. `None` keeps
    /// the transport's default.
    fn call_budget(&self) -> Option<Duration> {
        None
    }

    /// The longest `verify` may take before the change ends unresolved.
    fn verify_budget(&self) -> Duration {
        Duration::from_secs(30)
    }

    /// Check the caller's input and the state the change starts from.
    fn prepare(
        &self,
        evidence: &Evidence<'_>,
    ) -> impl Future<Output = Result<Planned<Self::Plan, Self::Done>, Self::Err>> + Send;

    fn request(&self, plan: &Self::Plan, facts: &Facts) -> Self::Request;

    /// Establish the result from evidence other than the reply, which is
    /// `None` when it was lost. `Err` says what was not established.
    fn verify(
        &self,
        plan: &Self::Plan,
        evidence: &Evidence<'_>,
        reply: Option<&Self::Reply>,
    ) -> impl Future<Output = Result<Self::Done, String>> + Send;
}

/// One read through a helper handler.
pub trait Read: Sync {
    const HANDLER: &'static str;

    type Request: Serialize + Send;
    type Reply: DeserializeOwned + Send;

    fn request(&self) -> Self::Request;
}

/// Read access to the Workbench and its windows for an operation's checks.
#[derive(Debug)]
pub struct Evidence<'a> {
    inspection: &'a WorkbenchInspection<'a>,
    uia: &'a WorkbenchUia,
}

impl Evidence<'_> {
    pub(in crate::workbench) const fn inspection(&self) -> &WorkbenchInspection<'_> {
        self.inspection
    }

    pub(in crate::workbench) const fn uia(&self) -> &WorkbenchUia {
        self.uia
    }

    pub async fn windows(&self) -> Result<Vec<WindowSnapshot>, WindowObservationErr> {
        self.uia.observe_windows().await
    }

    pub async fn read<R: Read>(&self, read: &R) -> Result<Outcome<R::Reply>, CallErr> {
        self.inspection.read(read).await
    }

    /// Answer the prompt `expected` describes when Workbench has it open, and
    /// wait for it to close.
    pub async fn answer(&self, expected: &PromptAnswer) -> Result<bool, String> {
        // Queue behind a refresh so the journal holds the prompts open right now.
        if self.uia.request_window_refresh().is_ok() {
            let _ = self.uia.run(|_| ()).await;
        }
        let records = self.uia.recorded_events().map_err(|err| err.to_string())?;
        // The journal also holds prompts that have closed.
        let Ok(open) = self.windows().await else {
            return Ok(false);
        };
        for record in records.into_iter().rev() {
            let Some(caught) = CaughtModal::from_record(self.uia, record) else {
                continue;
            };
            let prompt = caught.event().window().handle();
            if open.iter().all(|window| window.handle() != prompt) {
                continue;
            }
            if !caught
                .answer(expected)
                .await
                .map_err(|err| err.to_string())?
            {
                continue;
            }
            let closed = timeout(WINDOW_BUDGET, async {
                loop {
                    if let Ok(windows) = self.windows().await
                        && windows.iter().all(|window| window.handle() != prompt)
                    {
                        break;
                    }
                    tokio::time::sleep(PROMPT_POLL).await;
                }
            });
            return match closed.await {
                Ok(()) => Ok(true),
                Err(_) => Err(format!(
                    "the Workbench prompt '{}' stayed open after '{}'",
                    expected.title, expected.button
                )),
            };
        }
        Ok(false)
    }

    /// Workbench's windows are visible from this desktop and none is a
    /// prompt or blocked by one.
    async fn require_unblocked(&self, budget: Duration) -> Result<(), ChangeErr> {
        let Ok(Ok(windows)) = timeout(budget, self.windows()).await else {
            return Err(ChangeErr::Unobserved);
        };
        if let Some(prompt) = windows.iter().find(|window| is_workbench_prompt(window)) {
            return Err(ChangeErr::Prompt {
                title: prompt.title().to_owned(),
            });
        }
        if !windows.iter().all(WindowSnapshot::enabled) {
            return Err(ChangeErr::Blocked);
        }
        if !windows
            .iter()
            .any(|window| window.automation_id() == RESOURCE_MANAGER)
        {
            return Err(ChangeErr::Unobserved);
        }
        Ok(())
    }
}

enum Sent<R> {
    Replied(R),
    /// The handler may have run.
    Lost(CallErr),
    NotDone(NotDone),
}

impl WorkbenchInspection<'_> {
    /// Ask the current helper for `read`. A helper refusal is an outcome.
    pub(crate) async fn read<R: Read>(&self, read: &R) -> Result<Outcome<R::Reply>, CallErr> {
        let client = self.guarded_client();
        match client
            .helper()
            .call_current(R::HANDLER, read.request())
            .await
        {
            Ok(reply) => Ok(Outcome::Done(reply)),
            Err(CallErr::Rejected { code, message, .. }) => {
                Ok(Outcome::NotDone(NotDone::Refused {
                    code: code.unwrap_or_default(),
                    message,
                }))
            }
            Err(error) => Err(error),
        }
    }

    /// Run `change` through every step of the path.
    pub(crate) async fn change<C: Change>(&self, change: &C) -> Result<Outcome<C::Done>, C::Err> {
        let pid = self.process_id();
        let created = self.process_creation();
        let _reserved = WorkbenchMutation::acquire(pid, created).map_err(ChangeErr::from)?;
        check_no_pending_mutation(pid, created).map_err(ChangeErr::from)?;
        let (uia, window_budget) = match C::REQUIRES {
            Requires::Playing => (
                WorkbenchUia::start_with_timeout(pid, PLAY_WINDOW_BUDGET),
                PLAY_WINDOW_BUDGET,
            ),
            _ => (WorkbenchUia::start(pid), WINDOW_BUDGET),
        };
        let uia = uia.map_err(ChangeErr::from)?;
        let evidence = Evidence {
            inspection: self,
            uia: &uia,
        };
        evidence.require_unblocked(window_budget).await?;
        let facts = match C::REQUIRES.check(self).await? {
            Ok(facts) => facts,
            Err(refused) => return Ok(Outcome::NotDone(refused)),
        };
        let plan = match change.prepare(&evidence).await? {
            Planned::Send(plan) => plan,
            Planned::Already(done) => return Ok(Outcome::Done(done)),
            Planned::NotDone(ended) => return Ok(Outcome::NotDone(ended)),
        };
        evidence.require_unblocked(window_budget).await?;
        check_no_pending_mutation(pid, created).map_err(ChangeErr::from)?;

        let unresolved = |reason| Ok(Outcome::NotDone(NotDone::Unresolved { reason }));
        let request = change.request(&plan, &facts);
        let (reply, lost) = match self
            .send::<C>(
                &uia,
                request,
                C::Prompts::answers(change),
                change.call_budget(),
            )
            .await?
        {
            Sent::Replied(reply) => (Some(reply), None),
            Sent::Lost(error) => (None, Some(error)),
            Sent::NotDone(ended) => return Ok(Outcome::NotDone(ended)),
        };
        let checked = timeout(
            change.verify_budget(),
            change.verify(&plan, &evidence, reply.as_ref()),
        )
        .await
        .unwrap_or_else(|_| Err("the result was not established in time".into()));
        match (checked, lost, self.check_endpoint()) {
            (Ok(done), _, Ok(())) => Ok(Outcome::Done(done)),
            (Ok(_), _, Err(error)) => unresolved(error.to_string()),
            (Err(reason), Some(lost), _) => unresolved(format!("{reason}. {lost}")),
            (Err(reason), None, _) => unresolved(reason),
        }
    }

    /// Send the operation's call and treat every prompt that opens with it.
    async fn send<C: Change>(
        &self,
        uia: &WorkbenchUia,
        request: C::Request,
        mut answers: Vec<PromptAnswer>,
        budget: Option<Duration>,
    ) -> Result<Sent<C::Reply>, ChangeErr> {
        let mut opened = uia.subscribe()?;
        let client = self.guarded_client();
        let helper = client.helper();
        let mut call =
            pin!(helper.call_unverified_within::<_, C::Reply>(C::HANDLER, request, budget));
        let prompted = |notes: Vec<String>| {
            Sent::NotDone(NotDone::Unresolved {
                reason: format!("{}: {}", C::HANDLER, notes.join(". ")),
            })
        };
        let reply = loop {
            if let Ok(reply) = timeout(PROMPT_POLL, call.as_mut()).await {
                break reply;
            }
            // A prompt that closed by itself leaves no note.
            let notes = new_prompt_notes(uia, &mut opened, &mut answers).await;
            if !notes.is_empty() {
                return Ok(prompted(notes));
            }
        };
        let notes = new_prompt_notes(uia, &mut opened, &mut answers).await;
        if !notes.is_empty() {
            return Ok(prompted(notes));
        }
        match reply {
            Ok(reply) => Ok(Sent::Replied(reply)),
            Err(CallErr::Rejected { code, message, .. }) => Ok(Sent::NotDone(NotDone::Refused {
                code: code.unwrap_or_default(),
                message,
            })),
            Err(error) if error.outcome_uncertain() => Ok(Sent::Lost(error)),
            Err(error) => Err(error.into()),
        }
    }
}

#[cfg(feature = "test-fixtures")]
impl WorkbenchInspection<'_> {
    /// Run a live fixture's change through the path.
    pub async fn fixture_change<C: Change<Prompts = NoPrompt>>(
        &self,
        change: &C,
    ) -> Result<Outcome<C::Done>, C::Err> {
        self.change(change).await
    }
}

mod sealed {
    pub trait Sealed {}

    impl Sealed for super::NoPrompt {}
    impl Sealed for super::AnswersPrompt {}
}
