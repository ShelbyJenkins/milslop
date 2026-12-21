//! enfusion-logistics - The dedicated-server session
//! =======================================
//!
//! A checkout runs directly with `-server` and `-addons`. Configured hosting
//! reloads Workshop content and drops unpublished projects, even with
//! `-gproj` or `-noBackend`. See `LAUNCH_ARGS.md` §9.1.
//!
//! The profile comes from the plan and must be explicit: the engine has
//! no default for `-profile` on this binary, so a plan resolved for the
//! engine default is refused at construction. Keep the directory short —
//! a deep profile path crashes the engine at init with `0xc0000005`
//! before it can report anything.
//!
//! Three lifetimes share one spawn: [`DedicatedSession::run`] settles the
//! server after its ready marker, [`DedicatedSession::run_held`] hands the
//! running server back, and on Unix [`DedicatedSession::serve`] keeps it
//! attached as a service's main process, its console passing through this
//! process and a stop request to this process stopping it cleanly.

use std::{
    ffi::OsString,
    fs::File,
    io::Write,
    net::{IpAddr, Ipv4Addr, SocketAddr},
    num::{NonZeroU16, NonZeroU32},
    path::PathBuf,
    process::{Command, Stdio},
    time::Duration,
};
#[cfg(unix)]
use std::{
    io::{BufRead, BufReader, Read},
    os::unix::fs::OpenOptionsExt,
    thread::JoinHandle,
    time::Instant,
};

use crate::{AddonProvenance, EngineRole, LaunchPlan, LaunchProfile, PlannedAddon};

#[cfg(not(windows))]
use crate::launch::runtime::stop_policy::StopPolicy;
#[cfg(unix)]
use crate::launch::runtime::{
    StopRequests, StopSignal,
    supervise::{POLL_INTERVAL, await_verdict},
};
use crate::launch::{
    arguments::value::Password,
    engine_path::EnginePath,
    error::{LaunchErr, PreflightErr, ReadinessErr},
    game::MissionRef,
    markers::LaunchOrigin,
    outcome::{ProcessState, StopOutcome},
    readiness::ReadinessTimeout,
    runtime::{
        log::LogSignal,
        supervise::{
            LaunchId, RunningRun, StopStyle, Supervised, Watch, await_verdict_or_cleanup,
            cleanup_readiness_failure, ensure_machine, ensure_plan_role, ensure_profile_free,
            ensure_qualified, readiness_state,
        },
    },
};

use super::{
    Admins, DedicatedOptions,
    config::{
        ServerConfig, ServerEndpoint, ServerGameConfig, ServerGameProperties, ServerModConfig,
    },
    udp::UdpReservation,
};

const DEFAULT_BUDGET: ReadinessTimeout = match ReadinessTimeout::new(Duration::from_secs(300)) {
    Ok(budget) => budget,
    Err(_) => panic!("the default budget sits inside the floor and ceiling"),
};

/// Local checkouts accept the bind address and port. Other settings require
/// the dedicated server's Workshop configuration.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct HostSettings {
    /// The session name players see.
    pub name: String,
    /// Join password; `None` hosts open. The engine contract requires this
    /// value in plaintext in the generated server JSON.
    pub password: Option<Password>,
    /// Admin password; `None` writes none. The engine contract requires this
    /// value in plaintext in the generated server JSON.
    pub admin_password: Option<Password>,
    /// Players the server treats as admins without the admin password.
    pub admins: Admins,
    /// Player capacity.
    pub max_players: NonZeroU16,
    /// Whether the session is listed publicly. The proven baseline
    /// hosts invisible.
    pub visible: bool,
    /// `gameProperties.fastValidation`, on in the proven baseline.
    pub fast_validation: bool,
    /// `gameProperties.battlEye`, off in the proven baseline.
    pub battl_eye: bool,
    /// The address to bind; `None` binds loopback. The exact address is
    /// reserved during preflight and released immediately before spawn.
    pub bind_address: Option<IpAddr>,
    /// The port to bind; `None` takes an OS-allocated free port on the
    /// selected bind address, the proven default. A fixed port that
    /// cannot be reserved is refused before spawn.
    pub bind_port: Option<NonZeroU16>,
    /// The address the server registers with Bohemia's backend for players
    /// to reach it at; `None` leaves it out of the configuration, and the
    /// backend detects it.
    pub public_address: Option<Ipv4Addr>,
}

impl Default for HostSettings {
    fn default() -> Self {
        Self {
            name: "reforger session".to_string(),
            password: None,
            admin_password: None,
            admins: Admins::default(),
            max_players: NonZeroU16::MIN,
            visible: false,
            fast_validation: true,
            battl_eye: false,
            bind_address: None,
            bind_port: None,
            public_address: None,
        }
    }
}

impl HostSettings {
    fn address(&self) -> IpAddr {
        self.bind_address.unwrap_or(IpAddr::V4(Ipv4Addr::LOCALHOST))
    }
}

/// What a ready dedicated server reports.
#[derive(Debug)]
pub struct DedicatedSessionReport {
    /// The spawned process.
    pub pid: NonZeroU32,
    /// The launch-id token this run's argv and log carry.
    pub launch_id: String,
    /// Workshop configuration, including any plaintext passwords. Absent for a local checkout.
    pub config_path: Option<PathBuf>,
    /// The UDP port the server was bound to.
    pub bind_port: NonZeroU16,
    pub ready_marker: &'static str,
    /// The run's own `console.log` with the mission readiness marker.
    pub ready_log: PathBuf,
    /// The standard-output capture destination, or `/dev/null` when disabled.
    pub output_log: PathBuf,
    /// The standard-error capture destination, or `/dev/null` when disabled.
    pub error_log: PathBuf,
    /// Elapsed time from spawn to the ready marker.
    pub waited: Duration,
    /// Whether the process outlived the verdict.
    pub process: ProcessState,
    /// How the run was settled; absent when it was held instead.
    pub stop: Option<StopOutcome>,
}

/// One dedicated-server launch, checked against the plan at
/// construction.
#[derive(Debug)]
pub struct DedicatedSession<'plan> {
    plan: &'plan LaunchPlan,
    scenario: MissionRef,
    profile_root: PathBuf,
    host: HostSettings,
    options: DedicatedOptions,
    origin: LaunchOrigin,
    budget: ReadinessTimeout,
    capture_console: bool,
}

impl<'plan> DedicatedSession<'plan> {
    /// How a settle ends the server.
    ///
    /// On Windows the server is spawned windowless by this crate's own
    /// creation flags, so a close request has nothing to be delivered to;
    /// termination is the only ending on offer, and it is the proven-clean
    /// one (`LAUNCH_ARGS.md` §9.1).
    #[cfg(windows)]
    const SETTLE: StopStyle = StopStyle::KillOnly;

    /// How a settle ends the server.
    ///
    /// The Linux server honors SIGTERM by saving and exiting
    /// (`LAUNCH_ARGS.md` §9.5), so it gets the dedicated grace before
    /// SIGKILL.
    #[cfg(not(windows))]
    const SETTLE: StopStyle = StopStyle::CloseThenKill {
        grace: StopPolicy::DEDICATED_GRACE,
    };

    /// Accept a plan prepared for the dedicated role, in an explicit
    /// profile, whose executable is a launch-qualified server image.
    ///
    /// `origin` labels the run's argv with who claimed the launch
    /// (`-ductLaunchOrigin`, written beside the launch id). It is taken here
    /// rather than offered as an option because a caller is always in a
    /// position to say who it is, and a run that reaches the host unlabelled
    /// is indistinguishable from one this crate never started. Attribution
    /// only — never authority: see [`crate::launch::markers`].
    pub fn new(
        plan: &'plan LaunchPlan,
        scenario: MissionRef,
        origin: LaunchOrigin,
    ) -> Result<Self, PreflightErr> {
        ensure_plan_role(plan, EngineRole::Dedicated)?;
        ensure_qualified(EngineRole::Dedicated, plan.executable())?;
        let profile_root = match plan.profile() {
            LaunchProfile::Directory(dir) => dir.clone(),
            LaunchProfile::EngineDefault => {
                return Err(PreflightErr::ProfileNotPlanned {
                    role: EngineRole::Dedicated,
                });
            }
        };
        Ok(Self {
            plan,
            scenario,
            profile_root,
            host: HostSettings::default(),
            options: DedicatedOptions::default(),
            origin,
            budget: DEFAULT_BUDGET,
            capture_console: true,
        })
    }

    /// Replace the default hosting surface of the generated config.
    #[must_use]
    pub fn with_host(mut self, host: HostSettings) -> Self {
        self.host = host;
        self
    }

    /// Replace the proven-baseline executable options.
    #[must_use]
    pub fn with_options(mut self, options: DedicatedOptions) -> Self {
        self.options = options;
        self
    }

    /// Replace the default readiness budget.
    #[must_use]
    pub const fn with_budget(mut self, budget: ReadinessTimeout) -> Self {
        self.budget = budget;
        self
    }

    /// Discard the launcher's console capture files. Foreground forwarding
    /// and the engine's own readiness log remain available.
    #[cfg(unix)]
    #[must_use]
    pub const fn without_console_capture(mut self) -> Self {
        self.capture_console = false;
        self
    }

    /// Spawn the server, wait for its ready marker, and stop it.
    pub fn run(&self) -> Result<DedicatedSessionReport, LaunchErr> {
        let (mut report, mut supervised) = self.launch()?;
        let stop = supervised.stop(Self::SETTLE)?;
        report.process = supervised.state()?;
        report.stop = Some(stop);
        Ok(report)
    }

    /// Spawn the server, wait for its ready marker, and hand the running
    /// host back — the shape a join test builds on.
    pub fn run_held(&self) -> Result<(DedicatedSessionReport, RunningRun), LaunchErr> {
        let (report, supervised) = self.launch()?;
        let launch_id = LaunchId::from_token(&report.launch_id);
        Ok((report, RunningRun::new(supervised, &launch_id)))
    }

    fn launch(&self) -> Result<(DedicatedSessionReport, Supervised), LaunchErr> {
        let mut spawned = self.spawn(Console::Captured)?;
        let watch = self.watch(&spawned.launch_id);
        let (finding, ready_log) =
            await_verdict_or_cleanup(&mut spawned.supervised, &watch, self.budget)?;
        spawned.ready(finding.signal, ready_log)
    }

    fn spawn(&self, console: Console) -> Result<Spawned, LaunchErr> {
        ensure_machine(self.plan)?;
        std::fs::create_dir_all(&self.profile_root).map_err(|source| {
            PreflightErr::ProfileUnusable {
                path: self.profile_root.clone(),
                source,
            }
        })?;
        ensure_profile_free(&self.profile_root)?;

        let binding_reservation = reserve_udp_binding(&self.host)?;
        let bind_port = binding_reservation.port();
        let launch_id = LaunchId::generate();
        let mut args: Vec<OsString> = vec![
            "-profile".into(),
            EnginePath::plain(&self.profile_root).into(),
            "-addonsDir".into(),
            self.plan.addons_dir_argument().into(),
        ];
        let config_path = if self.plan.loads_checkout() {
            let binding = HostSettings {
                bind_address: self.host.bind_address,
                bind_port: self.host.bind_port,
                ..HostSettings::default()
            };
            if self.host != binding {
                return Err(PreflightErr::CheckoutHostSettings.into());
            }
            let address = SocketAddr::new(self.host.address(), bind_port.get());
            args.extend([
                "-createDB".into(),
                "-addons".into(),
                self.plan.game_addons_argument(self.options.helper).into(),
                "-server".into(),
                self.scenario.as_str().into(),
                "-addr".into(),
                address.to_string().into(),
            ]);
            if !self.options.backend.no_backend {
                args.push("-noBackend".into());
            }
            None
        } else {
            let config = server_config(
                self.plan.target(),
                self.plan.resolved(),
                self.scenario.as_str(),
                bind_port,
                &self.host,
            );
            let path = self
                .profile_root
                .join(format!("duct-server-{}.json", launch_id.token()));
            write_server_config(&path, &config).map_err(|source| {
                PreflightErr::ConfigUnwritable {
                    path: path.clone(),
                    source,
                }
            })?;
            args.push("-config".into());
            args.push(EnginePath::plain(&path).into());
            Some(path)
        };
        let (output_log, stdout) = self.open_capture("stdout", &launch_id)?;
        let (error_log, stderr) = self.open_capture("stderr", &launch_id)?;

        self.options.push_args(&mut args);
        args.push(launch_id.argument().into());
        args.push(self.origin.argument().into());

        let mut command = Command::new(self.plan.executable());
        command.current_dir(self.plan.working_dir()).args(&args);
        let captures = console.wire(&mut command, stdout, stderr);
        #[cfg(windows)]
        {
            use std::os::windows::process::CommandExt;
            const CREATE_NO_WINDOW: u32 = 0x0800_0000;
            command.creation_flags(CREATE_NO_WINDOW);
        }

        // Keep the exact binding unavailable to other cooperative launchers
        // through every fallible preparation step. The close-to-spawn handoff
        // necessarily has a small race because the engine cannot adopt this
        // socket, but dropping it any earlier only widens that window.
        drop(binding_reservation);
        let supervised = Supervised::spawn(&mut command, self.plan.executable())?;
        Ok(Spawned {
            supervised,
            launch_id,
            bind_port,
            config_path,
            output_log,
            error_log,
            captures,
        })
    }

    fn open_capture(
        &self,
        stream: &'static str,
        launch_id: &LaunchId,
    ) -> Result<(PathBuf, Option<File>), PreflightErr> {
        if !self.capture_console {
            return Ok(("/dev/null".into(), None));
        }
        let path = self
            .profile_root
            .join(format!("duct-{stream}-{}.log", launch_id.token()));
        let file = File::create_new(&path).map_err(|source| PreflightErr::CaptureUnwritable {
            stream,
            path: path.clone(),
            source,
        })?;
        Ok((path, Some(file)))
    }

    fn watch<'run>(&self, launch_id: &'run LaunchId) -> Watch<'run> {
        // Everon validates the arena snapshots after the engine enters GAME.
        let mission = self.scenario.as_str().rsplit('}').next();
        let everon = self.plan.target_identity().id.as_deref() == Some("MilSlopEveron")
            && mission.is_some_and(|path| path.eq_ignore_ascii_case("Missions/MS_Everon.conf"));
        Watch {
            profile_dir: self.profile_root.clone(),
            token: launch_id.token(),
            settles: if everon {
                &[LogSignal::MilSlopHostStarted]
            } else {
                &[LogSignal::GameMissionLoaded]
            },
            fatal: &[
                LogSignal::Crashed,
                LogSignal::GameAddonMissing,
                LogSignal::GameWorldNotFound,
                LogSignal::GamelibInitFailure,
                LogSignal::GameInitFailed,
            ],
        }
    }
}

#[cfg(unix)]
impl DedicatedSession<'_> {
    /// Run the server as a service's main process: spawn it attached to
    /// this process, wait for its ready marker, and hand the running server
    /// back to [`Serving::wait`] on.
    ///
    /// The server's standard output and error are copied line by line to
    /// `stdout` and `stderr`, and to disk when capture is enabled. It runs in
    /// its own process group, so a terminal's Ctrl+C reaches only this
    /// process; ending it is the job of `stops`. A stop request that
    /// arrives before the ready marker stops the server the settle's way
    /// and returns [`ReadinessErr::Interrupted`].
    pub fn serve<O, E>(
        &self,
        stdout: O,
        stderr: E,
        stops: &StopRequests,
    ) -> Result<(DedicatedSessionReport, Serving), LaunchErr>
    where
        O: Write + Send + 'static,
        E: Write + Send + 'static,
    {
        let mut spawned = self.spawn(Console::Attached)?;
        #[expect(clippy::expect_used, reason = "an attached spawn pipes both streams")]
        let console = {
            let (stdout_capture, stderr_capture) = spawned.captures.take().unzip();
            let (child_stdout, child_stderr) = spawned.supervised.take_output();
            ConsoleCopies(vec![
                ConsoleCopy::start(
                    "stdout",
                    child_stdout.expect("an attached spawn pipes standard output"),
                    stdout_capture,
                    stdout,
                ),
                ConsoleCopy::start(
                    "stderr",
                    child_stderr.expect("an attached spawn pipes standard error"),
                    stderr_capture,
                    stderr,
                ),
            ])
        };

        let watch = self.watch(&spawned.launch_id);
        let interrupted = || stops.received().is_some();
        let (finding, ready_log) =
            match await_verdict(&mut spawned.supervised, &watch, self.budget, &interrupted) {
                Ok(ready) => ready,
                Err(failure) => {
                    let error = if matches!(failure, ReadinessErr::Interrupted { .. }) {
                        match spawned.supervised.stop(Self::SETTLE) {
                            Ok(_) => failure.into(),
                            Err(cleanup) => LaunchErr::Cleanup {
                                failure: Box::new(failure),
                                cleanup,
                            },
                        }
                    } else {
                        cleanup_readiness_failure(&mut spawned.supervised, failure)
                    };
                    // Let the last lines through before the refusal is reported.
                    console.finish();
                    return Err(error);
                }
            };
        match spawned.ready(finding.signal, ready_log) {
            Ok((report, supervised)) => Ok((
                report,
                Serving {
                    supervised,
                    console,
                },
            )),
            Err(error) => {
                console.finish();
                Err(error)
            }
        }
    }
}

/// A ready server attached to this process, until it exits.
#[cfg(unix)]
#[must_use = "a served server keeps running until something waits on it"]
pub struct Serving {
    supervised: Supervised,
    console: ConsoleCopies,
}

#[cfg(unix)]
impl Serving {
    /// The server's pid.
    #[must_use]
    pub const fn pid(&self) -> NonZeroU32 {
        self.supervised.pid
    }

    /// Block until the server exits.
    ///
    /// A stop request in `stops`, received now or before this call, stops
    /// the server the settle's way: SIGTERM, up to
    /// [`StopPolicy::DEDICATED_GRACE`] to save and exit, then SIGKILL. A
    /// server that exits on its own, a crash included, is noticed within
    /// one poll.
    pub fn wait(mut self, stops: &StopRequests) -> Result<ServedExit, LaunchErr> {
        let stopped = loop {
            if self.supervised.exit_status()?.is_some() {
                break None;
            }
            if let Some(signal) = stops.received() {
                break Some((signal, self.supervised.stop(DedicatedSession::SETTLE)?));
            }
            std::thread::sleep(POLL_INTERVAL);
        };
        let status = self.supervised.exit_status()?.ok_or_else(|| {
            crate::launch::error::StopErr::Inspect {
                pid: self.supervised.pid,
                source: std::io::Error::other("the server reported no exit status after it ended"),
            }
        })?;
        Ok(ServedExit {
            status,
            stopped,
            console: self.console.finish(),
        })
    }
}

/// How a served server ended.
#[cfg(unix)]
#[derive(Debug)]
pub struct ServedExit {
    /// The server's own exit status.
    pub status: std::process::ExitStatus,
    /// The stop request that ended the run and how the stop went; `None`
    /// when the server exited on its own.
    pub stopped: Option<(StopSignal, StopOutcome)>,
    /// Console copying that failed along the way. The run itself was
    /// unaffected.
    pub console: Vec<ConsoleCopyErr>,
}

/// A console stream an attached server could not have copied everywhere.
///
/// Never fatal to the run: the copy keeps draining the stream into
/// whatever still works, because a server blocked on a full pipe stalls.
#[cfg(unix)]
#[derive(Debug, thiserror::Error)]
#[error("copying the server's {stream} to {destination} failed: {source}")]
pub struct ConsoleCopyErr {
    /// `stdout` or `stderr`.
    pub stream: &'static str,
    /// Where it was being copied.
    pub destination: &'static str,
    #[source]
    pub source: std::io::Error,
}

/// Where the server's console streams go.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
enum Console {
    /// Straight into the capture files. Nothing in this process stands
    /// between the server and its logs, so the server can outlive it.
    Captured,
    /// Through pipes this process copies from, with the server in its own
    /// process group.
    #[cfg(unix)]
    Attached,
}

impl Console {
    /// Wire the command's standard output and error. Returns the capture
    /// files when this process has to write them itself.
    fn wire(
        self,
        command: &mut Command,
        stdout: Option<File>,
        stderr: Option<File>,
    ) -> Option<(File, File)> {
        match self {
            Self::Captured => {
                command
                    .stdout(stdout.map_or_else(Stdio::null, Stdio::from))
                    .stderr(stderr.map_or_else(Stdio::null, Stdio::from));
                None
            }
            #[cfg(unix)]
            Self::Attached => {
                use std::os::unix::process::CommandExt;
                command
                    .stdout(Stdio::piped())
                    .stderr(Stdio::piped())
                    .process_group(0);
                stdout.zip(stderr)
            }
        }
    }
}

/// A spawned server whose readiness is not settled yet.
struct Spawned {
    supervised: Supervised,
    launch_id: LaunchId,
    bind_port: NonZeroU16,
    config_path: Option<PathBuf>,
    output_log: PathBuf,
    error_log: PathBuf,
    /// The capture files, when this process copies the console into them.
    #[cfg_attr(
        windows,
        expect(
            dead_code,
            reason = "only the Unix attached console copies into the capture files"
        )
    )]
    captures: Option<(File, File)>,
}

impl Spawned {
    /// Turn the ready marker into the report, refusing a server that
    /// exited right after it.
    fn ready(
        mut self,
        signal: LogSignal,
        ready_log: PathBuf,
    ) -> Result<(DedicatedSessionReport, Supervised), LaunchErr> {
        let waited = self.supervised.waited();
        let state = match readiness_state(&mut self.supervised, Some(&ready_log)) {
            Ok(state) => state,
            Err(error) => return Err(cleanup_readiness_failure(&mut self.supervised, error)),
        };
        if let ProcessState::Exited { code } = state {
            return Err(ReadinessErr::ExitedAfterReadiness {
                pid: self.supervised.pid,
                milestone: "dedicated-server readiness",
                code,
                console_log: ready_log,
            }
            .into());
        }
        let report = DedicatedSessionReport {
            pid: self.supervised.pid,
            launch_id: self.launch_id.token().to_string(),
            config_path: self.config_path,
            bind_port: self.bind_port,
            ready_marker: if signal == LogSignal::MilSlopHostStarted {
                LogSignal::MIL_SLOP_HOST_STARTED
            } else {
                LogSignal::GAME_MISSION_LOADED_MARKER
            },
            ready_log,
            output_log: self.output_log,
            error_log: self.error_log,
            waited,
            process: state,
            stop: None,
        };
        Ok((report, self.supervised))
    }
}

/// The threads copying an attached server's console streams.
#[cfg(unix)]
struct ConsoleCopies(Vec<ConsoleCopy>);

#[cfg(unix)]
impl ConsoleCopies {
    /// How long, once the server has ended, its streams may take to reach
    /// end of file.
    const DRAIN: Duration = Duration::from_secs(5);

    /// Wait for every stream to end — the server's exit closes them — and
    /// collect what failed. Bounded: a stream something else still holds
    /// open is reported instead of waited on.
    fn finish(self) -> Vec<ConsoleCopyErr> {
        let started = Instant::now();
        let mut failures = Vec::new();
        for copy in self.0 {
            while !copy.thread.is_finished() && started.elapsed() < Self::DRAIN {
                std::thread::sleep(Duration::from_millis(50));
            }
            if !copy.thread.is_finished() {
                failures.push(ConsoleCopyErr {
                    stream: copy.stream,
                    destination: "the end of the stream",
                    source: std::io::Error::other("the stream stayed open after the server ended"),
                });
                continue;
            }
            match copy.thread.join() {
                Ok(mut found) => failures.append(&mut found),
                Err(_) => failures.push(ConsoleCopyErr {
                    stream: copy.stream,
                    destination: "this process",
                    source: std::io::Error::other("the copying thread panicked"),
                }),
            }
        }
        failures
    }
}

/// One console stream being copied.
#[cfg(unix)]
struct ConsoleCopy {
    stream: &'static str,
    thread: JoinHandle<Vec<ConsoleCopyErr>>,
}

#[cfg(unix)]
impl ConsoleCopy {
    fn start(
        stream: &'static str,
        source: impl Read + Send + 'static,
        capture: Option<File>,
        sink: impl Write + Send + 'static,
    ) -> Self {
        Self {
            stream,
            thread: std::thread::spawn(move || Self::copy(stream, source, capture, sink)),
        }
    }

    /// Copy whole lines to the capture file and the sink until end of file.
    ///
    /// Whole lines, so another writer to the same sink never splits one.
    /// A destination that fails is dropped and reported, never waited on:
    /// the stream keeps draining into whatever still works.
    fn copy(
        stream: &'static str,
        source: impl Read,
        mut capture: Option<File>,
        mut sink: impl Write,
    ) -> Vec<ConsoleCopyErr> {
        let mut failures = Vec::new();
        let mut forwarding = true;
        let mut reader = BufReader::new(source);
        let mut line = Vec::new();
        loop {
            line.clear();
            match reader.read_until(b'\n', &mut line) {
                Ok(0) => break,
                Ok(_) => {}
                Err(source) => {
                    failures.push(ConsoleCopyErr {
                        stream,
                        destination: "this process",
                        source,
                    });
                    break;
                }
            }
            if let Some(file) = &mut capture
                && let Err(source) = file.write_all(&line)
            {
                capture = None;
                failures.push(ConsoleCopyErr {
                    stream,
                    destination: "its capture file",
                    source,
                });
            }
            if forwarding && let Err(source) = sink.write_all(&line).and_then(|()| sink.flush()) {
                forwarding = false;
                failures.push(ConsoleCopyErr {
                    stream,
                    destination: "this process's output",
                    source,
                });
            }
        }
        failures
    }
}

fn write_server_config(
    path: &std::path::Path,
    value: &impl serde::Serialize,
) -> std::io::Result<()> {
    let bytes = serde_json::to_vec_pretty(value)?;
    let mut options = File::options();
    #[cfg(unix)]
    options.mode(0o600);
    options
        .write(true)
        .create_new(true)
        .open(path)?
        .write_all(&bytes)
}

/// Reserve the exact server binding until the engine is ready to claim it.
fn reserve_udp_binding(host: &HostSettings) -> Result<UdpReservation, PreflightErr> {
    let address = host.address();
    UdpReservation::reserve(address, host.bind_port).map_err(|source| {
        if let Some(port) = host.bind_port {
            PreflightErr::PortUnavailable {
                address,
                port,
                source,
            }
        } else {
            PreflightErr::PortUnallocatable { address, source }
        }
    })
}

/// The hosting configuration for one plan, pinned to the plan's exact
/// installed revisions.
fn server_config(
    target: &PlannedAddon,
    resolved: &[PlannedAddon],
    scenario: &str,
    bind_port: NonZeroU16,
    host: &HostSettings,
) -> ServerConfig {
    let listed = |addon: &PlannedAddon| match addon.provenance {
        AddonProvenance::BaseGame | AddonProvenance::ExtraRoot => false,
        AddonProvenance::Store(_) | AddonProvenance::ProjectRoot | AddonProvenance::Acquired => {
            addon.version.is_some()
        }
    };
    let mut mods = Vec::new();
    if listed(target) {
        mods.push(mod_entry(target));
    }
    for addon in resolved {
        if addon.id != target.id && listed(addon) {
            mods.push(mod_entry(addon));
        }
    }
    ServerConfig::new(
        ServerEndpoint::new(host.address(), bind_port),
        host.public_address,
        ServerGameConfig {
            name: host.name.clone(),
            password: host
                .password
                .as_ref()
                .map_or_else(String::new, |password| password.expose().to_owned()),
            password_admin: host
                .admin_password
                .as_ref()
                .map_or_else(String::new, |password| password.expose().to_owned()),
            admins: host.admins.clone(),
            scenario_id: scenario.to_owned(),
            max_players: host.max_players,
            visible: host.visible,
            game_properties: ServerGameProperties {
                fast_validation: host.fast_validation,
                battleye: host.battl_eye,
            },
            mods,
        },
    )
}

fn mod_entry(addon: &PlannedAddon) -> ServerModConfig {
    ServerModConfig {
        mod_id: addon.id,
        name: addon.name.clone().unwrap_or_else(|| addon.id.to_string()),
        version: addon.version.clone(),
    }
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    clippy::indexing_slicing,
    reason = "dedicated-config tests use fail-fast extraction and fixed JSON-array indexing as assertion oracles"
)]
mod tests {
    use super::*;
    use crate::StoreDisposition;

    fn planned(
        id: &str,
        name: Option<&str>,
        version: Option<&str>,
        provenance: AddonProvenance,
    ) -> PlannedAddon {
        PlannedAddon {
            id: id.parse().expect("valid fixture GUID"),
            name: name.map(str::to_string),
            version: version.map(|raw| raw.parse().expect("valid fixture version")),
            path: PathBuf::from("unused"),
            root: PathBuf::from("unused"),
            provenance,
        }
    }

    #[test]
    fn the_config_pins_store_revisions_and_never_lists_base_or_checkout_guids() {
        let target = planned(
            "AAAAAAAAAAAAAAAA",
            Some("Target"),
            None,
            AddonProvenance::ProjectRoot,
        );
        let resolved = [
            planned(
                "1111111111111111",
                Some("Dep"),
                Some("1.2.3"),
                AddonProvenance::Store(StoreDisposition::Present),
            ),
            planned(
                "58D0FB3206B6F859",
                Some("ArmaReforger"),
                Some("1.7.0.54"),
                AddonProvenance::BaseGame,
            ),
            planned(
                "2222222222222222",
                Some("LiveCheckout"),
                None,
                AddonProvenance::ExtraRoot,
            ),
        ];
        let port = NonZeroU16::new(52_701).expect("nonzero");
        let host = HostSettings::default();
        let config = server_config(
            &target,
            &resolved,
            "{AAAAAAAAAAAAAAAA}Missions/Only.conf",
            port,
            &host,
        );

        let json = serde_json::to_value(&config).expect("the config serializes");
        assert_eq!(json["bindAddress"], "127.0.0.1", "loopback bind");
        assert_eq!(json["bindPort"], 52_701);
        assert_eq!(json["game"]["visible"], false);
        assert_eq!(json["game"]["gameProperties"]["battlEye"], false);
        assert_eq!(
            json["game"]["scenarioId"],
            "{AAAAAAAAAAAAAAAA}Missions/Only.conf"
        );

        let mods = json["game"]["mods"].as_array().expect("mods array");
        assert_eq!(
            mods.len(),
            1,
            "only the pinned store dependency is listed: an unversioned checkout target is \
             absent, because the server verifies listed GUIDs against the Workshop and refuses \
             unpublished ones (live 2026-08-16): {mods:?}"
        );
        assert_eq!(mods[0]["modId"], "1111111111111111");
        assert_eq!(
            mods[0]["version"], "1.2.3",
            "a store dependency is pinned to its exact installed revision"
        );

        // A published (revisioned) target is listed first and pinned —
        // the shape the live dedicated driver hosts.
        let published = planned(
            "BBBBBBBBBBBBBBBB",
            Some("Published"),
            Some("2.0.0"),
            AddonProvenance::Store(StoreDisposition::Present),
        );
        let json = serde_json::to_value(server_config(&published, &[], "ref", port, &host))
            .expect("serializes");
        let mods = json["game"]["mods"].as_array().expect("mods array");
        assert_eq!(mods.len(), 1);
        assert_eq!(mods[0]["modId"], "BBBBBBBBBBBBBBBB");
        assert_eq!(mods[0]["version"], "2.0.0");
    }

    /// The host surface lands in the JSON: names, passwords, visibility,
    /// and a fixed bind port when one is chosen.
    #[test]
    fn host_settings_shape_the_generated_config() {
        let target = planned(
            "AAAAAAAAAAAAAAAA",
            Some("T"),
            None,
            AddonProvenance::ProjectRoot,
        );
        let host = HostSettings {
            name: "duct test host".to_string(),
            password: Some(Password::parse("gamePassword", "join-pw").expect("nonempty")),
            admin_password: Some(Password::parse("passwordAdmin", "admin-pw").expect("nonempty")),
            max_players: NonZeroU16::new(8).expect("nonzero"),
            visible: true,
            ..HostSettings::default()
        };
        let port = NonZeroU16::new(2001).expect("nonzero");
        let json = serde_json::to_value(server_config(&target, &[], "ref", port, &host))
            .expect("serializes");
        assert_eq!(json["game"]["name"], "duct test host");
        assert_eq!(json["game"]["password"], "join-pw");
        assert_eq!(json["game"]["passwordAdmin"], "admin-pw");
        assert_eq!(json["game"]["maxPlayers"], 8);
        assert_eq!(json["game"]["visible"], true);
        assert_eq!(json["bindPort"], 2001);
    }
}
