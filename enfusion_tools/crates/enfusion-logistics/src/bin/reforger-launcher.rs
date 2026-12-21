//! reforger-launcher - Command-line interface
//! ===========================================
//!
//! Launch the Arma Reforger game client (standalone, hosting, or
//! joining), dedicated server, or Enfusion Workbench against a
//! validated launch plan: the store is
//! discovered, the plan is prepared with acquisition refused — in an
//! explicit profile when one is given — and the process is spawned,
//! watched to its verdict, and stopped unless asked otherwise.
//!
//! The binary consumes only the crates' public APIs, so everything it
//! prints is available to library consumers unchanged. Every successful
//! command writes pretty JSON to standard output.

use std::{
    io::{self, Write},
    net::{IpAddr, Ipv4Addr, SocketAddr},
    num::{NonZeroU16, NonZeroU32, NonZeroU64},
    path::{Path, PathBuf},
    process::ExitCode,
    time::Duration,
};

use clap::{Args, Parser, Subcommand};
#[cfg(unix)]
use enfusion_logistics::launch::{dedicated::ServedExit, runtime::StopRequests};
use enfusion_logistics::{
    Acquire, AcquiredContent, AddonStore, ArgvEvidence, EffectiveProfile, EndpointAttribution,
    EndpointConfig, EndpointSource, EndpointUnknown, EngineProcess, EngineRole, GameOutcome,
    LaunchOrigin, LaunchPlan, ModId, ProcessState, ProjectRef, ReadinessTimeout, StopOutcome,
    WorkbenchEndpointStatus, WorkbenchEndpoints,
    launch::{
        DedicatedOptions,
        arguments::{
            display, logging,
            session::ConnectTarget,
            value::{ListName, Password},
            workbench::{self as wb, WbModule},
        },
        dedicated::{AdminId, Admins, DedicatedSession, DedicatedSessionReport, HostSettings},
        game::{ClientTarget, GameMode, GameOptions, GameSession, GameSessionReport, MissionRef},
        options::{WindowMode, WindowPosition, WindowSize},
        runtime::{RunningRun, host},
        workbench::{ModuleLoad, ModuleOpen, WorkbenchSession, WorkbenchSessionReport},
    },
};
use serde_json::{Value, json};

type CliResult<T = ()> = Result<T, Box<dyn std::error::Error>>;

#[expect(
    clippy::print_stderr,
    reason = "the CLI entrypoint reports its error chain on stderr while reserving stdout for JSON"
)]
fn main() -> ExitCode {
    match Cli::parse().command.run() {
        Ok(code) => code,
        Err(error) => {
            eprintln!("error: {error}");
            let mut source = error.source();
            while let Some(cause) = source {
                eprintln!("  caused by: {cause}");
                source = cause.source();
            }
            ExitCode::FAILURE
        }
    }
}

#[derive(Parser)]
#[command(
    name = "reforger-launcher",
    version,
    about = "Launch Arma Reforger roles against a validated launch plan",
    after_help = "Every successful command writes pretty JSON to standard output.\n\
                  Exit codes: 0 success, 1 command failure, 2 usage error.\n\
                  `dedicated --foreground` instead passes the server's console through \
                  and exits with the server's own status once it was ready.",
    arg_required_else_help = true
)]
struct Cli {
    #[command(subcommand)]
    command: Command,
}

#[derive(Subcommand)]
enum Command {
    /// Launch the game client standalone and wait for its outcome.
    ///
    /// Without a mission argument the client boots to the main menu with
    /// the target add-on loaded.
    Client {
        #[command(flatten)]
        project: ProjectArgs,

        #[command(flatten)]
        mission: MissionArgs,

        /// Launch into a scratch profile directory instead of the engine
        /// default. The plan is resolved for it, so the add-on space
        /// stays the one the plan proved.
        #[arg(long, value_name = "DIR")]
        profile: Option<PathBuf>,

        #[command(flatten)]
        window: WindowArgs,

        #[command(flatten)]
        run: RunArgs,
    },

    /// Launch a listen server: host and play the scenario in one
    /// process.
    Host {
        #[command(flatten)]
        project: ProjectArgs,

        #[command(flatten)]
        scenario: ScenarioArgs,

        /// Launch into a scratch profile directory instead of the engine
        /// default.
        #[arg(long, value_name = "DIR")]
        profile: Option<PathBuf>,

        #[command(flatten)]
        window: WindowArgs,

        #[command(flatten)]
        run: RunArgs,
    },

    /// Join a running server as a replication client.
    Join {
        #[command(flatten)]
        project: ProjectArgs,

        /// The server endpoint, as ip:port.
        #[arg(value_name = "ADDRESS")]
        address: SocketAddr,

        /// Player name to join with.
        #[arg(long, value_name = "NAME")]
        user_name: Option<String>,

        /// Launch into a scratch profile directory instead of the engine
        /// default.
        #[arg(long, value_name = "DIR")]
        profile: Option<PathBuf>,

        #[command(flatten)]
        window: WindowArgs,

        #[command(flatten)]
        run: RunArgs,
    },

    /// Launch the dedicated server and wait for its ready marker.
    Dedicated(DedicatedArgs),

    /// Launch the Workbench and wait for process startup.
    Workbench {
        #[command(flatten)]
        project: ProjectArgs,

        /// Launch into a scratch profile directory instead of the engine
        /// default.
        #[arg(long, value_name = "DIR")]
        profile: Option<PathBuf>,

        /// NET API endpoint: `off`, `on` (engine default 5775), or an
        /// explicit port. Supplying either endpoint option generates a
        /// per-launch -forcesettings file and refuses held ports at
        /// preflight. It does not wait for protocol callability. Omitting
        /// both endpoint options leaves the Workbench on its registry settings.
        #[arg(
            long,
            value_name = "off|on|PORT",
            value_parser = parse_endpoint
        )]
        net_api: Option<EndpointConfig>,

        /// LSP endpoint: `off`, `on` (engine default 5776), or an
        /// explicit port.
        #[arg(
            long,
            value_name = "off|on|PORT",
            value_parser = parse_endpoint
        )]
        lsp: Option<EndpointConfig>,

        /// Open a module interactively on startup (e.g. worldEditor).
        #[arg(long, value_name = "MODULE", value_parser = parse_wb_module)]
        module: Option<WbModule>,

        /// Load a world (.ent) in the opened module; readiness then
        /// waits for the world-loaded line instead of the startup
        /// marker.
        #[arg(
            long,
            value_name = "PATH",
            requires = "module",
            conflicts_with = "open"
        )]
        world: Option<String>,

        /// Load any other file in the opened module.
        #[arg(long, value_name = "PATH", requires = "module")]
        open: Option<String>,

        /// Run a Workbench plugin inside the opened module.
        #[arg(long, value_name = "NAME", requires = "module")]
        plugin: Option<String>,

        #[command(flatten)]
        run: RunArgs,
    },

    /// List every recognized engine process with whatever its own argv
    /// proves: launch markers and the profile it committed to.
    ///
    /// Attribution, never authority: this labels processes; it cannot
    /// stop them, and nothing here holds a handle.
    Ps,

    /// Emergency stop of an engine process by pid.
    ///
    /// Authority is earned by verification: a handle is pinned to the
    /// pid, the image is read back through it, and only an engine
    /// image (client, dedicated server, Workbench, `CrashReporter`) is
    /// acted on — anything else refuses. Default is a close request
    /// with a bounded grace, then termination.
    Stop {
        /// The pid to stop.
        #[arg(value_name = "PID")]
        pid: NonZeroU32,

        /// Terminate immediately, with no close request.
        #[arg(long)]
        force: bool,

        /// Seconds the close request gets before termination.
        #[arg(
            long,
            value_name = "SECONDS",
            default_value_t = 10,
            conflicts_with = "force"
        )]
        grace: u64,
    },
}

/// Which project the launch is for, and where the store may vendor from.
#[derive(Args)]
struct ProjectArgs {
    /// Explicit .gproj project file.
    #[arg(
        long,
        value_name = "FILE",
        required_unless_present = "guid",
        conflicts_with = "guid"
    )]
    gproj: Option<PathBuf>,

    /// Add-on GUID, resolved against the host with the
    /// exactly-one-provider proof.
    #[arg(long, value_name = "MOD_ID")]
    guid: Option<ModId>,

    /// Additional read-only source directory (a dev tree) the store may
    /// vendor from. Repeatable. Sources are scanned, never emitted.
    #[arg(long = "source", value_name = "DIR")]
    sources: Vec<PathBuf>,

    /// Update this project's Workshop dependencies in the game client's installation.
    #[arg(long, conflicts_with = "addon_version")]
    update_addons: bool,

    /// Use this exact Workshop revision for this launch. Repeat for more add-ons.
    #[arg(long, value_name = "GUID=VERSION")]
    addon_version: Vec<String>,
}

impl ProjectArgs {
    fn reference(&self) -> CliResult<ProjectRef> {
        if let Some(gproj) = &self.gproj {
            // Planning refuses relative project paths; the
            // command line has a working directory, so resolve against
            // it here at the boundary.
            return Ok(ProjectRef::Gproj(std::path::absolute(gproj)?));
        }
        let Some(guid) = self.guid else {
            return Err("expected exactly one of --gproj and --guid".into());
        };
        Ok(ProjectRef::Guid(guid))
    }

    /// Prepare the plan — in an explicit profile when one was given, so
    /// resolution proves the add-on space that profile implies.
    fn prepare(&self, role: EngineRole, profile: Option<&PathBuf>) -> CliResult<LaunchPlan> {
        let reference = self.reference()?;
        let mut store = match &reference {
            ProjectRef::Gproj(path) => AddonStore::discover_for_project(&path.canonicalize()?)?,
            ProjectRef::Guid(_) => AddonStore::discover()?,
        };
        for source in &self.sources {
            store = store.with_source(source);
        }
        let addons = Acquire::from_options(self.update_addons, &self.addon_version)?;
        match profile {
            None => Ok(store.prepare(role, reference, addons)?),
            Some(profile) => Ok(store.prepare_in_profile(
                role,
                reference,
                addons,
                std::path::absolute(profile)?,
            )?),
        }
    }
}

/// Everything a dedicated-server launch takes.
#[derive(Args)]
struct DedicatedArgs {
    #[command(flatten)]
    project: ProjectArgs,

    #[command(flatten)]
    content: ContentArgs,

    #[command(flatten)]
    scenario: ScenarioArgs,

    /// Profile root for -profile, the config, and captured output.
    /// Keep it short: deep paths crash the engine at init.
    #[arg(long, value_name = "DIR")]
    profile: PathBuf,

    #[command(flatten)]
    hosting: HostArgs,

    #[command(flatten)]
    options: ServerOptionArgs,

    #[command(flatten)]
    run: RunArgs,

    /// Stay attached to the server until it exits, as the main process of
    /// a service. Its standard output and error pass through to the
    /// launcher's as well as into the captured logs, and the launcher's own
    /// ready and exit reports are single JSON lines on standard error.
    /// SIGTERM or SIGINT stops the server with SIGTERM, then SIGKILL after
    /// 90 seconds. Once the server was ready, the exit status is the
    /// server's own (128 + N when signal N ended it); a server that never
    /// got ready exits 1.
    #[cfg(unix)]
    #[arg(long, conflicts_with = "keep_running")]
    foreground: bool,

    /// Forward the server's console without storing duplicate launcher logs in the profile.
    #[cfg(unix)]
    #[arg(long, requires = "foreground")]
    no_console_capture: bool,
}

impl DedicatedArgs {
    fn run(self) -> CliResult<ExitCode> {
        let plan = self.content.prepare(&self.project, &self.profile)?;
        let scenario = self.scenario.scenario(&plan)?;
        let mut session = DedicatedSession::new(&plan, scenario, LaunchOrigin::Cli)?
            .with_host(self.hosting.settings()?)
            .with_options(self.options.options());
        if let Some(budget) = self.run.budget()? {
            session = session.with_budget(budget);
        }
        #[cfg(unix)]
        if self.foreground {
            if self.no_console_capture {
                session = session.without_console_capture();
            }
            return serve(&session);
        }
        if self.run.keep_running {
            let (report, held) = session.run_held()?;
            let mut value = dedicated_report_json(&report);
            mark_kept_running(&mut value, &held);
            drop(held);
            write_json(&value)?;
        } else {
            write_json(&dedicated_report_json(&session.run()?))?;
        }
        Ok(ExitCode::SUCCESS)
    }
}

/// Where a dedicated launch takes its server and add-ons from when it
/// discovers neither.
#[derive(Args)]
struct ContentArgs {
    /// Run this dedicated-server executable instead of the Steam-discovered
    /// one. It runs from its own folder, where it finds the base game in
    /// ./addons. Needs --addons-from.
    #[arg(long, value_name = "FILE", requires = "addons_from")]
    server: Option<PathBuf>,

    /// Take every add-on from this folder, the one given to
    /// `reforger-quartermaster acquire --target`, instead of the store, with
    /// no Steam or client Workshop discovery. Each add-on is pinned to its
    /// installed revision, so the server downloads nothing. Needs --server.
    #[arg(
        long,
        value_name = "DIR",
        requires = "server",
        conflicts_with_all = ["sources", "update_addons", "addon_version"]
    )]
    addons_from: Option<PathBuf>,
}

impl ContentArgs {
    fn prepare(&self, project: &ProjectArgs, profile: &Path) -> CliResult<LaunchPlan> {
        match (&self.server, &self.addons_from) {
            (Some(server), Some(acquired)) => Ok(AcquiredContent::new(server, acquired)?
                .prepare(project.reference()?, std::path::absolute(profile)?)?),
            (None, None) => project.prepare(EngineRole::Dedicated, Some(&profile.to_path_buf())),
            _ => Err("--server and --addons-from must be given together".into()),
        }
    }
}

/// The dedicated-server executable's own options.
#[derive(Args)]
struct ServerOptionArgs {
    /// Cap the server's frame rate (-maxFPS); 30 when omitted.
    #[arg(long, value_name = "FPS")]
    max_fps: Option<NonZeroU32>,

    /// Log performance statistics, the player count among them, every MS
    /// milliseconds (-logStats).
    #[arg(long, value_name = "MS")]
    log_stats: Option<NonZeroU64>,
}

impl ServerOptionArgs {
    fn options(&self) -> DedicatedOptions {
        let mut options = DedicatedOptions::default();
        if let Some(fps) = self.max_fps {
            options.max_fps = Some(display::MaxFps(fps));
        }
        if let Some(interval) = self.log_stats {
            options.log_stats = Some(logging::LogStats(Some(interval)));
        }
        options
    }
}

/// Mission choice where a menu boot is a valid default.
#[derive(Args)]
struct MissionArgs {
    /// Mission or scenario reference, passed through as given.
    #[arg(long, value_name = "REF", conflicts_with = "auto_mission")]
    mission: Option<String>,

    /// Auto-select the target's only mission; none or several refuse.
    #[arg(long)]
    auto_mission: bool,
}

impl MissionArgs {
    fn client_target(&self, plan: &LaunchPlan) -> CliResult<ClientTarget> {
        if let Some(reference) = &self.mission {
            return Ok(ClientTarget::Mission(MissionRef::explicit(reference)?));
        }
        if self.auto_mission {
            return Ok(ClientTarget::Mission(MissionRef::auto(plan)?));
        }
        Ok(ClientTarget::Menu)
    }
}

/// Scenario choice where the launch demands one.
#[derive(Args)]
#[group(id = "scenario_choice", required = true, multiple = false)]
struct ScenarioArgs {
    /// Scenario reference, passed through as given.
    #[arg(long, value_name = "REF", group = "scenario_choice")]
    mission: Option<String>,

    /// Auto-select the target's only mission; none or several refuse.
    #[arg(long, group = "scenario_choice")]
    auto_mission: bool,
}

impl ScenarioArgs {
    fn scenario(&self, plan: &LaunchPlan) -> CliResult<MissionRef> {
        if let Some(reference) = &self.mission {
            return Ok(MissionRef::explicit(reference)?);
        }
        Ok(MissionRef::auto(plan)?)
    }
}

/// Presentation overrides for the game executable.
#[derive(Args)]
struct WindowArgs {
    /// Start windowed instead of fullscreen.
    #[arg(long)]
    windowed: bool,

    /// Window width; needs --windowed.
    #[arg(long, value_name = "PX", requires = "windowed")]
    width: Option<NonZeroU32>,

    /// Window height; needs --windowed.
    #[arg(long, value_name = "PX", requires = "windowed")]
    height: Option<NonZeroU32>,

    /// Window x position; needs --windowed.
    #[arg(long, value_name = "PX", requires = "windowed")]
    pos_x: Option<i32>,

    /// Window y position; needs --windowed.
    #[arg(long, value_name = "PX", requires = "windowed")]
    pos_y: Option<i32>,

    /// Cap the frame rate.
    #[arg(long, value_name = "FPS")]
    max_fps: Option<NonZeroU32>,

    /// Prevent window focus stealing on initialization.
    #[arg(long)]
    no_focus: bool,

    /// Keep rendering and updating while unfocused.
    #[arg(long)]
    force_update: bool,
}

impl WindowArgs {
    fn game_options(&self) -> CliResult<GameOptions> {
        let mut options = GameOptions::default();
        if self.windowed {
            let size = match (self.width, self.height) {
                (Some(width), Some(height)) => Some(WindowSize {
                    width: display::ScreenWidth(width),
                    height: display::ScreenHeight(height),
                }),
                (None, None) => None,
                _ => return Err("--width and --height must be given together".into()),
            };
            let position = match (self.pos_x, self.pos_y) {
                (Some(x), Some(y)) => Some(WindowPosition {
                    x: display::PosX(x),
                    y: display::PosY(y),
                }),
                (None, None) => None,
                _ => return Err("--pos-x and --pos-y must be given together".into()),
            };
            options.presentation.window = WindowMode::Windowed { position, size };
        }
        options.presentation.max_fps = self.max_fps.map(display::MaxFps);
        options.presentation.no_focus = self.no_focus;
        options.presentation.force_update = self.force_update;
        Ok(options)
    }
}

/// The generated hosting configuration's operator surface.
#[derive(Args)]
struct HostArgs {
    /// Session name players see.
    #[arg(long, value_name = "NAME")]
    name: Option<String>,

    /// Join password.
    #[arg(long, value_name = "PASSWORD")]
    password: Option<String>,

    /// Read the join password from a file.
    #[arg(
        long,
        conflicts_with = "password",
        requires = "addons_from",
        value_name = "FILE"
    )]
    password_file: Option<PathBuf>,

    /// Admin password.
    #[arg(long, value_name = "PASSWORD")]
    admin_password: Option<String>,

    /// A player the server treats as admin without the admin password: a
    /// Bohemia identity ID or a 64-bit Steam ID. Repeatable, at most 20.
    #[arg(long = "admin", value_name = "ID", value_parser = parse_admin)]
    admins: Vec<AdminId>,

    /// Player capacity written into the configuration.
    #[arg(long, value_name = "N", default_value = "1")]
    max_players: NonZeroU16,

    /// List the session publicly.
    #[arg(long)]
    visible: bool,

    /// Turn `BattlEye` on.
    #[arg(long)]
    battleye: bool,

    /// Bind this IPv4 address instead of loopback; public hosting binds
    /// 0.0.0.0.
    #[arg(long, value_name = "IP")]
    bind_address: Option<Ipv4Addr>,

    /// Bind this UDP port instead of an OS-allocated one; public hosting
    /// uses 2001.
    #[arg(long, value_name = "PORT")]
    bind_port: Option<NonZeroU16>,

    /// The IPv4 address to register with Bohemia's backend for players to
    /// reach. Omitted, the backend detects it.
    #[arg(long, value_name = "IP")]
    public_address: Option<Ipv4Addr>,
}

impl HostArgs {
    fn settings(&self) -> CliResult<HostSettings> {
        let mut host = HostSettings {
            admins: Admins::new(self.admins.iter().cloned())?,
            max_players: self.max_players,
            visible: self.visible,
            battl_eye: self.battleye,
            bind_address: self.bind_address.map(IpAddr::V4),
            bind_port: self.bind_port,
            public_address: self.public_address,
            ..HostSettings::default()
        };
        if let Some(name) = &self.name {
            host.name.clone_from(name);
        }
        if let Some(password) = &self.password {
            host.password = Some(Password::parse("password", password.clone())?);
        }
        if let Some(path) = &self.password_file {
            let text = std::fs::read_to_string(path)?;
            let mut lines = text.lines();
            let password = lines.next().unwrap_or_default();
            if password.trim().is_empty() || password.contains('\r') || lines.next().is_some() {
                return Err("expected one nonblank line in the join password file".into());
            }
            host.password = Some(Password::parse("password", password)?);
        }
        if let Some(password) = &self.admin_password {
            host.admin_password = Some(Password::parse("passwordAdmin", password.clone())?);
        }
        Ok(host)
    }
}

/// Supervision options shared by every launch.
#[derive(Args)]
struct RunArgs {
    /// Readiness budget in seconds, replacing the role's default.
    #[arg(long, value_name = "SECONDS")]
    budget: Option<u64>,

    /// Leave the process running after the verdict instead of stopping
    /// it. The pid and launch id are reported.
    #[arg(long)]
    keep_running: bool,
}

impl RunArgs {
    fn budget(&self) -> CliResult<Option<ReadinessTimeout>> {
        match self.budget {
            Some(seconds) => Ok(Some(ReadinessTimeout::new(Duration::from_secs(seconds))?)),
            None => Ok(None),
        }
    }
}

/// One server admin from the command line.
fn parse_admin(raw: &str) -> Result<AdminId, String> {
    AdminId::parse(raw).map_err(|error| error.to_string())
}

/// A Workbench module name from the command line, matched
/// case-insensitively against the known set.
fn parse_wb_module(raw: &str) -> Result<WbModule, String> {
    WbModule::try_from(raw.to_string()).map_err(|error| error.to_string())
}

/// One endpoint feature from the command line: `off`, `on` (the engine
/// default port), or an explicit port.
fn parse_endpoint(raw: &str) -> Result<EndpointConfig, String> {
    if raw.eq_ignore_ascii_case("off") {
        return Ok(EndpointConfig::Disabled);
    }
    if raw.eq_ignore_ascii_case("on") {
        return Ok(EndpointConfig::Enabled);
    }
    raw.parse::<NonZeroU16>()
        .map(EndpointConfig::EnabledOnPort)
        .map_err(|_| format!("expected `off`, `on`, or a nonzero port, got '{raw}'"))
}

impl Command {
    #[expect(
        clippy::too_many_lines,
        reason = "one dispatch arm per subcommand; each arm is a few lines of wiring"
    )]
    fn run(self) -> CliResult<ExitCode> {
        let reported: CliResult = match self {
            Self::Client {
                project,
                mission,
                profile,
                window,
                run,
            } => {
                let plan = project.prepare(EngineRole::Game, profile.as_ref())?;
                let target = mission.client_target(&plan)?;
                let mut session =
                    GameSession::new(&plan, GameMode::Client(target), LaunchOrigin::Cli)?
                        .with_options(window.game_options()?);
                if let Some(budget) = run.budget()? {
                    session = session.with_budget(budget);
                }
                run_game(&session, run.keep_running)
            }
            Self::Host {
                project,
                scenario,
                profile,
                window,
                run,
            } => {
                let plan = project.prepare(EngineRole::Game, profile.as_ref())?;
                let mission = scenario.scenario(&plan)?;
                let mode = GameMode::ListenServer {
                    mission,
                    options: enfusion_logistics::launch::game::ListenOptions::default(),
                };
                let mut session = GameSession::new(&plan, mode, LaunchOrigin::Cli)?
                    .with_options(window.game_options()?);
                if let Some(budget) = run.budget()? {
                    session = session.with_budget(budget);
                }
                run_game(&session, run.keep_running)
            }
            Self::Join {
                project,
                address,
                user_name,
                profile,
                window,
                run,
            } => {
                let plan = project.prepare(EngineRole::Game, profile.as_ref())?;
                let mut options = enfusion_logistics::launch::game::JoinOptions::default();
                if let Some(name) = user_name {
                    options.identity = enfusion_logistics::launch::game::ServerIdentity::Player(
                        enfusion_logistics::launch::arguments::session::UserName(ListName::parse(
                            "-userName",
                            name,
                        )?),
                    );
                }
                let mode = GameMode::Join {
                    target: ConnectTarget::Endpoint(address),
                    options,
                };
                let mut session = GameSession::new(&plan, mode, LaunchOrigin::Cli)?
                    .with_options(window.game_options()?);
                if let Some(budget) = run.budget()? {
                    session = session.with_budget(budget);
                }
                run_game(&session, run.keep_running)
            }
            Self::Dedicated(dedicated) => return dedicated.run(),
            Self::Workbench {
                project,
                profile,
                net_api,
                lsp,
                module,
                world,
                open,
                plugin,
                run,
            } => {
                let plan = project.prepare(EngineRole::Workbench, profile.as_ref())?;
                let mut session = WorkbenchSession::new(&plan, LaunchOrigin::Cli)?;
                if net_api.is_some() || lsp.is_some() {
                    let endpoints = WorkbenchEndpoints::new(
                        net_api.unwrap_or(EndpointConfig::Disabled),
                        lsp.unwrap_or(EndpointConfig::Disabled),
                    )?;
                    session = session.with_endpoints(endpoints);
                }
                if let Some(module) = module {
                    let mut block = ModuleOpen::new(module);
                    if let Some(world) = world {
                        block.load = Some(ModuleLoad::World(wb::Load::try_from(world)?));
                    } else if let Some(file) = open {
                        block.load = Some(ModuleLoad::File(wb::Load::try_from(file)?));
                    }
                    if let Some(plugin) = plugin {
                        block.plugin = Some(wb::Plugin::try_from(plugin)?);
                    }
                    session = session.with_module(block);
                }
                if let Some(budget) = run.budget()? {
                    session = session.with_budget(budget);
                }
                if run.keep_running {
                    let (report, held) = session.run_held()?;
                    let mut value = workbench_report_json(&report);
                    mark_kept_running(&mut value, &held);
                    drop(held);
                    write_json(&value)
                } else {
                    write_json(&workbench_report_json(&session.run()?))
                }
            }
            Self::Ps => {
                let processes = host::engine_processes()?;
                let endpoints = host::workbench_endpoint_status()?;
                write_json(&Value::Array(
                    processes
                        .iter()
                        .map(|process| {
                            let mut row = engine_process_json(process);
                            if let Some(status) = endpoints
                                .iter()
                                .find(|status| status.pid == process.process.pid)
                                && let Value::Object(map) = &mut row
                            {
                                map.insert("endpoints".into(), endpoint_status_json(status));
                            }
                            row
                        })
                        .collect(),
                ))
            }
            Self::Stop { pid, force, grace } => {
                let grace = (!force).then(|| Duration::from_secs(grace));
                let stopped = host::stop_engine_pid(pid, grace)?;
                write_json(&json!({
                    "pid": stopped.pid.get(),
                    "image": stopped.image,
                    "outcome": stop_json(stopped.outcome),
                }))
            }
        };
        reported.map(|()| ExitCode::SUCCESS)
    }
}

/// Serve the dedicated server in the foreground until it exits, and exit
/// as it did.
#[cfg(unix)]
fn serve(session: &DedicatedSession<'_>) -> CliResult<ExitCode> {
    let stops = StopRequests::install()?;
    let (report, serving) = session.serve(io::stdout(), io::stderr(), &stops)?;
    let mut ready = dedicated_report_json(&report);
    if let Value::Object(map) = &mut ready {
        map.insert("event".into(), json!("ready"));
    }
    write_json_line(&ready)?;
    let ended = serving.wait(&stops)?;
    write_json_line(&served_exit_json(report.pid, &ended))?;
    Ok(served_exit_code(ended.status))
}

#[cfg(unix)]
fn served_exit_json(pid: NonZeroU32, ended: &ServedExit) -> Value {
    use std::os::unix::process::ExitStatusExt;

    json!({
        "event": "exited",
        "pid": pid.get(),
        "status": match (ended.status.code(), ended.status.signal()) {
            (Some(code), _) => json!({ "code": code }),
            (None, Some(signal)) => json!({ "signal": signal }),
            (None, None) => json!("unknown"),
        },
        "stopped": ended.stopped.map(|(signal, outcome)| json!({
            "signal": signal.name(),
            "outcome": stop_json(outcome),
        })),
        "console_failures": ended
            .console
            .iter()
            .map(ToString::to_string)
            .collect::<Vec<_>>(),
    })
}

/// The server's own status as the launcher's: its exit code, or 128 + N
/// when signal N ended it.
#[cfg(unix)]
fn served_exit_code(status: std::process::ExitStatus) -> ExitCode {
    use std::os::unix::process::ExitStatusExt;

    status
        .code()
        .or_else(|| status.signal().and_then(|signal| signal.checked_add(128)))
        .and_then(|code| u8::try_from(code).ok())
        .map_or(ExitCode::FAILURE, ExitCode::from)
}

/// One compact JSON object on standard error, written under the stream's
/// lock so a copied console line can never split it.
#[cfg(unix)]
fn write_json_line(value: &Value) -> CliResult {
    let stderr = io::stderr();
    let mut output = stderr.lock();
    serde_json::to_writer(&mut output, value)?;
    writeln!(output)?;
    Ok(())
}

/// Run a game session, honoring `--keep-running` by holding and then
/// deliberately releasing the handle after reporting the live process.
fn run_game(session: &GameSession<'_>, keep_running: bool) -> CliResult {
    if keep_running {
        let (report, held) = session.run_held()?;
        let mut value = game_report_json(&report);
        mark_kept_running(&mut value, &held);
        drop(held);
        write_json(&value)
    } else {
        write_json(&game_report_json(&session.run()?))
    }
}

fn mark_kept_running(value: &mut Value, held: &RunningRun) {
    if let Value::Object(map) = value {
        map.insert("kept_running".into(), json!(true));
        map.insert("running_pid".into(), json!(held.pid().get()));
    }
}

#[expect(
    clippy::expect_used,
    reason = "an observed launcher run cannot remain alive for the roughly 584 million years required to exceed u64 milliseconds"
)]
fn report_millis(duration: Duration) -> u64 {
    u64::try_from(duration.as_millis())
        .expect("launcher report durations are bounded below u64::MAX milliseconds")
}

fn game_report_json(report: &GameSessionReport) -> Value {
    json!({
        "pid": report.pid.get(),
        "launch_id": report.launch_id,
        "outcome": game_outcome_text(report.outcome),
        "process": process_state_json(report.process),
        "console_log": report.console_log,
        "waited_ms": report_millis(report.waited),
        "stop": report.stop.map(stop_json),
    })
}

fn dedicated_report_json(report: &DedicatedSessionReport) -> Value {
    json!({
        "pid": report.pid.get(),
        "launch_id": report.launch_id,
        "ready": report.ready_marker,
        "bind_port": report.bind_port.get(),
        "config": report.config_path,
        "ready_log": report.ready_log,
        "output_log": report.output_log,
        "error_log": report.error_log,
        "process": process_state_json(report.process),
        "waited_ms": report_millis(report.waited),
        "stop": report.stop.map(stop_json),
    })
}

fn workbench_report_json(report: &WorkbenchSessionReport) -> Value {
    json!({
        "pid": report.pid.get(),
        "launch_id": report.launch_id,
        "startup": "initialized",
        "console_log": report.console_log,
        "process": process_state_json(report.process),
        "startup_waited_ms": report_millis(report.startup_waited),
        "stop": report.stop.map(stop_json),
    })
}

fn endpoint_status_json(status: &WorkbenchEndpointStatus) -> Value {
    json!({
        "source": match &status.source {
            EndpointSource::ManagedFile(path) => json!({ "managed_file": path }),
            EndpointSource::Registry => json!("registry"),
            EndpointSource::Unknown => json!("unknown"),
        },
        "net_api": endpoint_attribution_json(&status.net_api),
        "lsp": endpoint_attribution_json(&status.lsp),
    })
}

fn endpoint_attribution_json(attribution: &EndpointAttribution) -> Value {
    match attribution {
        EndpointAttribution::Disabled => json!("disabled"),
        EndpointAttribution::Serving { port } => json!({ "serving": port.get() }),
        EndpointAttribution::NotServing { port } => json!({ "not_serving": port.get() }),
        EndpointAttribution::Unknown { reason } => {
            json!({ "unknown": endpoint_unknown_text(*reason) })
        }
    }
}

fn engine_process_json(process: &EngineProcess) -> Value {
    let kind = if process.process.is_crash_reporter() {
        "crash_reporter"
    } else if process.process.is_workbench() {
        "workbench"
    } else if process.process.is_dedicated_server() {
        "dedicated_server"
    } else {
        "client"
    };
    json!({
        "pid": process.process.pid.get(),
        "parent_pid": process.process.parent_pid.map(std::num::NonZeroU32::get),
        "image": process.process.image,
        "kind": kind,
        "argv": process.evidence.as_ref().map(argv_evidence_json),
    })
}

fn argv_evidence_json(evidence: &ArgvEvidence) -> Value {
    json!({
        "arguments": evidence.redacted_arguments(),
        "launch_id": evidence.markers.launch_id,
        "origin": evidence.markers.origin.as_ref().map(|origin| match origin {
            LaunchOrigin::Cli => json!("cli"),
            LaunchOrigin::Mcp { session_id } => json!({ "mcp": session_id.as_str() }),
            LaunchOrigin::Library { role } => json!({ "library": role.as_str() }),
        }),
        "profile": match &evidence.profile {
            EffectiveProfile::Explicit(path) => json!({ "explicit": path }),
            EffectiveProfile::EngineDefault => json!("engine_default"),
            EffectiveProfile::Indeterminate => json!("indeterminate"),
        },
    })
}

const fn game_outcome_text(outcome: GameOutcome) -> &'static str {
    match outcome {
        GameOutcome::MissionLoaded => "mission_loaded",
        GameOutcome::WorldLoadedNoGameMode => "world_loaded_no_game_mode",
        GameOutcome::WorldNotFound => "world_not_found",
        GameOutcome::AddonMissingFatal => "addon_missing_fatal",
    }
}

fn process_state_json(state: ProcessState) -> Value {
    match state {
        ProcessState::Running => json!("running"),
        ProcessState::Exited { code } => json!({ "exited": { "code": code } }),
    }
}

fn stop_json(stop: StopOutcome) -> Value {
    match stop {
        StopOutcome::AlreadyExited => json!("already_exited"),
        StopOutcome::ClosedGracefully { waited } => {
            json!({ "closed_gracefully": { "waited_ms": report_millis(waited) } })
        }
        StopOutcome::TimedOut { waited } => {
            json!({ "timed_out": { "waited_ms": report_millis(waited) } })
        }
        StopOutcome::ForceKilled => json!("force_killed"),
        StopOutcome::EndedConcurrently { waited } => {
            json!({ "ended_concurrently": { "waited_ms": report_millis(waited) } })
        }
    }
}

const fn endpoint_unknown_text(reason: EndpointUnknown) -> &'static str {
    match reason {
        EndpointUnknown::ArgvUnreadable => "argv_unreadable",
        EndpointUnknown::SettingsClaimAmbiguous => "settings_claim_ambiguous",
        EndpointUnknown::SettingsFileUnreadable => "settings_file_unreadable",
        EndpointUnknown::PortUnreadable => "port_unreadable",
    }
}

fn write_json(value: &Value) -> CliResult {
    let stdout = io::stdout();
    let mut output = stdout.lock();
    serde_json::to_writer_pretty(&mut output, value)?;
    writeln!(output)?;
    Ok(())
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    clippy::unreachable,
    reason = "CLI parser tests use fail-fast extraction after asserting a fixed subcommand shape"
)]
mod tests {
    use clap::error::ErrorKind;

    use super::*;

    #[test]
    fn clap_rejects_missing_project_choices_and_conflicting_command_shapes() {
        for (arguments, expected) in [
            (
                vec!["reforger-launcher"],
                ErrorKind::DisplayHelpOnMissingArgumentOrSubcommand,
            ),
            (
                vec!["reforger-launcher", "client"],
                ErrorKind::MissingRequiredArgument,
            ),
            (
                vec![
                    "reforger-launcher",
                    "client",
                    "--gproj",
                    "project.gproj",
                    "--guid",
                    "AAAAAAAAAAAAAAAA",
                ],
                ErrorKind::ArgumentConflict,
            ),
            (
                vec![
                    "reforger-launcher",
                    "workbench",
                    "--gproj",
                    "project.gproj",
                    "--world",
                    "Worlds/Test.ent",
                ],
                ErrorKind::MissingRequiredArgument,
            ),
            (
                vec![
                    "reforger-launcher",
                    "workbench",
                    "--gproj",
                    "project.gproj",
                    "--module",
                    "worldEditor",
                    "--world",
                    "Worlds/Test.ent",
                    "--open",
                    "other.conf",
                ],
                ErrorKind::ArgumentConflict,
            ),
        ] {
            let error = Cli::try_parse_from(arguments)
                .err()
                .expect("the invalid command is rejected during parsing");
            assert_eq!(error.kind(), expected);
        }
    }

    #[test]
    fn endpoint_and_module_value_parsers_are_case_insensitive_and_refuse_invalid_values() {
        assert_eq!(parse_endpoint("OFF"), Ok(EndpointConfig::Disabled));
        assert_eq!(parse_endpoint("On"), Ok(EndpointConfig::Enabled));
        assert_eq!(
            parse_endpoint("5991"),
            Ok(EndpointConfig::EnabledOnPort(
                NonZeroU16::new(5991).expect("nonzero fixture port")
            ))
        );
        for invalid in ["0", "65536", "port"] {
            let error = parse_endpoint(invalid).expect_err("not a valid endpoint setting");
            assert!(
                error.contains(invalid),
                "the error quotes the rejected value"
            );
        }

        assert_eq!(
            parse_wb_module("WORLDEDITOR").expect("module names are case-insensitive"),
            WbModule::WorldEditor
        );
        assert!(parse_wb_module("unknownEditor").is_err());
    }

    #[test]
    fn coupled_window_values_are_rejected_together_before_dispatch() {
        let parse_window = |extra: &[&str]| {
            let mut arguments = vec![
                "reforger-launcher",
                "client",
                "--gproj",
                "project.gproj",
                "--windowed",
            ];
            arguments.extend_from_slice(extra);
            let parsed = Cli::try_parse_from(arguments).expect("the individual values parse");
            let Command::Client { window, .. } = parsed.command else {
                unreachable!("the fixture selects the client command")
            };
            window
        };

        let missing_height = parse_window(&["--width", "1280"])
            .game_options()
            .expect_err("width and height form one size");
        assert_eq!(
            missing_height.to_string(),
            "--width and --height must be given together"
        );

        let missing_y = parse_window(&["--pos-x", "10"])
            .game_options()
            .expect_err("x and y form one position");
        assert_eq!(
            missing_y.to_string(),
            "--pos-x and --pos-y must be given together"
        );

        let options = parse_window(&[
            "--width", "1280", "--height", "720", "--pos-x", "10", "--pos-y", "20",
        ])
        .game_options()
        .expect("complete pairs form valid options");
        assert!(matches!(
            options.presentation.window,
            WindowMode::Windowed {
                position: Some(_),
                size: Some(_)
            }
        ));
    }
}
