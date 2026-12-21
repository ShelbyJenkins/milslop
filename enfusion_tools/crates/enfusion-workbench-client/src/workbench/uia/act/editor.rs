mod desktop;
mod particle;

use std::{
    num::NonZeroU32,
    time::{Duration, Instant},
};

use crate::workbench::runs_as_created;
use thiserror::Error;
use tokio::time::timeout_at;
use uiautomation::{
    UIAutomation, UIElement,
    patterns::{UIExpandCollapsePattern, UIInvokePattern},
    types::{ControlType, Handle, TreeScope},
};

use crate::workbench::uia::{
    observe::{EditorWatch, EditorWatchErr, WindowHandle, WindowSnapshot},
    service::{
        EditorWindowErr, WorkbenchUia, is_input_indicator, observe_windows, process_id,
        resolve_observed_root,
    },
};

use super::tabs::{DocumentTabEndpoint, TabTarget, TabTargetErr};

const EDITOR_ACTION_WAIT: Duration = Duration::from_secs(3);
const EDITOR_ACTION_POLL: Duration = Duration::from_millis(40);

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum EditorMenuAction {
    Close,
    Exit,
}

impl EditorMenuAction {
    const fn name(self) -> &'static str {
        match self {
            Self::Close => "Close",
            Self::Exit => "Exit",
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Error)]
pub enum EditorMenuActionErr {
    #[error("editor window {window} no longer identifies a live process")]
    WindowUnavailable { window: WindowHandle },

    #[error("editor window {window} belongs to process {actual}, not Workbench process {expected}")]
    WrongProcess {
        window: WindowHandle,
        expected: NonZeroU32,
        actual: NonZeroU32,
    },

    #[error("{operation} failed: {message}")]
    Automation {
        operation: &'static str,
        message: String,
    },

    #[error("editor window {window} exposes {count} 'File' menu items; exactly one is required")]
    FileMenuShape { window: WindowHandle, count: usize },

    #[error(
        "editor window {window} exposes {count} '{name}' menu actions after waiting {waited:?}; exactly one is required"
    )]
    ActionShape {
        window: WindowHandle,
        name: &'static str,
        count: usize,
        waited: Duration,
    },

    #[error("the UI Automation worker stopped before the editor menu action completed")]
    ServiceStopped,
}

/// One open editor window of a Workbench process, addressed for menu
/// actions, document tabs, and modal watching.
#[derive(Clone, Debug)]
pub struct EditorEndpoint {
    uia: WorkbenchUia,
    window: WindowHandle,
}

impl EditorEndpoint {
    pub fn new(uia: &WorkbenchUia, window: WindowHandle) -> Result<Self, EditorWindowErr> {
        uia.validate_editor_window(window)?;
        Ok(Self {
            uia: uia.clone(),
            window,
        })
    }

    #[must_use]
    pub const fn window(&self) -> WindowHandle {
        self.window
    }

    pub fn watch(&self) -> Result<EditorWatch, EditorWatchErr> {
        EditorWatch::new(&self.uia, self.window)
    }

    pub fn tab(&self, target: TabTarget) -> Result<DocumentTabEndpoint, TabTargetErr> {
        if target.process_id() != self.uia.process_id() {
            return Err(TabTargetErr::WrongProcess {
                expected: self.uia.process_id(),
                actual: target.process_id(),
            });
        }
        if target.window() != self.window {
            return Err(TabTargetErr::WrongWindow {
                expected: self.window,
                actual: target.window(),
            });
        }
        Ok(DocumentTabEndpoint::from_validated(
            self.uia.clone(),
            target,
        ))
    }

    /// Dispatch File → Close, closing the editor's active document.
    pub async fn close(&self) -> Result<(), EditorMenuActionErr> {
        self.menu_action(EditorMenuAction::Close).await
    }

    /// Dispatch File → Exit, closing the editor window.
    pub async fn exit(&self) -> Result<(), EditorMenuActionErr> {
        self.menu_action(EditorMenuAction::Exit).await
    }

    async fn menu_action(&self, action: EditorMenuAction) -> Result<(), EditorMenuActionErr> {
        let pid = self.uia.process_id();
        let window = self.window;
        self.uia
            .run(move |automation| invoke_editor_menu_action(automation, pid, window, action))
            .await
            .map_err(|_| EditorMenuActionErr::ServiceStopped)?
    }
}

pub fn invoke_editor_menu_action(
    automation: &UIAutomation,
    pid: NonZeroU32,
    window: WindowHandle,
    action: EditorMenuAction,
) -> Result<(), EditorMenuActionErr> {
    let root = live_editor_root(automation, pid, window).map_err(editor_menu_from_root)?;
    let file_menus = menu_items(automation, &root, pid, "File")?;
    let [file_menu] = file_menus.as_slice() else {
        return Err(EditorMenuActionErr::FileMenuShape {
            window,
            count: file_menus.len(),
        });
    };
    file_menu
        .get_pattern::<UIExpandCollapsePattern>()
        .and_then(|pattern| pattern.expand())
        .map_err(|error| editor_menu_automation("expand the File menu", error))?;

    let started = std::time::Instant::now();
    let action_item = loop {
        let items = menu_items(automation, &root, pid, action.name())?;
        match items.as_slice() {
            [item] => break item.clone(),
            [] if started.elapsed() < EDITOR_ACTION_WAIT => {
                std::thread::sleep(EDITOR_ACTION_POLL);
            }
            items => {
                return Err(EditorMenuActionErr::ActionShape {
                    window,
                    name: action.name(),
                    count: items.len(),
                    waited: started.elapsed(),
                });
            }
        }
    };
    action_item
        .get_pattern::<UIInvokePattern>()
        .and_then(|pattern| pattern.invoke())
        .map_err(|error| editor_menu_automation("invoke the editor menu action", error))
}

fn menu_items(
    automation: &UIAutomation,
    root: &UIElement,
    pid: NonZeroU32,
    name: &str,
) -> Result<Vec<UIElement>, EditorMenuActionErr> {
    let condition = automation
        .create_true_condition()
        .map_err(|error| editor_menu_automation("create the menu-item query", error))?;
    let descendants = root
        .find_all(TreeScope::Descendants, &condition)
        .map_err(|error| editor_menu_automation("enumerate editor controls", error))?;
    let mut matching = Vec::new();
    for element in descendants {
        let element_pid = element
            .get_process_id()
            .map_err(|error| editor_menu_automation("read a menu-item process ID", error))?;
        let control_type = element
            .get_control_type()
            .map_err(|error| editor_menu_automation("read a menu-item control type", error))?;
        let element_name = element
            .get_name()
            .map_err(|error| editor_menu_automation("read a menu-item name", error))?;
        if element_pid == pid.get() && control_type == ControlType::MenuItem && element_name == name
        {
            matching.push(element);
        }
    }
    Ok(matching)
}

pub fn live_editor_root(
    automation: &UIAutomation,
    pid: NonZeroU32,
    window: WindowHandle,
) -> Result<UIElement, LiveEditorRootErr> {
    let Some(actual) = process_id(window) else {
        return Err(LiveEditorRootErr::WindowUnavailable { window });
    };
    if actual != pid {
        return Err(LiveEditorRootErr::WrongProcess {
            window,
            expected: pid,
            actual,
        });
    }
    let root = automation
        .element_from_handle(Handle::from(window.as_raw()))
        .map_err(|error| LiveEditorRootErr::Automation {
            operation: "resolve the editor window",
            message: error.to_string(),
        })?;
    let root_pid = root
        .get_process_id()
        .map_err(|error| LiveEditorRootErr::Automation {
            operation: "read the editor process ID",
            message: error.to_string(),
        })?;
    if root_pid != pid.get() {
        let actual =
            NonZeroU32::new(root_pid).ok_or(LiveEditorRootErr::WindowUnavailable { window })?;
        return Err(LiveEditorRootErr::WrongProcess {
            window,
            expected: pid,
            actual,
        });
    }
    Ok(root)
}

pub enum LiveEditorRootErr {
    WindowUnavailable {
        window: WindowHandle,
    },
    WrongProcess {
        window: WindowHandle,
        expected: NonZeroU32,
        actual: NonZeroU32,
    },
    Automation {
        operation: &'static str,
        message: String,
    },
}

fn editor_menu_from_root(error: LiveEditorRootErr) -> EditorMenuActionErr {
    match error {
        LiveEditorRootErr::WindowUnavailable { window } => {
            EditorMenuActionErr::WindowUnavailable { window }
        }
        LiveEditorRootErr::WrongProcess {
            window,
            expected,
            actual,
        } => EditorMenuActionErr::WrongProcess {
            window,
            expected,
            actual,
        },
        LiveEditorRootErr::Automation { operation, message } => {
            EditorMenuActionErr::Automation { operation, message }
        }
    }
}

#[expect(
    clippy::needless_pass_by_value,
    reason = "this adapter is passed directly to map_err, which transfers ownership"
)]
fn editor_menu_automation(
    operation: &'static str,
    error: uiautomation::Error,
) -> EditorMenuActionErr {
    EditorMenuActionErr::Automation {
        operation,
        message: error.to_string(),
    }
}
