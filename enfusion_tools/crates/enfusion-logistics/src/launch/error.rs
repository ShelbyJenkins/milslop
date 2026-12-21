//! Everything that can go wrong between a launch configuration and a game
//! that is running what it was asked to run.
//!
//! # What is deliberately absent
//!
//! **Parameter rejection.** A [`crate::ParamErr`] cannot appear here. Every
//! option group in [`crate::launch`] is built out of parsed parameter
//! types, so holding one is already proof that its values were accepted.
//! Folding `ParamErr` into this enum would create a variant no launch can
//! produce.
//!
//! # The split that organizes the rest
//!
//! [`PreflightErr`] is about *this machine* — its filesystem, its process
//! table, its ports. That is why its paths are [`std::path::PathBuf`] and not
//! [`crate::launch::arguments::path::LaunchPath`]: a `LaunchPath` is lexical and may
//! legitimately name a location that does not exist here, which is the whole
//! point of being able to build a launch for another platform. The one
//! exception is [`PreflightErr::PlatformMismatch`], which is a statement
//! about the configuration rather than the machine and therefore keeps its
//! `LaunchPath`.
//!
//! # Where the roles separate
//!
//! Two [`ReadinessErr`] variants are game-side only, and that is a property
//! of the evidence rather than a simplification — each carries a note
//! explaining why the Workbench has no counterpart. Everything else is
//! role-neutral: a process that died with no verdict is the same finding
//! whichever binary produced it.

use std::{
    net::IpAddr,
    num::{NonZeroU16, NonZeroU32},
    path::PathBuf,
    time::Duration,
};

use crate::launch::{
    arguments::path::{LaunchPath, Platform},
    outcome::{GameOutcome, ProcessState},
    readiness::ReadinessTimeout,
    runtime::{log::LogFinding, process::PortHolder},
};

/// Why a launch was refused before anything was started.
///
/// Every variant is a statement about this machine or about the
/// configuration's portability — never about a parameter's value, which was
/// settled when the parameter parsed. Nothing has been spawned.
#[derive(Debug, thiserror::Error)]
pub enum PreflightErr {
    /// The configuration names paths for a platform this is not running on.
    ///
    /// Not a defect: building a launch for another platform is a supported
    /// use of [`LaunchPath`]. It only becomes a failure at the point someone
    /// asks this host to execute it.
    #[error("`{parameter}` is a {path_platform} path and this host is {host}")]
    PlatformMismatch {
        parameter: &'static str,
        path: LaunchPath,
        path_platform: Platform,
        host: Platform,
    },

    /// The plan was prepared for a different role than this launch runs.
    ///
    /// A plan carries its role, so handing a dedicated-server plan to the
    /// client launch is detectable before anything else is checked.
    #[error("the plan was prepared for the {plan:?} role, and this launch runs {launch:?}")]
    RoleMismatch {
        plan: crate::EngineRole,
        launch: crate::EngineRole,
    },

    /// The resolved executable is not the launch-qualified image for the
    /// role.
    ///
    /// Planning layer resolution proves *installed*, not *launch-qualified*
    /// (its role list names sibling executables with no live launch
    /// evidence). Which image may be started and reported on is this
    /// crate's policy — see the constants in [`crate::launch::runtime::process`].
    #[error(
        "'{}' is not launch-qualified; only '{}' have live launch evidence for this role on this platform",
        .path.display(),
        .qualified.join("', '")
    )]
    ExecutableNotQualified {
        path: PathBuf,
        qualified: &'static [&'static str],
    },

    #[error("the executable '{}' does not exist", .path.display())]
    ExecutableMissing { path: PathBuf },

    #[error("the executable path '{}' is not a file", .path.display())]
    ExecutableNotAFile { path: PathBuf },

    /// A launch path existed or was expected to exist, but this host could
    /// not inspect it well enough to apply the relevant preflight.
    #[error("the {purpose} path '{}' could not be inspected: {source}", .path.display())]
    PathUnreadable {
        purpose: &'static str,
        path: PathBuf,
        #[source]
        source: std::io::Error,
    },

    /// The engine resolves `./addons` relative to the working directory, so a
    /// missing one does not fail loudly at spawn — it produces a launch that
    /// silently cannot see its add-ons. `LAUNCH_ARGS.md` §9.1 confirms this
    /// on two different executables and calls it an engine-wide rule rather
    /// than a client quirk.
    #[error("the working directory '{}' does not exist, and the engine resolves './addons' against it", .path.display())]
    WorkingDirMissing { path: PathBuf },

    #[error("the working directory path '{}' is not a directory", .path.display())]
    WorkingDirNotADirectory { path: PathBuf },

    #[error("the profile directory '{}' cannot be used: {source}", .path.display())]
    ProfileUnusable {
        path: PathBuf,
        #[source]
        source: std::io::Error,
    },

    /// Another live process is already writing to this profile.
    ///
    /// Reported rather than worked around. The process is not adopted and
    /// not stoppable from here; ending it is a decision for whoever owns it.
    /// Two runs sharing a profile contend for the same settings and logs,
    /// which corrupts the evidence a launch verdict is read from.
    #[error(
        "the profile '{}' is already in use by a running {} (pid {pid})",
        .path.display(),
        .image.display()
    )]
    ProfileOccupied {
        path: PathBuf,
        pid: NonZeroU32,
        image: PathBuf,
    },

    /// A live engine process's profile claim could not be read, so whether
    /// it holds this launch's profile is unanswerable.
    ///
    /// "Cannot say" refuses rather than proceeds: an unreadable claim is
    /// not a claim on some *other* profile, and launching over it would
    /// let the collision this preflight exists to prevent happen
    /// undetected. The remedy is the operator's — stop or inspect the
    /// named process.
    #[error(
        "whether running {} (pid {pid}) holds the profile for this launch cannot be \
         determined; its own -profile claim is unreadable or ambiguous",
        .image.display()
    )]
    ProfileClaimUnreadable { pid: NonZeroU32, image: PathBuf },

    /// The process table could not be read, so the occupancy preflight
    /// cannot run. Not the same as "no process holds the profile", and
    /// never collapsed into it.
    #[error("the process table could not be read for the profile-occupancy preflight: {source}")]
    HostUnreadable {
        #[source]
        source: std::io::Error,
    },

    /// The launch requires an explicit profile directory, and the plan
    /// was resolved for the engine default.
    ///
    /// The profile is the plan's value — resolution proved the add-on
    /// space it implies — so a launch that needs one cannot accept it
    /// from anywhere else. Prepare the plan with
    /// `AddonStore::prepare_in_profile`.
    #[error(
        "a {role:?} launch requires an explicit profile directory; prepare the plan with \
         prepare_in_profile"
    )]
    ProfileNotPlanned { role: crate::EngineRole },

    /// A port the configuration binds is already taken.
    ///
    /// The owner is a [`PortHolder`] rather than a pid because the pid alone
    /// can be a lie: after a crash the listener table still names the dead
    /// parent while an inheriting crash reporter keeps the socket open, so
    /// "kill the owner" resolves to a process that no longer exists.
    ///
    /// Constructed by the Workbench endpoint preflight, which consults the
    /// listener table rather than probing a bind: Windows lets a
    /// specific-address bind coexist with an existing wildcard one, so a
    /// bind probe can report free a port a crash reporter has in fact
    /// blocked for good.
    #[error("{address}:{port} is already bound: {}", .holder.remedy())]
    PortOccupied {
        address: String,
        port: u16,
        holder: PortHolder,
    },

    /// The generated endpoint settings file could not be written.
    ///
    /// Distinct from [`Self::ProfileUnusable`]: the profile directory is
    /// there, and the one file this launch needs inside it could not be.
    #[error("the generated settings file '{}' could not be written: {source}", .path.display())]
    SettingsUnwritable {
        path: PathBuf,
        #[source]
        source: std::io::Error,
    },

    /// Stale launcher-generated settings could not be enumerated or removed,
    /// so the profile was not mutated further.
    #[error("stale generated settings under '{}' could not be cleaned up: {source}", .profile.display())]
    SettingsCleanupFailed {
        profile: PathBuf,
        #[source]
        source: std::io::Error,
    },

    /// An `-addonsDir` root does not exist.
    ///
    /// Refused up front because a missing root does not fail the launch
    /// loudly — it cascades into silently unloaded projects, which surfaces
    /// much later as content that inexplicably is not there.
    #[error("the addons dir '{}' does not exist", .path.display())]
    AddonsDirMissing { path: PathBuf },

    #[error("the addons dir path '{}' is not a directory", .path.display())]
    AddonsDirNotADirectory { path: PathBuf },

    #[error("the gproj '{}' does not exist", .path.display())]
    GprojMissing { path: PathBuf },

    #[error("the gproj path '{}' is not a file", .path.display())]
    GprojNotAFile { path: PathBuf },

    #[error("the settings file '{}' does not exist", .path.display())]
    SettingsFileMissing { path: PathBuf },

    #[error("the settings file path '{}' is not a file", .path.display())]
    SettingsFileNotAFile { path: PathBuf },

    /// A `.gproj` parsed but carries no `WorldFile` line to open.
    #[error("no WorldFile line found in gproj '{}'", .path.display())]
    WorldFileMissing { path: PathBuf },

    /// No default profile directory could be located.
    ///
    /// Distinct from [`Self::ProfileUnusable`]: nothing was named, and the
    /// place a default would live was not found either.
    #[error("no default profile directory could be located for this user")]
    DefaultProfileNotFound,

    /// Neither supported log layout exists for this profile.
    ///
    /// Both candidates are named because the two layouts are a real fork —
    /// a managed launch and a default profile put their logs in different
    /// places, and a reader needs to know which were checked.
    #[error(
        "no logs directory found for profile '{}'; checked '{}' and '{}'",
        .profile.display(),
        .managed.display(),
        .default.display()
    )]
    LogsDirNotFound {
        profile: PathBuf,
        managed: PathBuf,
        default: PathBuf,
    },

    /// The logs root exists but holds no run directory with a `console.log`.
    #[error("no console.log found under logs root '{}'", .logs_root.display())]
    ConsoleLogNotFound { logs_root: PathBuf },

    /// No UDP port could be allocated on the requested server address.
    #[error("no UDP port could be allocated on {address}: {source}")]
    PortUnallocatable {
        address: IpAddr,
        #[source]
        source: std::io::Error,
    },

    /// The requested fixed UDP server binding could not be reserved.
    #[error("UDP binding {address}:{port} is unavailable: {source}")]
    PortUnavailable {
        address: IpAddr,
        port: NonZeroU16,
        #[source]
        source: std::io::Error,
    },

    #[error(
        "local checkout hosting supports only bind address and port overrides, other host settings require published add-ons"
    )]
    CheckoutHostSettings,

    /// The generated server configuration could not be written.
    #[error("the server configuration '{}' could not be written: {source}", .path.display())]
    ConfigUnwritable {
        path: PathBuf,
        #[source]
        source: std::io::Error,
    },

    /// A dedicated server's captured standard stream could not be created.
    #[error("the dedicated server's captured {stream} file '{}' could not be created: {source}", .path.display())]
    CaptureUnwritable {
        stream: &'static str,
        path: PathBuf,
        #[source]
        source: std::io::Error,
    },
}

/// Why the process could not be started.
#[derive(Debug, thiserror::Error)]
#[error("failed to spawn '{}': {source}", .executable.display())]
pub struct SpawnErr {
    pub executable: PathBuf,
    #[source]
    pub source: std::io::Error,
}

/// Why an owned child could not be observed or stopped through its spawn
/// handle.
#[derive(Debug, thiserror::Error)]
pub enum StopErr {
    /// The operating system would not report whether the child had exited.
    #[error("the state of pid {pid} could not be read: {source}")]
    Inspect {
        pid: NonZeroU32,
        #[source]
        source: std::io::Error,
    },

    /// Termination failed and the held handle still reported a live child.
    #[error("pid {pid} could not be terminated: {source}")]
    Terminate {
        pid: NonZeroU32,
        #[source]
        source: std::io::Error,
    },

    /// Termination was accepted but the resulting exit status could not be
    /// reaped.
    #[error("pid {pid} was terminated but its exit status could not be reaped: {source}")]
    Reap {
        pid: NonZeroU32,
        #[source]
        source: std::io::Error,
    },
}

/// Why a started process was judged not to have launched.
///
/// Every variant names a live or recently-live process. `console_log` is
/// `Option` throughout because a process that died in its first moments
/// never wrote one, and that absence is itself the finding.
#[derive(Debug, thiserror::Error)]
pub enum ReadinessErr {
    /// The held process handle stopped yielding state while readiness was
    /// being decided. This is not equivalent to a live process.
    #[error("the state of pid {pid} could not be read while awaiting readiness: {source}")]
    ProcessStateUnreadable {
        pid: NonZeroU32,
        console_log: Option<PathBuf>,
        #[source]
        source: std::io::Error,
    },

    /// A game-side run wrote a verdict, and it was not the one asked for.
    ///
    /// Game-side only, and that is a property of the evidence rather than a
    /// simplification. [`GameOutcome`] has two non-fatal variants, so a run
    /// can land somewhere real that nobody asked for — a mission whose world
    /// has no game mode wired reaches
    /// [`GameOutcome::WorldLoadedNoGameMode`], which is a content bug rather
    /// than an engine failure. A Workbench's log-side verdict has no such
    /// middle: it initialized, it hit something terminal, or it has not
    /// settled. There is no Workbench counterpart to this variant because
    /// there is no Workbench state for one to describe.
    ///
    /// Both fields are [`GameOutcome`] so a Workbench verdict cannot be held
    /// up against a game-side expectation.
    #[error("pid {pid} reached {observed:?} rather than {expected:?} ({state:?})")]
    GameUnexpected {
        pid: NonZeroU32,
        state: ProcessState,
        observed: GameOutcome,
        /// What this run was asked for. A single value because each target
        /// has exactly one expected outcome.
        expected: GameOutcome,
        console_log: Option<PathBuf>,
    },

    /// A game-side run reported the outcome it was asked for and then exited
    /// before the launch could be called started.
    ///
    /// The reason a readiness check consults the process handle after
    /// reading the log rather than trusting the log alone: a log line is a
    /// claim about the past, and "it is running" is a claim about the
    /// present.
    ///
    /// Game-side only, because the same sequence is a *success* for a
    /// Workbench launched with
    /// [`exit_after_init`](crate::launch::workbench::WorkbenchOptions::exit_after_init):
    /// reporting init and then exiting is exactly what that flag asks for.
    /// One variant covering both roles would have to call that a failure.
    #[error(
        "pid {pid} reported {observed:?}, then exited (code: {code:?}) before readiness completed"
    )]
    GameExitedAfterOutcome {
        pid: NonZeroU32,
        observed: GameOutcome,
        code: Option<i32>,
        console_log: Option<PathBuf>,
    },

    /// A non-game run wrote its success marker but was no longer alive when
    /// the caller required a running service.
    #[error(
        "pid {pid} reported {milestone}, then exited (code: {code:?}) before readiness completed"
    )]
    ExitedAfterReadiness {
        pid: NonZeroU32,
        milestone: &'static str,
        code: Option<i32>,
        console_log: PathBuf,
    },

    /// The process ended before any verdict appeared.
    #[error("pid {pid} exited (code: {code:?}) before reporting any outcome")]
    ExitedEarly {
        pid: NonZeroU32,
        code: Option<i32>,
        console_log: Option<PathBuf>,
    },

    /// The budget elapsed with the log still saying nothing conclusive, and
    /// the process still running.
    ///
    /// Role-neutral: a run that never settled is the same finding whichever
    /// binary produced it. What differs by role is how long the wait should
    /// have been, and that is carried in `budget` rather than assumed — see
    /// [`ReadinessTimeout`], where the per-role measurements and the
    /// dedicated-server gap are recorded.
    ///
    /// Both durations are kept: `waited` is what actually elapsed and
    /// `budget` is what was allowed. Reporting only one leaves a reader
    /// unable to tell a launch that overran a sound budget from one whose
    /// budget was always too tight.
    #[error(
        "pid {pid} was running without a readiness result after {waited:?} (budget {budget:?})"
    )]
    TimedOut {
        pid: NonZeroU32,
        waited: Duration,
        budget: ReadinessTimeout,
        console_log: Option<PathBuf>,
    },

    /// The log reported a terminal signal.
    ///
    /// The verdict that does not need a target to interpret it, which is why
    /// it is separate from [`Self::GameUnexpected`]: a compile failure or a
    /// missing addon dependency condemns a Workbench and a game-side run
    /// alike, and neither was asked for. Carries the matched line because
    /// the line names the specific module, addon, or world that failed.
    #[error("pid {pid} logged a terminal {:?} at line {}: {}", .finding.signal, .finding.line_number, .finding.line)]
    FatalLogSignal {
        pid: NonZeroU32,
        finding: Box<LogFinding>,
        console_log: PathBuf,
    },

    /// No log belonging to this run could be found under its profile.
    #[error("no log for pid {pid} was found under '{}' ({state:?})", .profile.display())]
    LogNotFound {
        pid: NonZeroU32,
        state: ProcessState,
        profile: PathBuf,
    },

    /// The profile's log directories could not be searched completely, so an
    /// attributed log may exist even though none can be returned.
    #[error("logs for pid {pid} could not be searched beneath '{}': {source}", .profile.display())]
    LogSearchUnreadable {
        pid: NonZeroU32,
        profile: PathBuf,
        #[source]
        source: std::io::Error,
    },

    /// A log was found but could not be read.
    ///
    /// Distinct from [`Self::LogNotFound`]: the run's evidence exists and
    /// this host could not get at it, which is a fault on this side rather
    /// than a finding about the launch.
    /// The launcher itself was asked to stop while the process was still
    /// starting. Not a finding about the engine; the caller decides how to
    /// stop the run.
    #[error("asked to stop before pid {pid} reported readiness")]
    Interrupted {
        pid: NonZeroU32,
        console_log: Option<PathBuf>,
    },

    #[error("the log '{}' for pid {pid} could not be read: {source}", .path.display())]
    LogUnreadable {
        pid: NonZeroU32,
        path: PathBuf,
        #[source]
        source: std::io::Error,
    },
}

/// Everything that can go wrong taking a launch configuration to a running,
/// verified game.
#[derive(Debug, thiserror::Error)]
pub enum LaunchErr {
    #[error(transparent)]
    Preflight(#[from] PreflightErr),
    #[error(transparent)]
    Spawn(#[from] SpawnErr),
    #[error(transparent)]
    Readiness(#[from] ReadinessErr),
    #[error(transparent)]
    Stop(#[from] StopErr),
    /// Readiness failed and the mandatory failure-path cleanup failed too.
    /// Both findings are retained because the cleanup failure can leave a
    /// process running after the primary launch refusal.
    #[error("{failure}; cleanup then failed: {cleanup}")]
    Cleanup {
        failure: Box<ReadinessErr>,
        cleanup: StopErr,
    },
}
