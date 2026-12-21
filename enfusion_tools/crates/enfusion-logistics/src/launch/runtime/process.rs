//! Types for processes and ports this crate may launch against.
//!
//! Descriptions only. Nothing here reads the process table, opens a handle,
//! or probes a socket — those are host reads and live in [`crate::launch::runtime::host`],
//! and a type that owns one is a resource rather than a description.
//! `ProcessIdentity` is deliberately absent for exactly that reason: its
//! whole substance is an owned OS handle.
//!
//! # A note on pids
//!
//! Every pid here is [`NonZeroU32`]. The host tables these describe report
//! `u32`, but zero is not a process, and the alternative is every consumer
//! re-deciding what a zero means. This is the one place these declarations
//! deviate from their shape in `enfusion-workbench-client`.
//!
//! A pid is an address, never an authority. It can be reused the moment its
//! process exits, so a pid alone is only safe to act on while something holds
//! a handle pinning it.

use std::num::{NonZeroU16, NonZeroU32};

/// The Workbench executable, as the process table names it.
pub const WORKBENCH_IMAGE: &str = "ArmaReforgerWorkbenchSteamDiag.exe";

/// The crash handler the engine spawns when a Workbench faults.
///
/// It inherits its parent's listening socket and keeps the port bound after
/// the parent is gone, which is the whole reason [`PortHolder`] has to
/// distinguish a dead owner from a live one.
pub const CRASH_REPORTER_IMAGE: &str = "CrashReporter.exe";

/// The diagnostic executable used by direct game sessions.
pub const GAME_CLIENT_IMAGE: &str = "ArmaReforgerSteamDiag.exe";

/// The retail launcher retains the profile and launch markers while the game runs.
pub const RETAIL_LAUNCHER: &str = "ArmaReforger_BE.exe";
pub const RETAIL_CLIENT: &str = "ArmaReforgerSteam.exe";

/// The Windows diagnostic dedicated server.
#[cfg(windows)]
pub const DEDICATED_SERVER_IMAGE: &str = "ArmaReforgerServerDiag.exe";

/// Steam discovery prefers the diagnostic build. Hosted releases use the retail server.
#[cfg(windows)]
pub const DEDICATED_SERVER_IMAGES: &[&str] = &[DEDICATED_SERVER_IMAGE, "ArmaReforgerServer.exe"];

/// The dedicated server executables qualified on this platform, as the
/// process table names them.
///
/// The Linux server ships a release and a diag build, and `LAUNCH_ARGS.md`
/// §9.5 qualifies both; hosting runs the release build.
#[cfg(not(windows))]
pub const DEDICATED_SERVER_IMAGES: &[&str] = &["ArmaReforgerServer", "ArmaReforgerServerDiag"];

/// Which game-side executable a process or path names.
///
/// Read off the image rather than asserted by whoever launched it. A launch
/// that decided its own kind some other way could disagree with what the
/// process table will later say about the very process it started, and then
/// a run recorded as one kind would enumerate as the other.
///
/// The Workbench is absent by construction: it is not a game-side process,
/// and the roles that share [`crate::launch::outcome::GameOutcome`] are
/// exactly the ones this enum covers.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub enum GameProcessKind {
    /// Diagnostic client, listen server or retail launcher.
    Client,
    /// One of [`DEDICATED_SERVER_IMAGES`].
    DedicatedServer,
}

/// One entry from the host process table.
#[derive(Clone, Debug, Eq, Hash, PartialEq)]
pub struct LiveProcess {
    pub pid: NonZeroU32,
    /// The pid recorded as this process's creator. The kernel does not
    /// revalidate it: the parent may have exited, and its pid may since have
    /// been reused by something unrelated.
    ///
    /// Still worth carrying, because it is the only thing connecting a crash
    /// reporter to the process that produced it — the reporter's own command
    /// line is just `--input @stdin`.
    ///
    /// `None` when the table recorded no creator: kernel-rooted processes
    /// report parent pid zero, and zero is not a process.
    pub parent_pid: Option<NonZeroU32>,
    /// File name only, as the process table reports it. Compared
    /// case-insensitively against the image constants in this module.
    pub image: String,
}

impl LiveProcess {
    #[must_use]
    pub fn is_workbench(&self) -> bool {
        self.image.eq_ignore_ascii_case(WORKBENCH_IMAGE)
    }

    #[must_use]
    pub fn is_crash_reporter(&self) -> bool {
        self.image.eq_ignore_ascii_case(CRASH_REPORTER_IMAGE)
    }

    #[must_use]
    pub fn is_game_client(&self) -> bool {
        self.image.eq_ignore_ascii_case(GAME_CLIENT_IMAGE) || self.is_retail_launcher()
    }

    #[must_use]
    pub fn is_retail_launcher(&self) -> bool {
        self.image.eq_ignore_ascii_case(RETAIL_LAUNCHER)
    }

    #[must_use]
    pub fn is_dedicated_server(&self) -> bool {
        DEDICATED_SERVER_IMAGES
            .iter()
            .any(|image| self.image.eq_ignore_ascii_case(image))
    }

    /// Which game-side kind this process is, read off its image.
    ///
    /// `None` for everything else — including the Workbench, which
    /// [`GameProcessKind`] excludes by construction.
    #[must_use]
    pub fn game_kind(&self) -> Option<GameProcessKind> {
        if self.is_game_client() {
            Some(GameProcessKind::Client)
        } else if self.is_dedicated_server() {
            Some(GameProcessKind::DedicatedServer)
        } else {
            None
        }
    }
}

/// One listening TCP socket on the host.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub struct TcpListenerEntry {
    /// The pid the kernel records as the socket's owner. After a crash this
    /// can name a process that no longer exists while a child that inherited
    /// the handle keeps the socket open.
    ///
    /// `None` when the row named no owner (pid zero); a port held by such a
    /// row classifies as [`PortHolder::Unattributed`].
    pub pid: Option<NonZeroU32>,
    pub port: NonZeroU16,
    /// Socket family: an IPv6 listener answers on `::1`, an IPv4 one on
    /// `127.0.0.1`.
    pub v6: bool,
    /// Bound to loopback or the wildcard address, so a loopback connect
    /// reaches it and a loopback bind collides with it. A bind probe is not a
    /// substitute for this flag: Windows lets a specific-address bind coexist
    /// with a wildcard one.
    pub loopback_reachable: bool,
}

/// Who holds a local listening port, and therefore what has to happen before
/// that port can be bound again.
///
/// A crashed process spawns [`CRASH_REPORTER_IMAGE`], which inherits the
/// listening socket and keeps the port bound after its parent is gone. The
/// listener table still names the dead parent as the socket's owner, so
/// "find the port owner and kill it" resolves to a pid that cannot be killed
/// because it no longer exists. Distinguishing that from a genuinely live
/// occupant is the difference between a one-command fix and an unexplained
/// blocked host — which is why this is an enum and not a `pid: Option<_>`.
#[derive(Clone, Debug, Eq, Hash, PartialEq)]
pub enum PortHolder {
    /// A live Workbench. Attach to it, or stop it deliberately.
    Workbench { pid: NonZeroU32 },
    /// A live crash reporter owns the socket outright.
    CrashReporter {
        pid: NonZeroU32,
        /// The reporter's recorded creator — the process that crashed and
        /// spawned it. `None` when the table names no creator, which for a
        /// spawned reporter should not happen but must stay representable.
        parent_pid: Option<NonZeroU32>,
    },
    /// The socket's registered owner is gone; a child that inherited the
    /// handle is keeping it open. `crash_reporters` names the pids to
    /// terminate, and is empty when the inheriting child could not be
    /// identified — then the holder has to be found by hand.
    DeadOwner {
        owner_pid: NonZeroU32,
        crash_reporters: Vec<NonZeroU32>,
    },
    /// A live process that is neither a Workbench nor a crash reporter.
    Other { pid: NonZeroU32, image: String },
    /// A listener row holds the port but names no owning process.
    ///
    /// Not the same as "the port is free", and must never be collapsed into
    /// it: a guard that refuses on "cannot say" is how a launch avoids
    /// binding on top of something it failed to see. (An unreadable table is
    /// not this either — [`crate::launch::runtime::host::diagnose_port`] fails loudly there
    /// rather than downgrading to a guess.)
    Unattributed,
}

impl PortHolder {
    /// The pids that must stop before the port is free, in the order a
    /// caller should try them. Empty when no actionable pid was identified.
    #[must_use]
    pub fn pids_to_stop(&self) -> Vec<NonZeroU32> {
        match self {
            Self::Workbench { pid } | Self::Other { pid, .. } | Self::CrashReporter { pid, .. } => {
                vec![*pid]
            }
            Self::DeadOwner {
                crash_reporters, ..
            } => crash_reporters.clone(),
            Self::Unattributed => Vec::new(),
        }
    }

    /// What a reader has to do about this holder. Stated separately from the
    /// classification because the remedy is what differs: a dead owner is the
    /// one case where the pid the operating system reports is not the pid
    /// that has to be stopped.
    #[must_use]
    pub fn remedy(&self) -> String {
        match self {
            Self::Workbench { pid } => {
                format!("a live Workbench (pid {pid}) is using this port; attach to it or stop it")
            }
            Self::CrashReporter { pid, parent_pid } => parent_pid.map_or_else(
                || format!("CrashReporter.exe (pid {pid}) is holding this port; end pid {pid}"),
                |parent| {
                    format!(
                        "CrashReporter.exe (pid {pid}) from crashed process {parent} is holding \
                         this port; end pid {pid}"
                    )
                },
            ),
            Self::DeadOwner {
                owner_pid,
                crash_reporters,
            } if crash_reporters.is_empty() => format!(
                "the port's registered owner (pid {owner_pid}) no longer exists, so a child \
                 process inherited its socket; no CrashReporter.exe was found for it, so the \
                 holder must be identified by hand"
            ),
            Self::DeadOwner {
                owner_pid,
                crash_reporters,
            } => format!(
                "the port's registered owner (pid {owner_pid}) is gone, but CrashReporter.exe \
                 ({}) inherited its socket; end {} to free the port",
                crash_reporters
                    .iter()
                    .map(|pid| format!("pid {pid}"))
                    .collect::<Vec<_>>()
                    .join(", "),
                if crash_reporters.len() == 1 {
                    "that process"
                } else {
                    "those processes"
                }
            ),
            Self::Other { pid, image } => format!(
                "{image} (pid {pid}) is listening on this port; stop it deliberately or pick \
                 another port"
            ),
            Self::Unattributed => {
                "a listener holds this port but names no owning process; identify the holder by \
                 hand before binding here"
                    .to_string()
            }
        }
    }
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    reason = "process-description tests construct fixed nonzero pid fixtures"
)]
mod tests {
    use super::*;

    fn pid(value: u32) -> NonZeroU32 {
        NonZeroU32::new(value).expect("test pids are nonzero")
    }

    #[test]
    fn image_classification_is_case_insensitive_and_keeps_workbench_out_of_game_kinds() {
        let mut cases = vec![
            (
                "ARMAREFORGERWORKBENCHSTEAMDIAG.EXE".to_string(),
                true,
                false,
                None,
            ),
            ("crashreporter.EXE".to_string(), false, true, None),
            (
                "ArmaReforgerSteamDiag.exe".to_string(),
                false,
                false,
                Some(GameProcessKind::Client),
            ),
            ("notepad.exe".to_string(), false, false, None),
        ];
        for image in DEDICATED_SERVER_IMAGES {
            cases.push((
                image.to_ascii_lowercase(),
                false,
                false,
                Some(GameProcessKind::DedicatedServer),
            ));
        }
        for (image, workbench, reporter, game_kind) in cases {
            let process = LiveProcess {
                pid: pid(10),
                parent_pid: None,
                image: image.clone(),
            };
            assert_eq!(process.is_workbench(), workbench, "{image}");
            assert_eq!(process.is_crash_reporter(), reporter, "{image}");
            assert_eq!(process.game_kind(), game_kind, "{image}");
        }
    }

    #[test]
    fn port_holder_remedies_name_only_the_pids_that_can_actually_free_the_port() {
        let workbench = PortHolder::Workbench { pid: pid(11) };
        assert_eq!(workbench.pids_to_stop(), [pid(11)]);
        assert!(workbench.remedy().contains("pid 11"));

        let reporter = PortHolder::CrashReporter {
            pid: pid(12),
            parent_pid: Some(pid(99)),
        };
        assert_eq!(reporter.pids_to_stop(), [pid(12)]);
        let remedy = reporter.remedy();
        assert!(remedy.contains("pid 12") && remedy.contains("99"));

        let other = PortHolder::Other {
            pid: pid(17),
            image: "helper.exe".to_string(),
        };
        assert_eq!(other.pids_to_stop(), [pid(17)]);
        let remedy = other.remedy();
        assert!(remedy.contains("helper.exe") && remedy.contains("pid 17"));

        let inherited = PortHolder::DeadOwner {
            owner_pid: pid(13),
            crash_reporters: vec![pid(14), pid(15)],
        };
        assert_eq!(inherited.pids_to_stop(), [pid(14), pid(15)]);
        let remedy = inherited.remedy();
        assert!(
            remedy.contains("pid 13")
                && remedy.contains("pid 14")
                && remedy.contains("pid 15")
                && remedy.contains("those processes")
        );

        let unidentified = PortHolder::DeadOwner {
            owner_pid: pid(16),
            crash_reporters: Vec::new(),
        };
        assert_eq!(unidentified.pids_to_stop(), []);
        assert!(unidentified.remedy().contains("identified by hand"));

        let unattributed = PortHolder::Unattributed;
        assert_eq!(unattributed.pids_to_stop(), []);
        assert!(unattributed.remedy().contains("names no owning process"));
    }
}
