use std::{
    fmt,
    num::{NonZeroIsize, NonZeroU32},
    sync::Arc,
    time::SystemTime,
};

use serde::{Deserialize, Serialize};
use thiserror::Error;
use uiautomation::types::ControlType;

#[derive(Debug, Clone, Copy, PartialEq, Eq, Error)]
#[error("a native window handle cannot be zero")]
pub struct InvalidWindowHandleErr;

#[derive(Clone, Copy, PartialEq, Eq, PartialOrd, Ord, Hash, Serialize, Deserialize)]
pub struct WindowHandle(NonZeroIsize);

impl WindowHandle {
    pub fn from_raw(raw: isize) -> Result<Self, InvalidWindowHandleErr> {
        NonZeroIsize::new(raw).map_or(Err(InvalidWindowHandleErr), |raw| Ok(Self(raw)))
    }

    #[must_use]
    pub const fn as_raw(self) -> isize {
        self.0.get()
    }
}

impl fmt::Debug for WindowHandle {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(formatter, "WindowHandle(0x{:X})", self.as_raw())
    }
}

impl fmt::Display for WindowHandle {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        write!(formatter, "0x{:X}", self.as_raw())
    }
}

#[derive(Debug, Clone, Copy, Default, PartialEq, Eq, PartialOrd, Ord, Hash)]
pub struct EventSequence(u64);

impl EventSequence {
    #[must_use]
    pub const fn get(self) -> u64 {
        self.0
    }

    pub(in crate::workbench::uia) const fn next(self) -> Option<Self> {
        match self.0.checked_add(1) {
            Some(next) => Some(Self(next)),
            None => None,
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ControlSnapshot {
    control_type: ControlType,
    name: String,
    automation_id: String,
    runtime_id: Arc<[i32]>,
    enabled: bool,
}

impl ControlSnapshot {
    /// The control's UI Automation control type, carried as the `uiautomation`
    /// enum unmirrored. It has no serde derives, so a serialized journal form
    /// would need to re-wrap it in a domain type.
    #[must_use]
    pub const fn control_type(&self) -> ControlType {
        self.control_type
    }

    #[must_use]
    pub fn name(&self) -> &str {
        &self.name
    }

    #[must_use]
    pub fn automation_id(&self) -> &str {
        &self.automation_id
    }

    #[must_use]
    pub fn runtime_id(&self) -> &[i32] {
        &self.runtime_id
    }

    #[must_use]
    pub const fn enabled(&self) -> bool {
        self.enabled
    }

    pub(in crate::workbench::uia) fn new(
        control_type: ControlType,
        name: String,
        automation_id: String,
        runtime_id: Vec<i32>,
        enabled: bool,
    ) -> Self {
        Self {
            control_type,
            name,
            automation_id,
            runtime_id: runtime_id.into(),
            enabled,
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct WindowSnapshot {
    process_id: NonZeroU32,
    handle: WindowHandle,
    owner_chain: Arc<[WindowHandle]>,
    title: String,
    automation_id: String,
    class_name: String,
    framework_id: String,
    enabled: bool,
    runtime_id: Arc<[i32]>,
}

impl WindowSnapshot {
    #[must_use]
    pub const fn process_id(&self) -> NonZeroU32 {
        self.process_id
    }

    #[must_use]
    pub const fn handle(&self) -> WindowHandle {
        self.handle
    }

    #[must_use]
    pub fn owner(&self) -> Option<WindowHandle> {
        self.owner_chain.first().copied()
    }

    #[must_use]
    pub fn owner_chain(&self) -> &[WindowHandle] {
        &self.owner_chain
    }

    #[must_use]
    pub fn title(&self) -> &str {
        &self.title
    }

    #[must_use]
    pub fn automation_id(&self) -> &str {
        &self.automation_id
    }

    #[must_use]
    pub fn class_name(&self) -> &str {
        &self.class_name
    }

    #[must_use]
    pub fn framework_id(&self) -> &str {
        &self.framework_id
    }

    #[must_use]
    pub const fn enabled(&self) -> bool {
        self.enabled
    }

    #[must_use]
    pub fn runtime_id(&self) -> &[i32] {
        &self.runtime_id
    }

    #[expect(
        clippy::too_many_arguments,
        reason = "this private trust-boundary constructor captures the complete stable identity of one native window"
    )]
    pub(in crate::workbench::uia) fn new(
        process_id: NonZeroU32,
        handle: WindowHandle,
        owner_chain: Vec<WindowHandle>,
        title: String,
        automation_id: String,
        class_name: String,
        framework_id: String,
        enabled: bool,
        runtime_id: Vec<i32>,
    ) -> Self {
        Self {
            process_id,
            handle,
            owner_chain: owner_chain.into(),
            title,
            automation_id,
            class_name,
            framework_id,
            enabled,
            runtime_id: runtime_id.into(),
        }
    }
}

#[derive(Debug, Clone, Copy, PartialEq, Eq)]
pub enum ModalEvidence {
    StableQtMessageBoxIdentity,
    UiaWindowPattern,
    DisabledOwner(WindowHandle),
    UiaWindowPatternAndDisabledOwner(WindowHandle),
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ModalEvent {
    window: WindowSnapshot,
    evidence: ModalEvidence,
    related_editors: Arc<[WindowHandle]>,
    controls: Arc<[ControlSnapshot]>,
}

impl ModalEvent {
    #[must_use]
    pub const fn window(&self) -> &WindowSnapshot {
        &self.window
    }

    #[must_use]
    pub const fn evidence(&self) -> ModalEvidence {
        self.evidence
    }

    #[must_use]
    pub fn related_editors(&self) -> &[WindowHandle] {
        &self.related_editors
    }

    #[must_use]
    pub fn controls(&self) -> &[ControlSnapshot] {
        &self.controls
    }

    pub(in crate::workbench::uia) fn new(
        window: WindowSnapshot,
        evidence: ModalEvidence,
        related_editors: Vec<WindowHandle>,
        controls: Vec<ControlSnapshot>,
    ) -> Self {
        Self {
            window,
            evidence,
            related_editors: related_editors.into(),
            controls: controls.into(),
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct ObservationFailure {
    window: Option<WindowHandle>,
    message: Arc<str>,
}

impl ObservationFailure {
    #[must_use]
    pub const fn window(&self) -> Option<WindowHandle> {
        self.window
    }

    #[must_use]
    pub fn message(&self) -> &str {
        &self.message
    }

    pub(in crate::workbench::uia) fn new(
        window: Option<WindowHandle>,
        message: impl Into<Arc<str>>,
    ) -> Self {
        Self {
            window,
            message: message.into(),
        }
    }
}

#[derive(Debug, Clone, PartialEq, Eq)]
#[non_exhaustive]
pub enum UiaEvent {
    WindowOpened(WindowSnapshot),
    ModalOpened(ModalEvent),
    WindowClosed(WindowSnapshot),
    ObservationFailed(ObservationFailure),
}

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct EventRecord {
    sequence: EventSequence,
    observed_at: SystemTime,
    event: UiaEvent,
}

impl EventRecord {
    #[must_use]
    pub const fn sequence(&self) -> EventSequence {
        self.sequence
    }

    #[must_use]
    pub const fn observed_at(&self) -> SystemTime {
        self.observed_at
    }

    #[must_use]
    pub const fn event(&self) -> &UiaEvent {
        &self.event
    }

    #[must_use]
    pub fn into_event(self) -> UiaEvent {
        self.event
    }

    pub(in crate::workbench::uia) fn new(sequence: EventSequence, event: UiaEvent) -> Self {
        Self {
            sequence,
            observed_at: SystemTime::now(),
            event,
        }
    }
}
