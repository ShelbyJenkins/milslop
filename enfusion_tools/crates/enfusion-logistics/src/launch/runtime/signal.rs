//! enfusion-logistics - Unix stop signals
//! ======================================
//!
//! The two signal operations the standard library does not offer: asking a
//! held child to exit with SIGTERM, and recording the SIGTERM or SIGINT this
//! process receives, so a launcher in the foreground can stop its server
//! cleanly instead of dying before it.
//!
//! Both are declared directly against the C library the standard library
//! already links; no signal crate is involved.

use std::{
    ffi::c_int,
    io,
    num::NonZeroU32,
    sync::atomic::{AtomicI32, Ordering},
};

/// The first stop signal this process received, as its number; zero until
/// one arrives. A static because a signal handler receives no context.
static RECEIVED: AtomicI32 = AtomicI32::new(0);

/// A signal that asks a process to stop.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub enum StopSignal {
    /// SIGTERM: what `docker stop`, systemd, and `kill` send.
    Terminate,
    /// SIGINT: what Ctrl+C sends to a terminal's foreground job.
    Interrupt,
}

impl StopSignal {
    /// The conventional name, for reports.
    #[must_use]
    pub const fn name(self) -> &'static str {
        match self {
            Self::Terminate => "SIGTERM",
            Self::Interrupt => "SIGINT",
        }
    }

    /// Deliver this signal to `pid`.
    ///
    /// The caller must hold the un-reaped child handle for `pid`. An
    /// un-reaped child keeps its pid reserved even after it exits, so the
    /// signal cannot reach a process that reused the number.
    pub fn send(self, pid: NonZeroU32) -> io::Result<()> {
        let pid = c_int::try_from(pid.get()).map_err(|_| {
            io::Error::new(
                io::ErrorKind::InvalidInput,
                format!("pid {pid} does not fit the platform's pid type"),
            )
        })?;
        // SAFETY: kill(2) takes two integers and reads or writes no memory
        // of this process; the declaration matches its C signature.
        let result = unsafe { kill(pid, self.number()) };
        if result == 0 {
            Ok(())
        } else {
            Err(io::Error::last_os_error())
        }
    }

    // The numbers every Unix this crate builds for agrees on.
    const fn number(self) -> c_int {
        match self {
            Self::Terminate => 15,
            Self::Interrupt => 2,
        }
    }

    const fn from_number(number: c_int) -> Option<Self> {
        match number {
            15 => Some(Self::Terminate),
            2 => Some(Self::Interrupt),
            _ => None,
        }
    }
}

/// The stop signals this process receives from [`Self::install`] on.
///
/// Installing replaces the default action for SIGTERM and SIGINT, which
/// is to end the process at once: from then on the process keeps running
/// and the signal is only recorded, so whoever holds this value must poll
/// [`Self::received`] and stop on its own.
#[must_use = "a received stop signal is only recorded; something has to poll for it"]
pub struct StopRequests {
    _installed: (),
}

impl StopRequests {
    /// `SIG_ERR`, the C library's `(sighandler_t) -1`.
    const SIG_ERR: usize = usize::MAX;

    /// Catch SIGTERM and SIGINT for the rest of this process's life.
    ///
    /// A spawned child does not inherit the handler: `exec` resets caught
    /// signals to their default action.
    pub fn install() -> io::Result<Self> {
        for stop in [StopSignal::Terminate, StopSignal::Interrupt] {
            // SAFETY: `record` is async-signal-safe — it performs a single
            // atomic compare-exchange and nothing else — and the
            // declaration matches signal(2)'s C signature.
            let previous = unsafe { set_signal_handler(stop.number(), Self::record) };
            if previous == Self::SIG_ERR {
                return Err(io::Error::last_os_error());
            }
        }
        Ok(Self { _installed: () })
    }

    /// The first stop signal received since installation, if any.
    #[must_use]
    pub fn received(&self) -> Option<StopSignal> {
        StopSignal::from_number(RECEIVED.load(Ordering::SeqCst))
    }

    /// The handler. Only the first signal is kept: it is the cause, and a
    /// second one changes nothing about the stop already under way.
    extern "C" fn record(signal: c_int) {
        let _ = RECEIVED.compare_exchange(0, signal, Ordering::SeqCst, Ordering::SeqCst);
    }
}

unsafe extern "C" {
    fn kill(pid: c_int, signal: c_int) -> c_int;

    #[link_name = "signal"]
    fn set_signal_handler(signal: c_int, handler: extern "C" fn(c_int)) -> usize;
}
