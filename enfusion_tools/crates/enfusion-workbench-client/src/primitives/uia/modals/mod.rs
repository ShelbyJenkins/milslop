//! Workbench dialog recognition and action primitives.

mod actions;
mod directory;
mod recognition;

pub use actions::{ModalActionErr, PromptAnswer, ResourceFileDialogActionErr};
pub use recognition::{
    ResourceFileDialog, ResourceFileDialogParseErr, ResourceFileDialogParseErrKind, SaveModal,
    SaveModalAction, SaveModalParseErr, SaveModalParseErrKind,
};
