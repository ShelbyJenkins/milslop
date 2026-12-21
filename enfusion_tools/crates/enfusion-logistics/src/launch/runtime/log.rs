//! Types for what a run wrote to its own log.
//!
//! This crate declares where a run's logs go — [`crate::launch::arguments::logging::LogsDir`],
//! [`crate::launch::arguments::session::Profile`], [`crate::launch::arguments::logging::KeepNumOfLogs`]
//! — so it is also where their contents are typed. Splitting the two would
//! put the spelling of a path in one crate and the meaning of what lands
//! there in another.
//!
//! # Scope
//!
//! The signal vocabulary and the matcher that resolves it. One enum for
//! the game side and the Workbench because one engine writes both logs,
//! and one ordered signature table because the needles overlap.
//!
//! In particular this is **not** the Workbench NET API readiness ladder
//! (scripts compiled → projects loaded → helper add-on answering). That
//! ladder is a conversation with a running Workbench over TCP and belongs to
//! whoever holds the connection. A log says what the engine reported; it
//! cannot say what the engine would answer if asked.
//!
//! # Stability
//!
//! These variants pin engine log formats, which are not anyone's published
//! contract. A format that drifts goes silently quiet rather than failing
//! loudly, so the matcher's tests pin it against verbatim captures rather
//! than retyped prose.

use std::{
    fmt,
    io::BufRead,
    num::NonZeroUsize,
    path::{Path, PathBuf},
};

use crate::launch::dedicated::config::ServerConfig;

/// A known line signature in an Enfusion log.
///
/// One enum rather than one per role: the needles collide (the
/// [`Self::UnknownApiFunc`] line contains [`Self::ApiCallFailed`]'s
/// substring), so any matcher has to resolve them against a single ordered
/// set. Splitting the vocabulary by role would mean two orderings that can
/// disagree about the same line.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub enum LogSignal {
    /// `ENGINE : CLI Params: …` — the args the process actually saw.
    ///
    /// Echoed by the game client, the dedicated server, and the Workbench
    /// alike, and the echo normalizes `-flag=value` to `-flag value`
    /// (`LAUNCH_ARGS.md` §9.2).
    CliParams,
    /// `Entities load '$….ent'` — a world finished loading. The
    /// readiness marker for a World Editor module open that loads a
    /// world; application init alone says nothing about the load.
    /// Which file carries it varies run to run (live 2026-08-16: one
    /// pass wrote it only to the session's `error.log`, the next to
    /// both logs), so the world rung scans `console.log` and its
    /// `error.log` sibling.
    WorldLoaded,
    /// `Failed to call not existing Net API function '…'`.
    UnknownApiFunc,
    /// `Net API function '…' failed. Error code: …`
    ApiCallFailed,
    /// `Addon '…' dependency '…' can't be added` — the silent
    /// project-won't-load failure, and the highest-value line in the log.
    AddonDependencyFailure,
    /// A script module could not be compiled.
    ScriptModuleCompileFailure,
    /// The engine could not initialize the requested game library.
    GamelibInitFailure,
    /// `ENGINE (F): Crashed` or `ENGINE (E): Application crashed! …` — the
    /// process faulted.
    Crashed,
    /// `CRASH REPORT : Crash reporter started!` — `CrashReporter.exe` has
    /// been spawned as a child. It inherits any listening socket and holds
    /// the port after the process itself is gone, so this line predicts an
    /// occupied endpoint on the next launch until the child is swept.
    ///
    /// Workbench-side in practice: `LAUNCH_ARGS.md` §9.1 records that
    /// force-terminating a dedicated server leaves no crash reporter behind.
    CrashReporterStarted,
    /// A script compiler error that provides context but is not terminal
    /// alone.
    ScriptError,
    /// `Workbench startup took: … ms` — application init complete.
    StartupComplete,
    /// `DEFAULT : Entered main menu.` — a game-side run reached a ready
    /// state. Fires both for a plain menu boot and for a world that loaded
    /// without a game mode.
    GameEnteredMenu,
    /// `ENGINE (E): Unable to set world file to '<path>'. File not found!`
    /// — the requested world does not resolve; the process exits.
    GameWorldNotFound,
    /// `ENGINE (E): Game addon '<GUID>' not found` — the requested addon
    /// does not resolve; the process exits.
    ///
    /// Not the same signature as [`Self::AddonDependencyFailure`], which is
    /// the Workbench's `can't be added` form and does not fire for this
    /// sequence. Observed on the dedicated server too, where a wrong working
    /// directory makes base add-on `58D0FB3206B6F859` unresolvable
    /// (`LAUNCH_ARGS.md` §9.1).
    GameAddonMissing,
    /// The engine entered the mission's playing state.
    GameMissionLoaded,
    /// Mil Slop finished validating its arenas and starting host services.
    MilSlopHostStarted,
    /// `DEFAULT (W): No GameMode present in the world, using fallback
    /// logic!` — a world loaded but carries no game mode.
    ///
    /// The engine's own direct statement of that condition, which makes it a
    /// stronger signal than [`Self::GameEnteredMenu`]: the menu line is a
    /// downstream consequence and was absent from one captured run whose
    /// world had demonstrably loaded.
    GameNoGameMode,
    /// `Required addons are ready to use.` — the dedicated server has
    /// resolved every add-on its configuration demands. The readiness
    /// marker the planning layer's acquisition path watches for
    /// (`SERVER_DOWNLOADER.md`). Mission initialization follows this line.
    ServerAddonsReady,
    /// The replication client failed to join its target.
    JoinConnectFailed,
    /// `Attempting to connect to server without any connection address
    /// specified.` — the engine parsed a join mode but received no
    /// address, which for a launch this crate composed means the argv
    /// shape itself is wrong.
    JoinAddressMissing,
    /// The engine or the scenario host rejected startup.
    GameInitFailed,
}

impl LogSignal {
    /// Existing players can appear before GAME. A local player created
    /// that early receives its controller after GAME.
    #[must_use]
    pub fn player_ready(content: &str) -> bool {
        const CREATED: &str = "### Creating player: PlayerId=";
        content.contains(CREATED)
            && content
                .split_once(Self::GAME_MISSION_LOADED_MARKER)
                .is_some_and(|(_, after)| {
                    after.lines().any(|line| {
                        line.contains(CREATED)
                            || (line.contains("Init entity ")
                                && line.contains("('SCR_PlayerController')"))
                    })
                })
    }

    pub const GAME_MISSION_LOADED_MARKER: &'static str =
        "SCR_BaseGameMode::OnGameStateChanged = GAME";
    pub const MIL_SLOP_HOST_STARTED: &'static str = "MS_HOST event=started worldId=everon";

    /// Exact dedicated-server line that proves configured add-ons are ready.
    pub const SERVER_ADDONS_READY_MARKER: &'static str = ServerConfig::ADDONS_READY_MARKER;

    /// Whether this signal means the process faulted, as opposed to
    /// failing a startup precondition. A crash leaves artifacts to
    /// preserve ([`CrashArtifacts`]) and a `CrashReporter.exe` child to
    /// sweep ([`crate::launch::runtime::host::sweep_crash_reporters`]); the other
    /// terminal signals leave neither.
    ///
    /// Deliberately the only intrinsic classification on this enum.
    /// Whether a signal is *fatal* is the watcher's per-role decision —
    /// the same line condemns one launch shape and merely informs
    /// another — so a signal-level `is_fatal` would be a second,
    /// driftable spelling of what the sessions' watch lists already
    /// state.
    #[must_use]
    pub const fn is_crash(self) -> bool {
        matches!(self, Self::Crashed | Self::CrashReporterStarted)
    }
}

/// The known signatures, in the order a matcher must probe them.
///
/// One ordered table rather than per-role sets because the needles
/// collide: the [`LogSignal::UnknownApiFunc`] line contains
/// [`LogSignal::ApiCallFailed`]'s needle, so it must be probed first and
/// matching must stop at the first hit per line. The crash needles carry
/// their surrounding punctuation because the bare words appear in
/// ordinary diagnostic prose; these forms do not. The game-client
/// needles are deliberately specific: every clean run emits baseline
/// `(E)`-tagged noise (`LAUNCH_ARGS.md` §8.6), so matching a bare
/// severity tag would false-positive on every single launch.
const SIGNATURES: &[(&str, LogSignal)] = &[
    ("(F): Crashed", LogSignal::Crashed),
    ("Application crashed!", LogSignal::Crashed),
    ("Crash reporter started!", LogSignal::CrashReporterStarted),
    ("Can't compile", LogSignal::ScriptModuleCompileFailure),
    (
        "Unable to initialize a game/gamelib",
        LogSignal::GamelibInitFailure,
    ),
    (
        "MS_HOST event=configuration_failed",
        LogSignal::GameInitFailed,
    ),
    ("MS_HOST event=server_stopped", LogSignal::GameInitFailed),
    ("SCRIPT    (E):", LogSignal::ScriptError),
    ("CLI Params:", LogSignal::CliParams),
    (
        LogSignal::MIL_SLOP_HOST_STARTED,
        LogSignal::MilSlopHostStarted,
    ),
    ("Entities load '", LogSignal::WorldLoaded),
    (
        "Failed to call not existing Net API function",
        LogSignal::UnknownApiFunc,
    ),
    ("Net API function '", LogSignal::ApiCallFailed),
    ("can't be added", LogSignal::AddonDependencyFailure),
    ("Workbench startup took:", LogSignal::StartupComplete),
    (
        "Unable to set world file to '",
        LogSignal::GameWorldNotFound,
    ),
    ("Game addon '", LogSignal::GameAddonMissing),
    ("Entered main menu.", LogSignal::GameEnteredMenu),
    (
        LogSignal::GAME_MISSION_LOADED_MARKER,
        LogSignal::GameMissionLoaded,
    ),
    (
        "No GameMode present in the world",
        LogSignal::GameNoGameMode,
    ),
    (
        LogSignal::SERVER_ADDONS_READY_MARKER,
        LogSignal::ServerAddonsReady,
    ),
    ("Unable to connect as client", LogSignal::JoinConnectFailed),
    ("Client event Disconnected (", LogSignal::JoinConnectFailed),
    (
        "Attempting to connect to server without any connection address",
        LogSignal::JoinAddressMissing,
    ),
    ("Unable to initialize the game", LogSignal::GameInitFailed),
];

/// Scan log content for the known signatures, in file order.
///
/// The server's `console.log` includes failures that stdout omits.
#[must_use]
pub fn triage(content: &str) -> Vec<LogFinding> {
    let mut findings = Vec::new();
    for (line_number, line) in (1_usize..).zip(content.lines()) {
        for (needle, signal) in SIGNATURES {
            if line.contains(needle) {
                findings.push(LogFinding {
                    signal: *signal,
                    line_number,
                    line: line.trim().to_string(),
                });
                break;
            }
        }
    }
    findings
}

/// One matched line, with enough of its context to be quoted back.
#[derive(Clone, Debug, Eq, Hash, PartialEq)]
pub struct LogFinding {
    pub signal: LogSignal,
    /// One-based, so it lines up with what an editor shows.
    pub line_number: usize,
    /// The matched line, trimmed. Retained verbatim rather than summarized:
    /// the line names the specific world, addon, or module that failed, and
    /// that detail is the whole reason to surface a finding at all.
    pub line: String,
}

/// A bounded slice of one log's lines, with the cursor for the next read.
#[derive(Clone, Debug, Eq, Hash, PartialEq)]
pub struct LogWindow {
    /// One-based number of the first line this window was asked for,
    /// echoed back so the window describes itself.
    pub from_line: NonZeroUsize,
    /// The lines read, in file order. Empty when `from_line` is past the
    /// end of the file.
    pub lines: Vec<String>,
    /// The first line number not returned — pass it back as `from_line`
    /// to continue. Unchanged from `from_line` on an empty window, so a
    /// caller polling a growing file re-reads from the same place.
    pub next_line: NonZeroUsize,
    /// Whether the read consumed the file as it existed at read time. A
    /// still-running engine may append after this answer.
    pub at_end: bool,
}

/// Read at most `max_lines` lines of `path` starting at `from_line`.
///
/// Line numbers are one-based, so a [`LogFinding::line_number`] can be
/// passed straight in to read around a finding. The [`LogWindow::next_line`]
/// cursor makes repeated calls a bounded tail of a growing log: an empty
/// window with [`LogWindow::at_end`] means "no new lines yet", not "gone".
///
/// # Errors
///
/// Whatever opening or reading the file returns, including
/// [`std::io::ErrorKind::InvalidData`] for content that is not UTF-8 —
/// a minidump is evidence, but it is not lines.
pub fn read_window(
    path: &Path,
    from_line: NonZeroUsize,
    max_lines: NonZeroUsize,
) -> std::io::Result<LogWindow> {
    LogWindow::read_from(
        std::io::BufReader::new(std::fs::File::open(path)?),
        from_line,
        max_lines,
    )
}

impl LogWindow {
    /// Read a physical line window from an already opened log or captured log contents.
    pub fn read_from(
        reader: impl BufRead,
        from_line: NonZeroUsize,
        max_lines: NonZeroUsize,
    ) -> std::io::Result<Self> {
        let mut source = reader.lines();
        for _ in 1..from_line.get() {
            match source.next() {
                Some(line) => drop(line?),
                None => {
                    return Ok(Self {
                        from_line,
                        lines: Vec::new(),
                        next_line: from_line,
                        at_end: true,
                    });
                }
            }
        }
        let mut lines = Vec::new();
        while lines.len() < max_lines.get() {
            match source.next() {
                Some(line) => lines.push(line?),
                None => break,
            }
        }
        // A full window has to peek once more to learn whether the file
        // continues; an error there is still content beyond the window.
        let at_end = lines.len() < max_lines.get() || source.next().is_none();
        let next_line = from_line.checked_add(lines.len()).ok_or_else(|| {
            std::io::Error::new(
                std::io::ErrorKind::InvalidInput,
                "the requested line window exceeds the largest representable line number",
            )
        })?;
        Ok(Self {
            from_line,
            lines,
            next_line,
            at_end,
        })
    }
}

/// The triage of one file a session-level scan looked at.
#[derive(Clone, Debug, Eq, Hash, PartialEq)]
pub enum ArtifactScan {
    /// The file was read; the findings may legitimately be empty.
    Scanned(Vec<LogFinding>),
    /// The file does not exist. Normal for `error.log` early in a run,
    /// so absence is an answer rather than an error.
    Missing,
    /// The file exists but could not be read; the failure is reported,
    /// never dropped.
    Unreadable { message: String },
}

/// One file's triage within a session-level scan.
#[derive(Clone, Debug, Eq, Hash, PartialEq)]
pub struct ArtifactFindings {
    pub path: PathBuf,
    pub scan: ArtifactScan,
}

/// Triage a session's `console.log` and its sibling `error.log`, in
/// that order.
///
/// Which file carries a signal varies run to run — the World Editor's
/// world-loaded line landed once in `error.log` alone and once in both
/// (live 2026-08-16) — so a question asked of one file has to be asked
/// of both. This is the one place that knows it; callers consume the
/// answer instead of re-learning the lesson.
#[must_use]
pub fn session_findings(console_log: &Path) -> Vec<ArtifactFindings> {
    let error_log = console_log
        .parent()
        .map(|session_dir| session_dir.join("error.log"));
    [Some(console_log.to_path_buf()), error_log]
        .into_iter()
        .flatten()
        .map(|path| ArtifactFindings {
            scan: scan_artifact(&path),
            path,
        })
        .collect()
}

fn scan_artifact(path: &Path) -> ArtifactScan {
    match std::fs::read_to_string(path) {
        Ok(content) => ArtifactScan::Scanned(triage(&content)),
        Err(source) if source.kind() == std::io::ErrorKind::NotFound => ArtifactScan::Missing,
        Err(source) => ArtifactScan::Unreadable {
            message: source.to_string(),
        },
    }
}

/// One process session beneath an explicitly selected profile.
///
/// Named for the run rather than for the Workbench, because the layout is not
/// the Workbench's. `LAUNCH_ARGS.md` §9.3 established live that `-profile
/// <ROOT>` on the dedicated server produces the same parent-sibling shape the
/// game client's default profile has — `<ROOT>/profile/` beside
/// `<ROOT>/logs/logs_<yyyy-MM-dd>_<HH-mm-ss>/` — so one type covers all three
/// roles.
///
/// Sessions are chronological by directory name, but the newest entry is not
/// the active process: a caller has to correlate the complete set rather than
/// assume the last one is live.
#[derive(Clone, Debug, Eq, Hash, PartialEq)]
pub struct SessionLog {
    /// The profile whose sibling `logs` directory was enumerated.
    profile_dir: PathBuf,
    /// The exact `logs_<timestamp>` directory for this process launch.
    session_dir: PathBuf,
    /// The `console.log` containing the echoed command line.
    console_log: PathBuf,
}

/// Why a profile could not be swept for session logs.
#[derive(Clone, Debug, Eq, PartialEq, thiserror::Error)]
pub enum SessionSweepErr {
    /// Neither candidate `logs` root exists. A profile that has hosted a
    /// run has one — beside it or beneath it — so the likeliest cause is
    /// the wrong path, and reporting an empty sweep would hide that.
    #[error(
        "no logs directory exists beneath or beside the profile at {profile}; a profile that \
         has hosted a run has one, so this is probably not a profile directory"
    )]
    NoLogsRoot { profile: PathBuf },

    /// A candidate logs root exists but could not be completely read.
    /// Returning a partial history would make unreadable sessions look
    /// absent, so the path and failure remain explicit.
    #[error("logs root '{}' could not be read completely: {message}", .path.display())]
    RootUnreadable { path: PathBuf, message: String },
}

impl SessionLog {
    /// The profile whose log roots were enumerated.
    #[must_use]
    pub fn profile_dir(&self) -> &Path {
        &self.profile_dir
    }

    /// The exact session directory discovered beneath a supported log root.
    #[must_use]
    pub fn session_dir(&self) -> &Path {
        &self.session_dir
    }

    /// This session's `console.log` path.
    #[must_use]
    pub fn console_log(&self) -> &Path {
        &self.console_log
    }

    /// Every session beneath one profile, oldest first.
    ///
    /// Both live layouts are probed, the same two [`crate::launch`]'s own
    /// attribution reads: a profile handed as `<ROOT>` has `logs` beside
    /// `profile`, one handed as the profile itself has it one level up
    /// (`LAUNCH_ARGS.md` §9.3). A session directory without a
    /// `console.log` is still a session — [`Self::inspect`] reports the
    /// missing file as unreadable evidence rather than pretending the
    /// launch never happened.
    ///
    /// # Errors
    ///
    /// [`SessionSweepErr::NoLogsRoot`] when no candidate root exists at
    /// all, or [`SessionSweepErr::RootUnreadable`] when an existing root
    /// cannot be enumerated completely. An existing, readable root with no
    /// sessions yet is an empty sweep, not an error.
    pub fn enumerate(profile_dir: &Path) -> Result<Vec<Self>, SessionSweepErr> {
        let mut roots = vec![profile_dir.join("logs")];
        if let Some(parent) = profile_dir.parent() {
            roots.push(parent.join("logs"));
        }
        let mut existing = Vec::new();
        for root in roots {
            match std::fs::metadata(&root) {
                Ok(metadata) if metadata.is_dir() => existing.push(root),
                Ok(_) => {
                    return Err(SessionSweepErr::RootUnreadable {
                        path: root,
                        message: "the logs root is not a directory".to_string(),
                    });
                }
                Err(source) if source.kind() == std::io::ErrorKind::NotFound => {}
                Err(source) => {
                    return Err(SessionSweepErr::RootUnreadable {
                        path: root,
                        message: source.to_string(),
                    });
                }
            }
        }
        if existing.is_empty() {
            return Err(SessionSweepErr::NoLogsRoot {
                profile: profile_dir.to_path_buf(),
            });
        }

        let mut sessions = Vec::new();
        for root in existing {
            let entries =
                std::fs::read_dir(&root).map_err(|source| SessionSweepErr::RootUnreadable {
                    path: root.clone(),
                    message: source.to_string(),
                })?;
            for entry in entries {
                let entry = entry.map_err(|source| SessionSweepErr::RootUnreadable {
                    path: root.clone(),
                    message: source.to_string(),
                })?;
                let session_dir = entry.path();
                let is_session = entry
                    .file_type()
                    .map_err(|source| SessionSweepErr::RootUnreadable {
                        path: session_dir.clone(),
                        message: source.to_string(),
                    })?
                    .is_dir()
                    && session_dir
                        .file_name()
                        .and_then(|name| name.to_str())
                        .is_some_and(|name| name.starts_with("logs_"));
                if is_session {
                    sessions.push(Self {
                        profile_dir: profile_dir.to_path_buf(),
                        console_log: session_dir.join("console.log"),
                        session_dir,
                    });
                }
            }
        }
        // Directory names embed the timestamp, so name order is time
        // order; oldest first reads as a history.
        sessions.sort_by(|left, right| {
            left.session_dir
                .file_name()
                .cmp(&right.session_dir.file_name())
        });
        Ok(sessions)
    }

    /// Every crash-relevant file this session currently has on disk,
    /// session directory first, each directory's entries name-sorted.
    ///
    /// The read-only counterpart of [`CrashArtifacts::preserve`], which
    /// consumes this same enumeration — what an inventory reports and
    /// what preservation copies cannot drift apart. Nothing is copied,
    /// read, or created here.
    ///
    /// # Errors
    ///
    /// When either source directory cannot be enumerated completely. A file
    /// that disappears between enumeration and its metadata read remains in
    /// the result with [`SessionArtifact::bytes`] set to `None`.
    pub fn artifacts(&self) -> std::io::Result<Vec<SessionArtifact>> {
        let mut artifacts = Vec::new();
        for (origin, directory) in [
            (ArtifactOrigin::Session, self.session_dir.as_path()),
            (ArtifactOrigin::ProfileRoot, self.profile_dir.as_path()),
        ] {
            artifacts.extend(
                artifacts_in(directory)?
                    .into_iter()
                    .map(|path| SessionArtifact {
                        origin,
                        bytes: std::fs::metadata(&path).ok().map(|metadata| metadata.len()),
                        path,
                    }),
            );
        }
        Ok(artifacts)
    }

    /// Triage this session's `console.log` and sibling `error.log` —
    /// [`session_findings`] addressed by session instead of by path.
    #[must_use]
    pub fn findings(&self) -> Vec<ArtifactFindings> {
        session_findings(&self.console_log)
    }

    /// Read and parse this session without discarding an unreadable entry.
    #[must_use]
    pub fn inspect(&self) -> SessionLogInspection {
        let contents = match std::fs::read_to_string(&self.console_log) {
            Ok(content) => SessionLogContents::Parsed(CliParamsReport::parse(&content)),
            Err(source) => SessionLogContents::Unreadable {
                message: source.to_string(),
            },
        };
        SessionLogInspection {
            log: self.clone(),
            contents,
        }
    }
}

/// A tracked value from the engine's command-line echo.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub enum CliParamsField {
    Gproj,
    Profile,
    LaunchId,
}

/// A condition that prevents one command-line value from being unambiguous.
///
/// Each of these is a reason to answer "cannot say" rather than to guess. A
/// repeated `-profile` is the clearest case: which one the engine honors is
/// not derivable from the echo, and picking either would be a claim.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub enum CliParamsIssue {
    UnterminatedQuote,
    MissingValue { field: CliParamsField },
    EmptyValue { field: CliParamsField },
    RepeatedValue { field: CliParamsField },
}

/// One parser finding attributed to its exact `console.log` line.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub struct CliParamsFinding {
    /// One-based line number within `console.log`.
    pub line_number: usize,
    /// The ambiguity or malformed input found on the line.
    pub issue: CliParamsIssue,
}

/// One `ENGINE : CLI Params:` record, preserving every candidate value.
///
/// Every field is a `Vec` on purpose: more than one `-profile` or `-gproj` is
/// intentionally ambiguous, and collapsing to a single value would hide the
/// ambiguity rather than report it.
///
/// The echo is not a verbatim copy of what was passed. `LAUNCH_ARGS.md` §9.2
/// records that it normalizes `-flag=value` into `-flag value`, on the
/// dedicated server and the game client alike, so anything reading these
/// values back must accept either separator.
#[derive(Clone, Eq, PartialEq)]
pub struct CliParamsInvocation {
    /// One-based line number within `console.log`.
    pub line_number: usize,
    /// The command-line text following `CLI Params:`.
    raw: String,
    /// Parsed arguments in their original order, with grouping quotes
    /// removed.
    arguments: Vec<String>,
    /// Every `-gproj` value.
    pub gproj: Vec<PathBuf>,
    /// Every `-profile` value. Names and paths remain verbatim strings.
    pub profile: Vec<String>,
    /// Every `-ductLaunchId` value.
    pub launch_ids: Vec<String>,
}

impl CliParamsInvocation {
    /// The command-line text following `CLI Params:` exactly as the engine
    /// echoed it.
    ///
    /// This may contain plaintext credentials. Prefer
    /// [`Self::redacted_arguments`] for diagnostics and reports.
    #[must_use]
    pub fn raw(&self) -> &str {
        &self.raw
    }

    /// Parsed arguments in their original order.
    ///
    /// This may contain plaintext credentials. Prefer
    /// [`Self::redacted_arguments`] for diagnostics and reports.
    #[must_use]
    pub fn raw_arguments(&self) -> &[String] {
        &self.arguments
    }

    /// Parsed arguments with credential values replaced by `<redacted>`.
    #[must_use]
    pub fn redacted_arguments(&self) -> Vec<String> {
        crate::launch::markers::redact_sensitive_args(&self.arguments)
    }
}

impl fmt::Debug for CliParamsInvocation {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        formatter
            .debug_struct("CliParamsInvocation")
            .field("line_number", &self.line_number)
            .field("raw", &"<redacted; call raw() explicitly>")
            .field("arguments", &self.redacted_arguments())
            .field("gproj", &self.gproj)
            .field("profile", &self.profile)
            .field("launch_ids", &self.launch_ids)
            .finish()
    }
}

/// Every command-line echo and parser finding from one `console.log`.
#[derive(Clone, Debug, Default, Eq, PartialEq)]
pub struct CliParamsReport {
    /// Parsed records in file order.
    pub invocations: Vec<CliParamsInvocation>,
    /// Findings from every parsed record in file order.
    pub findings: Vec<CliParamsFinding>,
}

/// Parsed command-line evidence, or the per-session read failure.
///
/// A session whose log could not be read is not a session with no evidence,
/// and the two must not render the same way.
#[derive(Clone, Debug, Eq, PartialEq)]
pub enum SessionLogContents {
    Parsed(CliParamsReport),
    Unreadable { message: String },
}

/// Inspection result for one enumerated session log.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct SessionLogInspection {
    /// The exact profile and session paths inspected.
    pub log: SessionLog,
    /// Parsed evidence, or the reason this one file could not be read.
    pub contents: SessionLogContents,
}

impl SessionLogInspection {
    /// Enumerate and inspect every session beneath one profile, oldest
    /// first.
    ///
    /// # Errors
    ///
    /// [`SessionSweepErr::NoLogsRoot`] when the profile has no logs root
    /// at all — see [`SessionLog::enumerate`].
    pub fn sweep(profile_dir: &Path) -> Result<Vec<Self>, SessionSweepErr> {
        SessionLog::enumerate(profile_dir)
            .map(|logs| logs.into_iter().map(|log| log.inspect()).collect())
    }
}

impl CliParamsInvocation {
    fn parse(line_number: usize, raw: &str) -> (Self, Vec<CliParamsFinding>) {
        let (arguments, unterminated_quote) = Self::arguments(raw);
        let mut invocation = Self {
            line_number,
            raw: raw.trim().to_string(),
            arguments: arguments.clone(),
            gproj: Vec::new(),
            profile: Vec::new(),
            launch_ids: Vec::new(),
        };
        let mut findings = Vec::new();
        if unterminated_quote {
            findings.push(CliParamsFinding {
                line_number,
                issue: CliParamsIssue::UnterminatedQuote,
            });
        }

        let mut arguments_iter = arguments.iter().peekable();
        while let Some(argument) = arguments_iter.next() {
            let (flag, inline_value) = match argument.split_once('=') {
                Some((flag, value)) => (flag, Some(value)),
                None => (argument.as_str(), None),
            };
            let field = if flag.eq_ignore_ascii_case("-gproj") {
                Some(CliParamsField::Gproj)
            } else if flag.eq_ignore_ascii_case("-profile") {
                Some(CliParamsField::Profile)
            } else if flag.eq_ignore_ascii_case("-ductLaunchId") {
                Some(CliParamsField::LaunchId)
            } else {
                None
            };
            if let Some(field) = field {
                // The echo normalizes `-flag=value` into `-flag value`
                // (`LAUNCH_ARGS.md` §9.2), but a reader accepts either
                // separator rather than betting on the normalization.
                let value = inline_value.or_else(|| {
                    let next = arguments_iter
                        .peek()
                        .copied()
                        .map(String::as_str)
                        .filter(|value| !value.starts_with('-'));
                    if next.is_some() {
                        arguments_iter.next();
                    }
                    next
                });
                invocation.record(field, value, line_number, &mut findings);
            }
        }

        (invocation, findings)
    }

    /// Tokenize one echoed command line.
    ///
    /// Deliberately **not** [`crate::launch::markers::parse_command_line`]:
    /// the echo is the engine's normalized re-print of arguments it already
    /// parsed, not a Windows command line, so grouping quotes toggle and
    /// nothing else — applying `CommandLineToArgvW`'s backslash rules here
    /// would mangle every Windows path in the line.
    fn arguments(raw: &str) -> (Vec<String>, bool) {
        let mut arguments = Vec::new();
        let mut argument = String::new();
        let mut argument_started = false;
        let mut quoted = false;

        for character in raw.trim().chars() {
            match character {
                '"' => {
                    quoted = !quoted;
                    argument_started = true;
                }
                character if character.is_whitespace() && !quoted => {
                    if argument_started {
                        arguments.push(std::mem::take(&mut argument));
                        argument_started = false;
                    }
                }
                _ => {
                    argument.push(character);
                    argument_started = true;
                }
            }
        }
        if argument_started {
            arguments.push(argument);
        }

        (arguments, quoted)
    }

    fn record(
        &mut self,
        field: CliParamsField,
        value: Option<&str>,
        line_number: usize,
        findings: &mut Vec<CliParamsFinding>,
    ) {
        let Some(value) = value else {
            findings.push(CliParamsFinding {
                line_number,
                issue: CliParamsIssue::MissingValue { field },
            });
            return;
        };
        if value.is_empty() {
            findings.push(CliParamsFinding {
                line_number,
                issue: CliParamsIssue::EmptyValue { field },
            });
            return;
        }
        let occupied = match field {
            CliParamsField::Gproj => !self.gproj.is_empty(),
            CliParamsField::Profile => !self.profile.is_empty(),
            CliParamsField::LaunchId => !self.launch_ids.is_empty(),
        };
        if occupied {
            findings.push(CliParamsFinding {
                line_number,
                issue: CliParamsIssue::RepeatedValue { field },
            });
        }
        match field {
            CliParamsField::Gproj => self.gproj.push(PathBuf::from(value)),
            CliParamsField::Profile => self.profile.push(value.to_string()),
            CliParamsField::LaunchId => self.launch_ids.push(value.to_string()),
        }
    }
}

impl CliParamsReport {
    /// Parse every `ENGINE : CLI Params:` record in file order.
    #[must_use]
    pub fn parse(content: &str) -> Self {
        let mut report = Self::default();
        for (line_number, line) in (1_usize..).zip(content.lines()) {
            let Some((prefix, raw)) = line.split_once("CLI Params:") else {
                continue;
            };
            if !is_engine_cli_prefix(prefix) {
                continue;
            }
            let (invocation, findings) = CliParamsInvocation::parse(line_number, raw);
            report.invocations.push(invocation);
            report.findings.extend(findings);
        }
        report
    }
}

/// The captured engine record is either `ENGINE :` or a single timestamp
/// followed by `ENGINE :`. Requiring that complete preamble prevents a script
/// message containing the word `ENGINE` from impersonating argv evidence.
fn is_engine_cli_prefix(prefix: &str) -> bool {
    let mut fields = prefix.split_whitespace().rev();
    fields.next() == Some(":")
        && fields.next() == Some("ENGINE")
        && fields.next().is_none_or(|timestamp| {
            fields.next().is_none()
                && timestamp.bytes().filter(|byte| *byte == b':').count() == 2
                && timestamp
                    .bytes()
                    .all(|byte| byte.is_ascii_digit() || matches!(byte, b':' | b'.'))
        })
}

/// Files worth keeping from a faulted run. A crash is diagnosed from the
/// combination, not from any one of them: `console.log` for what the run
/// did, `crash.log` and `error.log` for the fault itself, `script.log`
/// for a compile diagnostic, and the minidump for a debugger.
const CRASH_ARTIFACT_NAMES: &[&str] = &["console.log", "crash.log", "error.log", "script.log"];
const MINIDUMP_EXTENSION: &str = "mdmp";

/// Which of a session's two directories an artifact was found in.
///
/// The engine writes the per-launch logs under `logs_<timestamp>/` but
/// leaves the minidump and `crash.log` beside the profile, where every
/// session under that profile shares them. Provenance travels with the
/// artifact so a profile-root file is never mistaken for evidence that
/// belongs to this launch alone.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub enum ArtifactOrigin {
    Session,
    ProfileRoot,
}

/// One crash-relevant file found by [`SessionLog::artifacts`].
#[derive(Clone, Debug, Eq, Hash, PartialEq)]
pub struct SessionArtifact {
    pub origin: ArtifactOrigin,
    pub path: PathBuf,
    /// Size at enumeration time. `None` when the file could not be
    /// statted between listing and metadata read — a racing engine or
    /// crash reporter still owns these files.
    pub bytes: Option<u64>,
}

/// One artifact that was found but could not be copied.
#[derive(Clone, Debug, Eq, Hash, PartialEq)]
pub struct UnpreservedArtifact {
    pub source: PathBuf,
    pub message: String,
}

/// Crash evidence copied out of a profile before that profile stops existing.
///
/// A managed launch puts its profile in a scratch directory, so the only
/// record of a fault is destroyed along with the run that produced it.
/// Preservation is best effort per file: a minidump still held open by the
/// crash reporter must not cost the caller the logs that copied cleanly,
/// which is why both outcomes are carried side by side.
#[derive(Clone, Debug, Default, Eq, Hash, PartialEq)]
pub struct CrashArtifacts {
    /// Directory the copies were written to. Absent when nothing was found,
    /// because an empty directory is worse than no directory.
    pub destination: Option<PathBuf>,
    pub preserved: Vec<PathBuf>,
    pub unpreserved: Vec<UnpreservedArtifact>,
}

impl CrashArtifacts {
    /// Copy `session`'s crash artifacts into a subdirectory of
    /// `destination_root` named after the session.
    ///
    /// Both the session directory and the profile root are scanned: the
    /// engine writes `console.log` per launch under `logs_<timestamp>/`
    /// but leaves the minidump and `crash.log` beside the profile.
    /// Profile-root artifacts land under a `profile/` subdirectory so a
    /// same-named file cannot overwrite its session counterpart.
    ///
    /// Preservation is deliberately a call the caller makes, not a side
    /// effect of a session: this crate never deletes a profile, so the
    /// caller who is about to is the one who has to preserve first.
    ///
    /// # Errors
    ///
    /// When source enumeration is incomplete, the session path has no final
    /// directory name, the destination root cannot be created, or the
    /// per-session destination already exists (preservation never merges with
    /// or overwrites earlier evidence). Individual files that fail during
    /// copying are reported in [`Self::unpreserved`] instead.
    pub fn preserve(session: &SessionLog, destination_root: &Path) -> std::io::Result<Self> {
        let session_name = session.session_dir.file_name().ok_or_else(|| {
            std::io::Error::new(
                std::io::ErrorKind::InvalidInput,
                format!(
                    "session directory '{}' has no final directory name",
                    session.session_dir.display()
                ),
            )
        })?;
        let destination = destination_root.join(session_name);

        let found = session.artifacts()?;
        if found.is_empty() {
            return Ok(Self::default());
        }

        std::fs::create_dir_all(destination_root)?;
        std::fs::create_dir(&destination)?;
        let mut preserved = Vec::new();
        let mut unpreserved = Vec::new();
        for artifact in found {
            let into = match artifact.origin {
                ArtifactOrigin::Session => destination.clone(),
                ArtifactOrigin::ProfileRoot => destination.join("profile"),
            };
            let source = artifact.path;
            let file_name = source.file_name().ok_or_else(|| {
                std::io::Error::new(
                    std::io::ErrorKind::InvalidData,
                    format!("artifact path '{}' has no file name", source.display()),
                )
            })?;
            let target = into.join(file_name);
            let copied = std::fs::create_dir_all(&into).and_then(|()| copy_new(&source, &target));
            match copied {
                Ok(()) => preserved.push(target),
                Err(error) => unpreserved.push(UnpreservedArtifact {
                    source,
                    message: error.to_string(),
                }),
            }
        }
        Ok(Self {
            destination: Some(destination),
            preserved,
            unpreserved,
        })
    }
}

/// Copy one artifact without replacing a destination entry that appeared
/// after the per-session directory was created.
fn copy_new(source: &Path, target: &Path) -> std::io::Result<()> {
    let mut source = std::fs::File::open(source)?;
    let mut target = std::fs::OpenOptions::new()
        .write(true)
        .create_new(true)
        .open(target)?;
    std::io::copy(&mut source, &mut target).map(|_| ())
}

/// The crash-relevant files directly inside one directory, name-sorted.
fn artifacts_in(directory: &Path) -> std::io::Result<Vec<PathBuf>> {
    let mut artifacts = Vec::new();
    for entry in std::fs::read_dir(directory)? {
        let entry = entry?;
        // Do not follow a symlink named like a crash artifact: preservation
        // is allowed to copy evidence from the selected profile, not an
        // arbitrary file a link points at.
        if !entry.file_type()?.is_file() {
            continue;
        }
        let path = entry.path();
        let is_artifact = {
            let named = path
                .file_name()
                .and_then(|name| name.to_str())
                .is_some_and(|name| {
                    CRASH_ARTIFACT_NAMES
                        .iter()
                        .any(|artifact| name.eq_ignore_ascii_case(artifact))
                });
            named
                || path
                    .extension()
                    .and_then(|extension| extension.to_str())
                    .is_some_and(|extension| extension.eq_ignore_ascii_case(MINIDUMP_EXTENSION))
        };
        if is_artifact {
            artifacts.push(path);
        }
    }
    artifacts.sort();
    Ok(artifacts)
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    clippy::indexing_slicing,
    reason = "log tests use fail-fast extraction and fixed-vector indexing as assertion oracles"
)]
mod tests {
    use super::*;

    /// Verbatim captures from the 2026-08-12 live passes
    /// (`LAUNCH_ARGS.md` §8.5, §9) and the acquisition run
    /// (`SERVER_DOWNLOADER.md`). The needles pin engine log formats that
    /// are nobody's published contract; a drifted needle goes silently
    /// quiet, so the fixtures stay verbatim rather than retyped.
    #[test]
    fn triage_matches_the_captured_signatures_in_order() {
        let content = "\
17:13:43.156 ENGINE      : CLI Params: -noSplash -noThrow -addons 58D0FB3206B6F859\n\
16:54:44.101 ENGINE      : Entities load 'worlds/MainMenuWorld/MainMenuWorld.ent'\n\
16:54:45.020 DEFAULT  (W): No GameMode present in the world, using fallback logic!\n\
16:54:45.813 DEFAULT     : Entered main menu.\n\
17:13:58.332 SCRIPT      : SCR_BaseGameMode::OnGameStateChanged = GAME\n\
17:22:53.486 ENGINE   (E): Unable to set world file to 'worlds/DoesNotExist.ent'. File not found!\n\
16:45:55.661 ENGINE   (E): Game addon '58D0FB3206B6F859' not found\n\
09:14:38.000 ENGINE      : Workbench startup took: 4801 ms\n\
02:01:00.000 ENGINE   (E): Addon 'A' dependency 'B' can't be added\n\
10:00:00.000 DEFAULT     : Required addons are ready to use.\n\
22:40:40.569 ENGINE   (E): Unable to initialize the game\n";
        let signals: Vec<LogSignal> = triage(content)
            .into_iter()
            .map(|finding| finding.signal)
            .collect();
        assert_eq!(
            signals,
            [
                LogSignal::CliParams,
                LogSignal::WorldLoaded,
                LogSignal::GameNoGameMode,
                LogSignal::GameEnteredMenu,
                LogSignal::GameMissionLoaded,
                LogSignal::GameWorldNotFound,
                LogSignal::GameAddonMissing,
                LogSignal::StartupComplete,
                LogSignal::AddonDependencyFailure,
                LogSignal::ServerAddonsReady,
                LogSignal::GameInitFailed,
            ]
        );
    }

    #[test]
    fn colliding_needles_resolve_by_table_order_one_hit_per_line() {
        // The UnknownApiFunc line contains ApiCallFailed's needle.
        let content = "12:00:00 ENGINE (E): Failed to call not existing Net API function 'Bogus'\n";
        let findings = triage(content);
        assert_eq!(
            findings.len(),
            1,
            "matching stops at the first hit per line"
        );
        assert_eq!(findings[0].signal, LogSignal::UnknownApiFunc);
        assert_eq!(findings[0].line_number, 1);
    }

    #[test]
    fn baseline_error_noise_matches_nothing() {
        // `LAUNCH_ARGS.md` §8.6: every clean run emits `(E)`-tagged noise.
        let content = "\
16:54:44 GUI      (E): Unknown class 'SCR_WidgetExportRuleRoot' at offset 12\n\
16:54:44 ENTITY   (E): GenericEntity component Hierarchy cannot be combined with component Hierarchy\n\
16:54:44 PATHFINDING(E): Incorrect tile position calculated for idx: 4\n";
        assert!(
            triage(content).is_empty(),
            "a matcher keyed on the bare severity tag would false-positive every run"
        );
    }

    /// A verbatim-shaped echo parses into its values, and every
    /// ambiguity survives as a finding instead of a guess.
    #[test]
    fn cli_params_parse_preserves_values_and_reports_every_ambiguity() {
        let content = "\
09:14:32.133 ENGINE       : CLI Params: -gproj \"C:/Mods/My Project/Test.gproj\" -profile C:/Profiles/Test -ductLaunchId launch-1 -adminPassword admin-secret -wbBackendLogin operator backend-secret\n\
09:14:33.000 SCRIPT       : CLI Params: not an engine echo\n\
10:00:00.000 ENGINE       : CLI Params: -profile a -profile b -gproj -ductLaunchId \"\n";
        let report = CliParamsReport::parse(content);

        assert_eq!(
            report.invocations.len(),
            2,
            "only ENGINE echoes are records"
        );
        let first = &report.invocations[0];
        assert_eq!(first.line_number, 1);
        assert_eq!(
            first.gproj,
            [PathBuf::from("C:/Mods/My Project/Test.gproj")]
        );
        assert_eq!(first.profile, ["C:/Profiles/Test"]);
        assert_eq!(first.launch_ids, ["launch-1"]);
        let redacted = first.redacted_arguments();
        assert!(
            !redacted
                .iter()
                .any(|argument| argument == "admin-secret" || argument == "backend-secret")
        );
        assert_eq!(
            redacted
                .iter()
                .filter(|argument| *argument == "<redacted>")
                .count(),
            2,
            "both credential values are redacted: {redacted:?}"
        );
        let debug = format!("{first:?}");
        assert!(
            !debug.contains("admin-secret") && !debug.contains("backend-secret"),
            "the default diagnostic view is safe"
        );

        let second = &report.invocations[1];
        assert_eq!(second.line_number, 3);
        assert_eq!(
            second.profile,
            ["a", "b"],
            "every candidate is preserved; collapsing would hide the ambiguity"
        );
        assert!(
            second.gproj.is_empty(),
            "-gproj followed by a flag has no value"
        );
        let issues: Vec<CliParamsIssue> = report
            .findings
            .iter()
            .map(|finding| finding.issue)
            .collect();
        assert!(issues.contains(&CliParamsIssue::RepeatedValue {
            field: CliParamsField::Profile
        }));
        assert!(issues.contains(&CliParamsIssue::MissingValue {
            field: CliParamsField::Gproj
        }));
        assert!(issues.contains(&CliParamsIssue::UnterminatedQuote));
    }

    #[test]
    fn the_sweep_reads_both_layouts_and_reports_unreadable_sessions() {
        let temp = tempfile::tempdir().expect("temp dir");
        // Parent-sibling layout: <ROOT>/profile beside <ROOT>/logs.
        let profile = temp.path().join("profile");
        std::fs::create_dir_all(&profile).expect("profile dir");
        let sibling = temp.path().join("logs").join("logs_2026-08-15_10-00-00");
        std::fs::create_dir_all(&sibling).expect("session dir");
        std::fs::write(
            sibling.join("console.log"),
            "ENGINE : CLI Params: -ductLaunchId tok-a\n",
        )
        .expect("write log");
        // Child layout: a logs directory beneath the profile itself, with
        // a session whose console.log is unreadable (a directory by that
        // name), which must survive as its own answer.
        let child = profile.join("logs").join("logs_2026-08-15_11-00-00");
        std::fs::create_dir_all(child.join("console.log")).expect("console.log as dir");

        let inspections = SessionLogInspection::sweep(&profile).expect("the sweep runs");
        assert_eq!(inspections.len(), 2, "both layouts contribute sessions");
        assert!(
            matches!(&inspections[0].contents, SessionLogContents::Parsed(report)
                if report.invocations[0].launch_ids == ["tok-a"]),
            "oldest first, parsed: {:?}",
            inspections[0].contents
        );
        assert!(
            matches!(
                &inspections[1].contents,
                SessionLogContents::Unreadable { .. }
            ),
            "an unreadable log is reported, never dropped"
        );

        // The candidate roots are the profile's own logs and its parent's
        // sibling logs; a profile whose neighborhood has neither refuses.
        let rootless = temp.path().join("none").join("profile");
        assert_eq!(
            SessionLog::enumerate(&rootless),
            Err(SessionSweepErr::NoLogsRoot { profile: rootless }),
            "a profile with no logs root at all is refused, not an empty sweep"
        );
    }

    #[test]
    fn crash_artifacts_preserve_from_both_directories_without_collision() {
        let temp = tempfile::tempdir().expect("temp dir");
        let profile_dir = temp.path().join("profile");
        let session_dir = temp.path().join("logs").join("logs_2026-08-15_12-00-00");
        std::fs::create_dir_all(&profile_dir).expect("profile dir");
        std::fs::create_dir_all(&session_dir).expect("session dir");
        std::fs::write(session_dir.join("console.log"), "session side").expect("write");
        std::fs::write(session_dir.join("crash.log"), "fault").expect("write");
        std::fs::write(session_dir.join("ignored.txt"), "not an artifact").expect("write");
        std::fs::write(profile_dir.join("core.mdmp"), "minidump").expect("write");
        std::fs::write(profile_dir.join("error.log"), "profile side").expect("write");

        let session = SessionLog {
            profile_dir,
            console_log: session_dir.join("console.log"),
            session_dir,
        };
        let destination_root = temp.path().join("kept");
        let artifacts =
            CrashArtifacts::preserve(&session, &destination_root).expect("preservation runs");

        let destination = artifacts.destination.expect("artifacts were found");
        assert_eq!(
            destination,
            destination_root.join("logs_2026-08-15_12-00-00")
        );
        assert!(
            artifacts.unpreserved.is_empty(),
            "{:?}",
            artifacts.unpreserved
        );
        assert!(destination.join("console.log").is_file());
        assert!(destination.join("crash.log").is_file());
        assert!(
            destination.join("profile").join("core.mdmp").is_file()
                && destination.join("profile").join("error.log").is_file(),
            "profile-root artifacts land under profile/ so names cannot collide"
        );
        assert!(
            !destination.join("ignored.txt").exists(),
            "only the crash artifact names and minidumps are preserved"
        );

        std::fs::write(destination.join("console.log"), "kept evidence")
            .expect("replace the preserved copy inside the test fixture");
        let collision = CrashArtifacts::preserve(&session, &destination_root)
            .expect_err("preservation never merges with an existing evidence directory");
        assert_eq!(collision.kind(), std::io::ErrorKind::AlreadyExists);
        assert_eq!(
            std::fs::read_to_string(destination.join("console.log")).expect("read kept evidence"),
            "kept evidence",
            "a retry cannot overwrite evidence already preserved"
        );

        // A session with nothing to keep produces no directory at all.
        let empty_session_dir = temp.path().join("logs").join("logs_2026-08-15_13-00-00");
        std::fs::create_dir_all(&empty_session_dir).expect("empty session");
        let empty_profile_dir = temp.path().join("empty-profile");
        std::fs::create_dir_all(&empty_profile_dir).expect("empty profile");
        let empty = CrashArtifacts::preserve(
            &SessionLog {
                profile_dir: empty_profile_dir,
                console_log: empty_session_dir.join("console.log"),
                session_dir: empty_session_dir,
            },
            &destination_root,
        )
        .expect("preservation runs");
        assert_eq!(
            empty.destination, None,
            "an empty directory is worse than none"
        );
    }

    #[test]
    fn the_inventory_reports_both_directories_with_provenance_and_size() {
        let temp = tempfile::tempdir().expect("temp dir");
        let profile_dir = temp.path().join("profile");
        let session_dir = temp.path().join("logs").join("logs_2026-08-16_09-00-00");
        std::fs::create_dir_all(&profile_dir).expect("profile dir");
        std::fs::create_dir_all(&session_dir).expect("session dir");
        std::fs::write(session_dir.join("console.log"), "session side").expect("write");
        std::fs::write(session_dir.join("crash.log"), "fault").expect("write");
        std::fs::write(session_dir.join("ignored.txt"), "not an artifact").expect("write");
        std::fs::write(profile_dir.join("core.mdmp"), "minidump").expect("write");

        let session = SessionLog {
            profile_dir,
            console_log: session_dir.join("console.log"),
            session_dir,
        };
        let artifacts = session.artifacts().expect("artifact inventory is readable");
        let listed: Vec<(ArtifactOrigin, Option<&str>, Option<u64>)> = artifacts
            .iter()
            .map(|artifact| {
                (
                    artifact.origin,
                    artifact.path.file_name().and_then(|name| name.to_str()),
                    artifact.bytes,
                )
            })
            .collect();
        assert_eq!(
            listed,
            [
                (ArtifactOrigin::Session, Some("console.log"), Some(12)),
                (ArtifactOrigin::Session, Some("crash.log"), Some(5)),
                (ArtifactOrigin::ProfileRoot, Some("core.mdmp"), Some(8)),
            ],
            "session directory first, provenance and size carried, non-artifacts absent"
        );
    }

    #[test]
    fn the_window_read_is_bounded_and_its_cursor_tails_a_growing_file() {
        let temp = tempfile::tempdir().expect("temp dir");
        let path = temp.path().join("console.log");
        std::fs::write(&path, "one\r\ntwo\r\nthree\nfour\n").expect("write");
        let two = NonZeroUsize::new(2).expect("nonzero");

        let window = read_window(&path, two, two).expect("the read runs");
        assert_eq!(
            window.lines,
            ["two", "three"],
            "one-based; CRLF and LF both end lines"
        );
        assert_eq!(window.next_line.get(), 4);
        assert!(!window.at_end, "a line remains beyond the full window");

        let tail = read_window(&path, window.next_line, two).expect("the read runs");
        assert_eq!(tail.lines, ["four"]);
        assert!(tail.at_end);
        assert_eq!(tail.next_line.get(), 5);

        // Past the end: an empty window that holds its place, so a
        // poller re-reads from the same cursor once the engine appends.
        let quiet = read_window(&path, tail.next_line, two).expect("the read runs");
        assert_eq!(quiet.lines, Vec::<String>::new());
        assert_eq!(quiet.next_line, tail.next_line);
        assert!(quiet.at_end);

        let mut content = std::fs::read(&path).expect("read back");
        content.extend_from_slice(b"five\n");
        std::fs::write(&path, content).expect("append");
        let grown = read_window(&path, quiet.next_line, two).expect("the read runs");
        assert_eq!(
            grown.lines,
            ["five"],
            "the held cursor picks up appended lines"
        );
    }

    #[test]
    fn the_window_read_refuses_missing_files_and_content_that_is_not_lines() {
        let temp = tempfile::tempdir().expect("temp dir");
        let absent = read_window(
            &temp.path().join("none.log"),
            NonZeroUsize::MIN,
            NonZeroUsize::MIN,
        )
        .expect_err("a missing file is an error, not an empty window");
        assert_eq!(absent.kind(), std::io::ErrorKind::NotFound);

        let binary = temp.path().join("core.mdmp");
        std::fs::write(&binary, [0xFF, 0xFE, 0x00, 0x9C]).expect("write");
        let undecodable = read_window(&binary, NonZeroUsize::MIN, NonZeroUsize::MIN)
            .expect_err("a minidump is evidence, not lines");
        assert_eq!(undecodable.kind(), std::io::ErrorKind::InvalidData);
    }

    #[test]
    fn session_findings_scan_console_and_sibling_error_and_report_absence() {
        let temp = tempfile::tempdir().expect("temp dir");
        let session_dir = temp.path().join("logs_2026-08-16_10-00-00");
        std::fs::create_dir_all(&session_dir).expect("session dir");
        let console_log = session_dir.join("console.log");
        std::fs::write(
            &console_log,
            "09:14:38.000 ENGINE : Workbench startup took: 4801 ms\n",
        )
        .expect("write");

        let scans = session_findings(&console_log);
        assert_eq!(
            scans.len(),
            2,
            "console.log and its sibling error.log, in that order"
        );
        assert!(
            matches!(&scans[0].scan, ArtifactScan::Scanned(findings)
                if findings.iter().any(|finding| finding.signal == LogSignal::StartupComplete)),
            "console findings: {:?}",
            scans[0]
        );
        assert_eq!(scans[1].path, session_dir.join("error.log"));
        assert_eq!(
            scans[1].scan,
            ArtifactScan::Missing,
            "an absent error.log is an answer, not an error"
        );

        // Live 2026-08-16: the world-loaded line landed in error.log
        // alone on one run, so the session-level scan must find it there.
        std::fs::write(
            session_dir.join("error.log"),
            "16:54:44.101 ENGINE : Entities load 'worlds/MainMenuWorld/MainMenuWorld.ent'\n",
        )
        .expect("write");
        let scans = session_findings(&console_log);
        assert!(
            matches!(&scans[1].scan, ArtifactScan::Scanned(findings)
                if findings.iter().any(|finding| finding.signal == LogSignal::WorldLoaded)),
            "error findings: {:?}",
            scans[1]
        );

        let opaque = temp.path().join("logs_2026-08-16_11-00-00");
        std::fs::create_dir_all(opaque.join("console.log")).expect("console.log as dir");
        let scans = session_findings(&opaque.join("console.log"));
        assert!(
            matches!(&scans[0].scan, ArtifactScan::Unreadable { .. }),
            "an unreadable file is reported, never dropped: {:?}",
            scans[0]
        );
    }
}
