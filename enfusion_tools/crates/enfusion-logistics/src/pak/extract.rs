//! enfusion-logistics - PAK extraction
//! ===================================
//!
//! Materializes caller-selected PAK entries using archive identity and exact
//! virtual paths only. Strict path translation rejects unsafe names instead
//! of sanitizing them.

mod manifest;
mod output;
mod plan;
mod runner;
mod writer;

#[cfg(test)]
mod tests;

use std::{
    fmt, io,
    path::{Path, PathBuf},
};

use thiserror::Error;

use crate::{ByteSize, host_path::HostPath};

use super::{PakArchiveNamespace, PakEntry, PakErr, PakFiles, PakPathErr, PakVirtualPath};

/// The optional manifest filename reserved at an extraction root.
pub const PAK_EXTRACTION_MANIFEST: &str = "pak-extraction-manifest.json";

/// How virtual paths from multiple archives are placed below the output root.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum PakExtractLayout {
    /// Scope entries only when the catalog contains multiple archives.
    Automatic,
    /// Always place entries below their archive namespace.
    ArchiveScoped,
}

/// How a completed extraction becomes visible at its destination.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum PakExtractPublication {
    /// Write directly into the newly created destination directory.
    Direct,
    /// Write to a sibling staging directory and rename it when complete.
    Atomic,
}

/// Whether extraction writes provenance and decompressed-content hashes.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum PakExtractManifest {
    /// Do not write an extraction manifest.
    None,
    /// Record archive, path, destination, and decompressed length.
    Entries,
    /// Record entry metadata and a SHA-256 digest of extracted bytes.
    Sha256,
}

/// Structural extraction behavior selected by the caller.
#[must_use]
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct PakExtractOptions {
    layout: PakExtractLayout,
    publication: PakExtractPublication,
    manifest: PakExtractManifest,
}

/// One successfully extracted entry and its retained provenance.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct PakExtractedEntry {
    archive_path: PathBuf,
    archive_namespace: String,
    virtual_path: String,
    relative_path: PathBuf,
    relative_slash_path: String,
    decompressed_len: ByteSize,
    sha256: Option<String>,
}

/// The completed extraction root and deterministic entry inventory.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct PakExtraction {
    root: PathBuf,
    entries: Vec<PakExtractedEntry>,
    total_bytes: ByteSize,
    manifest_path: Option<PathBuf>,
}

/// How far a running extraction has advanced, reported once per written
/// entry against the plan fixed before the first write.
///
/// Planning walks every archive index before any byte is written, so both
/// totals are final for the whole extraction from the first report onward.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct PakExtractProgress<'a> {
    written: &'a PakExtractedEntry,
    written_files: usize,
    planned_files: usize,
    written_bytes: u64,
    planned_bytes: u64,
}

/// An error planning, writing, verifying, or publishing an extraction.
#[derive(Debug, Error)]
pub enum PakExtractErr {
    #[error(transparent)]
    Pak(PakErr),
    #[error("invalid extraction path {path}: {reason}")]
    InvalidDestination { path: PathBuf, reason: &'static str },
    #[error("extraction destination {path} already exists; refusing to overwrite it")]
    OutputExists { path: PathBuf },
    #[error(fmt = fmt_unsafe_path)]
    UnsafePath {
        archive: PathBuf,
        virtual_path: Option<String>,
        source: PakPathErr,
    },
    #[error(
        "archive namespace {namespace:?} is ambiguous for {first_archive} and {second_archive}"
    )]
    NamespaceCollision {
        namespace: String,
        first_archive: PathBuf,
        second_archive: PathBuf,
    },
    #[error("extraction destination {destination:?} collides with {other:?}")]
    DestinationCollision { destination: String, other: String },
    #[error("decompressed length accounting overflowed at {virtual_path:?} in {archive}")]
    LengthOverflow {
        archive: PathBuf,
        virtual_path: String,
    },
    #[error("{virtual_path:?} in {archive} advertised {expected} bytes but produced {actual}")]
    LengthMismatch {
        archive: PathBuf,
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
    #[error("could not serialize extraction manifest {path}: {source}")]
    Manifest {
        path: PathBuf,
        source: serde_json::Error,
    },
    #[error("could not publish extraction {staging} as {destination}: {source}")]
    Publish {
        staging: PathBuf,
        destination: PathBuf,
        source: io::Error,
    },
    #[error("{original}; could not clean staging directory {staging}: {source}")]
    Cleanup {
        staging: PathBuf,
        original: Box<Self>,
        source: io::Error,
    },
}

impl Default for PakExtractOptions {
    fn default() -> Self {
        Self::new()
    }
}

impl PakExtractOptions {
    /// Returns strict extraction defaults with automatic scoping, direct
    /// publication, and no manifest.
    pub const fn new() -> Self {
        Self {
            layout: PakExtractLayout::Automatic,
            publication: PakExtractPublication::Direct,
            manifest: PakExtractManifest::None,
        }
    }

    /// Selects automatic or always archive-scoped output placement.
    pub const fn with_layout(mut self, layout: PakExtractLayout) -> Self {
        self.layout = layout;
        self
    }

    /// Selects direct or staged atomic publication.
    pub const fn with_publication(mut self, publication: PakExtractPublication) -> Self {
        self.publication = publication;
        self
    }

    /// Selects manifest and checksum behavior.
    pub const fn with_manifest(mut self, manifest: PakExtractManifest) -> Self {
        self.manifest = manifest;
        self
    }
}

impl PakExtraction {
    /// Returns the absolute completed extraction root.
    #[must_use]
    pub fn root(&self) -> &Path {
        &self.root
    }

    /// Returns entries in deterministic extracted-path order.
    #[must_use]
    pub fn entries(&self) -> &[PakExtractedEntry] {
        &self.entries
    }

    /// Returns the number of extracted files.
    #[must_use]
    pub const fn file_count(&self) -> usize {
        self.entries.len()
    }

    /// Returns the checked sum of decompressed entry lengths.
    #[must_use]
    pub const fn total_bytes(&self) -> ByteSize {
        self.total_bytes
    }

    /// Returns the manifest path when manifest output was requested.
    #[must_use]
    pub fn manifest_path(&self) -> Option<&Path> {
        self.manifest_path.as_deref()
    }
}

impl PakExtractedEntry {
    /// Returns the physical archive containing the entry.
    #[must_use]
    pub fn archive_path(&self) -> &Path {
        &self.archive_path
    }

    /// Returns the stable archive namespace used by the extraction.
    #[must_use]
    pub fn archive_namespace(&self) -> &str {
        &self.archive_namespace
    }

    /// Returns the exact virtual path from the archive.
    #[must_use]
    pub fn virtual_path(&self) -> &str {
        &self.virtual_path
    }

    /// Returns the entry path relative to the extraction root.
    #[must_use]
    pub fn relative_path(&self) -> &Path {
        &self.relative_path
    }

    /// Returns the relative extraction path with forward-slash separators.
    #[must_use]
    pub fn relative_slash_path(&self) -> &str {
        &self.relative_slash_path
    }

    /// Returns the verified decompressed byte length.
    #[must_use]
    pub const fn decompressed_len(&self) -> ByteSize {
        self.decompressed_len
    }

    /// Returns the decompressed SHA-256 digest when requested.
    #[must_use]
    pub fn sha256(&self) -> Option<&str> {
        self.sha256.as_deref()
    }
}

impl PakExtractProgress<'_> {
    /// Returns the entry whose completion produced this report.
    #[must_use]
    pub const fn written(&self) -> &PakExtractedEntry {
        self.written
    }

    /// Returns how many planned entries are written, including this one.
    #[must_use]
    pub const fn written_files(&self) -> usize {
        self.written_files
    }

    /// Returns how many entries the whole extraction will write.
    #[must_use]
    pub const fn planned_files(&self) -> usize {
        self.planned_files
    }

    /// Returns the decompressed bytes written so far.
    #[must_use]
    pub const fn written_bytes(&self) -> u64 {
        self.written_bytes
    }

    /// Returns the decompressed bytes the whole extraction will write.
    #[must_use]
    pub const fn planned_bytes(&self) -> u64 {
        self.planned_bytes
    }
}

impl PakFiles {
    /// Extracts every entry using only archive identity and virtual paths.
    pub fn extract(
        &self,
        destination: &Path,
        options: PakExtractOptions,
    ) -> Result<PakExtraction, PakExtractErr> {
        self.extract_matching(destination, options, |_| true)
    }

    /// Extracts entries accepted by caller policy while retaining structural
    /// validation, archive scoping, and byte verification in this crate.
    pub fn extract_matching<F>(
        &self,
        destination: &Path,
        options: PakExtractOptions,
        include: F,
    ) -> Result<PakExtraction, PakExtractErr>
    where
        F: FnMut(&PakEntry<'_>) -> bool,
    {
        self.extract_matching_observed(destination, options, include, |_| {})
    }

    /// Extracts matching entries, reporting each written entry against the
    /// fixed plan.
    ///
    /// Entries are written concurrently, but the observer runs on the calling
    /// thread, one report at a time, so a slow observer slows extraction.
    /// Throttling belongs to the caller: a large selection reports hundreds of
    /// thousands of times. Reports arrive in completion order, which under
    /// concurrency is not plan order; the returned inventory is in plan order
    /// regardless.
    pub fn extract_matching_observed<F, O>(
        &self,
        destination: &Path,
        options: PakExtractOptions,
        include: F,
        observe: O,
    ) -> Result<PakExtraction, PakExtractErr>
    where
        F: FnMut(&PakEntry<'_>) -> bool,
        O: FnMut(PakExtractProgress<'_>),
    {
        runner::Extractor::extract(self, destination, options, include, observe)
    }
}

#[expect(
    clippy::ref_option,
    reason = "thiserror formatter hooks receive references to enum fields"
)]
fn fmt_unsafe_path(
    archive: &Path,
    virtual_path: &Option<String>,
    source: &PakPathErr,
    formatter: &mut fmt::Formatter<'_>,
) -> fmt::Result {
    if let Some(virtual_path) = virtual_path {
        write!(
            formatter,
            "cannot extract {virtual_path:?} from {}: {source}",
            archive.display()
        )
    } else {
        write!(
            formatter,
            "cannot derive an extraction namespace for {}: {source}",
            archive.display()
        )
    }
}
