//! enfusion-logistics - Inventory removal
//! ===========================================
//!
//! Removal selects locations from one inventory snapshot, revalidates their
//! filesystem identity, and reports dependent add-ons and per-path outcomes.

use super::{model::InstalledAddonInternals, *};

impl Inventory {
    /// Remove every location of an add-on retained by this inventory.
    #[must_use]
    pub fn remove_all(&self, id: ModId) -> RemovalReport {
        let targets = self.locations(id).collect::<Vec<_>>();
        self.remove_locations(id, targets)
    }

    /// Remove the retained location of an add-on below one scanned root.
    pub fn remove_from_root(
        &self,
        id: ModId,
        root: impl AsRef<Path>,
    ) -> Result<RemovalReport, RemoveErr> {
        let requested = root.as_ref();
        let canonical = fs::canonicalize(requested).map_err(|source| RemoveErr::ResolveRoot {
            path: requested.to_path_buf(),
            source,
        })?;
        if !self.roots.contains(&canonical) {
            return Err(RemoveErr::UnknownRoot { path: canonical });
        }
        let targets = self
            .locations(id)
            .filter(|addon| addon.root() == canonical)
            .collect::<Vec<_>>();
        Ok(self.remove_locations(id, targets))
    }

    fn remove_locations(&self, id: ModId, targets: Vec<&InstalledAddon>) -> RemovalReport {
        let warnings = self.dependency_warnings(id);
        let outcomes = targets
            .into_iter()
            .map(|target| match target.validate_for_removal() {
                Ok(()) => match fs::remove_dir_all(target.path()) {
                    Ok(()) => RemovalOutcome {
                        root: target.root().to_path_buf(),
                        path: target.path().to_path_buf(),
                        state: RemovalState::Removed,
                        message: None,
                    },
                    Err(source) => RemovalOutcome {
                        root: target.root().to_path_buf(),
                        path: target.path().to_path_buf(),
                        state: RemovalState::Retained,
                        message: Some(format!(
                            "could not remove '{}': {source}",
                            target.path().display()
                        )),
                    },
                },
                Err(message) => RemovalOutcome {
                    root: target.root().to_path_buf(),
                    path: target.path().to_path_buf(),
                    state: RemovalState::Retained,
                    message: Some(message),
                },
            })
            .collect();
        RemovalReport {
            id,
            warnings,
            outcomes,
        }
    }

    fn dependency_warnings(&self, id: ModId) -> Vec<DependencyWarning> {
        let mut seen = BTreeSet::new();
        let mut warnings = Vec::new();
        for addon in &self.addons {
            for dependency in addon
                .dependencies()
                .iter()
                .filter(|dependency| dependency.id() == id)
            {
                let key = (
                    addon.id(),
                    addon.path().to_path_buf(),
                    dependency.version().clone(),
                );
                if seen.insert(key) {
                    warnings.push(DependencyWarning {
                        dependent_id: addon.id(),
                        dependent_name: addon.name().to_owned(),
                        dependent_path: addon.path().to_path_buf(),
                        required_version: dependency.version().clone(),
                    });
                }
            }
        }
        warnings.sort_by(|left, right| {
            left.dependent_id
                .cmp(&right.dependent_id)
                .then_with(|| left.dependent_path.cmp(&right.dependent_path))
        });
        warnings
    }
}

/// Warning that another installed add-on depends on a removal target.
#[derive(Clone, Debug, Eq, PartialEq, serde::Serialize)]
pub struct DependencyWarning {
    /// Identity of the installed dependent.
    pub dependent_id: ModId,
    /// Name of the installed dependent.
    pub dependent_name: String,
    /// Exact installed location of the dependent.
    pub dependent_path: PathBuf,
    /// Target version requested by the dependent.
    pub required_version: AddonVersion,
}

/// Result of removing one add-on from selected inventory locations.
#[derive(Clone, Debug, Eq, PartialEq, serde::Serialize)]
pub struct RemovalReport {
    /// Add-on requested for removal.
    pub id: ModId,
    /// Installed dependents that still refer to the removed identity.
    pub warnings: Vec<DependencyWarning>,
    /// Per-location mutation outcomes.
    pub outcomes: Vec<RemovalOutcome>,
}

/// Mutation outcome for one inventory-identified location.
#[derive(Clone, Debug, Eq, PartialEq, serde::Serialize)]
pub struct RemovalOutcome {
    /// Scanned root containing the target.
    pub root: PathBuf,
    /// Inventory-identified target directory.
    pub path: PathBuf,
    /// Whether removal completed.
    pub state: RemovalState,
    /// Failure detail when the target was retained.
    #[serde(skip_serializing_if = "Option::is_none")]
    pub message: Option<String>,
}

/// Final state of one removal target.
#[derive(Clone, Copy, Debug, Eq, PartialEq, serde::Serialize)]
#[serde(rename_all = "snake_case")]
pub enum RemovalState {
    /// The target directory was deleted.
    Removed,
    /// Validation or deletion failed and the target was retained.
    Retained,
}

/// Failure to select a scanned root for removal.
#[derive(Debug, Error)]
pub enum RemoveErr {
    /// The caller-supplied root could not be resolved.
    #[error("could not resolve root '{path}': {source}")]
    ResolveRoot {
        /// Rejected root.
        path: PathBuf,
        /// Filesystem failure.
        source: io::Error,
    },
    /// The resolved root was not part of this inventory snapshot.
    #[error("root '{path}' was not part of this inventory snapshot")]
    UnknownRoot {
        /// Canonical unrecognized root.
        path: PathBuf,
    },
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    clippy::indexing_slicing,
    reason = "fixture setup and assertions stop immediately with inventory-specific context"
)]
mod tests {
    use super::*;
    use crate::testkit::unit::{id, write_installed, write_installed_with_dependencies};

    #[test]
    fn removal_scopes_one_root_then_removes_all_remaining_copies_with_warnings() {
        const TARGET: &str = "1111111111111111";
        let temp = tempfile::tempdir().expect("temp dir");
        let root_a = temp.path().join("a");
        let root_b = temp.path().join("b");
        let root_c = temp.path().join("c");
        let target_a = write_installed(&root_a, "TargetA", TARGET);
        let target_b = write_installed(&root_b, "TargetB", TARGET);
        let target_c = write_installed(&root_c, "TargetC", TARGET);
        let dependent = write_installed_with_dependencies(
            &root_c,
            "Dependent",
            "2222222222222222",
            &[(TARGET, "1.0.0")],
        );
        let inventory = Inventory::scan_with(&root_a, [&root_b, &root_c]);

        let scoped = inventory
            .remove_from_root(id(TARGET), &root_a)
            .expect("the root belongs to the snapshot");

        assert_eq!(scoped.outcomes.len(), 1);
        assert_eq!(scoped.outcomes[0].state, RemovalState::Removed);
        assert_eq!(scoped.warnings.len(), 1);
        assert_eq!(scoped.warnings[0].dependent_id, id("2222222222222222"));
        assert!(!target_a.exists());
        assert!(target_b.exists());
        assert!(target_c.exists());
        assert!(
            dependent.exists(),
            "dependents are warned about, never removed"
        );

        let remaining = Inventory::scan_with(&root_a, [&root_b, &root_c]);
        let all = remaining.remove_all(id(TARGET));
        assert_eq!(all.outcomes.len(), 2);
        assert!(
            all.outcomes
                .iter()
                .all(|outcome| outcome.state == RemovalState::Removed)
        );
        assert_eq!(all.warnings.len(), 1);
        assert!(!target_b.exists());
        assert!(!target_c.exists());
        assert!(dependent.exists());
    }

    #[test]
    fn removal_revalidates_manifest_identity_before_mutating() {
        const TARGET: &str = "1111111111111111";
        let temp = tempfile::tempdir().expect("temp dir");
        let target = write_installed(temp.path(), "Target", TARGET);
        let inventory = Inventory::scan(temp.path());
        let manifest = target.join(SERVER_DATA_FILE_NAME);
        let tampered = fs::read_to_string(&manifest)
            .expect("read fixture manifest")
            .replace(TARGET, "2222222222222222");
        fs::write(&manifest, tampered).expect("change manifest identity after the scan");

        let report = inventory.remove_all(id(TARGET));

        assert_eq!(report.outcomes.len(), 1);
        assert_eq!(report.outcomes[0].state, RemovalState::Retained);
        assert!(
            report.outcomes[0]
                .message
                .as_deref()
                .is_some_and(|message| message.contains("identity changed")),
            "{:?}",
            report.outcomes[0]
        );
        assert!(
            target.exists(),
            "a stale snapshot must not remove the directory"
        );
        assert!(
            manifest.exists(),
            "refusal must not partially mutate the target"
        );
    }
}
