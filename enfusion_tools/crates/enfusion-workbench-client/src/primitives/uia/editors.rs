use std::{io, num::NonZeroU32};

use uiautomation::{
    UIAutomation, UIElement,
    patterns::{UIExpandCollapsePattern, UITogglePattern},
    types::{ControlType, ExpandCollapseState, ToggleState},
};

use crate::workbench::{elements_by_id, observe_windows_on_worker, resolve_observed_root};

#[derive(Default)]
pub struct WorldEditor {
    visualizers: Option<(Vec<i32>, UITogglePattern)>,
}

impl WorldEditor {
    pub const ROOT_AUTOMATION_ID: &'static str = "Arma4WorkbenchApp.worldEditorMain";

    pub fn visualizers(&mut self, automation: &UIAutomation, pid: NonZeroU32) -> io::Result<bool> {
        let windows = observe_windows_on_worker(automation, pid).map_err(io::Error::other)?;
        let mut editors = windows
            .iter()
            .filter(|w| w.automation_id() == Self::ROOT_AUTOMATION_ID);
        let (Some(editor), None) = (editors.next(), editors.next()) else {
            return Err(io::Error::other("Expected one World Editor window"));
        };
        // Opening and closing View costs several seconds on a private desktop.
        // Its toggle pattern still reports live changes after the menu closes.
        if let Some((id, toggle)) = &self.visualizers
            && id == editor.runtime_id()
            && let Ok(visible) = Self::checked(toggle)
        {
            return Ok(visible);
        }
        let root = resolve_observed_root(automation, pid, editor).map_err(io::Error::other)?;
        let toggle = Self::visualizer_toggle(automation, &root)?;
        let visible = Self::checked(&toggle)?;
        self.visualizers = Some((editor.runtime_id().to_owned(), toggle));
        Ok(visible)
    }

    fn checked(toggle: &UITogglePattern) -> io::Result<bool> {
        match toggle.get_toggle_state().map_err(io::Error::other)? {
            ToggleState::On => Ok(true),
            ToggleState::Off => Ok(false),
            ToggleState::Indeterminate => Err(io::Error::other("Indeterminate visualizer state")),
        }
    }

    fn visualizer_toggle(
        automation: &UIAutomation,
        root: &UIElement,
    ) -> io::Result<UITogglePattern> {
        const MENU: &str = "Arma4WorkbenchApp.worldEditorMain.QMenuBar.QAction";
        const ITEM: &str = "Arma4WorkbenchApp.worldEditorMain.QMenuBar.QAction.QMenu.QAction";
        let view = elements_by_id(automation, root, MENU)
            .map_err(io::Error::other)?
            .into_iter()
            .find(|item| item.get_name().ok().as_deref() == Some("View"))
            .ok_or_else(|| io::Error::other("World Editor View menu unavailable"))?;
        let menu = view
            .get_pattern::<UIExpandCollapsePattern>()
            .map_err(io::Error::other)?;
        // Qt sometimes accepts Expand but leaves the menu closed.
        for _ in 0..3 {
            if menu.get_state().map_err(io::Error::other)? != ExpandCollapseState::Collapsed {
                return Err(io::Error::other("World Editor View menu is already open"));
            }
            menu.expand().map_err(io::Error::other)?;
            let toggle = (|| -> uiautomation::Result<Option<UITogglePattern>> {
                for item in elements_by_id(automation, &view, ITEM)? {
                    if item.get_name()? == "Toggle Visualizers" && item.is_enabled()? {
                        return item.get_pattern().map(Some);
                    }
                }
                Ok(None)
            })();
            menu.collapse().map_err(io::Error::other)?;
            if let Some(toggle) = toggle.map_err(io::Error::other)? {
                return Ok(toggle);
            }
        }
        Err(io::Error::other("Could not read View > Toggle Visualizers"))
    }
}

pub struct ParticleEditor;

impl ParticleEditor {
    pub const ROOT_AUTOMATION_ID: &'static str = "Arma4WorkbenchApp.ParticleEditorMain";
    pub const TITLE_PREFIX: &'static str = "Particle Editor - ";
    pub const UNBOUND_DEFAULT_NAME: &'static str = "Unnamed Effect";
}

pub struct AnimationEditor;

impl AnimationEditor {
    pub const ROOT_AUTOMATION_ID: &'static str = "Arma4WorkbenchApp.AnimEditor";
    pub const EMPTY_WINDOW_TITLE: &'static str = "Animation Editor";
    pub const TITLE_PREFIX: &'static str = "Animation Editor - ";
    pub const SAVE_WORKSPACE_AUTOMATION_ID: &'static str =
        "Arma4WorkbenchApp.AnimEditor.mainToolBar.QToolButton";
    pub const SAVE_WORKSPACE_NAME: &'static str = "Save Workspace";
    pub const SAVE_ANIMATIONS_NAME: &'static str = "Save Animations";

    /// Whether the workspace and the animations are unsaved. Each has its own
    /// toolbar save button, enabled while unsaved.
    #[must_use]
    pub fn unsaved(automation: &UIAutomation, root: &UIElement) -> Option<(bool, bool)> {
        if !root.is_enabled().ok()? {
            return None;
        }
        // The toolbar's buttons share this one ID.
        let buttons = elements_by_id(automation, root, Self::SAVE_WORKSPACE_AUTOMATION_ID).ok()?;
        let (mut workspace, mut animations) = (None, None);
        for element in buttons {
            let name = element.get_name().ok()?;
            let unsaved = if name == Self::SAVE_WORKSPACE_NAME {
                &mut workspace
            } else if name == Self::SAVE_ANIMATIONS_NAME {
                &mut animations
            } else {
                continue;
            };
            if element.get_control_type().ok() != Some(ControlType::Button) {
                continue;
            }
            if unsaved.replace(element.is_enabled().ok()?).is_some() {
                return None;
            }
        }
        workspace.zip(animations)
    }
}

pub struct LocalizationEditor;

impl LocalizationEditor {
    pub const ROOT_AUTOMATION_ID: &'static str = "Arma4WorkbenchApp.LocalizationEditorMain";
    pub const EMPTY_WINDOW_TITLE: &'static str = "String Editor";
    pub const TITLE_PREFIX: &'static str = "String Editor - ";
}

pub struct BehaviorEditor;

impl BehaviorEditor {
    pub const ROOT_AUTOMATION_ID: &'static str = "Arma4WorkbenchApp.BehaviorEditorMain";
    pub const TAB_BAR_AUTOMATION_ID: &'static str = "Arma4WorkbenchApp.BehaviorEditorMain.centralwidget.m_BehaviorEditorTabsWidget.qt_tabwidget_tabbar";
    pub const UNBOUND_DEFAULT_NAME: &'static str = "untitled";
}

pub struct AudioEditor;

impl AudioEditor {
    pub const ROOT_AUTOMATION_ID: &'static str = "Arma4WorkbenchApp.AudioEditorMainWindow";
    pub const TAB_BAR_AUTOMATION_ID: &'static str =
        "Arma4WorkbenchApp.AudioEditorMainWindow.centralwidget.tabWidget.qt_tabwidget_tabbar";
}

pub struct ProcAnimEditor;

impl ProcAnimEditor {
    pub const ROOT_AUTOMATION_ID: &'static str = "Arma4WorkbenchApp.ProcAnimEditorMainWindow";
    pub const TAB_BAR_AUTOMATION_ID: &'static str =
        "Arma4WorkbenchApp.ProcAnimEditorMainWindow.centralwidget.tabWidget.qt_tabwidget_tabbar";
}

pub struct ScriptEditor;

impl ScriptEditor {
    pub const ROOT_AUTOMATION_ID: &'static str = "Arma4WorkbenchApp.ScriptEditorMain";
    pub const TAB_BAR_AUTOMATION_ID: &'static str =
        "Arma4WorkbenchApp.ScriptEditorMain.centralwidget.splitter.codeTab.qt_tabwidget_tabbar";
}
