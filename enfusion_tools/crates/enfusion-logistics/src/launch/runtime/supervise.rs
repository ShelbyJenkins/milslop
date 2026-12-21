//! enfusion-logistics - Launch supervision
//! =======================================
//!
//! The machinery every session shares: launch qualification, machine
//! preflight, launch-id attribution, process spawn and stop, and the
//! poll loop that reads a verdict back out of a run's log.

use std::{
    fs::File,
    io::{BufRead, BufReader, Read, Seek},
    num::NonZeroU32,
    path::{Path, PathBuf},
    process::{Child, Command, Stdio},
    time::{Duration, Instant},
};

use crate::{EngineRole, LaunchPlan};

use crate::launch::{
    error::{LaunchErr, PreflightErr, ReadinessErr, SpawnErr, StopErr},
    outcome::{ProcessState, StopOutcome},
    readiness::ReadinessTimeout,
    runtime::{
        host,
        log::{self, LogFinding, LogSignal},
        process::{DEDICATED_SERVER_IMAGES, GAME_CLIENT_IMAGE, WORKBENCH_IMAGE},
    },
};

use super::stop_policy::StopPolicy;

/// How often a watch re-reads the process and its log — and how often
/// the Workbench endpoint phase re-probes, for the same reason: the
/// evidence is external and there is nothing to block on.
pub const POLL_INTERVAL: Duration = Duration::from_millis(500);

/// How often a graceful stop re-checks for exit.
const STOP_POLL_INTERVAL: Duration = Duration::from_millis(250);

/// How long after a process exit the log is still polled before the run
/// is judged. A log line is flushed by the engine, not by the exit, so
/// the verdict can trail the process by a moment.
const EXIT_GRACE: Duration = Duration::from_secs(3);

/// How many session log directories, newest first, attribution reads
/// before concluding the run's log has not appeared yet.
const SESSION_LOG_CANDIDATES: usize = 6;

/// A verdict-settled run the caller chose to keep, with the only handle
/// to it.
///
/// Returned by the sessions' `run_held` in place of the retired
/// leave-it-running disposition, which dropped the handle and made the
/// pid unaddressable. Holding this value is what keeps the pid
/// meaningful; every stop below acts through the handle taken at spawn.
pub struct RunningRun {
    supervised: Supervised,
    launch_id: String,
}

impl RunningRun {
    pub(crate) fn new(supervised: Supervised, launch_id: &LaunchId) -> Self {
        Self {
            supervised,
            launch_id: launch_id.token().to_string(),
        }
    }

    #[must_use]
    pub const fn pid(&self) -> NonZeroU32 {
        self.supervised.pid
    }

    /// The [`host::process_creation_time`] identity read at spawn, for
    /// [`host::sweep_crash_reporters`] once the process has exited.
    #[must_use]
    pub const fn creation_time(&self) -> Option<u64> {
        self.supervised.created
    }

    /// The launch-id token this run's argv and log carry — what
    /// [`crate::launch::runtime::find_run`] re-attaches on after this handle is
    /// gone.
    #[must_use]
    pub fn launch_id(&self) -> &str {
        &self.launch_id
    }

    /// Whether the process is still running, from the held handle.
    ///
    /// # Errors
    ///
    /// [`StopErr::Inspect`] when the operating system does not yield a state
    /// through the retained child handle.
    pub fn state(&mut self) -> Result<ProcessState, StopErr> {
        self.supervised.state()
    }

    /// Close request, bounded grace, then termination — the same ending
    /// a settling session applies.
    ///
    /// # Errors
    ///
    /// When the child cannot be inspected, terminated, or reaped.
    pub fn stop(&mut self) -> Result<StopOutcome, StopErr> {
        self.supervised.stop(StopStyle::CloseThenKill {
            grace: StopPolicy::DEFAULT_GRACE,
        })
    }

    /// A close request and a bounded wait, never escalating: the one
    /// stop that can report [`StopOutcome::TimedOut`], after which the
    /// process is exactly as it was.
    ///
    /// # Errors
    ///
    /// [`StopErr::Inspect`] when the child state cannot be observed.
    pub fn stop_graceful(&mut self, grace: Duration) -> Result<StopOutcome, StopErr> {
        self.supervised.stop_graceful_only(grace)
    }

    /// Terminate outright.
    ///
    /// # Errors
    ///
    /// When the child cannot be terminated or reaped.
    pub fn stop_force(&mut self) -> Result<StopOutcome, StopErr> {
        self.supervised.stop(StopStyle::KillOnly)
    }
}

/// How a settle ends the child.
///
/// Per-role policy, not caller configuration. On Windows a close request
/// is only meaningful where a window can receive it, so the windowed roles
/// ask first and the windowless dedicated server — spawned with no window
/// by this crate's own flags — skips straight to termination. Off Windows
/// the close request is SIGTERM, which the Linux server honors by saving
/// and exiting (`LAUNCH_ARGS.md` §9.5).
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum StopStyle {
    /// Request a close (`WM_CLOSE` on Windows, SIGTERM elsewhere), wait up
    /// to `grace` for a self-exit, then terminate. The polite default for
    /// the client and the Workbench, and the Linux dedicated server's settle.
    CloseThenKill { grace: Duration },
    /// Terminate outright — the proven-clean ending (`LAUNCH_ARGS.md`
    /// §8.2, §9.1: no orphan, no crash reporter). Used for the windowless
    /// dedicated server and for every failure-path cleanup, where the run
    /// is already condemned and politeness buys nothing.
    KillOnly,
}

/// The unique token a launch writes into its own argv.
///
/// The engine echoes argv into its log and tolerates unknown tokens
/// (`LAUNCH_ARGS.md` §8.4, §9.2), so finding this token in a
/// `console.log` re-attaches the log to the process that was started —
/// surviving pid reuse and shared profiles where directory timestamps
/// cannot.
#[derive(Clone, Debug, Eq, Hash, PartialEq)]
pub struct LaunchId(String);

impl LaunchId {
    /// A fresh, unique launch id.
    #[must_use]
    pub fn generate() -> Self {
        Self(uuid::Uuid::new_v4().to_string())
    }

    /// Parse an externally supplied launch id into the canonical UUID form
    /// every generated launch uses.
    ///
    /// # Errors
    ///
    /// [`crate::ParamErr`] when `raw` is not a UUID.
    pub fn parse(raw: impl Into<String>) -> Result<Self, crate::ParamErr<String>> {
        let raw = raw.into();
        let parsed = uuid::Uuid::parse_str(&raw).map_err(|_| {
            crate::ParamErr::new("-ductLaunchId", raw.clone(), "expected a UUID launch token")
        })?;
        Ok(Self(parsed.to_string()))
    }

    /// The bare token, the thing scanned for in a log.
    #[must_use]
    pub fn token(&self) -> &str {
        &self.0
    }

    /// Rewrap a token that already labels a spawned run.
    pub(crate) fn from_token(token: &str) -> Self {
        Self(token.to_string())
    }

    /// The argv form. The echo normalizes `-flag=value` to
    /// `-flag value`, so readers accept either separator; scanning for
    /// [`Self::token`] alone sidesteps the difference.
    #[must_use]
    pub fn argument(&self) -> String {
        format!("-ductLaunchId={}", self.0)
    }

    /// Follow this launch's console after its command line appears in a recent session.
    pub fn startup_log(
        &self,
        profile: &Path,
    ) -> std::io::Result<Option<(PathBuf, BufReader<File>)>> {
        open_session_log(profile, self.token(), SESSION_LOG_CANDIDATES)
    }
}

/// The images per role with live launch, log-layout, and termination
/// evidence behind them on this platform.
const fn qualified_images(role: EngineRole) -> &'static [&'static str] {
    match role {
        EngineRole::Game => &[GAME_CLIENT_IMAGE],
        EngineRole::Dedicated => DEDICATED_SERVER_IMAGES,
        EngineRole::Workbench => &[WORKBENCH_IMAGE],
    }
}

/// Refuse a plan prepared for a different role than this launch runs.
pub fn ensure_plan_role(plan: &LaunchPlan, launch: EngineRole) -> Result<(), PreflightErr> {
    if plan.role() != launch {
        return Err(PreflightErr::RoleMismatch {
            plan: plan.role(),
            launch,
        });
    }
    Ok(())
}

/// Refuse an executable that is not the launch-qualified image for the
/// role. Resolution proves installed; this is the launch policy.
pub fn ensure_qualified(role: EngineRole, executable: &Path) -> Result<(), PreflightErr> {
    let qualified = qualified_images(role);
    let matches = executable
        .file_name()
        .and_then(|name| name.to_str())
        .is_some_and(|name| {
            qualified
                .iter()
                .any(|image| name.eq_ignore_ascii_case(image))
        });
    if !matches {
        return Err(PreflightErr::ExecutableNotQualified {
            path: executable.to_path_buf(),
            qualified,
        });
    }
    Ok(())
}

/// Refuse a launch whose plan names things this machine no longer has.
///
/// The plan's paths were canonical when it was prepared; this re-checks
/// existence, not spelling, because the machine can change between
/// preparing and spawning and a missing `-addonsDir` root fails silently
/// rather than loudly (`LAUNCH_ARGS.md` §6).
pub fn ensure_machine(plan: &LaunchPlan) -> Result<(), PreflightErr> {
    ensure_machine_paths(
        plan.executable(),
        plan.working_dir(),
        plan.roots(),
        plan.target_gproj(),
    )
}

/// Refuse a launch whose resolved paths no longer name the required
/// executable, directories, and project on this machine.
fn ensure_machine_paths(
    executable: &Path,
    working_dir: &Path,
    roots: &[PathBuf],
    target_gproj: &Path,
) -> Result<(), PreflightErr> {
    let Some(executable_metadata) = inspect_path(executable, "executable")? else {
        return Err(PreflightErr::ExecutableMissing {
            path: executable.to_path_buf(),
        });
    };
    if !executable_metadata.is_file() {
        return Err(PreflightErr::ExecutableNotAFile {
            path: executable.to_path_buf(),
        });
    }
    let Some(working_dir_metadata) = inspect_path(working_dir, "working directory")? else {
        return Err(PreflightErr::WorkingDirMissing {
            path: working_dir.to_path_buf(),
        });
    };
    if !working_dir_metadata.is_dir() {
        return Err(PreflightErr::WorkingDirNotADirectory {
            path: working_dir.to_path_buf(),
        });
    }
    for root in roots {
        let Some(root_metadata) = inspect_path(root, "addons directory")? else {
            return Err(PreflightErr::AddonsDirMissing { path: root.clone() });
        };
        if !root_metadata.is_dir() {
            return Err(PreflightErr::AddonsDirNotADirectory { path: root.clone() });
        }
    }
    let Some(gproj_metadata) = inspect_path(target_gproj, "gproj")? else {
        return Err(PreflightErr::GprojMissing {
            path: target_gproj.to_path_buf(),
        });
    };
    if !gproj_metadata.is_file() {
        return Err(PreflightErr::GprojNotAFile {
            path: target_gproj.to_path_buf(),
        });
    }
    Ok(())
}

/// Inspect one preflight path without conflating not-found with permission or
/// I/O failure. Callers retain their domain-specific missing/not-a-file arms.
pub fn inspect_path(
    path: &Path,
    purpose: &'static str,
) -> Result<Option<std::fs::Metadata>, PreflightErr> {
    match std::fs::metadata(path) {
        Ok(metadata) => Ok(Some(metadata)),
        Err(source) if source.kind() == std::io::ErrorKind::NotFound => Ok(None),
        Err(source) => Err(PreflightErr::PathUnreadable {
            purpose,
            path: path.to_path_buf(),
            source,
        }),
    }
}

/// A spawned child this module holds the only handle to.
pub struct Supervised {
    child: Child,
    pub pid: NonZeroU32,
    started: Instant,
    /// Read while the held handle pins `pid`.
    created: Option<u64>,
}

impl Supervised {
    /// Spawn with no inherited stdin. Argv must already be set on the
    /// command as discrete arguments — never a joined string, which is
    /// the silent-truncation hazard `LAUNCH_ARGS.md` §8.8 records.
    #[expect(
        clippy::expect_used,
        reason = "std::process::Child guarantees that id() is the operating-system-assigned child identifier, never pid zero"
    )]
    pub fn spawn(command: &mut Command, executable: &Path) -> Result<Self, SpawnErr> {
        command.stdin(Stdio::null());
        let child = command.spawn().map_err(|source| SpawnErr {
            executable: executable.to_path_buf(),
            source,
        })?;
        let pid = NonZeroU32::new(child.id())
            .expect("the operating system does not assign pid zero to a spawned child");
        Ok(Self {
            child,
            pid,
            started: Instant::now(),
            created: host::process_creation_time(pid),
        })
    }

    /// Elapsed time since the spawn.
    pub fn waited(&self) -> Duration {
        self.started.elapsed()
    }

    /// Whether the child is still running, from the held handle.
    fn observed_state(&mut self) -> std::io::Result<ProcessState> {
        match self.child.try_wait() {
            Ok(Some(status)) => Ok(ProcessState::Exited {
                code: status.code(),
            }),
            Ok(None) => Ok(ProcessState::Running),
            Err(source) => Err(source),
        }
    }

    pub fn state(&mut self) -> Result<ProcessState, StopErr> {
        self.observed_state().map_err(|source| StopErr::Inspect {
            pid: self.pid,
            source,
        })
    }

    /// End the child in the given style.
    ///
    /// The close request is addressed by pid, and that is safe here
    /// without any further identity check: the un-reaped child handle
    /// this value holds keeps the process object alive, so the pid
    /// cannot be recycled for the duration of the call.
    ///
    /// The outcome distinguishes what actually happened: an exit after a
    /// delivered close is credited to it ([`StopOutcome::ClosedGracefully`]),
    /// while an exit during the wait with **no** close ever delivered
    /// cannot have honored one and reports
    /// [`StopOutcome::EndedConcurrently`]. Off Windows the close request is
    /// SIGTERM, so `ClosedGracefully` means SIGTERM ended the child and
    /// `ForceKilled` means SIGKILL did.
    pub fn stop(&mut self, style: StopStyle) -> Result<StopOutcome, StopErr> {
        if let Ok(ProcessState::Exited { .. }) = self.state() {
            return Ok(StopOutcome::AlreadyExited);
        }
        if let StopStyle::CloseThenKill { grace } = style {
            let started = Instant::now();
            // A first Windows post can find no window (the dedicated server
            // never has one); keep offering during the wait rather than
            // reading that as a refusal.
            let mut delivered = Self::request_close(self.pid);
            loop {
                match self.state() {
                    Ok(ProcessState::Exited { .. }) => {
                        let waited = started.elapsed();
                        return Ok(if delivered {
                            StopOutcome::ClosedGracefully { waited }
                        } else {
                            StopOutcome::EndedConcurrently { waited }
                        });
                    }
                    Ok(ProcessState::Running) => {}
                    // Failure-path cleanup must still try the stronger
                    // operation when observation itself fails.
                    Err(_) => break,
                }
                let Some(remaining) = grace.checked_sub(started.elapsed()) else {
                    break;
                };
                if remaining.is_zero() {
                    break;
                }
                std::thread::sleep(STOP_POLL_INTERVAL.min(remaining));
                if !delivered {
                    delivered = Self::request_close(self.pid);
                }
            }
        }
        // Termination is the proven-clean ending for these binaries: no
        // orphan, no crash reporter (`LAUNCH_ARGS.md` §8.2, §9.1).
        match self.child.kill() {
            Ok(()) => {
                self.child.wait().map_err(|source| StopErr::Reap {
                    pid: self.pid,
                    source,
                })?;
                Ok(StopOutcome::ForceKilled)
            }
            Err(terminate) => match self.child.try_wait() {
                Ok(Some(_)) => Ok(StopOutcome::AlreadyExited),
                Ok(None) => Err(StopErr::Terminate {
                    pid: self.pid,
                    source: terminate,
                }),
                Err(inspect) => Err(StopErr::Terminate {
                    pid: self.pid,
                    source: std::io::Error::new(
                        terminate.kind(),
                        format!(
                            "termination failed ({terminate}); state recheck also failed ({inspect})"
                        ),
                    ),
                }),
            },
        }
    }

    /// A close request and a bounded wait, never escalating.
    ///
    /// The one path that reports [`StopOutcome::TimedOut`]: the grace
    /// elapsed, the process is exactly as it was apart from the close
    /// request it was sent, and only an explicit force stop ends it from
    /// here.
    pub fn stop_graceful_only(&mut self, grace: Duration) -> Result<StopOutcome, StopErr> {
        if let ProcessState::Exited { .. } = self.state()? {
            return Ok(StopOutcome::AlreadyExited);
        }
        let started = Instant::now();
        let mut delivered = Self::request_close(self.pid);
        loop {
            if let ProcessState::Exited { .. } = self.state()? {
                let waited = started.elapsed();
                return Ok(if delivered {
                    StopOutcome::ClosedGracefully { waited }
                } else {
                    StopOutcome::EndedConcurrently { waited }
                });
            }
            let Some(remaining) = grace.checked_sub(started.elapsed()) else {
                return Ok(StopOutcome::TimedOut {
                    waited: started.elapsed(),
                });
            };
            if remaining.is_zero() {
                return Ok(StopOutcome::TimedOut {
                    waited: started.elapsed(),
                });
            }
            std::thread::sleep(STOP_POLL_INTERVAL.min(remaining));
            if !delivered {
                delivered = Self::request_close(self.pid);
            }
        }
    }

    /// End the crash reporters the exited child started. A reporter that
    /// survives is the cleanup failure, named by its own pid.
    #[cfg(windows)]
    fn end_crash_reporters(&self) -> Result<(), StopErr> {
        let sweep = host::sweep_crash_reporters(self.pid, self.created).map_err(|source| {
            StopErr::Inspect {
                pid: self.pid,
                source,
            }
        })?;
        match sweep.survived.into_iter().next() {
            None => Ok(()),
            Some(reporter) => Err(StopErr::Terminate {
                pid: reporter.pid,
                source: std::io::Error::other(format!("crash reporter: {}", reporter.message)),
            }),
        }
    }

    /// The child's exit status, once it has exited; `None` while it runs.
    ///
    /// The status is kept by the handle after the first observation, so
    /// this can be read again after [`Self::stop`] reaped the child.
    #[cfg(unix)]
    pub fn exit_status(&mut self) -> Result<Option<std::process::ExitStatus>, StopErr> {
        self.child.try_wait().map_err(|source| StopErr::Inspect {
            pid: self.pid,
            source,
        })
    }

    /// The child's piped standard output and error, handed over once;
    /// `None` for a stream that was not piped or was already taken.
    #[cfg(unix)]
    pub const fn take_output(
        &mut self,
    ) -> (
        Option<std::process::ChildStdout>,
        Option<std::process::ChildStderr>,
    ) {
        (self.child.stdout.take(), self.child.stderr.take())
    }

    /// Ask the child to exit on its own: `WM_CLOSE` to its windows.
    /// Returns whether a request was delivered.
    #[cfg(windows)]
    fn request_close(pid: NonZeroU32) -> bool {
        crate::launch::runtime::host::close_windows(pid)
    }

    /// Ask the child to exit on its own: SIGTERM. Returns whether the
    /// signal was delivered. The caller holds the un-reaped child, so the
    /// pid still names it.
    #[cfg(unix)]
    fn request_close(pid: NonZeroU32) -> bool {
        super::signal::StopSignal::Terminate.send(pid).is_ok()
    }

    /// No close request exists on this platform.
    #[cfg(not(any(windows, unix)))]
    const fn request_close(_pid: NonZeroU32) -> bool {
        false
    }
}

/// The canonical default profile directories a running process's bare
/// "engine default" claim resolves against, precomputed once per
/// preflight.
#[cfg(windows)]
struct ProfileDefaults {
    client: Option<PathBuf>,
    workbench: Option<PathBuf>,
}

#[cfg(windows)]
impl ProfileDefaults {
    fn resolve() -> Self {
        let canonical = |product: &str| {
            crate::default_profile_dir(product)
                .ok()
                .and_then(|dir| std::fs::canonicalize(dir).ok())
        };
        Self {
            client: canonical("ArmaReforger"),
            workbench: canonical("ArmaReforgerWorkbench"),
        }
    }
}

/// What the occupancy scan concluded about one live engine process.
#[cfg(windows)]
enum ProfileConflict {
    /// The process is committed to exactly this launch's profile.
    Occupied { pid: NonZeroU32, image: String },
    /// Whether it holds this profile cannot be determined — its argv was
    /// unreadable, its `-profile` claim was ambiguous or unresolvable,
    /// or it is a role with no derivable default profile.
    CannotSay { pid: NonZeroU32, image: String },
}

/// Scan live engine processes for one that holds `target`.
///
/// `target` and the defaults must be canonical. An explicit `-profile`
/// claim is resolved through the filesystem; one that does not resolve
/// (a profile-by-name, a relative path against an unknown working
/// directory, a directory since removed) is "cannot say", never "not
/// ours". A definite occupier outranks a cannot-say answer, because the
/// error that names the exact collision is the more actionable one.
#[cfg(windows)]
fn profile_conflict(
    target: &Path,
    defaults: &ProfileDefaults,
    processes: &[crate::launch::runtime::host::EngineProcess],
) -> Option<ProfileConflict> {
    use crate::launch::markers::EffectiveProfile;

    let mut cannot_say = None;
    for process in processes {
        // A crash reporter writes no profile; its parent already
        // reported, or is gone.
        if process.process.is_crash_reporter() {
            continue;
        }
        let pid = process.process.pid;
        let image = process.process.image.clone();
        let claimed: Option<PathBuf> = process.evidence.as_ref().and_then(|evidence| {
            match &evidence.profile {
                EffectiveProfile::Indeterminate => None,
                EffectiveProfile::Explicit(raw) => {
                    let claimed = Path::new(raw);
                    if claimed.is_absolute() {
                        std::fs::canonicalize(claimed).ok()
                    } else {
                        // A relative profile is resolved against the other
                        // process's working directory, which this snapshot
                        // does not know. Resolving it against *our* current
                        // directory could incorrectly clear a real conflict.
                        None
                    }
                }
                EffectiveProfile::EngineDefault => {
                    if process.process.is_workbench() {
                        defaults.workbench.clone()
                    } else if process.process.is_game_client() {
                        defaults.client.clone()
                    } else {
                        // A dedicated server without -profile writes to a
                        // default this crate has no derivation for.
                        None
                    }
                }
            }
        });
        match claimed {
            Some(profile) if profile == target => {
                return Some(ProfileConflict::Occupied { pid, image });
            }
            Some(_) => {}
            None => {
                cannot_say.get_or_insert(ProfileConflict::CannotSay { pid, image });
            }
        }
    }
    cannot_say
}

/// Refuse a launch whose profile a live engine process already holds, or
/// might hold.
///
/// Two runs sharing a profile contend for settings and logs and corrupt
/// the evidence a verdict is read from, so both a definite occupier and
/// a process whose claim cannot be read refuse — "cannot say" is not
/// permission. Off Windows this crate reads no process table, so the check
/// is not performed there.
#[cfg(windows)]
pub fn ensure_profile_free(profile: &Path) -> Result<(), PreflightErr> {
    let processes = crate::launch::runtime::host::engine_processes()
        .map_err(|source| PreflightErr::HostUnreadable { source })?;
    let target =
        std::fs::canonicalize(profile).map_err(|source| PreflightErr::ProfileUnusable {
            path: profile.to_path_buf(),
            source,
        })?;
    let defaults = ProfileDefaults::resolve();
    match profile_conflict(&target, &defaults, &processes) {
        None => Ok(()),
        Some(ProfileConflict::Occupied { pid, image }) => Err(PreflightErr::ProfileOccupied {
            path: profile.to_path_buf(),
            pid,
            image: PathBuf::from(image),
        }),
        Some(ProfileConflict::CannotSay { pid, image }) => {
            Err(PreflightErr::ProfileClaimUnreadable {
                pid,
                image: PathBuf::from(image),
            })
        }
    }
}

/// Off Windows this crate reads no process table, so it cannot see which
/// profile another engine holds: the Linux dedicated server runs, but this
/// check passes without looking. Keeps the fallible signature so call
/// sites read identically on every platform.
#[cfg(not(windows))]
#[expect(
    clippy::unnecessary_wraps,
    reason = "signature parity with the Windows implementation"
)]
pub const fn ensure_profile_free(_profile: &Path) -> Result<(), PreflightErr> {
    Ok(())
}

/// Refuse a launch whose claimed loopback TCP ports are already held.
///
/// The ports are the launch's *claims*, derived from its own typed
/// configuration — for a Workbench launch, whatever its endpoint
/// configuration binds. The check consults the listener table, never a
/// bind probe: a specific-address bind can coexist with an existing
/// wildcard one, so a probe reports free exactly the port a crash
/// reporter has blocked for good. The classified holder rides on the
/// refusal because the remedy differs by who holds it — a dead owner's
/// port is freed by ending its inheriting reporter, not the pid the
/// table names.
#[cfg(windows)]
pub fn ensure_ports_free(ports: &[std::num::NonZeroU16]) -> Result<(), PreflightErr> {
    if ports.is_empty() {
        return Ok(());
    }
    let listeners = crate::launch::runtime::host::tcp_listeners()
        .map_err(|source| PreflightErr::HostUnreadable { source })?;
    let processes = crate::launch::runtime::host::live_processes()
        .map_err(|source| PreflightErr::HostUnreadable { source })?;
    for port in ports {
        if let Some(holder) =
            crate::launch::runtime::host::classify_port_holder(*port, &listeners, &processes)
        {
            return Err(PreflightErr::PortOccupied {
                address: "127.0.0.1".to_string(),
                port: port.get(),
                holder,
            });
        }
    }
    Ok(())
}

/// Off Windows this crate reads no listener table; the check passes
/// without looking, for the same reason as [`ensure_profile_free`]. Only
/// Workbench endpoints claim TCP ports, and the Workbench runs only on
/// Windows.
#[cfg(not(windows))]
#[expect(
    clippy::unnecessary_wraps,
    reason = "signature parity with the Windows implementation"
)]
pub const fn ensure_ports_free(_ports: &[std::num::NonZeroU16]) -> Result<(), PreflightErr> {
    Ok(())
}

/// Locate the session log a launch id belongs to across a profile's complete
/// sibling and child `logs` history.
///
/// Both layouts are real: a profile handed as `<ROOT>` has `logs`
/// beside `profile`, one handed as the profile itself has it one level
/// up (`LAUNCH_ARGS.md` §9.3). An invocation must carry exactly one
/// launch-id value: a repeated marker is ambiguous evidence, even when one
/// value matches.
pub fn find_session_log(profile_dir: &Path, token: &str) -> std::io::Result<Option<PathBuf>> {
    Ok(open_session_log(profile_dir, token, usize::MAX)?.map(|(path, _)| path))
}

fn open_session_log(
    profile_dir: &Path,
    token: &str,
    max_candidates: usize,
) -> std::io::Result<Option<(PathBuf, BufReader<File>)>> {
    let mut candidates: Vec<PathBuf> = Vec::new();
    let mut roots = vec![profile_dir.join("logs")];
    if let Some(parent) = profile_dir.parent() {
        roots.push(parent.join("logs"));
    }
    for root in roots {
        let entries = match std::fs::read_dir(&root) {
            Ok(entries) => entries,
            Err(source) if source.kind() == std::io::ErrorKind::NotFound => continue,
            Err(source) => {
                return Err(std::io::Error::new(
                    source.kind(),
                    format!("could not read logs root '{}': {source}", root.display()),
                ));
            }
        };
        for entry in entries {
            let entry = entry.map_err(|source| {
                std::io::Error::new(
                    source.kind(),
                    format!(
                        "could not read an entry under '{}': {source}",
                        root.display()
                    ),
                )
            })?;
            let path = entry.path();
            let is_session = entry
                .file_type()
                .map_err(|source| {
                    std::io::Error::new(
                        source.kind(),
                        format!("could not inspect '{}': {source}", path.display()),
                    )
                })?
                .is_dir()
                && path
                    .file_name()
                    .and_then(|name| name.to_str())
                    .is_some_and(|name| name.starts_with("logs_"));
            if is_session {
                candidates.push(path);
            }
        }
    }
    // Directory names embed the timestamp, so name order is time order.
    candidates.sort_by(|left, right| right.file_name().cmp(&left.file_name()));
    for session in candidates.into_iter().take(max_candidates) {
        let console_log = session.join("console.log");
        let mut reader = match File::open(&console_log) {
            Ok(file) => BufReader::new(file),
            Err(source) if source.kind() == std::io::ErrorKind::NotFound => continue,
            Err(source) => {
                return Err(std::io::Error::new(
                    source.kind(),
                    format!("could not read '{}': {source}", console_log.display()),
                ));
            }
        };
        // Live operations only need the launch marker near the start of the log.
        let mut line = Vec::new();
        while reader.read_until(b'\n', &mut line)? != 0 {
            let text = String::from_utf8_lossy(&line);
            if text.contains(token)
                && log::CliParamsReport::parse(&text)
                    .invocations
                    .iter()
                    .any(|call| matches!(call.launch_ids.as_slice(), [id] if id == token))
            {
                return Ok(Some((console_log, reader)));
            }
            line.clear();
        }
    }
    Ok(None)
}

fn read_session_log(profile: &Path, token: &str) -> std::io::Result<Option<(PathBuf, String)>> {
    let Some((path, mut reader)) = open_session_log(profile, token, SESSION_LOG_CANDIDATES)? else {
        return Ok(None);
    };
    reader.rewind()?;
    let mut content = Vec::new();
    reader.read_to_end(&mut content)?;
    // A server reload can write non-UTF-8 bytes in the script module summary.
    let content = String::from_utf8(content)
        .unwrap_or_else(|err| String::from_utf8_lossy(err.as_bytes()).into_owned());
    Ok(Some((path, content)))
}

/// What a single watch tick concluded from the log.
enum LogVerdict {
    /// Nothing conclusive yet.
    Pending,
    /// A signal the caller treats as its success or outcome marker.
    Settled(LogFinding),
    /// A signal the caller treats as terminal failure.
    Fatal(LogFinding),
}

/// One evidence source a watch reads: where the log is (or will be),
/// and which signals settle or condemn the run.
pub struct Watch<'run> {
    /// Directory attribution searches, when the log has to be found.
    pub profile_dir: PathBuf,
    /// The launch id token attribution matches on.
    pub token: &'run str,
    /// Signals that settle the run, in the caller's vocabulary.
    pub settles: &'run [LogSignal],
    /// Signals that condemn the run.
    pub fatal: &'run [LogSignal],
}

impl Watch<'_> {
    fn verdict(&self, content: &str) -> LogVerdict {
        let mut verdict = LogVerdict::Pending;
        for finding in log::triage(content) {
            if self.fatal.contains(&finding.signal) {
                return LogVerdict::Fatal(finding);
            }
            if matches!(verdict, LogVerdict::Pending) && self.settles.contains(&finding.signal) {
                verdict = LogVerdict::Settled(finding);
            }
        }
        if let LogVerdict::Settled(finding) = &verdict
            && finding.signal == LogSignal::GameMissionLoaded
            && self.fatal.contains(&LogSignal::JoinConnectFailed)
            && !LogSignal::player_ready(content)
        {
            return LogVerdict::Pending;
        }
        verdict
    }
}

/// Convert a handle-observation failure into the readiness vocabulary while
/// retaining the attributed log, if one has appeared.
pub fn readiness_state(
    supervised: &mut Supervised,
    console_log: Option<&Path>,
) -> Result<ProcessState, ReadinessErr> {
    supervised
        .observed_state()
        .map_err(|source| ReadinessErr::ProcessStateUnreadable {
            pid: supervised.pid,
            console_log: console_log.map(Path::to_path_buf),
            source,
        })
}

/// Preserve both the readiness finding and any failure to perform mandatory
/// cleanup. A condemned launch must never silently claim that it was stopped.
pub fn cleanup_readiness_failure(supervised: &mut Supervised, failure: ReadinessErr) -> LaunchErr {
    let cleanup = supervised.stop(StopStyle::KillOnly);
    // A crash during startup leaves a reporter waiting on a dialog.
    #[cfg(windows)]
    let cleanup = cleanup.and_then(|_| supervised.end_crash_reporters());
    if let Err(cleanup) = cleanup {
        return LaunchErr::Cleanup {
            failure: Box::new(failure),
            cleanup,
        };
    }
    failure.into()
}

/// Await the initial verdict and apply the launcher's mandatory failure-path
/// cleanup policy before returning an error to a session.
pub fn await_verdict_or_cleanup(
    supervised: &mut Supervised,
    watch: &Watch<'_>,
    budget: ReadinessTimeout,
) -> Result<(LogFinding, PathBuf), LaunchErr> {
    match await_verdict(supervised, watch, budget, &|| false) {
        Ok(settled) => Ok(settled),
        Err(failure) => Err(cleanup_readiness_failure(supervised, failure)),
    }
}

/// Drive a spawned process to a settled log verdict within the budget.
///
/// Returns the settling finding and the log it came from. Every failure
/// is a [`ReadinessErr`] naming the process and whatever evidence
/// exists; the child is left exactly as it was — stopping on failure is
/// the caller's decision, because only the caller knows the
/// disposition. `interrupted` is polled every tick, and a `true` ends the
/// wait with [`ReadinessErr::Interrupted`] so a launcher asked to stop
/// does not first sit out the budget.
pub fn await_verdict(
    supervised: &mut Supervised,
    watch: &Watch<'_>,
    budget: ReadinessTimeout,
    interrupted: &dyn Fn() -> bool,
) -> Result<(LogFinding, PathBuf), ReadinessErr> {
    let pid = supervised.pid;
    let mut exited_at: Option<(Instant, Option<i32>)> = None;
    loop {
        let session = read_session_log(&watch.profile_dir, watch.token).map_err(|source| {
            ReadinessErr::LogSearchUnreadable {
                pid,
                profile: watch.profile_dir.clone(),
                source,
            }
        })?;
        let console_log = match session {
            Some((path, content)) => match watch.verdict(&content) {
                LogVerdict::Settled(finding) => return Ok((finding, path)),
                LogVerdict::Fatal(finding) => {
                    return Err(ReadinessErr::FatalLogSignal {
                        pid,
                        finding: Box::new(finding),
                        console_log: path,
                    });
                }
                LogVerdict::Pending => Some(path),
            },
            None => None,
        };

        if interrupted() {
            return Err(ReadinessErr::Interrupted { pid, console_log });
        }

        // A process that exited gets a short grace for its final lines
        // to flush before the absence of a verdict becomes the verdict.
        if let ProcessState::Exited { code } = readiness_state(supervised, console_log.as_deref())?
        {
            let (since, code) = *exited_at.get_or_insert_with(|| (Instant::now(), code));
            if since.elapsed() >= EXIT_GRACE {
                return Err(ReadinessErr::ExitedEarly {
                    pid,
                    code,
                    console_log,
                });
            }
        } else if supervised.waited() >= budget.duration() {
            return Err(console_log.map_or_else(
                || ReadinessErr::LogNotFound {
                    pid,
                    state: ProcessState::Running,
                    profile: watch.profile_dir.clone(),
                },
                |console_log| ReadinessErr::TimedOut {
                    pid,
                    waited: supervised.waited(),
                    budget,
                    console_log: Some(console_log),
                },
            ));
        }

        std::thread::sleep(POLL_INTERVAL);
    }
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    reason = "supervision tests use fail-fast process and filesystem extraction as assertion oracles"
)]
mod tests {
    use super::*;

    #[test]
    fn launch_ids_canonicalize_uuid_input_and_reject_arbitrary_search_tokens() {
        let parsed = LaunchId::parse("67E55044-10B1-426F-9247-BB680E5FE0C8")
            .expect("UUID parsing is case-insensitive");
        assert_eq!(parsed.token(), "67e55044-10b1-426f-9247-bb680e5fe0c8");
        assert_eq!(
            parsed.argument(),
            "-ductLaunchId=67e55044-10b1-426f-9247-bb680e5fe0c8"
        );

        let generated = LaunchId::generate();
        assert_eq!(
            LaunchId::parse(generated.token())
                .expect("generated tokens satisfy the public parser")
                .token(),
            generated.token()
        );

        let error = LaunchId::parse("partial-token")
            .expect_err("an arbitrary substring cannot become a run search token");
        assert_eq!(error.parameter, "-ductLaunchId");
        assert_eq!(error.value, "partial-token");
        assert_eq!(error.message, "expected a UUID launch token");
    }

    #[test]
    fn qualification_accepts_only_the_live_qualified_image_per_role() {
        let install = Path::new("Arma Reforger");
        ensure_qualified(EngineRole::Game, &install.join("ArmaReforgerSteamDiag.exe"))
            .expect("the qualified client image is accepted");
        // Case-insensitive, matching how the process table is compared.
        for image in DEDICATED_SERVER_IMAGES {
            ensure_qualified(
                EngineRole::Dedicated,
                &install.join(image.to_ascii_uppercase()),
            )
            .expect("every qualified server image is accepted, in any case");
        }

        // Planning layer resolution can legitimately produce these
        // siblings; they are installed, but nothing has live launch
        // evidence for them on this platform.
        let error = ensure_qualified(EngineRole::Game, &install.join("ArmaReforgerSteam.exe"))
            .expect_err("a non-qualified sibling is refused");
        assert!(
            matches!(
                &error,
                PreflightErr::ExecutableNotQualified { qualified, .. }
                    if *qualified == [GAME_CLIENT_IMAGE]
            ),
            "{error:?}"
        );
        let error = ensure_qualified(
            EngineRole::Dedicated,
            &install.join("ArmaReforgerServerSteam.exe"),
        )
        .expect_err("a non-qualified server sibling is refused");
        assert!(
            matches!(
                &error,
                PreflightErr::ExecutableNotQualified { qualified, .. }
                    if *qualified == DEDICATED_SERVER_IMAGES
            ),
            "{error:?}"
        );

        let error = ensure_qualified(
            EngineRole::Workbench,
            Path::new("ArmaReforgerSteamDiag.exe"),
        )
        .expect_err("a qualified image for the wrong role is refused");
        assert!(matches!(error, PreflightErr::ExecutableNotQualified { .. }));
    }

    #[test]
    fn session_log_attribution_matches_the_token_not_the_newest_directory() {
        let temp = tempfile::tempdir().expect("temp dir");
        let profile = temp.path().join("profile");
        let logs = temp.path().join("logs");
        std::fs::create_dir_all(&profile).expect("profile dir");

        // Newest directory belongs to someone else's run; ours is older.
        let mine = logs.join("logs_2026-08-15_10-00-00");
        let other = logs.join("logs_2026-08-15_11-00-00");
        std::fs::create_dir_all(&mine).expect("session dir");
        std::fs::create_dir_all(&other).expect("session dir");
        std::fs::write(
            mine.join("console.log"),
            "ENGINE : CLI Params: -ductLaunchId my-token\n",
        )
        .expect("write log");
        std::fs::write(
            other.join("console.log"),
            "ENGINE : CLI Params: -ductLaunchId other-token\n",
        )
        .expect("write log");

        let found = find_session_log(&profile, "my-token")
            .expect("logs are readable")
            .expect("attribution finds the run");
        assert_eq!(found, mine.join("console.log"));
        assert_eq!(
            find_session_log(&profile, "absent-token").expect("logs are readable"),
            None,
            "an unmatched token is not a log, not the newest log"
        );
    }

    /// Real children drive the stop contract; `ping` is used because it
    /// is windowless (so no close can be delivered) and its runtime is
    /// controllable by count.
    #[cfg(windows)]
    fn spawn_ping(echoes: u32) -> Supervised {
        let mut command = Command::new("ping");
        command
            .arg("-n")
            .arg(echoes.to_string())
            .arg("127.0.0.1")
            .stdout(Stdio::null())
            .stderr(Stdio::null());
        Supervised::spawn(&mut command, Path::new("ping")).expect("ping spawns")
    }

    #[test]
    #[cfg(windows)]
    fn a_kill_only_stop_terminates_and_an_exited_child_reports_already_exited() {
        let mut long = spawn_ping(30);
        assert_eq!(
            long.stop(StopStyle::KillOnly)
                .expect("child can be stopped"),
            StopOutcome::ForceKilled
        );

        let mut short = spawn_ping(1);
        let _ = short.child.wait();
        assert_eq!(
            short
                .stop(StopStyle::KillOnly)
                .expect("exited child can be observed"),
            StopOutcome::AlreadyExited
        );
    }

    /// The occupancy scan's whole decision table, driven over fabricated
    /// process evidence: an exact claim on the target refuses, a claim
    /// elsewhere passes, and every unreadable or unresolvable claim is
    /// "cannot say" — which also refuses, because it is not permission.
    #[test]
    #[cfg(windows)]
    fn profile_conflicts_refuse_occupiers_and_never_treat_cannot_say_as_free() {
        use crate::launch::{
            markers::{EffectiveProfile, EffectiveSettings, LaunchMarkers},
            runtime::{
                host::{ArgvEvidence, EngineProcess},
                process::LiveProcess,
            },
        };

        let temp = tempfile::tempdir().expect("temp dir");
        let target = temp.path().join("target-profile");
        let other = temp.path().join("other-profile");
        std::fs::create_dir_all(&target).expect("target profile");
        std::fs::create_dir_all(&other).expect("other profile");
        let target = std::fs::canonicalize(&target).expect("canonical");
        let defaults = ProfileDefaults {
            client: Some(target.clone()),
            workbench: None,
        };

        let process = |pid: u32, image: &str, profile: Option<EffectiveProfile>| EngineProcess {
            process: LiveProcess {
                pid: NonZeroU32::new(pid).expect("nonzero"),
                parent_pid: None,
                image: image.to_string(),
            },
            evidence: profile.map(|profile| ArgvEvidence {
                command_line: String::new(),
                markers: LaunchMarkers::default(),
                profile,
                settings: EffectiveSettings::EngineRegistry,
            }),
        };

        // An explicit claim on another directory does not conflict.
        let elsewhere = process(
            10,
            "ArmaReforgerServerDiag.exe",
            Some(EffectiveProfile::Explicit(
                other.to_string_lossy().into_owned(),
            )),
        );
        assert!(profile_conflict(&target, &defaults, std::slice::from_ref(&elsewhere)).is_none());

        // An explicit claim on the target occupies it.
        let occupier = process(
            11,
            "ArmaReforgerServerDiag.exe",
            Some(EffectiveProfile::Explicit(
                target.to_string_lossy().into_owned(),
            )),
        );
        assert!(matches!(
            profile_conflict(&target, &defaults, &[elsewhere, occupier.clone()]),
            Some(ProfileConflict::Occupied { pid, .. }) if pid.get() == 11
        ));

        // A client's bare engine-default claim resolves through the
        // defaults table and occupies the default it names.
        let default_claim = process(
            12,
            "ArmaReforgerSteamDiag.exe",
            Some(EffectiveProfile::EngineDefault),
        );
        assert!(matches!(
            profile_conflict(&target, &defaults, &[default_claim]),
            Some(ProfileConflict::Occupied { pid, .. }) if pid.get() == 12
        ));

        // Unreadable argv and ambiguous claims are "cannot say", and a
        // definite occupier outranks them in the answer.
        let unreadable = process(13, "ArmaReforgerWorkbenchSteamDiag.exe", None);
        let ambiguous = process(
            14,
            "ArmaReforgerSteamDiag.exe",
            Some(EffectiveProfile::Indeterminate),
        );
        assert!(matches!(
            profile_conflict(&target, &defaults, &[unreadable.clone(), ambiguous]),
            Some(ProfileConflict::CannotSay { pid, .. }) if pid.get() == 13
        ));
        assert!(matches!(
            profile_conflict(&target, &defaults, &[unreadable, occupier]),
            Some(ProfileConflict::Occupied { pid, .. }) if pid.get() == 11
        ));

        // A crash reporter writes no profile and never conflicts.
        let reporter = process(15, "CrashReporter.exe", None);
        assert!(profile_conflict(&target, &defaults, &[reporter]).is_none());
    }

    /// The graceful path's two honest answers on a windowless child: an
    /// exit during the wait was **not** a close being honored, and a
    /// child that outlives the grace is terminated.
    #[test]
    #[cfg(windows)]
    fn a_graceful_stop_never_credits_a_close_it_could_not_deliver() {
        // ~1 s of pinging inside a 10 s grace: the exit arrives mid-wait
        // with no window ever posted to.
        let mut self_ending = spawn_ping(2);
        assert!(
            matches!(
                self_ending
                    .stop(StopStyle::CloseThenKill {
                        grace: Duration::from_secs(10),
                    })
                    .expect("child can be observed"),
                StopOutcome::EndedConcurrently { .. }
            ),
            "an exit with no delivered close is concurrent, not graceful"
        );

        // A child that outlives a short grace escalates to termination.
        let mut stubborn = spawn_ping(30);
        assert_eq!(
            stubborn
                .stop(StopStyle::CloseThenKill {
                    grace: Duration::from_millis(300),
                })
                .expect("child can be stopped"),
            StopOutcome::ForceKilled
        );
    }
}
