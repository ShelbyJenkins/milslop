use super::*;

use windows_sys::Win32::{Foundation::HWND, UI::WindowsAndMessaging::IsWindow};

use crate::{
    EditorInventoryTarget,
    primitives::{WbPing, uia::editors::ParticleEditor},
    workbench::workflows::{PreparedSession, cancel_new_prompts},
};

#[derive(Clone, Copy, Debug, PartialEq, Eq, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum EditorCloseTarget {
    World,
    Particle,
    Animation,
    Audio,
    Behavior,
    Localization,
    ProceduralAnimation,
    Script,
}

impl EditorCloseTarget {
    const fn automation_id(self) -> &'static str {
        match self {
            Self::World => EditorInventoryTarget::World.root(),
            Self::Particle => ParticleEditor::ROOT_AUTOMATION_ID,
            Self::Animation => EditorInventoryTarget::Animation.root(),
            Self::Audio => EditorInventoryTarget::Audio.root(),
            Self::Behavior => EditorInventoryTarget::Behavior.root(),
            Self::Localization => EditorInventoryTarget::Localization.root(),
            Self::ProceduralAnimation => EditorInventoryTarget::ProceduralAnimation.root(),
            Self::Script => EditorInventoryTarget::Script.root(),
        }
    }

    pub(in crate::workbench) const fn native_module(self) -> &'static str {
        match self {
            Self::World => "WorldEditor",
            Self::Particle => "ParticleEditor",
            Self::Animation => "AnimEditor",
            Self::Audio => "AudioEditor",
            Self::Behavior => "BehaviorEditor",
            Self::Localization => "LocalizationEditor",
            Self::ProceduralAnimation => "ProcAnimEditor",
            Self::Script => "ScriptEditor",
        }
    }
}

/// The observed outcome of an editor close that runs Save All first.
#[derive(Debug, Serialize)]
#[serde(tag = "state", rename_all = "snake_case")]
pub enum EditorCloseOutcome {
    Closed {
        editor: EditorCloseTarget,
        saved: Vec<SavedEditorDocument>,
        removed_auto_saves: Vec<String>,
    },
    Unresolved {
        editor: EditorCloseTarget,
        saved: Vec<SavedEditorDocument>,
        reason: String,
        #[serde(skip_serializing_if = "Vec::is_empty")]
        pending_records: Vec<PathBuf>,
    },
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct CloseModuleReply {
    module_type_err: i32,
    #[serde(with = "crate::IntBool")]
    native_return: bool,
}

impl WorkbenchInspection<'_> {
    /// Save the observed documents and close only the selected editor.
    /// Check the same running Workbench and its file bundles after the close.
    pub async fn close_editor_after_save(
        &mut self,
        editor: EditorCloseTarget,
    ) -> Result<EditorCloseOutcome, WorkbenchCloseErr> {
        let unresolved = |saved, reason, pending_records| EditorCloseOutcome::Unresolved {
            editor,
            saved,
            reason,
            pending_records,
        };
        let (pid, created) = (self.process_id(), self.process_creation());
        let mutation = WorkbenchMutation::acquire(pid, created).map_err(SaveAllErr::from)?;
        check_no_pending_mutation(pid, created).map_err(SaveAllErr::from)?;
        let uia = WorkbenchUia::for_inventory(pid).map_err(SaveAllErr::from)?;
        let windows = match timeout(CLOSE_OBSERVATION, uia.observe_windows()).await {
            Ok(Ok(windows)) => windows,
            Ok(Err(error)) => return Ok(unresolved(Vec::new(), error.to_string(), Vec::new())),
            Err(_) => {
                return Ok(unresolved(
                    Vec::new(),
                    "editor observation timed out".into(),
                    Vec::new(),
                ));
            }
        };
        let mut matches = windows
            .iter()
            .filter(|window| window.automation_id() == editor.automation_id());
        let Some(original) = matches.next().filter(|window| {
            window.enabled() && !window.runtime_id().is_empty() && matches.next().is_none()
        }) else {
            return Ok(unresolved(
                Vec::new(),
                "the requested editor is unavailable".into(),
                Vec::new(),
            ));
        };

        let mut verified = match self.save_all_reserved(&mutation, &uia).await? {
            SaveAllRun::Verified(verified) => verified,
            SaveAllRun::Unresolved {
                saved,
                reason,
                pending_records,
            } => {
                return Ok(unresolved(saved, reason, pending_records));
            }
        };
        Ok(
            match self
                .close_verified_editor(&uia, &mut verified, editor, original)
                .await
            {
                Ok(removed_auto_saves) => EditorCloseOutcome::Closed {
                    editor,
                    saved: verified.saved,
                    removed_auto_saves,
                },
                Err(reason) => unresolved(verified.saved, reason, Vec::new()),
            },
        )
    }

    async fn close_verified_editor(
        &self,
        uia: &WorkbenchUia,
        verified: &mut VerifiedSave,
        editor: EditorCloseTarget,
        original: &WindowSnapshot,
    ) -> Result<Vec<String>, String> {
        let prepared = verified.prepare_session(self, uia).await?;
        let root = &prepared.manager;
        let editors = &prepared.editors;
        let target = editors
            .iter()
            .find(|window| {
                window.automation_id() == editor.automation_id()
                    && window.handle() == original.handle()
                    && window.runtime_id() == original.runtime_id()
                    && window.class_name() == original.class_name()
                    && window.framework_id() == original.framework_id()
            })
            .ok_or("the requested editor changed during Save All")?;
        wait_for_saved_windows(uia, root, editors).await?;
        verified.verify_files()?;
        self.check_endpoint().map_err(|err| err.to_string())?;
        check_no_pending_mutation(self.process_id(), self.process_creation())
            .map_err(|err| err.to_string())?;
        let _watch = EditorWatch::new(uia, target.handle()).map_err(|err| err.to_string())?;
        let mut events = uia.subscribe().map_err(|err| err.to_string())?;
        if let Err(reason) = self
            .close_prepared_editor(uia, verified, editor, target, &prepared)
            .await
        {
            return Err(cancel_new_prompts(uia, &mut events, reason).await);
        }
        while let Some(event) = events.try_next().map_err(|err| err.to_string())? {
            if matches!(event.event(), UiaEvent::ModalOpened(_)) {
                return Err("Workbench opened a prompt during editor close".into());
            }
        }
        let kind = match editor {
            EditorCloseTarget::Particle => AutoSave::Effect,
            EditorCloseTarget::Behavior => AutoSave::Tree,
            EditorCloseTarget::World => AutoSave::World,
            EditorCloseTarget::Animation
            | EditorCloseTarget::Audio
            | EditorCloseTarget::Localization
            | EditorCloseTarget::ProceduralAnimation
            | EditorCloseTarget::Script => return Ok(Vec::new()),
        };
        Ok(verified.remove_auto_saves(self.project_root(), &[kind]))
    }

    pub(in crate::workbench) async fn close_prepared_editor(
        &self,
        uia: &WorkbenchUia,
        verified: &VerifiedSave,
        editor: EditorCloseTarget,
        target: &WindowSnapshot,
        prepared: &PreparedSession,
    ) -> Result<(), String> {
        let root = &prepared.manager;
        let editors = &prepared.editors;
        let client = self.guarded_client();
        let reply = timeout(
            CLOSE_ACTION,
            client.call::<_, CloseModuleReply>(
                "EWC_WbModClose",
                json!({"moduleName": editor.native_module()}),
                Some(CLOSE_ACTION),
            ),
        )
        .await;
        let diagnostic = match reply {
            Ok(Ok(reply)) if reply.module_type_err != 0 => {
                return Err(format!(
                    "Workbench refused the native editor type ({})",
                    reply.module_type_err
                ));
            }
            Ok(Ok(reply)) if reply.native_return => None,
            Ok(Ok(_)) => Some("Workbench reported a failed editor close".to_owned()),
            Ok(Err(err)) => Some(err.to_string()),
            Err(_) => Some("the native editor close reply timed out".to_owned()),
        };
        wait_for_editor_closed(uia, target, root, editors)
            .await
            .map_err(|observed| match diagnostic {
                Some(reply) => format!("{reply}. {observed}"),
                None => observed,
            })?;
        let current = WbPing::try_ping(&client)
            .await
            .map_err(|err| err.to_string())?;
        if current.runtime_generation() != prepared.generation {
            return Err(format!(
                "the Workbench helper generation changed from {} to {} during editor close",
                prepared.generation,
                current.runtime_generation()
            ));
        }
        if editor == EditorCloseTarget::World
            && client
                .native()
                .is_world_editor_running()
                .await
                .map_err(|err| err.to_string())?
                .is_running
        {
            return Err("the native World API still reports an open editor".into());
        }
        self.loaded_projects()
            .await
            .map_err(|err| err.to_string())?;
        wait_for_editor_closed(uia, target, root, editors).await?;
        verified.verify_files()
    }
}

#[expect(
    clippy::as_conversions,
    reason = "the stored window handle is an opaque Win32 pointer"
)]
async fn wait_for_editor_closed(
    uia: &WorkbenchUia,
    target: &WindowSnapshot,
    root: &WindowSnapshot,
    editors: &[WindowSnapshot],
) -> Result<(), String> {
    let others = std::iter::once(root).chain(editors.iter().filter(|window| *window != target));
    timeout(CLOSE_OBSERVATION, async {
        loop {
            let windows = match uia.observe_windows().await {
                Ok(windows) => windows,
                Err(WindowObservationErr::Capture { window, .. }) if window == target.handle() => {
                    // A close can destroy the exact target between enumeration and capture.
                    sleep(Duration::from_millis(80)).await;
                    continue;
                }
                Err(err) => return Err(err.to_string()),
            };
            if others.clone().any(|window| !windows.contains(window))
                || windows.iter().any(|window| {
                    window != target
                        && !others.clone().any(|other| other == window)
                        && !is_input_indicator(window)
                        && !is_workbench_notification(window)
                })
            {
                return Err(
                    "the Workbench windows changed unexpectedly during editor close".into(),
                );
            }
            // The native module object can outlive its window.
            // SAFETY: IsWindow only probes the captured opaque handle.
            let destroyed = unsafe { IsWindow(target.handle().as_raw() as HWND) == 0 };
            if !windows.contains(target) && destroyed {
                return Ok(());
            }
            sleep(Duration::from_millis(80)).await;
        }
    })
    .await
    .map_err(|_| "the original editor window did not close before the deadline".to_owned())?
}
