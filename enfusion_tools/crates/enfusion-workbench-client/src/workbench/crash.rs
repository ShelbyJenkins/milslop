//! A crashed Workbench: the reporter it leaves on the NET API port and the
//! engine's account of the fault.

use std::{
    fs, io,
    num::{NonZeroU16, NonZeroU32},
    path::PathBuf,
    time::SystemTime,
};

use enfusion_logistics::{
    default_profile_dir,
    launch::{
        EffectiveProfile,
        runtime::{
            host::{
                diagnose_port, engine_processes, live_processes, process_creation_time,
                sweep_crash_reporters,
            },
            log::SessionLog,
            process::PortHolder,
        },
    },
};
use serde::Serialize;

/// What a crash of the selected Workbench left, after its reporters were closed.
#[derive(Debug, Serialize)]
pub struct WorkbenchCrash {
    /// `CrashReporter.exe` processes this call ended, which held the NET API port.
    pub reporters_closed: Vec<NonZeroU32>,
    /// Reporters that could not be ended, each with the reason.
    pub reporters_left: Vec<String>,
    /// The crashed session's `crash.log`, with the minidump beside it. Known
    /// only for a crash during the watched command.
    pub crash_log: Option<PathBuf>,
    /// The engine's account of the fault from `crash.log`, without native frames.
    pub fault: Vec<String>,
}

/// The Workbench one command selected, read before the command so that a
/// crash during it can be reported.
#[derive(Debug)]
pub struct CrashWatch {
    pid: NonZeroU32,
    port: NonZeroU16,
    began: SystemTime,
    /// Present when `pid` was a running Workbench.
    created: Option<u64>,
    logs: Option<SessionLogs>,
}

impl CrashWatch {
    const FAULT_LINES: usize = 12;

    #[must_use]
    pub fn begin(pid: NonZeroU32, port: NonZeroU16) -> Self {
        let workbench = engine_processes().ok().and_then(|processes| {
            processes
                .into_iter()
                .find(|entry| entry.process.pid == pid && entry.process.is_workbench())
        });
        let created = workbench.as_ref().and_then(|_| process_creation_time(pid));
        let logs = workbench.and_then(|entry| entry.evidence).and_then(|argv| {
            if let Some(directory) = argv.logs_dir() {
                return Some(SessionLogs::Directory(directory));
            }
            match argv.profile {
                EffectiveProfile::Explicit(profile) => Some(PathBuf::from(profile)),
                EffectiveProfile::EngineDefault => {
                    default_profile_dir("ArmaReforgerWorkbench").ok()
                }
                EffectiveProfile::Indeterminate => None,
            }
            .map(SessionLogs::Profile)
        });
        Self {
            pid,
            port,
            began: SystemTime::now(),
            created,
            logs,
        }
    }

    /// End the crash reporters the selected Workbench left and describe its
    /// crash. `None` when it left no reporter.
    pub fn finish(&self) -> io::Result<Option<WorkbenchCrash>> {
        // A reporter cannot be dated against a process that was already gone,
        // so the listener table has to name that process as the port's dead owner.
        if self.created.is_none()
            && !matches!(
                diagnose_port(self.port)?,
                Some(PortHolder::DeadOwner { owner_pid, .. }) if owner_pid == self.pid
            )
        {
            return Ok(None);
        }
        // A reporter older than the Workbench belongs to an earlier process
        // that had the same pid.
        let ours: Vec<NonZeroU32> = live_processes()?
            .into_iter()
            .filter(|process| process.parent_pid == Some(self.pid) && process.is_crash_reporter())
            .map(|process| process.pid)
            .filter(|reporter| {
                self.created.is_none_or(|created| {
                    process_creation_time(*reporter).is_some_and(|started| started >= created)
                })
            })
            .collect();
        if ours.is_empty() {
            return Ok(None);
        }
        let sweep = sweep_crash_reporters(self.pid, self.created)?;
        let crash_log = self.crash_log();
        let fault = crash_log
            .as_deref()
            .and_then(|log| fs::read(log).ok())
            .map(|log| Self::fault_lines(&String::from_utf8_lossy(&log)))
            .unwrap_or_default();
        Ok(Some(WorkbenchCrash {
            reporters_closed: sweep.swept.iter().map(|reporter| reporter.pid).collect(),
            reporters_left: sweep
                .survived
                .iter()
                .filter(|reporter| ours.contains(&reporter.pid))
                .map(|reporter| format!("{}: {}", reporter.pid, reporter.message))
                .collect(),
            crash_log,
            fault,
        }))
    }

    /// The `crash.log` written since this watch began.
    fn crash_log(&self) -> Option<PathBuf> {
        let candidates = match self.logs.as_ref()? {
            SessionLogs::Directory(directory) => vec![directory.join("crash.log")],
            SessionLogs::Profile(profile) => SessionLog::enumerate(profile)
                .ok()?
                .iter()
                .rev()
                .map(|session| session.session_dir().join("crash.log"))
                .collect(),
        };
        candidates.into_iter().find(|log| {
            fs::metadata(log)
                .and_then(|metadata| metadata.modified())
                .is_ok_and(|modified| modified >= self.began)
        })
    }

    /// The last fault of a `crash.log`, up to its native stack frames. The
    /// command line that follows them can carry credentials.
    fn fault_lines(log: &str) -> Vec<String> {
        let mut fault: Vec<&str> = log
            .lines()
            .rev()
            .map(str::trim)
            .take_while(|line| line.len() < 8 || line.bytes().any(|byte| byte != b'-'))
            .filter(|line| !line.is_empty())
            .collect();
        fault.reverse();
        fault
            .into_iter()
            // The fault's date.
            .skip(1)
            .take_while(|line| !line.starts_with(['[', '(']) && !line.starts_with("CLI params"))
            .filter(|line| !line.starts_with("Program:"))
            .take(Self::FAULT_LINES)
            .map(str::to_owned)
            .collect()
    }
}

#[derive(Debug)]
enum SessionLogs {
    /// `-logsDir`, which receives the log files directly.
    Directory(PathBuf),
    Profile(PathBuf),
}
