//! game-data-pak - Command-line interface
//! ======================================
//!
//! Packs a directory into a new Enfusion PAK archive.

#![expect(
    clippy::print_stderr,
    reason = "the CLI contract reports diagnostics and mutation summaries on stderr"
)]

use std::{
    path::{Path, PathBuf},
    process::ExitCode,
};

use clap::{Parser, Subcommand};
use enfusion_logistics::pak::{PakWriteErr, PakWriter};

#[derive(Parser)]
#[command(
    name = "game-data-pak",
    version,
    about = "Create an Enfusion PAK archive from a directory",
    after_help = "Archive outputs are never overwritten.\nExit codes: 0 success, 1 command failure, 2 usage error.",
    arg_required_else_help = true
)]
struct Cli {
    #[command(subcommand)]
    command: Command,
}

#[derive(Subcommand)]
enum Command {
    /// Pack a directory into a new uncompressed PAK archive.
    #[command(alias = "write")]
    Pack {
        /// Directory tree to pack.
        #[arg(value_name = "SOURCE_DIRECTORY")]
        source: PathBuf,

        /// New PAK archive to create.
        #[arg(value_name = "NEW_ARCHIVE")]
        destination: PathBuf,
    },
}

fn main() -> ExitCode {
    match Cli::parse().command.run() {
        Ok(()) => ExitCode::SUCCESS,
        Err(error) => {
            eprintln!("error: {error}");
            ExitCode::FAILURE
        }
    }
}

impl Command {
    fn run(self) -> Result<(), PakWriteErr> {
        match self {
            Self::Pack {
                source,
                destination,
            } => pack_directory(&source, &destination),
        }
    }
}

fn pack_directory(source: &Path, destination: &Path) -> Result<(), PakWriteErr> {
    let outcome = PakWriter::pack_directory(source, destination)?;
    eprintln!(
        "packed {} files and {} directories ({} bytes) into {}",
        outcome.file_count(),
        outcome.directory_count(),
        outcome.input_bytes(),
        destination.display()
    );
    Ok(())
}
