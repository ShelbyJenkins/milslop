//! Automate Arma Reforger Workbench on Windows
//! ===========================================
//!
//! To inspect an open Workbench, use [`WbClient::inspect_project`] on a Tokio
//! runtime with I/O and timers enabled. The client checks that the process
//! owns the NET API port and has loaded the selected project.
//!
//! ```no_run
//! use std::{num::NonZeroU32, path::Path};
//! use enfusion_workbench_client::{InspectErr, WbClient, WorkbenchStatus};
//!
//! async fn status(
//!     pid: NonZeroU32,
//!     port: u16,
//!     id: &str,
//!     gproj: &Path,
//! ) -> Result<WorkbenchStatus, InspectErr> {
//!     let client = WbClient::new(None, Some(port), None);
//!     let project = client.inspect_project(pid, id, gproj).await?;
//!     project.status().await
//! }
//! ```
//!
//! For a Workbench launched through `enfusion-logistics`, use
//! [`WorkbenchConnect::connect`] and keep the launch handle alive.
//!
//! The [reference documentation](https://github.com/ShelbyJenkins/milslop/tree/main/enfusion_tools/crates/enfusion-workbench-client/docs)
//! covers the NET API protocol, the helper's handlers and the state Workbench
//! keeps on disk.

mod api;
mod camera;
#[cfg(feature = "cli")]
pub mod cli;
mod operations;
mod primitives;
mod workbench;

use primitives::*;
use workbench::{IntBool, PresentValue};

pub use api::Workbench;
pub use camera::{
    CameraLookAt, CameraPlacement, CameraState, GridIntersection, ScreenshotOptions, WorldGrid,
};
pub use operations::{
    ActiveLayer, ArrayItem, ComponentEdited, EntityArrayEdited, EntityArrayItems,
    EntityClassEdited, EntityComponents, EntityCreated, EntityDeleted, EntityDuplicated,
    EntityEdited, EntityInfo, EntityList, EntityPage, EntityProperties, EntityProperty,
    EntityPropertyKey, EntityWorldTransform, FoundResource, LayerActivated, LayerInfo, LayerLock,
    LayerLockChanged, ListedEntity, ListedLayer, Property, PropertyEdited, PropertyOrigin,
    QueryScope, RadiusFilter, RadiusMatches, ResourcePage, ResourceSearch, SelectionChanged,
    TerrainBounds, TerrainGrid, TerrainHeight, TraceHit, TraceShape, TraceTarget, WorldLayers,
    WorldTrace,
};
pub use primitives::{
    ADDON_DIR_NAME, HELPER_ADDON_GUID, HelperInstallErr, WbQuit, WorldBindingResponse,
    install_helper,
    net_api_builtins::{RunningStatus, ScriptDiagnostic, ValidateScriptsResponse},
    resources::GetResourceInfoResponse,
};
#[cfg(feature = "test-fixtures")]
pub use workbench::{Change, Evidence, Facts, NoPrompt, Planned, Requires};
pub use workbench::{
    ChangeErr, DestinationErr, NotDone, Outcome, ParticleOpenErr, ParticleOpened,
    ParticleSaveAsErr, ParticleSaveAsOutcome, ParticleSaveFiles, ParticleSavePicker,
    ParticleSaveStatus, PromptCancelErr, RegisterResourceErr, ResourceRebuilt, ResourceRegistered,
    ResourceSourceErr, SaveAllErr, SaveAllOutcome, SavedEditorDocument, SettledSave,
    UnregisteredSource, WorkbenchMutationErr, WorldBundleErr, WorldSaveFiles, WorldSaveStatus,
    WorldSaveStatusErr, WorldSavedAs,
};
// `ControlSnapshot::control_type` exposes the vendor enum directly (by
// decision — a mirrored domain enum added nothing and lost diagnostic
// fidelity), so re-export it to keep the surface nameable from this crate.
pub use uiautomation::types::ControlType;
pub use workbench::{
    CallErr, CaughtModal, ConnectConfigErr, ConnectErr, ControlSnapshot, CrashWatch,
    DocumentInventoryState, DocumentTabEndpoint, EditorCloseOutcome, EditorCloseTarget,
    EditorDocument, EditorEndpoint, EditorInventory, EditorInventoryIssue, EditorInventoryTarget,
    EditorMenuAction, EditorMenuActionErr, EditorWatch, EditorWatchErr, EditorWindowErr,
    EndpointIdentityErr, EndpointIdentityObservation, EventCursor, EventRecord, EventSequence,
    InspectErr, InvalidWindowHandleErr, ModalActionErr, ModalContext, ModalEvent, ModalEvidence,
    MutationCommit, NetApiStatus, ObservationFailure, OpenDocuments, ParticleEditorStatus,
    ParticleObservationIssue, PlayOutcome, PlayStopped, ProtocolErr, QuitDispatchRequest,
    QuitDispatchRequestErr, QuitDocument, QuitDocumentKind, QuitDocumentState,
    QuitProcessObservation, Readiness, ReadinessErr, ReadinessTier, ReadinessTiming,
    ReadinessTimingErr, ResourceFileDialog, ResourceFileDialogActionErr,
    ResourceFileDialogParseErr, ResourceFileDialogParseErrKind, ResourceManagerContainer,
    ResourceManagerInventory, ResourceRead, SaveModal, SaveModalAction, SaveModalParseErr,
    SaveModalParseErrKind, ScriptReloadErr, ScriptReloadOutcome, TabCloseErr, TabObservation,
    TabObservationErr, TabTarget, TabTargetErr, TransportErr, UiaEvent, UiaEventErr, UiaStartErr,
    WbClient, WindowHandle, WindowObservationErr, WindowSnapshot, WirePhase, WorkbenchCloseErr,
    WorkbenchCloseOutcome, WorkbenchConnect, WorkbenchCrash, WorkbenchDispatchEvidence,
    WorkbenchEditorInventory, WorkbenchIdentity, WorkbenchInspection, WorkbenchObservationErr,
    WorkbenchQuitDispatch, WorkbenchQuitErr, WorkbenchQuitEvidence, WorkbenchQuitOutcome,
    WorkbenchStatus, WorkbenchUia, observe_endpoint_identity,
};
