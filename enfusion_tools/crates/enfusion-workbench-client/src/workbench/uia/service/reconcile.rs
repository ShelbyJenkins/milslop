//! Compare Workbench windows with the known set and publish changes to the journal.

use std::{
    collections::{HashMap, HashSet},
    num::NonZeroU32,
    time::{Duration, Instant},
};

use uiautomation::UIAutomation;

use crate::workbench::uia::observe::{
    ModalEvent, ObservationFailure, UiaEvent, WindowHandle, WindowSnapshot,
};

use super::{journal::Journal, platform};

#[derive(Default)]
pub struct Windows {
    visible: HashSet<WindowHandle>,
    known: HashMap<WindowHandle, KnownWindow>,
    last_failure: Option<Instant>,
}

struct KnownWindow {
    snapshot: WindowSnapshot,
    modal: bool,
}

impl Windows {
    pub fn baseline(
        automation: &UIAutomation,
        pid: NonZeroU32,
        journal: &Journal,
    ) -> Result<Self, String> {
        let mut windows = Self::default();
        windows.capture(automation, pid, journal, true)?;
        if windows.last_failure.is_some() || windows.needs_refresh(pid) {
            windows.refresh(automation, pid, journal);
        }
        Ok(windows)
    }

    pub fn refresh(&mut self, automation: &UIAutomation, pid: NonZeroU32, journal: &Journal) {
        if let Err(message) = self.capture(automation, pid, journal, false) {
            self.last_failure = Some(Instant::now());
            publish(
                journal,
                UiaEvent::ObservationFailed(ObservationFailure::new(None, message)),
            );
        }
    }

    pub fn needs_refresh(&self, pid: NonZeroU32) -> bool {
        if self
            .last_failure
            .is_some_and(|at| at.elapsed() >= Duration::from_secs(1))
        {
            return true;
        }
        let Ok(windows) = platform::visible_process_windows(pid) else {
            return self.last_failure.is_none();
        };
        windows.len() != self.visible.len()
            || windows.iter().any(|window| !self.visible.contains(window))
    }

    fn capture(
        &mut self,
        automation: &UIAutomation,
        pid: NonZeroU32,
        journal: &Journal,
        initial: bool,
    ) -> Result<(), String> {
        let windows = platform::visible_process_windows(pid)
            .map_err(|error| format!("failed to enumerate Workbench windows: {error}"))?;
        // A visible window may have no UIA provider yet. Keep it in the native
        // set so one failed capture cannot trigger a full scan on every poll.
        self.visible.clear();
        self.visible.extend(&windows);
        for (_, closed) in self
            .known
            .extract_if(|window, _| !self.visible.contains(window))
        {
            publish(journal, UiaEvent::WindowClosed(closed.snapshot));
        }
        let mut failed = false;
        for window in windows {
            let observed = match platform::capture_window(automation, pid, window) {
                Ok(observed) => observed,
                Err(message) => {
                    failed = true;
                    publish(
                        journal,
                        UiaEvent::ObservationFailed(ObservationFailure::new(Some(window), message)),
                    );
                    continue;
                }
            };
            let previous = self.known.get(&window);
            let was_modal = previous.is_some_and(|known| known.modal);
            let modal = was_modal || observed.modal.is_some();
            if let Some(prompt) = observed.modal {
                if !was_modal {
                    publish_modal(journal, observed.snapshot.clone(), prompt);
                }
            } else if !initial && previous.is_none() {
                publish(journal, UiaEvent::WindowOpened(observed.snapshot.clone()));
            }
            self.known.insert(
                window,
                KnownWindow {
                    snapshot: observed.snapshot,
                    modal,
                },
            );
        }
        self.last_failure = failed.then(Instant::now);
        Ok(())
    }
}

fn publish_modal(journal: &Journal, window: WindowSnapshot, observed: platform::ObservedModal) {
    tracing::warn!(
        workbench.pid = window.process_id().get(),
        modal.handle = %window.handle(),
        modal.owner = ?window.owner(),
        modal.title = window.title(),
        modal.automation_id = window.automation_id(),
        modal.class_name = window.class_name(),
        modal.evidence = ?observed.evidence,
        modal.control_count = observed.controls.len(),
        "Workbench modal opened"
    );
    let watched = match journal.watched_editors() {
        Ok(watched) => watched,
        Err(error) => {
            publish(
                journal,
                UiaEvent::ObservationFailed(ObservationFailure::new(None, error.to_string())),
            );
            return;
        }
    };
    let related = platform::related_editors(&window, &watched);
    publish(
        journal,
        UiaEvent::ModalOpened(ModalEvent::new(
            window,
            observed.evidence,
            related,
            observed.controls,
        )),
    );
}

fn publish(journal: &Journal, event: UiaEvent) {
    if let Err(error) = journal.push(event) {
        journal.stop(error.to_string());
    }
}
