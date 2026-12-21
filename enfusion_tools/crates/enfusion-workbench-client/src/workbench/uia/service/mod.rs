//! The COM worker, Workbench window observations and bounded event journal.

mod journal;
mod platform;
mod probe;
mod reconcile;
mod worker;

pub use journal::Journal;
pub use platform::{
    QT_MESSAGE_BOX_AUTOMATION_ID, QT_MESSAGE_BOX_CLASS, RootRunErr, WindowObservationErr,
    elements_by_id, elements_of_type, is_input_indicator, observe_windows, process_id,
    resolve_observed_root, visible_process_windows,
};
pub use probe::{WindowProbeErr, observe_windows_once};
pub use worker::{EditorWindowErr, UiaStartErr, WorkbenchUia};
