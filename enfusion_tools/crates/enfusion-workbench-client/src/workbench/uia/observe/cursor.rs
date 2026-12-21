use std::{fmt, sync::Arc, time::Duration};

use thiserror::Error;
use tokio::sync::watch;

use crate::workbench::uia::service::Journal;

use super::event::{EventRecord, EventSequence};

#[derive(Debug, Clone, PartialEq, Eq, Error)]
pub enum UiaEventErr {
    #[error(
        "UI Automation event cursor fell behind: event {oldest_available:?} is the oldest retained event after cursor {after:?}"
    )]
    JournalLagged {
        after: EventSequence,
        oldest_available: EventSequence,
    },

    #[error("the UI Automation event service stopped: {reason}")]
    ServiceStopped { reason: Arc<str> },

    #[error("the UI Automation event journal is unavailable")]
    JournalUnavailable,
}

pub struct EventCursor {
    journal: Arc<Journal>,
    after: EventSequence,
    changes: watch::Receiver<EventSequence>,
}

impl fmt::Debug for EventCursor {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        formatter
            .debug_struct("EventCursor")
            .field("after", &self.after)
            .finish_non_exhaustive()
    }
}

impl EventCursor {
    pub(in crate::workbench::uia) fn new(journal: Arc<Journal>) -> Result<Self, UiaEventErr> {
        let (after, changes) = journal.cursor()?;
        Ok(Self {
            journal,
            after,
            changes,
        })
    }

    #[must_use]
    pub const fn position(&self) -> EventSequence {
        self.after
    }

    pub fn try_next(&mut self) -> Result<Option<EventRecord>, UiaEventErr> {
        let event = self.journal.next_after(self.after)?;
        if let Some(event) = &event {
            self.after = event.sequence();
        }
        Ok(event)
    }

    pub async fn next(&mut self, timeout: Duration) -> Result<Option<EventRecord>, UiaEventErr> {
        if let Some(event) = self.try_next()? {
            return Ok(Some(event));
        }

        let deadline = tokio::time::Instant::now() + timeout;
        loop {
            if tokio::time::timeout_at(deadline, self.changes.changed())
                .await
                .is_err()
            {
                return Ok(None);
            }
            if let Some(event) = self.try_next()? {
                return Ok(Some(event));
            }
        }
    }
}
