//! enfusion-logistics - Launch project resolution
//! ==================================================
//!
//! Project references resolve either an explicit `.gproj` path or a Workshop
//! identity into one canonical project target for launch preparation.

use super::*;

/// Which project the launch is for.
#[derive(Clone, Debug, Eq, PartialEq)]
pub enum ProjectRef {
    /// An explicit `.gproj` path — fully determined by the file itself,
    /// and immune to a second claimant of the same GUID.
    Gproj(PathBuf),
    /// A bare GUID, resolved against the host snapshot with the
    /// exactly-one-provider proof a GUID-only selection needs.
    Guid(ModId),
}
/// Why a [`ProjectRef`] could not be resolved to one trustworthy `.gproj`.
#[derive(Debug, Error)]
pub enum ProjectErr {
    /// A relative path cannot name a project unambiguously.
    #[error("project path '{}' is not absolute", path.display())]
    NotAbsolute {
        /// Rejected path.
        path: PathBuf,
    },
    /// The path names nothing.
    #[error("project file '{}' does not exist", path.display())]
    NotFound {
        /// Missing path.
        path: PathBuf,
    },
    /// The path names something other than a regular file.
    #[error("project path '{}' is not a regular file", path.display())]
    NotAFile {
        /// Rejected path.
        path: PathBuf,
    },
    /// The project or its directory could not be read.
    #[error("'{}' could not be read: {source}", path.display())]
    Io {
        /// Path the failure occurred at.
        path: PathBuf,
        /// Filesystem failure.
        source: std::io::Error,
    },
    /// The project file exceeded the defensive read boundary.
    #[error(
        "project file '{}' is at least {found} bytes; maximum is {maximum}",
        path.display()
    )]
    TooLarge {
        /// Rejected project file.
        path: PathBuf,
        /// Bytes observed before the bounded read stopped.
        found: u64,
        /// Maximum accepted project size.
        maximum: u64,
    },
    /// The project file was not UTF-8 text.
    #[error("project file '{}' is not valid UTF-8: {source}", path.display())]
    InvalidUtf8 {
        /// Rejected project file.
        path: PathBuf,
        /// UTF-8 decoding failure.
        source: std::string::FromUtf8Error,
    },
    /// The `.gproj` declares no GUID, so nothing can name it on the
    /// engine's add-on search path.
    #[error("'{}' declares no GUID, so nothing can put it on the engine's search path", path.display())]
    NoGuid {
        /// Project file without an identity.
        path: PathBuf,
    },
    /// The project sits so close to a filesystem root that no directory
    /// exists whose children are add-ons.
    #[error("'{}' has no containing add-on root to emit", path.display())]
    NoRoot {
        /// Project file without a containing root.
        path: PathBuf,
    },
    /// An installed add-on directory holds no `.gproj` to launch.
    #[error("add-on {id} is installed at '{}' but contains no .gproj project file", dir.display())]
    NoGprojInside {
        /// Add-on being resolved.
        id: ModId,
        /// Installed directory searched.
        dir: PathBuf,
    },
    /// An installed add-on directory holds several `.gproj` files with
    /// nothing to choose between them.
    #[error(
        "add-on {id} is installed at '{}' with {} .gproj files; nothing distinguishes them",
        dir.display(),
        candidates.len()
    )]
    AmbiguousGproj {
        /// Add-on being resolved.
        id: ModId,
        /// Installed directory searched.
        dir: PathBuf,
        /// Every candidate found.
        candidates: Vec<PathBuf>,
    },
    /// The payload's own declaration disagrees with the identity it was
    /// reached by — the directory does not contain what its metadata
    /// claims.
    #[error(
        "project file '{}' declares GUID {declared:?}, not the {id} it was resolved as",
        gproj.display()
    )]
    IdentityMismatch {
        /// Identity the resolution asked for.
        id: ModId,
        /// GUID the payload declares, if any.
        declared: Option<ModId>,
        /// Project file read.
        gproj: PathBuf,
    },
}

pub struct ResolvedTarget {
    pub planned: PlannedAddon,
    pub gproj: PathBuf,
    pub identity: GprojIdentity,
    pub emit_root: Option<PathBuf>,
}

impl ResolvedTarget {
    pub fn collision(
        &self,
        inventory: &Inventory,
        engine_roots: &[PathBuf],
    ) -> Option<DependencyFinding> {
        let target_guid = self.identity.guid?;
        let others = inventory
            .locate_any(target_guid)
            .filter(|location| location.path() != self.planned.path)
            .filter(|location| engine_roots.iter().any(|root| root == location.root()))
            .map(|location| location.path().to_path_buf())
            .collect::<Vec<_>>();
        if others.is_empty() {
            return None;
        }
        Some(DependencyFinding::TargetCollision {
            guid: target_guid,
            canonical: self.gproj.clone(),
            others,
        })
    }

    pub fn from_path(path: &Path) -> Result<Self, ProjectErr> {
        if !path.is_absolute() {
            return Err(ProjectErr::NotAbsolute {
                path: path.to_path_buf(),
            });
        }
        let gproj = fs::canonicalize(path).map_err(|source| {
            if source.kind() == std::io::ErrorKind::NotFound {
                ProjectErr::NotFound {
                    path: path.to_path_buf(),
                }
            } else {
                ProjectErr::Io {
                    path: path.to_path_buf(),
                    source,
                }
            }
        })?;
        let metadata = fs::metadata(&gproj).map_err(|source| ProjectErr::Io {
            path: gproj.clone(),
            source,
        })?;
        if !metadata.is_file() {
            return Err(ProjectErr::NotAFile { path: gproj });
        }
        let identity = Self::read_identity(&gproj)?;
        let Some(guid) = identity.guid else {
            return Err(ProjectErr::NoGuid { path: gproj });
        };
        let project_dir = gproj
            .parent()
            .ok_or_else(|| ProjectErr::NotAFile {
                path: gproj.clone(),
            })?
            .to_path_buf();
        let containing_root = project_dir
            .parent()
            .ok_or_else(|| ProjectErr::NoRoot {
                path: gproj.clone(),
            })?
            .to_path_buf();
        Ok(Self {
            planned: PlannedAddon {
                id: guid,
                name: identity.id.clone(),
                version: None,
                path: project_dir,
                root: containing_root.clone(),
                provenance: AddonProvenance::ProjectRoot,
            },
            gproj,
            identity,
            emit_root: Some(containing_root),
        })
    }

    pub fn read_project(id: ModId, gproj: PathBuf) -> Result<(PathBuf, GprojIdentity), ProjectErr> {
        let identity = Self::read_identity(&gproj)?;
        if identity.guid != Some(id) {
            return Err(ProjectErr::IdentityMismatch {
                id,
                declared: identity.guid,
                gproj,
            });
        }
        Ok((gproj, identity))
    }

    fn read_identity(gproj: &Path) -> Result<GprojIdentity, ProjectErr> {
        let content = read_gproj_text(gproj).map_err(|error| match error {
            GprojReadErr::Io(source) => ProjectErr::Io {
                path: gproj.to_path_buf(),
                source,
            },
            GprojReadErr::TooLarge { found } => ProjectErr::TooLarge {
                path: gproj.to_path_buf(),
                found,
                maximum: MAX_GPROJ_BYTES,
            },
            GprojReadErr::InvalidUtf8(source) => ProjectErr::InvalidUtf8 {
                path: gproj.to_path_buf(),
                source,
            },
        })?;
        Ok(GprojIdentity::parse(&content))
    }

    pub fn inside(id: ModId, dir: &Path) -> Result<(PathBuf, GprojIdentity), ProjectErr> {
        let candidates = find_gproj_candidates(dir).map_err(|source| ProjectErr::Io {
            path: dir.to_path_buf(),
            source,
        })?;
        let gproj = match candidates {
            GprojCandidates::One(path) => path,
            GprojCandidates::None => {
                return Err(ProjectErr::NoGprojInside {
                    id,
                    dir: dir.to_path_buf(),
                });
            }
            GprojCandidates::Ambiguous(candidates) => {
                return Err(ProjectErr::AmbiguousGproj {
                    id,
                    dir: dir.to_path_buf(),
                    candidates,
                });
            }
        };
        Self::read_project(id, gproj)
    }
}
