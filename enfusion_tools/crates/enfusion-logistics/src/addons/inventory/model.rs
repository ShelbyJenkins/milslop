//! enfusion-logistics - Inventory model
//! =========================================
//!
//! Inventory snapshots retain canonical roots, installed revisions, bare
//! projects, and the private construction boundaries used by scanning.

use super::*;

impl Inventory {
    /// Canonical roots that were readable and accepted by the scan.
    #[must_use]
    pub fn roots(&self) -> &[PathBuf] {
        &self.roots
    }

    /// Every complete add-on location found across the accepted roots.
    #[must_use]
    pub fn addons(&self) -> &[InstalledAddon] {
        &self.addons
    }

    /// Every bare-`.gproj` add-on location found across the accepted
    /// roots — content with no Workshop completion manifest, such as a
    /// sibling dev project or content shipped inside a game or tool
    /// installation.
    #[must_use]
    pub fn gproj_locations(&self) -> &[GprojLocation] {
        &self.gproj_locations
    }

    /// Partial-state and invalid-entry diagnostics retained by the scan.
    #[must_use]
    pub fn issues(&self) -> &[InventoryIssue] {
        &self.issues
    }

    /// Iterate over every installed location of an add-on.
    pub fn locations(&self, id: ModId) -> impl Iterator<Item = &InstalledAddon> {
        self.addons.iter().filter(move |addon| addon.id == id)
    }

    /// Iterate over every installed *or* bare-`.gproj` location of an
    /// add-on — the union [`Inventory::locations`] alone doesn't cover.
    /// Used by dependency resolution, which needs to resolve a GUID
    /// regardless of whether it was Workshop-acquired; acquisition and
    /// removal stay scoped to [`Inventory::locations`] on purpose, since
    /// only a Workshop-managed location is safe to mutate that way.
    pub fn locate_any(&self, id: ModId) -> impl Iterator<Item = AddonLocation<'_>> {
        self.addons
            .iter()
            .filter(move |addon| addon.id == id)
            .map(AddonLocation::Installed)
            .chain(
                self.gproj_locations
                    .iter()
                    .filter(move |location| location.id == id)
                    .map(AddonLocation::Gproj),
            )
    }

    /// Resolve an add-on to the one installed location that carries it.
    ///
    /// [`Inventory::locations`] answers "where is this installed" and is
    /// happy with zero or many; this answers "which copy do I act on" and
    /// refuses both. Every operation that mutates or unpacks a single copy
    /// needs the second question answered, and needs the two ways it can
    /// fail — absent, and installed more than once — reported the same way
    /// wherever they are asked.
    pub fn lookup_by_id(&self, id: ModId) -> Result<&InstalledAddon, LookupErr> {
        let mut found = self.locations(id);
        let Some(only) = found.next() else {
            return Err(LookupErr::NotInstalled { id });
        };
        if found.next().is_some() {
            return Err(LookupErr::Ambiguous {
                id,
                paths: self.locations(id).map(|addon| addon.path.clone()).collect(),
            });
        }
        Ok(only)
    }

    /// Resolve one add-on directory to its entry in this snapshot.
    ///
    /// Names a copy directly, which is how a caller acts on one of several
    /// installations of the same add-on. The path is resolved the same way
    /// scanning resolved it, so a caller may name it by any equivalent
    /// spelling; it must still be a location this snapshot retained.
    pub fn lookup_by_path(&self, path: impl AsRef<Path>) -> Result<&InstalledAddon, LookupErr> {
        let requested = path.as_ref();
        let canonical = fs::canonicalize(requested).map_err(|source| LookupErr::ResolvePath {
            path: requested.to_path_buf(),
            source,
        })?;
        let found = self.addons.iter().find(|addon| addon.path == canonical);
        found.ok_or(LookupErr::PathNotInstalled { path: canonical })
    }
}

/// An add-on location identified by the GUID declared in its project file.
#[derive(Clone, Debug, Eq, PartialEq, serde::Serialize)]
pub struct GprojLocation {
    id: ModId,
    name: Option<String>,
    gproj_path: PathBuf,
    #[serde(skip)]
    path: PathBuf,
    root: PathBuf,
    dependencies: Vec<ModId>,
    #[serde(skip)]
    malformed_dependencies: Vec<String>,
}

impl GprojLocation {
    /// GUID declared by the `.gproj` file.
    #[must_use]
    pub const fn id(&self) -> ModId {
        self.id
    }

    /// `ID "…"` project name declared by the `.gproj`, if present.
    #[must_use]
    pub fn name(&self) -> Option<&str> {
        self.name.as_deref()
    }

    /// Canonical `.gproj` file this location was read from.
    #[must_use]
    pub fn gproj_path(&self) -> &Path {
        &self.gproj_path
    }

    /// Add-on directory containing the `.gproj` — the identity diagnostics
    /// name. Not an `-addonsDir` value; the engine takes [`Self::root`],
    /// the directory *containing* add-on directories.
    #[must_use]
    pub fn path(&self) -> &Path {
        &self.path
    }

    /// Canonical scanned root containing this location.
    #[must_use]
    pub fn root(&self) -> &Path {
        &self.root
    }

    /// Declared dependency GUIDs read from the `.gproj`'s own
    /// `Dependencies` block.
    #[must_use]
    pub fn dependencies(&self) -> &[ModId] {
        &self.dependencies
    }
}

/// Construction available only to inventory scanning internals.
pub trait GprojLocationInternals {
    fn from_gproj_identity(
        id: ModId,
        identity: GprojIdentity,
        gproj_path: PathBuf,
        path: PathBuf,
        root: &Path,
    ) -> Self;
}

impl GprojLocationInternals for GprojLocation {
    fn from_gproj_identity(
        id: ModId,
        identity: GprojIdentity,
        gproj_path: PathBuf,
        path: PathBuf,
        root: &Path,
    ) -> Self {
        Self {
            id,
            name: identity.id,
            gproj_path,
            path,
            root: root.to_path_buf(),
            dependencies: identity.dependencies,
            malformed_dependencies: identity.malformed_dependencies,
        }
    }
}

/// One on-disk add-on location, Workshop-downloaded or not, behind one
/// small interface — what dependency resolution needs regardless of
/// provenance.
#[derive(Clone, Copy, Debug)]
pub enum AddonLocation<'a> {
    /// A complete Workshop download, from [`Inventory::addons`].
    Installed(&'a InstalledAddon),
    /// A bare `.gproj` with no completion manifest, from
    /// [`Inventory::gproj_locations`].
    Gproj(&'a GprojLocation),
}

impl AddonLocation<'_> {
    /// GUID identifying this location, either way.
    #[must_use]
    pub const fn id(&self) -> ModId {
        match self {
            Self::Installed(addon) => addon.id(),
            Self::Gproj(location) => location.id(),
        }
    }

    /// Add-on directory, either way — the identity diagnostics name. Not
    /// an `-addonsDir` value; the engine takes [`Self::root`].
    #[must_use]
    pub fn path(&self) -> &Path {
        match self {
            Self::Installed(addon) => addon.path(),
            Self::Gproj(location) => location.path(),
        }
    }

    /// Canonical scanned root containing this location — the granularity
    /// `-addonsDir` takes (a directory whose children are add-ons, per
    /// `LAUNCH_ARGS.md` §1/§3).
    #[must_use]
    pub fn root(&self) -> &Path {
        match self {
            Self::Installed(addon) => addon.root(),
            Self::Gproj(location) => location.root(),
        }
    }

    /// Declared dependency GUIDs, either way.
    #[must_use]
    pub fn dependency_ids(&self) -> Vec<ModId> {
        match self {
            Self::Installed(addon) => addon
                .dependencies()
                .iter()
                .map(InstalledDependency::id)
                .chain(addon.project_only_dependencies.iter().copied())
                .collect(),
            Self::Gproj(location) => location.dependencies().to_vec(),
        }
    }
}

/// Dependency diagnostics shared with graph resolution without widening the
/// crate's public inherent API.
pub trait DependencyDiagnostics {
    fn malformed_dependencies(&self) -> &[String];
}

impl DependencyDiagnostics for GprojLocation {
    fn malformed_dependencies(&self) -> &[String] {
        &self.malformed_dependencies
    }
}

impl DependencyDiagnostics for AddonLocation<'_> {
    fn malformed_dependencies(&self) -> &[String] {
        match self {
            Self::Installed(addon) => &addon.malformed_dependencies,
            Self::Gproj(location) => location.malformed_dependencies(),
        }
    }
}

/// One installed Workshop revision at one canonical location.
#[derive(Clone, Debug, Eq, PartialEq, serde::Serialize)]
pub struct InstalledAddon {
    id: ModId,
    name: String,
    version: AddonVersion,
    game_version: String,
    changelog: String,
    corrupted: bool,
    environment: u64,
    scenario_count: usize,
    dependencies: Vec<InstalledDependency>,
    #[serde(skip)]
    project_only_dependencies: Vec<ModId>,
    #[serde(skip)]
    malformed_dependencies: Vec<String>,
    root: PathBuf,
    path: PathBuf,
}

impl InstalledAddon {
    /// Workshop identity read from the local manifest.
    #[must_use]
    pub const fn id(&self) -> ModId {
        self.id
    }

    /// Human-readable add-on name stored with this revision.
    #[must_use]
    pub fn name(&self) -> &str {
        &self.name
    }

    /// Installed revision.
    #[must_use]
    pub const fn version(&self) -> &AddonVersion {
        &self.version
    }

    /// Game version declared by the installed revision.
    #[must_use]
    pub fn game_version(&self) -> &str {
        &self.game_version
    }

    /// Changelog stored with the installed revision.
    #[must_use]
    pub fn changelog(&self) -> &str {
        &self.changelog
    }

    /// Whether the Workshop marked this revision corrupted.
    #[must_use]
    pub const fn is_corrupted(&self) -> bool {
        self.corrupted
    }

    /// Workshop environment bitmask stored with the revision.
    #[must_use]
    pub const fn environment(&self) -> u64 {
        self.environment
    }

    /// Number of scenarios declared by the local manifest.
    #[must_use]
    pub const fn scenario_count(&self) -> usize {
        self.scenario_count
    }

    /// Versioned direct dependencies recorded in the Workshop manifest.
    #[must_use]
    pub fn dependencies(&self) -> &[InstalledDependency] {
        &self.dependencies
    }

    /// Canonical scanned root containing this add-on.
    #[must_use]
    pub fn root(&self) -> &Path {
        &self.root
    }

    /// Canonical add-on directory.
    #[must_use]
    pub fn path(&self) -> &Path {
        &self.path
    }
}

/// Manifest construction and revalidation available only to inventory internals.
pub trait InstalledAddonInternals {
    fn read_manifest(path: &Path) -> Result<ServerData, ManifestReadErr>;

    fn from_manifest(
        root: &Path,
        path: PathBuf,
        manifest: ServerData,
        project: Option<GprojLocation>,
    ) -> Self;

    fn validate_for_removal(&self) -> Result<(), String>;
}

impl InstalledAddonInternals for InstalledAddon {
    fn read_manifest(path: &Path) -> Result<ServerData, ManifestReadErr> {
        let file = File::open(path).map_err(ManifestReadErr::Io)?;
        let mut bytes = Vec::new();
        file.take(MAX_SERVER_DATA_BYTES + 1)
            .read_to_end(&mut bytes)
            .map_err(ManifestReadErr::Io)?;
        let found = u64::try_from(bytes.len()).unwrap_or(u64::MAX);
        if found > MAX_SERVER_DATA_BYTES {
            return Err(ManifestReadErr::TooLarge { found });
        }
        let payload = bytes
            .strip_prefix(UTF8_BYTE_ORDER_MARK)
            .unwrap_or(bytes.as_slice());
        serde_json::from_slice(payload).map_err(ManifestReadErr::Decode)
    }

    fn from_manifest(
        root: &Path,
        path: PathBuf,
        manifest: ServerData,
        project: Option<GprojLocation>,
    ) -> Self {
        let (mut project_only_dependencies, malformed_dependencies) = project
            .map(|project| (project.dependencies, project.malformed_dependencies))
            .unwrap_or_default();
        let mut seen: BTreeSet<_> = manifest
            .revision
            .dependencies
            .iter()
            .map(|dep| dep.id)
            .collect();
        project_only_dependencies.retain(|id| seen.insert(*id));
        Self {
            id: manifest.id,
            name: manifest.name,
            version: manifest.revision.version,
            game_version: manifest.revision.game_version,
            changelog: manifest.revision.changelog,
            corrupted: manifest.revision.corrupted,
            environment: manifest.revision.environment,
            scenario_count: manifest.revision.scenarios.len(),
            dependencies: manifest
                .revision
                .dependencies
                .into_iter()
                .map(|dependency| InstalledDependency {
                    id: dependency.id,
                    name: dependency.name,
                    version: dependency.version,
                })
                .collect(),
            project_only_dependencies,
            malformed_dependencies,
            root: root.to_path_buf(),
            path,
        }
    }

    fn validate_for_removal(&self) -> Result<(), String> {
        let metadata = fs::symlink_metadata(&self.path).map_err(|source| {
            format!(
                "refusing stale add-on location '{}': {source}",
                self.path.display()
            )
        })?;
        if metadata.file_type().is_symlink() || !metadata.is_dir() {
            return Err(format!(
                "refusing stale add-on location '{}': no longer a direct directory",
                self.path.display()
            ));
        }
        let canonical = fs::canonicalize(&self.path).map_err(|source| {
            format!(
                "refusing stale add-on location '{}': could not resolve it: {source}",
                self.path.display()
            )
        })?;
        if canonical != self.path || canonical.parent() != Some(self.root.as_path()) {
            return Err(format!(
                "refusing stale add-on location '{}': its filesystem identity changed",
                self.path.display()
            ));
        }
        let manifest_path = self.path.join(SERVER_DATA_FILE_NAME);
        let manifest_metadata = fs::symlink_metadata(&manifest_path).map_err(|source| {
            format!(
                "refusing stale add-on location '{}': could not inspect manifest: {source}",
                self.path.display()
            )
        })?;
        if manifest_metadata.file_type().is_symlink() || !manifest_metadata.is_file() {
            return Err(format!(
                "refusing stale add-on location '{}': manifest is no longer a direct file",
                self.path.display()
            ));
        }
        let manifest = Self::read_manifest(&manifest_path).map_err(|source| {
            format!(
                "refusing stale add-on location '{}': could not re-read manifest: {source}",
                self.path.display()
            )
        })?;
        if manifest.id != self.id {
            return Err(format!(
                "refusing stale add-on location '{}': manifest identity changed from {} to {}",
                self.path.display(),
                self.id,
                manifest.id
            ));
        }
        Ok(())
    }
}

/// One direct dependency recorded in an installed revision.
#[derive(Clone, Debug, Eq, PartialEq, serde::Serialize)]
pub struct InstalledDependency {
    id: ModId,
    name: String,
    version: AddonVersion,
}

impl InstalledDependency {
    /// Required add-on identity.
    #[must_use]
    pub const fn id(&self) -> ModId {
        self.id
    }

    /// Dependency name stored in the local manifest.
    #[must_use]
    pub fn name(&self) -> &str {
        &self.name
    }

    /// Exact dependency revision stored in the local manifest.
    #[must_use]
    pub const fn version(&self) -> &AddonVersion {
        &self.version
    }
}

/// Failure to resolve one add-on to a single installed location.
///
/// States the condition and the evidence for it. How a caller should
/// disambiguate is that caller's vocabulary, not this crate's.
#[derive(Debug, Error)]
pub enum LookupErr {
    /// No scanned root contained the add-on.
    #[error("add-on {id} is not installed under any scanned root")]
    NotInstalled {
        /// Add-on that was looked up.
        id: ModId,
    },
    /// The add-on is installed more than once, so its identity alone does
    /// not select a copy.
    #[error("add-on {id} is installed at more than one location: {}", join_paths(.paths))]
    Ambiguous {
        /// Add-on that was looked up.
        id: ModId,
        /// Every retained location, in the snapshot's order.
        paths: Vec<PathBuf>,
    },
    /// The caller-supplied add-on path could not be resolved.
    #[error("could not resolve add-on path '{path}': {source}")]
    ResolvePath {
        /// Rejected path.
        path: PathBuf,
        /// Filesystem failure.
        source: io::Error,
    },
    /// The resolved path is not a location this inventory snapshot retained.
    #[error("no add-on is installed at '{path}'")]
    PathNotInstalled {
        /// Canonical path carrying no retained add-on.
        path: PathBuf,
    },
}

fn join_paths(paths: &[PathBuf]) -> String {
    paths
        .iter()
        .map(|path| path.display().to_string())
        .collect::<Vec<_>>()
        .join(", ")
}

#[derive(serde::Deserialize)]
#[serde(deny_unknown_fields)]
pub struct ServerData {
    pub id: ModId,
    pub name: String,
    revision: ServerRevision,
}

#[derive(serde::Deserialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
struct ServerRevision {
    version: AddonVersion,
    game_version: String,
    changelog: String,
    corrupted: bool,
    dependencies: Vec<ServerDependency>,
    scenarios: Vec<serde_json::Value>,
    #[serde(rename = "env")]
    environment: u64,
}

#[derive(serde::Deserialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
struct ServerDependency {
    #[serde(rename = "assetId")]
    id: ModId,
    #[serde(rename = "assetName")]
    name: String,
    version: AddonVersion,
}

#[derive(Debug, Error)]
pub enum ManifestReadErr {
    #[error(transparent)]
    Io(#[from] io::Error),
    #[error("manifest is {found} bytes; maximum is {MAX_SERVER_DATA_BYTES}")]
    TooLarge { found: u64 },
    #[error(transparent)]
    Decode(#[from] serde_json::Error),
}
#[cfg(test)]
#[expect(
    clippy::expect_used,
    reason = "fixture setup and assertions stop immediately with inventory-specific context"
)]
mod tests {
    use super::*;
    use crate::testkit::unit::{id, write_installed};

    #[test]
    fn lookup_by_id_resolves_one_copy_or_reports_which_way_it_failed() {
        const TARGET: &str = "1111111111111111";
        const ABSENT: ModId = ModId::new(0xFFFF_FFFF_FFFF_FFFF);
        let temp = tempfile::tempdir().expect("temp dir");
        let root_a = temp.path().join("a");
        let root_b = temp.path().join("b");
        let first = fs::canonicalize(write_installed(&root_a, "First", TARGET))
            .expect("canonicalize the first copy");
        fs::create_dir_all(&root_b).expect("create the second root");

        let single = Inventory::scan_with(&root_a, [&root_b]);
        assert_eq!(
            single
                .lookup_by_id(id(TARGET))
                .expect("one copy resolves")
                .path(),
            first
        );
        assert!(matches!(
            single.lookup_by_id(ABSENT),
            Err(LookupErr::NotInstalled { id }) if id == ABSENT
        ));

        let second = fs::canonicalize(write_installed(&root_b, "Second", TARGET))
            .expect("canonicalize the second copy");
        let duplicated = Inventory::scan_with(&root_a, [&root_b]);

        let error = duplicated
            .lookup_by_id(id(TARGET))
            .expect_err("two copies do not select one");

        assert!(
            matches!(&error, LookupErr::Ambiguous { paths, .. } if paths.len() == 2),
            "{error}"
        );
        // Both locations have to reach the caller. Reporting only that the
        // add-on is installed twice states the condition while withholding
        // the evidence needed to act on it.
        let message = error.to_string();
        for path in [&first, &second] {
            assert!(
                message.contains(&path.display().to_string()),
                "{message} omits {}",
                path.display()
            );
        }
    }

    #[test]
    fn lookup_by_path_names_one_copy_and_refuses_anything_outside_the_snapshot() {
        const TARGET: &str = "1111111111111111";
        let temp = tempfile::tempdir().expect("temp dir");
        let root = temp.path().join("root");
        let installed = write_installed(&root, "Target", TARGET);
        let unscanned = temp.path().join("elsewhere");
        fs::create_dir_all(&unscanned).expect("create an unscanned directory");
        let inventory = Inventory::scan(&root);

        assert_eq!(
            inventory
                .lookup_by_path(&installed)
                .expect("the scanned location resolves")
                .id(),
            id(TARGET)
        );
        // Resolution matches the scan's, so an equivalent spelling of the
        // same directory names the same copy.
        assert_eq!(
            inventory
                .lookup_by_path(root.join(".").join(format!("Target_{TARGET}")))
                .expect("an equivalent spelling resolves")
                .id(),
            id(TARGET)
        );

        assert!(matches!(
            inventory.lookup_by_path(&unscanned),
            Err(LookupErr::PathNotInstalled { .. })
        ));
        assert!(matches!(
            inventory.lookup_by_path(temp.path().join("absent")),
            Err(LookupErr::ResolvePath { .. })
        ));
    }
}
