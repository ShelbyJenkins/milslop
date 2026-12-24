//! enfusion-logistics - PAK archives
//! =================================
//!
//! Discovers Enfusion PAK archives, enumerates their virtual files with
//! archive provenance, and returns decompressed readers or owned bytes.

mod archive;
mod discovery;

#[cfg(test)]
mod tests;

use std::{
    collections::HashSet,
    io::{self, Read, Seek},
    path::{Path, PathBuf},
    time::SystemTime,
};

use enfusion_pak::vfs::FileSystem;
use thiserror::Error;

use crate::host_path::HostPath;

use archive::{Archives, IndexedFile, PakArchive};
use discovery::PakPathRecords;

/// A read-only catalog over one or more Enfusion PAK archives.
///
/// Archives remain separate: duplicate virtual paths are returned once per
/// containing archive, and each entry is always read from its original PAK.
///
/// Archives are memory-mapped. Keep the install quiescent for the catalog's
/// lifetime and drop and rebuild it after an update. [`Self::verify`] compares
/// archive length and modified time with the values captured at open, but this
/// is an advisory before/after-batch check rather than torn-read protection.
/// Rust file handles allow write and delete sharing on Windows by default, so
/// another process can still replace or rewrite a mapped archive between
/// checks.
pub struct PakFiles {
    archives: Archives,
}

/// A deterministic, non-empty snapshot of physical PAK files below one
/// add-ons directory.
///
/// Discovery reads filesystem metadata only. It does not map, parse, or
/// enumerate archive contents.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct PakPaths {
    addons_dir: PathBuf,
    records: PakPathRecords,
}

/// One physical PAK discovered beneath an add-ons directory.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct PakPath {
    path: PathBuf,
    relative_path: PathBuf,
    snapshot: archive::ArchiveSnapshot,
}

/// A file indexed from a PAK archive.
pub struct PakEntry<'a> {
    archive: &'a PakArchive,
    file: &'a IndexedFile,
}

impl PakFiles {
    /// Finds and opens every `.pak` below an add-ons directory.
    ///
    /// Directory symlinks are not followed. Archive paths are sorted before
    /// opening so archive and entry iteration is deterministic.
    pub fn from_addons_dir(addons_dir: &Path) -> Result<Self, PakErr> {
        let paths = PakPaths::discover(addons_dir)?;
        Self::from_discovered(&paths)
    }

    /// Opens an explicit, non-empty set of `.pak` files.
    ///
    /// The supplied order is retained. The constructor fails if any archive
    /// cannot be opened, parsed, or fully enumerated.
    pub fn from_pak_paths<I, P>(paths: I) -> Result<Self, PakErr>
    where
        I: IntoIterator<Item = P>,
        P: Into<PathBuf>,
    {
        let mut seen = HashSet::new();
        let paths = paths
            .into_iter()
            .map(Into::into)
            .map(|path| PakPath::validate_explicit(path, &mut seen))
            .collect::<Result<Vec<_>, _>>()?;
        Self::open_paths(paths)
    }

    /// Opens explicit `.pak` files with caller-supplied extraction namespaces.
    ///
    /// Archive order is retained. Namespaces are kept exactly as supplied and
    /// are validated only when an archive-scoped extraction is requested, so
    /// an unrepresentable namespace never prevents entry reads.
    pub fn from_namespaced_pak_paths<I, P, N>(archives: I) -> Result<Self, PakErr>
    where
        I: IntoIterator<Item = (P, N)>,
        P: Into<PathBuf>,
        N: Into<PathBuf>,
    {
        let mut seen = HashSet::new();
        let mut paths = Vec::new();
        for (path, namespace) in archives {
            let path = PakPath::validate_explicit(path.into(), &mut seen)?;
            paths.push((path, namespace.into()));
        }
        let mut paths = paths.into_iter();
        let Some((first_path, first_namespace)) = paths.next() else {
            return Err(PakErr::NoPakPaths);
        };
        let one = PakArchive::open(first_path, Some(first_namespace))?;
        let others = paths
            .map(|(path, namespace)| PakArchive::open(path, Some(namespace)))
            .collect::<Result<Vec<_>, _>>()?;
        Ok(Self {
            archives: Archives { one, others },
        })
    }

    /// Opens the exact archive set captured by [`PakPaths::discover`].
    ///
    /// Opening fails with [`PakErr::ArchiveChanged`] if an archive's length or
    /// modified time no longer matches the discovery snapshot.
    pub fn from_discovered(paths: &PakPaths) -> Result<Self, PakErr> {
        let one = PakArchive::open_discovered(&paths.records.one)?;
        let others = paths
            .records
            .others
            .iter()
            .map(PakArchive::open_discovered)
            .collect::<Result<Vec<_>, _>>()?;

        Ok(Self {
            archives: Archives { one, others },
        })
    }

    /// Returns every file from every archive, retaining archive provenance.
    pub fn files(&self) -> impl Iterator<Item = PakEntry<'_>> + '_ {
        self.archives.iter().flat_map(|archive| {
            archive
                .files
                .iter()
                .map(move |file| PakEntry { archive, file })
        })
    }

    /// Returns the number of open PAK archives.
    #[must_use]
    pub fn archive_count(&self) -> usize {
        self.archives.iter().count()
    }

    /// Checks that every archive still has its opening length and modified
    /// time.
    ///
    /// Run this immediately before and after a batch read. It detects common
    /// install updates but cannot prevent or detect every concurrent rewrite;
    /// callers must keep the archive set quiescent while using the catalog.
    pub fn verify(&self) -> Result<(), PakErr> {
        self.archives.iter().try_for_each(PakArchive::verify)
    }

    fn open_paths<I: IntoIterator<Item = PathBuf>>(paths: I) -> Result<Self, PakErr> {
        let mut paths = paths.into_iter();
        let first_path = paths.next().ok_or(PakErr::NoPakPaths)?;
        let one = PakArchive::open(first_path, None)?;
        let others = paths
            .map(|path| PakArchive::open(path, None))
            .collect::<Result<Vec<_>, _>>()?;

        Ok(Self {
            archives: Archives { one, others },
        })
    }
}

impl PakPaths {
    /// Discovers a deterministic, non-empty snapshot of physical PAK files.
    ///
    /// Directory links and Windows reparse points are not followed. Every
    /// returned archive is a canonical normal file beneath the canonical
    /// add-ons root.
    pub fn discover(addons_dir: &Path) -> Result<Self, PakErr> {
        discovery::PakDiscovery::discover(addons_dir)
    }

    /// Returns the canonical add-ons root used for discovery.
    #[must_use]
    pub fn addons_dir(&self) -> &Path {
        &self.addons_dir
    }

    /// Returns the number of discovered archives.
    #[must_use]
    pub fn archive_count(&self) -> usize {
        self.iter().count()
    }

    /// Iterates over discovered archives in deterministic physical-path order.
    pub fn iter(&self) -> impl Iterator<Item = &PakPath> {
        std::iter::once(&self.records.one).chain(self.records.others.iter())
    }
}

impl PakPath {
    /// Returns the canonical physical archive path.
    #[must_use]
    pub fn path(&self) -> &Path {
        &self.path
    }

    /// Returns the archive path relative to the discovered add-ons root.
    #[must_use]
    pub fn relative_path(&self) -> &Path {
        &self.relative_path
    }

    /// Returns the archive byte length captured during discovery.
    #[must_use]
    pub const fn len(&self) -> u64 {
        self.snapshot.len
    }

    /// Returns `true` if the physical archive was empty at discovery.
    #[must_use]
    pub const fn is_empty(&self) -> bool {
        self.snapshot.len == 0
    }

    /// Returns the archive modified time captured during discovery.
    #[must_use]
    pub const fn modified(&self) -> SystemTime {
        self.snapshot.modified
    }
}

impl PakEntry<'_> {
    /// Returns the physical `.pak` containing this entry.
    #[must_use]
    pub fn archive_path(&self) -> &Path {
        self.archive.path.as_path()
    }

    /// Returns the discovered or caller-supplied extraction namespace.
    ///
    /// Explicit archives opened without namespaces return `None`; extraction
    /// can derive a unique namespace from each archive filename when needed.
    #[must_use]
    pub fn archive_namespace(&self) -> Option<&Path> {
        self.archive.namespace.as_deref()
    }

    /// Returns the exact virtual path recorded in the archive.
    #[must_use]
    pub const fn path(&self) -> &str {
        self.file.path.as_str()
    }

    /// Returns the decompressed size in bytes.
    #[must_use]
    pub const fn len(&self) -> u64 {
        self.file.decompressed_len
    }

    /// Returns `true` when the decompressed entry is empty.
    #[must_use]
    pub const fn is_empty(&self) -> bool {
        self.file.decompressed_len == 0
    }

    /// Opens the entry and transparently decompresses it.
    ///
    /// `enfusion_pak` eagerly allocates and decompresses the complete entry
    /// before returning this reader. This is not a streaming decompressor.
    pub fn open(&self) -> Result<impl Read + Seek + Send, PakErr> {
        self.archive
            .vfs
            .open_file(self.file.path.as_str())
            .map_err(|source| self.read_error(source))
    }

    /// Returns the entry's owned, decompressed bytes.
    ///
    /// The second destination buffer reserves at most 8 MiB initially, but it
    /// can still grow to the complete entry size. Together with the eager
    /// allocation performed by [`Self::open`], peak memory is not bounded.
    pub fn read(&self) -> Result<Vec<u8>, PakErr> {
        let mut reader = self.open()?;
        let mut bytes = Vec::with_capacity(self.file.read_capacity());
        reader
            .read_to_end(&mut bytes)
            .map_err(|source| self.read_error(source.into()))?;

        self.file
            .validate_read_length(&self.archive.path, bytes.len())?;
        Ok(bytes)
    }

    fn read_error(&self, source: enfusion_pak::vfs::VfsError) -> PakErr {
        PakErr::Read {
            archive: self.archive.path.clone(),
            virtual_path: self.file.path.clone(),
            source: Box::new(source),
        }
    }
}

/// An error opening, indexing, or reading PAK archives.
#[derive(Debug, Error)]
pub enum PakErr {
    /// The add-ons directory or one of its descendants could not be inspected.
    #[error("could not scan {path}: {source}")]
    Scan { path: PathBuf, source: io::Error },
    /// The add-ons directory contains no PAK archives.
    #[error("no .pak archives found below {directory}")]
    NoArchives { directory: PathBuf },
    /// No explicit PAK paths were supplied.
    #[error("no .pak archive paths were provided")]
    NoPakPaths,
    /// A supplied path is not a safe archive input.
    #[error("invalid PAK path {path}: {reason}")]
    InvalidPath { path: PathBuf, reason: &'static str },
    /// A discovered archive resolved outside its add-ons root.
    #[error("PAK {path} resolves outside add-ons root {addons_dir}")]
    ArchiveOutsideAddons { path: PathBuf, addons_dir: PathBuf },
    /// The same physical archive was supplied or discovered more than once.
    #[error("PAK {path} was supplied or discovered more than once")]
    DuplicateArchive { path: PathBuf },
    /// A PAK could not be opened.
    #[error("could not open PAK {path}: {source}")]
    Open { path: PathBuf, source: io::Error },
    /// A PAK's filesystem metadata could not be inspected.
    #[error("could not inspect PAK {path}: {source}")]
    Inspect { path: PathBuf, source: io::Error },
    /// A PAK changed after it was opened.
    #[error("PAK {path} changed after it was opened")]
    ArchiveChanged { path: PathBuf },
    /// A PAK could not be memory-mapped.
    #[error("could not memory-map PAK {path}: {source}")]
    Map { path: PathBuf, source: io::Error },
    /// A PAK could not be parsed.
    #[error("could not parse PAK {path}: {source}")]
    Parse {
        path: PathBuf,
        source: enfusion_pak::error::PakError,
    },
    /// A parsed PAK does not contain a file index.
    #[error("PAK {path} has no file index")]
    MissingFileIndex { path: PathBuf },
    /// A PAK's virtual file tree could not be enumerated.
    #[error("could not enumerate {virtual_path} in PAK {archive}: {source}")]
    Enumerate {
        archive: PathBuf,
        virtual_path: String,
        source: Box<enfusion_pak::vfs::VfsError>,
    },
    /// A PAK entry could not be opened, decompressed, or read.
    #[error("could not read {virtual_path} from PAK {archive}: {source}")]
    Read {
        archive: PathBuf,
        virtual_path: String,
        source: Box<enfusion_pak::vfs::VfsError>,
    },
    /// A PAK entry produced a different decompressed length than advertised.
    #[error(
        "PAK entry {virtual_path} in {archive} advertised {expected} decompressed bytes but produced {actual}"
    )]
    LengthMismatch {
        archive: PathBuf,
        virtual_path: String,
        expected: u64,
        actual: u64,
    },
}
