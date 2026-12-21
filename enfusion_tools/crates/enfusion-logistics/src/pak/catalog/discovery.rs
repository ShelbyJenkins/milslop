use std::{
    collections::HashSet,
    fs,
    path::{Path, PathBuf},
};

use super::{archive::ArchiveSnapshot, *};

#[cfg(not(windows))]
type PathKey = PathBuf;
#[cfg(windows)]
type PathKey = String;

pub struct PakDiscovery;

#[derive(Clone, Debug, Eq, PartialEq)]
pub struct PakPathRecords {
    pub one: PakPath,
    pub others: Vec<PakPath>,
}

impl PakDiscovery {
    pub fn discover(addons_dir: &Path) -> Result<PakPaths, PakErr> {
        let supplied_metadata =
            fs::symlink_metadata(addons_dir).map_err(|source| PakErr::Scan {
                path: addons_dir.to_path_buf(),
                source,
            })?;
        if !supplied_metadata.is_dir() || HostPath::is_reparse(&supplied_metadata) {
            return Err(PakErr::InvalidPath {
                path: addons_dir.to_path_buf(),
                reason: "add-ons root must be a normal, non-reparse directory",
            });
        }

        let addons_dir = fs::canonicalize(addons_dir).map_err(|source| PakErr::Scan {
            path: addons_dir.to_path_buf(),
            source,
        })?;
        let mut records = Vec::new();
        Self::scan_directory(&addons_dir, &addons_dir, &mut records)?;
        records.sort_by(|left, right| left.path.cmp(&right.path));

        let mut seen = HashSet::new();
        for record in &records {
            let key = PakPath::comparison_key(&record.path);
            if !seen.insert(key) {
                return Err(PakErr::DuplicateArchive {
                    path: record.path.clone(),
                });
            }
        }

        let mut records = records.into_iter();
        let Some(one) = records.next() else {
            return Err(PakErr::NoArchives {
                directory: addons_dir,
            });
        };

        Ok(PakPaths {
            addons_dir,
            records: PakPathRecords {
                one,
                others: records.collect(),
            },
        })
    }

    fn scan_directory(
        addons_dir: &Path,
        directory: &Path,
        records: &mut Vec<PakPath>,
    ) -> Result<(), PakErr> {
        let entries = fs::read_dir(directory).map_err(|source| PakErr::Scan {
            path: directory.to_path_buf(),
            source,
        })?;
        let mut entries =
            entries
                .collect::<Result<Vec<_>, _>>()
                .map_err(|source| PakErr::Scan {
                    path: directory.to_path_buf(),
                    source,
                })?;
        entries.sort_by_key(fs::DirEntry::path);

        for entry in entries {
            let path = entry.path();
            let metadata = fs::symlink_metadata(&path).map_err(|source| PakErr::Scan {
                path: path.clone(),
                source,
            })?;
            if HostPath::is_reparse(&metadata) {
                continue;
            }
            if metadata.is_dir() {
                Self::scan_directory(addons_dir, &path, records)?;
            } else if metadata.is_file() && PakPath::has_pak_extension(&path) {
                records.push(PakPath::from_discovered(addons_dir, path, &metadata)?);
            }
        }

        Ok(())
    }
}

impl PakPath {
    pub fn from_discovered(
        addons_dir: &Path,
        path: PathBuf,
        metadata: &fs::Metadata,
    ) -> Result<Self, PakErr> {
        let path = fs::canonicalize(&path).map_err(|source| PakErr::Inspect { path, source })?;
        let Ok(relative_path) = path.strip_prefix(addons_dir) else {
            return Err(PakErr::ArchiveOutsideAddons {
                path,
                addons_dir: addons_dir.to_path_buf(),
            });
        };
        let relative_path = relative_path.to_path_buf();
        if relative_path.as_os_str().is_empty() {
            return Err(PakErr::InvalidPath {
                path,
                reason: "archive path must be below the add-ons root",
            });
        }

        Ok(Self {
            snapshot: ArchiveSnapshot::from_metadata(&path, metadata)?,
            path,
            relative_path,
        })
    }

    pub fn validate_explicit(
        path: PathBuf,
        seen: &mut HashSet<PathKey>,
    ) -> Result<PathBuf, PakErr> {
        let metadata = fs::symlink_metadata(&path).map_err(|source| PakErr::Inspect {
            path: path.clone(),
            source,
        })?;
        if !metadata.is_file() || HostPath::is_reparse(&metadata) {
            return Err(PakErr::InvalidPath {
                path,
                reason: "archive must be a normal, non-reparse file",
            });
        }
        if !Self::has_pak_extension(&path) {
            return Err(PakErr::InvalidPath {
                path,
                reason: "archive path must have a .pak extension",
            });
        }

        let path = fs::canonicalize(&path).map_err(|source| PakErr::Inspect { path, source })?;
        if !seen.insert(Self::comparison_key(&path)) {
            return Err(PakErr::DuplicateArchive { path });
        }
        Ok(path)
    }

    fn has_pak_extension(path: &Path) -> bool {
        path.extension()
            .and_then(|extension| extension.to_str())
            .is_some_and(|extension| extension.eq_ignore_ascii_case("pak"))
    }

    #[cfg(not(windows))]
    fn comparison_key(path: &Path) -> PathKey {
        path.to_path_buf()
    }

    #[cfg(windows)]
    fn comparison_key(path: &Path) -> PathKey {
        path.to_string_lossy().to_lowercase()
    }
}
