//! The callability half of a retained Workbench launch.
//!
//! `enfusion-logistics` owns spawning, log-side startup, and the retained
//! child. This module proves the configured endpoints, native running/script
//! status, requested project, and optional helper generation before minting
//! the callable [`Workbench`].

mod client;
mod connect;
mod crash;
mod dispatch;
mod handle;
mod inspection;
mod operation;
mod play;
mod quit;
mod script_reload;
mod uia;
mod workflows;

use super::*;

pub use client::{
    CallErr, IntBool, NetApiStatus, PresentValue, ProtocolErr, TransportErr, WbClient, WirePhase,
};
pub use connect::{
    ConnectConfigErr, ConnectErr, Readiness, ReadinessErr, ReadinessTier, ReadinessTiming,
    ReadinessTimingErr, WorkbenchConnect, WorkbenchObservationErr,
};
pub use crash::{CrashWatch, WorkbenchCrash};
pub use dispatch::{
    EndpointIdentityErr, EndpointIdentityObservation, WorkbenchDispatchEvidence,
    observe_endpoint_identity, runs_as_created,
};
pub use handle::{MutationCommit, ProvenWorkbench, WorkbenchIdentity};
pub use inspection::{
    EditorDocument, EditorInventory, EditorInventoryIssue, EditorInventoryTarget, InspectErr,
    ParticleEditorStatus, ParticleObservationIssue, ResourceManagerContainer,
    ResourceManagerInventory, ResourceRead, WorkbenchEditorInventory, WorkbenchInspection,
    WorkbenchStatus, WorldWindow,
};
pub(crate) use inspection::{NamedWorld, ObservedEditorInventory, observe_workbench_editors};
pub use operation::{
    Change, ChangeErr, Evidence, Facts, NoPrompt, NotDone, Outcome, Planned, Read, Requires,
};
pub use play::{PlayOutcome, PlayStopped};
pub use quit::{
    DocumentInventoryState, EditorCloseOutcome, EditorCloseTarget, QuitDispatchRequest,
    QuitDispatchRequestErr, QuitDocument, QuitDocumentKind, QuitDocumentState,
    QuitProcessObservation, WorkbenchCloseErr, WorkbenchCloseOutcome, WorkbenchQuitDispatch,
    WorkbenchQuitErr, WorkbenchQuitEvidence, WorkbenchQuitOutcome,
};
pub use script_reload::{ScriptReloadErr, ScriptReloadOutcome};
pub use uia::{
    CaughtModal, ControlSnapshot, DocumentTabEndpoint, EditorEndpoint, EditorMenuAction,
    EditorMenuActionErr, EditorWatch, EditorWatchErr, EditorWindowErr, EventCursor, EventRecord,
    EventSequence, InvalidWindowHandleErr, ModalActionErr, ModalContext, ModalEvent, ModalEvidence,
    ObservationFailure, OpenDocuments, ResourceFileDialog, ResourceFileDialogActionErr,
    ResourceFileDialogParseErr, ResourceFileDialogParseErrKind, SaveModal, SaveModalAction,
    SaveModalParseErr, SaveModalParseErrKind, TabCloseErr, TabObservation, TabObservationErr,
    TabTarget, TabTargetErr, UiaEvent, UiaEventErr, UiaStartErr, WindowHandle,
    WindowObservationErr, WindowSnapshot, WorkbenchUia, elements_by_id, tab_items,
};
pub(crate) use uia::{
    QT_MESSAGE_BOX_AUTOMATION_ID, QT_MESSAGE_BOX_CLASS, RootRunErr, WindowProbeErr,
    observe_windows_on_worker, observe_windows_once, resolve_observed_root,
};
pub use workflows::{
    DestinationErr, ParticleOpenErr, ParticleOpened, ParticleSaveAsErr, ParticleSaveAsOutcome,
    ParticleSaveFiles, ParticleSavePicker, ParticleSaveStatus, PromptCancelErr,
    RegisterResourceErr, ResourceRebuilt, ResourceRegistered, ResourceSourceErr, SaveAllErr,
    SaveAllOutcome, SavedEditorDocument, SettledSave, UnregisteredSource, WorkbenchMutationErr,
    WorldBundleErr, WorldSaveFiles, WorldSaveStatus, WorldSaveStatusErr, WorldSavedAs,
};
