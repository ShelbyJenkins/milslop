//! Saves for the editors whose documents are project files. Only an untitled
//! behavior tree needs a picker.

use std::{collections::BTreeMap, fs, io};

use serde::{Deserialize, de::IgnoredAny};
use serde_json::json;
use sha2::{Digest, Sha256};

use super::{
    world::{PROMPT_BUDGET, closing_rows},
    *,
};
use crate::{
    DocumentTabEndpoint, EditorWatch, ModalContext, TabTarget, UiaEvent,
    primitives::WbPing,
    workbench::{
        runs_as_created,
        workflows::resource_file::{SaveAccess, metadata_resource_name, resource_name_parts},
    },
};

const DOCUMENT_SAVE_BUDGET: Duration = Duration::from_secs(20);
const TREE_PICKER_TITLE: &str = "Save behavior tree file as";

/// The editors that show each document in a tab, in save order.
pub(super) const TAB_EDITORS: [EditorInventoryTarget; 4] = [
    EditorInventoryTarget::Script,
    EditorInventoryTarget::Audio,
    EditorInventoryTarget::Behavior,
    EditorInventoryTarget::ProceduralAnimation,
];

/// The editors whose File > Save writes only the selected tab.
const SELECTED_TAB_SAVERS: [EditorInventoryTarget; 2] = [
    EditorInventoryTarget::Behavior,
    EditorInventoryTarget::ResourceManager,
];

/// The file types an animation workspace stores its data in.
const WORKSPACE_MEMBERS: [&str; 6] = ["ast", "asi", "agr", "agf", "asy", "aex"];

/// An animation and the text source that Workbench builds it from.
const ANIMATION_FILES: [&str; 2] = ["anm", "txa"];

/// A document's file with its metadata and sidecars, as they were when captured.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct DocumentFiles {
    path: PathBuf,
    /// The other files an animation workspace stores its data in.
    members: Vec<PathBuf>,
    digests: BTreeMap<PathBuf, [u8; 32]>,
}

/// One editor's dirty documents and the files they show.
pub(super) struct DocumentPlan {
    pub(super) editor: EditorInventoryTarget,
    /// The runtime ID of the window or tab that shows each document.
    pub(super) documents: Vec<Vec<i32>>,
    before: Vec<DocumentFiles>,
    /// The dirty tabs to select and save in turn when a save writes only the
    /// selected one. A further tab is selected again without a save.
    tabs: Vec<TabTarget>,
    /// The file for an untitled behavior tree, which is this plan's only
    /// document. `documents` and `tabs` stay empty, because saving such a
    /// tree changes which tab shows what.
    new_tree: Option<NewTree>,
}

/// The new project file that an untitled behavior tree is saved to.
#[derive(Clone)]
struct NewTree {
    path: PathBuf,
    /// The file name without `.bt`, which the picker adds.
    name: String,
    label: String,
}

#[derive(Deserialize)]
struct TableSave {
    #[serde(with = "crate::IntBool")]
    saved: bool,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct MenuAction {
    #[serde(with = "crate::IntBool")]
    native_return: bool,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct CurrentScript {
    current_file: String,
}

#[derive(Deserialize)]
struct LocatedDocument {
    resources: Vec<String>,
}

#[derive(Deserialize)]
struct ResourcePaths {
    paths: Vec<String>,
}

impl DocumentFiles {
    /// The registered resource of the inspected project that `shown`, an
    /// absolute path with forward slashes, names.
    async fn observe_registered(
        inspection: &WorkbenchInspection<'_>,
        shown: &str,
    ) -> Result<Self, String> {
        let (path, _) = Self::registered(inspection, shown).await?;
        Self::capture(&path, &[])
    }

    /// The file and resource name of the registered resource of the inspected
    /// project that `shown`, an absolute path with forward slashes, names.
    async fn registered(
        inspection: &WorkbenchInspection<'_>,
        shown: &str,
    ) -> Result<(PathBuf, String), String> {
        let root = inspection
            .project_root()
            .canonicalize()
            .map_err(|err| err.to_string())?;
        let path = Path::new(shown)
            .canonicalize()
            .map_err(|err| format!("could not resolve '{shown}': {err}"))?;
        let wire = EnginePath::plain(&path).replace('\\', "/");
        let relative = path
            .strip_prefix(&root)
            .ok()
            .and_then(Path::to_str)
            .filter(|_| wire.eq_ignore_ascii_case(shown))
            .ok_or_else(|| format!("'{shown}' is not a file in the inspected project"))?
            .replace('\\', "/");
        let lookup = inspection
            .guarded_client()
            .stock()
            .get_relative_path(&wire)
            .await
            .map_err(|err| err.to_string())?;
        let resource = lookup.rel_path.replace('\\', "/");
        let mut meta = path.clone().into_os_string();
        meta.push(".meta");
        let registered = lookup.error_string.is_empty()
            && resource_name_parts(&resource)
                .is_some_and(|(_, shown)| shown.eq_ignore_ascii_case(&relative))
            && fs::read_to_string(meta)
                .ok()
                .as_deref()
                .and_then(metadata_resource_name)
                .is_some_and(|name| name.eq_ignore_ascii_case(&resource));
        if !registered {
            return Err(format!(
                "Workbench did not resolve '{shown}' as a registered project resource"
            ));
        }
        Ok((path, resource))
    }

    /// The workspace that the Animation Editor's title names, with the files
    /// it stores its data in. The title gives a path and no project. The
    /// editor names no unsaved animation, so `animations` adds every
    /// animation of the project.
    async fn observe_workspace(
        inspection: &WorkbenchInspection<'_>,
        label: &str,
        animations: bool,
    ) -> Result<Self, String> {
        let root = inspection
            .project_root()
            .canonicalize()
            .map_err(|err| err.to_string())?;
        let mut folders = Vec::new();
        if animations {
            folders.push(root.clone());
        }
        let root = EnginePath::plain(&root).replace('\\', "/");
        let (path, _) = Self::registered(inspection, &format!("{root}/{label}")).await?;
        let mut members = Vec::new();
        while let Some(folder) = folders.pop() {
            let unreadable =
                |err: io::Error| format!("could not read '{}': {err}", EnginePath::plain(&folder));
            for entry in folder.read_dir().map_err(unreadable)? {
                let entry = entry.map_err(unreadable)?;
                let file = entry.path();
                if entry.file_type().map_err(unreadable)?.is_dir() {
                    folders.push(file);
                } else if ANIMATION_FILES.iter().any(|kind| {
                    file.extension()
                        .is_some_and(|extension| extension.eq_ignore_ascii_case(kind))
                }) {
                    members.push(file);
                }
            }
        }
        let mut outside = Vec::new();
        let mut unread = vec![path.clone()];
        while let Some(file) = unread.pop() {
            let text = fs::read_to_string(&file)
                .map_err(|err| format!("could not read '{}': {err}", EnginePath::plain(&file)))?;
            // Each quoted value that names a resource of a member type.
            for name in text.split('"') {
                let Some((_, relative)) = resource_name_parts(name).filter(|(_, relative)| {
                    WORKSPACE_MEMBERS
                        .iter()
                        .any(|kind| has_extension(relative, kind))
                }) else {
                    continue;
                };
                let shown = format!("{root}/{relative}");
                if !Path::new(&shown).exists() {
                    outside.push(name.to_owned());
                    continue;
                }
                let (member, resource) = Self::registered(inspection, &shown)
                    .await
                    .map_err(|err| format!("the workspace uses '{name}': {err}"))?;
                if !resource.eq_ignore_ascii_case(name) {
                    return Err(format!(
                        "the workspace uses '{name}', and the project file is '{resource}'"
                    ));
                }
                if member != path && !members.contains(&member) {
                    members.push(member.clone());
                    unread.push(member);
                }
            }
        }
        // Workbench writes no packed file, so a save leaves such a member as it is.
        if !outside.is_empty() {
            let located: ResourcePaths = inspection
                .guarded_client()
                .helper()
                .call_current("EWC_ResourcePath", json!({"resources": outside}))
                .await
                .map_err(|err| err.to_string())?;
            if located.paths.len() != outside.len() {
                return Err("Workbench did not locate every file the workspace uses".into());
            }
            let on_disk = |path: &String| !path.is_empty() && Path::new(path).exists();
            let mut located = outside.iter().zip(&located.paths);
            if let Some((name, _)) = located.find(|(_, path)| on_disk(path)) {
                return Err(format!(
                    "the workspace uses '{name}', which is a file outside the inspected project"
                ));
            }
        }
        Self::capture(&path, &members)
    }

    /// The project file that a graph editor's title names for its selected tab `label`.
    async fn observe_titled(
        inspection: &WorkbenchInspection<'_>,
        uia: &WorkbenchUia,
        editor: EditorInventoryTarget,
        label: &str,
    ) -> Result<Self, String> {
        let project = inspection.project_id();
        let end = deadline().map_err(|err| err.to_string())?;
        let relative = loop {
            let windows = uia.observe_windows().await.map_err(|err| err.to_string())?;
            let title = windows
                .iter()
                .find(|window| window.automation_id() == editor.root())
                .map_or("", WindowSnapshot::title);
            let named = if editor == EditorInventoryTarget::Behavior {
                // `Behavior Editor - <context> - <project>/<path>`
                let marker = format!(" - {project}/");
                let mut parts = title.split(marker.as_str()).skip(1);
                parts.next().filter(|path| {
                    parts.next().is_none()
                        && Path::new(path)
                            .file_name()
                            .is_some_and(|name| name == label)
                })
            } else {
                // `<editor> - $<project>:<path>`, with `*` while unsaved
                title
                    .split_once(" - $")
                    .map(|(_, shown)| shown.strip_suffix('*').unwrap_or(shown))
                    .and_then(|shown| shown.strip_prefix(project))
                    .and_then(|shown| shown.strip_prefix(':'))
                    .filter(|path| *path == label)
            };
            match named {
                Some(path) => break path.to_owned(),
                // The title follows a tab selection a moment later.
                None if Instant::now() < end => sleep(SAVE_OBSERVATION_INTERVAL).await,
                None => {
                    return Err(format!(
                        "the title '{title}' does not name '{label}' in the inspected project"
                    ));
                }
            }
        };
        let root = inspection
            .project_root()
            .canonicalize()
            .map_err(|err| err.to_string())?;
        let root = EnginePath::plain(&root).replace('\\', "/");
        Self::observe_registered(inspection, &format!("{root}/{relative}")).await
    }

    /// The project script that the selected Script Editor tab `label` shows.
    async fn observe_script(
        inspection: &WorkbenchInspection<'_>,
        label: &str,
    ) -> Result<Self, String> {
        let outside = || format!("the script '{label}' is not a file in the inspected project");
        let shown: CurrentScript = inspection
            .guarded_client()
            .helper()
            .call_current("EWC_ScriptEditor", json!({"action": "getCurrentFile"}))
            .await
            .map_err(|err| err.to_string())?;
        let relative = Path::new(&shown.current_file);
        if relative.is_absolute()
            || !relative
                .file_name()
                .is_some_and(|name| name.eq_ignore_ascii_case(label))
        {
            return Err(format!(
                "the Script Editor shows '{}' for the tab '{label}'",
                shown.current_file
            ));
        }
        let root = inspection
            .project_root()
            .canonicalize()
            .map_err(|err| err.to_string())?;
        let path = root.join(relative).canonicalize().map_err(|_| outside())?;
        if !path.starts_with(&root) {
            return Err(outside());
        }
        Self::capture(&path, &[])
    }

    /// The project file of the document in the Resource Manager's selected
    /// tab `label`. A tab shows only a file name.
    async fn observe_located(
        inspection: &WorkbenchInspection<'_>,
        label: &str,
    ) -> Result<Self, String> {
        let located: LocatedDocument = inspection
            .guarded_client()
            .helper()
            .call_current("EWC_RmDocuments", json!({"action": "locate"}))
            .await
            .map_err(|err| err.to_string())?;
        let [resource] = located.resources.as_slice() else {
            return Err(format!(
                "the Resource Manager did not locate the file of '{label}'"
            ));
        };
        let relative = resource_name_parts(resource)
            .map(|(_, relative)| relative)
            .filter(|relative| {
                Path::new(relative)
                    .file_name()
                    .is_some_and(|name| name.eq_ignore_ascii_case(label))
            })
            .ok_or_else(|| format!("the Resource Manager located '{resource}' for '{label}'"))?;
        let root = inspection
            .project_root()
            .canonicalize()
            .map_err(|err| err.to_string())?;
        let root = EnginePath::plain(&root).replace('\\', "/");
        match Self::registered(inspection, &format!("{root}/{relative}")).await {
            Ok((path, registered)) if registered.eq_ignore_ascii_case(resource) => {
                Self::capture(&path, &[])
            }
            _ => Err(format!(
                "'{resource}' is not a registered file of the inspected project"
            )),
        }
    }

    /// The project files that the World Editor `editor` lists in its closing
    /// prompt as unsaved. Its title names none of them in prefab edit mode.
    async fn observe_closing(
        inspection: &WorkbenchInspection<'_>,
        uia: &WorkbenchUia,
        editor: &WindowSnapshot,
    ) -> Result<Vec<Self>, String> {
        let end = Instant::now()
            .checked_add(PROMPT_BUDGET)
            .ok_or("the World closing prompt has no deadline")?;
        let rows = closing_rows(inspection, uia, editor, end)
            .await?
            .filter(|rows| !rows.is_empty())
            .ok_or("the World closing prompt lists its files in an unknown form")?;
        let root = inspection
            .project_root()
            .canonicalize()
            .map_err(|err| err.to_string())?;
        let root = EnginePath::plain(&root).replace('\\', "/");
        let prefix = format!("${}:", inspection.project_id());
        let mut files = Vec::new();
        for (_, shown) in &rows {
            let relative = shown
                .strip_prefix(&prefix)
                .ok_or_else(|| format!("'{shown}' is not a file of the inspected project"))?;
            files.push(Self::observe_registered(inspection, &format!("{root}/{relative}")).await?);
        }
        Ok(files)
    }

    /// A string table also owns its locale sidecars.
    fn capture(path: &Path, members: &[PathBuf]) -> Result<Self, String> {
        let unreadable = |err: io::Error| {
            format!(
                "could not read the files of '{}': {err}",
                EnginePath::plain(path)
            )
        };
        let lowercase = |name: Option<&std::ffi::OsStr>| {
            name.and_then(|name| name.to_str())
                .map(str::to_lowercase)
                .ok_or_else(|| unreadable(io::ErrorKind::InvalidInput.into()))
        };
        let (name, stem) = (lowercase(path.file_name())?, lowercase(path.file_stem())?);
        let parent = path
            .parent()
            .ok_or_else(|| unreadable(io::ErrorKind::InvalidInput.into()))?;
        let mut digests = BTreeMap::new();
        for entry in parent.read_dir().map_err(unreadable)? {
            let entry = entry.map_err(unreadable)?;
            let other = entry.file_name().to_string_lossy().to_lowercase();
            let sidecar = has_extension(&name, "st")
                && other
                    .strip_prefix(&stem)
                    .and_then(|rest| rest.strip_prefix('.'))
                    .is_some_and(|rest| {
                        has_extension(rest.strip_suffix(".meta").unwrap_or(rest), "conf")
                    });
            if other == name || other == format!("{name}.meta") || sidecar {
                let bytes = fs::read(entry.path()).map_err(unreadable)?;
                digests.insert(entry.path(), Sha256::digest(bytes).into());
            }
        }
        if !digests.contains_key(path) {
            return Err(unreadable(io::ErrorKind::NotFound.into()));
        }
        for member in members {
            let mut meta = member.clone().into_os_string();
            meta.push(".meta");
            let meta = PathBuf::from(meta);
            // An animation's text source has no metadata of its own.
            let files = [Some(member.clone()), meta.exists().then_some(meta)];
            for file in files.into_iter().flatten() {
                let bytes = fs::read(&file).map_err(unreadable)?;
                digests.insert(file, Sha256::digest(bytes).into());
            }
        }
        Ok(Self {
            path: path.to_owned(),
            members: members.to_vec(),
            digests,
        })
    }

    fn current(&self) -> Result<Self, String> {
        Self::capture(&self.path, &self.members)
    }

    fn verify_save_access(&self) -> Result<(), String> {
        for path in self.digests.keys() {
            if path
                .extension()
                .is_some_and(|extension| extension != "meta")
            {
                SaveAccess::WriteFile.check(path).map_err(|err| {
                    format!("'{}' cannot be written: {err}", EnginePath::plain(path))
                })?;
            }
        }
        Ok(())
    }

    pub(super) fn verify_current(&self) -> Result<(), String> {
        if self.current()? == *self {
            Ok(())
        } else {
            Err(format!(
                "the files of '{}' changed after verification",
                EnginePath::plain(&self.path)
            ))
        }
    }

    /// The files a save rewrote, when it rewrote the document and kept the
    /// rest. A workspace save rewrites the files that hold the edit, and can
    /// leave the workspace file as it was.
    fn saved_files(&self, after: &Self) -> Option<Vec<String>> {
        let changed: Vec<_> = after
            .digests
            .iter()
            .filter(|(path, digest)| self.digests.get(*path) != Some(*digest))
            .map(|(path, _)| path)
            .collect();
        let metadata = |path: &&PathBuf| path.extension().is_some_and(|kind| kind == "meta");
        let mut meta = self.path.clone().into_os_string();
        meta.push(".meta");
        let meta = PathBuf::from(meta);
        let (rewritten, kept) = if self.members.is_empty() {
            (changed.contains(&&self.path), !changed.contains(&&meta))
        } else {
            (!changed.iter().all(metadata), !changed.iter().any(metadata))
        };
        (rewritten && kept && self.digests.keys().eq(after.digests.keys())).then(|| {
            changed
                .into_iter()
                .map(|path| EnginePath::plain(path))
                .collect()
        })
    }
}

impl NewTree {
    /// A fresh file in the project root. `ordinal` tells apart the trees of one save.
    fn unsaved(inspection: &WorkbenchInspection<'_>, ordinal: u64) -> Result<Self, String> {
        let label = AutoSave::Tree.filename(ordinal);
        let name = label.trim_end_matches(".bt").to_owned();
        let root = inspection
            .project_root()
            .canonicalize()
            .map_err(|err| err.to_string())?;
        let tree = Self {
            path: root.join(&label),
            name,
            label,
        };
        tree.verify_available()?;
        Ok(tree)
    }

    /// Nothing occupies the file or its metadata, and its folder takes a new file.
    fn verify_available(&self) -> Result<(), String> {
        verify_new_files(&self.path, &[&self.path.with_extension("bt.meta")])
    }

    async fn answer_picker(
        &self,
        inspection: &WorkbenchInspection<'_>,
        uia: &WorkbenchUia,
        editor: &WindowSnapshot,
        context: &mut ModalContext<'_>,
        end: Instant,
    ) -> Result<Option<String>, String> {
        let tree = self.clone();
        let (title, name) = (TREE_PICKER_TITLE, self.name.as_str());
        answer_save_picker(
            inspection,
            uia,
            editor,
            context,
            end,
            title,
            name,
            move || tree.verify_available(),
        )
        .await
    }
}

/// The file and its companions are absent, and its parent can take a new file.
pub(super) fn verify_new_files(file: &Path, companions: &[&Path]) -> Result<(), String> {
    for path in std::iter::once(file).chain(companions.iter().copied()) {
        match fs::symlink_metadata(path) {
            Err(err) if err.kind() == io::ErrorKind::NotFound => {}
            Err(err) => {
                return Err(format!(
                    "could not inspect '{}': {err}",
                    EnginePath::plain(path)
                ));
            }
            Ok(_) => return Err(format!("'{}' already exists", EnginePath::plain(path))),
        }
    }
    let folder = file
        .parent()
        .ok_or("the destination has no parent folder")?;
    SaveAccess::AddFile.check(folder).map_err(|err| {
        format!(
            "'{}' cannot take a new file: {err}",
            EnginePath::plain(folder)
        )
    })
}

/// Point the Save As picker `title`, which a File menu action opened for
/// `editor`, at the project-relative file `name` and accept it.
/// Returns the error of an accept whose outcome is unknown. Any other failure
/// cancels the picker, which leaves the document without a file.
#[expect(
    clippy::too_many_arguments,
    reason = "one picker answer for two editors"
)]
pub(super) async fn answer_save_picker(
    inspection: &WorkbenchInspection<'_>,
    uia: &WorkbenchUia,
    editor: &WindowSnapshot,
    context: &mut ModalContext<'_>,
    end: Instant,
    title: &str,
    name: &str,
    available: impl Fn() -> Result<(), String> + Send + Sync + 'static,
) -> Result<Option<String>, String> {
    let caught = loop {
        uia.request_window_refresh()
            .map_err(|err| err.to_string())?;
        if let Some(caught) = context.try_any_modal().map_err(|err| err.to_string())? {
            break caught;
        }
        if Instant::now() >= end {
            return Err(format!("the editor opened no '{title}' picker"));
        }
        sleep(SAVE_OBSERVATION_INTERVAL).await;
    };
    let window = caught.event().window();
    if window.title() != title
        || window.owner() != Some(editor.handle())
        || caught.event().related_editors() != [editor.handle()]
    {
        return Err(format!(
            "Workbench opened an unexpected prompt: {}",
            window.title()
        ));
    }
    let picker = caught
        .into_resource_file_dialog()
        .map_err(|err| err.to_string())?;
    let project = inspection.project_id();
    let filled = async {
        picker
            .select_project(project, end)
            .await
            .map_err(|err| err.to_string())?;
        picker
            .set_file_name_before(name, end)
            .await
            .map_err(|err| err.to_string())?;
        available()
    };
    if let Err(reason) = filled.await {
        return Err(match picker.cancel().await {
            Ok(()) => reason,
            Err(err) => format!("{reason}. {err}"),
        });
    }
    let (pid, created) = (inspection.process_id(), inspection.process_creation());
    let accepted = picker
        .accept_before(project, name, end, move |_| {
            if !runs_as_created(pid, created) {
                return Err("the Workbench process changed before accepting Save As".into());
            }
            available()
        })
        .await;
    Ok(accepted.err().map(|err| err.to_string()))
}

impl DocumentPlan {
    /// The label an untitled document shows once this plan saved it.
    pub(super) fn new_label(&self) -> Option<&str> {
        self.new_tree.as_ref().map(|tree| tree.label.as_str())
    }

    /// The editor's name, with the module and File menu action that save
    /// its documents. The modules' own Save leaves a dirty document unsaved.
    const fn route(&self) -> (&'static str, Option<(&'static str, &'static str)>) {
        match self.editor {
            EditorInventoryTarget::Script => ("Script Editor", Some(("ScriptEditor", "Save All"))),
            EditorInventoryTarget::Audio => ("Audio Editor", Some(("AudioEditor", "Save All"))),
            EditorInventoryTarget::ProceduralAnimation => (
                "Procedural Animation Editor",
                Some(("ProcAnimEditor", "Save All")),
            ),
            // No Save All here; Save writes the selected tree.
            EditorInventoryTarget::Behavior => {
                ("Behavior Editor", Some(("BehaviorEditor", "Save")))
            }
            EditorInventoryTarget::Animation => {
                ("Animation Editor", Some(("AnimEditor", "Save Workspace")))
            }
            // Its helper saves the selected document.
            EditorInventoryTarget::ResourceManager => ("Resource Manager", None),
            // A plan is made for it only in prefab edit mode.
            EditorInventoryTarget::World => ("World Editor", Some(("WorldEditor", "Save Prefabs"))),
            EditorInventoryTarget::Localization => ("String Editor", None),
        }
    }

    fn receipt(&self, destination: String, changed_files: Vec<String>) -> SavedEditorDocument {
        match self.editor {
            EditorInventoryTarget::Script => SavedEditorDocument::Script { destination },
            EditorInventoryTarget::Audio => SavedEditorDocument::Audio { destination },
            EditorInventoryTarget::Behavior => SavedEditorDocument::Behavior { destination },
            EditorInventoryTarget::ProceduralAnimation => {
                SavedEditorDocument::ProceduralAnimation { destination }
            }
            EditorInventoryTarget::Animation => SavedEditorDocument::Animation {
                destination,
                changed_files,
            },
            EditorInventoryTarget::ResourceManager => {
                SavedEditorDocument::ResourceManager { destination }
            }
            EditorInventoryTarget::World => SavedEditorDocument::Prefab { destination },
            EditorInventoryTarget::Localization => SavedEditorDocument::Localization {
                destination,
                changed_files,
            },
        }
    }

    /// Whether Workbench accepted this editor's native save.
    async fn dispatch(
        &self,
        inspection: &WorkbenchInspection<'_>,
        uia: &WorkbenchUia,
    ) -> Result<bool, String> {
        let client = inspection.guarded_client();
        let menu = self.route().1;
        if self.editor == EditorInventoryTarget::Localization {
            let reply: TableSave = client
                .helper()
                .call_current("EWC_Localization", json!({"action": "save"}))
                .await
                .map_err(|err| err.to_string())?;
            return Ok(reply.saved);
        }
        WbPing::try_ping(&client)
            .await
            .map_err(|err| err.to_string())?;
        let save = || async {
            let Some((module, action)) = menu else {
                let helper = client.helper();
                let saved = helper.call_unverified("EWC_RmDocuments", json!({"action": "save"}));
                return saved
                    .await
                    .map(|_: IgnoredAny| true)
                    .map_err(|err| err.to_string());
            };
            let request = json!({
                "moduleName": module,
                "menuPath": ["File", action],
                "keepFocus": true,
            });
            client
                .call("EWC_ModExecuteAction", request, None)
                .await
                .map(|reply: MenuAction| reply.native_return)
                .map_err(|err: CallErr| err.to_string())
        };
        if self.tabs.is_empty() {
            return save().await;
        }
        for (index, tab) in self.tabs.iter().enumerate() {
            select(uia, tab).await?;
            if index < self.documents.len() && !save().await? {
                return Ok(false);
            }
        }
        Ok(true)
    }

    /// Save this editor's documents once the plans in `saved` are verified.
    pub(super) async fn save(
        &self,
        inspection: &WorkbenchInspection<'_>,
        uia: &WorkbenchUia,
        initial: &SaveSurface,
        world: Option<&WorldPlan>,
        saved: &[&Self],
    ) -> Result<(Vec<SavedEditorDocument>, Vec<DocumentFiles>), String> {
        if let Some(tree) = &self.new_tree {
            return self
                .save_new_tree(tree, inspection, uia, initial, world, saved)
                .await;
        }
        let name = self.route().0;
        let through = [saved, &[self]].concat();
        let observe = || async {
            SaveSurface::observe(inspection, uia)
                .await
                .map_err(|err| err.to_string())
        };
        let unsaved = |surface: &SaveSurface| {
            initial
                .check_transition(surface, None, world, saved)
                .is_ok()
        };
        let capture = || {
            self.before
                .iter()
                .map(DocumentFiles::current)
                .collect::<Result<Vec<_>, _>>()
        };
        if !unsaved(&observe().await?) {
            return Err(format!("an observed editor changed before the {name} save"));
        }
        if capture()? != self.before {
            return Err(format!("the {name} files changed before save"));
        }
        self.before
            .iter()
            .try_for_each(DocumentFiles::verify_save_access)?;
        let mut events = uia.subscribe().map_err(|err| err.to_string())?;
        let accepted = timeout(DOCUMENT_SAVE_BUDGET, self.dispatch(inspection, uia))
            .await
            .map_err(|_| format!("the {name} save did not answer before the deadline"))??;
        if !accepted {
            return Err(format!("Workbench rejected the {name} save"));
        }
        let end = deadline().map_err(|err| err.to_string())?;
        timeout_at(end.into(), async {
            loop {
                match SaveSurface::observe(inspection, uia).await {
                    Ok(surface)
                        if initial
                            .check_transition(&surface, None, world, &through)
                            .is_ok() =>
                    {
                        return Ok(());
                    }
                    Ok(surface) if unsaved(&surface) => {}
                    Ok(_) => {
                        return Err(format!("an observed editor changed during the {name} save"));
                    }
                    // A closing notification can interrupt one observation.
                    Err(SaveAllErr::Observation(_)) => {}
                    Err(err) => return Err(err.to_string()),
                }
                sleep(SAVE_OBSERVATION_INTERVAL).await;
            }
        })
        .await
        .map_err(|_| format!("the {name} still shows unsaved changes"))??;
        let after = capture()?;
        let mut receipts = Vec::new();
        for (before, after) in self.before.iter().zip(&after) {
            let changed_files = before.saved_files(after).ok_or_else(|| {
                format!(
                    "the {name} save did not verify a rewritten '{}' and its original metadata",
                    EnginePath::plain(&before.path)
                )
            })?;
            receipts.push(self.receipt(EnginePath::plain(&before.path), changed_files));
        }
        while let Some(event) = events.try_next().map_err(|err| err.to_string())? {
            if matches!(event.event(), UiaEvent::ModalOpened(_)) {
                return Err(format!("Workbench opened a prompt during the {name} save"));
            }
        }
        Ok((receipts, after))
    }

    /// Save an untitled tree to its new file through the picker that File >
    /// Save opens for it.
    async fn save_new_tree(
        &self,
        tree: &NewTree,
        inspection: &WorkbenchInspection<'_>,
        uia: &WorkbenchUia,
        initial: &SaveSurface,
        world: Option<&WorldPlan>,
        saved: &[&Self],
    ) -> Result<(Vec<SavedEditorDocument>, Vec<DocumentFiles>), String> {
        let through = [saved, &[self]].concat();
        let surface = SaveSurface::observe(inspection, uia)
            .await
            .map_err(|err| err.to_string())?;
        if initial
            .check_transition(&surface, None, world, saved)
            .is_err()
        {
            return Err("an observed editor changed before the Behavior Editor save".into());
        }
        let editor = surface
            .window(self.editor.root())
            .ok_or("the Behavior Editor is unavailable")?
            .clone();
        tree.verify_available()?;
        let untitled = surface
            .documents(self.editor)
            .map_err(|err| err.to_string())?
            .iter()
            .find(|tab| tab.is_unnamed())
            .ok_or("the Behavior Editor shows no untitled tree")?;
        select(uia, &surface.tab(uia, self.editor, untitled)?).await?;
        let client = inspection.guarded_client();
        WbPing::try_ping(&client)
            .await
            .map_err(|err| err.to_string())?;
        let watch = EditorWatch::new(uia, editor.handle()).map_err(|err| err.to_string())?;
        let mut context = watch.context().map_err(|err| err.to_string())?;
        let end = Instant::now()
            .checked_add(DOCUMENT_SAVE_BUDGET)
            .ok_or("the Behavior Editor save has no deadline")?;
        // Workbench answers this call once the picker has closed, so the
        // picker is answered while the call is outstanding.
        let native = tokio::spawn(async move {
            let request = json!({
                "moduleName": "BehaviorEditor",
                "menuPath": ["File", "Save"],
                "keepFocus": true,
            });
            client
                .call::<_, MenuAction>("EWC_ModExecuteAction", request, Some(DOCUMENT_SAVE_BUDGET))
                .await
        });
        let accepted = tree
            .answer_picker(inspection, uia, &editor, &mut context, end)
            .await;
        let unknown = match accepted {
            Ok(unknown) => unknown,
            Err(reason) => {
                native.abort();
                return Err(reason);
            }
        };
        let shown = EnginePath::plain(&tree.path).replace('\\', "/");
        let mut last = String::new();
        let observed = timeout_at(end.into(), async {
            loop {
                match SaveSurface::observe(inspection, uia).await {
                    Ok(surface)
                        if initial
                            .check_transition(&surface, None, world, &through)
                            .is_ok() =>
                    {
                        // Workbench registers the file a moment after the tab shows it.
                        match DocumentFiles::observe_registered(inspection, &shown).await {
                            Ok(files) => return Ok(files),
                            Err(reason) => last = reason,
                        }
                    }
                    Ok(surface) => {
                        let tabs = surface.documents(self.editor).unwrap_or_default();
                        let labels: Vec<_> = tabs.iter().map(EditorDocument::label).collect();
                        last = format!("the Behavior Editor shows {labels:?}");
                    }
                    // The closing picker interrupts an observation.
                    Err(err @ (SaveAllErr::Observation(_) | SaveAllErr::IncompleteInventory)) => {
                        last = err.to_string();
                    }
                    Err(err) => return Err(err.to_string()),
                }
                sleep(SAVE_OBSERVATION_INTERVAL).await;
            }
        })
        .await;
        let files = observed.map_err(|_| {
            format!(
                "'{}' could not be verified. {}",
                tree.label,
                unknown.unwrap_or(last)
            )
        })??;
        // The reply is the same for a save and for a cancelled picker.
        drop(native);
        Ok((
            vec![SavedEditorDocument::Behavior {
                destination: EnginePath::plain(&tree.path),
            }],
            vec![files],
        ))
    }
}

impl SaveSurface {
    pub(super) fn documents(
        &self,
        editor: EditorInventoryTarget,
    ) -> Result<&[EditorDocument], SaveAllErr> {
        let WorkbenchEditorInventory::Observed { editors, .. } = &self.0.inventory else {
            return Err(SaveAllErr::IncompleteInventory);
        };
        Ok(match editors.get(&editor) {
            Some(EditorInventory::Open { documents, .. }) => documents,
            _ => &[],
        })
    }

    /// The sole String Editor document, when one is open.
    fn table(&self) -> Result<Option<&EditorDocument>, SaveAllErr> {
        match self.documents(EditorInventoryTarget::Localization)? {
            [] => Ok(None),
            [document] => Ok(Some(document)),
            _ => Err(SaveAllErr::IncompleteInventory),
        }
    }

    /// The plan for the prefabs that the World Editor holds unsaved in prefab
    /// edit mode.
    async fn prefab_plans(
        &self,
        inspection: &WorkbenchInspection<'_>,
        uia: &WorkbenchUia,
    ) -> Result<Vec<DocumentPlan>, SaveAllErr> {
        let editor = EditorInventoryTarget::World;
        let [document] = self.documents(editor)? else {
            return Ok(Vec::new());
        };
        if !document.is_prefab_edit() || document.dirty() != Some(true) {
            return Ok(Vec::new());
        }
        let window = self
            .window(editor.root())
            .ok_or(SaveAllErr::IncompleteInventory)?;
        let before = DocumentFiles::observe_closing(inspection, uia, window)
            .await
            .map_err(SaveAllErr::Document)?;
        Ok(vec![DocumentPlan {
            editor,
            documents: vec![document.runtime_id().to_vec()],
            before,
            tabs: Vec::new(),
            new_tree: None,
        }])
    }

    pub(super) async fn prepare_documents(
        &self,
        inspection: &WorkbenchInspection<'_>,
        uia: &WorkbenchUia,
    ) -> Result<Vec<DocumentPlan>, SaveAllErr> {
        let mut plans = self.prefab_plans(inspection, uia).await?;
        if let Some(document) = self
            .table()?
            .filter(|document| document.dirty() == Some(true))
        {
            let before = DocumentFiles::observe_registered(inspection, document.label())
                .await
                .map_err(SaveAllErr::Document)?;
            plans.push(DocumentPlan {
                editor: EditorInventoryTarget::Localization,
                documents: vec![document.runtime_id().to_vec()],
                before: vec![before],
                tabs: Vec::new(),
                new_tree: None,
            });
        }
        for editor in TAB_EDITORS
            .into_iter()
            .chain([EditorInventoryTarget::ResourceManager])
        {
            let tabs = self.documents(editor)?;
            // Only a behavior tree can be untitled. It has no file to rewrite.
            let dirty = || {
                tabs.iter()
                    .filter(|tab| tab.dirty() == Some(true) && !tab.is_unnamed())
            };
            if dirty().next().is_some() {
                let before = self
                    .dirty_tabs(inspection, uia, editor, tabs)
                    .await
                    .map_err(SaveAllErr::Document)?;
                let mut steps = Vec::new();
                if SELECTED_TAB_SAVERS.contains(&editor) {
                    // The selected tab goes last, so the selection ends where it began.
                    let selected = |tab: &&EditorDocument| tab.selected() == Some(true);
                    let order = dirty()
                        .filter(|tab| !selected(tab))
                        .chain(tabs.iter().filter(selected));
                    for tab in order {
                        steps.push(self.tab(uia, editor, tab).map_err(SaveAllErr::Document)?);
                    }
                }
                plans.push(DocumentPlan {
                    editor,
                    documents: dirty().map(|tab| tab.runtime_id().to_vec()).collect(),
                    before,
                    tabs: steps,
                    new_tree: None,
                });
            }
            for (_, ordinal) in tabs.iter().filter(|tab| tab.is_unnamed()).zip(0..) {
                let tree = NewTree::unsaved(inspection, ordinal).map_err(SaveAllErr::Document)?;
                plans.push(DocumentPlan {
                    editor,
                    documents: Vec::new(),
                    before: Vec::new(),
                    tabs: Vec::new(),
                    new_tree: Some(tree),
                });
            }
        }
        let editor = EditorInventoryTarget::Animation;
        for workspace in self.documents(editor)? {
            if workspace.dirty() == Some(false) {
                continue;
            }
            let window = self
                .window(editor.root())
                .ok_or(SaveAllErr::IncompleteInventory)?;
            // Save Workspace also saves the unsaved animations.
            let unsaved = uia
                .run_on_root(window.clone(), AnimationEditor::unsaved)
                .await
                .ok()
                .flatten();
            let Some((true, animations)) = unsaved else {
                return Err(SaveAllErr::UnsupportedEditor {
                    editor,
                    document: workspace.label().into(),
                });
            };
            let label = workspace.label();
            let before = DocumentFiles::observe_workspace(inspection, label, animations)
                .await
                .map_err(SaveAllErr::Document)?;
            plans.push(DocumentPlan {
                editor,
                documents: vec![workspace.runtime_id().to_vec()],
                before: vec![before],
                tabs: Vec::new(),
                new_tree: None,
            });
        }
        for plan in &plans {
            plan.before
                .iter()
                .try_for_each(DocumentFiles::verify_save_access)
                .map_err(SaveAllErr::Document)?;
        }
        Ok(plans)
    }

    fn tab(
        &self,
        uia: &WorkbenchUia,
        editor: EditorInventoryTarget,
        document: &EditorDocument,
    ) -> Result<TabTarget, String> {
        let (window, bar) = self
            .window(editor.root())
            .zip(editor.tab_bar())
            .ok_or_else(|| format!("the {editor:?} editor's tabs are unavailable"))?;
        let label = document.label();
        Ok(TabTarget {
            process_id: uia.process_id(),
            window: window.handle(),
            runtime_id: document.runtime_id().to_vec(),
            observed_name: match (document.dirty(), editor) {
                (
                    Some(true),
                    EditorInventoryTarget::Behavior | EditorInventoryTarget::ResourceManager,
                ) => format!("*{label}"),
                (Some(true), _) => format!("{label}*"),
                _ => label.into(),
            },
            selection_container_automation_id: bar.into(),
        })
    }

    /// A tab names its file only while selected. Select each dirty tab, read
    /// its file, then select the original tab again.
    async fn dirty_tabs(
        &self,
        inspection: &WorkbenchInspection<'_>,
        uia: &WorkbenchUia,
        editor: EditorInventoryTarget,
        tabs: &[EditorDocument],
    ) -> Result<Vec<DocumentFiles>, String> {
        let mut files = Vec::new();
        let mut moved = false;
        for tab in tabs
            .iter()
            .filter(|tab| tab.dirty() == Some(true) && !tab.is_unnamed())
        {
            if tab.selected() != Some(true) {
                select(uia, &self.tab(uia, editor, tab)?).await?;
                moved = true;
            }
            let label = tab.label();
            files.push(if editor == EditorInventoryTarget::Script {
                DocumentFiles::observe_script(inspection, label).await?
            } else if editor == EditorInventoryTarget::ResourceManager {
                DocumentFiles::observe_located(inspection, label).await?
            } else {
                DocumentFiles::observe_titled(inspection, uia, editor, label).await?
            });
        }
        if moved {
            let original = tabs
                .iter()
                .find(|tab| tab.selected() == Some(true))
                .ok_or_else(|| format!("the {editor:?} editor has no selected tab"))?;
            select(uia, &self.tab(uia, editor, original)?).await?;
        }
        Ok(files)
    }

    /// File evidence for the clean table an open String Editor shows.
    pub(super) async fn table_for_close(
        &self,
        inspection: &WorkbenchInspection<'_>,
    ) -> Result<Option<DocumentFiles>, String> {
        let Some(document) = self.table().map_err(|err| err.to_string())? else {
            return Ok(None);
        };
        if document.dirty() != Some(false) {
            return Err("the open String Editor has no verified clean table".into());
        }
        DocumentFiles::observe_registered(inspection, document.label())
            .await
            .map(Some)
    }

    /// A clean tab does not name its file, so only saved documents carry evidence.
    pub(super) fn documents_clean(&self, editor: EditorInventoryTarget) -> Result<(), String> {
        let documents = self.documents(editor).map_err(|err| err.to_string())?;
        if documents
            .iter()
            .all(|document| document.dirty() == Some(false))
        {
            Ok(())
        } else {
            Err(format!(
                "the open {editor:?} editor has an unsaved document"
            ))
        }
    }
}

fn has_extension(name: &str, expected: &str) -> bool {
    Path::new(name)
        .extension()
        .is_some_and(|extension| extension.eq_ignore_ascii_case(expected))
}

async fn select(uia: &WorkbenchUia, tab: &TabTarget) -> Result<(), String> {
    DocumentTabEndpoint::new(uia, tab.clone())
        .map_err(|err| err.to_string())?
        .select()
        .await
        .map_err(|err| err.to_string())
}
