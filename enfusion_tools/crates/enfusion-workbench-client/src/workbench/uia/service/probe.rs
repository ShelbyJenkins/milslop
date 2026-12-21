//! enfusion-workbench-client - One-shot window observation
//! ========================================================

use std::{
    num::NonZeroU32,
    sync::atomic::{AtomicBool, Ordering},
    thread,
    time::Duration,
};

use tokio::{sync::oneshot, time};

use super::platform;
use crate::WindowSnapshot;

pub enum WindowProbeErr {
    Busy,
    TimedOut,
    Unavailable,
}

static PROBE_ACTIVE: AtomicBool = AtomicBool::new(false);

struct ActiveProbe;

impl Drop for ActiveProbe {
    fn drop(&mut self) {
        PROBE_ACTIVE.store(false, Ordering::Release);
    }
}

pub async fn observe_windows_once(
    pid: NonZeroU32,
    timeout: Duration,
) -> Result<Vec<WindowSnapshot>, WindowProbeErr> {
    PROBE_ACTIVE
        .compare_exchange(false, true, Ordering::Acquire, Ordering::Relaxed)
        .map_err(|_| WindowProbeErr::Busy)?;
    let active = ActiveProbe;
    let (reply, observation) = oneshot::channel();

    // COM calls can outlive the caller's deadline. The worker holds the slot
    // until it exits so another caller cannot accumulate blocked workers.
    drop(
        thread::Builder::new()
            .name("workbench-window-probe".into())
            .spawn(move || {
                let result = platform::Automation::new()
                    .ok()
                    .and_then(|uia| platform::observe_windows(&uia.client, pid).ok())
                    .ok_or(WindowProbeErr::Unavailable);
                drop(active);
                let _ = reply.send(result);
            })
            .map_err(|_| WindowProbeErr::Unavailable)?,
    );

    time::timeout(timeout, observation)
        .await
        .map_err(|_| WindowProbeErr::TimedOut)?
        .map_err(|_| WindowProbeErr::Unavailable)?
}
