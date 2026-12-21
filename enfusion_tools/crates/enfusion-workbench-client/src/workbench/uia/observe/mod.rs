//! Window and event observations, journal cursors, and editor watches.

mod cursor;
mod event;
mod watch;

pub use cursor::{EventCursor, UiaEventErr};
pub use event::{
    ControlSnapshot, EventRecord, EventSequence, InvalidWindowHandleErr, ModalEvent, ModalEvidence,
    ObservationFailure, UiaEvent, WindowHandle, WindowSnapshot,
};
pub use watch::{CaughtModal, EditorWatch, EditorWatchErr, ModalContext};
