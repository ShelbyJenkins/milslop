//! enfusion-logistics - Host reads
//! ===============================
//!
//! The read side of [`crate::launch::runtime::process`]: the process table, other
//! processes' command lines, and the TCP listener table, plus the one
//! host *write* a stop request needs (posting `WM_CLOSE`). Everything
//! here answers "what is on this machine right now"; nothing here
//! decides anything — classification and policy stay with the callers.
//!
//! # Attribution, never authority
//!
//! A command line read out of a live process is evidence anyone could
//! have typed. It labels a run and finds the log it wrote; it never
//! decides whether this program may control that process. Control is
//! decided solely by holding a handle taken at spawn.
//!
//! # Failing loudly
//!
//! Every read returns `io::Result` and refuses rather than degrades: an
//! unreadable process table is not an empty machine, and on non-Windows
//! hosts these reads answer `Unsupported` instead of pretending nothing
//! is running. The one exception is per-process argv evidence, which is
//! legitimately absent (an elevated process, or one that exited between
//! reads) and is carried as an `Option` rather than failing the whole
//! snapshot.

use std::{
    collections::BTreeMap,
    fmt, io,
    net::SocketAddrV4,
    num::{NonZeroU16, NonZeroU32},
    path::{Path, PathBuf},
};

use std::time::Duration;

use crate::launch::{
    markers::{EffectiveProfile, EffectiveSettings, LaunchMarkers},
    outcome::StopOutcome,
    runtime::process::{GameProcessKind, LiveProcess, PortHolder, TcpListenerEntry},
    workbench::endpoint,
};

/// What one engine process's own command line says about it.
///
/// One value rather than loose fields so that markers without a command
/// line cannot exist: everything here was parsed from the same string,
/// read through the same pinned handle.
#[derive(Clone, Eq, Hash, PartialEq)]
pub struct ArgvEvidence {
    /// The command line exactly as the process's PEB holds it.
    ///
    /// Kept private because it can contain credentials. Callers that
    /// genuinely need the raw OS evidence must opt into
    /// [`Self::command_line`]; diagnostics should use
    /// [`Self::redacted_arguments`].
    pub(crate) command_line: String,
    /// The duct markers parsed out of it.
    pub markers: LaunchMarkers,
    /// The profile the command line commits the process to.
    pub profile: EffectiveProfile,
    /// The settings source the command line commits the process to —
    /// what decides where its endpoint ports come from.
    pub settings: EffectiveSettings,
}

impl ArgvEvidence {
    fn from_command_line(command_line: String) -> Self {
        Self {
            markers: LaunchMarkers::from_command_line(&command_line),
            profile: EffectiveProfile::from_command_line(&command_line),
            settings: EffectiveSettings::from_command_line(&command_line),
            command_line,
        }
    }

    /// The command line exactly as the process's PEB holds it.
    ///
    /// This may contain plaintext credentials passed to engine flags such
    /// as `-adminPassword` or `-wbBackendLogin`. Prefer
    /// [`Self::redacted_arguments`] for logs, user interfaces, and reports.
    #[must_use]
    pub fn command_line(&self) -> &str {
        &self.command_line
    }

    /// Parsed arguments with credential values replaced by `<redacted>`.
    #[must_use]
    pub fn redacted_arguments(&self) -> Vec<String> {
        let arguments = crate::launch::markers::parse_command_line(&self.command_line);
        crate::launch::markers::redact_sensitive_args(&arguments)
    }

    /// The absolute `.gproj` path from an unambiguous `-gproj` argument.
    #[must_use]
    pub fn project_path(&self) -> Option<PathBuf> {
        let arguments = crate::launch::markers::parse_command_line(&self.command_line);
        let values = crate::launch::markers::flag_values(&arguments, "-gproj");
        let [Some(path)] = values.as_slice() else {
            return None;
        };
        let path = Path::new(path);
        (path.is_absolute()
            && path
                .extension()
                .is_some_and(|ext| ext.eq_ignore_ascii_case("gproj")))
        .then(|| path.to_path_buf())
    }

    /// The absolute directory from an unambiguous `-logsDir` argument. The
    /// session writes its log files directly into it.
    #[must_use]
    pub fn logs_dir(&self) -> Option<PathBuf> {
        let arguments = crate::launch::markers::parse_command_line(&self.command_line);
        let values = crate::launch::markers::flag_values(&arguments, "-logsDir");
        let [Some(path)] = values.as_slice() else {
            return None;
        };
        let path = Path::new(path);
        path.is_absolute().then(|| path.to_path_buf())
    }
}

impl fmt::Debug for ArgvEvidence {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        formatter
            .debug_struct("ArgvEvidence")
            .field("command_line", &self.redacted_arguments())
            .field("markers", &self.markers)
            .field("profile", &self.profile)
            .field("settings", &self.settings)
            .finish()
    }
}

/// One process this crate recognizes, with whatever its own argv proves.
#[derive(Clone, Debug, Eq, Hash, PartialEq)]
pub struct EngineProcess {
    /// The process-table row.
    pub process: LiveProcess,
    /// Argv evidence, absent when it could not be read — the process may
    /// not be openable (elevated, another user's), may have exited
    /// between the snapshot and the read, or may have been replaced by a
    /// pid recycle (the read re-verifies the image and refuses on a
    /// mismatch). Absent is "cannot say", never "no markers". Crash
    /// reporters carry no evidence by construction: their command line
    /// is `--input @stdin` and their identity is their parent link.
    pub evidence: Option<ArgvEvidence>,
}

/// Every process on the host, with its parent link.
///
/// # Errors
///
/// An unreadable or partially-read table is an error, never a short
/// list — a caller deciding whether something already occupies a
/// resource must be able to tell "nothing is running" from "cannot
/// look". `Unsupported` off Windows.
pub fn live_processes() -> io::Result<Vec<LiveProcess>> {
    platform::live_processes()
}

/// Every listening TCP socket on the host, IPv4 rows then IPv6 rows.
///
/// # Errors
///
/// Same contract as [`live_processes`]: unreadable is loud, and
/// `Unsupported` off Windows.
pub fn tcp_listeners() -> io::Result<Vec<TcpListenerEntry>> {
    platform::tcp_listeners()
}

/// Find the process owning an established IPv4 connection on Windows.
///
/// The tuple is ordered `local`, then `remote`. To identify a local peer,
/// look up the reverse tuple.
/// Answers `None` when no established row reports a nonzero owner.
pub fn ipv4_tcp_connection_owner(
    local: SocketAddrV4,
    remote: SocketAddrV4,
) -> io::Result<Option<NonZeroU32>> {
    platform::ipv4_tcp_connection_owner(local, remote)
}

/// Every recognized engine-side process and crash reporter with whatever argv evidence its
/// own memory yields. Sorted by pid so repeated reads compare.
///
/// # Errors
///
/// Only the process-table read can fail (see [`live_processes`]);
/// missing per-process evidence is carried, not fatal.
pub fn engine_processes() -> io::Result<Vec<EngineProcess>> {
    let mut recognized: Vec<EngineProcess> = live_processes()?
        .into_iter()
        .filter(|process| {
            process.game_kind().is_some() || process.is_workbench() || process.is_crash_reporter()
        })
        .map(|process| {
            let evidence = if process.is_crash_reporter() {
                None
            } else {
                platform::verified_command_line(process.pid, &process.image)
                    .map(ArgvEvidence::from_command_line)
            };
            EngineProcess { process, evidence }
        })
        .collect();
    recognized.sort_by_key(|entry| entry.process.pid);
    Ok(recognized)
}

/// Check the forced settings named by a Workbench against the managed launch
/// convention for explicit script reload on this port.
pub fn workbench_uses_managed_manual_reload(pid: NonZeroU32, port: NonZeroU16) -> io::Result<bool> {
    let Some(proof) = engine_processes()?
        .into_iter()
        .find(|entry| entry.process.pid == pid && entry.process.is_workbench())
        .and_then(|entry| entry.evidence)
    else {
        return Ok(false);
    };
    let (EffectiveProfile::Explicit(profile), EffectiveSettings::File(settings), Some(launch)) =
        (proof.profile, proof.settings, proof.markers.launch_id)
    else {
        return Ok(false);
    };
    let profile = Path::new(&profile);
    let settings = Path::new(&settings);
    if !profile.is_absolute() || !settings.is_absolute() {
        return Ok(false);
    }
    let expected = endpoint::settings_file_path(profile, &launch);
    if expected.canonicalize()? != settings.canonicalize()? {
        return Ok(false);
    }
    let values = endpoint::workbench_section_values(&std::fs::read_to_string(settings)?);
    Ok(
        values.get("AutoRebuildScripts").map(String::as_str) == Some("0")
            && endpoint::ports_from_settings(&values)
                .is_ok_and(|ports| ports.net_api == Some(port)),
    )
}

/// Who holds `port` on a loopback-reachable interface, or `None` when no
/// listener row names it — the port is not TCP-bound there at all.
///
/// The wiring decision — which launches, if any, refuse on which held
/// ports — is deliberately not made here or anywhere in this crate yet;
/// this is the diagnosis a caller builds that policy on.
///
/// # Errors
///
/// Either host read failing is an error, not an [`PortHolder::Unattributed`]
/// answer: "cannot look" and "looked, and the row names no owner" are
/// different findings and the caller may only refuse correctly if it can
/// tell them apart.
pub fn diagnose_port(port: NonZeroU16) -> io::Result<Option<PortHolder>> {
    let listeners = tcp_listeners()?;
    let processes = live_processes()?;
    Ok(classify_port_holder(port, &listeners, &processes))
}

/// Classify who holds `port` from snapshots already in hand.
///
/// The pure half of [`diagnose_port`], separated so the classification —
/// the part with actual decisions in it — is testable without a live
/// host table.
#[must_use]
pub fn classify_port_holder(
    port: NonZeroU16,
    listeners: &[TcpListenerEntry],
    processes: &[LiveProcess],
) -> Option<PortHolder> {
    let row = listeners
        .iter()
        .find(|row| row.port == port && row.loopback_reachable)?;
    let Some(owner_pid) = row.pid else {
        return Some(PortHolder::Unattributed);
    };
    let Some(owner) = processes.iter().find(|process| process.pid == owner_pid) else {
        // The registered owner is gone; the socket survives through a
        // child that inherited the handle. The reporters the dead owner
        // spawned are the only identifiable candidates.
        let crash_reporters = processes
            .iter()
            .filter(|process| process.parent_pid == Some(owner_pid) && process.is_crash_reporter())
            .map(|process| process.pid)
            .collect();
        return Some(PortHolder::DeadOwner {
            owner_pid,
            crash_reporters,
        });
    };
    if owner.is_workbench() {
        return Some(PortHolder::Workbench { pid: owner_pid });
    }
    if owner.is_crash_reporter() {
        return Some(PortHolder::CrashReporter {
            pid: owner_pid,
            parent_pid: owner.parent_pid,
        });
    }
    Some(PortHolder::Other {
        pid: owner_pid,
        image: owner.image.clone(),
    })
}

/// The endpoint configuration an **unmanaged** Workbench launch would get.
///
/// These are the per-user registry values a launch without `-forcesettings`
/// reads. `None` per feature when disabled — including when the whole
/// key is absent, which is a machine whose Workbench never had the
/// feature switched on, not an error.
///
/// Read-only by design. This crate never writes the registry: a
/// launch's settings ship per instance in a generated `-forcesettings`
/// file, and a machine-defaults write would be its only machine-global
/// mutation — rejected as disproportionate to two checkboxes in the
/// Workbench options dialog.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub struct WorkbenchMachineDefaults {
    /// NET API port an unmanaged launch would bind, `None` when off.
    pub net_api: Option<NonZeroU16>,
    /// LSP port an unmanaged launch would bind, `None` when off.
    pub lsp: Option<NonZeroU16>,
}

/// Read [`WorkbenchMachineDefaults`] from the per-user registry.
///
/// The values follow the same convention as a settings file — only
/// `"1"` enables, an enabled feature with no port value sits on the
/// engine default (5775 / 5776).
///
/// # Errors
///
/// An unreadable registry is loud, `Unsupported` off Windows, and an
/// enabled feature whose port value does not parse is an error rather
/// than a guess — an unmanaged launch *would* bind somewhere, and
/// reporting a fabricated port would misattribute it.
pub fn workbench_machine_defaults() -> io::Result<WorkbenchMachineDefaults> {
    let mut values = BTreeMap::new();
    for key in ["NetAPI_Enabled", "NetAPI_Port", "LSP_Enabled", "LSP_Port"] {
        if let Some(value) = platform::workbench_registry_value(key)? {
            values.insert(key.to_string(), value);
        }
    }
    let ports = endpoint::ports_from_settings(&values).map_err(io::Error::other)?;
    Ok(WorkbenchMachineDefaults {
        net_api: ports.net_api,
        lsp: ports.lsp,
    })
}

/// Where one Workbench process's expected endpoint configuration was
/// read from.
#[derive(Clone, Debug, Eq, Hash, PartialEq)]
pub enum EndpointSource {
    /// The process's own `-forcesettings` file — which the engine also
    /// rewrites in place with its effective settings, so this file is
    /// the instance's settings truth in both directions.
    ManagedFile(PathBuf),
    /// No `-forcesettings`: the machine's registry defaults apply.
    Registry,
    /// The claim itself could not be read — unreadable argv, or an
    /// ambiguous `-forcesettings`.
    Unknown,
}

/// Why an endpoint's expected configuration could not be determined.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub enum EndpointUnknown {
    /// The process's argv could not be read, so nothing is known about
    /// its settings source.
    ArgvUnreadable,
    /// `-forcesettings` was present but did not yield exactly one file.
    SettingsClaimAmbiguous,
    /// The named settings file could not be read from here — missing,
    /// unreadable, or spelled relative to a working directory this
    /// process cannot know.
    SettingsFileUnreadable,
    /// The settings enabled a feature but its port value is unreadable.
    PortUnreadable,
}

/// One endpoint feature's attribution on one Workbench process.
///
/// "Serving" and "not serving" are statements joining two independent
/// evidence sources: what the instance's settings commit it to, and
/// what the listener table shows this pid actually holding. Neither
/// alone is the answer — a listener row without the config cannot name
/// *which* feature it serves, and config without the row is a promise,
/// not a port.
#[derive(Clone, Debug, Eq, Hash, PartialEq)]
pub enum EndpointAttribution {
    /// Configured off.
    Disabled,
    /// Configured on this port, and the process holds a
    /// loopback-reachable listener on it.
    Serving { port: NonZeroU16 },
    /// Configured on this port, but no matching listener row — still
    /// booting, failed to bind, or lost the port race.
    NotServing { port: NonZeroU16 },
    /// The expected configuration could not be determined. Never
    /// collapsed into [`Self::Disabled`]: "cannot say" is not "off".
    Unknown { reason: EndpointUnknown },
}

/// One Workbench process's endpoint attribution.
#[derive(Clone, Debug, Eq, Hash, PartialEq)]
pub struct WorkbenchEndpointStatus {
    pub pid: NonZeroU32,
    pub source: EndpointSource,
    pub net_api: EndpointAttribution,
    pub lsp: EndpointAttribution,
}

/// Attribute every live Workbench's NET API and LSP endpoints.
///
/// Joins the process table, each Workbench's own argv, its settings
/// truth (the `-forcesettings` file it named, or the machine's registry
/// defaults), and the TCP listener table.
///
/// # Errors
///
/// The machine-level reads — process table, listener table, registry —
/// fail loudly ([`live_processes`]' contract). Per-process evidence
/// failures are carried as [`EndpointAttribution::Unknown`] instead:
/// one unreadable Workbench must not blind the status to the others.
pub fn workbench_endpoint_status() -> io::Result<Vec<WorkbenchEndpointStatus>> {
    let processes = engine_processes()?;
    Ok(workbench_endpoints_for(&processes)?
        .map(|(_, endpoint)| endpoint)
        .collect())
}

/// Attribute listeners to Workbenches in the supplied process snapshot.
/// Each result retains the row whose argv supplied its endpoint settings.
pub fn workbench_endpoints_for(
    processes: &[EngineProcess],
) -> io::Result<impl Iterator<Item = (&EngineProcess, WorkbenchEndpointStatus)>> {
    let listeners = tcp_listeners()?;
    let needs_registry = processes.iter().any(|process| {
        process.process.is_workbench()
            && matches!(
                process.evidence.as_ref().map(|evidence| &evidence.settings),
                Some(EffectiveSettings::EngineRegistry)
            )
    });
    let defaults = if needs_registry {
        workbench_machine_defaults()?
    } else {
        WorkbenchMachineDefaults {
            net_api: None,
            lsp: None,
        }
    };
    Ok(processes
        .iter()
        .filter(|process| process.process.is_workbench())
        .map(move |process| {
            let content = process
                .evidence
                .as_ref()
                .and_then(|evidence| match &evidence.settings {
                    EffectiveSettings::File(path) if Path::new(path).is_absolute() => {
                        std::fs::read_to_string(path).ok()
                    }
                    EffectiveSettings::EngineRegistry
                    | EffectiveSettings::File(_)
                    | EffectiveSettings::Indeterminate => None,
                });
            let endpoint =
                classify_workbench_endpoints(process, content.as_deref(), &defaults, &listeners);
            (process, endpoint)
        }))
}

/// Classify one Workbench's endpoints from evidence already in hand.
///
/// The pure half of [`workbench_endpoint_status`], separated exactly
/// like [`classify_port_holder`] so the decisions are testable without
/// a live host. `settings_content` is the named `-forcesettings` file's
/// content when the argv named one this host could read.
#[must_use]
pub fn classify_workbench_endpoints(
    process: &EngineProcess,
    settings_content: Option<&str>,
    defaults: &WorkbenchMachineDefaults,
    listeners: &[TcpListenerEntry],
) -> WorkbenchEndpointStatus {
    let pid = process.process.pid;
    let unknown = |source: EndpointSource, reason: EndpointUnknown| WorkbenchEndpointStatus {
        pid,
        source,
        net_api: EndpointAttribution::Unknown { reason },
        lsp: EndpointAttribution::Unknown { reason },
    };
    let attribute = |port: Option<NonZeroU16>| {
        port.map_or(EndpointAttribution::Disabled, |port| {
            let serving = listeners
                .iter()
                .any(|row| row.pid == Some(pid) && row.port == port && row.loopback_reachable);
            if serving {
                EndpointAttribution::Serving { port }
            } else {
                EndpointAttribution::NotServing { port }
            }
        })
    };

    let Some(evidence) = &process.evidence else {
        return unknown(EndpointSource::Unknown, EndpointUnknown::ArgvUnreadable);
    };
    match &evidence.settings {
        EffectiveSettings::Indeterminate => unknown(
            EndpointSource::Unknown,
            EndpointUnknown::SettingsClaimAmbiguous,
        ),
        EffectiveSettings::File(path) => {
            let source = EndpointSource::ManagedFile(PathBuf::from(path));
            let Some(content) = settings_content else {
                return unknown(source, EndpointUnknown::SettingsFileUnreadable);
            };
            let values = endpoint::workbench_section_values(content);
            match endpoint::ports_from_settings(&values) {
                Err(_) => unknown(source, EndpointUnknown::PortUnreadable),
                Ok(ports) => WorkbenchEndpointStatus {
                    pid,
                    source,
                    net_api: attribute(ports.net_api),
                    lsp: attribute(ports.lsp),
                },
            }
        }
        EffectiveSettings::EngineRegistry => WorkbenchEndpointStatus {
            pid,
            source: EndpointSource::Registry,
            net_api: attribute(defaults.net_api),
            lsp: attribute(defaults.lsp),
        },
    }
}

/// Why an emergency by-pid stop was refused or failed.
///
/// The refusals are the point: this is the one place the crate acts on
/// a process it did not spawn, and every arm that is not a stop is a
/// guard against acting on the wrong one.
#[derive(Debug, thiserror::Error)]
pub enum StopByPidErr {
    /// No handle could be opened — the pid does not exist, or this
    /// user may not open it.
    #[error("no process with pid {pid} could be opened: {source}")]
    Unopenable {
        pid: NonZeroU32,
        #[source]
        source: io::Error,
    },
    /// The handle opened but the image could not be read through it,
    /// so the verification cannot run — and without it, neither does
    /// the stop.
    #[error("the image of pid {pid} could not be read through its own handle")]
    ImageUnreadable { pid: NonZeroU32 },
    /// The pid is real but is not an engine process. Refused by
    /// design: this stop ends only what this crate could have
    /// launched, and anything else is the operating system's business.
    #[error(
        "pid {pid} is running '{image}', which is not an engine process; this stop ends only \
         the engine images and their crash reporters"
    )]
    NotEngine { pid: NonZeroU32, image: String },
    /// The pid still names an engine process, but not the exact game-side
    /// role selected by the caller. The pinned handle is left untouched.
    #[error(
        "pid {pid} is running '{image}', not the requested '{expected}' game process; refusing to stop it"
    )]
    UnexpectedGameImage {
        pid: NonZeroU32,
        expected: &'static str,
        image: String,
    },
    /// Termination itself failed after the verification passed.
    #[error("terminating pid {pid} ('{image}') failed: {source}")]
    TerminateFailed {
        pid: NonZeroU32,
        image: String,
        #[source]
        source: io::Error,
    },
    /// Waiting through the verified process handle failed, so neither an
    /// exit nor a still-running process may be claimed.
    #[error("waiting for pid {pid} ('{image}') failed: {source}")]
    WaitFailed {
        pid: NonZeroU32,
        image: String,
        #[source]
        source: io::Error,
    },
    /// Windows accepted termination, but the pinned process handle did not
    /// signal exit inside the bounded reap wait.
    #[error("pid {pid} ('{image}') did not signal exit within {waited:?} after termination")]
    TerminateTimedOut {
        pid: NonZeroU32,
        image: String,
        waited: Duration,
    },
    /// Off Windows there is neither an engine process nor a handle to
    /// pin one with.
    #[error("the emergency stop is available only on Windows")]
    Unsupported,
}

/// What an emergency stop did, with the identity it verified first.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct EmergencyStop {
    pub pid: NonZeroU32,
    /// The image read back through the pinned handle before anything
    /// was sent — the proof the stop hit an engine process.
    pub image: String,
    pub outcome: StopOutcome,
}

/// Emergency stop of an engine process by pid — the escape hatch for a
/// run nothing holds a spawn handle to.
///
/// Authority here is *earned by verification*, not assumed from the
/// number: a handle is opened by pid, the image is read back **through
/// that pinned handle**, and only when it names one of the engine
/// images ([`crate::launch::runtime::process`]: client, dedicated server, Workbench) or
/// their `CrashReporter.exe` does anything get sent — through the same
/// handle, which pins the process object so the pid cannot be recycled
/// mid-act. A pid that names anything else is refused, not stopped:
/// ending arbitrary processes is the operating system's job.
///
/// `grace: Some(d)` asks the process's windows to close and waits up
/// to `d` before terminating — the same polite ending a settling
/// session applies; `None` terminates outright.
///
/// # Errors
///
/// See [`StopByPidErr`]; every arm that is not a stop is a refusal or
/// a loud failure, never a silent no-op.
#[cfg_attr(
    not(windows),
    expect(
        clippy::missing_const_for_fn,
        reason = "the public cross-platform function mirrors the Windows implementation, which performs host I/O and cannot be const"
    )
)]
pub fn stop_engine_pid(
    pid: NonZeroU32,
    grace: Option<Duration>,
) -> Result<EmergencyStop, StopByPidErr> {
    platform::stop_engine_pid(pid, grace)
}

/// Emergency stop of one exact Workbench process by pid.
///
/// The process is pinned by handle, then its image is read through that
/// handle and required to equal [`crate::launch::runtime::process::WORKBENCH_IMAGE`] before
/// the close request or termination. A game client, dedicated server, crash
/// reporter, or arbitrary process is refused rather than acted on.
///
/// `grace: Some(d)` posts a close request and waits up to `d` before
/// terminating. `None` terminates the verified Workbench process outright.
///
/// # Errors
///
/// See [`StopByPidErr`]. An image mismatch proves that the pid was not a
/// Workbench process and was not acted on.
#[cfg_attr(
    not(windows),
    expect(
        clippy::missing_const_for_fn,
        reason = "the public cross-platform function mirrors the Windows implementation, which performs host I/O and cannot be const"
    )
)]
pub fn stop_workbench_pid(
    pid: NonZeroU32,
    grace: Option<Duration>,
) -> Result<EmergencyStop, StopByPidErr> {
    platform::stop_workbench_pid(pid, grace)
}

/// Escalating emergency stop for one exact game-side role.
///
/// The process is pinned by handle, its image is re-read through that handle,
/// and a role mismatch is refused before a close request or termination is
/// attempted. The graceful window uses the launcher's settled stop policy and
/// escalates to termination when the process remains alive.
///
/// # Errors
///
/// See [`StopByPidErr`]. In particular, [`StopByPidErr::UnexpectedGameImage`]
/// proves that the pid resolved to a different engine role and was not acted
/// on.
pub fn stop_game_pid(
    pid: NonZeroU32,
    expected: GameProcessKind,
) -> Result<EmergencyStop, StopByPidErr> {
    platform::stop_game_pid(pid, expected)
}

/// Opaque creation-time identity for a live process, keyed by pid.
///
/// `None` on any failure — creation time is an identity aid, not a
/// condition that should fail an operation that would otherwise
/// proceed. The value is meaningful only compared against another value
/// captured the same way; it is what [`sweep_crash_reporters`] accepts
/// to reject a reporter older than the parent it is attributed to.
/// Capture it right after a spawn, while the pid is still pinned by the
/// spawn handle.
#[must_use]
pub fn process_creation_time(pid: NonZeroU32) -> Option<u64> {
    platform::process_creation_time(pid)
}

/// Observe one Windows process through a handle pinned to its creation time.
#[cfg(windows)]
#[derive(Debug)]
pub struct ProcessExitWatch(platform::ProcessExitWatch, NonZeroU32);

#[cfg(windows)]
impl ProcessExitWatch {
    /// Retain query and synchronization access to the exact running process.
    pub fn attach(pid: NonZeroU32, created: u64) -> io::Result<Self> {
        platform::ProcessExitWatch::attach(pid, created).map(|watch| Self(watch, pid))
    }

    /// Post a window close request to the pinned process on this desktop.
    #[must_use]
    pub fn request_close(&self) -> bool {
        close_windows(self.1)
    }

    /// Poll the retained process. `None` means its handle has yet to signal.
    pub fn exit_code(&self) -> io::Result<Option<i32>> {
        self.0.exit_code()
    }
}

/// One crash reporter a sweep proved ended.
#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub struct SweptReporter {
    pub pid: NonZeroU32,
    /// [`StopOutcome::ForceKilled`] when this sweep ended it,
    /// [`StopOutcome::AlreadyExited`] when the pinned handle found it
    /// already gone. Either way the socket it inherited is released,
    /// which is what the caller wanted.
    pub outcome: StopOutcome,
}

/// A crash reporter that survived a sweep, with the reason.
#[derive(Clone, Debug, Eq, Hash, PartialEq)]
pub struct UnsweptCrashReporter {
    pub pid: NonZeroU32,
    pub message: String,
}

/// What terminating one parent's crash reporters achieved.
#[derive(Clone, Debug, Default, Eq, PartialEq)]
pub struct CrashReporterSweep {
    /// Reporters proved ended; any port they held is free.
    pub swept: Vec<SweptReporter>,
    /// Reporters still alive. One that vanished between the snapshot
    /// and the open lands here with the OS error and is harmless; one
    /// refused on access rights is still holding its port.
    pub survived: Vec<UnsweptCrashReporter>,
}

impl CrashReporterSweep {
    #[must_use]
    pub const fn found_any(&self) -> bool {
        !self.swept.is_empty() || !self.survived.is_empty()
    }
}

/// Terminate every live `CrashReporter.exe` whose recorded creator is
/// `parent` — the remedy for the inherited socket that outlives a
/// crashed engine process (see [`crate::launch::runtime::process::PortHolder`]).
///
/// `parent_creation_time`, when known, leaves out a reporter older than
/// the process it is attributed to: a dead pid can be reused, and the
/// kernel never revalidates the parent link, so without the guard a
/// long-lived reporter belonging to an unrelated process that once held
/// `parent`'s pid would be killed. Capture the value at spawn with
/// [`process_creation_time`]. A reporter whose pid was recycled before it
/// could be opened is left out too, so `survived` names only `parent`'s
/// own reporters.
///
/// Each reporter is ended with the same discipline as
/// [`stop_engine_pid`], but narrower: a handle is pinned, the exit
/// state is read first (an exited process keeps its kernel object — and
/// its creation time — while any handle is open, and its image is no
/// longer queryable, so any identity conclusion drawn before the exit
/// check is drawn about a zombie), then the image must still name
/// `CrashReporter.exe` through that handle, and termination goes
/// through the same handle.
///
/// # Errors
///
/// An unreadable process table ([`live_processes`]' contract).
/// Per-reporter failures are carried in
/// [`CrashReporterSweep::survived`] instead — one stubborn reporter
/// must not hide the others' outcomes.
pub fn sweep_crash_reporters(
    parent: NonZeroU32,
    parent_creation_time: Option<u64>,
) -> io::Result<CrashReporterSweep> {
    let mut sweep = CrashReporterSweep::default();
    for process in live_processes()? {
        if process.parent_pid != Some(parent) || !process.is_crash_reporter() {
            continue;
        }
        match platform::sweep_reporter(process.pid, parent_creation_time) {
            Ok(Some(outcome)) => sweep.swept.push(SweptReporter {
                pid: process.pid,
                outcome,
            }),
            Ok(None) => {}
            Err(message) => sweep.survived.push(UnsweptCrashReporter {
                pid: process.pid,
                message,
            }),
        }
    }
    Ok(sweep)
}

/// Ask every top-level window owned by `pid` to close, by posting
/// `WM_CLOSE`.
///
/// A **request**: `true` only means at least one window accepted the
/// message — not that the process exited, and not that it ever will.
/// `LAUNCH_ARGS.md` §8.2 measured the game client accepting `WM_CLOSE`
/// from its main menu and still running 12 s later, so any stop built on
/// this polls for exit and escalates. `false` when `pid` owns no
/// top-level window or when every post failed. Windows-only, like the
/// graceful-stop path that calls it: off Windows no close request
/// exists, and the stop escalates without waiting for one.
#[cfg(windows)]
pub(crate) fn close_windows(pid: NonZeroU32) -> bool {
    platform::close_windows(pid)
}

#[cfg(windows)]
mod platform {
    use std::{
        io,
        mem::size_of,
        net::{Ipv4Addr, Ipv6Addr, SocketAddrV4},
        num::{NonZeroU16, NonZeroU32},
        os::windows::io::{AsHandle, AsRawHandle, FromRawHandle, OwnedHandle},
        ptr,
        time::Duration,
    };

    use windows_sys::{
        Wdk::System::Threading::{NtQueryInformationProcess, ProcessBasicInformation},
        Win32::{
            Foundation::{
                ERROR_FILE_NOT_FOUND, ERROR_INSUFFICIENT_BUFFER, ERROR_NO_MORE_FILES, FILETIME,
                HANDLE, HWND, INVALID_HANDLE_VALUE, LPARAM, NO_ERROR, WAIT_FAILED, WAIT_OBJECT_0,
                WAIT_TIMEOUT,
            },
            NetworkManagement::IpHelper::{
                GetExtendedTcpTable, MIB_TCP_STATE_ESTAB, MIB_TCP6ROW_OWNER_PID,
                MIB_TCPROW_OWNER_PID, TCP_TABLE_CLASS, TCP_TABLE_OWNER_PID_CONNECTIONS,
                TCP_TABLE_OWNER_PID_LISTENER,
            },
            Networking::WinSock::{AF_INET, AF_INET6},
            System::{
                Diagnostics::{
                    Debug::ReadProcessMemory,
                    ToolHelp::{
                        CreateToolhelp32Snapshot, PROCESSENTRY32W, Process32FirstW, Process32NextW,
                        TH32CS_SNAPPROCESS,
                    },
                },
                Registry::{HKEY_CURRENT_USER, RRF_RT_REG_DWORD, RRF_RT_REG_SZ, RegGetValueW},
                Threading::{
                    GetExitCodeProcess, GetProcessTimes, OpenProcess, PEB,
                    PROCESS_BASIC_INFORMATION, PROCESS_QUERY_LIMITED_INFORMATION,
                    PROCESS_SYNCHRONIZE, PROCESS_TERMINATE, PROCESS_VM_READ,
                    QueryFullProcessImageNameW, RTL_USER_PROCESS_PARAMETERS, TerminateProcess,
                    WaitForSingleObject,
                },
            },
            UI::WindowsAndMessaging::{
                EnumWindows, GetWindowThreadProcessId, PostMessageW, WM_CLOSE,
            },
        },
    };

    use crate::launch::runtime::process::{
        CRASH_REPORTER_IMAGE, DEDICATED_SERVER_IMAGES, GAME_CLIENT_IMAGE, GameProcessKind,
        LiveProcess, TcpListenerEntry, WORKBENCH_IMAGE,
    };

    /// A Win32 error code as an `io::Error`, without a lossy cast: codes
    /// are documented to fit `i32`, and one that somehow does not is
    /// reported verbatim rather than renumbered.
    fn win32_error(code: u32) -> io::Error {
        i32::try_from(code).map_or_else(
            |_| io::Error::other(format!("Win32 error {code}")),
            io::Error::from_raw_os_error,
        )
    }

    /// Read one `T` out of another process's address space.
    ///
    /// Every step of the command-line walk is one of these, and each can
    /// fail benignly — the process may exit between any two reads, and a
    /// partial read is treated as no answer rather than as garbage.
    unsafe fn read_struct<T>(process: HANDLE, address: *const core::ffi::c_void) -> Option<T> {
        if address.is_null() {
            return None;
        }
        let mut value = std::mem::MaybeUninit::<T>::uninit();
        let mut read = 0_usize;
        // SAFETY: `value` is valid writable storage for exactly
        // `size_of::<T>()` bytes, `read` is a live stack out-param, and the
        // call is synchronous. A failure or short read leaves `value`
        // unread and returns `None`.
        let ok = unsafe {
            ReadProcessMemory(
                process,
                address,
                value.as_mut_ptr().cast(),
                size_of::<T>(),
                &raw mut read,
            )
        };
        if ok == 0 || read != size_of::<T>() {
            return None;
        }
        // SAFETY: the call reported writing exactly `size_of::<T>()` bytes
        // into this storage, so it is initialized.
        Some(unsafe { value.assume_init() })
    }

    /// A pid is not an identity: between any two pid-keyed calls the
    /// process can exit and Windows can hand the number to something
    /// else. So the handle is opened once, the image is read back
    /// *through it* and compared against what the snapshot promised, and
    /// only then is the command line read through the same handle — a
    /// mismatch means the pid was recycled and the answer is "cannot
    /// say", never the new occupant's argv.
    pub(super) fn verified_command_line(pid: NonZeroU32, expected_image: &str) -> Option<String> {
        // Deliberately the weakest rights that can do the job; a process
        // this one may not open at all yields `None`, which the caller
        // carries as absent evidence rather than an error.
        // SAFETY: a pid-only call with no pointer arguments.
        let raw = unsafe {
            OpenProcess(
                PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_VM_READ,
                0,
                pid.get(),
            )
        };
        if raw.is_null() {
            return None;
        }
        // SAFETY: `OpenProcess` reported success, so it returned a handle
        // this process owns and must close; `OwnedHandle` takes exactly
        // that responsibility on every path below.
        let handle = unsafe { OwnedHandle::from_raw_handle(raw.cast()) };
        let process: HANDLE = handle.as_handle().as_raw_handle().cast();

        let image = image_file_name(process)?;
        if !image.eq_ignore_ascii_case(expected_image) {
            return None;
        }

        command_line_through(process)
    }

    /// The file name of the image a live handle points at, read through
    /// that handle — the identity check both the argv read and the
    /// emergency stop verify before acting.
    fn image_file_name(process: HANDLE) -> Option<String> {
        // Windows extended paths may approach 32,767 UTF-16 code units. A
        // fixed buffer at that documented ceiling avoids silently making a
        // deeply installed engine process unverifiable.
        const MAX_IMAGE_PATH_UNITS: usize = 32_768;
        let mut buffer = vec![0_u16; MAX_IMAGE_PATH_UNITS];
        let mut written = u32::try_from(buffer.len()).ok()?;
        // SAFETY: `process` is a live handle owned by the caller; the
        // buffer is writable for `written` u16s, and `written` is a
        // live stack out-param.
        let queried = unsafe {
            QueryFullProcessImageNameW(process, 0, buffer.as_mut_ptr(), &raw mut written)
        };
        if queried == 0 || written == 0 {
            return None;
        }
        let written = usize::try_from(written).ok()?;
        let full = String::from_utf16(buffer.get(..written)?).ok()?;
        std::path::Path::new(&full)
            .file_name()
            .and_then(|name| name.to_str())
            .map(str::to_string)
    }

    /// The graceful window's re-check cadence, mirroring the settle
    /// path's.
    const EMERGENCY_POLL: Duration = Duration::from_millis(250);

    /// Wait through a pinned process handle without ever translating a large
    /// finite duration into Win32's infinite sentinel.
    fn process_exited(process: HANDLE, timeout: Duration) -> io::Result<bool> {
        let finite_max = u128::from(u32::MAX - 1);
        let millis = u32::try_from(timeout.as_millis().min(finite_max)).map_err(|_| {
            io::Error::other("bounded process wait did not fit a finite Win32 timeout")
        })?;
        // SAFETY: callers pass a live, pinned process handle.
        match unsafe { WaitForSingleObject(process, millis) } {
            WAIT_OBJECT_0 => Ok(true),
            WAIT_TIMEOUT => Ok(false),
            WAIT_FAILED => Err(io::Error::last_os_error()),
            result => Err(io::Error::other(format!(
                "WaitForSingleObject returned unexpected status {result:#x}"
            ))),
        }
    }

    /// Terminate one already-verified process and prove that it actually
    /// signaled exit before reporting a force-kill outcome.
    fn terminate_verified(
        process: HANDLE,
        pid: NonZeroU32,
        image: String,
    ) -> Result<super::EmergencyStop, super::StopByPidErr> {
        use super::{EmergencyStop, StopByPidErr};
        use crate::launch::outcome::StopOutcome;

        let reap_wait = Duration::from_secs(5);
        // SAFETY: the caller verified and pinned this process handle.
        if unsafe { TerminateProcess(process, 1) } == 0 {
            let terminate = io::Error::last_os_error();
            // Windows can deny termination while a graceful exit is still finishing.
            return match process_exited(process, reap_wait) {
                Ok(true) => Ok(EmergencyStop {
                    pid,
                    image,
                    outcome: StopOutcome::AlreadyExited,
                }),
                Ok(false) => Err(StopByPidErr::TerminateFailed {
                    pid,
                    image,
                    source: terminate,
                }),
                Err(inspect) => Err(StopByPidErr::TerminateFailed {
                    pid,
                    image,
                    source: io::Error::new(
                        terminate.kind(),
                        format!(
                            "termination failed ({terminate}); state recheck also failed ({inspect})"
                        ),
                    ),
                }),
            };
        }

        if !process_exited(process, reap_wait).map_err(|source| StopByPidErr::WaitFailed {
            pid,
            image: image.clone(),
            source,
        })? {
            return Err(StopByPidErr::TerminateTimedOut {
                pid,
                image,
                waited: reap_wait,
            });
        }
        Ok(EmergencyStop {
            pid,
            image,
            outcome: StopOutcome::ForceKilled,
        })
    }

    pub(super) fn stop_engine_pid(
        pid: NonZeroU32,
        grace: Option<Duration>,
    ) -> Result<super::EmergencyStop, super::StopByPidErr> {
        stop_verified_pid(pid, grace, None)
    }

    pub(super) fn stop_workbench_pid(
        pid: NonZeroU32,
        grace: Option<Duration>,
    ) -> Result<super::EmergencyStop, super::StopByPidErr> {
        stop_verified_pid(pid, grace, Some((WORKBENCH_IMAGE, &[WORKBENCH_IMAGE])))
    }

    pub(super) fn stop_game_pid(
        pid: NonZeroU32,
        expected: GameProcessKind,
    ) -> Result<super::EmergencyStop, super::StopByPidErr> {
        let images: (&str, &[&str]) = match expected {
            GameProcessKind::Client => (GAME_CLIENT_IMAGE, &[GAME_CLIENT_IMAGE]),
            GameProcessKind::DedicatedServer => ("dedicated server", DEDICATED_SERVER_IMAGES),
        };
        stop_verified_pid(
            pid,
            Some(crate::launch::runtime::stop_policy::StopPolicy::DEFAULT_GRACE),
            Some(images),
        )
    }

    fn stop_verified_pid(
        pid: NonZeroU32,
        grace: Option<Duration>,
        expected_images: Option<(&'static str, &[&str])>,
    ) -> Result<super::EmergencyStop, super::StopByPidErr> {
        use super::{EmergencyStop, StopByPidErr};
        use crate::launch::outcome::StopOutcome;

        // SAFETY: a pid-only call with no pointer arguments.
        let raw = unsafe {
            OpenProcess(
                PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE | PROCESS_SYNCHRONIZE,
                0,
                pid.get(),
            )
        };
        if raw.is_null() {
            return Err(StopByPidErr::Unopenable {
                pid,
                source: io::Error::last_os_error(),
            });
        }
        // SAFETY: `OpenProcess` reported success, so it returned a
        // handle this process owns and must close; `OwnedHandle` takes
        // exactly that responsibility on every path below. Holding it
        // is also what pins the process object, so the pid cannot be
        // recycled while this function acts on it.
        let handle = unsafe { OwnedHandle::from_raw_handle(raw.cast()) };
        let process: HANDLE = handle.as_handle().as_raw_handle().cast();

        let image = image_file_name(process).ok_or(StopByPidErr::ImageUnreadable { pid })?;
        if ![GAME_CLIENT_IMAGE, WORKBENCH_IMAGE, CRASH_REPORTER_IMAGE]
            .iter()
            .chain(DEDICATED_SERVER_IMAGES)
            .any(|known| image.eq_ignore_ascii_case(known))
        {
            return Err(StopByPidErr::NotEngine { pid, image });
        }
        if let Some((expected, images)) = expected_images
            && !images.iter().any(|known| image.eq_ignore_ascii_case(known))
        {
            return Err(StopByPidErr::UnexpectedGameImage {
                pid,
                expected,
                image,
            });
        }

        if process_exited(process, Duration::ZERO).map_err(|source| StopByPidErr::WaitFailed {
            pid,
            image: image.clone(),
            source,
        })? {
            return Ok(EmergencyStop {
                pid,
                image,
                outcome: StopOutcome::AlreadyExited,
            });
        }

        if let Some(grace) = grace {
            let started = std::time::Instant::now();
            // A first post can find no window; keep offering during the
            // wait rather than reading that as a refusal — the same
            // contract as the settle path.
            let mut delivered = close_windows(pid);
            loop {
                let remaining = grace.saturating_sub(started.elapsed());
                if process_exited(process, EMERGENCY_POLL.min(remaining)).map_err(|source| {
                    StopByPidErr::WaitFailed {
                        pid,
                        image: image.clone(),
                        source,
                    }
                })? {
                    let waited = started.elapsed();
                    let outcome = if delivered {
                        StopOutcome::ClosedGracefully { waited }
                    } else {
                        StopOutcome::EndedConcurrently { waited }
                    };
                    return Ok(EmergencyStop {
                        pid,
                        image,
                        outcome,
                    });
                }
                if remaining.is_zero() {
                    break;
                }
                if !delivered {
                    delivered = close_windows(pid);
                }
            }
        }

        terminate_verified(process, pid, image)
    }

    /// Creation time through an already-pinned handle, as the raw
    /// FILETIME ticks. The handle is what makes two reads comparable:
    /// re-opening by pid between them is the recycled-pid hole.
    fn creation_time_through(process: HANDLE) -> Option<u64> {
        let zero = FILETIME {
            dwLowDateTime: 0,
            dwHighDateTime: 0,
        };
        let mut creation = zero;
        let mut exit = zero;
        let mut kernel = zero;
        let mut user = zero;
        // SAFETY: `process` is a live handle owned by the caller; the four
        // FILETIME out-params are stack-local and valid for the call.
        let ok = unsafe {
            GetProcessTimes(
                process,
                &raw mut creation,
                &raw mut exit,
                &raw mut kernel,
                &raw mut user,
            )
        };
        (ok != 0)
            .then(|| (u64::from(creation.dwHighDateTime) << 32) | u64::from(creation.dwLowDateTime))
    }

    pub(super) fn process_creation_time(pid: NonZeroU32) -> Option<u64> {
        // SAFETY: a pid-only call with no pointer arguments.
        let raw = unsafe { OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, 0, pid.get()) };
        if raw.is_null() {
            return None;
        }
        // SAFETY: `OpenProcess` reported success, so it returned a handle
        // this process owns and must close; `OwnedHandle` takes exactly
        // that responsibility.
        let handle = unsafe { OwnedHandle::from_raw_handle(raw.cast()) };
        creation_time_through(handle.as_handle().as_raw_handle().cast())
    }

    #[derive(Debug)]
    pub(super) struct ProcessExitWatch(OwnedHandle);

    impl ProcessExitWatch {
        pub(super) fn attach(pid: NonZeroU32, created: u64) -> io::Result<Self> {
            // SAFETY: The pid is passed by value and no handle is inherited.
            let raw = unsafe {
                OpenProcess(
                    PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_SYNCHRONIZE,
                    0,
                    pid.get(),
                )
            };
            if raw.is_null() {
                return Err(io::Error::last_os_error());
            }
            // SAFETY: OpenProcess returned one owned handle with query and wait rights.
            let handle = unsafe { OwnedHandle::from_raw_handle(raw) };
            let process = handle.as_raw_handle();
            match creation_time_through(process) {
                Some(observed) if observed == created => {}
                Some(_) => return Err(io::Error::other("the process creation time changed")),
                None => return Err(io::Error::last_os_error()),
            }
            if process_exited(process, Duration::ZERO)? {
                return Err(io::Error::other("the process had already exited"));
            }
            Ok(Self(handle))
        }

        pub(super) fn exit_code(&self) -> io::Result<Option<i32>> {
            let process = self.0.as_raw_handle();
            if !process_exited(process, Duration::ZERO)? {
                return Ok(None);
            }
            let mut code = 0;
            // SAFETY: The retained handle has query rights, and code is writable.
            if unsafe { GetExitCodeProcess(process, &raw mut code) } == 0 {
                return Err(io::Error::last_os_error());
            }
            Ok(Some(code.cast_signed()))
        }
    }

    /// End one enumerated crash reporter through a pinned handle.
    ///
    /// The exit check comes **first**, before any identity conclusion:
    /// an exited process keeps its kernel object — and its creation
    /// time — while any handle stays open, and its image is no longer
    /// queryable, so identity checked before the exit check is identity
    /// checked on a zombie. The first implementation of this sweep got
    /// that order wrong and reported an already-dead reporter as having
    /// survived (`HOST_STATE.md`-era lesson, 2026-08-12). `None` when the
    /// pid no longer names the parent's reporter.
    pub(super) fn sweep_reporter(
        pid: NonZeroU32,
        parent_creation_time: Option<u64>,
    ) -> Result<Option<crate::launch::outcome::StopOutcome>, String> {
        use crate::launch::outcome::StopOutcome;

        // SAFETY: a pid-only call with no pointer arguments.
        let raw = unsafe {
            OpenProcess(
                PROCESS_QUERY_LIMITED_INFORMATION | PROCESS_TERMINATE | PROCESS_SYNCHRONIZE,
                0,
                pid.get(),
            )
        };
        if raw.is_null() {
            return Err(format!(
                "could not be opened: {}",
                io::Error::last_os_error()
            ));
        }
        // SAFETY: `OpenProcess` reported success; `OwnedHandle` owns and
        // closes it on every path, and holding it pins the pid for the
        // duration of this function.
        let handle = unsafe { OwnedHandle::from_raw_handle(raw.cast()) };
        let process: HANDLE = handle.as_handle().as_raw_handle().cast();

        // SAFETY: waiting on the live pinned handle; a zero timeout
        // returns immediately.
        let exited = || unsafe { WaitForSingleObject(process, 0) == WAIT_OBJECT_0 };
        if exited() {
            return Ok(Some(StopOutcome::AlreadyExited));
        }

        let image = image_file_name(process)
            .ok_or_else(|| "the image could not be read through its own handle".to_string())?;
        // The enumerated reporter exited and its pid was recycled.
        if !image.eq_ignore_ascii_case(crate::launch::runtime::process::CRASH_REPORTER_IMAGE) {
            return Ok(None);
        }
        // An earlier process with the parent's pid started this reporter.
        if let (Some(reporter_created), Some(parent_created)) =
            (creation_time_through(process), parent_creation_time)
            && reporter_created < parent_created
        {
            return Ok(None);
        }

        // SAFETY: terminating through the verified pinned handle.
        if unsafe { TerminateProcess(process, 1) } == 0 {
            let error = io::Error::last_os_error();
            // The process can beat the call to exiting; that is the
            // caller's goal state, not a failure.
            if exited() {
                return Ok(Some(StopOutcome::AlreadyExited));
            }
            return Err(format!("termination failed: {error}"));
        }
        // SAFETY: as above; bounds the wait for the kernel to settle.
        unsafe { WaitForSingleObject(process, 5000) };
        Ok(Some(StopOutcome::ForceKilled))
    }

    fn command_line_through(process: HANDLE) -> Option<String> {
        /// Refuses to allocate for an implausible `UNICODE_STRING.Length`.
        /// The field is a `u16`, so this is belt-and-braces against a torn
        /// read rather than against a real 64 KiB command line.
        const MAX_COMMAND_LINE_BYTES: usize = 64 * 1024;

        let mut information = std::mem::MaybeUninit::<PROCESS_BASIC_INFORMATION>::uninit();
        // SAFETY: `information` is valid writable storage of exactly the
        // length passed, and `process` is a live handle owned by the caller.
        let status = unsafe {
            NtQueryInformationProcess(
                process,
                ProcessBasicInformation,
                information.as_mut_ptr().cast(),
                u32::try_from(size_of::<PROCESS_BASIC_INFORMATION>()).ok()?,
                std::ptr::null_mut(),
            )
        };
        if status < 0 {
            return None;
        }
        // SAFETY: `NtQueryInformationProcess` returned success, so it
        // filled the structure.
        let information = unsafe { information.assume_init() };

        // The three hops the command line actually lives behind:
        // PEB -> RTL_USER_PROCESS_PARAMETERS -> UNICODE_STRING buffer.
        // SAFETY: the PEB address came from the successful process query, and
        // `read_struct` re-checks it for null and short reads.
        let peb: PEB = unsafe { read_struct(process, information.PebBaseAddress.cast()) }?;
        // SAFETY: the parameters address came from the successful PEB read of
        // this same process, and `read_struct` re-checks it for null and short reads.
        let parameters: RTL_USER_PROCESS_PARAMETERS =
            unsafe { read_struct(process, peb.ProcessParameters.cast()) }?;

        let length = usize::from(parameters.CommandLine.Length);
        if length == 0 || length % 2 != 0 || length > MAX_COMMAND_LINE_BYTES {
            return None;
        }
        let mut buffer = vec![0_u16; length / 2];
        let mut read = 0_usize;
        // SAFETY: `buffer` is writable for exactly `length` bytes, which is
        // what is requested, and `read` is a live stack out-param.
        let ok = unsafe {
            ReadProcessMemory(
                process,
                parameters.CommandLine.Buffer.cast(),
                buffer.as_mut_ptr().cast(),
                length,
                &raw mut read,
            )
        };
        if ok == 0 || read != length {
            return None;
        }
        String::from_utf16(&buffer).ok()
    }

    #[expect(
        clippy::as_conversions,
        reason = "Win32 transports the callback context pointer through the pointer-sized LPARAM integer ABI"
    )]
    pub(super) fn close_windows(pid: NonZeroU32) -> bool {
        /// Carried through `EnumWindows`'s `LPARAM` — the only channel the
        /// callback has for both its input and its result.
        struct Search {
            target_pid: u32,
            posted: bool,
        }

        #[expect(
            clippy::as_conversions,
            reason = "Win32 transports the callback context pointer through the pointer-sized LPARAM integer ABI"
        )]
        unsafe extern "system" fn enum_proc(hwnd: HWND, lparam: LPARAM) -> windows_sys::core::BOOL {
            // SAFETY: `lparam` is the `Search` pointer passed to
            // EnumWindows below, which outlives that synchronous call; the
            // callback runs only for its duration and nothing else aliases
            // the pointee.
            let search = unsafe { &mut *(lparam as *mut Search) };
            let mut window_pid = 0_u32;
            // SAFETY: `hwnd` is supplied by the enumeration and
            // `window_pid` is a stack-local out-param valid for the call.
            unsafe { GetWindowThreadProcessId(hwnd, &raw mut window_pid) };
            if window_pid == search.target_pid {
                // SAFETY: posting to a handle the enumeration just yielded;
                // WM_CLOSE carries no pointer parameters.
                if unsafe { PostMessageW(hwnd, WM_CLOSE, 0, 0) } != 0 {
                    search.posted = true;
                }
            }
            // Keep enumerating: a process can own more than one top-level
            // window, and the "main" one is not distinguishable here.
            1
        }

        let mut search = Search {
            target_pid: pid.get(),
            posted: false,
        };
        // SAFETY: `enum_proc` has the signature WNDENUMPROC requires, and
        // `search` outlives this synchronous call.
        unsafe {
            EnumWindows(Some(enum_proc), (&raw mut search) as LPARAM);
        }
        search.posted
    }

    pub(super) fn live_processes() -> io::Result<Vec<LiveProcess>> {
        // SAFETY: a call with no pointer arguments; the returned handle is
        // checked against the documented failure value below.
        let raw = unsafe { CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0) };
        if raw == INVALID_HANDLE_VALUE || raw.is_null() {
            return Err(io::Error::last_os_error());
        }
        // SAFETY: `CreateToolhelp32Snapshot` reported success, so it
        // returned a handle this process owns and must close — exactly the
        // responsibility `OwnedHandle` takes, on every path below.
        let snapshot = unsafe { OwnedHandle::from_raw_handle(raw.cast()) };
        let snapshot: HANDLE = snapshot.as_handle().as_raw_handle().cast();

        // SAFETY: every field of `PROCESSENTRY32W` is an integer, pointer, or
        // integer array for which the all-zero bit pattern is valid.
        let mut entry: PROCESSENTRY32W = unsafe { std::mem::zeroed() };
        entry.dwSize = u32::try_from(size_of::<PROCESSENTRY32W>()).map_err(|_| {
            io::Error::other("PROCESSENTRY32W size exceeds its Win32 u32 size field")
        })?;

        // A snapshot always contains at least this process, so a failure
        // here is a real failure rather than an empty table.
        // SAFETY: `entry` is stack-local with its required `dwSize` set,
        // and `snapshot` is the live handle taken above.
        if unsafe { Process32FirstW(snapshot, &raw mut entry) } == 0 {
            return Err(io::Error::last_os_error());
        }

        let mut processes = Vec::new();
        loop {
            // Pid zero is the idle pseudo-process, not a process; its row
            // is dropped rather than misrepresented.
            if let Some(pid) = NonZeroU32::new(entry.th32ProcessID) {
                let name_len = entry
                    .szExeFile
                    .iter()
                    .position(|unit| *unit == 0)
                    .unwrap_or(entry.szExeFile.len());
                let image_units = entry.szExeFile.get(..name_len).ok_or_else(|| {
                    io::Error::new(
                        io::ErrorKind::InvalidData,
                        format!("process {pid}'s image name length exceeds its Win32 buffer"),
                    )
                })?;
                let image = String::from_utf16(image_units).map_err(|source| {
                    io::Error::new(
                        io::ErrorKind::InvalidData,
                        format!("process {pid}'s image name is not valid UTF-16: {source}"),
                    )
                })?;
                processes.push(LiveProcess {
                    pid,
                    parent_pid: NonZeroU32::new(entry.th32ParentProcessID),
                    image,
                });
            }
            // SAFETY: same handle and same stack-local entry as above.
            if unsafe { Process32NextW(snapshot, &raw mut entry) } == 0 {
                // The walk stops for two very different reasons and they
                // share a return value. Only `ERROR_NO_MORE_FILES` means
                // the table was read to its end; anything else means this
                // list is partial, and a partial process table must never
                // be handed back as if it were the whole machine.
                let failure = io::Error::last_os_error();
                let code = failure
                    .raw_os_error()
                    .and_then(|code| u32::try_from(code).ok());
                return if code == Some(ERROR_NO_MORE_FILES) {
                    Ok(processes)
                } else {
                    Err(failure)
                };
            }
        }
    }

    pub(super) fn tcp_listeners() -> io::Result<Vec<TcpListenerEntry>> {
        let mut entries = Vec::new();
        let buffer = tcp_table(u32::from(AF_INET), TCP_TABLE_OWNER_PID_LISTENER)?;
        for row in read_rows::<MIB_TCPROW_OWNER_PID>(&buffer, read_count(&buffer)?)? {
            let Some(port) = local_port(row.dwLocalPort) else {
                continue;
            };
            let address = Ipv4Addr::from(row.dwLocalAddr.to_ne_bytes());
            entries.push(TcpListenerEntry {
                pid: NonZeroU32::new(row.dwOwningPid),
                port,
                v6: false,
                loopback_reachable: address.is_loopback() || address.is_unspecified(),
            });
        }
        let buffer = tcp_table(u32::from(AF_INET6), TCP_TABLE_OWNER_PID_LISTENER)?;
        for row in read_rows::<MIB_TCP6ROW_OWNER_PID>(&buffer, read_count(&buffer)?)? {
            let Some(port) = local_port(row.dwLocalPort) else {
                continue;
            };
            let address = Ipv6Addr::from(row.ucLocalAddr);
            entries.push(TcpListenerEntry {
                pid: NonZeroU32::new(row.dwOwningPid),
                port,
                v6: true,
                loopback_reachable: address.is_loopback() || address.is_unspecified(),
            });
        }
        Ok(entries)
    }

    pub(super) fn ipv4_tcp_connection_owner(
        local: SocketAddrV4,
        remote: SocketAddrV4,
    ) -> io::Result<Option<NonZeroU32>> {
        let buffer = tcp_table(u32::from(AF_INET), TCP_TABLE_OWNER_PID_CONNECTIONS)?;
        let rows = read_rows::<MIB_TCPROW_OWNER_PID>(&buffer, read_count(&buffer)?)?;
        let mut matching = rows.into_iter().filter(|row| {
            row.dwState == MIB_TCP_STATE_ESTAB.cast_unsigned()
                && Ipv4Addr::from(row.dwLocalAddr.to_ne_bytes()) == *local.ip()
                && Ipv4Addr::from(row.dwRemoteAddr.to_ne_bytes()) == *remote.ip()
                && local_port(row.dwLocalPort).map(NonZeroU16::get) == Some(local.port())
                && local_port(row.dwRemotePort).map(NonZeroU16::get) == Some(remote.port())
        });
        let owner = matching
            .next()
            .and_then(|row| NonZeroU32::new(row.dwOwningPid));
        if matching.next().is_some() {
            return Err(io::Error::other(
                "multiple TCP rows report one established connection",
            ));
        }
        Ok(owner)
    }

    fn local_port(raw: u32) -> Option<NonZeroU16> {
        u16::try_from(raw)
            .ok()
            .map(u16::from_be)
            .and_then(NonZeroU16::new)
    }

    /// The Workbench settings key, per user (`HOST_STATE.md` §1). The
    /// Workbench is Qt; its options live here — unless a launch carries
    /// `-forcesettings`, which makes the engine ignore this key
    /// entirely.
    const WORKBENCH_SETTINGS_SUBKEY: &str =
        r"SOFTWARE\Bohemia Interactive\Arma Reforger Workbench\Workbench";

    /// One value from the Workbench settings key, as text. `None` when
    /// the key or the value does not exist — a machine whose Workbench
    /// never had the setting touched, which is an answer, not an error.
    pub(super) fn workbench_registry_value(name: &str) -> io::Result<Option<String>> {
        let wide = |s: &str| {
            s.encode_utf16()
                .chain(std::iter::once(0))
                .collect::<Vec<u16>>()
        };
        let subkey = wide(WORKBENCH_SETTINGS_SUBKEY);
        let value = wide(name);

        // Workbench writes text, but another tool may have left a number.
        let mut number = 0_u32;
        let mut number_bytes = u32::BITS / 8;
        // SAFETY: `number` is writable for `number_bytes` bytes; both
        // name buffers are NUL-terminated and outlive the call.
        let status = unsafe {
            RegGetValueW(
                HKEY_CURRENT_USER,
                subkey.as_ptr(),
                value.as_ptr(),
                RRF_RT_REG_DWORD,
                ptr::null_mut(),
                (&raw mut number).cast(),
                &raw mut number_bytes,
            )
        };
        if status == NO_ERROR {
            return Ok(Some(number.to_string()));
        }

        let mut size = 0_u32;
        // SAFETY: a null data pointer with a live size out-param is the
        // documented size query; both name buffers are NUL-terminated
        // and outlive the call.
        let status = unsafe {
            RegGetValueW(
                HKEY_CURRENT_USER,
                subkey.as_ptr(),
                value.as_ptr(),
                RRF_RT_REG_SZ,
                ptr::null_mut(),
                ptr::null_mut(),
                &raw mut size,
            )
        };
        if status == ERROR_FILE_NOT_FOUND {
            return Ok(None);
        }
        if status != NO_ERROR {
            return Err(win32_error(status));
        }

        let buffer_bytes = usize::try_from(size).map_err(|_| {
            io::Error::new(io::ErrorKind::InvalidData, "registry size exceeds usize")
        })?;
        let mut buffer = vec![0_u16; buffer_bytes.div_ceil(size_of::<u16>())];
        let mut written = size;
        // SAFETY: `buffer` is writable for `written` bytes; every
        // pointer is live for the synchronous call.
        let status = unsafe {
            RegGetValueW(
                HKEY_CURRENT_USER,
                subkey.as_ptr(),
                value.as_ptr(),
                RRF_RT_REG_SZ,
                ptr::null_mut(),
                buffer.as_mut_ptr().cast(),
                &raw mut written,
            )
        };
        if status == ERROR_FILE_NOT_FOUND {
            // Deleted between the size query and the read: still "not
            // configured", not a failure.
            return Ok(None);
        }
        if status != NO_ERROR {
            return Err(win32_error(status));
        }
        let written = usize::try_from(written)
            .map_err(|_| io::Error::new(io::ErrorKind::InvalidData, "registry size overflowed"))?;
        let capacity_bytes = buffer.len().checked_mul(size_of::<u16>()).ok_or_else(|| {
            io::Error::new(io::ErrorKind::InvalidData, "registry buffer overflowed")
        })?;
        if written > capacity_bytes || written.checked_rem(size_of::<u16>()) != Some(0) {
            return Err(io::Error::new(
                io::ErrorKind::InvalidData,
                format!(
                    "registry string reported {written} bytes for a {capacity_bytes}-byte UTF-16 buffer"
                ),
            ));
        }
        let units = written.checked_div(size_of::<u16>()).ok_or_else(|| {
            io::Error::new(
                io::ErrorKind::InvalidData,
                "registry UTF-16 unit size is zero",
            )
        })?;
        let units = buffer.get(..units).ok_or_else(|| {
            io::Error::new(
                io::ErrorKind::InvalidData,
                "registry string length exceeds its UTF-16 buffer",
            )
        })?;
        let mut text = String::from_utf16(units).map_err(|source| {
            io::Error::new(
                io::ErrorKind::InvalidData,
                format!("registry string is not valid UTF-16: {source}"),
            )
        })?;
        while text.ends_with('\0') {
            text.pop();
        }
        Ok(Some(text))
    }

    fn tcp_table(address_family: u32, table_class: TCP_TABLE_CLASS) -> io::Result<Vec<u8>> {
        let mut required = 0_u32;
        // SAFETY: a null buffer with a valid size pointer is the documented
        // size query for GetExtendedTcpTable.
        let first = unsafe {
            GetExtendedTcpTable(
                ptr::null_mut(),
                &raw mut required,
                0,
                address_family,
                table_class,
                0,
            )
        };
        if first != ERROR_INSUFFICIENT_BUFFER && first != NO_ERROR {
            return Err(win32_error(first));
        }
        let required = usize::try_from(required)
            .map_err(|_| io::Error::other("TCP table size exceeds usize"))?;
        let mut buffer = vec![0_u8; required];
        loop {
            let mut actual = u32::try_from(buffer.len())
                .map_err(|_| io::Error::other("TCP table exceeds u32 size"))?;
            // SAFETY: buffer is writable for `actual` bytes and both
            // pointers stay valid for the duration of the synchronous call.
            let result = unsafe {
                GetExtendedTcpTable(
                    buffer.as_mut_ptr().cast(),
                    &raw mut actual,
                    0,
                    address_family,
                    table_class,
                    0,
                )
            };
            if result == NO_ERROR {
                let actual = usize::try_from(actual)
                    .map_err(|_| io::Error::other("TCP table size exceeds usize"))?;
                buffer.truncate(actual);
                return Ok(buffer);
            }
            if result != ERROR_INSUFFICIENT_BUFFER {
                return Err(win32_error(result));
            }
            let actual = usize::try_from(actual)
                .map_err(|_| io::Error::other("TCP table size exceeds usize"))?;
            buffer.resize(actual, 0);
        }
    }

    fn read_count(buffer: &[u8]) -> io::Result<usize> {
        let bytes = buffer
            .get(..size_of::<u32>())
            .ok_or_else(|| io::Error::other("TCP table omitted its row count"))?;
        let bytes: [u8; size_of::<u32>()] = bytes
            .try_into()
            .map_err(|_| io::Error::other("TCP table row count has the wrong width"))?;
        usize::try_from(u32::from_ne_bytes(bytes))
            .map_err(|_| io::Error::other("TCP table row count exceeds usize"))
    }

    fn read_rows<T: Copy>(buffer: &[u8], count: usize) -> io::Result<Vec<T>> {
        let offset = size_of::<u32>();
        let row_size = size_of::<T>();
        if row_size == 0 {
            return Err(io::Error::other("TCP table row type has zero size"));
        }
        let bytes = count
            .checked_mul(row_size)
            .and_then(|bytes| offset.checked_add(bytes))
            .ok_or_else(|| io::Error::other("TCP table row size overflowed"))?;
        let row_bytes = buffer
            .get(offset..bytes)
            .ok_or_else(|| io::Error::other("TCP table ended inside its row array"))?;
        let mut rows = Vec::with_capacity(count);
        for row in row_bytes.chunks_exact(row_size) {
            // SAFETY: `chunks_exact(row_size)` proves a complete `T` is
            // present; `read_unaligned` imposes no alignment requirement on
            // the byte buffer, and `T: Copy` transfers no ownership.
            rows.push(unsafe { ptr::read_unaligned(row.as_ptr().cast::<T>()) });
        }
        Ok(rows)
    }
}

#[cfg(not(windows))]
mod platform {
    use std::{io, net::SocketAddrV4, num::NonZeroU32};

    use crate::launch::runtime::process::{GameProcessKind, LiveProcess, TcpListenerEntry};

    fn unsupported(what: &str) -> io::Error {
        io::Error::new(
            io::ErrorKind::Unsupported,
            format!("{what} is available only on Windows"),
        )
    }

    /// Refuses rather than reporting an empty machine: a caller deciding
    /// whether something already occupies a resource must be able to tell
    /// "nothing is running" from "cannot look".
    pub(super) fn live_processes() -> io::Result<Vec<LiveProcess>> {
        Err(unsupported("the process table"))
    }

    pub(super) fn tcp_listeners() -> io::Result<Vec<TcpListenerEntry>> {
        Err(unsupported("the TCP listener table"))
    }

    pub(super) fn ipv4_tcp_connection_owner(
        _local: SocketAddrV4,
        _remote: SocketAddrV4,
    ) -> io::Result<Option<NonZeroU32>> {
        Err(unsupported("the TCP connection owner table"))
    }

    pub(super) const fn verified_command_line(
        _pid: NonZeroU32,
        _expected_image: &str,
    ) -> Option<String> {
        None
    }

    pub(super) fn workbench_registry_value(_name: &str) -> io::Result<Option<String>> {
        Err(unsupported("the Workbench settings registry"))
    }

    pub(super) const fn stop_engine_pid(
        _pid: NonZeroU32,
        _grace: Option<std::time::Duration>,
    ) -> Result<super::EmergencyStop, super::StopByPidErr> {
        Err(super::StopByPidErr::Unsupported)
    }

    pub(super) const fn stop_workbench_pid(
        _pid: NonZeroU32,
        _grace: Option<std::time::Duration>,
    ) -> Result<super::EmergencyStop, super::StopByPidErr> {
        Err(super::StopByPidErr::Unsupported)
    }

    pub(super) const fn stop_game_pid(
        _pid: NonZeroU32,
        _expected: GameProcessKind,
    ) -> Result<super::EmergencyStop, super::StopByPidErr> {
        Err(super::StopByPidErr::Unsupported)
    }

    pub(super) fn process_creation_time(_pid: NonZeroU32) -> Option<u64> {
        None
    }

    /// Unreachable in practice: the sweep enumerates through
    /// `live_processes`, which refuses off Windows before any reporter
    /// can be named.
    pub(super) fn sweep_reporter(
        _pid: NonZeroU32,
        _parent_creation_time: Option<u64>,
    ) -> Result<Option<crate::launch::outcome::StopOutcome>, String> {
        Err("crash reporters exist only on Windows".to_string())
    }
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    reason = "host classification tests use fail-fast extraction to expose a violated fixture contract"
)]
mod tests {
    use std::num::NonZeroU32;

    use super::*;

    fn process(pid: u32, parent: u32, image: &str) -> LiveProcess {
        LiveProcess {
            pid: NonZeroU32::new(pid).expect("test pids are nonzero"),
            parent_pid: NonZeroU32::new(parent),
            image: image.to_string(),
        }
    }

    fn listener(pid: u32, port: u16, loopback_reachable: bool) -> TcpListenerEntry {
        TcpListenerEntry {
            pid: NonZeroU32::new(pid),
            port: NonZeroU16::new(port).expect("test ports are nonzero"),
            v6: false,
            loopback_reachable,
        }
    }

    /// The whole classification table, one snapshot per answer. This is
    /// the decision logic [`diagnose_port`] rests on, driven without a
    /// host so every branch is reachable.
    #[test]
    fn port_holders_classify_from_the_row_and_the_table() {
        let port = NonZeroU16::new(5775).expect("nonzero");
        let processes = [
            process(100, 4, "ArmaReforgerWorkbenchSteamDiag.exe"),
            process(200, 100, "CrashReporter.exe"),
            process(300, 4, "notepad.exe"),
        ];

        // No row at all: the port is not TCP-bound, which is an answer.
        assert_eq!(classify_port_holder(port, &[], &processes), None);

        // A row bound to a non-loopback-reachable interface does not hold
        // the port against a loopback bind.
        assert_eq!(
            classify_port_holder(port, &[listener(100, 5775, false)], &processes),
            None
        );

        assert_eq!(
            classify_port_holder(port, &[listener(100, 5775, true)], &processes),
            Some(PortHolder::Workbench {
                pid: NonZeroU32::new(100).expect("nonzero")
            })
        );

        assert_eq!(
            classify_port_holder(port, &[listener(200, 5775, true)], &processes),
            Some(PortHolder::CrashReporter {
                pid: NonZeroU32::new(200).expect("nonzero"),
                parent_pid: NonZeroU32::new(100),
            })
        );

        // The registered owner (999) is gone; its surviving reporter is
        // the actionable pid.
        let with_orphan = [
            process(201, 999, "CrashReporter.exe"),
            process(300, 4, "notepad.exe"),
        ];
        assert_eq!(
            classify_port_holder(port, &[listener(999, 5775, true)], &with_orphan),
            Some(PortHolder::DeadOwner {
                owner_pid: NonZeroU32::new(999).expect("nonzero"),
                crash_reporters: vec![NonZeroU32::new(201).expect("nonzero")],
            })
        );

        assert_eq!(
            classify_port_holder(port, &[listener(300, 5775, true)], &processes),
            Some(PortHolder::Other {
                pid: NonZeroU32::new(300).expect("nonzero"),
                image: "notepad.exe".to_string(),
            })
        );

        // A row that names no owner is "cannot say", never "free".
        assert_eq!(
            classify_port_holder(port, &[listener(0, 5775, true)], &processes),
            Some(PortHolder::Unattributed)
        );
    }

    fn workbench_process(pid: u32, command_line: Option<&str>) -> EngineProcess {
        EngineProcess {
            process: process(pid, 4, "ArmaReforgerWorkbenchSteamDiag.exe"),
            evidence: command_line.map(|line| ArgvEvidence {
                command_line: line.to_string(),
                markers: LaunchMarkers::from_command_line(line),
                profile: EffectiveProfile::from_command_line(line),
                settings: EffectiveSettings::from_command_line(line),
            }),
        }
    }

    /// The endpoint classification's whole decision table: managed
    /// files attribute from their own content, registry mode from the
    /// machine defaults, and every unreadable link in the chain is
    /// "cannot say" — never "off".
    #[test]
    fn workbench_endpoints_classify_from_settings_truth_and_the_listener_table() {
        let defaults = WorkbenchMachineDefaults {
            net_api: Some(NonZeroU16::new(5775).expect("nonzero")),
            lsp: None,
        };

        // A managed instance whose file commits it to 5901/off, with
        // the listener table confirming the bind.
        let managed =
            workbench_process(100, Some(r#"wb.exe -forcesettings "C:\pro\settings.ini""#));
        let content = "[Workbench]\r\nNetAPI_Enabled=1\r\nNetAPI_Port=5901\r\nLSP_Enabled=0\r\n";
        let status = classify_workbench_endpoints(
            &managed,
            Some(content),
            &defaults,
            &[listener(100, 5901, true)],
        );
        assert_eq!(
            status.source,
            EndpointSource::ManagedFile(PathBuf::from(r"C:\pro\settings.ini"))
        );
        assert_eq!(
            status.net_api,
            EndpointAttribution::Serving {
                port: NonZeroU16::new(5901).expect("nonzero")
            }
        );
        assert_eq!(status.lsp, EndpointAttribution::Disabled);

        // The same instance before its server is up: configured, not
        // serving — and a row on another pid does not count.
        let booting = classify_workbench_endpoints(
            &managed,
            Some(content),
            &defaults,
            &[listener(999, 5901, true)],
        );
        assert_eq!(
            booting.net_api,
            EndpointAttribution::NotServing {
                port: NonZeroU16::new(5901).expect("nonzero")
            }
        );

        // Registry mode resolves through the machine defaults.
        let unmanaged = workbench_process(200, Some("wb.exe -gproj a.gproj"));
        let status =
            classify_workbench_endpoints(&unmanaged, None, &defaults, &[listener(200, 5775, true)]);
        assert_eq!(status.source, EndpointSource::Registry);
        assert_eq!(
            status.net_api,
            EndpointAttribution::Serving {
                port: NonZeroU16::new(5775).expect("nonzero")
            }
        );
        assert_eq!(status.lsp, EndpointAttribution::Disabled);
    }

    /// Every unreadable link in the attribution chain is its own honest
    /// "cannot say" — never collapsed into "off".
    #[test]
    fn unreadable_endpoint_evidence_classifies_as_cannot_say_not_off() {
        let defaults = WorkbenchMachineDefaults {
            net_api: Some(NonZeroU16::new(5775).expect("nonzero")),
            lsp: None,
        };
        let pid = |n: u32| NonZeroU32::new(n).expect("nonzero");

        let unreadable_argv =
            classify_workbench_endpoints(&workbench_process(300, None), None, &defaults, &[]);
        assert_eq!(unreadable_argv.source, EndpointSource::Unknown);
        assert_eq!(
            unreadable_argv.net_api,
            EndpointAttribution::Unknown {
                reason: EndpointUnknown::ArgvUnreadable
            }
        );

        let ambiguous = classify_workbench_endpoints(
            &workbench_process(
                301,
                Some("wb.exe -forcesettings a.ini -forcesettings b.ini"),
            ),
            None,
            &defaults,
            &[],
        );
        assert_eq!(
            ambiguous.net_api,
            EndpointAttribution::Unknown {
                reason: EndpointUnknown::SettingsClaimAmbiguous
            }
        );

        let unread_file = classify_workbench_endpoints(
            &workbench_process(302, Some(r"wb.exe -forcesettings C:\gone.ini")),
            None,
            &defaults,
            &[],
        );
        assert_eq!(
            unread_file.source,
            EndpointSource::ManagedFile(PathBuf::from(r"C:\gone.ini"))
        );
        assert_eq!(
            unread_file.net_api,
            EndpointAttribution::Unknown {
                reason: EndpointUnknown::SettingsFileUnreadable
            }
        );

        let bad_port = classify_workbench_endpoints(
            &workbench_process(303, Some(r"wb.exe -forcesettings C:\bad.ini")),
            Some("[Workbench]\r\nNetAPI_Enabled=1\r\nNetAPI_Port=zero\r\n"),
            &defaults,
            &[pid(303)].map(|pid| listener(pid.get(), 5775, true)),
        );
        assert_eq!(
            bad_port.net_api,
            EndpointAttribution::Unknown {
                reason: EndpointUnknown::PortUnreadable
            }
        );
    }

    /// The creation-time identity is readable for a live process and
    /// stable across reads, and a parent with no reporters sweeps to an
    /// empty result rather than an error. The termination discipline
    /// itself is exercised by the gated crash-recovery suite, which
    /// sweeps a real `CrashReporter.exe` this test cannot fabricate.
    #[test]
    #[cfg(windows)]
    fn creation_time_reads_stably_and_a_reporterless_parent_sweeps_empty() {
        let own_pid = NonZeroU32::new(std::process::id()).expect("a process has a nonzero pid");
        let first = process_creation_time(own_pid).expect("this process can read its own times");
        let second = process_creation_time(own_pid).expect("and read them again");
        assert_eq!(first, second, "creation time is an identity, not a clock");

        let sweep = sweep_crash_reporters(own_pid, Some(first))
            .expect("this host can read its own process table");
        assert!(
            !sweep.found_any(),
            "the test process spawned no crash reporters: {sweep:?}"
        );
    }

    /// The emergency stop's whole guard rail, driven against real
    /// pids: a live process that is not an engine image refuses with
    /// its name (this very test process), and a pid that cannot be
    /// opened is loud. Nothing here is stopped.
    #[test]
    #[cfg(windows)]
    fn the_emergency_stop_refuses_non_engine_pids_and_unopenable_pids() {
        let own_pid = NonZeroU32::new(std::process::id()).expect("a process has a nonzero pid");
        let refusal =
            stop_engine_pid(own_pid, None).expect_err("the test process is not an engine image");
        assert!(
            matches!(&refusal, StopByPidErr::NotEngine { pid, image }
                if *pid == own_pid && !image.is_empty()),
            "{refusal:?}"
        );

        // The maximum pid is virtually never a live process; if it
        // somehow is, the open still cannot be an engine image, so
        // either error arm is a refusal — never a stop.
        let bogus = NonZeroU32::new(u32::MAX).expect("nonzero");
        assert!(stop_engine_pid(bogus, None).is_err());
    }
}
