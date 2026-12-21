//! enfusion-logistics - Store vendoring
//! ========================================
//!
//! Copies one verified add-on into operation-owned staging and publishes it
//! atomically into the canonical store location.

use super::*;

/// How the store came to hold an add-on this operation needed.
#[derive(Clone, Copy, Debug, Eq, PartialEq, serde::Serialize)]
#[serde(rename_all = "snake_case")]
pub enum StoreDisposition {
    /// Already in the store; nothing was written.
    Present,
    /// Vendored this call with independently owned file bytes.
    Copied,
}

/// Failure to construct or mutate the add-on store.
#[derive(Debug, Error)]
pub enum StoreErr {
    /// The platform application-state directory is unavailable.
    #[error("platform application-state variable {key} is unavailable")]
    StateDirUnavailable {
        /// Environment variable consulted.
        key: &'static str,
    },
    /// The platform application-state directory is not absolute.
    #[error("platform application-state variable {key} is not an absolute path: '{}'", path.display())]
    StateDirNotAbsolute {
        /// Environment variable consulted.
        key: &'static str,
        /// Rejected value.
        path: PathBuf,
    },
    /// The store root could not be created.
    #[error("could not create store root '{}': {source}", path.display())]
    CreateRoot {
        /// Store root being created.
        path: PathBuf,
        /// Filesystem failure.
        source: std::io::Error,
    },
    /// The shared staging parent could not be created or validated.
    #[error("could not prepare staging directory '{}': {source}", path.display())]
    PrepareStaging {
        /// Shared staging parent.
        path: PathBuf,
        /// Filesystem failure or shape mismatch.
        source: std::io::Error,
    },
    /// Steam discovery failed while resolving the installation snapshot.
    #[error(transparent)]
    Install(InstallErr),
    /// Client Workshop discovery failed while resolving store sources.
    #[error(transparent)]
    Client(#[from] ClientPathErr),
    /// The store directory could not be inspected.
    #[error("could not inspect store path '{}': {source}", path.display())]
    InspectStore {
        /// Store path being inspected.
        path: PathBuf,
        /// Filesystem failure.
        source: std::io::Error,
    },
    /// A store-root child did not use the canonical GUID-only layout.
    #[error("invalid store entry '{}': {message}", path.display())]
    InvalidEntry {
        /// Rejected store child.
        path: PathBuf,
        /// Layout violation.
        message: String,
    },
    /// A file could not be copied into the store.
    #[error("could not vendor add-on {id} at '{}': {source}", path.display())]
    Vendor {
        /// Add-on being vendored.
        id: ModId,
        /// Path the failure occurred at.
        path: PathBuf,
        /// Filesystem failure.
        source: std::io::Error,
    },
    /// A source tree contained an indirect entry a vendored copy must not
    /// carry.
    #[error(
        "refusing to vendor add-on {id}: '{}' is a symbolic link, and a vendored copy must \
         contain only direct files",
        path.display()
    )]
    SymlinkInSource {
        /// Add-on being vendored.
        id: ModId,
        /// Offending entry.
        path: PathBuf,
    },
    /// The staged copy did not scan back as a complete installation of
    /// the requested add-on.
    #[error(
        "refusing to vendor add-on {id}: '{}' did not read back as a complete installation of it",
        source_dir.display()
    )]
    SourceNotTheAddon {
        /// Add-on requested.
        id: ModId,
        /// Source directory that failed verification.
        source_dir: PathBuf,
    },
    /// A store entry exists on disk but does not scan as a complete copy
    /// of its add-on.
    #[error(
        "store entry '{}' for add-on {id} is damaged: it exists but does not scan as a complete \
         installation; repair or remove it, then refresh the store",
        path.display()
    )]
    EntryDamaged {
        /// Add-on the entry claims.
        id: ModId,
        /// Damaged entry.
        path: PathBuf,
    },
}

pub struct Vendor;

impl Vendor {
    pub fn ensure_revision(
        store: &mut AddonStore,
        id: ModId,
        source_dir: &Path,
        version: &crate::AddonVersion,
    ) -> Result<StoreDisposition, StoreErr> {
        let matches = |addon: &InstalledAddon| addon.version() == version && !addon.is_corrupted();
        if let Some(entry) = store.index.get(id) {
            return if matches(entry) {
                Ok(StoreDisposition::Present)
            } else {
                Err(StoreErr::EntryDamaged {
                    id,
                    path: entry.path().to_owned(),
                })
            };
        }

        let staging_parent = store.root.join(STAGING_DIR);
        let staging = Self::create_staging_dir(id, &staging_parent)?;
        let vendored = Self::copy_tree(id, source_dir, &staging);
        let disposition = match vendored {
            Ok(disposition) => disposition,
            Err(error) => {
                let _ = fs::remove_dir_all(&staging);
                return Err(error);
            }
        };

        let staged_scan = Inventory::scan(&staging_parent);
        let staged_ok = staged_scan.addons().iter().any(|addon| {
            addon.id() == id && matches(addon) && addon.path().file_name() == staging.file_name()
        });
        if !staged_ok {
            let _ = fs::remove_dir_all(&staging);
            return Err(StoreErr::SourceNotTheAddon {
                id,
                source_dir: source_dir.to_path_buf(),
            });
        }

        let target = store.root.join(id.to_string());
        match fs::rename(&staging, &target) {
            Ok(()) => {}
            Err(_) if target.is_dir() => {
                let _ = fs::remove_dir_all(&staging);
                store.index = StoreIndex::read(&store.root)?;
                return if store.index.get(id).is_some_and(matches) {
                    Ok(StoreDisposition::Present)
                } else {
                    Err(StoreErr::EntryDamaged { id, path: target })
                };
            }
            Err(source) => {
                let _ = fs::remove_dir_all(&staging);
                return Err(StoreErr::Vendor {
                    id,
                    path: target,
                    source,
                });
            }
        }

        store.index = StoreIndex::read(&store.root)?;
        if !store.index.get(id).is_some_and(matches) {
            return Err(StoreErr::EntryDamaged { id, path: target });
        }
        Ok(disposition)
    }

    pub fn ensure_staging_parent(root: &Path) -> Result<PathBuf, StoreErr> {
        let path = root.join(STAGING_DIR);
        Self::ensure_staging_path(&path)?;
        Ok(path)
    }

    fn ensure_staging_path(path: &Path) -> Result<(), StoreErr> {
        match fs::create_dir(path) {
            Ok(()) => Ok(()),
            Err(source) if source.kind() == ErrorKind::AlreadyExists => {
                let metadata =
                    fs::symlink_metadata(path).map_err(|source| StoreErr::PrepareStaging {
                        path: path.to_path_buf(),
                        source,
                    })?;
                if metadata.file_type().is_symlink() || !metadata.is_dir() {
                    return Err(StoreErr::PrepareStaging {
                        path: path.to_path_buf(),
                        source: io::Error::new(
                            ErrorKind::AlreadyExists,
                            "staging path exists but is not a direct directory",
                        ),
                    });
                }
                Ok(())
            }
            Err(source) => Err(StoreErr::PrepareStaging {
                path: path.to_path_buf(),
                source,
            }),
        }
    }

    pub fn create_staging_dir(id: ModId, staging_parent: &Path) -> Result<PathBuf, StoreErr> {
        Self::ensure_staging_path(staging_parent)?;
        for _ in 0..STAGING_ATTEMPTS {
            let serial = STAGING_SEQUENCE.fetch_add(1, Ordering::Relaxed);
            let staging = staging_parent.join(format!("{id}-{}-{serial}", std::process::id()));
            match fs::create_dir(&staging) {
                Ok(()) => return Ok(staging),
                Err(source) if source.kind() == ErrorKind::AlreadyExists => {}
                Err(source) => {
                    return Err(StoreErr::Vendor {
                        id,
                        path: staging,
                        source,
                    });
                }
            }
        }
        Err(StoreErr::Vendor {
            id,
            path: staging_parent.to_path_buf(),
            source: io::Error::new(
                ErrorKind::AlreadyExists,
                format!(
                    "could not allocate a unique staging child after {STAGING_ATTEMPTS} attempts"
                ),
            ),
        })
    }

    fn copy_tree(id: ModId, source: &Path, staging: &Path) -> Result<StoreDisposition, StoreErr> {
        let mut queue = vec![(source.to_path_buf(), staging.to_path_buf())];
        while let Some((from_dir, to_dir)) = queue.pop() {
            let entries = fs::read_dir(&from_dir).map_err(|source| StoreErr::Vendor {
                id,
                path: from_dir.clone(),
                source,
            })?;
            for entry in entries {
                let entry = entry.map_err(|source| StoreErr::Vendor {
                    id,
                    path: from_dir.clone(),
                    source,
                })?;
                let from = entry.path();
                let to = to_dir.join(entry.file_name());
                let metadata = fs::symlink_metadata(&from).map_err(|source| StoreErr::Vendor {
                    id,
                    path: from.clone(),
                    source,
                })?;
                if metadata.file_type().is_symlink() {
                    return Err(StoreErr::SymlinkInSource { id, path: from });
                }
                if metadata.is_dir() {
                    fs::create_dir(&to).map_err(|source| StoreErr::Vendor {
                        id,
                        path: to.clone(),
                        source,
                    })?;
                    queue.push((from, to));
                } else {
                    fs::copy(&from, &to).map_err(|source| StoreErr::Vendor {
                        id,
                        path: to,
                        source,
                    })?;
                }
            }
        }
        Ok(StoreDisposition::Copied)
    }
}
