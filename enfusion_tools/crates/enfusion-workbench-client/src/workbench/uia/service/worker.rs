use std::{
    fmt, io,
    num::NonZeroU32,
    sync::{
        Arc,
        atomic::{AtomicBool, Ordering},
        mpsc::{self, Receiver, Sender},
    },
    thread,
    time::{Duration, Instant},
};

use thiserror::Error;
use tokio::sync::oneshot;
use uiautomation::{UIAutomation, UIElement};

use crate::{
    primitives::uia::editors::WorldEditor,
    workbench::uia::observe::{
        EditorWatchErr, EventCursor, EventRecord, UiaEventErr, WindowHandle, WindowSnapshot,
    },
};

use super::{
    journal::Journal,
    platform::{self, RootRunErr, WindowObservationErr},
    reconcile::Windows,
};

const EVENT_SETTLE: Duration = Duration::from_millis(40);
const STARTUP_TIMEOUT: Duration = Duration::from_secs(5);
static STARTUP_ACTIVE: AtomicBool = AtomicBool::new(false);

#[derive(Debug, Error)]
pub enum UiaStartErr {
    #[error("failed to spawn the Workbench UI Automation worker thread: {source}")]
    ThreadSpawn {
        #[source]
        source: io::Error,
    },

    #[error("failed to initialize the Workbench UI Automation worker: {message}")]
    Automation { message: String },

    #[error("the Workbench UI Automation worker thread ended during startup")]
    StartupInterrupted,

    #[error("another Workbench UI Automation worker is still starting")]
    StartupBusy,

    #[error("the Workbench UI Automation worker did not start within {timeout:?}")]
    StartupTimedOut { timeout: Duration },
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Error)]
pub enum EditorWindowErr {
    #[error("editor window {window} no longer identifies a live process")]
    WindowUnavailable { window: WindowHandle },

    #[error("editor window {window} belongs to process {actual}, not Workbench process {expected}")]
    WrongProcess {
        window: WindowHandle,
        expected: NonZeroU32,
        actual: NonZeroU32,
    },
}

/// The worker thread is gone, so the submitted operation never ran (or its
/// reply was lost). Callers translate this into their own `ServiceStopped`
/// variant.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Error)]
#[error("the UI Automation worker stopped before the operation completed")]
pub struct UiaStoppedErr;

/// The process-wide UI Automation surface for one Workbench process.
///
/// One worker thread owns the COM session, observes this process's windows
/// and retains a bounded event journal. Control actions run on that thread.
///
/// Handles share one service. Dropping the last handle requests shutdown.
/// An active COM call can finish after that handle drops.
#[derive(Clone)]
pub struct WorkbenchUia {
    inner: Arc<ServiceInner>,
}

impl fmt::Debug for WorkbenchUia {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        formatter
            .debug_struct("WorkbenchUia")
            .field("process_id", &self.process_id())
            .finish_non_exhaustive()
    }
}

impl WorkbenchUia {
    // Large worlds can keep the editor busy across startup and both document scans.
    pub(in crate::workbench) const INVENTORY_TIMEOUT: Duration = Duration::from_mins(2);

    pub(in crate::workbench) fn for_inventory(process_id: NonZeroU32) -> Result<Self, UiaStartErr> {
        Self::start_with_timeout(process_id, Self::INVENTORY_TIMEOUT)
    }

    /// Start observing windows belonging to `process_id`.
    pub(in crate::workbench) fn start(process_id: NonZeroU32) -> Result<Self, UiaStartErr> {
        Self::start_with_timeout(process_id, STARTUP_TIMEOUT)
    }

    pub(in crate::workbench) fn start_with_timeout(
        process_id: NonZeroU32,
        timeout: Duration,
    ) -> Result<Self, UiaStartErr> {
        let startup = StartupSlot::claim()?;
        let journal = Arc::new(Journal::new());
        let (commands, receiver) = mpsc::channel();
        let (ready, readiness) = mpsc::sync_channel(1);
        let worker_journal = Arc::clone(&journal);
        let refresh_pending = Arc::new(AtomicBool::new(false));
        let worker_refresh_pending = Arc::clone(&refresh_pending);
        thread::Builder::new()
            .name(format!("workbench-uia-{}", process_id.get()))
            .spawn(move || {
                let outcome = std::panic::catch_unwind(std::panic::AssertUnwindSafe(|| {
                    worker_main(
                        process_id,
                        &worker_journal,
                        &worker_refresh_pending,
                        &receiver,
                        &ready,
                        startup,
                    )
                }));
                match outcome {
                    Ok(Ok(())) => {}
                    Ok(Err(error)) => {
                        let _ = ready.send(Err(error));
                    }
                    Err(_) => worker_journal.stop("UI Automation event worker panicked"),
                }
            })
            .map_err(|source| UiaStartErr::ThreadSpawn { source })?;

        match readiness.recv_timeout(timeout) {
            Ok(Ok(())) => Ok(Self {
                inner: Arc::new(ServiceInner {
                    process_id,
                    journal,
                    commands,
                    refresh_pending,
                }),
            }),
            Ok(Err(message)) => Err(UiaStartErr::Automation { message }),
            Err(mpsc::RecvTimeoutError::Disconnected) => Err(UiaStartErr::StartupInterrupted),
            Err(mpsc::RecvTimeoutError::Timeout) => Err(UiaStartErr::StartupTimedOut { timeout }),
        }
    }

    #[must_use]
    pub fn process_id(&self) -> NonZeroU32 {
        self.inner.process_id
    }

    /// Subscribe to events published after this call.
    pub fn subscribe(&self) -> Result<EventCursor, UiaEventErr> {
        EventCursor::new(Arc::clone(&self.inner.journal))
    }

    /// A snapshot of events still retained in the bounded diagnostic journal.
    pub fn recorded_events(&self) -> Result<Vec<EventRecord>, UiaEventErr> {
        self.inner.journal.records()
    }

    /// Prove `window` is a live window of this service's Workbench process.
    pub(in crate::workbench::uia) fn validate_editor_window(
        &self,
        window: WindowHandle,
    ) -> Result<(), EditorWindowErr> {
        let Some(actual) = platform::process_id(window) else {
            return Err(EditorWindowErr::WindowUnavailable { window });
        };
        if actual != self.process_id() {
            return Err(EditorWindowErr::WrongProcess {
                window,
                expected: self.process_id(),
                actual,
            });
        }
        Ok(())
    }

    pub async fn observe_windows(&self) -> Result<Vec<WindowSnapshot>, WindowObservationErr> {
        let pid = self.process_id();
        self.run(move |automation| platform::observe_windows(automation, pid))
            .await
            .map_err(|_| WindowObservationErr::ServiceStopped)?
    }

    pub(crate) async fn visualizers_visible(&self) -> io::Result<bool> {
        let (reply, result) = oneshot::channel();
        self.inner
            .commands
            .send(WorkerMessage::Visualizers(reply))
            .map_err(|_| io::Error::other(UiaStoppedErr))?;
        result.await.map_err(io::Error::other)?
    }

    /// Queue a fresh window observation if one is not already queued.
    pub(crate) fn request_window_refresh(&self) -> Result<(), UiaStoppedErr> {
        if !self.inner.refresh_pending.swap(true, Ordering::AcqRel)
            && self.inner.commands.send(WorkerMessage::Refresh).is_err()
        {
            self.inner.refresh_pending.store(false, Ordering::Release);
            return Err(UiaStoppedErr);
        }
        Ok(())
    }

    /// Execute one operation on the worker thread that owns the COM
    /// automation session, serialized with every other operation and with
    /// event reconciliation.
    pub(crate) async fn run<T, F>(&self, operation: F) -> Result<T, UiaStoppedErr>
    where
        T: Send + 'static,
        F: FnOnce(&UIAutomation) -> T + Send + 'static,
    {
        self.run_with_reply(move |automation, _| operation(automation))
            .await
    }

    pub(in crate::workbench::uia) async fn run_with_reply<T, F>(
        &self,
        operation: F,
    ) -> Result<T, UiaStoppedErr>
    where
        T: Send + 'static,
        F: FnOnce(&UIAutomation, &oneshot::Sender<T>) -> T + Send + 'static,
    {
        let (reply, result) = oneshot::channel();
        self.inner
            .commands
            .send(WorkerMessage::Run(Box::new(move |automation| {
                if !reply.is_closed() {
                    let output = operation(automation, &reply);
                    let _ = reply.send(output);
                }
            })))
            .map_err(|_| UiaStoppedErr)?;
        result.await.map_err(|_| UiaStoppedErr)
    }

    /// Re-resolve the observed window on the COM thread before running the operation.
    pub(crate) async fn run_on_root<T, F>(
        &self,
        observed: WindowSnapshot,
        operation: F,
    ) -> Result<T, RootRunErr>
    where
        T: Send + 'static,
        F: FnOnce(&UIAutomation, &UIElement) -> T + Send + 'static,
    {
        let pid = self.process_id();
        self.run_with_reply(move |automation, reply| {
            let root = platform::resolve_observed_root(automation, pid, &observed)?;
            if reply.is_closed() {
                return Err(RootRunErr::ServiceStopped);
            }
            Ok(operation(automation, &root))
        })
        .await
        .map_err(|_| RootRunErr::ServiceStopped)?
    }

    /// Register one open editor window as a logical attribution target.
    pub(in crate::workbench::uia) fn register_editor(
        &self,
        window: WindowHandle,
    ) -> Result<(), EditorWatchErr> {
        self.inner.journal.register_editor(window)
    }

    pub(in crate::workbench::uia) fn unregister_editor(&self, window: WindowHandle) {
        self.inner.journal.unregister_editor(window);
    }
}

struct ServiceInner {
    process_id: NonZeroU32,
    journal: Arc<Journal>,
    commands: Sender<WorkerMessage>,
    refresh_pending: Arc<AtomicBool>,
}

struct StartupSlot;

impl StartupSlot {
    fn claim() -> Result<Self, UiaStartErr> {
        // A blocked COM call can outlive its caller. Keep the slot until
        // startup finishes so retries cannot accumulate blocked threads.
        STARTUP_ACTIVE
            .compare_exchange(false, true, Ordering::Acquire, Ordering::Relaxed)
            .map_err(|_| UiaStartErr::StartupBusy)?;
        Ok(Self)
    }
}

impl Drop for StartupSlot {
    fn drop(&mut self) {
        STARTUP_ACTIVE.store(false, Ordering::Release);
    }
}

impl Drop for ServiceInner {
    fn drop(&mut self) {
        self.journal
            .stop("UI Automation event service owner was dropped");
    }
}

type WorkerOperation = Box<dyn FnOnce(&UIAutomation) + Send>;

enum WorkerMessage {
    Refresh,
    Visualizers(oneshot::Sender<io::Result<bool>>),
    Run(WorkerOperation),
}

fn worker_main(
    pid: NonZeroU32,
    journal: &Journal,
    refresh_pending: &AtomicBool,
    receiver: &Receiver<WorkerMessage>,
    ready: &mpsc::SyncSender<Result<(), String>>,
    startup: StartupSlot,
) -> Result<(), String> {
    let automation = platform::Automation::new()?;
    let mut world = WorldEditor::default();
    let mut windows = Windows::baseline(&automation.client, pid, journal)?;
    drop(startup);
    if ready.send(Ok(())).is_err() {
        return Ok(());
    }

    // A desktop-wide UIA subscription can block on another process. Poll the
    // target's native handles even when commands keep the queue busy.
    let mut last_poll = Instant::now();
    loop {
        let wait = EVENT_SETTLE.saturating_sub(last_poll.elapsed());
        let requested = match receiver.recv_timeout(wait) {
            Ok(WorkerMessage::Visualizers(reply)) => {
                if !reply.is_closed() {
                    let _ = reply.send(world.visualizers(&automation.client, pid));
                }
                false
            }
            Ok(WorkerMessage::Run(operation)) => {
                operation(&automation.client);
                if last_poll.elapsed() < EVENT_SETTLE {
                    continue;
                }
                false
            }
            Ok(WorkerMessage::Refresh) => {
                refresh_pending.store(false, Ordering::Release);
                true
            }
            Err(mpsc::RecvTimeoutError::Disconnected) => break,
            Err(mpsc::RecvTimeoutError::Timeout) => false,
        };
        if requested || windows.needs_refresh(pid) {
            thread::sleep(EVENT_SETTLE);
            windows.refresh(&automation.client, pid, journal);
        }
        last_poll = Instant::now();
    }
    Ok(())
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    reason = "service tests fail fast while proving the worker round trip"
)]
mod tests {
    use super::*;

    /// The one driver for the generic worker executor: startup against a
    /// live process, an operation round trip on the COM-owning thread, and a
    /// readable journal.
    // UI Automation enumerates the ambient interactive desktop, which an
    // ordinary test run does not own.
    #[tokio::test]
    #[ignore = "requires an interactive Windows desktop"]
    async fn the_worker_runs_operations_against_the_live_automation() {
        let pid = NonZeroU32::new(std::process::id()).expect("the current process id is nonzero");
        let service =
            WorkbenchUia::start(pid).expect("the UIA service starts for the current process");
        assert_eq!(service.process_id(), pid);

        let root_available = service
            .run(|automation| automation.get_root_element().is_ok())
            .await
            .expect("a live worker accepts operations");
        assert!(
            root_available,
            "the worker's automation session reaches the desktop root"
        );

        service.subscribe().expect("a live journal accepts cursors");
        service
            .recorded_events()
            .expect("the diagnostic journal is readable");
    }
}
