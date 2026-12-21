//! enfusion-workbench-client - Particle Editor observation
//! ========================================================

use std::{path::Path, time::Duration};

use serde::Serialize;

use super::{InspectErr, WorkbenchInspection};
use crate::{
    WindowSnapshot,
    uia::editors::ParticleEditor,
    workbench::uia::{WindowProbeErr, observe_windows_once},
};

/// Evidence available from the verified Workbench process's Particle window.
#[derive(Clone, Debug, Eq, PartialEq, Serialize)]
#[serde(tag = "state", rename_all = "snake_case")]
pub enum ParticleEditorStatus {
    Closed,
    Unnamed {
        dirty: bool,
    },
    Bound {
        /// The add-on-qualified resource label displayed by Workbench.
        resource_path: String,
        dirty: bool,
    },
    Inconclusive {
        reason: ParticleObservationIssue,
    },
}

#[derive(Clone, Copy, Debug, Eq, PartialEq, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum ParticleObservationIssue {
    DesktopUnavailable,
    MultipleWindows,
    UnexpectedTitle,
    ObservationBusy,
    ObservationTimedOut,
    ObservationFailed,
}

impl WorkbenchInspection<'_> {
    /// Observe the Particle Editor from the caller's Windows desktop.
    pub async fn particle_editor(&self) -> Result<ParticleEditorStatus, InspectErr> {
        self.loaded_projects().await?;
        let observation = self
            .checked(observe_windows_once(self.pid, Duration::from_secs(5)))
            .await?;
        Ok(match observation {
            Ok(windows) => ParticleEditorStatus::from_windows(&windows),
            Err(error) => ParticleEditorStatus::Inconclusive {
                reason: match error {
                    WindowProbeErr::Busy => ParticleObservationIssue::ObservationBusy,
                    WindowProbeErr::TimedOut => ParticleObservationIssue::ObservationTimedOut,
                    WindowProbeErr::Unavailable => ParticleObservationIssue::ObservationFailed,
                },
            },
        })
    }
}

impl ParticleEditorStatus {
    pub(crate) fn from_windows(windows: &[WindowSnapshot]) -> Self {
        const RESOURCE_MANAGER_ROOT: &str = "Arma4WorkbenchApp.ResourceManagerMain";
        let mut matches = windows
            .iter()
            .filter(|window| window.automation_id() == ParticleEditor::ROOT_AUTOMATION_ID);

        let Some(window) = matches.next() else {
            // An empty enumeration on another desktop cannot prove closure.
            return if windows
                .iter()
                .any(|window| window.automation_id() == RESOURCE_MANAGER_ROOT)
            {
                Self::Closed
            } else {
                Self::Inconclusive {
                    reason: ParticleObservationIssue::DesktopUnavailable,
                }
            };
        };
        if matches.next().is_some() {
            return Self::Inconclusive {
                reason: ParticleObservationIssue::MultipleWindows,
            };
        }
        Self::from_title(window.title()).unwrap_or(Self::Inconclusive {
            reason: ParticleObservationIssue::UnexpectedTitle,
        })
    }

    fn from_title(title: &str) -> Option<Self> {
        let label = title.strip_prefix(ParticleEditor::TITLE_PREFIX)?;
        let (label, dirty) = label
            .strip_suffix('*')
            .map_or((label, false), |name| (name, true));
        if label == ParticleEditor::UNBOUND_DEFAULT_NAME {
            return Some(Self::Unnamed { dirty });
        }

        let (_, relative) = label.split_once('/')?;
        if label.split('/').any(|part| matches!(part, "" | "." | ".."))
            || label
                .chars()
                .any(|character| character.is_control() || "\\:*?\"<>|".contains(character))
            || !Path::new(relative)
                .extension()
                .is_some_and(|extension| extension.eq_ignore_ascii_case("ptc"))
        {
            return None;
        }
        Some(Self::Bound {
            resource_path: label.into(),
            dirty,
        })
    }
}
