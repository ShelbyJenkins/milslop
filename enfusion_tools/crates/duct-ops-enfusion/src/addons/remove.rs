//! duct-ops-enfusion - Installed add-on removal
//! ===========================================

use enfusion_logistics::{DependencyWarning, RemovalState};

use super::*;

#[derive(Debug, Serialize)]
pub struct Removal {
    pub state: RemovalResult,
    pub id: ModId,
    pub warnings: Vec<DependencyWarning>,
    pub outcomes: Vec<LocationOutcome>,
}

#[derive(Debug, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum RemovalResult {
    Removed,
    Retained,
    PartiallyRemoved,
    NotInstalled,
}

#[derive(Debug, Serialize)]
pub struct LocationOutcome {
    pub path: String,
    pub state: RemovalState,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub message: Option<String>,
}

impl Removal {
    pub fn remove(
        id: ModId,
        root: Option<&AbsolutePath>,
        addon_dirs: &[AbsolutePath],
    ) -> Result<Self, Refusal> {
        let inventory = inventory::scan(addon_dirs)?;
        let mut report = match root {
            Some(root) => inventory.remove_from_root(id, root)?,
            None => inventory.remove_all(id),
        };
        let removed = report
            .outcomes
            .iter()
            .filter(|o| o.state == RemovalState::Removed)
            .count();
        let state = match (removed, report.outcomes.len()) {
            (_, 0) => RemovalResult::NotInstalled,
            (0, _) => RemovalResult::Retained,
            (n, total) if n == total => RemovalResult::Removed,
            _ => RemovalResult::PartiallyRemoved,
        };
        for warning in &mut report.warnings {
            warning.dependent_path = EnginePath::plain(&warning.dependent_path).into();
        }
        Ok(Self {
            state,
            id: report.id,
            warnings: report.warnings,
            outcomes: report
                .outcomes
                .into_iter()
                .map(|outcome| LocationOutcome {
                    path: EnginePath::plain(&outcome.path),
                    state: outcome.state,
                    message: outcome.message,
                })
                .collect(),
        })
    }
}
