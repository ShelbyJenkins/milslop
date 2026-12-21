//! Duct Ops CLI parser and operation dispatch.

use std::{
    io,
    num::{NonZeroU32, NonZeroUsize},
    time::Duration,
};

use crate::{
    Refusal,
    addons::{self, AbsolutePath},
    game::{GameProject, GameRole, LaunchMode, Script, ServerAddress, Started, Stopped},
    logs::{
        Filter, FilterMode, Levels, Limit, ListedLogs, LogProfile, LogRead, LogScan, Pattern, Role,
    },
    search::PreparedCorpus,
    status,
};
use clap::{Args, Parser, Subcommand, ValueEnum};
use enfusion_logistics::{
    Acquire, AddonRequest, AddonVersion, LaunchOrigin, ModId, ReadinessTimeout, SearchQuery,
    SortOrder,
    launch::{LaunchId, MissionRef, arguments::display::MaxFps},
};
use serde::Serialize;
use serde_json::Value;

/// An integer on the command line whose value parser returns a domain type.
#[derive(Debug, Clone, Copy)]
pub struct Integer;

impl clap::builder::ArgExt for Integer {}

#[derive(Parser)]
#[command(
    about = "Start and stop Arma Reforger games, inspect host status and logs, manage add-ons and prepare game sources"
)]
pub struct Cli {
    #[command(subcommand)]
    command: Command,
}

#[derive(Subcommand)]
enum Command {
    /// Play a mission, join or host a server, run scripts or stop a game.
    #[command(subcommand)]
    Game(Game),
    /// Report the current state of the host or installation.
    #[command(subcommand)]
    Status(Status),
    /// Inspect, acquire, manage and publish Reforger add-ons.
    #[command(subcommand)]
    Addons(Addons),
    /// List engine log sessions, scan entries or read one log window.
    #[command(subcommand)]
    Logs(Logs),
    /// Search game content.
    #[command(subcommand)]
    Search(Search),
}

#[derive(Subcommand)]
enum Game {
    /// Play a mission locally (default readiness timeout 120 seconds).
    #[command(subcommand)]
    Standalone(GameCommand<Client<StartMission>>),
    /// Join a server with a diagnostic or interactive retail client.
    #[command(subcommand)]
    Join(JoinCommand),
    /// Host and play a mission (default readiness timeout 120 seconds).
    #[command(subcommand)]
    ListenServer(GameCommand<Client<HostMission>>),
    /// Host a mission headlessly on loopback (default readiness timeout 300 seconds and frame limit 30).
    #[command(subcommand)]
    Dedicated(GameCommand<HostMission>),
}

#[derive(Subcommand)]
enum JoinCommand {
    #[command(flatten)]
    Diagnostic(GameCommand<Client<JoinServer>>),
    /// Start retail Direct Join with IPv4:port on the interactive desktop. Returns `joining` after lookup. Complete prompts in game. Retail stays open when MCP disconnects.
    #[cfg(windows)]
    Retail(RetailJoin),
}

#[derive(Subcommand)]
enum GameCommand<T: Args> {
    /// Start the game and wait for the mission to load.
    Start(T),
    /// Close the identified game and wait for exit.
    Stop(GameTarget),
    /// Execute Enforce statements. Multiplayer requires `script_console` at start.
    ExecuteScript(ExecuteScript),
}

#[derive(Args)]
struct Client<T: Args> {
    #[command(flatten)]
    request: T,
    /// Disable the engine sound system.
    #[arg(long)]
    no_sound: bool,
}

#[derive(Args)]
struct HostMission {
    #[command(flatten)]
    start: StartMission,
    /// Enable `execute_script`. Joining clients must load the same `DuctScriptConsole` add-on.
    #[arg(long)]
    script_console: bool,
}

#[derive(Args)]
struct JoinServer {
    #[command(flatten)]
    game: StartGame,
    #[command(flatten)]
    server: JoinAddress,
    /// MCP only. Open on the player's desktop and keep the client open on disconnect. Set `no_sound` to false for audio.
    #[arg(long)]
    interactive: bool,
    /// Load `DuctScriptConsole` for `execute_script`. Must match the server.
    #[arg(long)]
    script_console: bool,
}

#[derive(Args)]
struct JoinAddress {
    /// Server IP and game port, e.g. 127.0.0.1:2001.
    #[arg(long, value_name = "IP:PORT")]
    address: ServerAddress,
}

#[cfg(windows)]
#[derive(Args)]
struct RetailJoin {
    #[command(flatten)]
    server: JoinAddress,
    /// Frame rate limit (`-maxFPS`).
    #[arg(long, value_name = "N")]
    max_fps: Option<NonZeroU32>,
}

#[derive(Args)]
struct StartMission {
    #[command(flatten)]
    game: StartGame,
    /// Engine mission reference. Omit to select the project's only mission.
    #[arg(long, value_name = "REF", value_parser = parse_mission)]
    mission: Option<MissionRef>,
}

#[derive(Args)]
pub struct StartGame {
    /// Project file to launch.
    #[arg(long, value_name = "FILE")]
    gproj: GameProject,
    /// Readiness budget in milliseconds (5000 to 600000).
    #[arg(long, value_name = "N", value_parser = parse_timeout, add = Integer)]
    timeout_ms: Option<ReadinessTimeout>,
    /// Frame rate limit (`-maxFPS`).
    #[arg(long, value_name = "N")]
    max_fps: Option<NonZeroU32>,
    /// Update this project's Workshop dependencies in the game client's installation.
    #[arg(long, conflicts_with = "addon_version")]
    update_addons: bool,
    /// Use this exact Workshop revision for this launch. Repeat for more add-ons.
    #[arg(long, value_name = "GUID=VERSION")]
    addon_version: Vec<String>,
}

fn parse_mission(raw: &str) -> Result<MissionRef, enfusion_logistics::ParamErr<String>> {
    MissionRef::explicit(raw)
}

fn parse_timeout(raw: &str) -> Result<ReadinessTimeout, String> {
    let ms = raw
        .parse()
        .map_err(|_| "expected an integer in milliseconds")?;
    ReadinessTimeout::new(Duration::from_millis(ms)).map_err(|cause| cause.to_string())
}

#[derive(Args)]
pub struct GameTarget {
    /// Launch ID returned by start.
    #[arg(long, value_name = "ID", value_parser = parse_launch_id)]
    pub launch_id: LaunchId,
    /// Profile directory returned by start.
    #[arg(long, value_name = "DIR")]
    pub profile: AbsolutePath,
}

#[derive(Args)]
pub struct ExecuteScript {
    #[command(flatten)]
    pub target: GameTarget,
    /// Enforce statements in a void function (64 KiB max). Use `Print` or `PrintFormat` for results.
    #[arg(long, value_parser = ScriptParser)]
    script: Script,
}

// The default clap diagnostic echoes the entire rejected script.
#[derive(Clone)]
struct ScriptParser;

impl clap::builder::TypedValueParser for ScriptParser {
    type Value = Script;

    fn parse_ref(
        &self,
        _: &clap::Command,
        _: Option<&clap::Arg>,
        value: &std::ffi::OsStr,
    ) -> clap::error::Result<Script> {
        value
            .to_str()
            .unwrap_or_default()
            .parse()
            .map_err(|message: &str| {
                clap::Error::raw(clap::error::ErrorKind::ValueValidation, message)
            })
    }
}

fn parse_launch_id(raw: &str) -> Result<LaunchId, enfusion_logistics::ParamErr<String>> {
    LaunchId::parse(raw)
}

pub enum GameAction<'a> {
    Start(LaunchMode<'a>, &'a StartGame),
    #[cfg(windows)]
    Retail(ServerAddress, Option<MaxFps>),
    Stop(GameRole, &'a GameTarget),
    ExecuteScript(GameRole, &'a ExecuteScript),
}

impl<T: Args> GameCommand<T> {
    fn action<'a>(
        &'a self,
        role: GameRole,
        start: impl FnOnce(&'a T) -> GameAction<'a>,
    ) -> GameAction<'a> {
        match self {
            Self::Start(request) => start(request),
            Self::Stop(target) => GameAction::Stop(role, target),
            Self::ExecuteScript(request) => GameAction::ExecuteScript(role, request),
        }
    }
}

impl Game {
    fn action(&self) -> GameAction<'_> {
        match self {
            Self::Standalone(cmd) => cmd.action(GameRole::Standalone, |client| {
                GameAction::Start(
                    LaunchMode::Standalone {
                        mission: client.request.mission.as_ref(),
                        no_sound: client.no_sound,
                    },
                    &client.request.game,
                )
            }),
            #[cfg(windows)]
            Self::Join(JoinCommand::Retail(join)) => {
                GameAction::Retail(join.server.address, join.max_fps.map(MaxFps))
            }
            Self::Join(JoinCommand::Diagnostic(cmd)) => cmd.action(GameRole::Join, |client| {
                GameAction::Start(
                    LaunchMode::Join {
                        address: client.request.server.address,
                        interactive: client.request.interactive,
                        no_sound: client.no_sound,
                        script_console: client.request.script_console,
                    },
                    &client.request.game,
                )
            }),
            Self::ListenServer(cmd) => cmd.action(GameRole::ListenServer, |client| {
                GameAction::Start(
                    LaunchMode::ListenServer {
                        mission: client.request.start.mission.as_ref(),
                        no_sound: client.no_sound,
                        script_console: client.request.script_console,
                    },
                    &client.request.start.game,
                )
            }),
            Self::Dedicated(cmd) => cmd.action(GameRole::Dedicated, |request| {
                GameAction::Start(
                    LaunchMode::Dedicated {
                        mission: request.start.mission.as_ref(),
                        script_console: request.script_console,
                    },
                    &request.start.game,
                )
            }),
        }
    }
}

impl GameAction<'_> {
    fn run<T>(
        self,
        origin: LaunchOrigin,
        deliver: impl FnOnce(Value) -> io::Result<T>,
    ) -> io::Result<T> {
        match self {
            #[cfg(windows)]
            Self::Retail(address, max_fps) => deliver(Cli::report(crate::game::Retail::start(
                address, max_fps, &origin,
            ))?),
            Self::ExecuteScript(role, request) => deliver(Cli::report(request.script.run(
                role,
                &request.target.launch_id,
                &request.target.profile,
                &origin,
            ))?),
            Self::Stop(role, stop) => deliver(Cli::report(Stopped::stop(
                role,
                &stop.launch_id,
                &stop.profile,
            ))?),
            Self::Start(mode, request) => match Started::start_with_addons(
                mode,
                &request.gproj,
                request.timeout_ms,
                request.max_fps.map(MaxFps),
                origin,
                Acquire::from_options(request.update_addons, &request.addon_version)
                    .map_err(|err| io::Error::new(io::ErrorKind::InvalidInput, err))?,
            ) {
                Ok(mut started) => Cli::report(Ok(&started))
                    .and_then(deliver)
                    .or_else(|write| {
                        started.running.stop_force().map_err(io::Error::other)?;
                        Err(write)
                    }),
                Err(refusal) => deliver(Cli::report::<Started>(Err(refusal))?),
            },
        }
    }
}

#[derive(Subcommand)]
enum Search {
    /// Build or reuse the source corpus and report its two Git working trees.
    Prepare,
}

#[derive(Subcommand)]
enum Status {
    /// List game processes and Workbench instances with their endpoints.
    Host,
    /// Resolve the game, dedicated server and Workbench installations.
    Installation,
}

#[derive(Subcommand)]
enum Addons {
    /// List installed add-ons, grouping copies with the same ID.
    Installed(Roots),
    /// Resolve a project's declared dependencies against the scanned roots.
    ForProject {
        /// Project file to read.
        #[arg(long, value_name = "FILE")]
        gproj: AbsolutePath,
        #[command(flatten)]
        roots: Roots,
    },
    /// Search the published Workshop catalog.
    Search {
        /// Match all whitespace-separated terms.
        #[arg(long)]
        text: Option<String>,
        /// Match any of the supplied tags. Repeat to supply more than one.
        #[arg(long)]
        tag: Vec<String>,
        /// Workshop result order.
        #[arg(long, value_enum, default_value = "popularity")]
        sort: Sort,
        /// One-based results page.
        #[arg(long, default_value = "1")]
        page: NonZeroU32,
    },
    /// Join published metadata for a revision with its installed copies.
    Info {
        #[command(flatten)]
        revision: Revision,
        #[command(flatten)]
        roots: Roots,
    },
    /// Upload an update to an existing Workshop listing unless dry run is enabled.
    Publish(addons::Publish),
    /// Acquire an add-on and its requirements with the dedicated server.
    Download {
        #[command(flatten)]
        revision: Revision,
        /// Download into DIR/addons. Defaults to the game client's Workshop directory.
        #[arg(long, value_name = "DIR")]
        target_directory: Option<AbsolutePath>,
    },
    /// Remove installed copies and report dependents and retained locations.
    Remove {
        /// Sixteen-digit hexadecimal Workshop ID.
        #[arg(long)]
        mod_id: ModId,
        /// Limit removal to this scanned root. Omit to remove from all scanned roots.
        #[arg(long, value_name = "DIR")]
        root: Option<AbsolutePath>,
        #[command(flatten)]
        roots: Roots,
    },
    /// Extract one installed copy's archives into a new directory.
    Unpack {
        /// Sixteen-digit hexadecimal Workshop ID.
        #[arg(long)]
        mod_id: ModId,
        /// New destination directory.
        #[arg(long, value_name = "DIR")]
        target_directory: AbsolutePath,
        /// Select this installed copy when more than one has the requested ID.
        #[arg(long, value_name = "DIR")]
        path: Option<AbsolutePath>,
        #[command(flatten)]
        roots: Roots,
    },
}

#[derive(Args)]
struct Roots {
    /// Scan this additional add-on root. Repeat for more roots.
    #[arg(long = "addon-dir", value_name = "DIR")]
    addon_dirs: Vec<AbsolutePath>,
}

#[derive(Args)]
struct Revision {
    /// Sixteen-digit hexadecimal Workshop ID.
    #[arg(long)]
    mod_id: ModId,
    /// Select an exact revision. Omit for the current published version.
    #[arg(long)]
    version: Option<AddonVersion>,
}

#[derive(Clone, Copy, ValueEnum)]
#[value(rename_all = "snake_case")]
enum Sort {
    Popularity,
    Newest,
    Subscribers,
    VersionSize,
}

impl From<Sort> for SortOrder {
    fn from(sort: Sort) -> Self {
        match sort {
            Sort::Popularity => Self::Popularity,
            Sort::Newest => Self::Newest,
            Sort::Subscribers => Self::Subscribers,
            Sort::VersionSize => Self::VersionSize,
        }
    }
}

impl Addons {
    fn run(self, cancelled: impl FnOnce() -> bool) -> io::Result<Value> {
        match self {
            Self::Installed(roots) => Cli::report(addons::Installed::list(&roots.addon_dirs)),
            Self::ForProject { gproj, roots } => Cli::report(addons::ProjectDependencies::resolve(
                &gproj,
                &roots.addon_dirs,
            )),
            Self::Search {
                text,
                tag,
                sort,
                page,
            } => {
                let mut query = SearchQuery::new()
                    .with_tags(tag)
                    .with_sort(sort.into())
                    .with_page(page);
                if let Some(text) = text {
                    query = query.with_text(text);
                }
                Cli::report(addons::SearchResults::find(&query))
            }
            Self::Info { revision, roots } => Cli::report(addons::AddonInfo::find(
                revision.mod_id,
                revision.version.as_ref(),
                &roots.addon_dirs,
            )),
            Self::Publish(request) => Cli::report(request.run(cancelled)),
            Self::Download {
                revision,
                target_directory,
            } => {
                let request = match revision.version {
                    Some(version) => AddonRequest::pinned(revision.mod_id, version),
                    None => AddonRequest::latest(revision.mod_id),
                };
                Cli::report(addons::Download::acquire(
                    request,
                    target_directory.as_ref(),
                ))
            }
            Self::Remove {
                mod_id,
                root,
                roots,
            } => Cli::report(addons::Removal::remove(
                mod_id,
                root.as_ref(),
                &roots.addon_dirs,
            )),
            Self::Unpack {
                mod_id,
                target_directory,
                path,
                roots,
            } => Cli::report(addons::Extraction::extract(
                mod_id,
                &target_directory,
                path.as_ref(),
                &roots.addon_dirs,
            )),
        }
    }
}

#[derive(Subcommand)]
enum Logs {
    /// List the newest sessions and the state of their console and error logs.
    List {
        #[command(flatten)]
        sources: Sources,
        /// Maximum sessions to return (1 to 100).
        #[arg(long, default_value = "20", add = Integer)]
        max_sessions: Limit<100>,
    },
    /// Scan the newest sessions for matching entries, giving observable live logs priority.
    Scan {
        #[command(flatten)]
        sources: Sources,
        /// Maximum sessions to scan (1 to 100).
        #[arg(long, default_value = "20", add = Integer)]
        max_sessions: Limit<100>,
        /// Maximum matching entries across all selected sessions (1 to 1000).
        #[arg(long, default_value = "200", add = Integer)]
        max_entries: Limit<1000>,
        #[command(flatten)]
        filter: Filters,
    },
    /// Read a window of physical lines from a listed console.log or error.log.
    Read {
        #[command(flatten)]
        sources: Sources,
        /// Console or error log path returned by list or scan.
        #[arg(long, value_name = "FILE")]
        path: AbsolutePath,
        /// One-based first physical line to examine.
        #[arg(long, default_value = "1")]
        from_line: NonZeroUsize,
        /// Maximum physical lines to examine before filtering (1 to 1000).
        #[arg(long, default_value = "200", add = Integer)]
        max_lines: Limit<1000>,
        #[command(flatten)]
        filter: Filters,
    },
}

#[derive(Args)]
struct Sources {
    /// Select only these profiles. Repeat for `game_client`, `dedicated_server` or `workbench`.
    /// Omit to discover the default client and Workbench profiles and running engine profiles.
    #[arg(long = "profile", value_name = "ROLE=DIR", value_parser = parse_profile)]
    profiles: Vec<LogProfile>,
}

fn parse_profile(value: &str) -> Result<LogProfile, String> {
    let (role, directory) = value.split_once('=').ok_or("expected ROLE=DIR")?;
    let role = match role {
        "game_client" => Role::GameClient,
        "dedicated_server" => Role::DedicatedServer,
        "workbench" => Role::Workbench,
        _ => return Err("expected game_client, dedicated_server or workbench".to_owned()),
    };
    Ok(LogProfile {
        role,
        directory: directory
            .parse()
            .map_err(|cause: io::Error| cause.to_string())?,
    })
}

#[derive(Args)]
struct Filters {
    /// Return only recognized engine signatures.
    #[arg(long, conflicts_with = "levels")]
    signatures_only: bool,
    /// Comma-separated ordinary severities (info, warning, error, fatal). Defaults to error,fatal.
    /// Recognized signatures are always eligible.
    #[arg(long, value_name = "LEVEL,...")]
    levels: Option<Levels>,
    /// Case-insensitive literal substring required in every matching line.
    #[arg(long)]
    pattern: Option<Pattern>,
}

impl From<Filters> for Filter {
    fn from(value: Filters) -> Self {
        let mode = if value.signatures_only {
            FilterMode::SignaturesOnly
        } else {
            FilterMode::Entries(value.levels.unwrap_or_default())
        };
        Self {
            mode,
            pattern: value.pattern,
        }
    }
}

impl Logs {
    fn run(self) -> io::Result<Value> {
        match self {
            Self::List {
                sources,
                max_sessions,
            } => Cli::report(ListedLogs::list(&sources.profiles, max_sessions)),
            Self::Scan {
                sources,
                max_sessions,
                max_entries,
                filter,
            } => Cli::report(LogScan::scan(
                &sources.profiles,
                max_sessions,
                max_entries,
                &filter.into(),
            )),
            Self::Read {
                sources,
                path,
                from_line,
                max_lines,
                filter,
            } => Cli::report(LogRead::read(
                &sources.profiles,
                &path,
                from_line,
                max_lines,
                &filter.into(),
            )),
        }
    }
}

impl Cli {
    #[must_use]
    pub fn failed(report: &Value) -> bool {
        matches!(
            report["state"].as_str(),
            Some("refused" | "compile_error" | "runtime_error" | "unresolved")
        )
    }

    #[must_use]
    pub fn game_action(&self) -> Option<GameAction<'_>> {
        match &self.command {
            Command::Game(game) => Some(game.action()),
            Command::Status(_) | Command::Addons(_) | Command::Logs(_) | Command::Search(_) => None,
        }
    }

    /// A failed delivery rolls back private games. Interactive retail stays open.
    pub fn run<T>(
        self,
        origin: LaunchOrigin,
        deliver: impl FnOnce(Value) -> io::Result<T>,
    ) -> io::Result<T> {
        self.run_with_cancellation(origin, || false, deliver)
    }

    /// A cancelled MCP call must not start an upload after packing finishes.
    pub fn run_with_cancellation<T>(
        self,
        origin: LaunchOrigin,
        cancelled: impl FnOnce() -> bool,
        deliver: impl FnOnce(Value) -> io::Result<T>,
    ) -> io::Result<T> {
        let report = match self.command {
            Command::Game(game) => return game.action().run(origin, deliver),
            Command::Status(Status::Host) => Self::report(status::HostStatus::observe()),
            Command::Status(Status::Installation) => {
                Self::report(status::InstallationStatus::resolve())
            }
            Command::Addons(addons) => addons.run(cancelled),
            Command::Logs(logs) => logs.run(),
            Command::Search(Search::Prepare) => Self::report(PreparedCorpus::prepare()),
        };
        deliver(report?)
    }

    fn report<T: Serialize>(result: Result<T, Refusal>) -> io::Result<Value> {
        Ok(match result {
            Ok(report) => serde_json::to_value(report)?,
            Err(refusal) => serde_json::to_value(refusal)?,
        })
    }
}
