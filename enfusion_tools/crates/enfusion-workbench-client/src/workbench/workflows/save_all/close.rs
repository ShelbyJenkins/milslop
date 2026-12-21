use std::num::NonZeroI64;

use super::*;
use crate::uia::editors::LocalizationEditor;

const RESOURCE_MANAGER: &str = "Arma4WorkbenchApp.ResourceManagerMain";

pub struct VerifiedSave {
    pub saved: Vec<SavedEditorDocument>,
    surface: SaveSurface,
    resources: ResourceManagerInventory,
    world: Option<WorldBundle>,
    particle: Option<(Destination, [[u8; 32]; 2])>,
    documents: Vec<DocumentFiles>,
}

pub struct PreparedSession {
    pub manager: WindowSnapshot,
    pub editors: Vec<WindowSnapshot>,
    pub world: SessionWorld,
    pub resource_slots: i32,
    /// The Resource Manager's selected document exposes a container.
    pub resource_document: bool,
    pub generation: NonZeroI64,
}

/// What the World Editor shows in a saved session.
#[derive(Debug, Eq, PartialEq)]
pub enum SessionWorld {
    Closed,
    /// Its untouched unnamed world, which has no file.
    Unnamed,
    /// Prefab edit mode with nothing unsaved.
    PrefabEdit,
    /// The saved World at this editor path.
    Named(String),
}

impl SessionWorld {
    /// The editor's path for a named World. Every other state has none.
    #[must_use]
    pub fn path(&self) -> &str {
        match self {
            Self::Named(path) => path,
            Self::Closed | Self::Unnamed | Self::PrefabEdit => "",
        }
    }
}

impl VerifiedSave {
    pub(super) const fn new(
        saved: Vec<SavedEditorDocument>,
        surface: SaveSurface,
        resources: ResourceManagerInventory,
        world: Option<WorldBundle>,
        particle: Option<(Destination, [[u8; 32]; 2])>,
        documents: Vec<DocumentFiles>,
    ) -> Self {
        Self {
            saved,
            surface,
            resources,
            world,
            particle,
            documents,
        }
    }

    pub async fn prepare_session(
        &mut self,
        inspection: &WorkbenchInspection<'_>,
        uia: &WorkbenchUia,
    ) -> Result<PreparedSession, String> {
        let mut managers = self
            .surface
            .0
            .windows
            .iter()
            .filter(|window| window.automation_id() == RESOURCE_MANAGER);
        let manager = managers
            .next()
            .ok_or("the saved session has no Resource Manager window")?;
        let resource_slots = self
            .resources
            .slot_count()
            .ok_or("the saved session does not have an idle Resource Manager")?;
        if managers.next().is_some()
            || !manager.title().starts_with("Enfusion Workbench - ")
            || manager.class_name() != "ResourceManager"
            || manager.framework_id() != "Qt"
            || manager.owner().is_some()
            || !self.resources.permits_guarded_close()
        {
            return Err("the saved session does not have a unique idle Resource Manager".into());
        }

        self.surface
            .documents_clean(EditorInventoryTarget::ResourceManager)?;
        let mut editors = Vec::new();
        let mut world = SessionWorld::Closed;
        for window in &self.surface.0.windows {
            if window == manager {
                continue;
            }
            match window.automation_id() {
                WORLD_ROOT => {
                    let (shown, files) = self.world_for_close(inspection, uia, window).await?;
                    self.world = files;
                    world = shown;
                }
                id if id == ParticleEditor::ROOT_AUTOMATION_ID => {
                    self.particle = self.particle_for_close(inspection, window).await?;
                }
                id if id == LocalizationEditor::ROOT_AUTOMATION_ID => {
                    if let Some(table) = self.surface.table_for_close(inspection).await?
                        && !self.documents.contains(&table)
                    {
                        self.documents.push(table);
                    }
                }
                id => {
                    let editor = TAB_EDITORS
                        .into_iter()
                        .chain([EditorInventoryTarget::Animation])
                        .find(|editor| editor.root() == id)
                        .ok_or_else(|| {
                            format!(
                                "the saved session has no file evidence for '{}'",
                                window.title()
                            )
                        })?;
                    self.surface.documents_clean(editor)?;
                }
            }
            editors.push(window.clone());
        }

        inspection
            .require_same_resources(&self.resources)
            .await
            .map_err(|err| err.to_string())?;
        let current = SaveSurface::observe(inspection, uia)
            .await
            .map_err(|err| err.to_string())?;
        let changed =
            || "the Workbench editor inventory changed after save verification".to_owned();
        if !self.surface.same_session(&current) {
            return Err(changed());
        }
        let now = |window: &WindowSnapshot| {
            let mut windows = current.0.windows.iter();
            windows
                .find(|other| same_frame(window, other))
                .cloned()
                .ok_or_else(changed)
        };
        let prepared = PreparedSession {
            manager: now(manager)?,
            editors: editors.iter().map(now).collect::<Result<_, _>>()?,
            world,
            resource_slots,
            resource_document: self.resources.exposes_document(),
            generation: self.resources.runtime_generation(),
        };
        self.surface = current;
        Ok(prepared)
    }

    /// Take the session as it is now, after the client closed one of its
    /// editors. The next `prepare_session` proves that session clean.
    pub async fn observe_again(
        &mut self,
        inspection: &WorkbenchInspection<'_>,
        uia: &WorkbenchUia,
    ) -> Result<(), String> {
        self.surface = SaveSurface::observe(inspection, uia)
            .await
            .map_err(|err| err.to_string())?;
        Ok(())
    }

    pub async fn verify_reloaded_session(
        &mut self,
        inspection: &WorkbenchInspection<'_>,
        uia: &WorkbenchUia,
        generation: NonZeroI64,
    ) -> Result<PreparedSession, String> {
        let current = inspection
            .resource_manager_inventory()
            .await
            .map_err(|err| err.to_string())?;
        if current.runtime_generation() != generation || !self.resources.same_context(&current) {
            return Err("the saved Resource Manager state changed during script reload".into());
        }
        self.resources = current;
        self.prepare_session(inspection, uia).await
    }

    pub fn verify_files(&self) -> Result<(), String> {
        if let Some(world) = &self.world {
            let end = deadline().map_err(|err| err.to_string())?;
            world.verify_current(end).map_err(|err| err.to_string())?;
        }
        if let Some((particle, expected)) = &self.particle {
            let current = particle
                .saved_fingerprint()
                .map_err(|err| err.to_string())?;
            if current.as_ref() != Some(expected) {
                return Err("the Particle effect or metadata changed after verification".into());
            }
        }
        self.documents
            .iter()
            .try_for_each(DocumentFiles::verify_current)
    }

    pub(in crate::workbench) fn remove_auto_saves(
        &mut self,
        root: &Path,
        kinds: &[AutoSave],
    ) -> Vec<String> {
        let removed = AutoSave::remove_empty(root, kinds);
        self.saved.retain(|document| {
            let destination = match document {
                SavedEditorDocument::Particle { destination }
                | SavedEditorDocument::World { destination, .. }
                | SavedEditorDocument::Prefab { destination }
                | SavedEditorDocument::Localization { destination, .. }
                | SavedEditorDocument::Script { destination }
                | SavedEditorDocument::Audio { destination }
                | SavedEditorDocument::Behavior { destination }
                | SavedEditorDocument::ProceduralAnimation { destination }
                | SavedEditorDocument::Animation { destination, .. }
                | SavedEditorDocument::ResourceManager { destination } => destination,
            };
            !removed.contains(destination)
        });
        removed
    }

    /// What the World Editor `window` shows, with the files of a named World.
    async fn world_for_close(
        &self,
        inspection: &WorkbenchInspection<'_>,
        uia: &WorkbenchUia,
        window: &WindowSnapshot,
    ) -> Result<(SessionWorld, Option<WorldBundle>), String> {
        if self.surface.shows_prefab_edit() {
            self.surface.documents_clean(EditorInventoryTarget::World)?;
            return Ok((SessionWorld::PrefabEdit, None));
        }
        if self.world.is_none() && self.surface.shows_untouched_world() {
            return Ok((SessionWorld::Unnamed, None));
        }
        let end = deadline().map_err(|err| err.to_string())?;
        let named = inspection
            .observe_named_world(uia, window, end)
            .await
            .map_err(|err| err.to_string())?;
        if named.is_dirty()
            || self
                .world
                .as_ref()
                .is_some_and(|saved| saved.world_path() != named.canonical_path())
        {
            return Err("the named World is no longer verified clean".into());
        }
        let end = deadline().map_err(|err| err.to_string())?;
        let files =
            WorldBundle::capture(named.canonical_path(), end).map_err(|err| err.to_string())?;
        if self.world.as_ref().is_some_and(|saved| saved != &files) {
            return Err("the World bundle changed after verification".into());
        }
        let path = named.world_binding().editor_world_path.clone();
        Ok((SessionWorld::Named(path), Some(files)))
    }

    /// File evidence for the clean effect an open Particle Editor shows. The
    /// untouched default effect has no file.
    async fn particle_for_close(
        &self,
        inspection: &WorkbenchInspection<'_>,
        window: &WindowSnapshot,
    ) -> Result<Option<(Destination, [[u8; 32]; 2])>, String> {
        let WorkbenchEditorInventory::Observed { particle, .. } = &self.surface.0.inventory else {
            return Err("the saved session has no Particle Editor observation".into());
        };
        let resource_path = match particle {
            ParticleEditorStatus::Unnamed { dirty: false } if self.particle.is_none() => {
                return Ok(None);
            }
            ParticleEditorStatus::Bound {
                resource_path,
                dirty: false,
            } => resource_path,
            ParticleEditorStatus::Closed
            | ParticleEditorStatus::Unnamed { .. }
            | ParticleEditorStatus::Bound { .. }
            | ParticleEditorStatus::Inconclusive { .. } => {
                return Err("the open Particle window has no verified clean effect".into());
            }
        };
        let destination = particle::bound_destination(inspection, resource_path, window)?;
        if window.title() != destination.expected_clean_title() {
            return Err("the original Particle window changed after save verification".into());
        }
        let digest = particle::registered_effect(inspection, &destination)
            .await?
            .fingerprints;
        if self.particle.as_ref().is_some_and(|(saved, expected)| {
            saved.path() != destination.path() || expected != &digest
        }) {
            return Err("the Particle effect or metadata changed after verification".into());
        }
        Ok(Some((destination, digest)))
    }
}

impl SaveSurface {
    fn shows_untouched_world(&self) -> bool {
        self.documents(EditorInventoryTarget::World)
            .is_ok_and(|documents| {
                matches!(documents, [world] if world.is_unnamed() && world.dirty() == Some(false))
            })
    }

    fn shows_prefab_edit(&self) -> bool {
        self.documents(EditorInventoryTarget::World)
            .is_ok_and(|documents| matches!(documents, [world] if world.is_prefab_edit()))
    }

    /// Whether `current` shows the same session. A tabbed editor's title
    /// follows its selected tab, at times much later, so its tabs are
    /// compared and its title is not.
    fn same_session(&self, current: &Self) -> bool {
        let (
            WorkbenchEditorInventory::Observed {
                particle,
                editors,
                unclassified_windows,
            },
            WorkbenchEditorInventory::Observed {
                particle: particle_now,
                editors: editors_now,
                unclassified_windows: unclassified_now,
            },
        ) = (&self.0.inventory, &current.0.inventory)
        else {
            return false;
        };
        let tabbed = |root: &str| TAB_EDITORS.iter().any(|editor| editor.root() == root);
        particle == particle_now
            && unclassified_windows == unclassified_now
            && editors.len() == editors_now.len()
            && editors
                .iter()
                .all(|(target, before)| match (before, editors_now.get(target)) {
                    (
                        EditorInventory::Open { documents, .. },
                        Some(EditorInventory::Open { documents: now, .. }),
                    ) if tabbed(target.root()) => documents == now,
                    (before, now) => now == Some(before),
                })
            && self.0.windows.len() == current.0.windows.len()
            && self.0.windows.iter().all(|window| {
                current.0.windows.iter().any(|now| {
                    if tabbed(window.automation_id()) {
                        same_frame(window, now)
                    } else {
                        window == now
                    }
                })
            })
    }
}
