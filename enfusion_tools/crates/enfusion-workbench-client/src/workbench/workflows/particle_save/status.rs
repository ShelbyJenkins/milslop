//! enfusion-workbench-client - Pending Particle save observations
//! ==============================================================
//!
//! Read the pending record without contacting a NET API blocked by a picker.

use std::{
    num::NonZeroU32,
    path::{Path, PathBuf},
};

use enfusion_logistics::launch::EnginePath;
use serde::Serialize;

use super::{
    Attempt, DIRTY_UNNAMED, Destination, DestinationErr, OBSERVATION_BUDGET, PICKER_TITLE,
    ParticleSaveAsErr, attempt::RegisteredEffect, particle_window,
};
use crate::{
    ParticleEditorStatus, ParticleObservationIssue, WbClient, WindowSnapshot,
    primitives::uia::editors::ParticleEditor,
    workbench::{
        WindowProbeErr, observe_windows_once,
        workflows::settle::{Judged, SaveEvidence, SettledSave, judge},
    },
};

/// Current evidence for a pending record. An unresolved record still governs
/// retries.
#[derive(Debug, Serialize)]
#[serde(tag = "state", rename_all = "snake_case")]
pub enum ParticleSaveStatus {
    NoPending,
    /// The editor and the files agreed, so the record was removed.
    Settled {
        destination: String,
        outcome: SettledSave,
    },
    Unresolved {
        record: PathBuf,
        destination: String,
        files: ParticleSaveFiles,
        editor: ParticleEditorStatus,
        picker: ParticleSavePicker,
        reason: String,
    },
}

#[derive(Clone, Copy, Debug, Eq, PartialEq, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum ParticleSaveFiles {
    Absent,
    Incomplete,
    Unchanged,
    MatchingBundle,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum ParticleSavePicker {
    Absent,
    Attributed,
    OtherPrompt,
    Inconclusive,
}

#[derive(PartialEq)]
struct Evidence<'a> {
    files: ParticleSaveFiles,
    editor: ParticleEditorStatus,
    picker: ParticleSavePicker,
    /// The title of a clean editor bound to the destination.
    clean_title: &'a str,
    /// The record is for an effect that had no file yet.
    fresh: bool,
}

impl<'a> Evidence<'a> {
    async fn observe(
        pid: NonZeroU32,
        destination: &'a Destination,
        bound: Option<&RegisteredEffect>,
    ) -> Result<Self, ParticleSaveAsErr> {
        let (editor, picker) = observe_picker(pid).await;
        let files = if let Some(bound) = bound {
            match destination.registered_fingerprint(&bound.resource)? {
                Some(current) if current == bound.fingerprints => ParticleSaveFiles::Unchanged,
                Some(current) if current[1] == bound.fingerprints[1] => {
                    destination.verify_no_layers()?;
                    ParticleSaveFiles::MatchingBundle
                }
                _ if destination.files_present()? => ParticleSaveFiles::Incomplete,
                _ => ParticleSaveFiles::Absent,
            }
        } else if destination.saved()? {
            ParticleSaveFiles::MatchingBundle
        } else if destination.files_present()? {
            ParticleSaveFiles::Incomplete
        } else {
            ParticleSaveFiles::Absent
        };
        Ok(Self {
            files,
            editor,
            picker,
            clean_title: destination.expected_clean_title(),
            fresh: bound.is_none(),
        })
    }

    fn shows_destination(&self, resource_path: &str) -> bool {
        self.clean_title
            .strip_prefix(ParticleEditor::TITLE_PREFIX)
            .is_some_and(|label| label == resource_path)
    }
}

impl SaveEvidence for Evidence<'_> {
    fn has_prompt(&self) -> bool {
        matches!(
            self.picker,
            ParticleSavePicker::Attributed | ParticleSavePicker::OtherPrompt
        )
    }

    fn verdict(&self) -> Result<SettledSave, String> {
        use ParticleEditorStatus::{Bound, Closed, Unnamed};
        use ParticleSaveFiles::{Absent, MatchingBundle, Unchanged};

        match self.picker {
            ParticleSavePicker::Absent => {}
            ParticleSavePicker::Attributed => {
                return Err("the Save As picker is still open".into());
            }
            ParticleSavePicker::OtherPrompt => {
                return Err("another Workbench prompt is open".into());
            }
            ParticleSavePicker::Inconclusive => {
                return Err("the Workbench windows could not be observed".into());
            }
        }
        // A closed editor holds no unsaved changes, so the files decide alone.
        match (self.files, &self.editor) {
            (MatchingBundle, Closed) => Ok(SettledSave::Saved),
            (Unchanged, Closed) => Ok(SettledSave::NotSaved),
            (
                MatchingBundle,
                Bound {
                    resource_path,
                    dirty: false,
                },
            ) if self.shows_destination(resource_path) => Ok(SettledSave::Saved),
            (Absent, Unnamed { dirty: true } | Closed) if self.fresh => Ok(SettledSave::NotSaved),
            (
                Unchanged,
                Bound {
                    resource_path,
                    dirty: true,
                },
            ) if self.shows_destination(resource_path) => Ok(SettledSave::NotSaved),
            _ => Err("the editor and the destination files do not show the same outcome".into()),
        }
    }
}

impl WbClient {
    /// Inspect a pending Particle save using host process and project evidence,
    /// and remove its record once the outcome is certain. Works while a picker
    /// blocks NET API replies.
    pub async fn particle_save_status(
        &self,
        pid: NonZeroU32,
        project_id: &str,
        project_file: &Path,
    ) -> Result<ParticleSaveStatus, ParticleSaveAsErr> {
        let (inspection, _, _) = self.inspect_project_host(pid, project_id, project_file)?;
        let created = inspection.process_creation();
        let Some(pending) = Attempt::read(pid, created)? else {
            return Ok(ParticleSaveStatus::NoPending);
        };
        let destination =
            Destination::resolve(inspection.project_root(), project_id, &pending.destination)?;
        let plain = EnginePath::plain(destination.path());
        if pending.destination != Path::new(&plain) {
            return Err(DestinationErr::ParentChanged {
                path: pending.destination,
            }
            .into());
        }
        let Judged { evidence, verdict } = judge(pid, created, || {
            Evidence::observe(pid, &destination, pending.bound.as_ref())
        })
        .await?;

        inspection.check_endpoint()?;
        if Attempt::read(pid, created)?.as_ref() != Some(&pending) {
            return Err(ParticleSaveAsErr::RecordChanged);
        }
        let reason = match verdict {
            Ok((outcome, _reserved)) if Attempt::remove(&pending.record) => {
                return Ok(ParticleSaveStatus::Settled {
                    destination: plain,
                    outcome,
                });
            }
            Ok(_) => "the record could not be removed".into(),
            Err(reason) => reason,
        };
        Ok(ParticleSaveStatus::Unresolved {
            record: pending.record,
            destination: plain,
            files: evidence.files,
            editor: evidence.editor,
            picker: evidence.picker,
            reason,
        })
    }
}

async fn observe_picker(pid: NonZeroU32) -> (ParticleEditorStatus, ParticleSavePicker) {
    let inconclusive = |reason| {
        (
            ParticleEditorStatus::Inconclusive { reason },
            ParticleSavePicker::Inconclusive,
        )
    };
    let windows = match observe_windows_once(pid, OBSERVATION_BUDGET).await {
        Ok(windows) => windows,
        Err(WindowProbeErr::Busy) => {
            return inconclusive(ParticleObservationIssue::ObservationBusy);
        }
        Err(WindowProbeErr::TimedOut) => {
            return inconclusive(ParticleObservationIssue::ObservationTimedOut);
        }
        Err(WindowProbeErr::Unavailable) => {
            return inconclusive(ParticleObservationIssue::ObservationFailed);
        }
    };
    let editor = ParticleEditorStatus::from_windows(&windows);
    if matches!(editor, ParticleEditorStatus::Inconclusive { .. }) {
        return (editor, ParticleSavePicker::Inconclusive);
    }
    let mut prompts = windows
        .iter()
        .filter(|window| crate::workbench::workflows::is_workbench_prompt(window));
    let picker = match (prompts.next(), prompts.next()) {
        (None, _) if windows.iter().all(WindowSnapshot::enabled) => ParticleSavePicker::Absent,
        (Some(prompt), None) if attributed_picker(&windows, prompt) => {
            ParticleSavePicker::Attributed
        }
        _ => ParticleSavePicker::OtherPrompt,
    };
    (editor, picker)
}

fn attributed_picker(windows: &[WindowSnapshot], prompt: &WindowSnapshot) -> bool {
    prompt.title() == PICKER_TITLE
        && prompt.automation_id() == "Arma4WorkbenchApp.FileDlg"
        && prompt.class_name() == "FileDialog"
        && prompt.framework_id() == "Qt"
        && prompt.enabled()
        && !prompt.runtime_id().is_empty()
        && particle_window(windows).is_some_and(|editor| {
            editor.title() == DIRTY_UNNAMED
                && !editor.runtime_id().is_empty()
                && prompt.owner() == Some(editor.handle())
        })
}
