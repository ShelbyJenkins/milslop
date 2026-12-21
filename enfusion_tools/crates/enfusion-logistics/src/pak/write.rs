//! enfusion-logistics - PAK writing
//! ================================
//!
//! Writes deterministic uncompressed Enfusion PAK archives from explicit
//! virtual paths and readers, with a strict directory-packing convenience.

mod archive;
mod content;
mod encoder;
mod filesystem;
mod tree;

use std::{
    io::{self, Read},
    path::{Path, PathBuf},
};

use thiserror::Error;

use crate::host_path::HostPath;

use super::{PakPathErr, PakVirtualPath};

/// One explicit virtual path, declared length, and content reader to encode.
pub struct PakWriteEntry<R> {
    virtual_path: PakVirtualPath,
    decompressed_len: u32,
    reader: R,
}

/// Structural PAK archive writing operations.
pub struct PakWriter;

/// Counts and canonical output path from a completed PAK write.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct PakWriteOutcome {
    archive_path: PathBuf,
    file_count: usize,
    directory_count: usize,
    input_bytes: u64,
}

/// An error validating inputs or encoding a PAK archive.
#[derive(Debug, Error)]
pub enum PakWriteErr {
    #[error(transparent)]
    InvalidVirtualPath { source: PakPathErr },
    #[error("PAK entry {virtual_path:?} is {len} bytes and exceeds the u32 format limit")]
    EntryTooLarge { virtual_path: String, len: u64 },
    #[error("invalid PAK output {path}: {reason}")]
    InvalidOutput { path: PathBuf, reason: &'static str },
    #[error("PAK output {path} already exists; refusing to overwrite it")]
    OutputExists { path: PathBuf },
    #[error("invalid pack source {path}: {reason}")]
    InvalidSource { path: PathBuf, reason: String },
    #[error("PAK path {virtual_path:?} conflicts with an existing {existing_kind}")]
    PathConflict {
        virtual_path: String,
        existing_kind: &'static str,
    },
    #[error("pack source {path} changed while the archive was being written")]
    SourceChanged { path: PathBuf },
    #[error("PAK entry {virtual_path:?} declared {expected} bytes but produced {actual}")]
    EntryLengthMismatch {
        virtual_path: String,
        expected: u64,
        actual: u64,
    },
    #[error("cannot encode PAK {archive}: {reason}")]
    ArchiveLimit {
        archive: PathBuf,
        reason: &'static str,
    },
    #[error("could not read PAK entry {virtual_path:?}: {source}")]
    ReadEntry {
        virtual_path: String,
        source: io::Error,
    },
    #[error("could not {operation} {path}: {source}")]
    Io {
        operation: &'static str,
        path: PathBuf,
        source: io::Error,
    },
}

impl<R> PakWriteEntry<R> {
    /// Validates an explicit PAK virtual path and declared reader length.
    pub fn new(
        virtual_path: impl Into<String>,
        decompressed_len: u64,
        reader: R,
    ) -> Result<Self, PakWriteErr> {
        let virtual_path = PakVirtualPath::new(virtual_path)
            .map_err(|source| PakWriteErr::InvalidVirtualPath { source })?;
        let decompressed_len =
            u32::try_from(decompressed_len).map_err(|_| PakWriteErr::EntryTooLarge {
                virtual_path: virtual_path.as_str().to_owned(),
                len: decompressed_len,
            })?;
        Ok(Self {
            virtual_path,
            decompressed_len,
            reader,
        })
    }

    /// Returns the exact virtual path that will be encoded.
    #[must_use]
    pub fn virtual_path(&self) -> &str {
        self.virtual_path.as_str()
    }

    /// Returns the declared byte length that the reader must produce.
    #[must_use]
    pub fn decompressed_len(&self) -> u64 {
        u64::from(self.decompressed_len)
    }
}

impl PakWriter {
    /// Creates a new uncompressed PAK from explicit paths and readers.
    ///
    /// Entries are sorted by virtual path before writing. Readers must produce
    /// exactly their declared lengths, and an existing output is never opened.
    pub fn write<R: Read, I: IntoIterator<Item = PakWriteEntry<R>>>(
        destination: &Path,
        entries: I,
    ) -> Result<PakWriteOutcome, PakWriteErr> {
        archive::ArchiveWriter::write(destination, entries)
    }

    /// Creates a new uncompressed PAK from one normal directory tree.
    ///
    /// Relative filesystem paths become exact PAK paths. Symlinks, reparse
    /// points, non-UTF-8 names, and a destination inside the source are
    /// rejected.
    pub fn pack_directory(
        source: &Path,
        destination: &Path,
    ) -> Result<PakWriteOutcome, PakWriteErr> {
        archive::ArchiveWriter::pack_directory(source, destination)
    }
}

impl PakWriteOutcome {
    /// Returns the absolute path of the created archive.
    #[must_use]
    pub fn archive_path(&self) -> &Path {
        &self.archive_path
    }

    /// Returns the encoded file count.
    #[must_use]
    pub const fn file_count(&self) -> usize {
        self.file_count
    }

    /// Returns the encoded non-root directory count.
    #[must_use]
    pub const fn directory_count(&self) -> usize {
        self.directory_count
    }

    /// Returns the checked sum of declared input lengths.
    #[must_use]
    pub const fn input_bytes(&self) -> u64 {
        self.input_bytes
    }
}
