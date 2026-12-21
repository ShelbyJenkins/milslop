use std::{sync::Arc, time::Duration};

use thiserror::Error;

use crate::workbench::uia::service::{EditorWindowErr, WorkbenchUia};

use super::{
    cursor::{EventCursor, UiaEventErr},
    event::{EventRecord, EventSequence, ModalEvent, UiaEvent, WindowHandle},
};

#[derive(Debug, Clone, PartialEq, Eq, Error)]
pub enum EditorWatchErr {
    #[error(transparent)]
    Editor(#[from] EditorWindowErr),

    #[error("the UI Automation event journal is unavailable")]
    JournalUnavailable,

    #[error("editor window {window} exceeded the watcher registration limit")]
    RegistrationOverflow { window: WindowHandle },

    #[error("the UI Automation event service stopped: {reason}")]
    ServiceStopped { reason: Arc<str> },
}

/// One registered editor window, held as a logical attribution target over
/// the shared event journal for as long as modals may need to be blamed on
/// it.
#[derive(Debug)]
pub struct EditorWatch {
    uia: WorkbenchUia,
    window: WindowHandle,
}

impl EditorWatch {
    pub fn new(uia: &WorkbenchUia, window: WindowHandle) -> Result<Self, EditorWatchErr> {
        uia.validate_editor_window(window)?;
        uia.register_editor(window)?;
        Ok(Self {
            uia: uia.clone(),
            window,
        })
    }

    #[must_use]
    pub const fn window(&self) -> WindowHandle {
        self.window
    }

    /// Open a causal modal context immediately before dispatching an editor
    /// operation that may raise a dialog.
    pub fn context(&self) -> Result<ModalContext<'_>, UiaEventErr> {
        Ok(ModalContext {
            watch: self,
            events: self.uia.subscribe()?,
        })
    }
}

impl Drop for EditorWatch {
    fn drop(&mut self) {
        self.uia.unregister_editor(self.window);
    }
}

#[derive(Debug)]
pub struct ModalContext<'watch> {
    watch: &'watch EditorWatch,
    events: EventCursor,
}

impl ModalContext<'_> {
    /// Return a newly recorded modal only when it is attributable to this
    /// context's sole editor window.
    pub fn try_modal(&mut self) -> Result<Option<CaughtModal>, UiaEventErr> {
        let window = self.watch.window;
        self.try_find_modal(|modal| solely_related_to(modal, window))
    }

    /// Return the next modal recorded after this context started, regardless of owner.
    pub(crate) fn try_any_modal(&mut self) -> Result<Option<CaughtModal>, UiaEventErr> {
        self.try_find_modal(|_| true)
    }

    fn try_find_modal(
        &mut self,
        matches: impl Fn(&ModalEvent) -> bool,
    ) -> Result<Option<CaughtModal>, UiaEventErr> {
        while let Some(record) = self.events.try_next()? {
            let sequence = record.sequence();
            if let UiaEvent::ModalOpened(modal) = record.into_event()
                && matches(&modal)
            {
                return Ok(Some(CaughtModal::new(
                    self.watch.uia.clone(),
                    sequence,
                    modal,
                )));
            }
        }
        Ok(None)
    }

    /// Wait up to `timeout` for a newly recorded modal attributable only to
    /// this context's editor. Unrelated events remain available to every
    /// other cursor and in the diagnostic journal.
    pub async fn wait_for_modal(
        &mut self,
        timeout: Duration,
    ) -> Result<Option<CaughtModal>, UiaEventErr> {
        let deadline = tokio::time::Instant::now() + timeout;
        loop {
            if let Some(modal) = self.try_modal()? {
                return Ok(Some(modal));
            }
            let now = tokio::time::Instant::now();
            if now >= deadline {
                return Ok(None);
            }
            let Some(record) = self.events.next(deadline - now).await? else {
                return Ok(None);
            };
            let sequence = record.sequence();
            if let UiaEvent::ModalOpened(modal) = record.into_event()
                && solely_related_to(&modal, self.watch.window)
            {
                return Ok(Some(CaughtModal::new(
                    self.watch.uia.clone(),
                    sequence,
                    modal,
                )));
            }
        }
    }
}

/// A modal event caught by a [`ModalContext`], holding the service handle
/// its resolution must run through.
///
/// Recognition into an actionable modal lives with each modal type:
/// [`Self::into_save_modal`] and [`Self::into_resource_file_dialog`]. The
/// actions that dismiss a recognized modal live in the UI Automation
/// primitives.
#[derive(Debug)]
pub struct CaughtModal {
    uia: WorkbenchUia,
    sequence: EventSequence,
    modal: ModalEvent,
}

impl CaughtModal {
    #[must_use]
    pub const fn sequence(&self) -> EventSequence {
        self.sequence
    }

    #[must_use]
    pub const fn event(&self) -> &ModalEvent {
        &self.modal
    }

    #[must_use]
    pub fn into_event(self) -> ModalEvent {
        self.modal
    }

    /// A journal record of an opened modal. The journal also records the
    /// modals that were open when the service started.
    pub(crate) fn from_record(uia: &WorkbenchUia, record: EventRecord) -> Option<Self> {
        let sequence = record.sequence();
        if let UiaEvent::ModalOpened(modal) = record.into_event() {
            Some(Self::new(uia.clone(), sequence, modal))
        } else {
            None
        }
    }

    fn new(uia: WorkbenchUia, sequence: EventSequence, modal: ModalEvent) -> Self {
        Self {
            uia,
            sequence,
            modal,
        }
    }

    pub(crate) const fn uia(&self) -> &WorkbenchUia {
        &self.uia
    }
}

fn solely_related_to(modal: &ModalEvent, editor: WindowHandle) -> bool {
    modal.related_editors() == [editor]
}
