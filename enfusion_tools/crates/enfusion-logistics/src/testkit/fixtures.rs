//! enfusion-logistics - Live-test fixture projects
//! ===============================================
//!
//! The vendored `tests/fixture-addons/` tree and the guards that install a
//! throwaway copy of it. Every live suite in the workspace launches against a
//! scratch copy, never against the checked-in tree: Workbench writes resource
//! databases and settings beside the project it opens. That rule is the
//! reason this module exists in the launcher — when the tree alone was
//! duplicated between crates, the files survived the copy but the rule did
//! not, and the second suite launched against its checkout until the engine's
//! droppings gave it away.
//!
//! Two guards, because live suites need two layouts. [`InstalledFixture`]
//! fills one caller-owned addons root with every fixture project, which is
//! what a suite that passes that root on `-addonsDir` needs.
//! [`ScratchFixture`] owns a unique temporary root holding the launch target
//! and only the companions that launch needs, which is what a suite
//! launching one project per test case needs.
//!
//! The module sits behind the `testkit` feature so the fixture tree stays
//! out of ordinary builds while remaining one library surface for every
//! consumer: this crate's own live suite, `enfusion-workbench-client` (which
//! re-exports it as `fixtures` for its NET-API probes), and the MCP server
//! suites above it. Shared launch fixtures live here. A downstream suite may
//! overlay domain-owned resources into its disposable copy before launch;
//! editor fixtures, for example, remain beside their editor implementations.
//!
//! Nothing here observes the engine. Installing a fixture proves only that
//! the copy landed; every claim about what Workbench does with it belongs to
//! a live campaign and its ledger entry.

use std::{
    path::{MAIN_SEPARATOR_STR, Path, PathBuf},
    sync::atomic::{AtomicU64, Ordering},
};

/// Project ID of the fixture project the live Workbench opens.
pub const CORE_PROJECT_ID: &str = "DuctFixtureCore";

/// Project ID of the present-but-unloaded prefab fixture addon.
pub const ASSETS_PROJECT_ID: &str = "DuctFixtureAssets";

/// Project ID of the fixture addon carrying a deliberate compile error.
pub const BROKEN_PROJECT_ID: &str = "DuctFixtureBroken";

/// Project ID of the fixture addon that holds missions to enumerate.
///
/// Every other fixture project holds none, which is what makes them the
/// `no_missions_to_select` case. This one exists so a caller can drive the
/// other two branches of mission auto-selection.
pub const MISSIONS_PROJECT_ID: &str = "DuctFixtureMissions";

/// Every fixture project, in install order.
pub const ALL_PROJECT_IDS: [&str; 4] = [
    CORE_PROJECT_ID,
    ASSETS_PROJECT_ID,
    BROKEN_PROJECT_ID,
    MISSIONS_PROJECT_ID,
];

/// Addon GUID of [`ASSETS_PROJECT_ID`], from its `.gproj`.
///
/// Most campaigns leave this addon unloaded on purpose — that is the
/// point of the fixture. Pass it on `-addons` only when a probe needs a
/// **loaded** prefab resource, as the issue-91 resource-contract probe
/// does; it depends on `DuctFixtureCore`, so loading it loads both.
pub const ASSETS_ADDON_GUID: &str = "48026598C27F915E";

/// Fixture projects [`ASSETS_PROJECT_ID`] declares that live in this tree.
///
/// Its `.gproj` also names the base-game GUID `58D0FB3206B6F859`, which the
/// installation supplies rather than the fixture root. Launching the assets
/// addon needs every entry here present in the same addons root, or the
/// launch fails its add-on dependency resolution.
pub const ASSETS_DEPENDENCIES: [&str; 1] = [CORE_PROJECT_ID];

/// Addon GUID of [`MISSIONS_PROJECT_ID`], from its `.gproj`.
pub const MISSIONS_ADDON_GUID: &str = "02D18D8BA93F3771";

/// Fixture projects [`MISSIONS_PROJECT_ID`] declares that live in this tree.
///
/// Its `.gproj` declares [`ASSETS_PROJECT_ID`], which in turn depends on
/// [`CORE_PROJECT_ID`], so both have to be in the same addons root for the
/// project to resolve. The missions themselves name a base-game world, not
/// one from this tree; see the fixture README for why.
pub const MISSIONS_DEPENDENCIES: [&str; 2] = [CORE_PROJECT_ID, ASSETS_PROJECT_ID];

/// The two missions [`MISSIONS_PROJECT_ID`] ships, relative to the project
/// directory and in the order `enumerate_missions` sorts them.
///
/// Two is the point: auto-selection demands exactly one, so the project as
/// vendored drives the ambiguity refusal and names both of these as
/// candidates. Remove one from a scratch copy to drive the single-mission
/// branch instead — both name the same world, so either survivor launches.
pub const MISSION_RELS: [&str; 2] = ["Missions/DTF_Alpha.conf", "Missions/DTF_Bravo.conf"];

/// Fixture script, relative to the core addon directory — the form
/// `OpenResource` accepts.
pub const CORE_SCRIPT_REL: &str = "Scripts/Game/DTF_Types.c";

/// Child prefab, relative to the assets addon directory — also the
/// resource-name suffix after the `{GUID}` prefix.
pub const PREFAB_CHILD_REL: &str = "Prefabs/Fixtures/DTF_MarkerChild.et";

/// Base prefab [`PREFAB_CHILD_REL`] inherits, relative to the assets addon
/// directory. The inheritance is why the child and tree endpoints have real
/// structure to answer with.
pub const PREFAB_BASE_REL: &str = "Prefabs/Fixtures/DTF_MarkerBase.et";

/// Folder holding every fixture prefab, relative to the assets addon
/// directory — the search root prefab-locate calls address.
pub const PREFAB_FOLDER_REL: &str = "Prefabs";

/// Resource GUID of `DTF_MarkerChild.et`, from its checked-in `.meta` —
/// the `{GUID}path` form of [`PREFAB_CHILD_REL`].
pub const PREFAB_CHILD_GUID: &str = "B061EA33C97C515B";

/// Resource GUID of `DTF_MarkerBase.et`, from its checked-in `.meta`.
pub const PREFAB_BASE_GUID: &str = "F209D4AEB2E93C50";

/// Fixture `.conf`, relative to the core addon directory.
///
/// Ships **without** a `.meta` on purpose: `CONFResourceClass` coverage needs a
/// resource the probe registers live, so the engine authors the metadata
/// (see `tests/fixture-addons/README.md`).
pub const CORE_CONFIG_REL: &str = "Configs/DTF_FixtureConfig.conf";

/// Minimal world, relative to the assets addon directory.
///
/// This is the Save As live-probe target (`enfusion-workbench-client`'s
/// `docs/workbench-save-quit/`, correction C8) and this crate's world-load
/// driver target.
pub const SAVE_TARGET_WORLD_REL: &str = "Worlds/DTF_SaveTarget.ent";

/// Resource GUID of [`SAVE_TARGET_WORLD_REL`], from its engine-authored
/// `.meta`. It is checked in, so the engine indexes it during the launch
/// scan and the value is stable across runs and machines.
pub const SAVE_TARGET_WORLD_GUID: &str = "7E023E9F4E689B8D";

/// Particle effect, relative to the assets addon directory — the Particle
/// Editor `.ptc` open-state qualification target.
pub const PARTICLE_BOUNDARY_REL: &str = "Particles/RainbowVeil/RV_BoundaryGlints.ptc";

/// Resource GUID of [`PARTICLE_BOUNDARY_REL`], from its checked-in `.meta`.
pub const PARTICLE_BOUNDARY_GUID: &str = "F25571FF8F6B2501";

/// Texture fixtures, relative to the core addon directory.
///
/// All three are 4×4 PNGs shipped **without** `.meta`, like [`CORE_CONFIG_REL`]: the
/// export probes register them live so the engine authors the metadata
/// and the run can read back what import type it chose.
///
/// The suffixes are the point of the pair. Build 24548213's
/// `TextureImportTool.c` adds `_bn` and `_ti` classifications that steer
/// `ExportTextureResource`'s auto-fix, so the probe needs one of each
/// plus an unsuffixed control (issue #90).
pub const CORE_TEXTURE_REL: &str = "Textures/DTF_Fixture.png";
/// `_bn`-suffixed texture fixture — see [`CORE_TEXTURE_REL`].
pub const CORE_TEXTURE_BN_REL: &str = "Textures/DTF_Fixture_bn.png";
/// `_ti`-suffixed texture fixture — see [`CORE_TEXTURE_REL`].
pub const CORE_TEXTURE_TI_REL: &str = "Textures/DTF_Fixture_ti.png";

/// Hand-authored `MatPBRBasic` material, relative to the core addon
/// directory. Ships **without** a `.meta`, like the other write fixtures.
///
/// Exists because `BlendMode`, `Cull`, `GlobalMCRMode`, and
/// `CamoBlendMode` (issue #86) live only on `EMATResourceClass`, and
/// `GetResourceInfo` cannot reach a packed base-game material — it
/// resolves through loose `.meta` files, which a `.pak` build has none of.
/// The values are generic and the file is original; it is modelled on the
/// `.emat` container format, not copied from shipped content.
pub const CORE_MATERIAL_REL: &str = "Materials/DTF_FixtureMaterial.emat";

/// Hand-authored `MatPBRMulti` material, relative to the core addon
/// directory. Also ships without a `.meta`.
///
/// `MatPBRBasic` does not define `GlobalMCRMode` or `CamoBlendMode`, and
/// the expanded dump emits a class's full member set — so reaching those
/// two fields needs a different shader class, not a different value.
/// `MatPBRMulti` is the multi-layer class the base game uses for
/// camo-capable uniforms (issue #86).
pub const CORE_MATERIAL_MULTI_REL: &str = "Materials/DTF_FixtureMaterialMulti.emat";

/// Hand-authored `MatPBRCamo` material, relative to the core addon
/// directory. Also ships without a `.meta`.
///
/// The third shader class the issue-86 sweep needs: `CamoBlendMode` is a
/// member of neither `MatPBRBasic` nor `MatPBRMulti`. `MatPBRCamo` was
/// found by enumerating the shader classes actually used across the base
/// game's `.emat` corpus.
pub const CORE_MATERIAL_CAMO_REL: &str = "Materials/DTF_FixtureMaterialCamo.emat";

/// Distinguishes concurrent scratch roots within one test binary.
static NEXT_SCRATCH_SERIAL: AtomicU64 = AtomicU64::new(1);

/// Absolute paths of the fixture copy installed under a scratch addons
/// root.
///
/// `Clone` because it is only paths: the caller owns the root's
/// lifecycle, and nothing here cleans up on drop.
#[derive(Clone, Debug)]
pub struct InstalledFixture {
    pub core_dir: PathBuf,
    pub core_gproj: PathBuf,
    pub core_script: PathBuf,
    pub core_config: PathBuf,
    pub core_texture: PathBuf,
    pub core_texture_bn: PathBuf,
    pub core_texture_ti: PathBuf,
    pub core_material: PathBuf,
    pub core_material_multi: PathBuf,
    pub core_material_camo: PathBuf,
    pub assets_dir: PathBuf,
    pub prefab_base: PathBuf,
    pub prefab_child: PathBuf,
    pub save_target_world: PathBuf,
    pub particle_boundary: PathBuf,
}

impl InstalledFixture {
    /// Copy every vendored fixture addon into `addons_root`, creating it
    /// if needed. The checked-in `tests/fixture-addons/` tree is the
    /// source of truth; the copy is a plain overwrite, no manifest —
    /// scratch roots are per-run and disposable.
    ///
    /// # Errors
    ///
    /// Returns the underlying [`std::io::Error`] when the vendored tree
    /// cannot be read or the destination cannot be written.
    pub fn install(addons_root: &Path) -> std::io::Result<Self> {
        for addon in ALL_PROJECT_IDS {
            copy_dir(&vendored_root().join(addon), &addons_root.join(addon))?;
        }
        let core_dir = addons_root.join(CORE_PROJECT_ID);
        let assets_dir = addons_root.join(ASSETS_PROJECT_ID);
        Ok(Self {
            core_gproj: core_dir.join(format!("{CORE_PROJECT_ID}.gproj")),
            core_script: core_dir.join(project_relative(CORE_SCRIPT_REL)),
            core_config: core_dir.join(project_relative(CORE_CONFIG_REL)),
            core_texture: core_dir.join(project_relative(CORE_TEXTURE_REL)),
            core_texture_bn: core_dir.join(project_relative(CORE_TEXTURE_BN_REL)),
            core_texture_ti: core_dir.join(project_relative(CORE_TEXTURE_TI_REL)),
            core_material: core_dir.join(project_relative(CORE_MATERIAL_REL)),
            core_material_multi: core_dir.join(project_relative(CORE_MATERIAL_MULTI_REL)),
            core_material_camo: core_dir.join(project_relative(CORE_MATERIAL_CAMO_REL)),
            prefab_base: assets_dir.join(project_relative(PREFAB_BASE_REL)),
            prefab_child: assets_dir.join(project_relative(PREFAB_CHILD_REL)),
            save_target_world: assets_dir.join(project_relative(SAVE_TARGET_WORLD_REL)),
            particle_boundary: assets_dir.join(project_relative(PARTICLE_BOUNDARY_REL)),
            core_dir,
            assets_dir,
        })
    }
}

/// One temporary addons root holding a copy of the launch target and
/// nothing it did not ask for, removed when the guard drops.
///
/// The root name carries the caller's label, the process ID, and a serial,
/// so concurrent test cases in one binary and concurrent binaries on one
/// host never share a copy. Cleanup on drop is best effort: a panicked
/// run's leftovers are the price of not deleting a directory a live
/// Workbench may still hold open.
///
/// The launch preview puts the project's parent directory on the add-on
/// search path, so every project in this root is a project the launch will
/// scan. That is why companions are named explicitly rather than installed
/// wholesale: a root holds exactly what its case intends the launch to see.
pub struct ScratchFixture {
    root: PathBuf,
    project_id: String,
    project_dir: PathBuf,
    gproj: PathBuf,
}

impl ScratchFixture {
    /// Install one fixture project under a unique temporary root.
    ///
    /// `label` names the caller in the directory name so a leftover root
    /// identifies the test that produced it. The returned `.gproj` path is
    /// canonicalized, which is the form the server registers projects
    /// under.
    ///
    /// # Errors
    ///
    /// Returns the underlying [`std::io::Error`] when the vendored tree
    /// cannot be copied or the installed `.gproj` cannot be canonicalized.
    /// A failed construction removes its partial scratch root first; if
    /// that cleanup also fails, the returned error names the root and both
    /// failures.
    pub fn install(label: &str, project_id: &str) -> std::io::Result<Self> {
        Self::install_with_companions(label, project_id, &[])
    }

    /// Install a launch target alongside the companion projects that launch
    /// needs.
    ///
    /// A companion is any project the launch must be able to see but is not
    /// itself the target: a declared dependency the engine has to resolve
    /// ([`ASSETS_DEPENDENCIES`]), or an add-on a case wants scanned rather
    /// than loaded. Both shapes come from the same root because the engine
    /// reaches them the same way — through the target's parent directory on
    /// the add-on search path.
    ///
    /// # Errors
    ///
    /// Returns the underlying [`std::io::Error`] when the vendored tree
    /// cannot be copied or the installed `.gproj` cannot be canonicalized.
    /// Partial roots are removed before the error returns; a cleanup
    /// failure instead reports the root and both failures.
    pub fn install_with_companions(
        label: &str,
        project_id: &str,
        companions: &[&str],
    ) -> std::io::Result<Self> {
        let serial = NEXT_SCRATCH_SERIAL.fetch_add(1, Ordering::Relaxed);
        let root = std::env::temp_dir().join(format!(
            "duct-fixture-{label}-{project_id}-{}-{serial}",
            std::process::id()
        ));
        let _ = std::fs::remove_dir_all(&root);
        let project_dir = root.join(project_id);
        let install = copy_dir(&vendored_root().join(project_id), &project_dir).and_then(|()| {
            for companion in companions {
                if *companion == project_id {
                    continue;
                }
                copy_dir(&vendored_root().join(companion), &root.join(companion))?;
            }
            std::fs::canonicalize(project_dir.join(format!("{project_id}.gproj")))
        });
        let gproj = match install {
            Ok(gproj) => gproj,
            Err(source) => match std::fs::remove_dir_all(&root) {
                Ok(()) => return Err(source),
                Err(cleanup) if cleanup.kind() == std::io::ErrorKind::NotFound => {
                    return Err(source);
                }
                Err(cleanup) => {
                    return Err(std::io::Error::new(
                        cleanup.kind(),
                        format!(
                            "fixture installation failed ({source}); removing partial root \
                                 '{}' also failed: {cleanup}",
                            root.display()
                        ),
                    ));
                }
            },
        };
        Ok(Self {
            root,
            project_id: project_id.to_string(),
            project_dir,
            gproj,
        })
    }

    /// Absolute path of a file inside the installed target project,
    /// addressed by its forward-slash path relative to the project
    /// directory.
    #[must_use]
    pub fn project_file(&self, relative: &str) -> PathBuf {
        self.project_dir.join(project_relative(relative))
    }

    /// Temporary addons root containing the project directory.
    #[must_use]
    pub fn addons_root(&self) -> &Path {
        &self.root
    }

    /// Directory of the installed project copy.
    #[must_use]
    pub fn project_dir(&self) -> &Path {
        &self.project_dir
    }

    /// Project ID of the installed copy.
    #[must_use]
    pub fn project_id(&self) -> &str {
        &self.project_id
    }

    /// Canonical `.gproj` path to launch.
    #[must_use]
    pub fn gproj(&self) -> &Path {
        &self.gproj
    }

    /// Canonical `.gproj` path as the string the tool surface accepts.
    #[must_use]
    pub fn gproj_argument(&self) -> String {
        self.gproj.to_string_lossy().into_owned()
    }
}

impl Drop for ScratchFixture {
    fn drop(&mut self) {
        let _ = std::fs::remove_dir_all(&self.root);
    }
}

/// Absolute path of a checked-in fixture file, addressed by project ID
/// and forward-slash relative path.
///
/// For read-only pristine checks: a campaign that edits its scratch copy
/// proves afterwards that the vendored tree never changed. Deliberately a
/// file address rather than the tree root — nothing outside this module
/// gets a directory it could be tempted to launch against.
#[must_use]
pub fn vendored_file(project_id: &str, relative: &str) -> PathBuf {
    vendored_root()
        .join(project_id)
        .join(project_relative(relative))
}

/// A forward-slash fixture path in this platform's separator form.
fn project_relative(relative: &str) -> PathBuf {
    PathBuf::from(relative.replace('/', MAIN_SEPARATOR_STR))
}

fn vendored_root() -> PathBuf {
    Path::new(env!("CARGO_MANIFEST_DIR")).join("tests/fixture-addons")
}

fn copy_dir(source: &Path, dest: &Path) -> std::io::Result<()> {
    std::fs::create_dir_all(dest)?;
    for entry in std::fs::read_dir(source)? {
        let entry = entry?;
        let target = dest.join(entry.file_name());
        if entry.file_type()?.is_dir() {
            copy_dir(&entry.path(), &target)?;
        } else {
            std::fs::copy(entry.path(), &target)?;
        }
    }
    Ok(())
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    clippy::panic,
    reason = "fixture tests use fail-fast extraction and contextual panic messages as their test oracles"
)]
mod tests {
    use std::collections::BTreeSet;

    use super::{
        ALL_PROJECT_IDS, ASSETS_ADDON_GUID, ASSETS_DEPENDENCIES, ASSETS_PROJECT_ID,
        CORE_PROJECT_ID, MAIN_SEPARATOR_STR, MISSION_RELS, MISSIONS_ADDON_GUID,
        MISSIONS_PROJECT_ID, PARTICLE_BOUNDARY_GUID, PREFAB_BASE_GUID, PREFAB_CHILD_GUID,
        SAVE_TARGET_WORLD_GUID, ScratchFixture, vendored_file, vendored_root,
    };

    /// The GUID constants are addresses other suites hand to the engine, so
    /// they have to match the `.meta` and `.gproj` files actually checked in
    /// rather than a value that was true when they were written.
    #[test]
    fn every_declared_guid_matches_the_vendored_file_it_names() {
        for (project, relative, guid) in [
            (
                ASSETS_PROJECT_ID,
                "Prefabs/Fixtures/DTF_MarkerChild.et.meta",
                PREFAB_CHILD_GUID,
            ),
            (
                ASSETS_PROJECT_ID,
                "Prefabs/Fixtures/DTF_MarkerBase.et.meta",
                PREFAB_BASE_GUID,
            ),
            (
                ASSETS_PROJECT_ID,
                "Worlds/DTF_SaveTarget.ent.meta",
                SAVE_TARGET_WORLD_GUID,
            ),
            (
                ASSETS_PROJECT_ID,
                "Particles/RainbowVeil/RV_BoundaryGlints.ptc.meta",
                PARTICLE_BOUNDARY_GUID,
            ),
        ] {
            let path = vendored_file(project, relative);
            let text = std::fs::read_to_string(&path)
                .unwrap_or_else(|source| panic!("read {}: {source}", path.display()));
            assert!(
                text.contains(&format!("{{{guid}}}")),
                "{} does not carry the declared GUID {guid}",
                path.display()
            );
        }
    }

    /// An addon GUID is how a launch names the project on `-addons` and how
    /// a mission reference is braced, so a constant that drifted from the
    /// `.gproj` would misaddress the project rather than fail loudly.
    #[test]
    fn every_declared_addon_guid_matches_its_vendored_gproj() {
        for (project, guid) in [
            (ASSETS_PROJECT_ID, ASSETS_ADDON_GUID),
            (MISSIONS_PROJECT_ID, MISSIONS_ADDON_GUID),
        ] {
            let path = vendored_root()
                .join(project)
                .join(format!("{project}.gproj"));
            let text = std::fs::read_to_string(&path)
                .unwrap_or_else(|source| panic!("read {}: {source}", path.display()));
            assert!(
                text.contains(&format!("GUID \"{guid}\"")),
                "{} does not declare the GUID {guid} this crate exports",
                path.display()
            );
        }
    }

    /// `MISSION_RELS` is the candidate list callers assert against, so it has
    /// to be what the scanner actually returns rather than what was vendored
    /// when it was written. Adding or renaming a mission fails here; refresh
    /// the constant to match.
    #[test]
    fn the_declared_missions_are_exactly_what_the_scanner_enumerates() {
        let project = vendored_root().join(MISSIONS_PROJECT_ID);
        let found =
            crate::enumerate_missions(&project).expect("enumerate the vendored fixture missions");
        let found = found
            .iter()
            .map(|path| path.to_string_lossy().replace(MAIN_SEPARATOR_STR, "/"))
            .collect::<Vec<_>>();
        assert_eq!(
            found, MISSION_RELS,
            "the vendored missions drifted from MISSION_RELS"
        );
    }

    /// A companion list naming a project that is not vendored would fail a
    /// live launch as an add-on resolution error, far from its cause.
    #[test]
    fn every_named_fixture_project_is_vendored() {
        for project in ALL_PROJECT_IDS
            .iter()
            .chain(ASSETS_DEPENDENCIES.iter())
            .copied()
        {
            let gproj = vendored_root()
                .join(project)
                .join(format!("{project}.gproj"));
            assert!(
                gproj.is_file(),
                "fixture project {project} is named but not vendored at {}",
                gproj.display()
            );
        }
    }

    /// Installing is pure filesystem work, so it is checked here rather than
    /// left for a live run to discover.
    #[test]
    fn a_scratch_install_carries_the_target_and_only_its_companions() {
        let fixture = ScratchFixture::install_with_companions(
            "fixtures-unit",
            ASSETS_PROJECT_ID,
            &ASSETS_DEPENDENCIES,
        )
        .expect("install the assets fixture with its declared companions");

        assert!(fixture.gproj().is_file(), "the target .gproj is installed");
        assert_eq!(fixture.project_id(), ASSETS_PROJECT_ID);
        assert!(
            fixture
                .project_file("Prefabs/Fixtures/DTF_MarkerChild.et")
                .is_file(),
            "a project-relative path resolves inside the copy"
        );
        assert!(
            fixture.addons_root().join(CORE_PROJECT_ID).is_dir(),
            "the declared companion is installed beside the target"
        );
        assert!(
            !fixture.addons_root().join("DuctFixtureBroken").is_dir(),
            "a project that was not asked for stays out of the root"
        );

        let root = fixture.addons_root().to_path_buf();
        drop(fixture);
        assert!(!root.exists(), "the guard removes its root on drop");
    }

    #[test]
    fn a_failed_scratch_install_removes_the_partially_copied_root() {
        let label = "missing-companion";
        let prefix = format!(
            "duct-fixture-{label}-{ASSETS_PROJECT_ID}-{}-",
            std::process::id()
        );
        let matching_roots = || {
            let mut roots = BTreeSet::new();
            for entry in std::fs::read_dir(std::env::temp_dir()).expect("read the temp root") {
                let entry = entry.expect("read a temp entry");
                if entry.file_name().to_string_lossy().starts_with(&prefix) {
                    roots.insert(entry.path());
                }
            }
            roots
        };
        let before = matching_roots();

        let Err(error) = ScratchFixture::install_with_companions(
            label,
            ASSETS_PROJECT_ID,
            &["DuctFixtureDoesNotExist"],
        ) else {
            panic!("a missing companion must refuse the install");
        };
        assert_eq!(error.kind(), std::io::ErrorKind::NotFound);
        assert_eq!(
            matching_roots(),
            before,
            "a constructor failure leaves no new partial scratch root"
        );
    }
}
