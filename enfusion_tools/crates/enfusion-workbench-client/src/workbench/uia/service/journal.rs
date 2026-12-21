use std::{
    collections::{HashMap, VecDeque},
    sync::{Arc, Mutex},
};

use tokio::sync::watch;

use crate::workbench::uia::observe::{
    EditorWatchErr, EventRecord, EventSequence, UiaEvent, UiaEventErr, WindowHandle,
};

const JOURNAL_CAPACITY: usize = 1_024;

pub struct Journal {
    state: Mutex<JournalState>,
    changes: watch::Sender<EventSequence>,
}

struct JournalState {
    sequence: EventSequence,
    events: VecDeque<EventRecord>,
    watched_editors: HashMap<WindowHandle, usize>,
    stopped: Option<Arc<str>>,
}

impl Journal {
    pub fn new() -> Self {
        let (changes, _) = watch::channel(EventSequence::default());
        Self {
            state: Mutex::new(JournalState {
                sequence: EventSequence::default(),
                events: VecDeque::new(),
                watched_editors: HashMap::new(),
                stopped: None,
            }),
            changes,
        }
    }

    pub fn push(&self, event: UiaEvent) -> Result<(), UiaEventErr> {
        let mut state = self
            .state
            .lock()
            .map_err(|_| UiaEventErr::JournalUnavailable)?;
        let Some(sequence) = state.sequence.next() else {
            let reason: Arc<str> = "UI Automation event sequence exhausted".into();
            state.stopped = Some(Arc::clone(&reason));
            return Err(UiaEventErr::ServiceStopped { reason });
        };
        state.sequence = sequence;
        state.events.push_back(EventRecord::new(sequence, event));
        if state.events.len() > JOURNAL_CAPACITY {
            state.events.pop_front();
        }
        drop(state);
        self.changes.send_replace(sequence);
        Ok(())
    }

    pub fn stop(&self, reason: impl Into<Arc<str>>) {
        let Ok(mut state) = self.state.lock() else {
            return;
        };
        state.stopped = Some(reason.into());
        let sequence = state.sequence;
        drop(state);
        self.changes.send_replace(sequence);
    }

    pub fn cursor(&self) -> Result<(EventSequence, watch::Receiver<EventSequence>), UiaEventErr> {
        let state = self
            .state
            .lock()
            .map_err(|_| UiaEventErr::JournalUnavailable)?;
        Ok((state.sequence, self.changes.subscribe()))
    }

    pub fn records(&self) -> Result<Vec<EventRecord>, UiaEventErr> {
        let state = self
            .state
            .lock()
            .map_err(|_| UiaEventErr::JournalUnavailable)?;
        Ok(state.events.iter().cloned().collect())
    }

    pub fn next_after(&self, after: EventSequence) -> Result<Option<EventRecord>, UiaEventErr> {
        let state = self
            .state
            .lock()
            .map_err(|_| UiaEventErr::JournalUnavailable)?;
        if let Some(oldest) = state.events.front().map(EventRecord::sequence)
            && after.next().is_some_and(|expected| expected < oldest)
        {
            return Err(UiaEventErr::JournalLagged {
                after,
                oldest_available: oldest,
            });
        }
        if let Some(event) = state
            .events
            .iter()
            .find(|event| event.sequence() > after)
            .cloned()
        {
            return Ok(Some(event));
        }
        if let Some(reason) = &state.stopped {
            return Err(UiaEventErr::ServiceStopped {
                reason: Arc::clone(reason),
            });
        }
        Ok(None)
    }

    pub fn register_editor(&self, window: WindowHandle) -> Result<(), EditorWatchErr> {
        let mut state = self
            .state
            .lock()
            .map_err(|_| EditorWatchErr::JournalUnavailable)?;
        if let Some(reason) = &state.stopped {
            return Err(EditorWatchErr::ServiceStopped {
                reason: Arc::clone(reason),
            });
        }
        let count = state.watched_editors.entry(window).or_insert(0);
        *count = count
            .checked_add(1)
            .ok_or(EditorWatchErr::RegistrationOverflow { window })?;
        Ok(())
    }

    pub fn unregister_editor(&self, window: WindowHandle) {
        let Ok(mut state) = self.state.lock() else {
            return;
        };
        if let Some(count) = state.watched_editors.get_mut(&window) {
            if *count > 1 {
                *count -= 1;
            } else {
                state.watched_editors.remove(&window);
            }
        }
    }

    pub fn watched_editors(&self) -> Result<Vec<WindowHandle>, UiaEventErr> {
        let state = self
            .state
            .lock()
            .map_err(|_| UiaEventErr::JournalUnavailable)?;
        Ok(state.watched_editors.keys().copied().collect())
    }
}
