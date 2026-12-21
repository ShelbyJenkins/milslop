use std::{io, num::NonZeroI64, path::PathBuf, time::Duration};

use enfusion_logistics::launch::{EnginePath, runtime::host::workbench_uses_managed_manual_reload};
use serde::{Deserialize, Serialize};
use serde_json::json;
use thiserror::Error;
use tokio::time::{sleep, timeout};

use super::{quit::wait_for_saved_windows, *};
use crate::{
    SaveAllErr, SavedEditorDocument, ValidateScriptsResponse,
    primitives::{WbPing, uia::editors::AnimationEditor},
    workbench::workflows::{
        PreparedSession, SaveAllRun, SessionWorld, VerifiedSave, WorkbenchMutation,
        cancel_new_prompts, check_no_pending_mutation,
    },
};

const VALIDATION_BUDGET: Duration = Duration::from_mins(5);
const RELOAD_OBSERVATION: Duration = Duration::from_secs(25);
const REOPEN_OBSERVATION: Duration = Duration::from_secs(8);

impl crate::Workbench {
    /// Resolve native compiler diagnostics to loaded add-on GUIDs. A path shared by
    /// several add-ons has no unique owner unless the compiler qualified it.
    pub async fn script_error_owners(
        &self,
        errors: &[crate::ScriptDiagnostic],
    ) -> Result<Vec<Option<enfusion_logistics::ModId>>, crate::CallErr> {
        #[derive(Deserialize)]
        struct ScriptOwners {
            owners: Vec<String>,
        }
        let files: Vec<_> = errors
            .iter()
            .map(|error| {
                let file = error.file.replace('\\', "/");
                match error.addon.as_deref() {
                    Some(addon) if !addon.is_empty() && !file.starts_with('$') => {
                        format!("${addon}:{file}")
                    }
                    _ => file,
                }
            })
            .collect();
        let reply: ScriptOwners = self
            .client()
            .helper()
            .call_current("EWC_ScriptOwners", json!({"files": files}))
            .await?;
        if reply.owners.len() != errors.len() {
            return Err(crate::CallErr::InvalidHandlerResponse {
                api_func: "EWC_ScriptOwners".into(),
                reason: "expected one owner per diagnostic".into(),
            });
        }
        Ok(reply
            .owners
            .into_iter()
            .map(|owner| owner.parse().ok())
            .collect())
    }
}

#[derive(Debug, Error)]
pub enum ScriptReloadErr {
    #[error(transparent)]
    Save(#[from] SaveAllErr),
    #[error("could not check the Workbench's forced settings for script reload: {0}")]
    Settings(#[from] io::Error),
    #[error("script reload requires managed Workbench settings with AutoRebuildScripts=0")]
    ManualReloadRequired,
}

/// Native script validation and the observed result of a reload attempt.
#[derive(Debug, Serialize)]
#[serde(tag = "state", rename_all = "snake_case")]
pub enum ScriptReloadOutcome {
    Reloaded {
        previous_generation: NonZeroI64,
        generation: NonZeroI64,
        saved: Vec<SavedEditorDocument>,
        validation: ValidateScriptsResponse,
    },
    CompileFailed {
        saved: Vec<SavedEditorDocument>,
        validation: ValidateScriptsResponse,
    },
    Unresolved {
        reason: String,
        saved: Vec<SavedEditorDocument>,
        #[serde(skip_serializing_if = "Option::is_none")]
        validation: Option<ValidateScriptsResponse>,
        #[serde(skip_serializing_if = "Vec::is_empty")]
        pending_records: Vec<PathBuf>,
    },
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct ReloadGuardReply {
    runtime_generation: NonZeroI64,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct ModuleReply {
    module_type_err: i32,
    #[serde(with = "crate::IntBool")]
    native_return: bool,
}

impl WorkbenchInspection<'_> {
    /// Verify the session's saves, compile the saved scripts, and request
    /// native reload. A reload succeeds when the same Workbench has a new
    /// compatible helper generation and retains the verified editor state.
    pub async fn reload_scripts_after_save(
        &mut self,
        configuration: &str,
    ) -> Result<ScriptReloadOutcome, ScriptReloadErr> {
        let pid = self.process_id();
        let created = self.process_creation();
        let mutation = WorkbenchMutation::acquire(pid, created).map_err(SaveAllErr::from)?;
        check_no_pending_mutation(pid, created).map_err(SaveAllErr::from)?;
        self.check_reload_settings()?;
        let uia = WorkbenchUia::for_inventory(pid).map_err(SaveAllErr::from)?;
        let mut verified = match self.save_all_reserved(&mutation, &uia).await? {
            SaveAllRun::Verified(verified) => verified,
            SaveAllRun::Unresolved {
                reason,
                saved,
                pending_records,
            } => {
                return Ok(ScriptReloadOutcome::Unresolved {
                    reason,
                    saved,
                    validation: None,
                    pending_records,
                });
            }
        };
        let validation = match self
            .validate_scripts(configuration, VALIDATION_BUDGET)
            .await
        {
            Ok(validation) => validation,
            Err(error) => {
                return Ok(ScriptReloadOutcome::Unresolved {
                    reason: error.to_string(),
                    saved: verified.saved,
                    validation: None,
                    pending_records: Vec::new(),
                });
            }
        };
        if !validation.success || !validation.errors.is_empty() {
            return Ok(ScriptReloadOutcome::CompileFailed {
                saved: verified.saved,
                validation,
            });
        }
        Ok(
            match self.reload_verified_scripts(&uia, &mut verified).await {
                Ok((previous_generation, generation)) => ScriptReloadOutcome::Reloaded {
                    previous_generation,
                    generation,
                    saved: verified.saved,
                    validation,
                },
                Err(reason) => ScriptReloadOutcome::Unresolved {
                    reason,
                    saved: verified.saved,
                    validation: Some(validation),
                    pending_records: Vec::new(),
                },
            },
        )
    }

    fn check_reload_settings(&self) -> Result<(), ScriptReloadErr> {
        self.check_endpoint().map_err(SaveAllErr::from)?;
        if !workbench_uses_managed_manual_reload(self.process_id(), self.net_api_port())? {
            return Err(ScriptReloadErr::ManualReloadRequired);
        }
        Ok(())
    }

    async fn reload_verified_scripts(
        &self,
        uia: &WorkbenchUia,
        verified: &mut VerifiedSave,
    ) -> Result<(NonZeroI64, NonZeroI64), String> {
        let previous = verified.prepare_session(self, uia).await?;
        wait_for_saved_windows(uia, &previous.manager, &previous.editors).await?;
        verified.verify_files()?;
        check_no_pending_mutation(self.process_id(), self.process_creation())
            .map_err(|error| error.to_string())?;
        self.check_reload_settings()
            .map_err(|error| error.to_string())?;

        let mut opened = uia.subscribe().map_err(|err| err.to_string())?;
        let animation = previous
            .editors
            .iter()
            .find(|window| window.automation_id() == AnimationEditor::ROOT_AUTOMATION_ID);
        let Some(editor) = animation else {
            return match self.reload_prepared_scripts(uia, verified, &previous).await {
                Ok(generation) => Ok((previous.generation, generation)),
                Err(reason) => Err(cancel_new_prompts(uia, &mut opened, reason).await),
            };
        };
        // Workbench reloads no scripts while its Animation Editor is open, so
        // the saved editor is closed for the reload and opened again after it.
        let target = EditorCloseTarget::Animation;
        let closed = self.close_prepared_editor(uia, verified, target, editor, &previous);
        if let Err(reason) = closed.await {
            return Err(cancel_new_prompts(uia, &mut opened, reason).await);
        }
        let reloaded = match self.reload_beside_closed_editor(uia, verified).await {
            Ok(generation) => Ok((previous.generation, generation)),
            Err(reason) => Err(cancel_new_prompts(uia, &mut opened, reason).await),
        };
        let reopened = match self.reopen_animation_editor(uia, editor.title()).await {
            Ok(()) => return reloaded,
            Err(reason) => cancel_new_prompts(uia, &mut opened, reason).await,
        };
        Err(match reloaded {
            Ok((_, generation)) => format!(
                "the scripts reloaded as helper generation {generation}, and the Animation Editor did not open again: {reopened}"
            ),
            Err(reason) => format!("{reason}. The Animation Editor did not open again: {reopened}"),
        })
    }

    /// Reload once the client has closed one of the saved session's editors.
    async fn reload_beside_closed_editor(
        &self,
        uia: &WorkbenchUia,
        verified: &mut VerifiedSave,
    ) -> Result<NonZeroI64, String> {
        verified.observe_again(self, uia).await?;
        let previous = verified.prepare_session(self, uia).await?;
        wait_for_saved_windows(uia, &previous.manager, &previous.editors).await?;
        self.reload_prepared_scripts(uia, verified, &previous).await
    }

    /// Open the Animation Editor on the workspace its `title` named before
    /// the client closed it.
    async fn reopen_animation_editor(&self, uia: &WorkbenchUia, title: &str) -> Result<(), String> {
        let client = self.guarded_client();
        let module = EditorCloseTarget::Animation.native_module();
        let accepted = |reply: Result<ModuleReply, CallErr>, action: &str| match reply {
            Ok(reply) if reply.module_type_err == 0 && reply.native_return => Ok(()),
            Ok(_) => Err(format!(
                "Workbench refused to {action} the Animation Editor"
            )),
            Err(err) => Err(err.to_string()),
        };
        let opened = client.call("EWC_WbModOpen", json!({"moduleName": module}), None);
        accepted(opened.await, "open")?;
        // The title gives the workspace's path in the project.
        if let Some(workspace) = title.strip_prefix(AnimationEditor::TITLE_PREFIX) {
            let root = self
                .project_root()
                .canonicalize()
                .map_err(|err| err.to_string())?;
            let file = EnginePath::plain(&root.join(workspace)).replace('\\', "/");
            let resource = client
                .stock()
                .get_relative_path(&file)
                .await
                .map_err(|err| err.to_string())?
                .rel_path;
            let bound = client.call(
                "EWC_ModBind",
                json!({"moduleName": module, "resource": resource}),
                None,
            );
            accepted(bound.await, "load the workspace in")?;
        }
        timeout(REOPEN_OBSERVATION, async {
            loop {
                let windows = uia.observe_windows().await.map_err(|err| err.to_string())?;
                if windows.iter().any(|window| {
                    window.automation_id() == AnimationEditor::ROOT_AUTOMATION_ID
                        && window.title() == title
                }) {
                    return Ok(());
                }
                sleep(Duration::from_millis(120)).await;
            }
        })
        .await
        .map_err(|_| format!("no window shows '{title}'"))?
    }

    async fn reload_prepared_scripts(
        &self,
        uia: &WorkbenchUia,
        verified: &mut VerifiedSave,
        previous: &PreparedSession,
    ) -> Result<NonZeroI64, String> {
        let mut cursor = uia.subscribe().map_err(|err| err.to_string())?;
        let mut check_prompts = || {
            while let Some(event) = cursor.try_next().map_err(|err| err.to_string())? {
                if let UiaEvent::ModalOpened(modal) = event.event() {
                    return Err(format!(
                        "Workbench opened '{}' during script reload",
                        modal.window().title()
                    ));
                }
            }
            Ok(())
        };
        let client = self.guarded_client();
        let reply: ReloadGuardReply = client
            .helper()
            .call_unverified(
                "EWC_ScriptReload",
                json!({
                    "action": "verify-saved-session",
                    "expectedRuntimeGeneration": previous.generation,
                    "expectedWorldPath": previous.world.path(),
                    "expectedUnnamedWorld": previous.world == SessionWorld::Unnamed,
                    "expectedPrefabEdit": previous.world == SessionWorld::PrefabEdit,
                    "expectedResourceSlots": previous.resource_slots,
                    "expectedResourceDocument": previous.resource_document,
                }),
            )
            .await
            .map_err(|err| err.to_string())?;
        if reply.runtime_generation != previous.generation {
            return Err("the script reload guard returned a different helper generation".into());
        }
        check_prompts()?;

        let uncertain = match client.native().reload_scripts().await {
            Ok(()) => None,
            Err(error) if error.outcome_uncertain() => Some(error),
            Err(error) => return Err(error.to_string()),
        };
        let generation = timeout(RELOAD_OBSERVATION, async {
            loop {
                if !self.same_process() {
                    return Err("the original Workbench exited during script reload".to_owned());
                }
                check_prompts()?;
                if let Ok(Ok(ping)) =
                    timeout(Duration::from_secs(2), WbPing::try_ping(&client)).await
                    && ping.runtime_generation() != previous.generation
                {
                    return Ok(ping.runtime_generation());
                }
                sleep(Duration::from_millis(120)).await;
            }
        })
        .await
        .map_err(|_| {
            uncertain.as_ref().map_or_else(
                || "the same Workbench did not report a new helper generation".into(),
                |error| {
                    format!(
                        "the script reload reply and resulting generation are unresolved: {error}"
                    )
                },
            )
        })??;
        let after = verified
            .verify_reloaded_session(self, uia, generation)
            .await?;
        if after.world != previous.world {
            return Err("the World binding changed during script reload".into());
        }
        wait_for_saved_windows(uia, &after.manager, &after.editors).await?;
        verified.verify_files()?;
        check_prompts()?;
        self.check_endpoint().map_err(|err| err.to_string())?;
        Ok(generation)
    }
}
