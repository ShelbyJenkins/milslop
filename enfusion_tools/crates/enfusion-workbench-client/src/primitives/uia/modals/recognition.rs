//! Recognition of caught modals into actionable, typed dialogs.
//!
//! Parsing identifies a [`CaughtModal`]'s dialog and required controls.
//! Action primitives use the captured identities to recheck their targets.

use thiserror::Error;
use uiautomation::types::ControlType;

use crate::{
    CaughtModal, ControlSnapshot, EventSequence, ModalEvent,
    workbench::{QT_MESSAGE_BOX_AUTOMATION_ID, QT_MESSAGE_BOX_CLASS},
};

/// Framework identity Qt reports for every Workbench dialog this module
/// recognizes.
const QT_FRAMEWORK: &str = "Qt";

const QT_MESSAGE_BOX_ACTION_AUTOMATION_ID: &str =
    "Arma4WorkbenchApp.QMessageBox.qt_msgbox_buttonbox.QPushButton";

const SAVE_SET_DIALOG_AUTOMATION_ID: &str = "Arma4WorkbenchApp.SaveChangesDialog";
const SAVE_SET_CANCEL_AUTOMATION_ID: &str = "Arma4WorkbenchApp.SaveChangesDialog.buttonCancel";
const SAVE_SET_TREE_AUTOMATION_ID: &str =
    "Arma4WorkbenchApp.SaveChangesDialog.messageGroupBox.fileTree";
const SAVE_SET_COUNT_AUTOMATION_ID: &str =
    "Arma4WorkbenchApp.SaveChangesDialog.messageGroupBox.selectionLabel";

const RESOURCE_FILE_DIALOG_AUTOMATION_ID: &str = "Arma4WorkbenchApp.FileDlg";
const RESOURCE_FILE_NAME_AUTOMATION_ID: &str = "Arma4WorkbenchApp.FileDlg.fileNameEdit";
const RESOURCE_FILE_ACCEPT_AUTOMATION_ID: &str = "Arma4WorkbenchApp.FileDlg.okButton";
const RESOURCE_FILE_CANCEL_AUTOMATION_ID: &str = "Arma4WorkbenchApp.FileDlg.cancelButton";

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum SaveModalAction {
    Save,
    Discard,
    Cancel,
}

impl SaveModalAction {
    const ALL: [Self; 3] = [Self::Save, Self::Discard, Self::Cancel];

    const fn accessible_name(self) -> &'static str {
        match self {
            Self::Save => "Yes",
            Self::Discard => "No",
            Self::Cancel => "Cancel",
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Error)]
pub enum SaveModalParseErrKind {
    #[error(
        "dialog identity is AutomationId '{automation_id}', class '{class_name}', framework '{framework_id}'"
    )]
    WrongDialogIdentity {
        automation_id: String,
        class_name: String,
        framework_id: String,
    },

    #[error("save-modal action {action:?} has {count} matching accessible buttons")]
    ActionShape {
        action: SaveModalAction,
        count: usize,
    },

    #[error("save-modal button set contains unexpected actions: {names:?}")]
    UnexpectedActions { names: Vec<String> },
}

#[derive(Debug, Error)]
#[error("the caught modal is not a save modal: {kind}")]
pub struct SaveModalParseErr {
    kind: SaveModalParseErrKind,
    modal: CaughtModal,
}

impl SaveModalParseErr {
    #[must_use]
    pub const fn kind(&self) -> &SaveModalParseErrKind {
        &self.kind
    }

    #[must_use]
    pub const fn modal(&self) -> &CaughtModal {
        &self.modal
    }

    #[must_use]
    pub fn into_modal(self) -> CaughtModal {
        self.modal
    }

    const fn new(modal: CaughtModal, kind: SaveModalParseErrKind) -> Self {
        Self { kind, modal }
    }
}

/// A causally attributed Qt save prompt with all three actions proven present.
///
/// Recognition uses the persistent `QMessageBox` identity and accessible button
/// roles. Workflow admission checks the question and the affected document.
#[derive(Debug)]
#[must_use]
pub struct SaveModal {
    pub(super) caught: CaughtModal,
    pub(super) save: ControlSnapshot,
    pub(super) discard: ControlSnapshot,
    pub(super) cancel: ControlSnapshot,
}

impl SaveModal {
    pub const ACTIONS: [SaveModalAction; 3] = SaveModalAction::ALL;

    #[must_use]
    pub const fn sequence(&self) -> EventSequence {
        self.caught.sequence()
    }

    #[must_use]
    pub const fn event(&self) -> &ModalEvent {
        self.caught.event()
    }
}

impl TryFrom<CaughtModal> for SaveModal {
    type Error = SaveModalParseErr;

    fn try_from(caught: CaughtModal) -> Result<Self, Self::Error> {
        let window = caught.event().window();
        if window.automation_id() != QT_MESSAGE_BOX_AUTOMATION_ID
            || window.class_name() != QT_MESSAGE_BOX_CLASS
            || window.framework_id() != QT_FRAMEWORK
        {
            let kind = SaveModalParseErrKind::WrongDialogIdentity {
                automation_id: window.automation_id().to_owned(),
                class_name: window.class_name().to_owned(),
                framework_id: window.framework_id().to_owned(),
            };
            return Err(SaveModalParseErr::new(caught, kind));
        }

        let buttons = caught
            .event()
            .controls()
            .iter()
            .filter(|control| {
                control.control_type() == ControlType::Button
                    && control.automation_id() == QT_MESSAGE_BOX_ACTION_AUTOMATION_ID
            })
            .cloned()
            .collect::<Vec<_>>();
        let save = match action_button(&buttons, SaveModalAction::Save) {
            Ok(button) => button,
            Err(kind) => return Err(SaveModalParseErr::new(caught, kind)),
        };
        let discard = match action_button(&buttons, SaveModalAction::Discard) {
            Ok(button) => button,
            Err(kind) => return Err(SaveModalParseErr::new(caught, kind)),
        };
        let cancel = match action_button(&buttons, SaveModalAction::Cancel) {
            Ok(button) => button,
            Err(kind) => return Err(SaveModalParseErr::new(caught, kind)),
        };
        if buttons.len() != SaveModalAction::ALL.len() {
            return Err(SaveModalParseErr::new(
                caught,
                SaveModalParseErrKind::UnexpectedActions {
                    names: buttons
                        .iter()
                        .map(|button| button.name().to_owned())
                        .collect(),
                },
            ));
        }

        Ok(Self {
            caught,
            save,
            discard,
            cancel,
        })
    }
}

fn action_button(
    buttons: &[ControlSnapshot],
    action: SaveModalAction,
) -> Result<ControlSnapshot, SaveModalParseErrKind> {
    let matching = buttons
        .iter()
        .filter(|button| button.name() == action.accessible_name())
        .collect::<Vec<_>>();
    match matching.as_slice() {
        [button] => Ok((*button).clone()),
        matching => Err(SaveModalParseErrKind::ActionShape {
            action,
            count: matching.len(),
        }),
    }
}

#[derive(Debug, Clone, PartialEq, Eq, Error)]
pub enum ResourceFileDialogParseErrKind {
    #[error(
        "dialog identity is AutomationId '{automation_id}', class '{class_name}', framework '{framework_id}'"
    )]
    WrongDialogIdentity {
        automation_id: String,
        class_name: String,
        framework_id: String,
    },

    #[error("dialog control '{automation_id}' has {count} matching elements")]
    ControlShape {
        automation_id: &'static str,
        count: usize,
    },
}

#[derive(Debug, Error)]
#[error("the caught modal is not a Workbench resource file dialog: {kind}")]
pub struct ResourceFileDialogParseErr {
    kind: ResourceFileDialogParseErrKind,
    modal: CaughtModal,
}

impl ResourceFileDialogParseErr {
    #[must_use]
    pub const fn kind(&self) -> &ResourceFileDialogParseErrKind {
        &self.kind
    }

    #[must_use]
    pub const fn modal(&self) -> &CaughtModal {
        &self.modal
    }

    #[must_use]
    pub fn into_modal(self) -> CaughtModal {
        self.modal
    }

    const fn new(modal: CaughtModal, kind: ResourceFileDialogParseErrKind) -> Self {
        Self { kind, modal }
    }
}

/// A causally attributed Workbench resource picker.
///
/// The picker is identified by its persistent Qt `AutomationId` and the three
/// controls required for a deterministic save: filename, accept, and cancel.
/// Folder policy and filename-extension policy remain editor pipeline
/// concerns.
#[derive(Debug)]
#[must_use]
pub struct ResourceFileDialog {
    pub(super) caught: CaughtModal,
    pub(super) file_name: ControlSnapshot,
    pub(super) accept: ControlSnapshot,
    pub(super) cancel: ControlSnapshot,
}

impl ResourceFileDialog {
    #[must_use]
    pub const fn event(&self) -> &ModalEvent {
        self.caught.event()
    }
}

impl TryFrom<CaughtModal> for ResourceFileDialog {
    type Error = ResourceFileDialogParseErr;

    fn try_from(caught: CaughtModal) -> Result<Self, Self::Error> {
        let window = caught.event().window();
        if window.automation_id() != RESOURCE_FILE_DIALOG_AUTOMATION_ID
            || window.framework_id() != QT_FRAMEWORK
        {
            let kind = ResourceFileDialogParseErrKind::WrongDialogIdentity {
                automation_id: window.automation_id().to_owned(),
                class_name: window.class_name().to_owned(),
                framework_id: window.framework_id().to_owned(),
            };
            return Err(ResourceFileDialogParseErr::new(caught, kind));
        }

        let file_name = match exact_control(
            caught.event(),
            ControlType::Edit,
            RESOURCE_FILE_NAME_AUTOMATION_ID,
        ) {
            Ok(control) => control,
            Err(kind) => return Err(ResourceFileDialogParseErr::new(caught, kind)),
        };
        let accept = match exact_control(
            caught.event(),
            ControlType::Button,
            RESOURCE_FILE_ACCEPT_AUTOMATION_ID,
        ) {
            Ok(control) => control,
            Err(kind) => return Err(ResourceFileDialogParseErr::new(caught, kind)),
        };
        let cancel = match exact_control(
            caught.event(),
            ControlType::Button,
            RESOURCE_FILE_CANCEL_AUTOMATION_ID,
        ) {
            Ok(control) => control,
            Err(kind) => return Err(ResourceFileDialogParseErr::new(caught, kind)),
        };

        Ok(Self {
            caught,
            file_name,
            accept,
            cancel,
        })
    }
}

fn exact_control(
    modal: &ModalEvent,
    control_type: ControlType,
    automation_id: &'static str,
) -> Result<ControlSnapshot, ResourceFileDialogParseErrKind> {
    let matching = modal
        .controls()
        .iter()
        .filter(|control| {
            control.control_type() == control_type && control.automation_id() == automation_id
        })
        .collect::<Vec<_>>();
    match matching.as_slice() {
        [control] => Ok((*control).clone()),
        matching => Err(ResourceFileDialogParseErrKind::ControlShape {
            automation_id,
            count: matching.len(),
        }),
    }
}

/// The World Editor's save-set dialog, recognized far enough to cancel it.
#[derive(Debug)]
#[must_use]
pub struct SaveSetDialog {
    pub(super) caught: CaughtModal,
    pub(super) cancel: ControlSnapshot,
}

impl SaveSetDialog {
    /// The name and `$project:path` of each file or folder the dialog lists,
    /// when all are selected and the dialog's own count agrees.
    pub(crate) fn rows(&self) -> Option<Vec<(&str, &str)>> {
        let controls = self.caught.event().controls();
        // A row is a checkbox cell, a name cell and a path cell.
        let cells: Vec<_> = controls
            .iter()
            .filter(|control| {
                control.control_type() == ControlType::TreeItem
                    && control.automation_id() == SAVE_SET_TREE_AUTOMATION_ID
            })
            .map(ControlSnapshot::name)
            .collect();
        let rows = cells
            .chunks(3)
            .map(|row| match row {
                &["", name, path] if !name.is_empty() && path.starts_with('$') => {
                    Some((name, path))
                }
                _ => None,
            })
            .collect::<Option<Vec<_>>>()?;
        let count = format!("{0} file(s) selected, {0} file(s) total", rows.len());
        let mut counts = controls
            .iter()
            .filter(|control| control.automation_id() == SAVE_SET_COUNT_AUTOMATION_ID);
        (counts.next()?.name() == count && counts.next().is_none()).then_some(rows)
    }
}

impl CaughtModal {
    pub(crate) fn into_save_set_dialog(self) -> Option<SaveSetDialog> {
        let window = self.event().window();
        let cancels = self
            .event()
            .controls()
            .iter()
            .filter(|control| {
                control.control_type() == ControlType::Button
                    && control.automation_id() == SAVE_SET_CANCEL_AUTOMATION_ID
                    && control.name() == "Cancel"
            })
            .collect::<Vec<_>>();
        match cancels.as_slice() {
            [cancel]
                if window.automation_id() == SAVE_SET_DIALOG_AUTOMATION_ID
                    && window.framework_id() == QT_FRAMEWORK =>
            {
                let cancel = (*cancel).clone();
                Some(SaveSetDialog {
                    caught: self,
                    cancel,
                })
            }
            _ => None,
        }
    }

    pub fn into_save_modal(self) -> Result<SaveModal, SaveModalParseErr> {
        SaveModal::try_from(self)
    }

    pub fn into_resource_file_dialog(
        self,
    ) -> Result<ResourceFileDialog, ResourceFileDialogParseErr> {
        ResourceFileDialog::try_from(self)
    }
}
