//! enfusion-workbench-client - Pending World save observations
//! ===========================================================
//!
//! Inspect the recorded file evidence without contacting the NET API.

use std::{
    fs,
    num::NonZeroU32,
    path::{Path, PathBuf},
    time::{Duration, Instant},
};

use enfusion_logistics::launch::EnginePath;
use serde::Serialize;
use thiserror::Error;

use super::{
    WorldBundleErr, WorldSaveFiles, is_workbench_prompt,
    particle_save::attempt::Attempt,
    resource_file::is_reparse,
    settle::{Judged, SaveEvidence, SettledSave, judge},
    world_bundle::WorldSaveEvidence,
};
use crate::{
    InspectErr, ParticleSaveAsErr, WbClient,
    workbench::{WorldWindow, observe_windows_once},
};

const OBSERVATION_BUDGET: Duration = Duration::from_secs(8);

#[derive(Debug, Error)]
pub enum WorldSaveStatusErr {
    #[error(transparent)]
    Inspect(#[from] InspectErr),
    #[error(transparent)]
    Record(#[from] ParticleSaveAsErr),
    #[error(transparent)]
    Bundle(#[from] WorldBundleErr),
    #[error("the pending World destination '{path}' is not the exact recorded .ent inside the selected project", path = EnginePath::plain(.path))]
    Destination { path: PathBuf },
    #[error("the pending World save record changed during inspection")]
    RecordChanged,
}

/// Evidence for a pending World save. An unresolved record still governs
/// retries.
#[derive(Debug, Serialize)]
#[serde(tag = "state", rename_all = "snake_case")]
pub enum WorldSaveStatus {
    NoPending,
    /// The editor and the files agreed, so the record was removed.
    Settled {
        destination: String,
        outcome: SettledSave,
    },
    Unresolved {
        record: PathBuf,
        destination: String,
        files: WorldSaveFiles,
        reason: String,
    },
}

#[derive(PartialEq)]
struct Evidence {
    files: WorldSaveFiles,
    /// The Workbench windows answered.
    observed: bool,
    editor: WorldWindow,
    /// The title of an open prompt, or of a window that takes no input.
    blocked: Option<String>,
}

impl Evidence {
    async fn observe(
        pid: NonZeroU32,
        project_id: &str,
        relative: &str,
        canonical: &Path,
        recorded: Option<&WorldSaveEvidence>,
    ) -> Result<Self, WorldSaveStatusErr> {
        let files = match recorded {
            Some(recorded) => {
                let deadline = Instant::now()
                    .checked_add(OBSERVATION_BUDGET)
                    .ok_or(WorldBundleErr::Deadline)?;
                recorded.inspect(canonical, deadline)?
            }
            None => WorldSaveFiles::Unrecorded,
        };
        let windows = observe_windows_once(pid, OBSERVATION_BUDGET).await;
        let observed = windows.is_ok();
        let windows = windows.unwrap_or_default();
        Ok(Self {
            files,
            observed,
            editor: WorldWindow::observe(&windows, project_id, relative),
            blocked: windows
                .iter()
                .find(|window| is_workbench_prompt(window) || !window.enabled())
                .map(|window| window.title().to_owned()),
        })
    }
}

impl SaveEvidence for Evidence {
    fn has_prompt(&self) -> bool {
        self.blocked.is_some()
    }

    fn verdict(&self) -> Result<SettledSave, String> {
        use WorldWindow::{Closed, Shown, Unclear};

        if !self.observed {
            return Err("the Workbench windows could not be observed".into());
        }
        if let Some(title) = &self.blocked {
            return Err(format!("the Workbench window '{title}' is open or blocked"));
        }
        // A closed editor holds no unsaved changes, so the files decide alone.
        match (self.files, self.editor) {
            (_, Unclear) => Err("no single World Editor window shows the recorded world".into()),
            (WorldSaveFiles::MatchingBundle, Shown { dirty: false } | Closed) => {
                Ok(SettledSave::Saved)
            }
            (WorldSaveFiles::Unchanged, Shown { dirty: true } | Closed) => {
                Ok(SettledSave::NotSaved)
            }
            _ => Err("the World Editor and the World files do not show the same outcome".into()),
        }
    }
}

impl WbClient {
    /// Inspect the pending World save record for the verified local process and
    /// project, and remove it once the outcome is certain. This reads the host
    /// and disk while Workbench may be unable to answer requests.
    pub async fn world_save_status(
        &self,
        pid: NonZeroU32,
        project_id: &str,
        project_file: &Path,
    ) -> Result<WorldSaveStatus, WorldSaveStatusErr> {
        let (inspection, _, _) = self.inspect_project_host(pid, project_id, project_file)?;
        let created = inspection.process_creation();
        let pending = Attempt::read_world(pid, created)?;
        let Some((record, destination, recorded)) = &pending else {
            return Ok(WorldSaveStatus::NoPending);
        };
        let io_error = |source| WorldBundleErr::Io {
            path: destination.clone(),
            source,
        };
        let canonical = destination.canonicalize().map_err(io_error)?;
        let plain = EnginePath::plain(&canonical);
        let metadata = fs::symlink_metadata(destination).map_err(io_error)?;
        let relative = canonical
            .strip_prefix(inspection.project_root())
            .ok()
            .and_then(Path::to_str)
            .filter(|_| {
                canonical
                    .extension()
                    .is_some_and(|ext| ext.eq_ignore_ascii_case("ent"))
                    && destination == Path::new(&plain)
                    && metadata.is_file()
                    && !is_reparse(&metadata)
            })
            .ok_or_else(|| WorldSaveStatusErr::Destination {
                path: destination.clone(),
            })?
            .replace('\\', "/");
        let Judged { evidence, verdict } = judge(pid, created, || {
            Evidence::observe(pid, project_id, &relative, &canonical, recorded.as_ref())
        })
        .await?;

        if Attempt::read_world(pid, created)? != pending {
            return Err(WorldSaveStatusErr::RecordChanged);
        }
        inspection.check_endpoint()?;
        let reason = match verdict {
            Ok((outcome, _reserved)) if Attempt::remove(record) => {
                return Ok(WorldSaveStatus::Settled {
                    destination: plain,
                    outcome,
                });
            }
            Ok(_) => "the record could not be removed".into(),
            Err(reason) => reason,
        };
        Ok(WorldSaveStatus::Unresolved {
            record: record.clone(),
            destination: plain,
            files: evidence.files,
            reason,
        })
    }
}
