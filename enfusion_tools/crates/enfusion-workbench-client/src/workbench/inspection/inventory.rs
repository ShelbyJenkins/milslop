//! Document evidence from Workbench titles, controls and tab providers.

use std::{
    collections::BTreeMap,
    path::Path,
    time::{Duration, Instant},
};

use enfusion_logistics::launch::EnginePath;
use serde::Serialize;
use tokio::time::timeout;
use uiautomation::{UIAutomation, UIElement, types::ControlType};

use super::{InspectErr, WorkbenchInspection};
use crate::{
    ParticleEditorStatus, TabObservation, WindowSnapshot, WorkbenchUia,
    uia::editors::{
        AnimationEditor, AudioEditor, BehaviorEditor, LocalizationEditor, ParticleEditor,
        ProcAnimEditor, ScriptEditor,
    },
    workbench::{elements_by_id, tab_items},
};

pub const RESOURCE_MANAGER_ROOT: &str = "Arma4WorkbenchApp.ResourceManagerMain";
const RESOURCE_DOCUMENT_TABS: &str = "Arma4WorkbenchApp.ResourceManagerMain.QStackedWidget.TabbedWindow.DockingTabWidget.DockingTabBar";
const NOTIFICATION_ROOT: &str = "Arma4WorkbenchApp.NotificationPopup";
/// What the World Editor's title shows in place of a file while it edits prefabs.
const PREFAB_EDIT_LABEL: &str = "Prefab edit mode";

#[derive(Clone, Copy, Debug, Eq, Ord, PartialEq, PartialOrd, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum EditorInventoryTarget {
    World,
    Animation,
    Audio,
    Behavior,
    Localization,
    ProceduralAnimation,
    Script,
    /// The documents in the Resource Manager's own tabs.
    ResourceManager,
}

/// Editor evidence from one attributed Workbench window inventory.
#[derive(Debug, Eq, PartialEq, Serialize)]
#[serde(tag = "state", rename_all = "snake_case")]
pub enum WorkbenchEditorInventory {
    Observed {
        particle: ParticleEditorStatus,
        editors: BTreeMap<EditorInventoryTarget, EditorInventory>,
        unclassified_windows: Vec<String>,
    },
    Inconclusive {
        reason: EditorInventoryIssue,
    },
}

pub struct ObservedEditorInventory {
    pub inventory: WorkbenchEditorInventory,
    pub windows: Vec<WindowSnapshot>,
}

impl WorkbenchEditorInventory {
    #[must_use]
    pub fn all_editors_observed(&self) -> bool {
        let Self::Observed {
            particle,
            editors,
            unclassified_windows,
        } = self
        else {
            return false;
        };
        unclassified_windows.is_empty()
            && !matches!(particle, ParticleEditorStatus::Inconclusive { .. })
            && EditorInventoryTarget::ALL.iter().all(|target| {
                editors
                    .get(target)
                    .is_some_and(|editor| !matches!(editor, EditorInventory::Inconclusive { .. }))
            })
    }
}

/// What was observable on the selected Workbench desktop.
#[derive(Debug, Eq, PartialEq, Serialize)]
#[serde(tag = "state", rename_all = "snake_case")]
pub enum EditorInventory {
    Closed,
    Open {
        title: String,
        documents: Vec<EditorDocument>,
    },
    Inconclusive {
        reason: EditorInventoryIssue,
        #[serde(skip_serializing_if = "Option::is_none")]
        title: Option<String>,
    },
}

#[derive(Clone, Copy, Debug, Eq, PartialEq, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum EditorInventoryIssue {
    DesktopUnavailable,
    MultipleWindows,
    ObservationFailed,
    ObservationTimedOut,
    UnexpectedTitle,
    EditorChanged,
    TabsUnavailable,
    UnexpectedTab,
}

#[derive(Debug, Eq, PartialEq, Serialize)]
pub struct EditorDocument {
    /// The editor's displayed document label. A filename alone does not locate a file on disk.
    label: String,
    unnamed: bool,
    /// `None` means the provider did not establish dirtiness.
    dirty: Option<bool>,
    #[serde(skip_serializing_if = "Option::is_none")]
    selected: Option<bool>,
    #[serde(skip_serializing_if = "Option::is_none")]
    registered_resource: Option<RegisteredEditorResource>,
    #[serde(skip)]
    runtime_id: Vec<i32>,
}

#[derive(Debug, Eq, PartialEq, Serialize)]
struct RegisteredEditorResource {
    absolute_path: String,
    resource_name: String,
}

impl WorkbenchInspection<'_> {
    /// Observe an editor window and its displayed documents from the caller's desktop.
    pub async fn editor_inventory(
        &self,
        editor: EditorInventoryTarget,
    ) -> Result<EditorInventory, InspectErr> {
        self.loaded_projects().await?;
        self.checked(async {
            let Ok(uia) = WorkbenchUia::for_inventory(self.pid) else {
                return EditorInventory::inconclusive(
                    EditorInventoryIssue::ObservationFailed,
                    None,
                );
            };
            timeout(WorkbenchUia::INVENTORY_TIMEOUT, editor.observe(self, &uia))
                .await
                .unwrap_or_else(|_| {
                    EditorInventory::inconclusive(EditorInventoryIssue::ObservationTimedOut, None)
                })
        })
        .await
    }

    /// Observe standalone editors with one UIA worker. Compare two document
    /// inventories and the Workbench windows before and after collecting them.
    pub async fn workbench_editor_inventory(&self) -> Result<WorkbenchEditorInventory, InspectErr> {
        self.loaded_projects().await?;
        self.checked(async {
            let Ok(uia) = WorkbenchUia::for_inventory(self.pid) else {
                return WorkbenchEditorInventory::Inconclusive {
                    reason: EditorInventoryIssue::ObservationFailed,
                };
            };
            timeout(
                WorkbenchUia::INVENTORY_TIMEOUT,
                observe_workbench_editors(&uia),
            )
            .await
            .unwrap_or(Err(EditorInventoryIssue::ObservationTimedOut))
            .map_or_else(
                |reason| WorkbenchEditorInventory::Inconclusive { reason },
                |observed| observed.inventory,
            )
        })
        .await
    }
}

impl EditorInventoryTarget {
    const ALL: [Self; 8] = [
        Self::World,
        Self::Animation,
        Self::Audio,
        Self::Behavior,
        Self::Localization,
        Self::ProceduralAnimation,
        Self::Script,
        Self::ResourceManager,
    ];

    #[must_use]
    pub const fn root(self) -> &'static str {
        match self {
            Self::World => "Arma4WorkbenchApp.worldEditorMain",
            Self::Animation => AnimationEditor::ROOT_AUTOMATION_ID,
            Self::Audio => AudioEditor::ROOT_AUTOMATION_ID,
            Self::Behavior => BehaviorEditor::ROOT_AUTOMATION_ID,
            Self::Localization => LocalizationEditor::ROOT_AUTOMATION_ID,
            Self::ProceduralAnimation => ProcAnimEditor::ROOT_AUTOMATION_ID,
            Self::Script => ScriptEditor::ROOT_AUTOMATION_ID,
            Self::ResourceManager => RESOURCE_MANAGER_ROOT,
        }
    }

    #[must_use]
    pub const fn tab_bar(self) -> Option<&'static str> {
        match self {
            Self::Audio => Some(AudioEditor::TAB_BAR_AUTOMATION_ID),
            Self::Behavior => Some(BehaviorEditor::TAB_BAR_AUTOMATION_ID),
            Self::ProceduralAnimation => Some(ProcAnimEditor::TAB_BAR_AUTOMATION_ID),
            Self::Script => Some(ScriptEditor::TAB_BAR_AUTOMATION_ID),
            Self::ResourceManager => Some(RESOURCE_DOCUMENT_TABS),
            Self::World | Self::Animation | Self::Localization => None,
        }
    }

    async fn observe(
        self,
        inspection: &WorkbenchInspection<'_>,
        uia: &WorkbenchUia,
    ) -> EditorInventory {
        let Ok(windows) = uia.observe_windows().await else {
            return EditorInventory::inconclusive(EditorInventoryIssue::ObservationFailed, None);
        };
        let mut inventory = self.observe_in(uia, &windows).await;
        if self == Self::World
            && let EditorInventory::Open { documents, .. } = &mut inventory
            && let [document] = documents.as_mut_slice()
            && !document.unnamed
            && let Some(window) = windows
                .iter()
                .find(|window| window.automation_id() == Self::World.root())
            && let Some(deadline) = Instant::now().checked_add(Duration::from_secs(2))
            && let Ok(binding) = inspection.observe_named_world(uia, window, deadline).await
            && document.dirty == Some(binding.is_dirty())
        {
            document.registered_resource = Some(RegisteredEditorResource {
                absolute_path: EnginePath::plain(binding.canonical_path()),
                resource_name: binding.resource_name().to_owned(),
            });
        }
        inventory
    }

    async fn observe_in(self, uia: &WorkbenchUia, windows: &[WindowSnapshot]) -> EditorInventory {
        let mut matching = windows
            .iter()
            .filter(|window| window.automation_id() == self.root());
        let Some(window) = matching.next() else {
            return if windows
                .iter()
                .any(|window| window.automation_id() == RESOURCE_MANAGER_ROOT)
            {
                EditorInventory::Closed
            } else {
                EditorInventory::inconclusive(EditorInventoryIssue::DesktopUnavailable, None)
            };
        };
        if matching.next().is_some() {
            return EditorInventory::inconclusive(EditorInventoryIssue::MultipleWindows, None);
        }
        if window.runtime_id().is_empty() {
            return EditorInventory::inconclusive(
                EditorInventoryIssue::ObservationFailed,
                Some(window.title()),
            );
        }

        let documents = match self.tab_bar() {
            Some(bar) => self.observe_tabs(uia, window, bar).await,
            None => self.observe_single(uia, window).await,
        };
        match documents {
            Ok(documents) => EditorInventory::Open {
                title: window.title().into(),
                documents,
            },
            Err(reason) => EditorInventory::inconclusive(reason, Some(window.title())),
        }
    }

    async fn observe_single(
        self,
        uia: &WorkbenchUia,
        window: &WindowSnapshot,
    ) -> Result<Vec<EditorDocument>, EditorInventoryIssue> {
        let title = window.title();
        let (prefix, extension) = match self {
            Self::World => ("World Editor - ", "ent"),
            Self::Animation if title == AnimationEditor::EMPTY_WINDOW_TITLE => {
                return Ok(Vec::new());
            }
            Self::Animation => (AnimationEditor::TITLE_PREFIX, "aw"),
            Self::Localization if title == LocalizationEditor::EMPTY_WINDOW_TITLE => {
                return Ok(Vec::new());
            }
            Self::Localization => (LocalizationEditor::TITLE_PREFIX, "st"),
            Self::Audio
            | Self::Behavior
            | Self::ProceduralAnimation
            | Self::Script
            | Self::ResourceManager => {
                return Err(EditorInventoryIssue::UnexpectedTitle);
            }
        };
        let label = title
            .strip_prefix(prefix)
            .ok_or(EditorInventoryIssue::UnexpectedTitle)?;
        let (label, marker) = if self == Self::Animation {
            (label, false)
        } else {
            label
                .strip_suffix('*')
                .map_or((label, false), |label| (label, true))
        };
        let unnamed = self == Self::World && label == "Unnamed empty world";
        let prefab_edit = self == Self::World && label == PREFAB_EDIT_LABEL;
        if !unnamed && !prefab_edit && !has_extension(label, &[extension]) {
            return Err(EditorInventoryIssue::UnexpectedTitle);
        }
        let dirty = if self == Self::Animation {
            uia.run_on_root(window.clone(), AnimationEditor::unsaved)
                .await
                .ok()
                .flatten()
                .map(|(workspace, animations)| workspace || animations)
        } else {
            Some(marker)
        };
        Ok(vec![EditorDocument {
            label: label.into(),
            unnamed,
            dirty,
            selected: None,
            registered_resource: None,
            runtime_id: window.runtime_id().to_vec(),
        }])
    }

    async fn observe_tabs(
        self,
        uia: &WorkbenchUia,
        window: &WindowSnapshot,
        bar: &'static str,
    ) -> Result<Vec<EditorDocument>, EditorInventoryIssue> {
        let tabs = TabObservation::observe_bar(uia, window.handle(), bar)
            .await
            .map_err(|_| EditorInventoryIssue::TabsUnavailable)?;
        if tabs.window_name() != window.title() {
            return Err(EditorInventoryIssue::EditorChanged);
        }
        let documents = tabs
            .documents_in(bar)
            .map_err(|_| EditorInventoryIssue::TabsUnavailable)?;
        let Some(documents) = documents else {
            let absent = self == Self::ResourceManager;
            let empty_bar = uia
                .run_on_root(window.clone(), move |automation, root| {
                    empty_tab_bar(automation, root, bar, absent)
                })
                .await
                .unwrap_or(false);
            return if empty_bar {
                Ok(Vec::new())
            } else {
                Err(EditorInventoryIssue::TabsUnavailable)
            };
        };
        uia.run_on_root(window.clone(), |_, _| ())
            .await
            .map_err(|_| EditorInventoryIssue::EditorChanged)?;
        documents
            .iter()
            .map(|tab| {
                self.observe_tab(
                    tab.observed_name(),
                    tab.runtime_id(),
                    tab.runtime_id() == documents.active().runtime_id(),
                )
            })
            .collect()
    }

    fn observe_tab(
        self,
        observed: &str,
        runtime_id: &[i32],
        selected: bool,
    ) -> Result<EditorDocument, EditorInventoryIssue> {
        let (label, dirty) = if matches!(self, Self::Behavior | Self::ResourceManager) {
            observed.strip_prefix('*')
        } else {
            observed.strip_suffix('*')
        }
        .map_or((observed, false), |label| (label, true));
        let extensions: &[&str] = match self {
            Self::Audio => &["acp", "afm", "sig"],
            Self::Behavior => &["bt"],
            Self::ProceduralAnimation => &["pap", "siga"],
            Self::Script => &["c"],
            // The Resource Manager opens every resource type.
            Self::ResourceManager => &[],
            Self::World | Self::Animation | Self::Localization => {
                return Err(EditorInventoryIssue::UnexpectedTab);
            }
        };
        let unnamed =
            self == Self::Behavior && dirty && label == BehaviorEditor::UNBOUND_DEFAULT_NAME;
        if runtime_id.is_empty() || (!unnamed && !has_extension(label, extensions)) {
            return Err(EditorInventoryIssue::UnexpectedTab);
        }
        Ok(EditorDocument {
            label: label.into(),
            unnamed,
            dirty: Some(dirty),
            selected: Some(selected),
            registered_resource: None,
            runtime_id: runtime_id.to_vec(),
        })
    }
}

impl EditorDocument {
    #[must_use]
    pub fn label(&self) -> &str {
        &self.label
    }

    #[must_use]
    pub const fn is_unnamed(&self) -> bool {
        self.unnamed
    }

    /// Whether this is the World Editor in prefab edit mode, where the
    /// document is every prefab with unsaved changes.
    #[must_use]
    pub fn is_prefab_edit(&self) -> bool {
        self.label == PREFAB_EDIT_LABEL
    }

    #[must_use]
    pub const fn dirty(&self) -> Option<bool> {
        self.dirty
    }

    #[must_use]
    pub const fn selected(&self) -> Option<bool> {
        self.selected
    }

    /// The window or tab that shows this document.
    #[must_use]
    pub fn runtime_id(&self) -> &[i32] {
        &self.runtime_id
    }

    #[must_use]
    pub fn registered_resource_name(&self) -> Option<&str> {
        self.registered_resource
            .as_ref()
            .map(|identity| identity.resource_name.as_str())
    }

    #[must_use]
    pub fn registered_absolute_path(&self) -> Option<&Path> {
        self.registered_resource
            .as_ref()
            .map(|identity| Path::new(&identity.absolute_path))
    }
}

impl EditorInventory {
    /// Whether `after` shows the same documents, with those in `saved` now
    /// clean and one untitled document now showing each label in `renamed`.
    /// The tab list starts with the selected tab, and saving an untitled
    /// document moves the selection, so a rename compares neither the order
    /// of the tabs nor their IDs.
    #[must_use]
    pub fn saved_as(&self, after: &Self, saved: &[&[i32]], renamed: &[&str]) -> bool {
        let (
            Self::Open {
                documents: before, ..
            },
            Self::Open {
                documents: after, ..
            },
        ) = (self, after)
        else {
            return false;
        };
        let clean = |document: &EditorDocument| {
            if saved.contains(&document.runtime_id()) {
                Some(false)
            } else {
                document.dirty
            }
        };
        if renamed.is_empty() {
            return before.len() == after.len()
                && before.iter().zip(after).all(|(before, after)| {
                    before.label == after.label
                        && before.unnamed == after.unnamed
                        && before.runtime_id == after.runtime_id
                        && after.dirty == clean(before)
                });
        }
        let mut renamed = renamed.iter();
        let mut expected: Vec<_> = before
            .iter()
            .map(|document| {
                let label = document.unnamed.then(|| renamed.next()).flatten();
                label.map_or_else(
                    || (document.label.as_str(), document.unnamed, clean(document)),
                    |label| (*label, false, Some(false)),
                )
            })
            .collect();
        let mut shown: Vec<_> = after
            .iter()
            .map(|document| (document.label.as_str(), document.unnamed, document.dirty))
            .collect();
        expected.sort_unstable();
        shown.sort_unstable();
        renamed.next().is_none() && expected == shown
    }

    fn inconclusive(reason: EditorInventoryIssue, title: Option<&str>) -> Self {
        Self::Inconclusive {
            reason,
            title: title.map(str::to_owned),
        }
    }
}

pub async fn observe_workbench_editors(
    uia: &WorkbenchUia,
) -> Result<ObservedEditorInventory, EditorInventoryIssue> {
    let before = uia
        .observe_windows()
        .await
        .map_err(|_| EditorInventoryIssue::ObservationFailed)?;
    if !before
        .iter()
        .any(|window| window.automation_id() == RESOURCE_MANAGER_ROOT)
    {
        return Err(EditorInventoryIssue::DesktopUnavailable);
    }
    let editors = observe_editor_documents(uia, &before).await;
    if observe_editor_documents(uia, &before).await != editors {
        return Err(EditorInventoryIssue::EditorChanged);
    }
    let after = uia
        .observe_windows()
        .await
        .map_err(|_| EditorInventoryIssue::ObservationFailed)?;
    let before_windows = before.iter().filter(|window| workbench_window(window));
    let after_windows = after.iter().filter(|window| workbench_window(window));
    if before_windows.clone().count() != after_windows.clone().count()
        || !before_windows
            .into_iter()
            .all(|item| after_windows.clone().any(|window| window == item))
    {
        return Err(EditorInventoryIssue::EditorChanged);
    }
    let unclassified_windows = after_windows
        .filter(|window| {
            let id = window.automation_id();
            id != RESOURCE_MANAGER_ROOT
                && id != ParticleEditor::ROOT_AUTOMATION_ID
                && !EditorInventoryTarget::ALL
                    .iter()
                    .any(|target| id == target.root())
        })
        .map(|window| {
            if window.title().is_empty() {
                window.automation_id()
            } else {
                window.title()
            }
            .to_owned()
        })
        .collect();
    Ok(ObservedEditorInventory {
        inventory: WorkbenchEditorInventory::Observed {
            particle: ParticleEditorStatus::from_windows(&before),
            editors,
            unclassified_windows,
        },
        windows: after.into_iter().filter(workbench_window).collect(),
    })
}

async fn observe_editor_documents(
    uia: &WorkbenchUia,
    windows: &[WindowSnapshot],
) -> BTreeMap<EditorInventoryTarget, EditorInventory> {
    let mut editors = BTreeMap::new();
    for target in EditorInventoryTarget::ALL {
        editors.insert(target, target.observe_in(uia, windows).await);
    }
    editors
}

fn workbench_window(window: &WindowSnapshot) -> bool {
    let id = window.automation_id();
    id != NOTIFICATION_ROOT
        && (id.starts_with("Arma4WorkbenchApp.")
            || window.framework_id() == "Qt"
            || window.class_name() == "#32770"
            || window.owner().is_some())
}

/// An empty `extensions` accepts any extension.
fn has_extension(label: &str, extensions: &[&str]) -> bool {
    !label
        .chars()
        .any(|character| character.is_control() || character == '*')
        && Path::new(label).extension().is_some_and(|ext| {
            extensions.is_empty()
                || extensions
                    .iter()
                    .any(|expected| ext.eq_ignore_ascii_case(expected))
        })
}

/// Whether the tab bar `bar` shows no tab. The Resource Manager has no bar
/// while it shows no document, which `absent` accepts.
fn empty_tab_bar(automation: &UIAutomation, root: &UIElement, bar: &str, absent: bool) -> bool {
    elements_by_id(automation, root, bar).is_ok_and(|bars| match bars.as_slice() {
        [] => absent,
        [bar] => bar.get_control_type().ok() == Some(ControlType::Tab),
        _ => false,
    }) && tab_items(automation, root, bar).is_ok_and(|items| items.is_empty())
}
