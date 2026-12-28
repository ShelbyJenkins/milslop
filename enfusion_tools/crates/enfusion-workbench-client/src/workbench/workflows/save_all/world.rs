//! The World Editor's save. A named World is checked against the files its
//! closing prompt lists. Saving to a new file goes through its picker.

use std::collections::BTreeSet;

use enfusion_logistics::resource::ResourceRelativePath;
use serde::{Deserialize, de::IgnoredAny};
use serde_json::json;

use super::{
    document::{answer_save_picker, verify_new_files},
    *,
};
use crate::{
    EditorWatch, NotDone, Outcome,
    primitives::{BoundWorldSaveExpectation, BoundWorldSaveStatus},
    workbench::{NamedWorld, workflows::resource_file::picker_stem},
};

const PROMPT_TITLE: &str = "World editor - closing";
const PICKER_TITLE: &str = "Save world as";
/// How long the closing prompt or the picker may take to open and settle.
pub(super) const PROMPT_BUDGET: Duration = Duration::from_secs(20);
/// How long a saved editor may keep its dirty marker before it needs
/// another save.
const DIRTY_GRACE: Duration = Duration::from_secs(2);
/// A save that deletes one layer and adds another leaves the new layer
/// unsaved, so a World can need a second save.
const SAVE_ROUNDS: usize = 3;

pub(super) enum WorldRunErr {
    Refused(String),
    Unverified(String),
}

impl From<String> for WorldRunErr {
    fn from(reason: String) -> Self {
        Self::Unverified(reason)
    }
}

impl From<&str> for WorldRunErr {
    fn from(reason: &str) -> Self {
        Self::Unverified(reason.into())
    }
}

pub(super) struct WorldSave {
    pub(super) plan: WorldPlan,
    route: Route,
}

enum Route {
    Named(Box<NamedRoute>),
    New(NewWorld),
}

struct NamedRoute {
    named: NamedWorld,
    before: WorldBundle,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct HeldLayers {
    world_path: String,
    layers: Vec<String>,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct FileLayers {
    world_path: String,
    absolute_path: PathBuf,
    layers: BTreeSet<String>,
}

impl FileLayers {
    async fn read(inspection: &WorkbenchInspection<'_>, resource: &str) -> Result<Self, String> {
        inspection
            .guarded_client()
            .helper()
            .call_current("EWC_WorldFileLayers", json!({"resourceName": resource}))
            .await
            .map_err(|err| err.to_string())
    }

    fn original(
        &self,
        surface: &SaveSurface,
        window: &WindowSnapshot,
    ) -> Result<Option<WorldBundle>, String> {
        let [document] = surface
            .documents(EditorInventoryTarget::World)
            .map_err(|err| err.to_string())?
        else {
            return Err("the World Editor document could not be identified".into());
        };
        if document.is_unnamed() {
            return Ok(None);
        }
        let label = self
            .world_path
            .strip_prefix('$')
            .and_then(|path| path.split_once(':'));
        let title = window.title().trim_end_matches('*');
        if label.is_none_or(|(project, path)| title != format!("World Editor - {project}/{path}")) {
            return Err(format!(
                "the editor window does not show '{}'",
                self.world_path
            ));
        }
        if !self.absolute_path.is_absolute() {
            return Err(format!(
                "Workbench could not locate the original World '{}' on disk",
                self.world_path
            ));
        }
        let path = self.absolute_path.canonicalize().map_err(|err| {
            format!(
                "could not read the files of the original World '{}': {err}",
                self.world_path
            )
        })?;
        WorldBundle::capture(&path, deadline().map_err(|err| err.to_string())?)
            .map(Some)
            .map_err(|err| err.to_string())
    }
}

/// A fresh World file selected from the project row of the native picker.
#[derive(Clone)]
struct NewWorld {
    path: PathBuf,
    relative: ResourceRelativePath,
    layers: PathBuf,
}

impl NewWorld {
    /// A fresh World in the project root.
    fn unsaved(inspection: &WorkbenchInspection<'_>) -> Result<Self, String> {
        Self::at(inspection, Path::new(&AutoSave::World.filename(0)))
    }

    fn at(inspection: &WorkbenchInspection<'_>, requested: &Path) -> Result<Self, String> {
        let invalid = || {
            format!(
                "'{}' must be a .ent path inside the selected project",
                EnginePath::plain(requested)
            )
        };
        let root = inspection.project_root();
        let stem = picker_stem(requested, "ent").ok_or_else(invalid)?;
        let absolute = root.join(requested);
        let parent = absolute.parent().ok_or_else(invalid)?;
        let parent = parent
            .canonicalize()
            .map_err(|err| format!("destination folder '{}': {err}", EnginePath::plain(parent)))?;
        let path = parent.join(format!("{stem}.ent"));
        let relative = path
            .strip_prefix(root)
            .ok()
            .and_then(|path| ResourceRelativePath::from_path(path).ok())
            .ok_or_else(invalid)?;
        let world = Self {
            path,
            relative,
            layers: parent.join(format!("{stem}_Layers")),
        };
        world.verify_available()?;
        Ok(world)
    }

    /// Nothing occupies the World, its metadata or its layer folder.
    fn verify_available(&self) -> Result<(), String> {
        verify_new_files(
            &self.path,
            &[&self.path.with_extension("ent.meta"), &self.layers],
        )
    }

    fn plan(&self, window: &WindowSnapshot, project: &str) -> WorldPlan {
        WorldPlan {
            window: window.clone(),
            clean_title: format!("World Editor - {project}/{}", self.relative.as_str()),
        }
    }

    fn receipt(&self, files: &WorldBundle) -> SavedEditorDocument {
        let meta = self.path.with_extension("ent.meta");
        let written = files
            .files()
            .filter(|file| file.starts_with(&self.layers) || *file == self.path || *file == meta);
        SavedEditorDocument::World {
            destination: EnginePath::plain(&self.path),
            changed_files: written.map(EnginePath::plain).collect(),
        }
    }
}

impl WorkbenchInspection<'_> {
    pub async fn world_save_as(
        &self,
        destination: &Path,
    ) -> Result<Outcome<WorldSavedAs>, SaveAllErr> {
        let refused = |code: &str, message: String| {
            Outcome::NotDone(NotDone::Refused {
                code: code.into(),
                message,
            })
        };
        let _mutation = WorkbenchMutation::acquire(self.process_id(), self.process_creation())?;
        check_no_pending_mutation(self.process_id(), self.process_creation())?;
        let binding = self
            .guarded_client()
            .helper()
            .world_binding()
            .await
            .map_err(InspectErr::from)?;
        if binding.in_play_mode {
            return Ok(refused("playing", "Workbench is in Play".into()));
        }
        if binding.is_prefab_edit_mode {
            return Ok(refused(
                "prefab-edit-mode",
                "the World Editor is in prefab edit mode".into(),
            ));
        }
        if !binding.has_world_editor || !binding.has_api {
            return Ok(refused(
                "world-editor-unavailable",
                "the World Editor is not open".into(),
            ));
        }
        if !binding.has_world {
            return Ok(refused(
                "no-world",
                "no World is open in the World Editor".into(),
            ));
        }
        let world = match NewWorld::at(self, destination) {
            Ok(world) => world,
            Err(reason) => return Ok(refused("invalid-destination", reason)),
        };
        let uia = WorkbenchUia::start(self.process_id())?;
        let initial = SaveSurface::observe(self, &uia).await?;
        let window = initial
            .window(WORLD_ROOT)
            .ok_or(SaveAllErr::IncompleteInventory)?;
        let plan = world.plan(window, self.project_id());
        let mut opened = uia.subscribe().map_err(ParticleSaveAsErr::from)?;
        Ok(match plan.save_new(&world, self, &uia, &initial).await {
            Ok((receipt, _)) => Outcome::Done(WorldSavedAs::Saved(receipt)),
            Err(WorldRunErr::Refused(reason)) => refused(
                "world-save-refused",
                cancel_new_prompts(&uia, &mut opened, reason).await,
            ),
            Err(WorldRunErr::Unverified(reason)) => Outcome::NotDone(NotDone::Unresolved {
                reason: cancel_new_prompts(&uia, &mut opened, reason).await,
            }),
        })
    }
}

impl SaveSurface {
    pub(super) async fn prepare_world(
        &self,
        inspection: &WorkbenchInspection<'_>,
        uia: &WorkbenchUia,
    ) -> Result<Option<WorldSave>, SaveAllErr> {
        let editor = EditorInventoryTarget::World;
        let documents = self.documents(editor)?;
        let mut save = None;
        // Prefab edit mode saves prefabs, which are documents.
        for document in documents
            .iter()
            .filter(|document| document.dirty() != Some(false) && !document.is_prefab_edit())
        {
            if documents.len() != 1 || document.dirty() != Some(true) {
                return Err(SaveAllErr::UnsupportedEditor {
                    editor,
                    document: document.label().into(),
                });
            }
            let window = self
                .window(WORLD_ROOT)
                .ok_or(SaveAllErr::IncompleteInventory)?
                .clone();
            save = Some(if document.is_unnamed() {
                let world = NewWorld::unsaved(inspection).map_err(SaveAllErr::Document)?;
                WorldSave {
                    plan: world.plan(&window, inspection.project_id()),
                    route: Route::New(world),
                }
            } else {
                let named = inspection
                    .observe_named_world(uia, &window, deadline()?)
                    .await
                    .map_err(|err| SaveAllErr::WorldBinding(err.to_string()))?;
                let clean_title = window
                    .title()
                    .strip_suffix('*')
                    .filter(|_| named.is_dirty())
                    .ok_or(SaveAllErr::EditorChanged)?
                    .to_owned();
                let before = WorldBundle::capture(named.canonical_path(), deadline()?)?;
                WorldSave {
                    plan: WorldPlan {
                        window,
                        clean_title,
                    },
                    route: Route::Named(Box::new(NamedRoute { named, before })),
                }
            });
        }
        Ok(save)
    }
}

/// Each row, a name and a `$project:path`, of the closing prompt that the
/// World Editor `editor` opens while it has unsaved changes. A clean editor
/// would close without asking. Cancel then keeps the editor and every file.
/// `None` when the prompt lists its files in an unknown form.
pub(super) async fn closing_rows(
    inspection: &WorkbenchInspection<'_>,
    uia: &WorkbenchUia,
    editor: &WindowSnapshot,
    end: Instant,
) -> Result<Option<Vec<(String, String)>>, String> {
    let editor = editor.handle();
    let watch = EditorWatch::new(uia, editor).map_err(|err| err.to_string())?;
    let mut context = watch.context().map_err(|err| err.to_string())?;
    let client = inspection.guarded_client();
    let native = tokio::spawn(async move {
        let request = json!({"moduleName": "WorldEditor"});
        client
            .call::<_, IgnoredAny>("EWC_WbModClose", request, Some(PROMPT_BUDGET))
            .await
    });
    let caught = loop {
        uia.request_window_refresh()
            .map_err(|err| err.to_string())?;
        if let Some(caught) = context.try_any_modal().map_err(|err| err.to_string())? {
            break caught;
        }
        if Instant::now() >= end {
            native.abort();
            return Err("closing the dirty World Editor opened no prompt".into());
        }
        sleep(SAVE_OBSERVATION_INTERVAL).await;
    };
    let prompt = caught.event().window().clone();
    let expected = prompt.title() == PROMPT_TITLE
        && prompt.owner() == Some(editor)
        && caught.event().related_editors() == [editor];
    let dialog = caught
        .into_save_set_dialog()
        .filter(|_| expected)
        .ok_or_else(|| format!("Workbench opened an unexpected prompt: {}", prompt.title()))?;
    let rows = dialog.rows().map(|rows| {
        let owned = |(name, path): (&str, &str)| (name.to_owned(), path.to_owned());
        rows.into_iter().map(owned).collect::<Vec<_>>()
    });
    dialog.cancel().await.map_err(|err| err.to_string())?;
    // Workbench answers the close call once the prompt is gone.
    let _ = timeout_at(end.into(), native).await;
    Ok(rows)
}

impl WorldSave {
    /// Save the World and return its receipt with the files as saved.
    /// `attempt` receives the pending record of a named World's save.
    pub(super) async fn save(
        &mut self,
        inspection: &WorkbenchInspection<'_>,
        uia: &WorkbenchUia,
        initial: &SaveSurface,
        resources: &ResourceManagerInventory,
        attempt: &mut Option<Attempt>,
    ) -> Result<(SavedEditorDocument, WorldBundle), WorldRunErr> {
        match &mut self.route {
            Route::New(world) => self.plan.save_new(world, inspection, uia, initial).await,
            Route::Named(route) => {
                self.plan
                    .save_named(route, inspection, uia, initial, resources, attempt)
                    .await
            }
        }
    }

    /// Whether a named World is as dirty, and its files as they were, as
    /// before its save.
    pub(super) async fn unchanged_since_prepare(
        &self,
        inspection: &WorkbenchInspection<'_>,
        uia: &WorkbenchUia,
        initial: &SaveSurface,
    ) -> bool {
        let Route::Named(route) = &self.route else {
            return false;
        };
        let observe = || self.plan.observe(&route.named, inspection, uia, initial);
        let Ok(named) = observe().await else {
            return false;
        };
        let Ok(end) = deadline() else {
            return false;
        };
        named.is_dirty()
            && matches!(WorldBundle::capture(named.canonical_path(), end), Ok(after) if route.before == after)
            && observe().await.is_ok_and(|named| named.is_dirty())
    }
}

impl WorldPlan {
    /// Save until the editor is clean, each round against the changes it
    /// was expected to make.
    async fn save_named(
        &self,
        route: &mut NamedRoute,
        inspection: &WorkbenchInspection<'_>,
        uia: &WorkbenchUia,
        initial: &SaveSurface,
        resources: &ResourceManagerInventory,
        attempt: &mut Option<Attempt>,
    ) -> Result<(SavedEditorDocument, WorldBundle), WorldRunErr> {
        let (pid, created) = (inspection.process_id(), inspection.process_creation());
        let mut changed = BTreeSet::new();
        for _ in 0..SAVE_ROUNDS {
            let expected = self
                .announce(route, inspection, uia, initial)
                .await
                .map_err(WorldRunErr::Refused)?;
            let evidence = route
                .before
                .save_evidence(&expected)
                .map_err(|err| WorldRunErr::Refused(err.to_string()))?;
            let record = Attempt::available_world_record(pid, created)
                .and_then(|record| {
                    let world = route.named.canonical_path();
                    Attempt::begin_world(record, pid, created, world, evidence)
                })
                .map_err(|err| WorldRunErr::Refused(err.to_string()))?;
            *attempt = Some(record);
            let (observed, after) = self
                .save_round(route, &expected, inspection, uia, initial, resources)
                .await?;
            changed.extend(
                route
                    .before
                    .changed_files(&after)
                    .map_err(|err| err.to_string())?,
            );
            if !observed.is_dirty() {
                let receipt = SavedEditorDocument::World {
                    destination: EnginePath::plain(observed.canonical_path()),
                    changed_files: changed.iter().map(|path| EnginePath::plain(path)).collect(),
                };
                return Ok((receipt, after));
            }
            if attempt.take().and_then(Attempt::settle).is_some() {
                return Err("the World save record could not be removed".into());
            }
            route.before = after;
        }
        Err("the World Editor stayed dirty after repeated saves".into())
    }

    /// The changes the editor will save, read from its closing prompt.
    /// Cancel then keeps the dirty editor and every file.
    async fn announce(
        &self,
        route: &NamedRoute,
        inspection: &WorkbenchInspection<'_>,
        uia: &WorkbenchUia,
        initial: &SaveSurface,
    ) -> Result<ExpectedWorldFiles, String> {
        let observe = || self.observe(&route.named, inspection, uia, initial);
        // A clean editor would close without asking.
        if !observe().await?.is_dirty() {
            return Err("the World Editor is no longer dirty".into());
        }
        let end = Instant::now()
            .checked_add(PROMPT_BUDGET)
            .ok_or("the World closing prompt has no deadline")?;
        let rows = closing_rows(inspection, uia, &self.window, end).await?;
        let dirty = timeout_at(end.into(), async {
            loop {
                if let Ok(named) = observe().await {
                    break named.is_dirty();
                }
                sleep(SAVE_OBSERVATION_INTERVAL).await;
            }
        })
        .await
        .map_err(|_| "the World Editor did not answer after its closing prompt was cancelled")?;
        if !dirty {
            return Err("the World Editor is no longer dirty".into());
        }
        let rows = rows.ok_or("the World closing prompt lists its files in an unknown form")?;
        let held: HeldLayers = inspection
            .guarded_client()
            .helper()
            .call_unverified("EWC_WorldLayers", json!({}))
            .await
            .map_err(|err| err.to_string())?;
        if held.world_path != route.named.world_binding().editor_world_path {
            return Err("the original World binding changed".into());
        }
        route
            .before
            .announced(inspection.project_id(), &rows, &held.layers)
            .map_err(|err| err.to_string())
    }

    /// One save, with the editor and the files it left. The editor can
    /// still be dirty when the save wrote what the closing prompt listed.
    async fn save_round(
        &self,
        route: &NamedRoute,
        expected: &ExpectedWorldFiles,
        inspection: &WorkbenchInspection<'_>,
        uia: &WorkbenchUia,
        initial: &SaveSurface,
        resources: &ResourceManagerInventory,
    ) -> Result<(NamedWorld, WorldBundle), WorldRunErr> {
        let observe = || self.observe(&route.named, inspection, uia, initial);
        let capture = |named: &NamedWorld| {
            deadline().map_err(|err| err.to_string()).and_then(|end| {
                WorldBundle::capture(named.canonical_path(), end).map_err(|err| err.to_string())
            })
        };
        let current = observe().await?;
        let mut diagnostic = None;
        let mut returned = false;
        if current.is_dirty() {
            let still_unchanged = capture(&current)?;
            if !route
                .before
                .changed_files(&still_unchanged)
                .map_err(|err| err.to_string())?
                .is_empty()
            {
                return Err("World files changed while the editor remained dirty".into());
            }
            inspection
                .require_same_resources(resources)
                .await
                .map_err(|err| err.to_string())?;
            let current = observe().await?;
            if current.is_dirty() {
                route
                    .before
                    .verify_save_access(expected, deadline().map_err(|err| err.to_string())?)
                    .map_err(|err| WorldRunErr::Refused(err.to_string()))?;
                diagnostic = Self::dispatch(inspection, &current).await?;
                returned = diagnostic.is_none();
            }
        }
        // Files are read once the save has returned, never while it may
        // still be writing.
        let end = deadline().map_err(|err| err.to_string())?;
        let started = Instant::now();
        let mut last = diagnostic.unwrap_or_else(|| "the World Editor remains dirty".into());
        let (observed, after) = timeout_at(end.into(), async {
            loop {
                let named = observe().await?;
                if !named.is_dirty() || (returned && started.elapsed() >= DIRTY_GRACE) {
                    let files = WorldBundle::capture(named.canonical_path(), end)
                        .map_err(|err| err.to_string())?;
                    match route.before.verify_expected_files(&files, expected) {
                        Ok(()) => return Ok::<_, WorldRunErr>((named, files)),
                        Err(
                            err @ (WorldBundleErr::RemovalMismatch { .. }
                            | WorldBundleErr::NotRewritten { .. }),
                        ) => last = err.to_string(),
                        Err(err) => return Err(err.to_string().into()),
                    }
                }
                sleep(SAVE_OBSERVATION_INTERVAL).await;
            }
        })
        .await
        .map_err(|_| WorldRunErr::Unverified(last))??;
        if observed.is_dirty() {
            return Ok((observed, after));
        }
        let final_world = observe().await?;
        if final_world.is_dirty() {
            return Err("the World Editor became dirty again before its save could settle".into());
        }
        if capture(&final_world)? != after {
            return Err("the World files changed again before their save could settle".into());
        }
        Ok((observed, after))
    }

    async fn dispatch(
        inspection: &WorkbenchInspection<'_>,
        current: &NamedWorld,
    ) -> Result<Option<String>, WorldRunErr> {
        inspection
            .check_pending_particle()
            .map_err(|err| err.to_string())?;
        let client = inspection.guarded_client();
        let expectation = BoundWorldSaveExpectation::new(
            current.helper_ping(),
            current.world_binding(),
            current.resource_name(),
        );
        match client.helper().save_bound_world(expectation).await {
            Ok(reply)
                if reply.status == BoundWorldSaveStatus::Error
                    && !reply.dispatch_attempted
                    && !reply.save_accepted =>
            {
                Err(WorldRunErr::Refused(
                    format!("{} {}", reply.code, reply.message).trim().into(),
                ))
            }
            Ok(reply) if reply.code == "world-binding-changed-after-dispatch" => {
                Err(reply.message.into())
            }
            Ok(reply) if !reply.save_accepted || reply.status == BoundWorldSaveStatus::Error => {
                Ok(Some(
                    format!("{} {}", reply.code, reply.message)
                        .trim()
                        .to_owned(),
                ))
            }
            Ok(_) => Ok(None),
            Err(err) if definitely_not_sent(&err) => Err(WorldRunErr::Refused(err.to_string())),
            Err(err) => Ok(Some(err.to_string())),
        }
    }

    /// The same named World in the same window, as it is now.
    async fn observe(
        &self,
        original: &NamedWorld,
        inspection: &WorkbenchInspection<'_>,
        uia: &WorkbenchUia,
        initial: &SaveSurface,
    ) -> Result<NamedWorld, String> {
        let surface = inspection
            .verify_save_surface(uia, initial, None, Some(self), &[])
            .await
            .map_err(|err| err.to_string())?;
        let window = surface
            .window(WORLD_ROOT)
            .ok_or("the original World Editor is unavailable")?;
        let named = inspection
            .observe_named_world(uia, window, deadline().map_err(|err| err.to_string())?)
            .await
            .map_err(|err| err.to_string())?;
        if named.canonical_path() != original.canonical_path()
            || named.resource_name() != original.resource_name()
            || named.world_binding() != original.world_binding()
            || named.helper_ping().runtime_generation()
                != original.helper_ping().runtime_generation()
            || named.helper_ping().helper_source_tag() != original.helper_ping().helper_source_tag()
        {
            return Err("the original World binding or helper generation changed".into());
        }
        Ok(named)
    }

    /// Save the open World under a new name through the World Editor's picker.
    async fn save_new(
        &self,
        world: &NewWorld,
        inspection: &WorkbenchInspection<'_>,
        uia: &WorkbenchUia,
        initial: &SaveSurface,
    ) -> Result<(SavedEditorDocument, WorldBundle), WorldRunErr> {
        let refused = |reason: String| WorldRunErr::Refused(reason);
        let surface = inspection
            .verify_save_surface(uia, initial, None, Some(self), &[])
            .await
            .map_err(|err| refused(err.to_string()))?;
        if surface.window(WORLD_ROOT) != Some(&self.window) {
            return Err(refused("the World Editor changed before its save".into()));
        }
        world.verify_available().map_err(refused)?;
        let expected = FileLayers::read(inspection, "").await.map_err(refused)?;
        let original = expected.original(&surface, &self.window).map_err(refused)?;
        let client = inspection.guarded_client();
        let watch =
            EditorWatch::new(uia, self.window.handle()).map_err(|err| refused(err.to_string()))?;
        let mut context = watch.context().map_err(|err| refused(err.to_string()))?;
        let end = Instant::now()
            .checked_add(PROMPT_BUDGET)
            .ok_or("the World save has no deadline")?;
        // Workbench answers this call once the picker has closed.
        let action = if original.is_some() {
            "Save World As"
        } else {
            "Save World"
        };
        let native = tokio::spawn(async move {
            let request = json!({
                "moduleName": "WorldEditor",
                "menuPath": ["File", action],
                "keepFocus": true,
            });
            client
                .call::<_, IgnoredAny>("EWC_ModExecuteAction", request, Some(PROMPT_BUDGET))
                .await
        });
        let destination = world.clone();
        let name = EnginePath::plain(&world.relative.as_path().with_extension(""));
        let accepted = answer_save_picker(
            inspection,
            uia,
            &self.window,
            &mut context,
            end,
            PICKER_TITLE,
            &name,
            move || destination.verify_available(),
        )
        .await;
        let unknown = match accepted {
            Ok(unknown) => unknown,
            Err(reason) => {
                native.abort();
                return Err(refused(reason));
            }
        };
        let mut last = String::new();
        let saved = timeout_at(end.into(), async {
            loop {
                match self
                    .observe_new(world, &expected, inspection, uia, initial)
                    .await
                {
                    Ok(files) => return files,
                    Err(reason) => last = reason,
                }
                sleep(SAVE_OBSERVATION_INTERVAL).await;
            }
        })
        .await;
        // The reply is the same for a save and for a cancelled picker.
        drop(native);
        let files = saved.map_err(|_| {
            format!(
                "'{name}.ent' could not be verified. {}",
                unknown.unwrap_or(last)
            )
        })?;
        if let Some(original) = original {
            original
                .verify_current(deadline().map_err(|err| err.to_string())?)
                .map_err(|err| {
                    format!(
                        "original World '{}': {err}",
                        EnginePath::plain(original.world_path())
                    )
                })?;
        }
        Ok((world.receipt(&files), files))
    }

    /// The files of `world`, once this window shows it saved and registered.
    async fn observe_new(
        &self,
        world: &NewWorld,
        expected: &FileLayers,
        inspection: &WorkbenchInspection<'_>,
        uia: &WorkbenchUia,
        initial: &SaveSurface,
    ) -> Result<WorldBundle, String> {
        let surface = inspection
            .verify_save_surface(uia, initial, None, Some(self), &[])
            .await
            .map_err(|err| err.to_string())?;
        let window = self
            .clean_window(&surface)
            .ok_or("the World Editor does not show the new World")?;
        let end = deadline().map_err(|err| err.to_string())?;
        let named = inspection
            .observe_named_world(uia, window, end)
            .await
            .map_err(|err| err.to_string())?;
        let destination = world
            .path
            .canonicalize()
            .map_err(|err| format!("'{}': {err}", EnginePath::plain(&world.path)))?;
        if named.is_dirty() || named.canonical_path() != destination {
            return Err("the World Editor shows a different World".into());
        }
        let files =
            WorldBundle::capture(named.canonical_path(), end).map_err(|err| err.to_string())?;
        let expected_files = std::iter::once(world.path.with_extension("ent.meta")).chain(
            expected
                .layers
                .iter()
                .map(|layer| world.layers.join(format!("{layer}.layer"))),
        );
        if let Some(missing) = expected_files
            .into_iter()
            .find(|path| !files.contains(path))
        {
            return Err(format!(
                "the new World is missing '{}'",
                EnginePath::plain(&missing)
            ));
        }
        let reopened = FileLayers::read(inspection, named.resource_name()).await?;
        if reopened.layers != expected.layers {
            return Err(format!(
                "the layers of '{}' differ from the source World",
                named.resource_name()
            ));
        }
        Ok(files)
    }
}
