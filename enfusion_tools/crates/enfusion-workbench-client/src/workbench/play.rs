//! Play in the World Editor after verified saves, and the return to edit mode.

use std::{future::ready, path::PathBuf, time::Duration};

use serde::{Deserialize, Serialize};
use serde_json::{Value, json};
use tokio::time::{sleep, timeout};

use super::{quit::wait_for_saved_windows, *};
use crate::{
    SaveAllErr, SavedEditorDocument,
    workbench::{
        operation::{Change, ChangeErr, Evidence, Facts, NoPrompt, Outcome, Planned, Requires},
        workflows::{
            PreparedSession, SaveAllRun, VerifiedSave, WorkbenchMutation, cancel_new_prompts,
            check_no_pending_mutation, observe_settled_editors,
        },
    },
};

const PLAY_OBSERVATION: Duration = Duration::from_mins(2);
const STOP_OBSERVATION: Duration = Duration::from_mins(2);

/// A Play attempt and any independently verified saves.
#[derive(Debug, Serialize)]
#[serde(tag = "state", rename_all = "snake_case")]
pub enum PlayOutcome {
    Playing {
        /// The world file the game reports.
        world: String,
        saved: Vec<SavedEditorDocument>,
    },
    Unresolved {
        reason: String,
        saved: Vec<SavedEditorDocument>,
        #[serde(skip_serializing_if = "Vec::is_empty")]
        pending_records: Vec<PathBuf>,
    },
}

/// The verified return from Play to edit mode.
#[derive(Debug, Serialize)]
#[serde(tag = "state", rename_all = "snake_case")]
pub enum PlayStopped {
    Stopped,
}

struct StopPlay;

impl Change for StopPlay {
    const HANDLER: &'static str = "EWC_PlayMode";
    const REQUIRES: Requires = Requires::Playing;

    type Prompts = NoPrompt;
    type Request = Value;
    type Reply = Value;
    type Plan = ();
    type Done = PlayStopped;
    type Err = ChangeErr;

    fn prepare(
        &self,
        _: &Evidence<'_>,
    ) -> impl Future<Output = Result<Planned<(), PlayStopped>, ChangeErr>> + Send {
        ready(Ok(Planned::Send(())))
    }

    fn request(&self, (): &(), _: &Facts) -> Value {
        json!({"action": "stop"})
    }

    /// `verify` ends its own wait first, naming the step that did not finish.
    fn verify_budget(&self) -> Duration {
        STOP_OBSERVATION.saturating_add(Duration::from_secs(5))
    }

    // The switch takes effect after the reply. Workbench then reloads the
    // World, and a full-screen Play window stays open until it has.
    async fn verify(
        &self,
        (): &(),
        evidence: &Evidence<'_>,
        _: Option<&Value>,
    ) -> Result<PlayStopped, String> {
        let inspection = evidence.inspection();
        let client = inspection.guarded_client();
        let mut pending = "Workbench did not leave Play";
        timeout(STOP_OBSERVATION, async {
            loop {
                if !inspection.same_process() {
                    return Err("the original Workbench exited while leaving Play".to_owned());
                }
                let binding = timeout(
                    Duration::from_secs(2),
                    client
                        .helper()
                        .call_current::<_, EditModeBinding>("EWC_WorldBinding", ()),
                )
                .await;
                if let Ok(Ok(binding)) = binding
                    && !binding.in_play_mode
                {
                    // The reloading World holds at most its first entity until
                    // the others are created together.
                    if binding.world_entities < binding.editor_entities.min(2) {
                        pending = "the World did not finish loading";
                    } else if observe_settled_editors(evidence.uia()).await.is_ok() {
                        return Ok(PlayStopped::Stopped);
                    } else {
                        pending = "the editor windows did not settle";
                    }
                }
                sleep(Duration::from_millis(120)).await;
            }
        })
        .await
        .map_err(|_| pending.to_owned())?
    }
}

/// The `EWC_WorldBinding` fields that show the return to edit mode.
#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct EditModeBinding {
    #[serde(with = "crate::IntBool")]
    in_play_mode: bool,
    world_entities: u32,
    editor_entities: u32,
}

impl WorkbenchInspection<'_> {
    /// Verify the session's saves, then start Play in the named World.
    pub async fn play_after_save(&mut self, full_screen: bool) -> Result<PlayOutcome, SaveAllErr> {
        let unresolved = |reason, saved, pending_records| PlayOutcome::Unresolved {
            reason,
            saved,
            pending_records,
        };
        let pid = self.process_id();
        let created = self.process_creation();
        let mutation = WorkbenchMutation::acquire(pid, created)?;
        check_no_pending_mutation(pid, created)?;
        match self.in_play().await {
            Ok(false) => {}
            Ok(true) => {
                return Ok(unresolved(
                    "Workbench is already in Play".into(),
                    Vec::new(),
                    Vec::new(),
                ));
            }
            Err(reason) => return Ok(unresolved(reason, Vec::new(), Vec::new())),
        }
        let uia = WorkbenchUia::start(pid)?;
        let mut verified = match self.save_all_reserved(&mutation, &uia).await? {
            SaveAllRun::Verified(verified) => verified,
            SaveAllRun::Unresolved {
                reason,
                saved,
                pending_records,
            } => return Ok(unresolved(reason, saved, pending_records)),
        };
        Ok(
            match self.play_verified(&uia, &mut verified, full_screen).await {
                Ok(world) => PlayOutcome::Playing {
                    world,
                    saved: verified.saved,
                },
                Err(reason) => unresolved(reason, verified.saved, Vec::new()),
            },
        )
    }

    /// Return from Play to edit mode. Nothing is saved first.
    pub async fn stop_play(&self) -> Result<Outcome<PlayStopped>, ChangeErr> {
        self.change(&StopPlay).await
    }

    async fn in_play(&self) -> Result<bool, String> {
        let binding = self.guarded_client().helper().world_binding().await;
        binding
            .map(|binding| binding.in_play_mode)
            .map_err(|err| err.to_string())
    }

    async fn play_verified(
        &self,
        uia: &WorkbenchUia,
        verified: &mut VerifiedSave,
        full_screen: bool,
    ) -> Result<String, String> {
        let session = verified.prepare_session(self, uia).await?;
        if session.world.path().is_empty() {
            return Err("Play requires a named World in the World Editor".into());
        }
        wait_for_saved_windows(uia, &session.manager, &session.editors).await?;
        verified.verify_files()?;
        check_no_pending_mutation(self.process_id(), self.process_creation())
            .map_err(|err| err.to_string())?;
        self.check_endpoint().map_err(|err| err.to_string())?;

        let mut opened = uia.subscribe().map_err(|err| err.to_string())?;
        match self.enter_play(uia, &session, full_screen).await {
            Ok(world) => {
                verified.verify_files()?;
                Ok(world)
            }
            Err(reason) => Err(cancel_new_prompts(uia, &mut opened, reason).await),
        }
    }

    async fn enter_play(
        &self,
        uia: &WorkbenchUia,
        session: &PreparedSession,
        full_screen: bool,
    ) -> Result<String, String> {
        let mut cursor = uia.subscribe().map_err(|err| err.to_string())?;
        let client = self.guarded_client();
        let dispatch = client
            .helper()
            .call_unverified::<_, Value>(
                "EWC_PlayMode",
                json!({
                    "action": "play-saved-session",
                    "fullScreen": full_screen,
                    "expectedRuntimeGeneration": session.generation,
                    "expectedWorldPath": session.world.path(),
                    "expectedResourceSlots": session.resource_slots,
                    "expectedResourceDocument": session.resource_document,
                }),
            )
            .await;
        let uncertain = match dispatch {
            Ok(_) => None,
            Err(error) if error.outcome_uncertain() => Some(error),
            Err(error) => return Err(error.to_string()),
        };
        let world = timeout(PLAY_OBSERVATION, async {
            loop {
                if !self.same_process() {
                    return Err("the original Workbench exited while entering Play".to_owned());
                }
                while let Some(event) = cursor.try_next().map_err(|err| err.to_string())? {
                    if let UiaEvent::ModalOpened(modal) = event.event() {
                        return Err(format!(
                            "Workbench opened '{}' while entering Play",
                            modal.window().title()
                        ));
                    }
                }
                if let Ok(Ok(binding)) =
                    timeout(Duration::from_secs(2), client.helper().world_binding()).await
                    && binding.in_play_mode
                {
                    if binding.editor_world_path != session.world.path() {
                        return Err("the World binding changed while entering Play".into());
                    }
                    return Ok(binding.game_world_file);
                }
                sleep(Duration::from_millis(120)).await;
            }
        })
        .await
        .map_err(|_| {
            uncertain.as_ref().map_or_else(
                || "Workbench did not enter Play".into(),
                |error| format!("the Play reply and the resulting mode are unresolved: {error}"),
            )
        })??;
        self.check_endpoint().map_err(|err| err.to_string())?;
        Ok(world)
    }
}
