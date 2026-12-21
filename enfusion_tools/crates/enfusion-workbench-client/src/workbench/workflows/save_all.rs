//! Workbench saves in editor order, with per-document persistence evidence.

mod close;
mod document;
mod particle;
mod world;

use std::{
    path::{Path, PathBuf},
    time::{Duration, Instant},
};

use enfusion_logistics::launch::EnginePath;
use serde::Serialize;
use thiserror::Error;
use tokio::time::{sleep, timeout, timeout_at};

use super::{
    AutoSave, WorkbenchMutation, WorkbenchMutationErr, cancel_new_prompts,
    check_no_pending_mutation, check_no_pending_save, is_workbench_prompt,
    particle_save::{
        ParticleSaveCompletion,
        attempt::{Attempt, RegisteredEffect},
        definitely_not_sent,
        destination::Destination,
    },
    world_bundle::{ExpectedWorldFiles, WorldBundle, WorldBundleErr},
};
use crate::{
    CallErr, DestinationErr, EditorDocument, EditorInventory, EditorInventoryIssue,
    EditorInventoryTarget, InspectErr, ParticleEditorStatus, ParticleSaveAsErr,
    ResourceManagerInventory, UiaStartErr, WindowSnapshot, WorkbenchEditorInventory,
    WorkbenchInspection, WorkbenchUia,
    primitives::uia::editors::{AnimationEditor, ParticleEditor},
    workbench::{ObservedEditorInventory, observe_workbench_editors},
};

const WORLD_ROOT: &str = "Arma4WorkbenchApp.worldEditorMain";
const OBSERVATION_BUDGET: Duration = Duration::from_secs(8);
const SAVE_OBSERVATION_INTERVAL: Duration = Duration::from_millis(80);

pub use close::{PreparedSession, SessionWorld, VerifiedSave};
use document::{DocumentFiles, DocumentPlan, TAB_EDITORS};
use world::WorldRunErr;

#[derive(Debug, Error)]
pub enum SaveAllErr {
    #[error(transparent)]
    Mutation(#[from] WorkbenchMutationErr),
    #[error(transparent)]
    Inspect(#[from] InspectErr),
    #[error(transparent)]
    PendingSave(#[from] ParticleSaveAsErr),
    #[error(transparent)]
    ParticleDestination(#[from] DestinationErr),
    #[error("the World binding could not be established: {0}")]
    WorldBinding(String),
    #[error(transparent)]
    WorldFiles(#[from] WorldBundleErr),
    #[error(transparent)]
    Uia(#[from] UiaStartErr),
    #[error("the Workbench editor inventory is inconclusive ({0:?})")]
    Observation(EditorInventoryIssue),
    #[error("the session inventory contains an unknown editor or active prompt")]
    IncompleteInventory,
    #[error("Save All requires an available Resource Manager outside Play mode")]
    ResourceManagerEvidence,
    #[error("the Resource Manager container set or helper state changed during Save All")]
    ResourceManagerChanged,
    #[error("the observed editor {editor:?} cannot supply a verified save for '{document}'")]
    UnsupportedEditor {
        editor: EditorInventoryTarget,
        document: String,
    },
    #[error("the named Particle binding could not be established: {0}")]
    ParticleBinding(String),
    #[error("an open document cannot supply a verified save: {0}")]
    Document(String),
    #[error("an observed editor changed during the save")]
    EditorChanged,
}

/// Result for the observed editors, including documents verified before a later failure.
#[derive(Debug, Serialize)]
#[serde(tag = "state", rename_all = "snake_case")]
pub enum SaveAllOutcome {
    ObservedEditorsSaved {
        saved: Vec<SavedEditorDocument>,
    },
    Unresolved {
        saved: Vec<SavedEditorDocument>,
        reason: String,
        #[serde(skip_serializing_if = "Vec::is_empty")]
        pending_records: Vec<PathBuf>,
    },
}

/// The World that `world-save-as` wrote and left open.
#[derive(Debug, Serialize)]
#[serde(tag = "state", rename_all = "snake_case")]
pub enum WorldSavedAs {
    Saved(SavedEditorDocument),
}

#[derive(Debug, Serialize)]
#[serde(tag = "editor", rename_all = "snake_case")]
pub enum SavedEditorDocument {
    Particle {
        destination: String,
    },
    World {
        destination: String,
        changed_files: Vec<String>,
    },
    Prefab {
        destination: String,
    },
    Localization {
        destination: String,
        changed_files: Vec<String>,
    },
    Script {
        destination: String,
    },
    Audio {
        destination: String,
    },
    Behavior {
        destination: String,
    },
    ProceduralAnimation {
        destination: String,
    },
    Animation {
        destination: String,
        changed_files: Vec<String>,
    },
    ResourceManager {
        destination: String,
    },
}

pub enum SaveAllRun {
    Verified(Box<VerifiedSave>),
    Unresolved {
        saved: Vec<SavedEditorDocument>,
        reason: String,
        pending_records: Vec<PathBuf>,
    },
}

impl From<SaveAllRun> for SaveAllOutcome {
    fn from(run: SaveAllRun) -> Self {
        match run {
            SaveAllRun::Verified(verified) => Self::ObservedEditorsSaved {
                saved: verified.saved,
            },
            SaveAllRun::Unresolved {
                saved,
                reason,
                pending_records,
            } => Self::Unresolved {
                saved,
                reason,
                pending_records,
            },
        }
    }
}

struct SaveSurface(ObservedEditorInventory);

struct ParticlePlan {
    window: WindowSnapshot,
    destination: Destination,
    bound: Option<RegisteredEffect>,
}

/// The World Editor window that a World save keeps, with its title once saved.
struct WorldPlan {
    window: WindowSnapshot,
    clean_title: String,
}

#[derive(Default)]
struct SaveProgress<'a> {
    saved: Vec<SavedEditorDocument>,
    world_attempt: Option<Attempt>,
    documents: Vec<&'a DocumentPlan>,
    document_files: Vec<DocumentFiles>,
}

struct ParticleStageErr {
    reason: String,
    record: Option<PathBuf>,
}

impl ParticleStageErr {
    fn new(reason: impl Into<String>, record: Option<PathBuf>) -> Self {
        Self {
            reason: reason.into(),
            record,
        }
    }
}

impl WorkbenchInspection<'_> {
    /// Save supported dirty editors in the observed session. A partial result
    /// lists the verified writes and keeps the session available for reconciliation.
    pub async fn save_all(&mut self) -> Result<SaveAllOutcome, SaveAllErr> {
        let mutation = WorkbenchMutation::acquire(self.process_id(), self.process_creation())?;
        check_no_pending_mutation(self.process_id(), self.process_creation())?;
        let uia = WorkbenchUia::for_inventory(self.process_id())?;
        self.save_all_reserved(&mutation, &uia)
            .await
            .map(Into::into)
    }

    /// An unresolved save cancels the prompts that opened during it.
    pub(crate) async fn save_all_reserved(
        &self,
        mutation: &WorkbenchMutation,
        uia: &WorkbenchUia,
    ) -> Result<SaveAllRun, SaveAllErr> {
        let mut opened = uia.subscribe().map_err(ParticleSaveAsErr::from)?;
        let mut run = self.save_observed(mutation, uia).await?;
        if let SaveAllRun::Unresolved { reason, .. } = &mut run {
            *reason = cancel_new_prompts(uia, &mut opened, std::mem::take(reason)).await;
        }
        Ok(run)
    }

    async fn save_observed(
        &self,
        mutation: &WorkbenchMutation,
        uia: &WorkbenchUia,
    ) -> Result<SaveAllRun, SaveAllErr> {
        check_no_pending_mutation(self.process_id(), self.process_creation())?;
        let initial = SaveSurface::observe(self, uia).await?;
        self.loaded_projects().await?;
        let particle = initial.prepare_particle(self).await?;
        let documents = initial.prepare_documents(self, uia).await?;
        let mut world = initial.prepare_world(self, uia).await?;
        let resources = self.resource_manager_inventory().await?;
        if resources.slot_count().is_none() {
            return Err(SaveAllErr::ResourceManagerEvidence);
        }
        initial.check_transition(&SaveSurface::observe(self, uia).await?, None, None, &[])?;
        let mut progress = SaveProgress::default();
        // The Particle picker can leave NET API unresponsive. Verify the
        // World save before opening it.
        let saved_world = if let Some(save) = &mut world {
            let attempt = &mut progress.world_attempt;
            let post = save.save(self, uia, &initial, &resources, attempt).await;
            match post {
                Ok((document, bundle)) => {
                    progress.saved.push(document);
                    Some(bundle)
                }
                Err(WorldRunErr::Refused(reason)) => {
                    let record = if save.unchanged_since_prepare(self, uia, &initial).await {
                        progress.settle_world()
                    } else {
                        None
                    };
                    return Ok(progress.unresolved(reason, record));
                }
                Err(WorldRunErr::Unverified(reason)) => {
                    return Ok(progress.unresolved(reason, None));
                }
            }
        } else {
            None
        };
        let saved_world = world.as_ref().map(|save| &save.plan).zip(saved_world);

        let world_plan = saved_world.as_ref().map(|(plan, _)| *plan);
        let saved_documents = progress.save_documents(self, uia, &initial, world_plan, &documents);
        if let Err(reason) = saved_documents.await {
            return Ok(progress.unresolved(reason, None));
        }

        let saved_particle = if let Some(plan) = &particle {
            let surface = match self
                .verify_save_surface(uia, &initial, None, world_plan, &progress.documents)
                .await
            {
                Ok(surface) => surface,
                Err(err) => return Ok(progress.unresolved(err.to_string(), None)),
            };
            let world_window = match &saved_world {
                Some((world, bundle)) => {
                    let Some(window) = world.clean_window(&surface) else {
                        return Ok(progress
                            .unresolved("the World Editor changed before Particle save", None));
                    };
                    if let Err(err) =
                        deadline().and_then(|end| bundle.verify_current(end).map_err(Into::into))
                    {
                        return Ok(progress.unresolved(err.to_string(), None));
                    }
                    Some(window)
                }
                None => None,
            };
            match progress
                .save_particle(self, uia, plan, &surface, world_window, mutation)
                .await
            {
                Ok(receipt) => Some((plan, receipt)),
                Err(failure) => return Ok(progress.unresolved(failure.reason, failure.record)),
            }
        } else {
            None
        };

        self.finish_save(
            uia,
            &initial,
            resources,
            saved_particle,
            saved_world,
            progress,
        )
        .await
    }

    async fn finish_save(
        &self,
        uia: &WorkbenchUia,
        initial: &SaveSurface,
        resources: ResourceManagerInventory,
        particle: Option<(&ParticlePlan, [[u8; 32]; 2])>,
        world: Option<(&WorldPlan, WorldBundle)>,
        mut progress: SaveProgress<'_>,
    ) -> Result<SaveAllRun, SaveAllErr> {
        let resources_status = self.require_same_resources(&resources).await;
        let world_plan = world.as_ref().map(|(plan, _)| *plan);
        let final_surface = match self
            .verify_save_surface(
                uia,
                initial,
                particle.map(|(plan, _)| plan),
                world_plan,
                &progress.documents,
            )
            .await
        {
            Ok(surface) => surface,
            Err(err) => return Ok(progress.unresolved(err.to_string(), None)),
        };
        if let Some(plan) = world_plan
            && plan.clean_window(&final_surface).is_none()
        {
            return Ok(
                progress.unresolved("the World Editor became dirty after verification", None)
            );
        }
        if let Some((plan, fingerprint)) = particle {
            if plan.bound.is_some()
                && let Err(err) = plan.destination.verify_no_layers()
            {
                return Ok(progress.unresolved(err.to_string(), None));
            }
            if !matches!(plan.destination.saved_fingerprint(), Ok(Some(current)) if current == fingerprint)
            {
                return Ok(
                    progress.unresolved("the Particle bundle changed after verification", None)
                );
            }
        }
        if let Some((_, bundle)) = &world
            && let Err(err) =
                deadline().and_then(|end| bundle.verify_current(end).map_err(Into::into))
        {
            return Ok(progress.unresolved(err.to_string(), None));
        }
        if let Err(reason) = progress
            .document_files
            .iter()
            .try_for_each(DocumentFiles::verify_current)
        {
            return Ok(progress.unresolved(reason, None));
        }
        if let Err(err) = resources_status {
            return Ok(progress.unresolved(
                format!("could not verify Resource Manager continuity after saving: {err}"),
                None,
            ));
        }
        if let Some(path) = progress.settle_world() {
            return Ok(
                progress.unresolved("the World save record could not be removed", Some(path))
            );
        }
        if let Err(err) = check_no_pending_mutation(self.process_id(), self.process_creation()) {
            return Ok(progress.unresolved(err.to_string(), None));
        }
        Ok(SaveAllRun::Verified(Box::new(VerifiedSave::new(
            progress.saved,
            final_surface,
            resources,
            world.map(|(_, bundle)| bundle),
            particle.map(|(plan, digest)| (plan.destination.clone(), digest)),
            progress.document_files,
        ))))
    }

    fn check_pending_particle(&self) -> Result<(), ParticleSaveAsErr> {
        check_no_pending_save(self.process_id(), self.process_creation())
    }

    async fn require_same_resources(
        &self,
        expected: &ResourceManagerInventory,
    ) -> Result<(), SaveAllErr> {
        if &self.resource_manager_inventory().await? != expected {
            return Err(SaveAllErr::ResourceManagerChanged);
        }
        Ok(())
    }

    async fn verify_save_surface(
        &self,
        uia: &WorkbenchUia,
        initial: &SaveSurface,
        particle: Option<&ParticlePlan>,
        world: Option<&WorldPlan>,
        documents: &[&DocumentPlan],
    ) -> Result<SaveSurface, SaveAllErr> {
        self.check_pending_particle()?;
        let current = SaveSurface::observe(self, uia).await?;
        initial.check_transition(&current, particle, world, documents)?;
        Ok(current)
    }
}

impl SaveSurface {
    async fn observe(
        inspection: &WorkbenchInspection<'_>,
        uia: &WorkbenchUia,
    ) -> Result<Self, SaveAllErr> {
        inspection.check_pending_particle()?;
        let observed = observe_settled_editors(uia).await?;
        inspection.check_endpoint()?;
        Ok(Self(observed))
    }

    fn window(&self, root: &str) -> Option<&WindowSnapshot> {
        self.0
            .windows
            .iter()
            .find(|window| window.automation_id() == root)
    }

    async fn prepare_particle(
        &self,
        inspection: &WorkbenchInspection<'_>,
    ) -> Result<Option<ParticlePlan>, SaveAllErr> {
        let WorkbenchEditorInventory::Observed { particle, .. } = &self.0.inventory else {
            return Err(SaveAllErr::IncompleteInventory);
        };
        match particle {
            ParticleEditorStatus::Unnamed { dirty: true } => {
                let destination =
                    Destination::unsaved(inspection.project_root(), inspection.project_id())?;
                destination.verify_new_save_access()?;
                let window = self
                    .window(ParticleEditor::ROOT_AUTOMATION_ID)
                    .ok_or(SaveAllErr::IncompleteInventory)?
                    .clone();
                Ok(Some(ParticlePlan {
                    window,
                    destination,
                    bound: None,
                }))
            }
            ParticleEditorStatus::Bound {
                resource_path,
                dirty: true,
            } => {
                let window = self
                    .window(ParticleEditor::ROOT_AUTOMATION_ID)
                    .ok_or(SaveAllErr::IncompleteInventory)?
                    .clone();
                let destination = particle::bound_destination(inspection, resource_path, &window)
                    .map_err(SaveAllErr::ParticleBinding)?;
                destination.verify_no_layers()?;
                let registered = particle::registered_effect(inspection, &destination)
                    .await
                    .map_err(SaveAllErr::ParticleBinding)?;
                destination.verify_bound_save_access()?;
                Ok(Some(ParticlePlan {
                    window,
                    destination,
                    bound: Some(registered),
                }))
            }
            ParticleEditorStatus::Inconclusive { .. } => Err(SaveAllErr::IncompleteInventory),
            ParticleEditorStatus::Closed
            | ParticleEditorStatus::Bound { dirty: false, .. }
            | ParticleEditorStatus::Unnamed { dirty: false } => Ok(None),
        }
    }

    fn check_transition(
        &self,
        current: &Self,
        particle: Option<&ParticlePlan>,
        world: Option<&WorldPlan>,
        documents: &[&DocumentPlan],
    ) -> Result<(), SaveAllErr> {
        let (
            WorkbenchEditorInventory::Observed {
                particle: old_particle,
                editors: old_editors,
                ..
            },
            WorkbenchEditorInventory::Observed {
                particle: new_particle,
                editors: new_editors,
                ..
            },
        ) = (&self.0.inventory, &current.0.inventory)
        else {
            return Err(SaveAllErr::IncompleteInventory);
        };
        let particle_ok = if particle.is_some() {
            matches!(
                new_particle,
                ParticleEditorStatus::Bound { dirty: false, .. }
            )
        } else {
            old_particle == new_particle
        };
        let editor_ok = |target: &EditorInventoryTarget, before: &EditorInventory| {
            let after = new_editors.get(target);
            let plans = || documents.iter().filter(|plan| plan.editor == *target);
            let saved: Vec<_> = plans()
                .flat_map(|plan| plan.documents.iter().map(Vec::as_slice))
                .collect();
            let renamed: Vec<_> = plans().filter_map(|plan| plan.new_label()).collect();
            if *target == EditorInventoryTarget::World && world.is_some() {
                true
            } else if plans().next().is_none() {
                after == Some(before)
            } else {
                after.is_some_and(|after| before.saved_as(after, &saved, &renamed))
            }
        };
        if !particle_ok
            || self.0.windows.len() != current.0.windows.len()
            || !old_editors
                .iter()
                .all(|(target, before)| editor_ok(target, before))
        {
            return Err(SaveAllErr::EditorChanged);
        }
        for before in &self.0.windows {
            let Some(after) = current
                .0
                .windows
                .iter()
                .find(|window| same_frame(before, window))
            else {
                return Err(SaveAllErr::EditorChanged);
            };
            let valid_title = match (
                particle.filter(|plan| &plan.window == before),
                world.filter(|plan| &plan.window == before),
            ) {
                (Some(plan), _) => after.title() == plan.destination.expected_clean_title(),
                (None, Some(plan)) => {
                    after.title() == before.title() || after.title() == plan.clean_title
                }
                // A saved document's editor is compared by its documents above.
                (None, None) => {
                    after.title() == before.title()
                        || documents
                            .iter()
                            .any(|plan| plan.editor.root() == before.automation_id())
                }
            };
            if !valid_title {
                return Err(SaveAllErr::EditorChanged);
            }
        }
        Ok(())
    }
}

impl WorldPlan {
    fn clean_window<'a>(&self, surface: &'a SaveSurface) -> Option<&'a WindowSnapshot> {
        surface
            .window(WORLD_ROOT)
            .filter(|window| window.title() == self.clean_title)
    }
}

/// The editors the save workflows start from: each one identified, and every
/// window enabled with no prompt open.
pub async fn observe_settled_editors(
    uia: &WorkbenchUia,
) -> Result<ObservedEditorInventory, SaveAllErr> {
    let observed = timeout(
        WorkbenchUia::INVENTORY_TIMEOUT,
        observe_workbench_editors(uia),
    )
    .await
    .map_err(|_| SaveAllErr::Observation(EditorInventoryIssue::ObservationTimedOut))?
    .map_err(SaveAllErr::Observation)?;
    if !observed.inventory.all_editors_observed()
        || observed.windows.iter().any(|window| {
            !window.enabled() || window.runtime_id().is_empty() || is_workbench_prompt(window)
        })
    {
        return Err(SaveAllErr::IncompleteInventory);
    }
    Ok(observed)
}

fn same_frame(before: &WindowSnapshot, after: &WindowSnapshot) -> bool {
    before.handle() == after.handle()
        && before.process_id() == after.process_id()
        && before.runtime_id() == after.runtime_id()
        && before.automation_id() == after.automation_id()
        && before.class_name() == after.class_name()
        && before.framework_id() == after.framework_id()
        && before.owner_chain() == after.owner_chain()
        && before.enabled() == after.enabled()
}

fn deadline() -> Result<Instant, SaveAllErr> {
    Instant::now()
        .checked_add(OBSERVATION_BUDGET)
        .ok_or(SaveAllErr::Observation(
            EditorInventoryIssue::ObservationTimedOut,
        ))
}

impl<'a> SaveProgress<'a> {
    /// Save each editor's documents in plan order.
    async fn save_documents(
        &mut self,
        inspection: &WorkbenchInspection<'_>,
        uia: &WorkbenchUia,
        initial: &SaveSurface,
        world: Option<&WorldPlan>,
        plans: &'a [DocumentPlan],
    ) -> Result<(), String> {
        for plan in plans {
            let (receipts, files) = plan
                .save(inspection, uia, initial, world, &self.documents)
                .await?;
            self.saved.extend(receipts);
            self.documents.push(plan);
            self.document_files.extend(files);
        }
        Ok(())
    }

    async fn save_particle(
        &mut self,
        inspection: &WorkbenchInspection<'_>,
        uia: &WorkbenchUia,
        plan: &ParticlePlan,
        surface: &SaveSurface,
        expected_world: Option<&WindowSnapshot>,
        mutation: &WorkbenchMutation,
    ) -> Result<[[u8; 32]; 2], ParticleStageErr> {
        let outcome = if let Some(bound) = &plan.bound {
            plan.save_bound(inspection, uia, surface, bound).await?
        } else {
            inspection
                .save_prepared_particle(
                    uia,
                    &plan.destination,
                    Some(&plan.window),
                    expected_world,
                    mutation,
                )
                .await
                .map_err(|err| ParticleStageErr::new(err.to_string(), None))?
        };
        match outcome {
            ParticleSaveCompletion::Saved {
                destination,
                settled_record,
                fingerprint,
            } => {
                self.saved
                    .push(SavedEditorDocument::Particle { destination });
                if let Some(path) = settled_record {
                    return Err(ParticleStageErr::new(
                        "the Particle save record could not be removed",
                        Some(path),
                    ));
                }
                Ok(fingerprint)
            }
            ParticleSaveCompletion::Cancelled {
                reason,
                settled_record,
            } => Err(ParticleStageErr::new(reason, settled_record)),
            ParticleSaveCompletion::Pending { reason, record } => {
                Err(ParticleStageErr::new(reason, Some(record)))
            }
        }
    }

    fn settle_world(&mut self) -> Option<PathBuf> {
        self.world_attempt.take().and_then(Attempt::settle)
    }

    fn unresolved(self, reason: impl Into<String>, other_record: Option<PathBuf>) -> SaveAllRun {
        let pending_records = other_record
            .into_iter()
            .chain(self.world_attempt.map(Attempt::into_record))
            .collect();
        SaveAllRun::Unresolved {
            saved: self.saved,
            reason: reason.into(),
            pending_records,
        }
    }
}
