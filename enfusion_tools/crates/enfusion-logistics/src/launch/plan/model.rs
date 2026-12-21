//! enfusion-logistics - Launch plan model
//! ==========================================
//!
//! Typed roles, project provenance, add-on decisions, and preparation errors
//! describe the immutable evidence a caller needs to launch safely.

use super::*;
use crate::launch::engine_path::EnginePath;

/// Workshop revision selection for a launch.
#[derive(Clone, Debug, Default, Eq, PartialEq, serde::Serialize, serde::Deserialize)]
pub enum Acquire {
    /// Resolve installed content offline.
    #[default]
    Refuse,
    /// Update the project's Workshop dependencies in the game client's installation.
    #[cfg(feature = "workshop")]
    Update,
    /// Resolve these revisions for this launch, acquiring missing copies privately.
    #[cfg(feature = "workshop")]
    Exact(std::collections::BTreeMap<ModId, AddonVersion>),
}

#[cfg(feature = "workshop")]
impl Acquire {
    /// Parse the launch options shared by MCP and command-line callers.
    pub fn from_options(update: bool, versions: &[String]) -> Result<Self, String> {
        if versions.is_empty() {
            return Ok(if update { Self::Update } else { Self::Refuse });
        }
        if update {
            return Err("update_addons and addon_version cannot be combined".into());
        }
        let mut pins = std::collections::BTreeMap::new();
        for raw in versions {
            let (id, version) = raw.split_once('=').ok_or("expected GUID=VERSION")?;
            let id = id.parse::<ModId>().map_err(|err| err.to_string())?;
            let version = version
                .parse::<AddonVersion>()
                .map_err(|err| err.to_string())?;
            if pins.insert(id, version).is_some() {
                return Err(format!("more than one revision specified for {id}"));
            }
        }
        Ok(Self::Exact(pins))
    }
}

/// Where a planned add-on lives and how it got there.
#[derive(Clone, Copy, Debug, Eq, PartialEq, serde::Serialize)]
#[serde(rename_all = "snake_case")]
pub enum AddonProvenance {
    /// Satisfied by an implicit engine root. Never vendored, never
    /// emitted, never acquirable.
    BaseGame,
    /// Lives under the project's own root — left in place, live-editable.
    ProjectRoot,
    /// Lives in the store, with how it came to be there this call.
    Store(StoreDisposition),
    /// A bare `.gproj` in a source tree — its root is emitted as an
    /// additional `-addonsDir` entry instead of vendoring a live checkout.
    ExtraRoot,
    /// Lives in the folder `acquire` downloaded into, which the launch
    /// emits as its only add-on root in place of the store.
    Acquired,
}

/// One add-on a launch will load, with the evidence behind it.
#[derive(Clone, Debug, Eq, PartialEq, serde::Serialize)]
pub struct PlannedAddon {
    /// The add-on's GUID.
    pub id: ModId,
    /// Display name — a Workshop manifest's name, or the `.gproj` `ID`
    /// field, whichever the location carries. Absent when a bare `.gproj`
    /// declares no `ID`.
    pub name: Option<String>,
    /// Exact installed revision, when the location is a Workshop
    /// installation. Bare `.gproj` checkouts have no revision.
    pub version: Option<AddonVersion>,
    /// The add-on's own directory.
    pub path: PathBuf,
    /// The root the engine reaches it under (or the implicit root that
    /// satisfies it).
    pub root: PathBuf,
    /// Where it lives and how it got there.
    pub provenance: AddonProvenance,
}

/// The complete add-on contour of one launch.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct LaunchPlan {
    role: EngineRole,
    executable: PathBuf,
    working_dir: PathBuf,
    target: PlannedAddon,
    target_gproj: PathBuf,
    target_identity: GprojIdentity,
    resolved: Vec<PlannedAddon>,
    roots: Vec<PathBuf>,
    profile: LaunchProfile,
}

pub struct LaunchPlanParts {
    pub role: EngineRole,
    pub executable: PathBuf,
    pub working_dir: PathBuf,
    pub target: PlannedAddon,
    pub target_gproj: PathBuf,
    pub target_identity: GprojIdentity,
    pub resolved: Vec<PlannedAddon>,
    pub roots: Vec<PathBuf>,
    pub profile: LaunchProfile,
}

impl LaunchPlanParts {
    pub fn into_plan(self) -> LaunchPlan {
        LaunchPlan {
            role: self.role,
            executable: self.executable,
            working_dir: self.working_dir,
            target: self.target,
            target_gproj: self.target_gproj,
            target_identity: self.target_identity,
            resolved: self.resolved,
            roots: self.roots,
            profile: self.profile,
        }
    }
}

/// The profile directory a plan was resolved for.
///
/// Carried on the plan rather than chosen at launch time because the
/// profile participates in resolution: the engine searches
/// `<profile>/addons` on its own, so which profile a launch will use
/// changes which add-ons the engine can see. A plan resolved against one
/// profile and launched into another would search a different add-on
/// space than the one this crate proved — recording the profile here is
/// what makes that mismatch unrepresentable for a launcher that reads
/// the profile back off the plan.
#[derive(Clone, Debug, Eq, Hash, PartialEq)]
pub enum LaunchProfile {
    /// The engine's own default profile directory for the role's
    /// product. Resolution derives the game client's implicit
    /// profile-addons root from it; which directory it is on this
    /// machine is the engine's business, not the plan's.
    EngineDefault,
    /// An explicit `-profile` directory. Its `addons` subdirectory, when
    /// present, was an implicit root during resolution; a fresh scratch
    /// directory contributes nothing and constrains nothing.
    Directory(PathBuf),
}

impl LaunchPlan {
    /// The role this plan was prepared for.
    #[must_use]
    pub const fn role(&self) -> EngineRole {
        self.role
    }

    /// The resolved executable for the role.
    ///
    /// Resolution proves the binary is installed, not that it is
    /// launch-qualified; which executables have live launch evidence is
    /// the launch backend's policy.
    #[must_use]
    pub fn executable(&self) -> &Path {
        &self.executable
    }

    /// The working directory the process must run with — the role's own
    /// installation directory, so the engine resolves `./addons` there.
    #[must_use]
    pub fn working_dir(&self) -> &Path {
        &self.working_dir
    }

    /// The target project, as a planned add-on.
    #[must_use]
    pub const fn target(&self) -> &PlannedAddon {
        &self.target
    }

    /// Canonical `.gproj` the target was resolved to.
    #[must_use]
    pub fn target_gproj(&self) -> &Path {
        &self.target_gproj
    }

    /// The target's parsed `.gproj` identity.
    #[must_use]
    pub const fn target_identity(&self) -> &GprojIdentity {
        &self.target_identity
    }

    /// Every dependency the graph resolved, with name, revision, and
    /// provenance — enough to build named Workbench add-on roots or a
    /// dedicated configuration without touching the filesystem again.
    #[must_use]
    pub fn resolved(&self) -> &[PlannedAddon] {
        &self.resolved
    }

    /// The exact Workshop revisions selected for this launch.
    #[must_use]
    pub fn addon_versions(&self) -> std::collections::BTreeMap<ModId, AddonVersion> {
        std::iter::once(&self.target)
            .chain(&self.resolved)
            .filter_map(|addon| addon.version.clone().map(|version| (addon.id, version)))
            .collect()
    }

    /// The ordered `-addonsDir` roots: the project's root when it has
    /// one, the selected Workshop roots, then any dev tree that provided a dependency.
    #[must_use]
    pub fn roots(&self) -> &[PathBuf] {
        &self.roots
    }

    /// The profile this plan was resolved for. A launcher reads the
    /// `-profile` decision from here rather than choosing one, so a
    /// launch cannot search a different add-on space than the plan
    /// proved.
    #[must_use]
    pub const fn profile(&self) -> &LaunchProfile {
        &self.profile
    }

    /// The single comma-joined `-addonsDir` value. Safe to join because
    /// every root was checked for the delimiter before the plan existed.
    /// Canonical identity stays on the plan; argv receives each root's
    /// losslessly equivalent plain spelling.
    #[must_use]
    pub fn addons_dir_argument(&self) -> String {
        self.roots
            .iter()
            .map(|root| EnginePath::plain(root))
            .collect::<Vec<_>>()
            .join(",")
    }

    pub(crate) fn game_addons_argument(&self, helper: Option<ModId>) -> String {
        let target = self.target.id;
        helper.map_or_else(|| target.to_string(), |id| format!("{target},{id}"))
    }

    /// Whether the launch loads an add-on left in place in a source tree, whose files can change
    /// after its resource database was written.
    #[must_use]
    pub fn loads_checkout(&self) -> bool {
        std::iter::once(&self.target)
            .chain(&self.resolved)
            .any(|addon| {
                matches!(
                    addon.provenance,
                    AddonProvenance::ProjectRoot | AddonProvenance::ExtraRoot
                )
            })
    }
}
/// Why a launch's add-on contour could not be settled.
#[derive(Debug, Error)]
pub enum PrepareErr {
    /// A Workshop revision could not be selected or acquired for this project.
    #[cfg(feature = "workshop")]
    #[error("{0}")]
    Revision(String),
    /// The role's binary could not be resolved.
    #[error(transparent)]
    Install(#[from] InstallErr),
    /// An explicit profile directory was given as a relative path, which
    /// this crate cannot resolve on the launch's behalf: the engine will
    /// interpret it against a working directory this crate does not
    /// choose.
    #[error(
        "the profile directory {} is relative; pass an absolute path so the plan and the \
         engine agree on where it is",
        path.display()
    )]
    ProfileNotAbsolute {
        /// The relative path as it was given.
        path: PathBuf,
    },
    /// An explicit dedicated-server executable cannot anchor a launch.
    #[error("the dedicated-server executable '{}' {reason}", path.display())]
    ServerUnusable {
        /// The executable as it was given.
        path: PathBuf,
        /// Which requirement it fails.
        reason: &'static str,
        /// The filesystem failure, when one caused it.
        #[source]
        source: Option<std::io::Error>,
    },
    /// An explicit add-on folder is not one `acquire` downloaded into.
    #[error(
        "'{}' cannot be the add-on folder: {reason}; pass the directory given to \
         `reforger-quartermaster acquire --target`",
        path.display()
    )]
    AcquiredUnusable {
        /// The folder as it was given.
        path: PathBuf,
        /// Which requirement it fails.
        reason: &'static str,
        /// The filesystem failure, when one caused it.
        #[source]
        source: Option<std::io::Error>,
    },
    /// The project reference could not be resolved.
    #[error(transparent)]
    Project(#[from] ProjectErr),
    /// The store could not vendor a dependency.
    #[error(transparent)]
    Store(#[from] StoreErr),
    /// The dependency graph does not resolve; the launch would load with
    /// parts of it silently missing.
    #[error(
        "the project's dependency graph does not resolve: {findings:?} (searched {})",
        roots_searched.iter().map(|root| root.display().to_string()).collect::<Vec<_>>().join(", ")
    )]
    Unresolved {
        /// Every reason the graph cannot be trusted, named at once.
        findings: Vec<DependencyFinding>,
        /// Every root the resolution searched.
        roots_searched: Vec<PathBuf>,
    },
    /// An emitted root cannot survive the `-addonsDir` encoding.
    #[error(
        "add-on root '{}' cannot be passed to the engine: {reason}. `-addonsDir` is one \
         comma-delimited argument, so this would be read as a different path than it names",
        root.display()
    )]
    RootNotEmittable {
        /// Root that failed the check.
        root: PathBuf,
        /// Which encoding rule it breaks.
        reason: &'static str,
    },
}
