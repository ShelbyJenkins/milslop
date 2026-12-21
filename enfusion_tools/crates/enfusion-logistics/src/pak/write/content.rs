use std::{
    fs::{self, File},
    io::{self, Read},
    path::{Path, PathBuf},
    time::SystemTime,
};

use super::*;

pub struct ReaderContent<R> {
    pub virtual_path: String,
    pub reader: R,
}

pub struct FileContent {
    pub path: PathBuf,
    pub snapshot: FileSnapshot,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct FileSnapshot {
    pub len: u64,
    modified: SystemTime,
}

pub trait WriteContent {
    fn copy_to(
        &mut self,
        output: &mut File,
        virtual_path: &str,
        expected: u32,
    ) -> Result<(), PakWriteErr>;
}

impl<R: Read> WriteContent for ReaderContent<R> {
    fn copy_to(
        &mut self,
        output: &mut File,
        _virtual_path: &str,
        expected: u32,
    ) -> Result<(), PakWriteErr> {
        let limit = u64::from(expected) + 1;
        let actual = io::copy(&mut self.reader.by_ref().take(limit), output).map_err(|source| {
            PakWriteErr::ReadEntry {
                virtual_path: self.virtual_path.clone(),
                source,
            }
        })?;
        if actual != u64::from(expected) {
            return Err(PakWriteErr::EntryLengthMismatch {
                virtual_path: self.virtual_path.clone(),
                expected: u64::from(expected),
                actual,
            });
        }
        Ok(())
    }
}

impl WriteContent for FileContent {
    fn copy_to(
        &mut self,
        output: &mut File,
        virtual_path: &str,
        expected: u32,
    ) -> Result<(), PakWriteErr> {
        self.snapshot.verify(&self.path)?;
        let input = File::open(&self.path).map_err(|source| PakWriteErr::Io {
            operation: "open a pack source file",
            path: self.path.clone(),
            source,
        })?;
        let actual =
            io::copy(&mut input.take(u64::from(expected) + 1), output).map_err(|source| {
                PakWriteErr::Io {
                    operation: "copy a pack source file",
                    path: self.path.clone(),
                    source,
                }
            })?;
        if actual != u64::from(expected) {
            return Err(PakWriteErr::EntryLengthMismatch {
                virtual_path: virtual_path.to_owned(),
                expected: u64::from(expected),
                actual,
            });
        }
        self.snapshot.verify(&self.path)
    }
}

impl FileSnapshot {
    pub fn from_metadata(path: &Path, metadata: &fs::Metadata) -> Result<Self, PakWriteErr> {
        let modified = metadata.modified().map_err(|source| PakWriteErr::Io {
            operation: "read pack source modified time",
            path: path.to_path_buf(),
            source,
        })?;
        Ok(Self {
            len: metadata.len(),
            modified,
        })
    }

    fn verify(self, path: &Path) -> Result<(), PakWriteErr> {
        let metadata = fs::symlink_metadata(path).map_err(|source| PakWriteErr::Io {
            operation: "reinspect a pack source file",
            path: path.to_path_buf(),
            source,
        })?;
        if !metadata.is_file()
            || HostPath::is_reparse(&metadata)
            || Self::from_metadata(path, &metadata)? != self
        {
            Err(PakWriteErr::SourceChanged {
                path: path.to_path_buf(),
            })
        } else {
            Ok(())
        }
    }
}
