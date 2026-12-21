//! Editor menu actions and document-tab selection and close.

mod editor;
mod tabs;

pub use editor::{EditorEndpoint, EditorMenuAction, EditorMenuActionErr};
pub use tabs::{
    DocumentTabEndpoint, OpenDocuments, TabCloseErr, TabObservation, TabObservationErr, TabTarget,
    TabTargetErr, tab_items,
};
