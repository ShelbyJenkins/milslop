use std::num::NonZeroU32;

use serde::{Deserialize, Serialize};
use thiserror::Error;
use uiautomation::{
    UIAutomation, UIElement,
    patterns::UISelectionItemPattern,
    types::{ControlType, Handle, TreeScope},
};

use crate::workbench::uia::{
    observe::WindowHandle,
    service::{
        WorkbenchUia, elements_by_id, elements_of_type, process_id, visible_process_windows,
    },
};

use super::editor::{
    EditorMenuAction, EditorMenuActionErr, LiveEditorRootErr, invoke_editor_menu_action,
    live_editor_root,
};

#[derive(Debug, Clone, PartialEq, Eq, Error)]
pub enum TabTargetErr {
    #[error("the tab target belongs to process {actual}, not Workbench process {expected}")]
    WrongProcess {
        expected: NonZeroU32,
        actual: NonZeroU32,
    },

    #[error("the tab target belongs to editor window {actual}, not {expected}")]
    WrongWindow {
        expected: WindowHandle,
        actual: WindowHandle,
    },

    #[error("editor window {window} no longer identifies a live process")]
    WindowUnavailable { window: WindowHandle },

    #[error("editor window {window} belongs to process {actual}, not captured process {expected}")]
    WindowProcessChanged {
        window: WindowHandle,
        expected: NonZeroU32,
        actual: NonZeroU32,
    },

    #[error("{operation} failed: {message}")]
    Automation {
        operation: &'static str,
        message: String,
    },

    #[error("the targeted document tab runtime ID {runtime_id:?} no longer exists")]
    NotFound { runtime_id: Vec<i32> },

    #[error("the targeted document tab runtime ID {runtime_id:?} resolves to {count} elements")]
    Ambiguous { runtime_id: Vec<i32>, count: usize },

    #[error("the targeted document tab changed from '{expected}' to '{actual}'")]
    NameChanged { expected: String, actual: String },

    #[error("the targeted document tab moved from selection container '{expected}' to '{actual}'")]
    ContainerChanged { expected: String, actual: String },

    #[error("UI Automation did not select the targeted document tab '{tab_name}'")]
    SelectionRejected { tab_name: String },

    #[error("the UI Automation worker stopped before the tab action completed")]
    ServiceStopped,
}

/// The captured identity of one document tab: enough to re-find it later
/// and to refuse when anything observed at capture time changed.
#[derive(Debug, Clone, PartialEq, Eq, Serialize, Deserialize)]
pub struct TabTarget {
    pub(crate) process_id: NonZeroU32,
    pub(crate) window: WindowHandle,
    pub(crate) runtime_id: Vec<i32>,
    pub(crate) observed_name: String,
    pub(crate) selection_container_automation_id: String,
}

impl TabTarget {
    #[must_use]
    pub const fn process_id(&self) -> NonZeroU32 {
        self.process_id
    }

    #[must_use]
    pub const fn window(&self) -> WindowHandle {
        self.window
    }

    #[must_use]
    pub fn runtime_id(&self) -> &[i32] {
        &self.runtime_id
    }

    #[must_use]
    pub fn observed_name(&self) -> &str {
        &self.observed_name
    }

    #[must_use]
    pub fn selection_container_automation_id(&self) -> &str {
        &self.selection_container_automation_id
    }

    const fn new(
        process_id: NonZeroU32,
        window: WindowHandle,
        runtime_id: Vec<i32>,
        observed_name: String,
        selection_container_automation_id: String,
    ) -> Self {
        Self {
            process_id,
            window,
            runtime_id,
            observed_name,
            selection_container_automation_id,
        }
    }
}

// We don't need to track active/inactive state and so this functionality should be removed.
#[derive(Debug, Clone, PartialEq, Eq)]
pub struct OpenDocuments {
    pub(crate) active: TabTarget,
    pub(crate) inactive: Vec<TabTarget>,
}

impl OpenDocuments {
    #[must_use]
    pub const fn active(&self) -> &TabTarget {
        &self.active
    }

    #[must_use]
    pub fn inactive(&self) -> &[TabTarget] {
        &self.inactive
    }

    pub fn iter(&self) -> impl Iterator<Item = &TabTarget> {
        std::iter::once(&self.active).chain(&self.inactive)
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Error)]
pub enum TabObservationErr {
    #[error("failed to enumerate visible windows for Workbench process {pid}: {message}")]
    WindowEnumeration { pid: NonZeroU32, message: String },

    #[error("{operation} failed: {message}")]
    Automation {
        operation: &'static str,
        message: String,
    },

    #[error(
        "Workbench process {pid} has more than one visible UI Automation root named '{automation_id}'"
    )]
    AmbiguousEditorRoot {
        pid: NonZeroU32,
        automation_id: String,
    },

    #[error(
        "UI Automation root '{automation_id}' belongs to process {actual}, not Workbench process {expected}"
    )]
    RootProcessMismatch {
        automation_id: String,
        expected: NonZeroU32,
        actual: u32,
    },

    #[error("UI Automation returned no runtime ID for document tab '{tab_name}'")]
    MissingRuntimeId { tab_name: String },

    #[error("document tab '{tab_name}' does not identify its selection container")]
    MissingSelectionContainer { tab_name: String },

    #[error(
        "document tab runtime ID {runtime_id:?} appears more than once in tab bar '{automation_id}'"
    )]
    DuplicateTabRuntimeId {
        automation_id: String,
        runtime_id: Vec<i32>,
    },

    #[error("document-looking tabs belong to multiple tab bars: {automation_ids:?}")]
    AmbiguousDocumentTabBar { automation_ids: Vec<String> },

    #[error("document tab bar '{automation_id}' contains an unnamed tab")]
    UnnamedDocumentTab { automation_id: String },

    #[error(
        "document tab bar '{automation_id}' has {selected_count} selected tabs among {document_count} open documents; exactly one is required"
    )]
    InvalidDocumentSelection {
        automation_id: String,
        selected_count: usize,
        document_count: usize,
    },

    #[error("the UI Automation worker stopped before tab observation completed")]
    ServiceStopped,
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct TabObservation {
    process_id: NonZeroU32,
    window: WindowHandle,
    window_name: String,
    tabs: Vec<ObservedTab>,
}

impl TabObservation {
    /// Capture the document tabs of the sole visible editor window whose UI
    /// Automation root carries `root_automation_id`, or `None` when that
    /// editor is not open.
    pub async fn observe(
        uia: &WorkbenchUia,
        root_automation_id: &str,
    ) -> Result<Option<Self>, TabObservationErr> {
        let pid = uia.process_id();
        let root_automation_id = root_automation_id.to_owned();
        uia.run(move |automation| observe_tabs(automation, pid, &root_automation_id))
            .await
            .map_err(|_| TabObservationErr::ServiceStopped)?
    }

    /// Capture the tabs of the tab bar `bar` in the editor `window`.
    pub async fn observe_bar(
        uia: &WorkbenchUia,
        window: WindowHandle,
        bar: &'static str,
    ) -> Result<Self, TabObservationErr> {
        let pid = uia.process_id();
        uia.run(move |automation| {
            let root = automation
                .element_from_handle(Handle::from(window.as_raw()))
                .map_err(|error| tab_observation_automation("resolve the editor window", error))?;
            read_tabs(automation, pid, window, &root, Some(bar))
        })
        .await
        .map_err(|_| TabObservationErr::ServiceStopped)?
    }

    #[must_use]
    pub const fn process_id(&self) -> NonZeroU32 {
        self.process_id
    }

    #[must_use]
    pub const fn window(&self) -> WindowHandle {
        self.window
    }

    #[must_use]
    pub fn window_name(&self) -> &str {
        &self.window_name
    }

    pub fn documents_in(
        &self,
        tab_bar_automation_id: &str,
    ) -> Result<Option<OpenDocuments>, TabObservationErr> {
        self.documents_for_tab_bar(tab_bar_automation_id)
    }

    pub fn documents_matching(
        &self,
        is_known_document_name: impl Fn(&str) -> bool,
    ) -> Result<Option<OpenDocuments>, TabObservationErr> {
        let mut candidate_tab_bars = Vec::new();

        for tab in &self.tabs {
            if !is_known_document_name(&tab.name) {
                continue;
            }

            let Some(automation_id) = tab.selection_container_automation_id.as_deref() else {
                return Err(TabObservationErr::MissingSelectionContainer {
                    tab_name: tab.name.clone(),
                });
            };

            if !candidate_tab_bars.contains(&automation_id) {
                candidate_tab_bars.push(automation_id);
            }
        }

        match candidate_tab_bars.as_slice() {
            [] => Ok(None),
            [automation_id] => self.documents_for_tab_bar(automation_id),
            automation_ids => Err(TabObservationErr::AmbiguousDocumentTabBar {
                automation_ids: automation_ids
                    .iter()
                    .map(|automation_id| (*automation_id).to_owned())
                    .collect(),
            }),
        }
    }

    const fn new(
        process_id: NonZeroU32,
        window: WindowHandle,
        window_name: String,
        tabs: Vec<ObservedTab>,
    ) -> Self {
        Self {
            process_id,
            window,
            window_name,
            tabs,
        }
    }

    fn documents_for_tab_bar(
        &self,
        tab_bar_automation_id: &str,
    ) -> Result<Option<OpenDocuments>, TabObservationErr> {
        let matching = self
            .tabs
            .iter()
            .filter(|tab| {
                tab.selection_container_automation_id.as_deref() == Some(tab_bar_automation_id)
            })
            .collect::<Vec<_>>();
        if matching.is_empty() {
            return Ok(None);
        }

        let mut runtime_ids = Vec::with_capacity(matching.len());
        let mut active = None;
        let mut inactive = Vec::new();

        for tab in &matching {
            if tab.name.trim().is_empty() {
                return Err(TabObservationErr::UnnamedDocumentTab {
                    automation_id: tab_bar_automation_id.to_owned(),
                });
            }
            if runtime_ids.contains(&tab.runtime_id) {
                return Err(TabObservationErr::DuplicateTabRuntimeId {
                    automation_id: tab_bar_automation_id.to_owned(),
                    runtime_id: tab.runtime_id.clone(),
                });
            }
            runtime_ids.push(tab.runtime_id.clone());

            let target = TabTarget::new(
                self.process_id,
                self.window,
                tab.runtime_id.clone(),
                tab.name.clone(),
                tab_bar_automation_id.to_owned(),
            );
            if tab.selected {
                if active.replace(target).is_some() {
                    return Err(TabObservationErr::InvalidDocumentSelection {
                        automation_id: tab_bar_automation_id.to_owned(),
                        selected_count: matching.iter().filter(|tab| tab.selected).count(),
                        document_count: matching.len(),
                    });
                }
            } else {
                inactive.push(target);
            }
        }

        let Some(active) = active else {
            return Err(TabObservationErr::InvalidDocumentSelection {
                automation_id: tab_bar_automation_id.to_owned(),
                selected_count: 0,
                document_count: matching.len(),
            });
        };

        Ok(Some(OpenDocuments { active, inactive }))
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
struct ObservedTab {
    runtime_id: Vec<i32>,
    name: String,
    selected: bool,
    selection_container_automation_id: Option<String>,
}

#[derive(Debug, Error)]
pub enum TabCloseErr {
    #[error(transparent)]
    Target(#[from] TabTargetErr),

    #[error(transparent)]
    Menu(#[from] EditorMenuActionErr),

    #[error("the UI Automation worker stopped before the tab close completed")]
    ServiceStopped,
}

/// One captured document tab, addressed for selection and closing.
#[derive(Clone, Debug)]
pub struct DocumentTabEndpoint {
    uia: WorkbenchUia,
    target: TabTarget,
}

impl DocumentTabEndpoint {
    pub fn new(uia: &WorkbenchUia, target: TabTarget) -> Result<Self, TabTargetErr> {
        if target.process_id() != uia.process_id() {
            return Err(TabTargetErr::WrongProcess {
                expected: uia.process_id(),
                actual: target.process_id(),
            });
        }
        Ok(Self {
            uia: uia.clone(),
            target,
        })
    }

    pub(super) const fn from_validated(uia: WorkbenchUia, target: TabTarget) -> Self {
        Self { uia, target }
    }

    #[must_use]
    pub const fn target(&self) -> &TabTarget {
        &self.target
    }

    pub async fn select(&self) -> Result<(), TabTargetErr> {
        let pid = self.uia.process_id();
        let target = self.target.clone();
        self.uia
            .run(move |automation| select_tab(automation, pid, &target))
            .await
            .map_err(|_| TabTargetErr::ServiceStopped)?
    }

    /// Select the targeted tab and dispatch the editor's File → Close on it,
    /// in one uninterrupted worker turn.
    pub async fn close(&self) -> Result<(), TabCloseErr> {
        let pid = self.uia.process_id();
        let target = self.target.clone();
        self.uia
            .run(move |automation| {
                select_tab(automation, pid, &target).map_err(TabCloseErr::from)?;
                invoke_editor_menu_action(automation, pid, target.window(), EditorMenuAction::Close)
                    .map_err(TabCloseErr::from)
            })
            .await
            .map_err(|_| TabCloseErr::ServiceStopped)?
    }
}

fn observe_tabs(
    automation: &UIAutomation,
    pid: NonZeroU32,
    root_automation_id: &str,
) -> Result<Option<TabObservation>, TabObservationErr> {
    let windows =
        visible_process_windows(pid).map_err(|error| TabObservationErr::WindowEnumeration {
            pid,
            message: error.to_string(),
        })?;
    let mut root = None;
    let mut first_error = None;

    for window in windows {
        let element = match automation.element_from_handle(Handle::from(window.as_raw())) {
            Ok(element) => element,
            Err(error) => {
                first_error.get_or_insert_with(|| {
                    tab_observation_automation("resolve a Workbench window", error)
                });
                continue;
            }
        };
        let automation_id = match element.get_automation_id() {
            Ok(automation_id) => automation_id,
            Err(error) => {
                first_error.get_or_insert_with(|| {
                    tab_observation_automation("read a Workbench window AutomationId", error)
                });
                continue;
            }
        };
        if automation_id != root_automation_id {
            continue;
        }
        if root.replace((window, element)).is_some() {
            return Err(TabObservationErr::AmbiguousEditorRoot {
                pid,
                automation_id: root_automation_id.to_owned(),
            });
        }
    }

    let Some((window, root)) = root else {
        return first_error.map_or(Ok(None), Err);
    };
    read_tabs(automation, pid, window, &root, None).map(Some)
}

/// The tabs of the editor `root`, or only those of its tab bar `bar`.
fn read_tabs(
    automation: &UIAutomation,
    pid: NonZeroU32,
    window: WindowHandle,
    root: &UIElement,
    bar: Option<&str>,
) -> Result<TabObservation, TabObservationErr> {
    let root_automation_id = root
        .get_automation_id()
        .map_err(|error| tab_observation_automation("read the editor AutomationId", error))?;
    let actual_pid = root
        .get_process_id()
        .map_err(|error| tab_observation_automation("read the editor process ID", error))?;
    if actual_pid != pid.get() {
        return Err(TabObservationErr::RootProcessMismatch {
            automation_id: root_automation_id,
            expected: pid,
            actual: actual_pid,
        });
    }

    let window_name = root
        .get_name()
        .map_err(|error| tab_observation_automation("read the editor window name", error))?;
    let items = bar
        .map_or_else(
            || {
                elements_of_type(
                    automation,
                    root,
                    TreeScope::Descendants,
                    ControlType::TabItem,
                )
            },
            |bar| tab_items(automation, root, bar),
        )
        .map_err(|error| tab_observation_automation("enumerate editor tabs", error))?;
    let mut tabs = Vec::new();

    for element in items {
        let name = element
            .get_name()
            .map_err(|error| tab_observation_automation("read a document tab name", error))?;
        let runtime_id = element
            .get_runtime_id()
            .map_err(|error| tab_observation_automation("read a document tab runtime ID", error))?;
        if runtime_id.is_empty() {
            return Err(TabObservationErr::MissingRuntimeId { tab_name: name });
        }
        let selection = element
            .get_pattern::<UISelectionItemPattern>()
            .map_err(|error| tab_observation_automation("read document tab selection", error))?;
        let selected = selection.is_selected().map_err(|error| {
            tab_observation_automation("read document tab selected state", error)
        })?;
        let container = selection
            .get_selection_container()
            .map_err(|error| tab_observation_automation("resolve the document tab bar", error))?;
        let container_automation_id = container.get_automation_id().map_err(|error| {
            tab_observation_automation("read the document tab bar AutomationId", error)
        })?;

        tabs.push(ObservedTab {
            runtime_id,
            name,
            selected,
            selection_container_automation_id: (!container_automation_id.is_empty())
                .then_some(container_automation_id),
        });
    }

    Ok(TabObservation::new(pid, window, window_name, tabs))
}

/// The tabs of the tab bar `bar` in the editor `root`.
pub fn tab_items(
    automation: &UIAutomation,
    root: &UIElement,
    bar: &str,
) -> uiautomation::Result<Vec<UIElement>> {
    let mut items = Vec::new();
    for bar in elements_by_id(automation, root, bar)? {
        items.extend(elements_of_type(
            automation,
            &bar,
            TreeScope::Children,
            ControlType::TabItem,
        )?);
    }
    Ok(items)
}

fn select_tab(
    automation: &UIAutomation,
    pid: NonZeroU32,
    target: &TabTarget,
) -> Result<(), TabTargetErr> {
    validate_tab_target_process(pid, target)?;
    let root = live_editor_root(automation, pid, target.window()).map_err(tab_target_from_root)?;
    let items = tab_items(
        automation,
        &root,
        target.selection_container_automation_id(),
    )
    .map_err(|error| tab_target_automation("enumerate editor tabs", error))?;
    let mut matching = Vec::new();

    for element in items {
        let runtime_id = element
            .get_runtime_id()
            .map_err(|error| tab_target_automation("read a document tab runtime ID", error))?;
        if runtime_id == target.runtime_id() {
            matching.push(element);
        }
    }

    let element = match matching.as_slice() {
        [] => {
            return Err(TabTargetErr::NotFound {
                runtime_id: target.runtime_id().to_vec(),
            });
        }
        [element] => element,
        elements => {
            return Err(TabTargetErr::Ambiguous {
                runtime_id: target.runtime_id().to_vec(),
                count: elements.len(),
            });
        }
    };
    let actual_name = element
        .get_name()
        .map_err(|error| tab_target_automation("read the targeted tab name", error))?;
    if actual_name != target.observed_name() {
        return Err(TabTargetErr::NameChanged {
            expected: target.observed_name().to_owned(),
            actual: actual_name,
        });
    }
    let selection = element
        .get_pattern::<UISelectionItemPattern>()
        .map_err(|error| tab_target_automation("read the targeted tab selection", error))?;
    let container = selection
        .get_selection_container()
        .map_err(|error| tab_target_automation("resolve the targeted tab bar", error))?;
    let actual_container = container
        .get_automation_id()
        .map_err(|error| tab_target_automation("read the targeted tab bar AutomationId", error))?;
    if actual_container != target.selection_container_automation_id() {
        return Err(TabTargetErr::ContainerChanged {
            expected: target.selection_container_automation_id().to_owned(),
            actual: actual_container,
        });
    }

    if !selection
        .is_selected()
        .map_err(|error| tab_target_automation("read the targeted tab selected state", error))?
    {
        selection
            .select()
            .map_err(|error| tab_target_automation("select the targeted document tab", error))?;
    }
    if selection
        .is_selected()
        .map_err(|error| tab_target_automation("confirm the targeted tab selection", error))?
    {
        Ok(())
    } else {
        Err(TabTargetErr::SelectionRejected {
            tab_name: target.observed_name().to_owned(),
        })
    }
}

fn validate_tab_target_process(pid: NonZeroU32, target: &TabTarget) -> Result<(), TabTargetErr> {
    if target.process_id() != pid {
        return Err(TabTargetErr::WrongProcess {
            expected: pid,
            actual: target.process_id(),
        });
    }
    let Some(actual) = process_id(target.window()) else {
        return Err(TabTargetErr::WindowUnavailable {
            window: target.window(),
        });
    };
    if actual != pid {
        return Err(TabTargetErr::WindowProcessChanged {
            window: target.window(),
            expected: pid,
            actual,
        });
    }
    Ok(())
}

fn tab_target_from_root(error: LiveEditorRootErr) -> TabTargetErr {
    match error {
        LiveEditorRootErr::WindowUnavailable { window } => {
            TabTargetErr::WindowUnavailable { window }
        }
        LiveEditorRootErr::WrongProcess {
            window,
            expected,
            actual,
        } => TabTargetErr::WindowProcessChanged {
            window,
            expected,
            actual,
        },
        LiveEditorRootErr::Automation { operation, message } => {
            TabTargetErr::Automation { operation, message }
        }
    }
}

#[expect(
    clippy::needless_pass_by_value,
    reason = "this adapter is passed directly to map_err, which transfers ownership"
)]
fn tab_observation_automation(
    operation: &'static str,
    error: uiautomation::Error,
) -> TabObservationErr {
    TabObservationErr::Automation {
        operation,
        message: error.to_string(),
    }
}

#[expect(
    clippy::needless_pass_by_value,
    reason = "this adapter is passed directly to map_err, which transfers ownership"
)]
fn tab_target_automation(operation: &'static str, error: uiautomation::Error) -> TabTargetErr {
    TabTargetErr::Automation {
        operation,
        message: error.to_string(),
    }
}
