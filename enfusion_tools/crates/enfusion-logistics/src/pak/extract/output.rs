use std::{
    fs, io,
    path::{Component, Path, PathBuf},
    sync::atomic::{AtomicU64, Ordering},
};

use super::*;

static STAGING_COUNTER: AtomicU64 = AtomicU64::new(0);

pub struct ExtractionOutput {
    destination: PathBuf,
    working: PathBuf,
    publication: PakExtractPublication,
}

impl ExtractionOutput {
    pub fn create(
        destination: &Path,
        publication: PakExtractPublication,
    ) -> Result<Self, PakExtractErr> {
        let Some(name) = destination.file_name() else {
            return Err(PakExtractErr::InvalidDestination {
                path: destination.to_path_buf(),
                reason: "must name a new directory",
            });
        };
        let supplied_parent = destination
            .parent()
            .filter(|parent| !parent.as_os_str().is_empty())
            .unwrap_or_else(|| Path::new("."));
        let metadata =
            fs::symlink_metadata(supplied_parent).map_err(|source| PakExtractErr::Io {
                operation: "inspect the extraction parent",
                path: supplied_parent.to_path_buf(),
                source,
            })?;
        if !metadata.is_dir() || HostPath::is_reparse(&metadata) {
            return Err(PakExtractErr::InvalidDestination {
                path: supplied_parent.to_path_buf(),
                reason: "parent must be a normal, non-reparse directory",
            });
        }
        let parent = fs::canonicalize(supplied_parent).map_err(|source| PakExtractErr::Io {
            operation: "canonicalize the extraction parent",
            path: supplied_parent.to_path_buf(),
            source,
        })?;
        let destination = parent.join(name);
        Self::ensure_missing(&destination)?;

        let working = match publication {
            PakExtractPublication::Direct => {
                Self::create_root(&destination)?;
                destination.clone()
            }
            PakExtractPublication::Atomic => loop {
                let sequence = STAGING_COUNTER.fetch_add(1, Ordering::Relaxed);
                let candidate =
                    parent.join(format!(".pak-extraction-{}-{sequence}", std::process::id()));
                match fs::create_dir(&candidate) {
                    Ok(()) => break candidate,
                    Err(source) if source.kind() == io::ErrorKind::AlreadyExists => {}
                    Err(source) => {
                        return Err(PakExtractErr::Io {
                            operation: "create an extraction staging directory",
                            path: candidate,
                            source,
                        });
                    }
                }
            },
        };
        Ok(Self {
            destination,
            working,
            publication,
        })
    }

    pub fn destination(&self) -> &Path {
        &self.destination
    }

    pub fn working(&self) -> &Path {
        &self.working
    }

    pub fn publish(&self) -> Result<(), PakExtractErr> {
        if self.publication == PakExtractPublication::Direct {
            return Ok(());
        }
        fs::rename(&self.working, &self.destination).map_err(|source| PakExtractErr::Publish {
            staging: self.working.clone(),
            destination: self.destination.clone(),
            source,
        })
    }

    pub fn cleanup(&self) -> Result<(), io::Error> {
        let Some(parent) = self.destination.parent() else {
            return Err(io::Error::other("extraction destination has no parent"));
        };
        if self.working.parent() != Some(parent) || self.working == self.destination {
            return Err(io::Error::other(
                "refusing to remove an unexpected extraction staging path",
            ));
        }
        match fs::symlink_metadata(&self.working) {
            Ok(metadata) if metadata.is_dir() && !HostPath::is_reparse(&metadata) => {
                fs::remove_dir_all(&self.working)
            }
            Ok(_) => Err(io::Error::other(
                "refusing to remove a non-directory extraction staging path",
            )),
            Err(source) if source.kind() == io::ErrorKind::NotFound => Ok(()),
            Err(source) => Err(source),
        }
    }

    pub fn ensure_directory_chain(root: &Path, relative: &Path) -> Result<(), PakExtractErr> {
        let mut directory = root.to_path_buf();
        for component in relative.components() {
            let Component::Normal(component) = component else {
                return Err(PakExtractErr::InvalidDestination {
                    path: relative.to_path_buf(),
                    reason: "validated relative path contains non-normal syntax",
                });
            };
            directory.push(component);
            match fs::create_dir(&directory) {
                Ok(()) => {}
                Err(source) if source.kind() == io::ErrorKind::AlreadyExists => {
                    let metadata =
                        fs::symlink_metadata(&directory).map_err(|source| PakExtractErr::Io {
                            operation: "inspect an extraction directory",
                            path: directory.clone(),
                            source,
                        })?;
                    if !metadata.is_dir() || HostPath::is_reparse(&metadata) {
                        return Err(PakExtractErr::InvalidDestination {
                            path: directory,
                            reason: "output component is not a normal, non-reparse directory",
                        });
                    }
                }
                Err(source) => {
                    return Err(PakExtractErr::Io {
                        operation: "create an extraction directory",
                        path: directory,
                        source,
                    });
                }
            }
        }
        Ok(())
    }

    fn create_root(path: &Path) -> Result<(), PakExtractErr> {
        fs::create_dir(path).map_err(|source| {
            if source.kind() == io::ErrorKind::AlreadyExists {
                PakExtractErr::OutputExists {
                    path: path.to_path_buf(),
                }
            } else {
                PakExtractErr::Io {
                    operation: "create the extraction root",
                    path: path.to_path_buf(),
                    source,
                }
            }
        })
    }

    fn ensure_missing(path: &Path) -> Result<(), PakExtractErr> {
        match fs::symlink_metadata(path) {
            Ok(_) => Err(PakExtractErr::OutputExists {
                path: path.to_path_buf(),
            }),
            Err(source) if source.kind() == io::ErrorKind::NotFound => Ok(()),
            Err(source) => Err(PakExtractErr::Io {
                operation: "inspect the extraction destination",
                path: path.to_path_buf(),
                source,
            }),
        }
    }
}
