//! enfusion-logistics - Store launch preparation
//! =================================================
//!
//! Classifies project and dependency roots, vendors source copies when
//! required, and assembles the launch plan from engine-visible evidence.

use super::*;

/// Root classes the launch chooser ranks by.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum RootClass {
    Project,
    Store(StoreDisposition),
    Implicit,
    Source,
}

impl RootClass {
    /// Whether the engine will see content under this root — emitted
    /// (project, store) or searched unconditionally (implicit).
    const fn engine_visible(self) -> bool {
        matches!(self, Self::Project | Self::Store(_) | Self::Implicit)
    }

    pub fn of(classes: &BTreeMap<PathBuf, Self>, root: &Path) -> Self {
        classes.get(root).copied().unwrap_or(Self::Source)
    }
}

/// A [`ProjectRef`] part-way through resolution: the path arm resolves
/// before the host snapshot exists, the GUID arm only against it.
pub enum TargetSpec {
    Resolved(Box<ResolvedTarget>),
    Guid(ModId),
}

impl AddonStore {
    /// Prepare the complete add-on contour of one launch.
    ///
    /// Resolves the role's binary, resolves the project, scans one host
    /// snapshot, proves the dependency graph complete, vendors
    /// source-provided dependencies into the store, and emits the roots.
    /// Refuses — naming everything wrong at once — rather than emitting a
    /// search path the engine would misread or a graph that would load
    /// with holes.
    pub fn prepare(
        &mut self,
        role: EngineRole,
        project: ProjectRef,
        acquire: Acquire,
    ) -> Result<LaunchPlan, PrepareErr> {
        let profile = LaunchProfile::EngineDefault;
        let binary = RoleBinary::resolve(&self.installation, role, &profile)?;
        self.prepare_resolved(role, binary, project, acquire, profile)
    }

    /// [`Self::prepare`], resolved for an explicit `-profile` directory
    /// instead of the engine default.
    ///
    /// The difference is not cosmetic: the engine searches
    /// `<profile>/addons` on its own, so the profile changes the add-on
    /// space resolution must prove. The directory must be absolute — it
    /// is refused, not resolved, because this crate cannot know which
    /// working directory the launch will interpret it against.
    pub fn prepare_in_profile(
        &mut self,
        role: EngineRole,
        project: ProjectRef,
        acquire: Acquire,
        profile_dir: PathBuf,
    ) -> Result<LaunchPlan, PrepareErr> {
        if profile_dir.is_relative() {
            return Err(PrepareErr::ProfileNotAbsolute { path: profile_dir });
        }
        let profile = LaunchProfile::Directory(profile_dir);
        let binary = RoleBinary::resolve(&self.installation, role, &profile)?;
        self.prepare_resolved(role, binary, project, acquire, profile)
    }

    /// [`Self::prepare`] past role resolution — the seam the tests drive
    /// with a fabricated binary, since resolving a real one requires a
    /// Steam installation the test host may not have.
    #[cfg_attr(
        not(feature = "workshop"),
        expect(
            clippy::needless_pass_by_value,
            reason = "Workshop builds consume the revision pins in Acquire::Exact"
        )
    )]
    fn prepare_resolved(
        &mut self,
        role: EngineRole,
        binary: RoleBinary,
        project: ProjectRef,
        acquire: Acquire,
        profile: LaunchProfile,
    ) -> Result<LaunchPlan, PrepareErr> {
        // The path arm resolves before the scan so its containing root is
        // scanned; a GUID arm resolves from the scan itself.
        let spec = match project {
            ProjectRef::Gproj(path) => {
                TargetSpec::Resolved(Box::new(ResolvedTarget::from_path(&path)?))
            }
            ProjectRef::Guid(id) => TargetSpec::Guid(id),
        };

        let mut classes: BTreeMap<PathBuf, RootClass> = BTreeMap::new();
        let mut admit = |root: PathBuf, class: RootClass| {
            if let Ok(canonical) = fs::canonicalize(&root) {
                classes.entry(canonical).or_insert(class);
            }
        };
        if let TargetSpec::Resolved(target) = &spec
            && let Some(root) = &target.emit_root
        {
            admit(root.clone(), RootClass::Project);
        }
        // The store root in canonical form, so it compares equal to the
        // scan's roots everywhere below — classification, emission, and
        // the collision proof all key on canonical paths. Re-created if
        // something deleted it since construction; the store is a cache.
        fs::create_dir_all(self.root()).map_err(|source| StoreErr::CreateRoot {
            path: self.root().to_path_buf(),
            source,
        })?;
        Vendor::ensure_staging_parent(self.root())?;
        let store_root = self.canonical_root()?;
        admit(
            store_root.clone(),
            RootClass::Store(StoreDisposition::Present),
        );
        for root in binary
            .implicit_roots
            .iter()
            .chain(&binary.emitted_base_roots)
        {
            admit(root.clone(), RootClass::Implicit);
        }
        if let Some(workshop) = &self.client_workshop {
            admit(workshop.addons_root().to_path_buf(), RootClass::Source);
        }
        for root in self.extra_sources.clone() {
            admit(root, RootClass::Source);
        }

        let scan_roots: Vec<_> = classes
            .keys()
            .filter(|root| **root != store_root)
            .cloned()
            .collect();
        #[cfg(feature = "workshop")]
        let (inventory, store_roots) = self.revision_roots(
            &spec,
            &mut classes,
            scan_roots,
            acquire,
            &binary.implicit_roots,
        )?;
        #[cfg(not(feature = "workshop"))]
        let (inventory, store_roots) = {
            let Acquire::Refuse = acquire;
            (
                Inventory::scan_with(store_root.clone(), scan_roots),
                vec![store_root],
            )
        };

        let target = match spec {
            TargetSpec::Resolved(target) => *target,
            TargetSpec::Guid(id) => self.resolve_guid_target(id, &inventory, &classes)?,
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

        let (resolved, extra_roots) = self.classify(&classes, &resolution.resolved)?;

        let emitted = EmittedRoots::assemble(
            target.emit_root.as_ref(),
            store_roots,
            extra_roots,
            &binary.emitted_base_roots,
        )?;
        emitted.check_target(&target, &inventory, &binary.implicit_roots)?;

        Ok(LaunchPlanParts {
            role,
            executable: binary.executable,
            working_dir: binary.working_dir,
            target: target.planned,
            target_gproj: target.gproj,
            target_identity: target.identity,
            resolved,
            roots: emitted.into_vec(),
            profile,
        }
        .into_plan())
    }

    /// Resolve a GUID project reference against the snapshot, vendoring a
    /// source-only target into the store first.
    fn resolve_guid_target(
        &mut self,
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
                // A dev checkout: its root becomes the project root. The
                // scan proved the GUID; re-reading must still agree.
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
                let class = RootClass::of(classes, addon.root());
                let (provenance, dir, root) = match class {
                    RootClass::Implicit => (
                        AddonProvenance::BaseGame,
                        addon.path().to_path_buf(),
                        addon.root().to_path_buf(),
                    ),
                    RootClass::Store(disposition) => (
                        AddonProvenance::Store(disposition),
                        addon.path().to_path_buf(),
                        addon.root().to_path_buf(),
                    ),
                    RootClass::Source | RootClass::Project => {
                        let disposition =
                            Vendor::ensure_revision(self, id, addon.path(), addon.version())?;
                        #[expect(
                            clippy::expect_used,
                            reason = "vendoring returns only after committing and indexing this exact store entry"
                        )]
                        let entry = self
                            .index
                            .get(id)
                            .expect("vendoring leaves the entry in the index");
                        (
                            AddonProvenance::Store(disposition),
                            entry.path().to_path_buf(),
                            entry.root().to_path_buf(),
                        )
                    }
                };
                let (gproj, identity) = ResolvedTarget::inside(id, &dir)?;
                Ok(ResolvedTarget {
                    planned: PlannedAddon {
                        id,
                        name: Some(addon.name().to_string()),
                        version: Some(addon.version().clone()),
                        path: dir,
                        root,
                        provenance,
                    },
                    gproj,
                    identity,
                    emit_root: None,
                })
            }
        }
    }

    /// Classify every resolved dependency, vendoring the source-provided
    /// ones. Returns the planned entries and the extra roots that bare
    /// `.gproj` dependencies in sources demand.
    fn classify(
        &mut self,
        classes: &BTreeMap<PathBuf, RootClass>,
        resolved: &[ResolvedDependency<'_>],
    ) -> Result<(Vec<PlannedAddon>, Vec<PathBuf>), StoreErr> {
        let mut entries = Vec::with_capacity(resolved.len());
        let mut extra_roots: Vec<PathBuf> = Vec::new();
        for dependency in resolved {
            let location = dependency.location;
            let class = RootClass::of(classes, location.root());
            let entry = match (class, location) {
                (RootClass::Implicit, _) => {
                    LaunchChooser::planned(location, AddonProvenance::BaseGame)
                }
                (RootClass::Project, _) => {
                    LaunchChooser::planned(location, AddonProvenance::ProjectRoot)
                }
                (RootClass::Store(disposition), _) => {
                    LaunchChooser::planned(location, AddonProvenance::Store(disposition))
                }
                (RootClass::Source, AddonLocation::Gproj(gproj_location)) => {
                    EmittedRoots::push_unique(
                        &mut extra_roots,
                        gproj_location.root().to_path_buf(),
                    );
                    LaunchChooser::planned(location, AddonProvenance::ExtraRoot)
                }
                (RootClass::Source, AddonLocation::Installed(addon)) => {
                    let disposition = Vendor::ensure_revision(
                        self,
                        dependency.guid,
                        addon.path(),
                        addon.version(),
                    )?;
                    #[expect(
                        clippy::expect_used,
                        reason = "vendoring returns only after committing and indexing this exact store entry"
                    )]
                    let vendored = self
                        .index
                        .get(dependency.guid)
                        .expect("vendoring leaves the entry in the index");
                    PlannedAddon {
                        id: dependency.guid,
                        name: Some(vendored.name().to_string()),
                        version: Some(vendored.version().clone()),
                        path: vendored.path().to_path_buf(),
                        root: vendored.root().to_path_buf(),
                        provenance: AddonProvenance::Store(disposition),
                    }
                }
            };
            entries.push(entry);
        }
        Ok((entries, extra_roots))
    }
}

/// The role's executable, working directory, and implicit engine roots.
struct RoleBinary {
    executable: PathBuf,
    working_dir: PathBuf,
    implicit_roots: Vec<PathBuf>,
    /// Base-game roots this role's engine does **not** search on its own,
    /// so the launch must emit them as `-addonsDir` entries. Classified
    /// exactly like implicit roots — base-game provenance, never
    /// vendored, never acquirable — emission is the only difference.
    /// Live evidence 2026-08-15 refuted the assumption that the
    /// Workbench searches the game install's `addons` implicitly: a
    /// plan-driven Workbench boot refused dependency initialization on
    /// the base-game GUID until this root was emitted.
    emitted_base_roots: Vec<PathBuf>,
}

impl RoleBinary {
    fn resolve(
        installation: &Installation,
        role: EngineRole,
        profile: &LaunchProfile,
    ) -> Result<Self, InstallErr> {
        let mut binary = match role {
            EngineRole::Game => {
                let game = installation.game()?;
                Ok(Self {
                    executable: game.path().to_path_buf(),
                    working_dir: game.install_dir().to_path_buf(),
                    implicit_roots: vec![game.addons_dir().to_path_buf()],
                    emitted_base_roots: Vec::new(),
                })
            }
            EngineRole::Dedicated => {
                let server = installation.server()?;
                let addons = server.install_dir().join("addons");
                Ok(Self {
                    executable: server.path().to_path_buf(),
                    working_dir: server.install_dir().to_path_buf(),
                    implicit_roots: if addons.is_dir() {
                        vec![addons]
                    } else {
                        Vec::new()
                    },
                    emitted_base_roots: Vec::new(),
                })
            }
            EngineRole::Workbench => {
                let workbench = installation.workbench()?;
                let game = installation.game()?;
                Ok(Self {
                    executable: workbench.path().to_path_buf(),
                    working_dir: workbench.install_dir().to_path_buf(),
                    implicit_roots: Vec::new(),
                    emitted_base_roots: vec![game.addons_dir().to_path_buf()],
                })
            }
        }?;
        if let Some(addons) = profile.addons_root(role) {
            binary.implicit_roots.push(addons);
        }
        Ok(binary)
    }
}

/// The `<profile>/addons` directory the role's engine will search on its
/// own when present at engine startup.
///
/// An explicit profile contributes its own `addons`; the engine default
/// is only derivable for the game client, whose product directory is
/// known. A directory that does not exist contributes nothing — the
/// engine treats it the same way.
impl LaunchProfile {
    fn addons_root(&self, role: EngineRole) -> Option<PathBuf> {
        let addons = match self {
            Self::Directory(dir) => dir.join("addons"),
            Self::EngineDefault => match role {
                EngineRole::Game => default_profile_dir("ArmaReforger").ok()?.join("addons"),
                EngineRole::Dedicated | EngineRole::Workbench => return None,
            },
        };
        Some(addons)
    }
}

/// [`choose_for_launch`] as a chooser for the shared graph walk.
pub struct LaunchChooser<'c> {
    pub classes: &'c BTreeMap<PathBuf, RootClass>,
}

impl ChooseLocation for LaunchChooser<'_> {
    fn choose<'a>(
        &mut self,
        guid: ModId,
        locations: &[AddonLocation<'a>],
    ) -> Result<AddonLocation<'a>, DependencyFinding> {
        self.choose_ranked(guid, locations)
    }
}

/// The launch chooser: bare `.gproj` first, then engine-visible installed
/// copies, then a single source copy. See the module doc for why each tier
/// outranks the next; two contenders inside the decisive tier refuse.
impl LaunchChooser<'_> {
    pub fn choose_ranked<'a>(
        &self,
        guid: ModId,
        locations: &[AddonLocation<'a>],
    ) -> Result<AddonLocation<'a>, DependencyFinding> {
        let ambiguous = |contenders: &[AddonLocation<'a>]| DependencyFinding::Ambiguous {
            guid,
            locations: contenders
                .iter()
                .map(|location| location.path().to_path_buf())
                .collect(),
        };

        let bare: Vec<AddonLocation<'a>> = locations
            .iter()
            .copied()
            .filter(|location| matches!(location, AddonLocation::Gproj(_)))
            .collect();
        match bare.as_slice() {
            [only] => return Ok(*only),
            [] => {}
            many => return Err(ambiguous(many)),
        }

        let installed: Vec<AddonLocation<'a>> = locations.to_vec();
        let visible: Vec<AddonLocation<'a>> = installed
            .iter()
            .copied()
            .filter(|location| RootClass::of(self.classes, location.root()).engine_visible())
            .collect();
        match visible.as_slice() {
            [only] => return Ok(*only),
            [] => {}
            many => return Err(ambiguous(many)),
        }

        match installed.as_slice() {
            [only] => Ok(*only),
            [] => Err(DependencyFinding::Missing { guid }),
            many => Err(ambiguous(many)),
        }
    }

    pub fn planned(location: AddonLocation<'_>, provenance: AddonProvenance) -> PlannedAddon {
        match location {
            AddonLocation::Installed(addon) => PlannedAddon {
                id: addon.id(),
                name: Some(addon.name().to_string()),
                version: Some(addon.version().clone()),
                path: addon.path().to_path_buf(),
                root: addon.root().to_path_buf(),
                provenance,
            },
            AddonLocation::Gproj(gproj_location) => PlannedAddon {
                id: gproj_location.id(),
                name: gproj_location.name().map(str::to_string),
                version: None,
                path: gproj_location.path().to_path_buf(),
                root: gproj_location.root().to_path_buf(),
                provenance,
            },
        }
    }
}

pub struct EmittedRoots(Vec<PathBuf>);

impl EmittedRoots {
    pub fn assemble(
        project_root: Option<&PathBuf>,
        store_roots: impl IntoIterator<Item = PathBuf>,
        extra_roots: Vec<PathBuf>,
        base_roots: &[PathBuf],
    ) -> Result<Self, PrepareErr> {
        let mut emitted = Vec::new();
        if let Some(root) = project_root {
            Self::push_unique(&mut emitted, root.clone());
        }
        for root in store_roots {
            Self::push_unique(&mut emitted, root);
        }
        for root in extra_roots {
            Self::push_unique(&mut emitted, root);
        }
        for root in base_roots {
            if let Ok(canonical) = fs::canonicalize(root) {
                Self::push_unique(&mut emitted, canonical);
            }
        }
        for root in &emitted {
            Self::check(root)?;
        }
        Ok(Self(emitted))
    }

    pub fn push_unique(into: &mut Vec<PathBuf>, root: PathBuf) {
        if !into.contains(&root) {
            into.push(root);
        }
    }

    pub fn into_vec(self) -> Vec<PathBuf> {
        self.0
    }

    // A published copy can coexist with a checkout in a source the engine never searches.
    fn check_target(
        &self,
        target: &ResolvedTarget,
        inventory: &Inventory,
        implicit_roots: &[PathBuf],
    ) -> Result<(), PrepareErr> {
        let mut engine_roots = self.0.clone();
        for root in implicit_roots {
            if let Ok(canonical) = fs::canonicalize(root) {
                Self::push_unique(&mut engine_roots, canonical);
            }
        }
        if let Some(finding) = target.collision(inventory, &engine_roots) {
            return Err(PrepareErr::Unresolved {
                findings: vec![finding],
                roots_searched: inventory.roots().to_vec(),
            });
        }
        Ok(())
    }

    fn check(root: &Path) -> Result<(), PrepareErr> {
        let refuse = |reason| {
            Err(PrepareErr::RootNotEmittable {
                root: root.to_path_buf(),
                reason,
            })
        };
        let Some(text) = root.to_str() else {
            return refuse("the path is not valid UTF-8");
        };
        if text.is_empty() {
            return refuse("the path is empty");
        }
        if text.contains(',') {
            return refuse("it contains a comma, which is the list separator");
        }
        if text.contains('\0') {
            return refuse("it contains a NUL");
        }
        if text.chars().any(char::is_control) {
            return refuse("it contains a control character");
        }
        Ok(())
    }
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    clippy::indexing_slicing,
    clippy::panic,
    reason = "fixture setup and exhaustive variant assertions stop immediately with launch-specific context"
)]
mod tests {
    use super::*;
    use crate::{
        addons::project::MAX_GPROJ_BYTES,
        launch::plan::ProjectErr,
        testkit::unit::{id, no_installation, write_gproj, write_installed},
    };

    const TARGET: &str = "AAAAAAAAAAAAAAAA";
    const DEP: &str = "1111111111111111";
    const BASE: &str = "58D0FB3206B6F859";

    /// A fabricated role: a real file for the executable, a working dir,
    /// and one implicit root holding the base game as a bare `.gproj`.
    fn role_binary(temp: &Path) -> RoleBinary {
        let implicit = temp.join("game-addons");
        write_gproj(&implicit.join("data"), "ArmaReforger.gproj", BASE, &[]);
        let executable = temp.join("game.exe");
        fs::write(&executable, b"exe").expect("write fake executable");
        RoleBinary {
            executable,
            working_dir: temp.to_path_buf(),
            implicit_roots: vec![implicit],
            emitted_base_roots: Vec::new(),
        }
    }

    fn store_with_source(temp: &Path, source: &Path) -> AddonStore {
        AddonStore::new(temp.join("store"), no_installation())
            .expect("store")
            .with_source(source)
    }

    #[test]
    fn a_dev_project_vendors_source_dependencies_and_pins_them() {
        let temp = tempfile::tempdir().expect("temp dir");
        let source = temp.path().join("source");
        write_installed(&source, "Dep", DEP);
        let gproj = write_gproj(
            &temp.path().join("ws").join("Target"),
            "Target.gproj",
            TARGET,
            &[DEP, BASE],
        );
        let mut store = store_with_source(temp.path(), &source);

        let binary = role_binary(temp.path());
        let plan = store
            .prepare_resolved(
                EngineRole::Game,
                binary,
                ProjectRef::Gproj(gproj.clone()),
                Acquire::Refuse,
                LaunchProfile::EngineDefault,
            )
            .expect("the graph resolves");

        assert_eq!(plan.target().id, id(TARGET));
        assert_eq!(plan.target().provenance, AddonProvenance::ProjectRoot);
        assert_eq!(
            plan.target_gproj(),
            fs::canonicalize(&gproj).expect("canonical")
        );
        assert_eq!(
            plan.addons_dir_argument().split(',').count(),
            plan.roots().len(),
            "every planned root emits as exactly one engine path"
        );
        #[cfg(windows)]
        assert!(
            !plan.addons_dir_argument().contains(r"\\?\"),
            "ordinary canonical Windows roots emit their plain argv spelling"
        );

        let by_id = |wanted: &str| {
            plan.resolved()
                .iter()
                .find(|entry| entry.id == id(wanted))
                .unwrap_or_else(|| panic!("{wanted} missing from the plan"))
        };
        let dep = by_id(DEP);
        assert_eq!(
            plan.roots(),
            [
                fs::canonicalize(temp.path().join("ws")).expect("canonical ws"),
                dep.root.clone(),
            ],
            "project and selected Workshop roots are emitted"
        );
        assert_eq!(
            dep.provenance,
            AddonProvenance::Store(StoreDisposition::Copied),
            "a source dependency is vendored on first use"
        );
        assert_eq!(dep.name.as_deref(), Some("Dep"));
        assert_eq!(
            dep.version.as_ref().map(ToString::to_string),
            Some("1.0.0".into())
        );
        assert!(
            dep.path.starts_with(&plan.roots()[1]),
            "loads from the store"
        );
        let base = by_id(BASE);
        assert_eq!(
            base.provenance,
            AddonProvenance::BaseGame,
            "implicit-root content is never vendored"
        );
        assert!(
            store.index.get(id(BASE)).is_none(),
            "the base game never enters the store"
        );

        // Preparing the same revision again reuses the vendored bytes.
        let plan_again = store
            .prepare_resolved(
                EngineRole::Game,
                role_binary(temp.path()),
                ProjectRef::Gproj(gproj),
                Acquire::Refuse,
                LaunchProfile::EngineDefault,
            )
            .expect("the steady state is not ambiguous");
        assert_eq!(
            plan_again
                .resolved()
                .iter()
                .find(|entry| entry.id == id(DEP))
                .expect("dep planned")
                .provenance,
            AddonProvenance::Store(StoreDisposition::Present)
        );
    }

    #[test]
    fn an_emitted_base_root_is_handed_to_the_engine_but_keeps_every_base_game_property() {
        // The Workbench shape: live evidence 2026-08-15 showed its engine
        // does not search the game's `addons` on its own, so the role
        // demands the root be emitted while its content stays base game.
        let temp = tempfile::tempdir().expect("temp dir");
        let gproj = write_gproj(
            &temp.path().join("ws").join("Target"),
            "Target.gproj",
            TARGET,
            &[BASE],
        );
        let mut binary = role_binary(temp.path());
        binary.emitted_base_roots = binary.implicit_roots.clone();
        binary.implicit_roots = Vec::new();
        let mut store =
            AddonStore::new(temp.path().join("store"), no_installation()).expect("store");

        let plan = store
            .prepare_resolved(
                EngineRole::Workbench,
                binary,
                ProjectRef::Gproj(gproj),
                Acquire::Refuse,
                LaunchProfile::EngineDefault,
            )
            .expect("the graph resolves");

        let base_root = fs::canonicalize(temp.path().join("game-addons")).expect("canonical");
        assert_eq!(
            plan.roots().last().expect("roots"),
            &base_root,
            "the base root is emitted for a role whose engine will not find it alone"
        );
        let base = plan
            .resolved()
            .iter()
            .find(|entry| entry.id == id(BASE))
            .expect("base resolved");
        assert_eq!(
            base.provenance,
            AddonProvenance::BaseGame,
            "emission does not change the base-game classification"
        );
        assert!(
            store.index.get(id(BASE)).is_none(),
            "an emitted base root is still never vendored"
        );
    }

    #[test]
    fn a_bare_gproj_dependency_in_a_source_emits_its_root_instead_of_vendoring() {
        let temp = tempfile::tempdir().expect("temp dir");
        let source = temp.path().join("dev-trees");
        write_gproj(&source.join("Dep"), "Dep.gproj", DEP, &[]);
        let gproj = write_gproj(
            &temp.path().join("ws").join("Target"),
            "Target.gproj",
            TARGET,
            &[DEP],
        );
        let mut store = store_with_source(temp.path(), &source);

        let plan = store
            .prepare_resolved(
                EngineRole::Game,
                role_binary(temp.path()),
                ProjectRef::Gproj(gproj),
                Acquire::Refuse,
                LaunchProfile::EngineDefault,
            )
            .expect("the graph resolves");

        let dep = &plan.resolved()[0];
        assert_eq!(dep.provenance, AddonProvenance::ExtraRoot);
        assert!(
            store.index.get(id(DEP)).is_none(),
            "a live checkout is never vendored"
        );
        assert_eq!(
            plan.roots().last().expect("roots"),
            &fs::canonicalize(&source).expect("canonical source"),
            "the dev tree is emitted as a root instead"
        );
    }

    #[test]
    fn unresolved_dependencies_refuse_before_any_vendoring() {
        let temp = tempfile::tempdir().expect("temp dir");
        let source_a = temp.path().join("source-a");
        let source_b = temp.path().join("source-b");
        let ambiguous = "2222222222222222";
        write_installed(&source_a, "Amb", ambiguous);
        write_installed(&source_b, "Amb", ambiguous);
        let installed = write_installed(&source_a, "Vendorable", DEP);
        write_gproj(&installed, "addon.gproj", DEP, &["bad-guid"]);
        let gproj = write_gproj(
            &temp.path().join("ws").join("Target"),
            "Target.gproj",
            TARGET,
            &[DEP, ambiguous, "3333333333333333"],
        );
        let mut store = AddonStore::new(temp.path().join("store"), no_installation())
            .expect("store")
            .with_source(&source_a)
            .with_source(&source_b);

        let error = store
            .prepare_resolved(
                EngineRole::Game,
                role_binary(temp.path()),
                ProjectRef::Gproj(gproj),
                Acquire::Refuse,
                LaunchProfile::EngineDefault,
            )
            .expect_err("an untrusted graph refuses");
        let PrepareErr::Unresolved {
            findings,
            roots_searched,
        } = error
        else {
            panic!("expected Unresolved, got {error:?}");
        };
        assert_eq!(
            findings.len(),
            3,
            "everything wrong is named at once: {findings:?}"
        );
        assert!(findings.contains(&DependencyFinding::MalformedGuid {
            raw: "bad-guid".into()
        }));
        assert!(
            findings
                .iter()
                .any(|f| matches!(f, DependencyFinding::Ambiguous { .. }))
        );
        assert!(
            findings
                .iter()
                .any(|f| matches!(f, DependencyFinding::Missing { .. }))
        );
        assert_ne!(roots_searched, Vec::<PathBuf>::new());
        assert!(
            store.index.get(id(DEP)).is_none(),
            "nothing is vendored while the graph is untrusted"
        );
        #[cfg(feature = "workshop")]
        assert_eq!(store.cached_revision_roots(), Vec::<PathBuf>::new());
    }

    #[test]
    fn a_guid_target_in_a_source_is_vendored_and_launched_from_the_store() {
        let temp = tempfile::tempdir().expect("temp dir");
        let source = temp.path().join("source");
        let installed = write_installed(&source, "Published", TARGET);
        write_gproj(&installed, "addon.gproj", TARGET, &[]);
        let mut store = store_with_source(temp.path(), &source);

        let plan = store
            .prepare_resolved(
                EngineRole::Game,
                role_binary(temp.path()),
                ProjectRef::Guid(id(TARGET)),
                Acquire::Refuse,
                LaunchProfile::EngineDefault,
            )
            .expect("a pure Workshop launch resolves");

        assert_eq!(
            plan.target().provenance,
            AddonProvenance::Store(StoreDisposition::Copied)
        );
        assert_eq!(
            plan.roots(),
            std::slice::from_ref(&plan.target().root),
            "no checkout, so the store is the only emitted root"
        );
        assert!(plan.target_gproj().starts_with(&plan.roots()[0]));
    }

    #[test]
    fn a_guid_target_whose_payload_disagrees_refuses() {
        let temp = tempfile::tempdir().expect("temp dir");
        let source = temp.path().join("source");
        let installed = write_installed(&source, "Published", TARGET);
        // Manifest says TARGET, payload declares DEP.
        write_gproj(&installed, "addon.gproj", DEP, &[]);
        let mut store = store_with_source(temp.path(), &source);

        let error = store
            .prepare_resolved(
                EngineRole::Game,
                role_binary(temp.path()),
                ProjectRef::Guid(id(TARGET)),
                Acquire::Refuse,
                LaunchProfile::EngineDefault,
            )
            .expect_err("a lying payload refuses");
        assert!(
            matches!(
                error,
                PrepareErr::Project(ProjectErr::IdentityMismatch { declared: Some(declared), .. })
                    if declared == id(DEP)
            ),
            "{error:?}"
        );
    }

    #[test]
    fn target_collision_counts_only_engine_visible_claimants() {
        let temp = tempfile::tempdir().expect("temp dir");
        let source = temp.path().join("source");
        let published = write_installed(&source, "Published", TARGET);
        write_gproj(&published, "addon.gproj", TARGET, &[]);
        let gproj = write_gproj(
            &temp.path().join("ws").join("Target"),
            "Target.gproj",
            TARGET,
            &[],
        );
        let mut store = store_with_source(temp.path(), &source);

        // The published copy sits in a source the engine never searches —
        // the normal state of developing a released mod.
        store
            .prepare_resolved(
                EngineRole::Game,
                role_binary(temp.path()),
                ProjectRef::Gproj(gproj.clone()),
                Acquire::Refuse,
                LaunchProfile::EngineDefault,
            )
            .expect("a source-only claimant is not a collision");

        write_installed(&temp.path().join("ws"), "Published", TARGET);
        let error = store
            .prepare_resolved(
                EngineRole::Game,
                role_binary(temp.path()),
                ProjectRef::Gproj(gproj),
                Acquire::Refuse,
                LaunchProfile::EngineDefault,
            )
            .expect_err("an engine-visible claimant collides");
        assert!(
            matches!(
                &error,
                PrepareErr::Unresolved { findings, .. }
                    if matches!(findings[..], [DependencyFinding::TargetCollision { .. }])
            ),
            "{error:?}"
        );
    }

    #[test]
    fn an_unemittable_project_root_refuses_the_launch() {
        let temp = tempfile::tempdir().expect("temp dir");
        let gproj = write_gproj(
            &temp.path().join("my,mods").join("Target"),
            "Target.gproj",
            TARGET,
            &[],
        );
        let mut store =
            AddonStore::new(temp.path().join("store"), no_installation()).expect("store");

        let error = store
            .prepare_resolved(
                EngineRole::Game,
                role_binary(temp.path()),
                ProjectRef::Gproj(gproj),
                Acquire::Refuse,
                LaunchProfile::EngineDefault,
            )
            .expect_err("a comma root cannot be emitted");
        assert!(
            matches!(error, PrepareErr::RootNotEmittable { reason, .. } if reason.contains("comma")),
            "{error:?}"
        );
    }

    #[test]
    fn path_project_references_are_validated_before_anything_runs() {
        let temp = tempfile::tempdir().expect("temp dir");
        let mut store =
            AddonStore::new(temp.path().join("store"), no_installation()).expect("store");
        let mut refuse = |path: PathBuf| {
            store
                .prepare_resolved(
                    EngineRole::Game,
                    role_binary(temp.path()),
                    ProjectRef::Gproj(path),
                    Acquire::Refuse,
                    LaunchProfile::EngineDefault,
                )
                .expect_err("an unusable project reference refuses")
        };

        assert!(matches!(
            refuse(PathBuf::from("relative/Target.gproj")),
            PrepareErr::Project(ProjectErr::NotAbsolute { .. })
        ));
        assert!(matches!(
            refuse(temp.path().join("absent").join("Target.gproj")),
            PrepareErr::Project(ProjectErr::NotFound { .. })
        ));
        let no_guid = temp.path().join("NoGuid");
        fs::create_dir_all(&no_guid).expect("create dir");
        let path = no_guid.join("Target.gproj");
        fs::write(&path, "GameProject {\n ID \"Target\"\n}\n").expect("write gproj");
        assert!(matches!(
            refuse(path),
            PrepareErr::Project(ProjectErr::NoGuid { .. })
        ));

        let maximum = usize::try_from(MAX_GPROJ_BYTES).expect("fixture bound fits usize");
        let oversized = temp.path().join("Oversized.gproj");
        fs::write(&oversized, vec![b' '; maximum + 1]).expect("write oversized project");
        assert!(matches!(
            refuse(oversized),
            PrepareErr::Project(ProjectErr::TooLarge {
                found,
                maximum: reported_maximum,
                ..
            }) if found == MAX_GPROJ_BYTES + 1 && reported_maximum == MAX_GPROJ_BYTES
        ));

        let invalid_utf8 = temp.path().join("InvalidUtf8.gproj");
        fs::write(&invalid_utf8, [0xff]).expect("write non-UTF-8 project");
        assert!(matches!(
            refuse(invalid_utf8),
            PrepareErr::Project(ProjectErr::InvalidUtf8 { .. })
        ));
    }

    /// The profile is part of what resolution proves, so the plan records
    /// it and an explicit profile's own `addons` joins the engine-visible
    /// space.
    #[test]
    fn a_plan_records_its_profile_and_an_explicit_profile_contributes_its_addons() {
        let temp = tempfile::tempdir().expect("temp dir");
        let gproj = write_gproj(
            &temp.path().join("ws").join("Target"),
            "Target.gproj",
            TARGET,
            &[BASE],
        );
        let mut store =
            AddonStore::new(temp.path().join("store"), no_installation()).expect("store");
        let profile_dir = temp.path().join("scratch-profile");
        let plan = store
            .prepare_resolved(
                EngineRole::Game,
                role_binary(temp.path()),
                ProjectRef::Gproj(gproj),
                Acquire::Refuse,
                LaunchProfile::Directory(profile_dir.clone()),
            )
            .expect("the graph resolves");
        assert_eq!(
            plan.profile(),
            &LaunchProfile::Directory(profile_dir.clone()),
            "the plan hands the launcher back the profile it was resolved for"
        );

        // The implicit-root derivation: an explicit profile with a
        // populated addons directory contributes it, for every role; a
        // fresh scratch directory contributes nothing; the engine-default
        // arm is only derivable for the game client.
        assert_eq!(
            LaunchProfile::Directory(profile_dir.clone()).addons_root(EngineRole::Game),
            Some(profile_dir.join("addons")),
            "an update can create this implicit root after role resolution"
        );
        assert!(!profile_dir.join("addons").exists());
        fs::create_dir_all(profile_dir.join("addons")).expect("create profile addons");
        for role in [
            EngineRole::Game,
            EngineRole::Dedicated,
            EngineRole::Workbench,
        ] {
            assert_eq!(
                LaunchProfile::Directory(profile_dir.clone()).addons_root(role),
                Some(profile_dir.join("addons"))
            );
        }
        assert_eq!(
            LaunchProfile::EngineDefault.addons_root(EngineRole::Dedicated),
            None,
            "no engine-default profile derivation exists for the server"
        );

        // The public boundary refuses a relative profile rather than
        // resolving it against a working directory it does not choose.
        assert!(matches!(
            store.prepare_in_profile(
                EngineRole::Game,
                ProjectRef::Guid(id(TARGET)),
                Acquire::Refuse,
                PathBuf::from("relative-profile"),
            ),
            Err(PrepareErr::ProfileNotAbsolute { .. })
        ));
    }
}
