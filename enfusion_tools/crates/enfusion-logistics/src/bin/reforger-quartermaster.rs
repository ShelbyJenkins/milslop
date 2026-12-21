//! reforger-quartermaster - Command-line interface
//! ============================================
//!
//! Human-readable command-line access to client paths, binary roles,
//! metadata, search, inventory, acquisition, and removal.
//!
//! The binary consumes only the crate's public API and writes diagnostic text
//! for an operator. Its output layout is not a stable machine interface;
//! structured consumers use the library API directly.

use std::{
    fmt::Debug,
    io::{self, Write},
    num::NonZeroU32,
    path::PathBuf,
    process::ExitCode,
};

use clap::{Parser, Subcommand, ValueEnum};
use enfusion_logistics::{
    AcquisitionState, AddonRequest, AddonVersion, ClientWorkshop, Downloader, Freshness,
    Installation, Inventory, ModId, SearchQuery, SortOrder, WorkshopClient,
};

type CliResult<T = ()> = Result<T, Box<dyn std::error::Error>>;

fn main() -> ExitCode {
    match Cli::parse().command.run() {
        Ok(status) => status.exit_code(),
        Err(error) => {
            let _ = writeln!(io::stderr().lock(), "error: {error}");
            ExitCode::FAILURE
        }
    }
}

#[derive(Clone, Copy)]
enum CommandStatus {
    Success,
    Failure,
}

impl CommandStatus {
    const fn exit_code(self) -> ExitCode {
        match self {
            Self::Success => ExitCode::SUCCESS,
            Self::Failure => ExitCode::FAILURE,
        }
    }
}

#[derive(Parser)]
#[command(
    name = "reforger-quartermaster",
    version,
    about = "Manage Arma Reforger Workshop add-ons",
    after_help = "Output is human-readable diagnostic text, not a stable machine interface.\n\
                  Exit codes: 0 success, 1 command failure, 2 usage error.",
    arg_required_else_help = true
)]
struct Cli {
    #[command(subcommand)]
    command: Command,
}

#[derive(Subcommand)]
enum Command {
    /// Show the discovered client Workshop directories.
    Paths,

    /// Report the game, dedicated-server, and Workbench binaries.
    ///
    /// Each role is reported independently: one role failing to resolve is
    /// a diagnosis on that role, not a failure of the command. An
    /// executable and its Steam build are also independent, because the
    /// executable can resolve while Steam is mid-update on the same app.
    Binaries {
        /// Search these Steam roots instead of automatic discovery.
        #[arg(long = "root", value_name = "DIR")]
        roots: Vec<PathBuf>,
    },

    /// Fetch published metadata, optionally joined with local inventory.
    ///
    /// Without --version this describes the current revision; with it, that
    /// exact published revision. When add-on roots are supplied, every
    /// installed copy found below them is reported alongside the published
    /// metadata.
    Metadata {
        /// Published add-on identity.
        #[arg(value_name = "MOD_ID")]
        id: ModId,

        /// Pin an exact published revision.
        #[arg(long, value_name = "VERSION")]
        version: Option<AddonVersion>,

        /// Report installed copies found below these roots.
        #[arg(value_name = "ADDONS_ROOT")]
        roots: Vec<PathBuf>,
    },

    /// Search the published Workshop catalog.
    ///
    /// The Workshop has no query language: AND, OR, -, +, and quotation
    /// marks are matched as literal text, not as operators. Sixteen results
    /// per page.
    Search {
        /// Match add-ons containing every whitespace-separated term.
        #[arg(long, value_name = "TEXT")]
        text: Option<String>,

        /// Match this tag. Repeatable; any one of them matching is enough.
        #[arg(long = "tag", value_name = "TAG")]
        tags: Vec<String>,

        /// Order the results.
        #[arg(long, value_enum, default_value_t = SortArg::Popularity)]
        sort: SortArg,

        /// One-based page of results.
        #[arg(long, value_name = "N", default_value = "1")]
        page: NonZeroU32,
    },

    /// Inspect explicit add-on roots or the discovered client root.
    Inventory {
        /// Inspect these roots instead of the discovered client root.
        #[arg(value_name = "ADDONS_ROOT")]
        roots: Vec<PathBuf>,
    },

    /// Download an add-on and its dependencies with the dedicated server.
    ///
    /// The target is the directory passed to the server as
    /// -addonDownloadDir; add-ons are installed below its `addons` child.
    /// Incomplete terminal states return exit code 1 after writing their
    /// diagnostic report.
    Acquire {
        /// Published add-on identity.
        #[arg(value_name = "MOD_ID")]
        id: ModId,

        /// Pin an exact published revision.
        #[arg(long, value_name = "VERSION")]
        version: Option<AddonVersion>,

        /// Use this dedicated-server executable instead of Steam discovery.
        #[arg(long, value_name = "FILE")]
        server: Option<PathBuf>,

        /// Store run artifacts here instead of the temporary directory.
        #[arg(long, value_name = "DIR")]
        scratch: Option<PathBuf>,

        /// Download here instead of the discovered game-client directory.
        #[arg(long, value_name = "DIR")]
        target: Option<PathBuf>,
    },

    /// Remove every installed copy found below explicit roots.
    Remove {
        /// Published add-on identity.
        #[arg(value_name = "MOD_ID")]
        id: ModId,

        /// Root to remove from. Explicit, so a removal never guesses
        /// which installation it is emptying.
        #[arg(value_name = "ADDONS_ROOT")]
        root: PathBuf,

        /// Additional roots to remove from.
        #[arg(value_name = "ADDONS_ROOT")]
        additional: Vec<PathBuf>,
    },
}

/// Result ordering accepted on the command line.
///
/// A local mirror of [`SortOrder`] rather than a `ValueEnum` derived on the
/// library type: implementing a `clap` trait for a public type would make
/// the command-line parser part of this crate's library contract.
#[derive(Clone, Copy, ValueEnum)]
enum SortArg {
    /// Most popular first.
    Popularity,
    /// Most recently published first.
    Newest,
    /// Most subscribers first.
    Subscribers,
    /// Smallest download first.
    #[value(name = "version_size")]
    VersionSize,
}

impl From<SortArg> for SortOrder {
    fn from(value: SortArg) -> Self {
        match value {
            SortArg::Popularity => Self::Popularity,
            SortArg::Newest => Self::Newest,
            SortArg::Subscribers => Self::Subscribers,
            SortArg::VersionSize => Self::VersionSize,
        }
    }
}

impl Command {
    fn run(self) -> CliResult<CommandStatus> {
        match self {
            Self::Paths => successful(write_debug(&ClientWorkshop::discover()?)),
            Self::Binaries { roots } => successful(binaries(roots)),
            Self::Metadata { id, version, roots } => {
                successful(metadata(id, version.as_ref(), roots))
            }
            Self::Search {
                text,
                tags,
                sort,
                page,
            } => successful(search(text, tags, sort, page)),
            Self::Inventory { roots } => successful(write_debug(&inventory(roots)?)),
            Self::Acquire {
                id,
                version,
                server,
                scratch,
                target,
            } => acquire(id, version, server, scratch, target),
            Self::Remove {
                id,
                root,
                additional,
            } => successful(remove(id, root, additional)),
        }
    }
}

fn successful(result: CliResult) -> CliResult<CommandStatus> {
    result?;
    Ok(CommandStatus::Success)
}

fn metadata(id: ModId, version: Option<&AddonVersion>, roots: Vec<PathBuf>) -> CliResult {
    let lookup = WorkshopClient::new()?.lookup(id, version, Freshness::Cached)?;

    // The published metadata and the local copies are two independent
    // answers. The crate reports the first; this frontend joins the second,
    // so a cached lookup can never carry a stale view of a filesystem it
    // never read.
    let mut roots = roots.into_iter();
    let installed = roots.next().map(|root| {
        Inventory::scan_with(root, roots)
            .locations(id)
            .cloned()
            .collect::<Vec<_>>()
    });
    write_debug(&lookup)?;
    if let Some(installed) = installed.as_deref() {
        write_debug(&installed)?;
    }
    Ok(())
}

fn search(text: Option<String>, tags: Vec<String>, sort: SortArg, page: NonZeroU32) -> CliResult {
    let mut query = SearchQuery::new().with_sort(sort.into()).with_page(page);
    if let Some(text) = text {
        query = query.with_text(text);
    }
    write_debug(&WorkshopClient::new()?.search(&query.with_tags(tags))?)
}

fn inventory(roots: Vec<PathBuf>) -> CliResult<Inventory> {
    let mut roots = roots.into_iter();
    Ok(match roots.next() {
        Some(root) => Inventory::scan_with(root, roots),
        None => Inventory::scan(ClientWorkshop::discover()?.addons_root()),
    })
}

fn acquire(
    id: ModId,
    version: Option<AddonVersion>,
    server: Option<PathBuf>,
    scratch: Option<PathBuf>,
    target: Option<PathBuf>,
) -> CliResult<CommandStatus> {
    let request = version.map_or_else(
        || AddonRequest::latest(id),
        |version| AddonRequest::pinned(id, version),
    );
    let server = match server {
        Some(server) => server,
        None => discover_server()?,
    };
    let scratch = scratch.unwrap_or_else(|| std::env::temp_dir().join("reforger-quartermaster"));
    let downloader = Downloader::new(server, scratch)?;
    let report = match target {
        Some(target) => downloader.acquire(target, request, std::iter::empty())?,
        None => downloader.acquire_client(request, std::iter::empty())?,
    };
    write_debug(&report)?;
    Ok(match report.state {
        AcquisitionState::Complete => CommandStatus::Success,
        AcquisitionState::ServerExited
        | AcquisitionState::TimedOut
        | AcquisitionState::RequirementConflict
        | AcquisitionState::SupervisionFailed => CommandStatus::Failure,
    })
}

fn remove(id: ModId, root: PathBuf, additional: Vec<PathBuf>) -> CliResult {
    let inventory = Inventory::scan_with(root, additional);
    if !inventory.issues().is_empty() {
        let details = inventory
            .issues()
            .iter()
            .map(|issue| {
                format!(
                    "{:?} at '{}': {}",
                    issue.kind,
                    issue.path.display(),
                    issue.message
                )
            })
            .collect::<Vec<_>>()
            .join("; ");
        return Err(invalid(format!(
            "refusing removal because the inventory scan was incomplete: {details}"
        ))
        .into());
    }
    write_debug(&inventory.remove_all(id))
}

fn discover_server() -> CliResult<PathBuf> {
    let server = Installation::resolve()?.server().map_err(|source| {
        invalid(format!(
            "could not select a dedicated server through Steam: {source}; pass --server <file> explicitly"
        ))
    })?;
    Ok(server.path().to_path_buf())
}

fn binaries(roots: Vec<PathBuf>) -> CliResult {
    let installation = if roots.is_empty() {
        Installation::resolve()?
    } else {
        Installation::resolve_from(roots)?
    };
    write_debug(&installation.details())
}

fn write_debug(value: &impl Debug) -> CliResult {
    let stdout = io::stdout();
    let mut output = stdout.lock();
    writeln!(output, "{value:#?}")?;
    Ok(())
}

fn invalid(message: impl Into<String>) -> io::Error {
    io::Error::new(io::ErrorKind::InvalidInput, message.into())
}
