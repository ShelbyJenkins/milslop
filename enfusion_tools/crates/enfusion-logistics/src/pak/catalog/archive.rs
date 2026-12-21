use std::{
    fs,
    path::{Path, PathBuf},
    sync::Arc,
    time::SystemTime,
};

use enfusion_pak::{
    pak_vfs::PakVfs,
    vfs::{FileSystem, VfsFileType},
    wrappers::bytes::BytesPakFileWrapper,
};
use memmap2::Mmap;

use super::*;

type ArchiveVfs = PakVfs<Arc<BytesPakFileWrapper<Mmap>>>;

pub const MAX_SECOND_BUFFER_PREALLOC: usize = 8 * 1024 * 1024;

pub struct PakArchive {
    pub path: PathBuf,
    pub namespace: Option<PathBuf>,
    pub snapshot: ArchiveSnapshot,
    pub vfs: ArchiveVfs,
    pub files: Vec<IndexedFile>,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct ArchiveSnapshot {
    pub len: u64,
    pub modified: SystemTime,
}

pub struct IndexedFile {
    pub path: String,
    pub decompressed_len: u64,
}

pub struct Archives {
    pub one: PakArchive,
    pub others: Vec<PakArchive>,
}

impl Archives {
    pub fn iter(&self) -> impl Iterator<Item = &PakArchive> {
        std::iter::once(&self.one).chain(self.others.iter())
    }
}

impl PakArchive {
    pub fn open_discovered(record: &PakPath) -> Result<Self, PakErr> {
        let archive = Self::open(record.path.clone(), Some(record.relative_path.clone()))?;
        if archive.snapshot == record.snapshot {
            Ok(archive)
        } else {
            Err(PakErr::ArchiveChanged {
                path: record.path.clone(),
            })
        }
    }

    pub fn open(path: PathBuf, namespace: Option<PathBuf>) -> Result<Self, PakErr> {
        let file = fs::File::open(&path).map_err(|source| PakErr::Open {
            path: path.clone(),
            source,
        })?;
        let metadata = file.metadata().map_err(|source| PakErr::Inspect {
            path: path.clone(),
            source,
        })?;
        let snapshot = ArchiveSnapshot::from_metadata(&path, &metadata)?;

        // SAFETY: The read-only mapping is retained by `BytesPakFileWrapper`
        // for every VFS access. Callers must treat mapped game archives as
        // immutable for the lifetime of this catalog.
        let mmap = unsafe { Mmap::map(&file) }.map_err(|source| PakErr::Map {
            path: path.clone(),
            source,
        })?;

        let parsed = enfusion_pak::PakFile::parse(&mmap).map_err(|source| PakErr::Parse {
            path: path.clone(),
            source,
        })?;

        // `PakVfs::new` currently unwraps this chunk internally.
        if parsed.file_chunk().is_none() {
            return Err(PakErr::MissingFileIndex { path });
        }

        let source = BytesPakFileWrapper::new(path.clone(), mmap, parsed);
        let vfs = PakVfs::new(Arc::new(source));
        let files = Self::index_files(&vfs, &path)?;

        Ok(Self {
            path,
            namespace,
            snapshot,
            vfs,
            files,
        })
    }

    pub fn verify(&self) -> Result<(), PakErr> {
        self.snapshot.verify(&self.path)
    }

    fn index_files(vfs: &ArchiveVfs, archive: &Path) -> Result<Vec<IndexedFile>, PakErr> {
        let mut files = Vec::new();
        Self::index_directory(vfs, archive, "/", &mut files)?;
        Ok(files)
    }

    fn index_directory(
        vfs: &ArchiveVfs,
        archive: &Path,
        directory: &str,
        files: &mut Vec<IndexedFile>,
    ) -> Result<(), PakErr> {
        let mut child_names = vfs
            .read_dir(directory)
            .map_err(|source| PakErr::Enumerate {
                archive: archive.to_path_buf(),
                virtual_path: directory.to_owned(),
                source: Box::new(source),
            })?
            .collect::<Vec<_>>();
        child_names.sort();

        for child_name in child_names {
            let child_path = if directory == "/" {
                format!("/{child_name}")
            } else {
                format!("{directory}/{child_name}")
            };
            let metadata =
                vfs.metadata(child_path.as_str())
                    .map_err(|source| PakErr::Enumerate {
                        archive: archive.to_path_buf(),
                        virtual_path: child_path.clone(),
                        source: Box::new(source),
                    })?;

            match metadata.file_type {
                VfsFileType::Directory => {
                    Self::index_directory(vfs, archive, &child_path, files)?;
                }
                VfsFileType::File => files.push(IndexedFile {
                    path: child_path,
                    decompressed_len: metadata.len,
                }),
            }
        }

        Ok(())
    }
}

impl ArchiveSnapshot {
    pub fn from_path(path: &Path) -> Result<Self, PakErr> {
        let metadata = fs::metadata(path).map_err(|source| PakErr::Inspect {
            path: path.to_path_buf(),
            source,
        })?;
        Self::from_metadata(path, &metadata)
    }

    pub fn from_metadata(path: &Path, metadata: &fs::Metadata) -> Result<Self, PakErr> {
        let modified = metadata.modified().map_err(|source| PakErr::Inspect {
            path: path.to_path_buf(),
            source,
        })?;
        Ok(Self {
            len: metadata.len(),
            modified,
        })
    }

    pub fn verify(self, path: &Path) -> Result<(), PakErr> {
        if Self::from_path(path)? == self {
            Ok(())
        } else {
            Err(PakErr::ArchiveChanged {
                path: path.to_path_buf(),
            })
        }
    }
}

impl IndexedFile {
    pub fn read_capacity(&self) -> usize {
        usize::try_from(self.decompressed_len)
            .unwrap_or(usize::MAX)
            .min(MAX_SECOND_BUFFER_PREALLOC)
    }

    pub fn validate_read_length(&self, archive: &Path, actual: usize) -> Result<(), PakErr> {
        let actual = u64::try_from(actual).unwrap_or(u64::MAX);
        if actual == self.decompressed_len {
            Ok(())
        } else {
            Err(PakErr::LengthMismatch {
                archive: archive.to_path_buf(),
                virtual_path: self.path.clone(),
                expected: self.decompressed_len,
                actual,
            })
        }
    }
}
