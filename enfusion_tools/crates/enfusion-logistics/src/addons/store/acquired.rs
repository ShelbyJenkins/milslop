//! enfusion-logistics - Launch preparation over an acquired folder
//! ==================================================================
//!
//! Prepares a dedicated-server launch from two explicit things: a server
//! executable and the folder `acquire` downloaded into. Nothing is
//! discovered — no Steam library, no client Workshop directory, no store —
//! and nothing is vendored. The folder's `addons` child is the launch's
//! only add-on root, ranked and emitted where the store would be, and
//! every add-on in it is pinned to its installed revision exactly as a
//! store entry is. This is the shape a hosting image bakes in.

use super::*;

use super::prepare::{EmittedRoots, LaunchChooser, RootClass, TargetSpec};

/// A dedicated-server installation and an `acquire` download folder,
/// validated as the pair a launch takes everything from.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct AcquiredContent {
    executable: PathBuf,
    install_dir: PathBuf,
    addons_dir: PathBuf,
}

impl AcquiredContent {
    /// Validate a server executable and the directory that was passed to
    /// `reforger-quartermaster acquire --target`.
    ///
    /// The executable must be a regular file, not a link: the engine finds
    /// the base game in `./addons` beside the real binary, so the binary's
    /// own folder becomes the working directory. The folder must hold the
    /// `addons` directory acquisition installs into.
    pub fn new(server: &Path, acquired: &Path) -> Result<Self, PrepareErr> {
        let server_unusable = |reason, source| PrepareErr::ServerUnusable {
            path: server.to_path_buf(),
            reason,
            source,
        };
        let metadata = fs::symlink_metadata(server)
            .map_err(|source| server_unusable("cannot be inspected", Some(source)))?;
        if metadata.file_type().is_symlink() || !metadata.is_file() {
            return Err(server_unusable("is not a regular file", None));
        }
        let executable = fs::canonicalize(server)
            .map_err(|source| server_unusable("cannot be resolved", Some(source)))?;
        let Some(install_dir) = executable.parent().map(Path::to_path_buf) else {
            return Err(server_unusable("has no containing folder", None));
        };

        let acquired_unusable = |reason, source| PrepareErr::AcquiredUnusable {
            path: acquired.to_path_buf(),
            reason,
            source,
        };
        let addons = acquired.join("addons");
        let metadata = fs::metadata(&addons).map_err(|source| {
            acquired_unusable("it has no readable `addons` directory", Some(source))
        })?;
        if !metadata.is_dir() {
            return Err(acquired_unusable(
                "its `addons` entry is not a directory",
                None,
            ));
        }
        let addons_dir = fs::canonicalize(&addons).map_err(|source| {
            acquired_unusable("its `addons` directory cannot be resolved", Some(source))
        })?;
        Ok(Self {
            executable,
            install_dir,
            addons_dir,
        })
    }

    /// The validated server executable.
    #[must_use]
    pub fn executable(&self) -> &Path {
        &self.executable
    }

    /// The canonical `addons` directory the launch emits.
    #[must_use]
    pub fn addons_dir(&self) -> &Path {
        &self.addons_dir
    }

    /// Prepare a dedicated-server launch of `project` in the explicit
    /// `profile_dir`.
    ///
    /// The add-on space is the acquired folder, the base game in the
    /// installation's own `addons`, and the profile's `addons` when it
    /// exists. Resolution proves the whole dependency graph there and
    /// refuses, naming everything wrong at once, when anything is missing
    /// or ambiguous: nothing will be downloaded at launch.
    pub fn prepare(
        &self,
        project: ProjectRef,
        profile_dir: PathBuf,
    ) -> Result<LaunchPlan, PrepareErr> {
        if profile_dir.is_relative() {
            return Err(PrepareErr::ProfileNotAbsolute { path: profile_dir });
        }
        let spec = match project {
            ProjectRef::Gproj(path) => {
                TargetSpec::Resolved(Box::new(ResolvedTarget::from_path(&path)?))
            }
            ProjectRef::Guid(id) => TargetSpec::Guid(id),
        };

        let implicit_roots: Vec<PathBuf> =
            [self.install_dir.join("addons"), profile_dir.join("addons")]
                .into_iter()
                .filter(|root| root.is_dir())
                .filter_map(|root| fs::canonicalize(root).ok())
                .collect();
        let mut classes: BTreeMap<PathBuf, RootClass> = BTreeMap::new();
        if let TargetSpec::Resolved(target) = &spec
            && let Some(root) = &target.emit_root
            && let Ok(root) = fs::canonicalize(root)
        {
            classes.insert(root, RootClass::Project);
        }
        classes
            .entry(self.addons_dir.clone())
            .or_insert(RootClass::Store(StoreDisposition::Present));
        for root in &implicit_roots {
            classes.entry(root.clone()).or_insert(RootClass::Implicit);
        }
        let inventory = Inventory::scan_with(
            self.addons_dir.clone(),
            classes
                .keys()
                .filter(|root| **root != self.addons_dir)
                .cloned(),
        );

        let target = match spec {
            TargetSpec::Resolved(target) => *target,
            TargetSpec::Guid(id) => Self::resolve_guid_target(id, &inventory, &classes)?,
        };
        let resolution = resolve_with_chooser(
            &target.gproj,
            &target.identity,
            &inventory,
            &mut LaunchChooser { classes: &classes },
            false,
        );
        if !resolution.findings.is_empty() {
            return Err(PrepareErr::Unresolved {
                findings: resolution.findings,
                roots_searched: inventory.roots().to_vec(),
            });
        }
        let resolved: Vec<PlannedAddon> = resolution
            .resolved
            .iter()
            .map(|dependency| {
                let class = RootClass::of(&classes, dependency.location.root());
                LaunchChooser::planned(dependency.location, Self::provenance(class))
            })
            .collect();

        let emitted = EmittedRoots::assemble(
            target.emit_root.as_ref(),
            [self.addons_dir.clone()],
            Vec::new(),
            &[],
        )?
        .into_vec();
        let mut engine_roots = emitted.clone();
        for root in &implicit_roots {
            EmittedRoots::push_unique(&mut engine_roots, root.clone());
        }
        if let Some(finding) = target.collision(&inventory, &engine_roots) {
            return Err(PrepareErr::Unresolved {
                findings: vec![finding],
                roots_searched: inventory.roots().to_vec(),
            });
        }

        Ok(LaunchPlanParts {
            role: EngineRole::Dedicated,
            executable: self.executable.clone(),
            working_dir: self.install_dir.clone(),
            target: target.planned,
            target_gproj: target.gproj,
            target_identity: target.identity,
            resolved,
            roots: emitted,
            profile: LaunchProfile::Directory(profile_dir),
        }
        .into_plan())
    }

    /// Resolve a GUID target against the acquired folder and the base game.
    fn resolve_guid_target(
        id: ModId,
        inventory: &Inventory,
        classes: &BTreeMap<PathBuf, RootClass>,
    ) -> Result<ResolvedTarget, PrepareErr> {
        let locations: Vec<AddonLocation<'_>> = inventory.locate_any(id).collect();
        let chosen = LaunchChooser { classes }
            .choose_ranked(id, &locations)
            .map_err(|finding| PrepareErr::Unresolved {
                findings: vec![finding],
                roots_searched: inventory.roots().to_vec(),
            })?;
        match chosen {
            AddonLocation::Gproj(location) => {
                let (gproj, identity) =
                    ResolvedTarget::read_project(id, location.gproj_path().to_path_buf())?;
                Ok(ResolvedTarget {
                    planned: PlannedAddon {
                        id,
                        name: identity.id.clone(),
                        version: None,
                        path: location.path().to_path_buf(),
                        root: location.root().to_path_buf(),
                        provenance: AddonProvenance::ProjectRoot,
                    },
                    gproj,
                    identity,
                    emit_root: Some(location.root().to_path_buf()),
                })
            }
            AddonLocation::Installed(addon) => {
                let (gproj, identity) = ResolvedTarget::inside(id, addon.path())?;
                Ok(ResolvedTarget {
                    planned: PlannedAddon {
                        id,
                        name: Some(addon.name().to_string()),
                        version: Some(addon.version().clone()),
                        path: addon.path().to_path_buf(),
                        root: addon.root().to_path_buf(),
                        provenance: Self::provenance(RootClass::of(classes, addon.root())),
                    },
                    gproj,
                    identity,
                    emit_root: None,
                })
            }
        }
    }

    /// How a copy under one of this preparation's roots came to be there.
    #[expect(
        clippy::unreachable,
        reason = "the inventory scans exactly the roots classified here, and none of them is a source"
    )]
    fn provenance(class: RootClass) -> AddonProvenance {
        match class {
            RootClass::Implicit => AddonProvenance::BaseGame,
            RootClass::Project => AddonProvenance::ProjectRoot,
            RootClass::Store(_) => AddonProvenance::Acquired,
            RootClass::Source => unreachable!("acquired preparation admits no source roots"),
        }
    }
}
