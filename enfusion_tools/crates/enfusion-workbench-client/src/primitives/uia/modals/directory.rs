//! Select and verify the project root in Workbench's resource picker.

mod directed;

use std::{
    io, thread,
    time::{Duration, Instant},
};

use thiserror::Error;
use uiautomation::{
    UIAutomation, UIElement,
    patterns::{UIGridItemPattern, UISelectionItemPattern, UISelectionPattern, UIValuePattern},
    types::{ControlType, TreeScope, UIProperty},
};

use crate::workbench::{RootRunErr, resolve_observed_root};

use super::ResourceFileDialog;

const TREE_ID: &str = "Arma4WorkbenchApp.FileDlg.splitter.layoutWidget.fileTree";
const FILTER_ID: &str = "Arma4WorkbenchApp.FileDlg.splitter.layoutWidget.filterEditBox";
const STOCK_ROOT: &str = "ArmaReforger";
const POLL: Duration = Duration::from_millis(40);
const SETTLE: Duration = Duration::from_secs(2);

#[derive(Debug, Error)]
pub enum ResourceProjectErr {
    #[error("the deadline elapsed while verifying the resource picker project")]
    Deadline,
    #[error("expected one {control} in the resource picker")]
    Control { control: &'static str },
    #[error("the resource picker project filter is active")]
    Filtered,
    #[error("could not prove a unique project root row for '{project}'")]
    ProjectRoot { project: String },
    #[error("the resource picker project is not its current, sole selection")]
    Selection,
    #[error("the resource picker is on the active input desktop")]
    InputDesktop,
    #[error("could not direct a click to the exact resource picker row: {reason}")]
    Directed { reason: &'static str },
    #[error("native resource picker verification failed: {0}")]
    Windows(#[from] io::Error),
    #[error("resource picker project automation failed: {0}")]
    Automation(#[from] uiautomation::Error),
    #[error(transparent)]
    Root(#[from] RootRunErr),
}

impl ResourceFileDialog {
    pub(crate) async fn select_project(
        &self,
        project: &str,
        deadline: Instant,
    ) -> Result<(), ResourceProjectErr> {
        let observed = self.event().window().clone();
        let project = project.to_owned();
        self.caught
            .uia()
            .run_on_root(observed.clone(), move |automation, root| {
                let (tree, row) = project_row(automation, root, &project, deadline)?;
                if current_selection(automation, &tree, &row)? {
                    return ensure_time(deadline);
                }

                let expected = row.get_runtime_id()?;
                directed::click(automation, &observed, &project, &row, deadline)?;

                let settle = Instant::now()
                    .checked_add(SETTLE)
                    .unwrap_or(deadline)
                    .min(deadline);
                loop {
                    let root = resolve_observed_root(automation, observed.process_id(), &observed)?;
                    let (tree, row) = project_row(automation, &root, &project, deadline)?;
                    if row.get_runtime_id()? != expected {
                        return Err(ResourceProjectErr::Selection);
                    }
                    if current_selection(automation, &tree, &row)? {
                        return ensure_time(deadline);
                    }
                    let remaining = settle.saturating_duration_since(Instant::now());
                    if remaining.is_zero() {
                        return Err(ResourceProjectErr::Selection);
                    }
                    thread::sleep(POLL.min(remaining));
                }
            })
            .await?
    }
}

pub(super) fn verify_project(
    automation: &UIAutomation,
    root: &UIElement,
    project: &str,
    deadline: Instant,
) -> Result<(), ResourceProjectErr> {
    let (tree, row) = project_row(automation, root, project, deadline)?;
    if !current_selection(automation, &tree, &row)? {
        return Err(ResourceProjectErr::Selection);
    }
    ensure_time(deadline)
}

fn project_row(
    automation: &UIAutomation,
    root: &UIElement,
    project: &str,
    deadline: Instant,
) -> Result<(UIElement, UIElement), ResourceProjectErr> {
    ensure_time(deadline)?;
    let pid = root.get_process_id()?;
    // The World picker has no filter box.
    let filter = controls(
        automation,
        root,
        FILTER_ID,
        ControlType::Edit,
        "QLineEdit",
        pid,
    )?;
    match filter.as_slice() {
        [] => {}
        [filter]
            if filter
                .get_pattern::<UIValuePattern>()?
                .get_value()?
                .is_empty() => {}
        [_] => return Err(ResourceProjectErr::Filtered),
        _ => {
            return Err(ResourceProjectErr::Control {
                control: "QLineEdit",
            });
        }
    }
    let tree = exact_control(
        automation,
        root,
        TREE_ID,
        ControlType::Tree,
        "ResourceTreeView",
        pid,
    )?;
    let condition = automation.create_true_condition()?;
    let mut anchor = None;
    let mut target = None;
    let invalid = || ResourceProjectErr::ProjectRoot {
        project: project.to_owned(),
    };
    for row in tree.find_all(TreeScope::Children, &condition)? {
        ensure_time(deadline)?;
        if row.get_control_type()? != ControlType::TreeItem
            || row.get_automation_id()? != TREE_ID
            || row.get_process_id()? != pid
        {
            continue;
        }
        let name = row.get_name()?;
        if name == STOCK_ROOT && anchor.replace(row.clone()).is_some() {
            return Err(invalid());
        }
        if name == project && target.replace(row).is_some() {
            return Err(invalid());
        }
    }
    let (Some(anchor), Some(target)) = (anchor, target) else {
        return Err(invalid());
    };
    // Qt exposes a flat list. The unfiltered grid's known stock root anchors
    // the root indentation without assuming a font, DPI, or indentation width.
    let root_bounds = anchor.get_bounding_rectangle()?;
    let target_bounds = target.get_bounding_rectangle()?;
    if anchor.get_pattern::<UIGridItemPattern>()?.get_row()? != 0
        || root_bounds.get_left() >= root_bounds.get_right()
        || root_bounds.get_top() >= root_bounds.get_bottom()
        || root_bounds.get_left() != target_bounds.get_left()
        || root_bounds.get_right() != target_bounds.get_right()
        || target_bounds.get_top() >= target_bounds.get_bottom()
        || anchor.is_offscreen()?
        || target.is_offscreen()?
        || target.get_runtime_id()?.is_empty()
    {
        return Err(invalid());
    }
    Ok((tree, target))
}

fn exact_control(
    automation: &UIAutomation,
    root: &UIElement,
    id: &'static str,
    control: ControlType,
    class: &'static str,
    pid: u32,
) -> Result<UIElement, ResourceProjectErr> {
    match controls(automation, root, id, control, class, pid)?.as_slice() {
        [element] => Ok(element.clone()),
        _ => Err(ResourceProjectErr::Control { control: class }),
    }
}

fn controls(
    automation: &UIAutomation,
    root: &UIElement,
    id: &'static str,
    control: ControlType,
    class: &'static str,
    pid: u32,
) -> Result<Vec<UIElement>, ResourceProjectErr> {
    let condition =
        automation.create_property_condition(UIProperty::AutomationId, id.into(), None)?;
    let mut matched = Vec::new();
    for element in root.find_all(TreeScope::Descendants, &condition)? {
        if element.get_control_type()? == control
            && element.get_classname()? == class
            && element.get_process_id()? == pid
        {
            matched.push(element);
        }
    }
    Ok(matched)
}

fn current_selection(
    automation: &UIAutomation,
    tree: &UIElement,
    row: &UIElement,
) -> Result<bool, ResourceProjectErr> {
    if !row.has_keyboard_focus()? {
        return Ok(false);
    }
    let item = row.get_pattern::<UISelectionItemPattern>()?;
    if !item.is_selected()?
        || !automation.compare_elements(tree, &item.get_selection_container()?)?
    {
        return Ok(false);
    }
    let selected = tree.get_pattern::<UISelectionPattern>()?.get_selection()?;
    let [selected] = selected.as_slice() else {
        return Ok(false);
    };
    Ok(automation.compare_elements(row, selected)?)
}

fn ensure_time(deadline: Instant) -> Result<(), ResourceProjectErr> {
    if Instant::now() >= deadline {
        return Err(ResourceProjectErr::Deadline);
    }
    Ok(())
}
