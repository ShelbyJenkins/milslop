use std::{
    collections::BTreeMap,
    fs, io,
    path::{Path, PathBuf},
};

use super::{
    content::{FileContent, FileSnapshot},
    tree::{WriteKind, WriteNode},
    *,
};

pub struct PackFilesystem;

impl PackFilesystem {
    pub fn validate_source(source: &Path) -> Result<PathBuf, PakWriteErr> {
        let metadata = fs::symlink_metadata(source).map_err(|source_error| PakWriteErr::Io {
            operation: "inspect the pack source",
            path: source.to_path_buf(),
            source: source_error,
        })?;
        if !metadata.is_dir() || HostPath::is_reparse(&metadata) {
            return Err(PakWriteErr::InvalidSource {
                path: source.to_path_buf(),
                reason: "must be a normal, non-reparse directory".to_owned(),
            });
        }
        fs::canonicalize(source).map_err(|source_error| PakWriteErr::Io {
            operation: "canonicalize the pack source",
            path: source.to_path_buf(),
            source: source_error,
        })
    }

    pub fn validate_output(destination: &Path) -> Result<PathBuf, PakWriteErr> {
        if destination
            .extension()
            .and_then(|extension| extension.to_str())
            .is_none_or(|extension| !extension.eq_ignore_ascii_case("pak"))
        {
            return Err(PakWriteErr::InvalidOutput {
                path: destination.to_path_buf(),
                reason: "archive output must end in .pak",
            });
        }
        let Some(name) = destination.file_name() else {
            return Err(PakWriteErr::InvalidOutput {
                path: destination.to_path_buf(),
                reason: "archive output must include a filename",
            });
        };
        let supplied_parent = destination
            .parent()
            .filter(|parent| !parent.as_os_str().is_empty())
            .unwrap_or_else(|| Path::new("."));
        let metadata = fs::symlink_metadata(supplied_parent).map_err(|source| PakWriteErr::Io {
            operation: "inspect the archive output directory",
            path: supplied_parent.to_path_buf(),
            source,
        })?;
        if !metadata.is_dir() || HostPath::is_reparse(&metadata) {
            return Err(PakWriteErr::InvalidOutput {
                path: supplied_parent.to_path_buf(),
                reason: "archive output parent must be a normal, non-reparse directory",
            });
        }
        let parent = fs::canonicalize(supplied_parent).map_err(|source| PakWriteErr::Io {
            operation: "canonicalize the archive output directory",
            path: supplied_parent.to_path_buf(),
            source,
        })?;
        let destination = parent.join(name);
        match fs::symlink_metadata(&destination) {
            Ok(_) => Err(PakWriteErr::OutputExists { path: destination }),
            Err(source) if source.kind() == io::ErrorKind::NotFound => Ok(destination),
            Err(source) => Err(PakWriteErr::Io {
                operation: "inspect the archive output",
                path: destination,
                source,
            }),
        }
    }

    pub fn scan_root(source: &Path) -> Result<WriteNode<FileContent>, PakWriteErr> {
        Ok(WriteNode {
            name: String::new(),
            kind: WriteKind::Directory(Self::scan_directory(source)?),
        })
    }

    fn scan_directory(
        directory: &Path,
    ) -> Result<BTreeMap<String, WriteNode<FileContent>>, PakWriteErr> {
        let entries = fs::read_dir(directory)
            .map_err(|source| PakWriteErr::Io {
                operation: "read a pack source directory",
                path: directory.to_path_buf(),
                source,
            })?
            .collect::<Result<Vec<_>, _>>()
            .map_err(|source| PakWriteErr::Io {
                operation: "read a pack source entry",
                path: directory.to_path_buf(),
                source,
            })?;
        let mut candidates = Vec::with_capacity(entries.len());
        for entry in entries {
            let path = entry.path();
            let name = entry
                .file_name()
                .into_string()
                .map_err(|_| PakWriteErr::InvalidSource {
                    path: path.clone(),
                    reason: "PAK entry names must be valid UTF-8".to_owned(),
                })?;
            Self::validate_component(&path, &name)?;
            candidates.push((name, path));
        }
        candidates.sort_unstable_by(|left, right| left.0.as_bytes().cmp(right.0.as_bytes()));

        let mut children = BTreeMap::new();
        for (name, path) in candidates {
            let metadata = fs::symlink_metadata(&path).map_err(|source| PakWriteErr::Io {
                operation: "inspect a pack source entry",
                path: path.clone(),
                source,
            })?;
            if HostPath::is_reparse(&metadata) {
                return Err(PakWriteErr::InvalidSource {
                    path,
                    reason: "symlinks and reparse points are not packed".to_owned(),
                });
            }
            let kind = if metadata.is_dir() {
                WriteKind::Directory(Self::scan_directory(&path)?)
            } else if metadata.is_file() {
                let snapshot = FileSnapshot::from_metadata(&path, &metadata)?;
                let len = u32::try_from(snapshot.len).map_err(|_| PakWriteErr::InvalidSource {
                    path: path.clone(),
                    reason: "a single PAK entry cannot exceed 4 GiB minus one byte".to_owned(),
                })?;
                WriteKind::File {
                    content: FileContent { path, snapshot },
                    len,
                    archive_offset: None,
                }
            } else {
                return Err(PakWriteErr::InvalidSource {
                    path,
                    reason: "only normal files and directories can be packed".to_owned(),
                });
            };
            children.insert(name.clone(), WriteNode { name, kind });
        }
        Ok(children)
    }

    fn validate_component(path: &Path, component: &str) -> Result<(), PakWriteErr> {
        if component.is_empty()
            || matches!(component, "." | "..")
            || component.contains(['/', '\\', '\0'])
        {
            return Err(PakWriteErr::InvalidSource {
                path: path.to_path_buf(),
                reason:
                    "a PAK name cannot be empty, '.', '..', contain NUL, or contain a separator"
                        .to_owned(),
            });
        }
        if component.len() > usize::from(u8::MAX) {
            return Err(PakWriteErr::InvalidSource {
                path: path.to_path_buf(),
                reason: format!(
                    "the UTF-8 name is {} bytes; the PAK component limit is {}",
                    component.len(),
                    u8::MAX
                ),
            });
        }
        Ok(())
    }
}
