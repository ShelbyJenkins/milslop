//! Individual UI Automation actions for recognized Workbench dialogs.

use std::{
    num::NonZeroU32,
    time::{Duration, Instant},
};

use thiserror::Error;
use uiautomation::{
    UIAutomation, UIElement,
    patterns::{UIInvokePattern, UIValuePattern},
    types::{ControlType, TreeScope},
};

use crate::{CaughtModal, ControlSnapshot, workbench::RootRunErr};

use super::{
    directory::verify_project,
    recognition::{ResourceFileDialog, SaveModal, SaveModalAction, SaveSetDialog},
};

const MODAL_ACTION_POLL: Duration = Duration::from_millis(40);

/// The resource file dialog enables its buttons asynchronously after the
/// filename settles, so button invocations wait this long for the control
/// to enable.
const ACTION_ENABLE_WAIT: Duration = Duration::from_secs(2);

struct PickerAcceptance {
    project: String,
    file_name: ControlSnapshot,
    value: String,
    deadline: Instant,
    verify: AcceptanceGuard,
}

type AcceptanceGuard = Box<dyn FnOnce(&UIAutomation) -> Result<(), String> + Send>;

#[derive(Debug, Clone, PartialEq, Eq, Error)]
pub enum ModalActionErr {
    #[error(
        "the modal belongs to Workbench process {modal_pid}, not service process {service_pid}"
    )]
    WrongService {
        modal_pid: NonZeroU32,
        service_pid: NonZeroU32,
    },

    #[error("the UI Automation event service stopped before the modal action completed")]
    ServiceStopped,

    #[error("the captured modal changed or closed before its action could be invoked")]
    ModalChanged,

    #[error("modal action '{name}' ({automation_id}) remained disabled")]
    ActionDisabled { name: String, automation_id: String },

    #[error("the deadline elapsed before the modal action could be invoked")]
    Deadline,

    #[error("failed to invoke the modal action: {message}")]
    Automation { message: String },
}

#[derive(Debug, Clone, PartialEq, Eq, Error)]
pub enum ResourceFileDialogActionErr {
    #[error(
        "the modal belongs to Workbench process {modal_pid}, not service process {service_pid}"
    )]
    WrongService {
        modal_pid: NonZeroU32,
        service_pid: NonZeroU32,
    },

    #[error("the UI Automation event service stopped before the file-dialog action completed")]
    ServiceStopped,

    #[error("the captured resource file dialog changed or closed before it could be controlled")]
    ModalChanged,

    #[error("the deadline elapsed before the picker filename could be set")]
    Deadline,

    #[error("the resource file dialog filename cannot be empty")]
    EmptyFileName,

    #[error("the resource file dialog filename control is read-only")]
    ReadOnlyFileName,

    #[error("the resource file dialog retained filename '{actual}' instead of '{expected}'")]
    FileNameMismatch { expected: String, actual: String },

    #[error("failed to control the resource file dialog: {message}")]
    Automation { message: String },
}

impl From<RootRunErr> for ModalActionErr {
    fn from(error: RootRunErr) -> Self {
        match error {
            RootRunErr::ServiceStopped => Self::ServiceStopped,
            RootRunErr::Changed => Self::ModalChanged,
            RootRunErr::Automation { message } => Self::Automation { message },
        }
    }
}

impl From<RootRunErr> for ResourceFileDialogActionErr {
    fn from(error: RootRunErr) -> Self {
        match error {
            RootRunErr::ServiceStopped => Self::ServiceStopped,
            RootRunErr::Changed => Self::ModalChanged,
            RootRunErr::Automation { message } => Self::Automation { message },
        }
    }
}

/// A Workbench message box, known by its title and text, and the button
/// that answers it.
#[derive(Debug)]
pub struct PromptAnswer {
    pub title: &'static str,
    pub text: String,
    pub button: &'static str,
}

impl CaughtModal {
    /// Press the button of `expected` when this modal is that message box.
    /// Any other modal reports `false`.
    pub(crate) async fn answer(&self, expected: &PromptAnswer) -> Result<bool, ModalActionErr> {
        let modal = self.event();
        if modal.window().title() != expected.title
            || !modal
                .controls()
                .iter()
                .any(|control| control.name().eq_ignore_ascii_case(&expected.text))
        {
            return Ok(false);
        }
        let mut buttons = modal.controls().iter().filter(|control| {
            control.control_type() == ControlType::Button && control.name() == expected.button
        });
        let button = buttons
            .next()
            .filter(|_| buttons.next().is_none())
            .ok_or(ModalActionErr::ModalChanged)?;
        self.invoke(button.clone(), None, None, None).await?;
        Ok(true)
    }

    /// Invoke one captured button of this modal on the worker thread,
    /// optionally waiting up to `enabled_wait` for the control to enable.
    async fn invoke(
        &self,
        button: ControlSnapshot,
        enabled_wait: Option<Duration>,
        deadline: Option<Instant>,
        picker_target: Option<PickerAcceptance>,
    ) -> Result<(), ModalActionErr> {
        let modal_pid = self.event().window().process_id();
        let service_pid = self.uia().process_id();
        if modal_pid != service_pid {
            return Err(ModalActionErr::WrongService {
                modal_pid,
                service_pid,
            });
        }

        self.uia()
            .run_on_root(self.event().window().clone(), move |automation, root| {
                invoke_modal_button(
                    automation,
                    root,
                    &button,
                    enabled_wait,
                    deadline,
                    picker_target,
                )
            })
            .await?
    }
}

impl SaveModal {
    pub async fn resolve(self, action: SaveModalAction) -> Result<(), ModalActionErr> {
        let button = match action {
            SaveModalAction::Save => self.save,
            SaveModalAction::Discard => self.discard,
            SaveModalAction::Cancel => self.cancel,
        };
        self.caught.invoke(button, None, None, None).await
    }

    pub async fn save(self) -> Result<(), ModalActionErr> {
        self.resolve(SaveModalAction::Save).await
    }

    pub async fn discard(self) -> Result<(), ModalActionErr> {
        self.resolve(SaveModalAction::Discard).await
    }

    pub async fn cancel(self) -> Result<(), ModalActionErr> {
        self.resolve(SaveModalAction::Cancel).await
    }
}

impl SaveSetDialog {
    /// Cancel keeps the dirty World Editor and every file as they were.
    pub(crate) async fn cancel(self) -> Result<(), ModalActionErr> {
        self.caught.invoke(self.cancel, None, None, None).await
    }
}

impl ResourceFileDialog {
    pub async fn set_file_name(&self, file_name: &str) -> Result<(), ResourceFileDialogActionErr> {
        self.write_file_name(file_name, None).await
    }

    pub(crate) async fn set_file_name_before(
        &self,
        file_name: &str,
        deadline: Instant,
    ) -> Result<(), ResourceFileDialogActionErr> {
        self.write_file_name(file_name, Some(deadline)).await
    }

    async fn write_file_name(
        &self,
        file_name: &str,
        deadline: Option<Instant>,
    ) -> Result<(), ResourceFileDialogActionErr> {
        self.require_same_service()?;
        if file_name.is_empty() {
            return Err(ResourceFileDialogActionErr::EmptyFileName);
        }

        let control = self.file_name.clone();
        let value = file_name.to_owned();
        self.caught
            .uia()
            .run_on_root(self.event().window().clone(), move |automation, root| {
                set_file_name_value(automation, root, &control, &value, deadline)
            })
            .await?
    }

    pub async fn accept(&self) -> Result<(), ModalActionErr> {
        self.caught
            .invoke(self.accept.clone(), Some(ACTION_ENABLE_WAIT), None, None)
            .await
    }

    /// Invoke Cancel on the captured picker. The workflow observes dismissal.
    pub async fn cancel(&self) -> Result<(), ModalActionErr> {
        self.caught
            .invoke(self.cancel.clone(), Some(ACTION_ENABLE_WAIT), None, None)
            .await
    }

    pub(crate) async fn accept_before(
        &self,
        project: &str,
        file_name: &str,
        deadline: Instant,
        verify: impl FnOnce(&UIAutomation) -> Result<(), String> + Send + 'static,
    ) -> Result<(), ModalActionErr> {
        self.caught
            .invoke(
                self.accept.clone(),
                Some(ACTION_ENABLE_WAIT),
                Some(deadline),
                Some(PickerAcceptance {
                    project: project.to_owned(),
                    file_name: self.file_name.clone(),
                    value: file_name.to_owned(),
                    deadline,
                    verify: Box::new(verify),
                }),
            )
            .await
    }

    pub(crate) async fn cancel_before(&self, deadline: Instant) -> Result<(), ModalActionErr> {
        self.caught
            .invoke(
                self.cancel.clone(),
                Some(ACTION_ENABLE_WAIT),
                Some(deadline),
                None,
            )
            .await
    }

    fn require_same_service(&self) -> Result<(), ResourceFileDialogActionErr> {
        let modal_pid = self.caught.event().window().process_id();
        let service_pid = self.caught.uia().process_id();
        if modal_pid == service_pid {
            Ok(())
        } else {
            Err(ResourceFileDialogActionErr::WrongService {
                modal_pid,
                service_pid,
            })
        }
    }
}

/// Re-resolve the captured modal and button by stable identity and invoke
/// the button, refusing whenever anything observed at capture time changed.
fn invoke_modal_button(
    automation: &UIAutomation,
    root: &UIElement,
    button: &ControlSnapshot,
    enabled_wait: Option<Duration>,
    deadline: Option<Instant>,
    picker_target: Option<PickerAcceptance>,
) -> Result<(), ModalActionErr> {
    if button.runtime_id().is_empty() {
        return Err(ModalActionErr::ModalChanged);
    }
    let condition =
        automation
            .create_true_condition()
            .map_err(|error| ModalActionErr::Automation {
                message: error.to_string(),
            })?;
    let descendants = root
        .find_all(TreeScope::Descendants, &condition)
        .map_err(|error| ModalActionErr::Automation {
            message: error.to_string(),
        })?;
    let mut matches = Vec::new();
    for element in descendants {
        if automation_property(element.get_runtime_id())? == button.runtime_id() {
            matches.push(element);
        }
    }
    let [element] = matches.as_slice() else {
        return Err(ModalActionErr::ModalChanged);
    };
    if let Some(wait) = enabled_wait {
        let started = Instant::now();
        while !automation_property(element.is_enabled())? {
            if deadline.is_some_and(|deadline| Instant::now() >= deadline) {
                return Err(ModalActionErr::Deadline);
            }
            if started.elapsed() >= wait {
                return Err(ModalActionErr::ActionDisabled {
                    name: button.name().to_owned(),
                    automation_id: button.automation_id().to_owned(),
                });
            }
            std::thread::sleep(MODAL_ACTION_POLL);
        }
    }

    let pattern = automation_property(element.get_pattern::<UIInvokePattern>())?;
    if let Some(target) = picker_target {
        (target.verify)(automation).map_err(|message| ModalActionErr::Automation { message })?;
        let file_name = live_control(automation, root, &target.file_name).map_err(|error| {
            ModalActionErr::Automation {
                message: error.to_string(),
            }
        })?;
        let actual = automation_property(
            file_name
                .get_pattern::<UIValuePattern>()
                .and_then(|pattern| pattern.get_value()),
        )?;
        if actual != target.value {
            return Err(ModalActionErr::ModalChanged);
        }
        verify_project(automation, root, &target.project, target.deadline).map_err(|error| {
            ModalActionErr::Automation {
                message: error.to_string(),
            }
        })?;
    }
    if automation_property(element.get_runtime_id())? != button.runtime_id()
        || automation_property(element.get_control_type())? != ControlType::Button
        || automation_property(element.get_name())? != button.name()
        || automation_property(element.get_automation_id())? != button.automation_id()
        || !automation_property(element.is_enabled())?
    {
        return Err(ModalActionErr::ModalChanged);
    }
    if deadline.is_some_and(|deadline| Instant::now() >= deadline) {
        return Err(ModalActionErr::Deadline);
    }
    automation_property(pattern.invoke())
}

fn automation_property<T>(result: uiautomation::Result<T>) -> Result<T, ModalActionErr> {
    result.map_err(|error| ModalActionErr::Automation {
        message: error.to_string(),
    })
}

/// Re-resolve the captured filename control by stable identity and write
/// `value` through its Value pattern, verifying the dialog retained it.
fn set_file_name_value(
    automation: &UIAutomation,
    root: &UIElement,
    control: &ControlSnapshot,
    value: &str,
    deadline: Option<Instant>,
) -> Result<(), ResourceFileDialogActionErr> {
    let element = live_control(automation, root, control)?;
    if element.get_control_type().map_err(file_dialog_automation)? != ControlType::Edit {
        return Err(ResourceFileDialogActionErr::ModalChanged);
    }
    let value_pattern = element
        .get_pattern::<UIValuePattern>()
        .map_err(file_dialog_automation)?;
    if value_pattern
        .is_readonly()
        .map_err(file_dialog_automation)?
    {
        return Err(ResourceFileDialogActionErr::ReadOnlyFileName);
    }
    if deadline.is_some_and(|deadline| Instant::now() >= deadline) {
        return Err(ResourceFileDialogActionErr::Deadline);
    }
    value_pattern
        .set_value(value)
        .map_err(file_dialog_automation)?;
    let actual = value_pattern.get_value().map_err(file_dialog_automation)?;
    if actual == value {
        Ok(())
    } else {
        Err(ResourceFileDialogActionErr::FileNameMismatch {
            expected: value.to_owned(),
            actual,
        })
    }
}

fn live_control(
    automation: &UIAutomation,
    root: &UIElement,
    control: &ControlSnapshot,
) -> Result<UIElement, ResourceFileDialogActionErr> {
    if control.runtime_id().is_empty() {
        return Err(ResourceFileDialogActionErr::ModalChanged);
    }
    let condition = automation
        .create_true_condition()
        .map_err(file_dialog_automation)?;
    let matching = root
        .find_all(TreeScope::Descendants, &condition)
        .map_err(file_dialog_automation)?
        .into_iter()
        .filter_map(|element| {
            element
                .get_runtime_id()
                .ok()
                .filter(|runtime_id| runtime_id == control.runtime_id())
                .map(|_| element)
        })
        .collect::<Vec<_>>();
    let [element] = matching.as_slice() else {
        return Err(ResourceFileDialogActionErr::ModalChanged);
    };
    if element
        .get_automation_id()
        .map_err(file_dialog_automation)?
        != control.automation_id()
        || element.get_name().map_err(file_dialog_automation)? != control.name()
    {
        return Err(ResourceFileDialogActionErr::ModalChanged);
    }
    Ok(element.clone())
}

fn file_dialog_automation(error: uiautomation::Error) -> ResourceFileDialogActionErr {
    ResourceFileDialogActionErr::Automation {
        message: error.to_string(),
    }
}
