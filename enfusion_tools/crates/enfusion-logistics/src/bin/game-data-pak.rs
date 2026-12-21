//! game-data-pak - Command-line interface
//! ======================================
//!
//! Exposes the structural library operations for archive inspection,
//! extraction, and directory packing.

#![expect(
    clippy::print_stderr,
    reason = "the CLI contract reports diagnostics and mutation summaries on stderr"
)]

use std::{
    fs::{self, OpenOptions},
    io::{self, BufWriter, Write},
    path::{Path, PathBuf},
    process::ExitCode,
};

use clap::{Parser, Subcommand};
use enfusion_logistics::pak::{
    PakErr, PakExtractErr, PakExtractManifest, PakExtractOptions, PakExtractPublication, PakFiles,
    PakPathErr, PakVirtualPath, PakWriteErr, PakWriter,
};
use thiserror::Error;

#[derive(Parser)]
#[command(
    name = "game-data-pak",
    version,
    about = "Inspect, extract, and create structural Enfusion PAK archives",
    after_help = "The read command writes entry bytes to stdout when OUTPUT is omitted or '-'.\n\
                  Extraction and archive outputs are never overwritten. --sha256 writes an \
                  extraction manifest with decompressed-content hashes.\n\
                  Exit codes: 0 success, 1 command failure, 2 usage error.",
    arg_required_else_help = true
)]
struct Cli {
    #[command(subcommand)]
    command: Command,
}

#[derive(Subcommand)]
enum Command {
    /// List every virtual file and its decompressed byte length.
    List {
        /// PAK archive to inspect.
        #[arg(value_name = "ARCHIVE")]
        archive: PathBuf,
    },

    /// Read one virtual file to stdout or a new output file.
    Read {
        /// PAK archive to read.
        #[arg(value_name = "ARCHIVE")]
        archive: PathBuf,

        /// Exact virtual path, with or without its leading slash.
        #[arg(value_name = "VIRTUAL_PATH")]
        virtual_path: String,

        /// New output file, or '-' for stdout.
        #[arg(value_name = "OUTPUT")]
        output: Option<PathBuf>,
    },

    /// Extract every virtual file into a new directory.
    Extract {
        /// PAK archive to extract.
        #[arg(value_name = "ARCHIVE")]
        archive: PathBuf,

        /// New extraction directory.
        #[arg(value_name = "NEW_DIRECTORY")]
        destination: PathBuf,

        /// Write an entry inventory without content hashes.
        #[arg(long, conflicts_with = "sha256")]
        manifest: bool,

        /// Write an entry inventory with decompressed-content SHA-256 hashes.
        #[arg(long, conflicts_with = "manifest")]
        sha256: bool,
    },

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
    fn run(self) -> Result<(), CliErr> {
        match self {
            Self::List { archive } => list_archive(&archive),
            Self::Read {
                archive,
                virtual_path,
                output,
            } => read_entry(&archive, &virtual_path, output.as_deref()),
            Self::Extract {
                archive,
                destination,
                manifest,
                sha256,
            } => extract_archive(
                &archive,
                &destination,
                match (manifest, sha256) {
                    (false, false) => PakExtractManifest::None,
                    (true, false) => PakExtractManifest::Entries,
                    (false, true) => PakExtractManifest::Sha256,
                    (true, true) => return Err(CliErr::ConflictingManifestFlags),
                },
            ),
            Self::Pack {
                source,
                destination,
            } => pack_directory(&source, &destination),
        }
    }
}

fn open_archive(path: &Path) -> Result<PakFiles, CliErr> {
    PakFiles::from_pak_paths([path]).map_err(Into::into)
}

fn list_archive(path: &Path) -> Result<(), CliErr> {
    let archive = open_archive(path)?;
    archive.verify()?;
    let stdout = io::stdout();
    let mut output = BufWriter::new(stdout.lock());
    for entry in archive.files() {
        writeln!(output, "{}\t{}", entry.len(), entry.path()).map_err(|source| {
            CliErr::io("write the archive listing", Path::new("<stdout>"), source)
        })?;
    }
    output
        .flush()
        .map_err(|source| CliErr::io("flush the archive listing", Path::new("<stdout>"), source))?;
    archive.verify()?;
    Ok(())
}

fn read_entry(
    archive_path: &Path,
    requested_path: &str,
    output_path: Option<&Path>,
) -> Result<(), CliErr> {
    let archive = open_archive(archive_path)?;
    archive.verify()?;
    let requested_path = if requested_path.starts_with('/') {
        requested_path.to_owned()
    } else {
        format!("/{requested_path}")
    };
    let virtual_path = PakVirtualPath::new(requested_path)?;
    let entry = archive
        .files()
        .find(|entry| entry.path() == virtual_path.as_str())
        .ok_or_else(|| CliErr::EntryMissing(virtual_path.as_str().to_owned()))?;
    let mut input = entry.open()?;

    if output_path.is_none_or(|path| path == Path::new("-")) {
        let stdout = io::stdout();
        let mut output = stdout.lock();
        let copied = io::copy(&mut input, &mut output)
            .map_err(|source| CliErr::io("write the PAK entry", Path::new("<stdout>"), source))?;
        if copied != entry.len() {
            return Err(CliErr::LengthMismatch {
                virtual_path: entry.path().to_owned(),
                expected: entry.len(),
                actual: copied,
            });
        }
        output
            .flush()
            .map_err(|source| CliErr::io("flush the PAK entry", Path::new("<stdout>"), source))?;
    } else if let Some(output_path) = output_path {
        let file = OpenOptions::new()
            .write(true)
            .create_new(true)
            .open(output_path)
            .map_err(|source| CliErr::io("create the entry output", output_path, source))?;
        let mut output = BufWriter::new(file);
        let result = (|| {
            let copied = io::copy(&mut input, &mut output)
                .map_err(|source| CliErr::io("write the PAK entry", output_path, source))?;
            if copied != entry.len() {
                return Err(CliErr::LengthMismatch {
                    virtual_path: entry.path().to_owned(),
                    expected: entry.len(),
                    actual: copied,
                });
            }
            output
                .flush()
                .map_err(|source| CliErr::io("flush the entry output", output_path, source))?;
            output
                .get_ref()
                .sync_all()
                .map_err(|source| CliErr::io("sync the entry output", output_path, source))
        })();
        if result.is_err() {
            drop(output);
            let _ = fs::remove_file(output_path);
        }
        result?;
    }
    archive.verify()?;
    Ok(())
}

fn extract_archive(
    archive_path: &Path,
    destination: &Path,
    manifest: PakExtractManifest,
) -> Result<(), CliErr> {
    let archive = open_archive(archive_path)?;
    let extraction = archive.extract(
        destination,
        PakExtractOptions::new()
            .with_publication(PakExtractPublication::Atomic)
            .with_manifest(manifest),
    )?;
    eprintln!(
        "extracted {} files ({}) to {}",
        extraction.file_count(),
        extraction.total_bytes().display().si(),
        destination.display()
    );
    Ok(())
}

fn pack_directory(source: &Path, destination: &Path) -> Result<(), CliErr> {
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

#[derive(Debug, Error)]
enum CliErr {
    #[error("--manifest and --sha256 cannot be used together")]
    ConflictingManifestFlags,
    #[error(transparent)]
    Pak(#[from] PakErr),
    #[error(transparent)]
    Path(#[from] PakPathErr),
    #[error(transparent)]
    Extract(#[from] PakExtractErr),
    #[error(transparent)]
    Write(#[from] PakWriteErr),
    #[error("the PAK does not contain {0}")]
    EntryMissing(String),
    #[error("PAK entry {virtual_path} advertised {expected} bytes but produced {actual}")]
    LengthMismatch {
        virtual_path: String,
        expected: u64,
        actual: u64,
    },
    #[error("could not {operation} {path}: {source}")]
    Io {
        operation: &'static str,
        path: PathBuf,
        source: io::Error,
    },
}

impl CliErr {
    fn io(operation: &'static str, path: &Path, source: io::Error) -> Self {
        Self::Io {
            operation,
            path: path.to_path_buf(),
            source,
        }
    }
}
