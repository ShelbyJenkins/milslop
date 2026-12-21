//! Workbench UI Automation
//! =======================
//!
//! One worker owns the COM session, window observations and the event journal
//! for a Workbench process. [`crate::Workbench::uia`] starts and caches it.
//! Dialog primitives recognize and act on [`CaughtModal`] values outside the
//! worker. Editor menu and tab operations also run through the worker.

mod act;
mod observe;
mod service;

pub use crate::primitives::uia::modals::{
    ModalActionErr, ResourceFileDialog, ResourceFileDialogActionErr, ResourceFileDialogParseErr,
    ResourceFileDialogParseErrKind, SaveModal, SaveModalAction, SaveModalParseErr,
    SaveModalParseErrKind,
};

pub use service::{EditorWindowErr, UiaStartErr, WindowObservationErr, WorkbenchUia};
pub(crate) use service::{
    QT_MESSAGE_BOX_AUTOMATION_ID, QT_MESSAGE_BOX_CLASS, RootRunErr, WindowProbeErr,
    is_input_indicator, observe_windows as observe_windows_on_worker, observe_windows_once,
    resolve_observed_root,
};
// Reading editor controls without walking a whole editor.
pub use act::tab_items;
pub use service::elements_by_id;

// Observing: events, journal cursors, and modal watching.
pub use observe::{
    CaughtModal, ControlSnapshot, EditorWatch, EditorWatchErr, EventCursor, EventRecord,
    EventSequence, InvalidWindowHandleErr, ModalContext, ModalEvent, ModalEvidence,
    ObservationFailure, UiaEvent, UiaEventErr, WindowHandle, WindowSnapshot,
};

// Acting: menu actions, tab selection and close.
pub use act::{
    DocumentTabEndpoint, EditorEndpoint, EditorMenuAction, EditorMenuActionErr, OpenDocuments,
    TabCloseErr, TabObservation, TabObservationErr, TabTarget, TabTargetErr,
};
