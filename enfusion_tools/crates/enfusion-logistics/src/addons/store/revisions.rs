//! enfusion-logistics - Workshop revision selection
//! ================================================
//!
//! Each selected Workshop revision has its own engine search root. A running
//! engine can keep reading that revision while another launch selects a different one.

use std::{
    collections::{BTreeSet, VecDeque},
    fmt::Write as _,
};

use sha2::{Digest, Sha256};

use super::{
    prepare::{LaunchChooser, RootClass, TargetSpec},
    *,
};
use crate::{
    AcquisitionState, AddonRequest, AddonVersion, Downloader, GprojIdentity,
    addons::inventory::DependencyDiagnostics,
};

impl AddonStore {
    fn revisions_dir(&self) -> Result<PathBuf, StoreErr> {
        let mut sibling = self.canonical_root()?.into_os_string();
        sibling.push(".revisions");
        Ok(PathBuf::from(sibling))
    }

    pub(super) fn cached_revision_roots(&self) -> Vec<PathBuf> {
        let mut roots = Vec::new();
        let Ok(directory) = self.revisions_dir() else {
            return roots;
        };
        if !fs::symlink_metadata(&directory).is_ok_and(|m| m.is_dir()) {
            return roots;
        }
        let Ok(ids) = fs::read_dir(directory) else {
            return roots;
        };
        for id in ids
            .flatten()
            .filter(|entry| entry.file_type().is_ok_and(|t| t.is_dir()))
        {
            if id
                .file_name()
                .to_str()
                .is_none_or(|name| name.parse::<ModId>().is_err())
            {
                continue;
            }
            let Ok(revisions) = fs::read_dir(id.path()) else {
                continue;
            };
            for revision in revisions.flatten() {
                if revision.file_type().is_ok_and(|t| t.is_dir())
                    && revision.file_name().to_str().is_some_and(|name| {
                        name.len() == 64 && name.bytes().all(|b| b.is_ascii_hexdigit())
                    })
                    && let Ok(root) = revision.path().canonicalize()
                {
                    roots.push(root);
                }
            }
        }
        roots
    }

    fn revision_root(&self, id: ModId, version: &AddonVersion) -> Result<PathBuf, StoreErr> {
        // Workshop labels are opaque, case-sensitive text and may contain path separators.
        let mut key = String::with_capacity(64);
        for byte in Sha256::digest(version.as_str().as_bytes()) {
            let _ = write!(key, "{byte:02x}");
        }
        Ok(self.revisions_dir()?.join(id.to_string()).join(key))
    }

    fn cache_revision(&self, addon: &InstalledAddon) -> Result<(PathBuf, RootClass), PrepareErr> {
        let root = self.revision_root(addon.id(), addon.version())?;
        let mut cache = Self::new(root, self.installation.clone())?;
        let disposition =
            Vendor::ensure_revision(&mut cache, addon.id(), addon.path(), addon.version())?;
        Ok((cache.canonical_root()?, RootClass::Store(disposition)))
    }

    fn acquire_revision(&self, request: &AddonRequest) -> Result<Vec<PathBuf>, PrepareErr> {
        let fail = |message: String| {
            PrepareErr::Revision(format!(
                "could not acquire {} revision {}: {message}",
                request.id(),
                request.version().map_or("latest", AddonVersion::as_str)
            ))
        };
        let downloader = Downloader::new(
            self.installation.server()?.path(),
            std::env::temp_dir().join("duct-ops-workshop-acquire"),
        )
        .map_err(|err| fail(err.to_string()))?;
        let from_report = |report: crate::AcquisitionReport| {
            if report.state == AcquisitionState::Complete {
                Ok(report)
            } else {
                Err(fail(format!(
                    "{:?}, pending {:?}, {}",
                    report.state,
                    report.pending,
                    report
                        .message
                        .as_deref()
                        .unwrap_or("see the acquisition logs")
                )))
            }
        };
        if request.version().is_none() {
            let workshop = self
                .client_workshop
                .as_ref()
                .ok_or_else(|| fail("no game client Workshop installation".into()))?;
            let report = downloader
                .acquire(workshop.download_directory(), request.clone(), [])
                .map_err(|err| fail(err.to_string()))?;
            return Ok(vec![from_report(report)?.addons_dir]);
        }
        let scratch = Vendor::create_staging_dir(request.id(), &self.root.join(STAGING_DIR))?;
        let result = (|| {
            let report = downloader
                .acquire(&scratch, request.clone(), [])
                .map_err(|err| fail(err.to_string()))?;
            from_report(report)?
                .installed
                .iter()
                .map(|addon| self.cache_revision(addon).map(|(root, _)| root))
                .collect()
        })();
        let _ = fs::remove_dir_all(scratch);
        result
    }

    fn lock_revisions(&self, selection: &Acquire) -> Result<fs::File, StoreErr> {
        let lock_path = self.root.join(STAGING_DIR).join("workshop.lock");
        fs::File::options()
            .create(true)
            .truncate(false)
            .read(true)
            .write(true)
            .open(&lock_path)
            .and_then(|file| {
                if *selection == Acquire::Update {
                    file.lock()?;
                } else {
                    file.lock_shared()?;
                }
                Ok(file)
            })
            .map_err(|source| StoreErr::InspectStore {
                path: lock_path,
                source,
            })
    }

    pub(super) fn revision_roots(
        &self,
        spec: &TargetSpec,
        classes: &mut BTreeMap<PathBuf, RootClass>,
        scan_roots: Vec<PathBuf>,
        selection: Acquire,
        implicit_roots: &[PathBuf],
    ) -> Result<(Inventory, Vec<PathBuf>), PrepareErr> {
        let _lock = self.lock_revisions(&selection)?;
        let mut sources = RevisionSources::new(self, classes, selection, scan_roots);
        let mut mounts: BTreeMap<_, _> = classes
            .iter()
            .filter(|(_, class)| matches!(class, RootClass::Project | RootClass::Implicit))
            .map(|(path, class)| (path.clone(), *class))
            .collect();
        let mut seen = BTreeSet::new();
        let mut findings = Vec::new();
        let mut pending = match spec {
            TargetSpec::Resolved(target) => {
                if matches!(&sources.selection, Acquire::Exact(pins) if pins.contains_key(&target.planned.id))
                {
                    return Err(PrepareErr::Revision(format!(
                        "{} is the explicit project file and cannot be replaced by a Workshop revision",
                        target.planned.id
                    )));
                }
                seen.insert(target.planned.id);
                findings.extend(DependencyFinding::malformed(
                    &target.identity.malformed_dependencies,
                ));
                VecDeque::from(target.identity.dependencies.clone())
            }
            TargetSpec::Guid(id) => VecDeque::from([*id]),
        };
        let mut publications = Vec::new();
        while let Some(id) = pending.pop_front() {
            if !seen.insert(id) {
                continue;
            }
            let Some(loc) = sources.choose(id, &mut findings)? else {
                continue;
            };
            if matches!(spec, TargetSpec::Guid(target) if *target == id) {
                let identity: GprojIdentity = match loc {
                    AddonLocation::Installed(addon) => ResolvedTarget::inside(id, addon.path())?.1,
                    AddonLocation::Gproj(loc) => {
                        ResolvedTarget::read_project(id, loc.gproj_path().to_owned())?.1
                    }
                };
                findings.extend(DependencyFinding::malformed(
                    &identity.malformed_dependencies,
                ));
                pending.extend(identity.dependencies);
            } else {
                findings.extend(DependencyFinding::malformed(loc.malformed_dependencies()));
                pending.extend(loc.dependency_ids());
            }
            let class = RootClass::of(classes, loc.root());
            match loc {
                AddonLocation::Installed(addon)
                    if !matches!(class, RootClass::Project | RootClass::Implicit) =>
                {
                    publications.push(addon.clone());
                }
                AddonLocation::Installed(_) | AddonLocation::Gproj(_) => {
                    mounts.insert(loc.root().to_owned(), class);
                }
            }
        }
        if !findings.is_empty() {
            return Err(PrepareErr::Unresolved {
                findings,
                roots_searched: sources.inventory.roots().to_vec(),
            });
        }
        if let Acquire::Exact(pins) = &sources.selection
            && let Some(id) = pins.keys().find(|id| !seen.contains(id))
        {
            return Err(PrepareErr::Revision(format!(
                "pinned add-on {id} is outside the project's dependency graph"
            )));
        }
        if sources.selection == Acquire::Update {
            // Acquisition can create the default game's implicit profile/addons root.
            for root in implicit_roots
                .iter()
                .filter_map(|path| path.canonicalize().ok())
            {
                mounts.entry(root).or_insert(RootClass::Implicit);
            }
        }
        let mut revision_roots = Vec::with_capacity(publications.len());
        for addon in publications {
            if mounts.get(addon.root()) == Some(&RootClass::Implicit) {
                continue;
            }
            let (root, class) = self.cache_revision(&addon)?;
            revision_roots.push(root.clone());
            mounts.insert(root, class);
        }
        let inventory = Self::scan_mounts(spec, &mounts, seen)?;
        *classes = mounts;
        Ok((inventory, revision_roots))
    }

    // Only the selected roots reach the second graph walk and the engine.
    fn scan_mounts(
        spec: &TargetSpec,
        mounts: &BTreeMap<PathBuf, RootClass>,
        seen: BTreeSet<ModId>,
    ) -> Result<Inventory, PrepareErr> {
        let mut paths = mounts.keys();
        let first = paths
            .next()
            .ok_or_else(|| PrepareErr::Revision("the project has no engine-visible root".into()))?;
        let inventory = Inventory::scan_with(first, paths);
        let mut findings = Vec::new();
        for guid in seen {
            if matches!(spec, TargetSpec::Resolved(target) if target.planned.id == guid) {
                continue; // The target has its own collision diagnostic.
            }
            let locations: Vec<_> = inventory
                .locate_any(guid)
                .map(|loc| loc.path().to_owned())
                .collect();
            if locations.len() > 1 {
                findings.push(DependencyFinding::Ambiguous { guid, locations });
            }
        }
        if !findings.is_empty() {
            return Err(PrepareErr::Unresolved {
                findings,
                roots_searched: inventory.roots().to_vec(),
            });
        }
        Ok(inventory)
    }
}

struct RevisionSources<'a> {
    store: &'a AddonStore,
    classes: &'a BTreeMap<PathBuf, RootClass>,
    selection: Acquire,
    roots: BTreeSet<PathBuf>,
    workshop: Option<PathBuf>,
    inventory: Inventory,
}

impl<'a> RevisionSources<'a> {
    fn new(
        store: &'a AddonStore,
        classes: &'a BTreeMap<PathBuf, RootClass>,
        selection: Acquire,
        roots: Vec<PathBuf>,
    ) -> Self {
        let mut roots: BTreeSet<_> = roots.into_iter().collect();
        if matches!(selection, Acquire::Exact(_)) {
            roots.extend(store.cached_revision_roots());
        }
        let inventory = Inventory::scan_with(&store.root, &roots);
        let workshop = store
            .client_workshop
            .as_ref()
            .and_then(|client| client.addons_root().canonicalize().ok());
        Self {
            store,
            classes,
            selection,
            roots,
            workshop,
            inventory,
        }
    }

    fn choose(
        &mut self,
        id: ModId,
        findings: &mut Vec<DependencyFinding>,
    ) -> Result<Option<AddonLocation<'_>>, PrepareErr> {
        let pin = match &self.selection {
            Acquire::Exact(pins) => pins.get(&id),
            Acquire::Refuse | Acquire::Update => None,
        };
        let selected = if self.fixed(id, pin).is_empty() {
            let request = match self.selection {
                Acquire::Update => Some(AddonRequest::latest(id)),
                Acquire::Exact(_)
                    if matches!(
                        self.installed_revision(id, pin),
                        Err(DependencyFinding::Missing { .. })
                    ) =>
                {
                    pin.map(|version| AddonRequest::pinned(id, version.clone()))
                }
                Acquire::Refuse | Acquire::Exact(_) => None,
            };
            if let Some(request) = request {
                let acquired = self.store.acquire_revision(&request)?;
                if self.selection == Acquire::Update {
                    self.workshop = acquired.first().cloned();
                }
                self.roots.extend(acquired);
                self.inventory = Inventory::scan_with(&self.store.root, &self.roots);
            }
            self.installed_revision(id, pin)
                .map(AddonLocation::Installed)
        } else {
            LaunchChooser {
                classes: self.classes,
            }
            .choose_ranked(id, &self.fixed(id, pin))
        };
        match selected {
            Ok(loc) => {
                if let Some(version) = pin
                    && !matches!(loc, AddonLocation::Installed(addon) if addon.version() == version && !addon.is_corrupted())
                {
                    return Err(PrepareErr::Revision(format!(
                        "{} supplies {id} and cannot satisfy the requested revision {version}",
                        loc.path().display()
                    )));
                }
                Ok(Some(loc))
            }
            Err(finding) => {
                findings.push(finding);
                Ok(None)
            }
        }
    }

    /// Locations that an acquired revision cannot replace.
    fn fixed(&self, id: ModId, pin: Option<&AddonVersion>) -> Vec<AddonLocation<'_>> {
        self.inventory
            .locate_any(id)
            .filter(|loc| {
                let updating_client = self.selection == Acquire::Update
                    && self.workshop.as_deref() == Some(loc.root());
                (pin.is_none() && matches!(loc, AddonLocation::Gproj(_)))
                    || (!updating_client
                        && matches!(
                            RootClass::of(self.classes, loc.root()),
                            RootClass::Project | RootClass::Implicit
                        ))
            })
            .collect()
    }

    fn installed_revision(
        &self,
        id: ModId,
        pin: Option<&AddonVersion>,
    ) -> Result<&InstalledAddon, DependencyFinding> {
        let mut choices = BTreeMap::<u8, Vec<_>>::new();
        for addon in self
            .inventory
            .locations(id)
            .filter(|addon| !addon.is_corrupted() && pin.is_none_or(|v| addon.version() == v))
        {
            let rank = if self.workshop.as_deref() == Some(addon.root()) {
                0
            } else {
                match self.classes.get(addon.root()) {
                    Some(RootClass::Source) => 1,
                    Some(RootClass::Store(_)) => 2,
                    _ => 3,
                }
            };
            choices.entry(rank).or_default().push(addon);
        }
        match choices
            .first_key_value()
            .map(|(_, choices)| choices.as_slice())
        {
            Some([only]) => Ok(*only),
            Some(many) => Err(DependencyFinding::Ambiguous {
                guid: id,
                locations: many.iter().map(|addon| addon.path().to_owned()).collect(),
            }),
            None => Err(DependencyFinding::Missing { guid: id }),
        }
    }
}
