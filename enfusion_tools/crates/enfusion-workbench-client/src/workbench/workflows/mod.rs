//! Workbench operations composed from engine and UI Automation primitives.

mod auto_save;
mod mutation;
mod particle_open;
mod particle_save;
mod prompt;
mod resource_file;
mod resource_rebuild;
mod resource_register;
mod save_all;
mod settle;
mod world_bundle;
mod world_save_status;

pub(super) use auto_save::AutoSave;
pub(crate) use mutation::WorkbenchMutation;
pub use mutation::WorkbenchMutationErr;
pub use particle_open::{ParticleOpenErr, ParticleOpened};
pub use particle_save::{
    DestinationErr, ParticleSaveAsErr, ParticleSaveAsOutcome, ParticleSaveFiles,
    ParticleSavePicker, ParticleSaveStatus,
};
pub(crate) use particle_save::{check_no_pending_mutation, check_no_pending_save};
pub use prompt::{PromptCancelErr, new_prompt_notes};
pub(crate) use prompt::{cancel_new_prompts, cancel_open_prompts};
pub use resource_rebuild::ResourceRebuilt;
pub use resource_register::{
    RegisterResourceErr, ResourceRegistered, ResourceSourceErr, UnregisteredSource,
};
pub use save_all::{
    PreparedSession, SaveAllErr, SaveAllOutcome, SaveAllRun, SavedEditorDocument, SessionWorld,
    VerifiedSave, WorldSavedAs, observe_settled_editors,
};
pub use settle::SettledSave;
pub use world_bundle::{WorldBundleErr, WorldSaveFiles};
pub use world_save_status::{WorldSaveStatus, WorldSaveStatusErr};

pub fn is_workbench_prompt(window: &crate::WindowSnapshot) -> bool {
    matches!(
        window.automation_id(),
        "Arma4WorkbenchApp.FileDlg"
            | "Arma4WorkbenchApp.QMessageBox"
            | "Arma4WorkbenchApp.SaveChangesDialog"
            | "Arma4WorkbenchApp.ScriptDialog"
    ) || matches!(window.class_name(), "QMessageBox" | "#32770")
}

pub fn is_workbench_notification(window: &crate::WindowSnapshot) -> bool {
    window.automation_id() == "Arma4WorkbenchApp.NotificationPopup"
        && window.class_name() == "NotificationPopup"
        && window.framework_id() == "Qt"
        && window.owner().is_none()
        && window.enabled()
}
