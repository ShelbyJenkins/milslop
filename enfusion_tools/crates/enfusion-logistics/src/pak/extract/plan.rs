use std::{
    collections::HashMap,
    path::{Path, PathBuf},
};

use super::*;

pub struct ExtractionPlan<'a> {
    pub entries: Vec<PlannedEntry<'a>>,
    pub total_bytes: u64,
}

pub struct PlannedEntry<'a> {
    pub entry: PakEntry<'a>,
    pub archive_namespace: PakArchiveNamespace,
    pub relative_path: PathBuf,
    pub relative_slash_path: String,
}

struct ExtractionPlanner<'a> {
    archive_scoped: bool,
    namespaces: HashMap<PathBuf, PakArchiveNamespace>,
    namespace_owners: HashMap<String, PathBuf>,
    destinations: HashMap<String, String>,
    entries: Vec<PlannedEntry<'a>>,
}

impl<'a> ExtractionPlan<'a> {
    pub fn create<F>(
        catalog: &'a PakFiles,
        options: PakExtractOptions,
        include: &mut F,
    ) -> Result<Self, PakExtractErr>
    where
        F: FnMut(&PakEntry<'_>) -> bool,
    {
        let mut planner = ExtractionPlanner::new(catalog, options);
        for entry in catalog.files() {
            if include(&entry) {
                planner.push(entry)?;
            }
        }
        planner.finish()
    }
}

impl<'a> ExtractionPlanner<'a> {
    fn new(catalog: &PakFiles, options: PakExtractOptions) -> Self {
        let archive_scoped =
            options.layout == PakExtractLayout::ArchiveScoped || catalog.archive_count() > 1;
        let mut destinations = HashMap::new();
        if options.manifest != PakExtractManifest::None {
            destinations.insert(
                Self::collision_key(PAK_EXTRACTION_MANIFEST),
                PAK_EXTRACTION_MANIFEST.to_owned(),
            );
        }
        Self {
            archive_scoped,
            namespaces: HashMap::new(),
            namespace_owners: HashMap::new(),
            destinations,
            entries: Vec::new(),
        }
    }

    fn push(&mut self, entry: PakEntry<'a>) -> Result<(), PakExtractErr> {
        let archive_path = entry.archive_path().to_path_buf();
        let namespace = self.namespace_for(&entry, &archive_path)?;

        let virtual_path = PakVirtualPath::new(entry.path().to_owned()).map_err(|source| {
            PakExtractErr::UnsafePath {
                archive: archive_path.clone(),
                virtual_path: Some(entry.path().to_owned()),
                source,
            }
        })?;
        let entry_path =
            virtual_path
                .extraction_path()
                .map_err(|source| PakExtractErr::UnsafePath {
                    archive: archive_path,
                    virtual_path: Some(entry.path().to_owned()),
                    source,
                })?;
        let (relative_path, relative_slash_path) = if self.archive_scoped {
            (
                namespace.as_path().join(&entry_path),
                format!(
                    "{}/{}",
                    namespace.as_str(),
                    virtual_path.relative_slash_path()
                ),
            )
        } else {
            (entry_path, virtual_path.relative_slash_path().to_owned())
        };

        let key = Self::collision_key(&relative_slash_path);
        if let Some(other) = self.destinations.insert(key, relative_slash_path.clone()) {
            return Err(PakExtractErr::DestinationCollision {
                destination: relative_slash_path,
                other,
            });
        }
        self.entries.push(PlannedEntry {
            entry,
            archive_namespace: namespace,
            relative_path,
            relative_slash_path,
        });
        Ok(())
    }

    fn namespace_for(
        &mut self,
        entry: &PakEntry<'_>,
        archive_path: &Path,
    ) -> Result<PakArchiveNamespace, PakExtractErr> {
        if let Some(namespace) = self.namespaces.get(archive_path) {
            return Ok(namespace.clone());
        }

        let namespace = Self::archive_namespace(entry)?;
        let namespace_key = Self::collision_key(namespace.as_str());
        if let Some(first_archive) = self.namespace_owners.get(&namespace_key)
            && first_archive != archive_path
        {
            return Err(PakExtractErr::NamespaceCollision {
                namespace: namespace.as_str().to_owned(),
                first_archive: first_archive.clone(),
                second_archive: archive_path.to_path_buf(),
            });
        }
        self.namespace_owners
            .insert(namespace_key, archive_path.to_path_buf());
        self.namespaces
            .insert(archive_path.to_path_buf(), namespace.clone());
        Ok(namespace)
    }

    fn finish(mut self) -> Result<ExtractionPlan<'a>, PakExtractErr> {
        for item in &self.entries {
            let mut parent = String::new();
            for component in item.relative_slash_path.split('/') {
                if parent.is_empty() {
                    parent.push_str(component);
                    continue;
                }
                let parent_key = Self::collision_key(&parent);
                if let Some(other) = self.destinations.get(&parent_key) {
                    return Err(PakExtractErr::DestinationCollision {
                        destination: item.relative_slash_path.clone(),
                        other: other.clone(),
                    });
                }
                parent.push('/');
                parent.push_str(component);
            }
        }
        self.entries.sort_unstable_by(|left, right| {
            left.relative_slash_path
                .as_bytes()
                .cmp(right.relative_slash_path.as_bytes())
        });

        let total_bytes = self.entries.iter().try_fold(0_u64, |total, item| {
            total
                .checked_add(item.entry.len())
                .ok_or_else(|| PakExtractErr::LengthOverflow {
                    archive: item.entry.archive_path().to_path_buf(),
                    virtual_path: item.entry.path().to_owned(),
                })
        })?;

        Ok(ExtractionPlan {
            entries: self.entries,
            total_bytes,
        })
    }

    fn archive_namespace(entry: &PakEntry<'_>) -> Result<PakArchiveNamespace, PakExtractErr> {
        if let Some(namespace) = entry.archive_namespace() {
            return PakArchiveNamespace::from_path(namespace).map_err(|source| {
                PakExtractErr::UnsafePath {
                    archive: entry.archive_path().to_path_buf(),
                    virtual_path: None,
                    source,
                }
            });
        }
        let Some(filename) = entry.archive_path().file_name() else {
            return Err(PakExtractErr::InvalidDestination {
                path: entry.archive_path().to_path_buf(),
                reason: "archive path has no filename for an extraction namespace",
            });
        };
        let Some(filename) = filename.to_str() else {
            return Err(PakExtractErr::InvalidDestination {
                path: entry.archive_path().to_path_buf(),
                reason: "archive filename is not valid UTF-8 for an extraction namespace",
            });
        };
        PakArchiveNamespace::new(filename.to_owned()).map_err(|source| PakExtractErr::UnsafePath {
            archive: entry.archive_path().to_path_buf(),
            virtual_path: None,
            source,
        })
    }

    fn collision_key(path: &str) -> String {
        path.to_lowercase()
    }
}
