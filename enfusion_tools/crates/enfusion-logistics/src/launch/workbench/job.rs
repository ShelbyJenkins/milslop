//! enfusion-logistics - Finite Workbench jobs
//! ==========================================
//!
//! Headless Workbench launches that run to completion and settle on an
//! **exit code**, not a log-parsed readiness — a different supervision
//! shape from the sessions, which is why they are different types
//! rather than a session flag. `-wbsilent` belongs to the job by
//! construction; an interactive session cannot spell it.
//!
//! Evidence: `LAUNCH_ARGS.md` §3a records the validate and build-data
//! recipes live against Workbench 1.7.0.54, including the validate
//! exit-code contract — native `0` for a compiling project, native `-1`
//! (Windows `4294967295`) for `PROJECT_COMPILE_FAILED` with the
//! diagnostic written to `script.log`. A nonzero exit that is *not*
//! the compile code is reported as what it is rather than guessed into
//! one.
//!
//! The remaining module jobs — pack, publish, localization build,
//! navmesh — exist as CLI-available surface with wiki-recorded
//! spellings; each doc states its own live status. Two are permanently
//! argv-and-static-tests only: **publish**, because a live publish is a
//! public, irreversible Workshop mutation no test may perform, and
//! **localization build**, until the fixture carries a `.st` to build
//! from. Their reports classify the exit no further than zero/nonzero,
//! because no exit-code contract has been captured for them.

use std::{
    ffi::OsString,
    num::NonZeroU32,
    path::{Path, PathBuf},
    process::{Command, Stdio},
    time::{Duration, Instant},
};

use crate::{EngineRole, LaunchPlan, LaunchProfile};

use crate::launch::{
    arguments::{
        value::ListName,
        workbench::{self as wb, localization_editor, navmesh_generator_main, resource_manager},
    },
    engine_path::EnginePath,
    error::{LaunchErr, PreflightErr, ReadinessErr},
    outcome::ProcessState,
    readiness::ReadinessTimeout,
    runtime::supervise::{
        LaunchId, Supervised, cleanup_readiness_failure, ensure_machine, ensure_plan_role,
        ensure_profile_free, ensure_qualified, readiness_state,
    },
};

/// How often a job re-checks for exit.
const JOB_POLL_INTERVAL: Duration = Duration::from_millis(500);

/// A validate run compiles the project's scripts; measured well under a
/// minute warm, budgeted far above it for cold resource-database
/// rebuilds.
const VALIDATE_BUDGET: ReadinessTimeout = match ReadinessTimeout::new(Duration::from_secs(300)) {
    Ok(budget) => budget,
    Err(_) => panic!("the default budget sits inside the floor and ceiling"),
};

/// A data build walks and packs the project's resources; the ceiling is
/// the honest default for an unmeasured cold case.
const BUILD_BUDGET: ReadinessTimeout = match ReadinessTimeout::new(Duration::from_secs(600)) {
    Ok(budget) => budget,
    Err(_) => panic!("the default budget sits inside the floor and ceiling"),
};

/// What a finished validate run reports.
#[derive(Debug)]
pub struct ValidateReport {
    pub pid: NonZeroU32,
    /// The launch-id token the job's argv carried.
    pub launch_id: String,
    /// The exit code, exactly as the process reported it.
    pub exit_code: Option<i32>,
    /// The verdict the exit code supports.
    pub verdict: ValidateVerdict,
    /// Elapsed time from spawn to exit.
    pub waited: Duration,
}

/// What a validate exit code means, per the §3a contract.
#[derive(Clone, Debug, Eq, PartialEq)]
pub enum ValidateVerdict {
    /// Native exit `0`: the project's scripts compiled.
    Compiled,
    /// Native exit `-1`: `PROJECT_COMPILE_FAILED`. The diagnostic lands
    /// in the profile's `script.log`, named here when it exists.
    CompileFailed { script_log: Option<PathBuf> },
    /// Any other nonzero exit — a real failure, but *not* proven to be
    /// a compile failure, and not reported as one.
    Failed { code: Option<i32> },
}

/// The headless script-validation job (`-wbsilent -wbModule=ScriptEditor
/// -validate`).
#[derive(Debug)]
pub struct ValidateJob<'plan> {
    plan: &'plan LaunchPlan,
    config: ListName,
    budget: ReadinessTimeout,
}

impl<'plan> ValidateJob<'plan> {
    /// Accept a Workbench plan in an explicit profile.
    ///
    /// The explicit profile is required because the job writes its
    /// resource-database cache into the profile on project init
    /// (§3a) — pointing that at the interactive default profile would
    /// let a validation run mutate state a real session depends on.
    #[expect(
        clippy::expect_used,
        reason = "the literal PC configuration name satisfies ListName's nonempty, comma, whitespace, and control-character invariants"
    )]
    pub fn new(plan: &'plan LaunchPlan) -> Result<Self, PreflightErr> {
        ensure_workbench_job_plan(plan)?;
        Ok(Self {
            plan,
            config: ListName::parse("-gprojConfig", "PC").expect("the PC config name is valid"),
            budget: VALIDATE_BUDGET,
        })
    }

    /// Replace the default `PC` script configuration.
    #[must_use]
    pub fn with_config(mut self, config: ListName) -> Self {
        self.config = config;
        self
    }

    /// Replace the default budget.
    #[must_use]
    pub const fn with_budget(mut self, budget: ReadinessTimeout) -> Self {
        self.budget = budget;
        self
    }

    /// Run the job to its exit and classify the exit code.
    pub fn run(&self) -> Result<ValidateReport, LaunchErr> {
        let profile = workbench_job_profile(self.plan)?;
        let mut args = job_base_args(self.plan, profile)?;
        let launch_id = LaunchId::generate();
        // The proven recipe's exact spellings, including the `=` form
        // the capture ran with and the config repeated as the module's
        // own argument.
        args.push("-gprojConfig".into());
        args.push(self.config.as_str().into());
        args.push(launch_id.argument().into());
        args.push("-wbsilent".into());
        args.push("-wbModule=ScriptEditor".into());
        args.push("-validate".into());
        args.push(self.config.as_str().into());

        let (exit_code, waited, pid) = run_to_exit(self.plan, &args, self.budget)?;
        let verdict = match exit_code {
            Some(0) => ValidateVerdict::Compiled,
            // Native -1. Windows reports the raw status 4294967295,
            // which `ExitStatus::code` hands back as this same -1.
            Some(-1) => ValidateVerdict::CompileFailed {
                script_log: script_log_of(profile, launch_id.token(), pid)?,
            },
            code => ValidateVerdict::Failed { code },
        };
        Ok(ValidateReport {
            pid,
            launch_id: launch_id.token().to_string(),
            exit_code,
            verdict,
            waited,
        })
    }
}

/// What a finished data build reports.
#[derive(Debug)]
pub struct BuildDataReport {
    pub pid: NonZeroU32,
    /// The launch-id token the job's argv carried.
    pub launch_id: String,
    /// The exit code, exactly as the process reported it.
    pub exit_code: Option<i32>,
    /// Whether the exit code was zero.
    pub succeeded: bool,
    /// The output directory the build was asked to fill.
    pub target_folder: PathBuf,
    /// Elapsed time from spawn to exit.
    pub waited: Duration,
}

/// The headless data-build job (`-wbModule=ResourceManager -builddata`).
#[derive(Debug)]
pub struct BuildDataJob<'plan> {
    plan: &'plan LaunchPlan,
    build: resource_manager::BuildData,
    /// `-metaFiles` — also copy `.meta` files into the built data.
    meta_files: bool,
    /// `-loadBuiltData` — load the result into memory and print errors,
    /// the wiki's broken-resource detector.
    load_built_data: bool,
    include_types: Option<resource_manager::IncludeTypes>,
    exclude_types: Option<resource_manager::ExcludeTypes>,
    filter_path: Option<resource_manager::FilterPath>,
    filter_tags: Option<resource_manager::FilterTags>,
    budget: ReadinessTimeout,
}

impl<'plan> BuildDataJob<'plan> {
    /// Accept a Workbench plan in an explicit profile and a parsed build
    /// request.
    pub fn new(
        plan: &'plan LaunchPlan,
        build: resource_manager::BuildData,
    ) -> Result<Self, PreflightErr> {
        ensure_workbench_job_plan(plan)?;
        Ok(Self {
            plan,
            build,
            meta_files: false,
            load_built_data: false,
            include_types: None,
            exclude_types: None,
            filter_path: None,
            filter_tags: None,
            budget: BUILD_BUDGET,
        })
    }

    /// Also copy `.meta` files into the built data (`-metaFiles`).
    #[must_use]
    pub const fn with_meta_files(mut self) -> Self {
        self.meta_files = true;
        self
    }

    /// Load the built data back and print errors (`-loadBuiltData`).
    #[must_use]
    pub const fn with_load_built_data(mut self) -> Self {
        self.load_built_data = true;
        self
    }

    /// Allow-list of file types (`-includeTypes "a,b,c"`).
    #[must_use]
    pub fn with_include_types(mut self, types: resource_manager::IncludeTypes) -> Self {
        self.include_types = Some(types);
        self
    }

    /// Deny-list of file types (`-excludeTypes "a,b,c"`).
    #[must_use]
    pub fn with_exclude_types(mut self, types: resource_manager::ExcludeTypes) -> Self {
        self.exclude_types = Some(types);
        self
    }

    /// Limit the build to one folder or file (`-filterPath`).
    #[must_use]
    pub fn with_filter_path(mut self, path: resource_manager::FilterPath) -> Self {
        self.filter_path = Some(path);
        self
    }

    /// Build-Tags expression filter (`-filterTags`).
    #[must_use]
    pub fn with_filter_tags(mut self, tags: resource_manager::FilterTags) -> Self {
        self.filter_tags = Some(tags);
        self
    }

    /// Replace the default budget.
    #[must_use]
    pub const fn with_budget(mut self, budget: ReadinessTimeout) -> Self {
        self.budget = budget;
        self
    }

    /// The module block: positionals first, switches after, in the
    /// recorded order.
    fn module_args(&self) -> Vec<OsString> {
        let mut args: Vec<OsString> = vec![
            "-wbModule=ResourceManager".into(),
            "-builddata".into(),
            self.build.platform.code().into(),
            self.build.target_folder.as_str().into(),
        ];
        if let Some(addon) = &self.build.addon {
            args.push(addon.as_str().into());
        }
        if self.meta_files {
            args.push("-metaFiles".into());
        }
        if self.load_built_data {
            args.push("-loadBuiltData".into());
        }
        if let Some(types) = &self.include_types {
            args.push("-includeTypes".into());
            args.push(joined_names(&types.0).into());
        }
        if let Some(types) = &self.exclude_types {
            args.push("-excludeTypes".into());
            args.push(joined_names(&types.0).into());
        }
        if let Some(path) = &self.filter_path {
            args.push("-filterPath".into());
            args.push(path.0.as_str().into());
        }
        if let Some(tags) = &self.filter_tags {
            args.push("-filterTags".into());
            args.push(tags.0.as_str().into());
        }
        args
    }

    /// Run the build to its exit.
    pub fn run(&self) -> Result<BuildDataReport, LaunchErr> {
        let profile = workbench_job_profile(self.plan)?;
        let mut args = job_base_args(self.plan, profile)?;
        let launch_id = LaunchId::generate();
        args.push(launch_id.argument().into());
        args.extend(self.module_args());

        let (exit_code, waited, pid) = run_to_exit(self.plan, &args, self.budget)?;
        Ok(BuildDataReport {
            pid,
            launch_id: launch_id.token().to_string(),
            exit_code,
            succeeded: exit_code == Some(0),
            target_folder: PathBuf::from(self.build.target_folder.as_str()),
            waited,
        })
    }
}

/// What a finished vocabulary job reports.
///
/// Pack, publish, localization build, and navmesh exits are classified no further than
/// zero/nonzero: unlike validate, no exit-code contract has been
/// captured for these, and a guessed classification would be a lie
/// with structure.
#[derive(Debug)]
pub struct JobReport {
    pub pid: NonZeroU32,
    /// The launch-id token the job's argv carried.
    pub launch_id: String,
    /// The exit code, exactly as the process reported it.
    pub exit_code: Option<i32>,
    /// Whether the exit code was zero.
    pub succeeded: bool,
    /// Elapsed time from spawn to exit.
    pub waited: Duration,
}

/// The headless pack job (`-wbModule=ResourceManager -packAddon`):
/// pack the loaded project into PAKs.
///
/// Live status: driven by the gated suite against the fixture project.
#[derive(Debug)]
pub struct PackJob<'plan> {
    plan: &'plan LaunchPlan,
    output_dir: Option<wb::PackAddonDir>,
    budget: ReadinessTimeout,
}

impl<'plan> PackJob<'plan> {
    /// Accept a Workbench plan in an explicit profile.
    pub fn new(plan: &'plan LaunchPlan) -> Result<Self, PreflightErr> {
        ensure_workbench_job_plan(plan)?;
        Ok(Self {
            plan,
            output_dir: None,
            budget: BUILD_BUDGET,
        })
    }

    /// Where the PAKs land (`-packAddonDir`); the engine's own default
    /// otherwise (last session's directory, or one beside the profile).
    #[must_use]
    pub fn with_output_dir(mut self, dir: wb::PackAddonDir) -> Self {
        self.output_dir = Some(dir);
        self
    }

    /// Replace the default budget.
    #[must_use]
    pub const fn with_budget(mut self, budget: ReadinessTimeout) -> Self {
        self.budget = budget;
        self
    }

    fn module_args(&self) -> Vec<OsString> {
        let mut args: Vec<OsString> = vec!["-wbModule=ResourceManager".into(), "-packAddon".into()];
        if let Some(dir) = &self.output_dir {
            args.push("-packAddonDir".into());
            args.push(dir.0.as_str().into());
        }
        args
    }

    /// Run the pack to its exit.
    pub fn run(&self) -> Result<JobReport, LaunchErr> {
        run_module_job(self.plan, self.module_args(), None, self.budget)
    }
}

/// The publish job (`-wbModule=ResourceManager -publishAddon`):
/// publish an **update** of an already-published add-on to the
/// Workshop, optionally packing first.
///
/// Live status: **permanently none.** A live publish is a public,
/// irreversible Workshop mutation no test may perform, so this job's
/// argv is pinned statically and its behavior is the operator's to
/// observe. Update-only per the wiki: a first publish has no recorded
/// headless recipe, and unset options reuse the last session's data.
#[derive(Debug)]
pub struct PublishJob<'plan> {
    plan: &'plan LaunchPlan,
    pack_first: bool,
    dir: Option<wb::PublishAddonDir>,
    version: Option<wb::PublishAddonVersion>,
    change_note: Option<wb::PublishAddonChangeNote>,
    change_note_file: Option<wb::PublishAddonChangeNoteFile>,
    preview_image: Option<wb::PublishAddonPreviewImage>,
    screenshots: Option<wb::PublishAddonScreenshots>,
    login: Option<wb::WbBackendLogin>,
    budget: ReadinessTimeout,
}

impl<'plan> PublishJob<'plan> {
    /// Accept a Workbench plan in an explicit profile.
    pub fn new(plan: &'plan LaunchPlan) -> Result<Self, PreflightErr> {
        ensure_workbench_job_plan(plan)?;
        Ok(Self {
            plan,
            pack_first: false,
            dir: None,
            version: None,
            change_note: None,
            change_note_file: None,
            preview_image: None,
            screenshots: None,
            login: None,
            budget: BUILD_BUDGET,
        })
    }

    /// Emit `-packAddon` before `-publishAddon`, packing fresh data
    /// instead of publishing a pre-packed directory. Replaces a directory
    /// selected earlier.
    #[must_use]
    pub fn with_pack_first(mut self) -> Self {
        self.pack_first = true;
        self.dir = None;
        self
    }

    /// `-publishAddonDir` — the pre-packed data directory. Replaces a
    /// pack-first selection made earlier.
    #[must_use]
    pub fn with_dir(mut self, dir: wb::PublishAddonDir) -> Self {
        self.pack_first = false;
        self.dir = Some(dir);
        self
    }

    /// `-publishAddonVersion`.
    #[must_use]
    pub fn with_version(mut self, version: wb::PublishAddonVersion) -> Self {
        self.version = Some(version);
        self
    }

    /// `-publishAddonChangeNote`.
    #[must_use]
    pub fn with_change_note(mut self, note: wb::PublishAddonChangeNote) -> Self {
        self.change_note = Some(note);
        self.change_note_file = None;
        self
    }

    /// `-publishAddonChangeNoteFile`.
    #[must_use]
    pub fn with_change_note_file(mut self, file: wb::PublishAddonChangeNoteFile) -> Self {
        self.change_note = None;
        self.change_note_file = Some(file);
        self
    }

    /// `-publishAddonPreviewImage`.
    #[must_use]
    pub fn with_preview_image(mut self, image: wb::PublishAddonPreviewImage) -> Self {
        self.preview_image = Some(image);
        self
    }

    /// `-publishAddonScreenshots`.
    #[must_use]
    pub fn with_screenshots(mut self, dir: wb::PublishAddonScreenshots) -> Self {
        self.screenshots = Some(dir);
        self
    }

    /// `-wbBackendLogin <user> <password>` — force the backend account.
    /// General scope, so it is emitted before the module selector.
    #[must_use]
    pub fn with_login(mut self, login: wb::WbBackendLogin) -> Self {
        self.login = Some(login);
        self
    }

    /// Replace the default budget.
    #[must_use]
    pub const fn with_budget(mut self, budget: ReadinessTimeout) -> Self {
        self.budget = budget;
        self
    }

    fn module_args(&self) -> Vec<OsString> {
        let mut args: Vec<OsString> = vec!["-wbModule=ResourceManager".into()];
        if self.pack_first {
            args.push("-packAddon".into());
        }
        args.push("-publishAddon".into());
        if let Some(dir) = &self.dir {
            args.push("-publishAddonDir".into());
            args.push(dir.0.as_str().into());
        }
        if let Some(version) = &self.version {
            args.push("-publishAddonVersion".into());
            args.push(version.0.to_string().into());
        }
        if let Some(note) = &self.change_note {
            args.push("-publishAddonChangeNote".into());
            args.push(note.as_str().into());
        }
        if let Some(file) = &self.change_note_file {
            args.push("-publishAddonChangeNoteFile".into());
            args.push(file.0.as_str().into());
        }
        if let Some(image) = &self.preview_image {
            args.push("-publishAddonPreviewImage".into());
            args.push(image.0.as_str().into());
        }
        if let Some(dir) = &self.screenshots {
            args.push("-publishAddonScreenshots".into());
            args.push(dir.0.as_str().into());
        }
        args
    }

    /// Run the publish to its exit. **This uploads to the Workshop.**
    pub fn run(&self) -> Result<JobReport, LaunchErr> {
        run_module_job(
            self.plan,
            self.module_args(),
            self.login.as_ref(),
            self.budget,
        )
    }
}

/// The localization build job (`-wbModule=LocalizationEditor -load
/// <table.st> -build`): build runtime string tables from the loaded
/// `.st`.
///
/// Live status: none yet — the fixture carries no `.st`; the argv is
/// pinned statically and the job earns its live pass when one exists.
/// The `.st` is required at construction because the wiki's recipe
/// builds "from an opened `.st`": a build with nothing loaded is not a
/// spellable request.
#[derive(Debug)]
pub struct LocalizationBuildJob<'plan> {
    plan: &'plan LaunchPlan,
    table: localization_editor::StringTable,
    save_dir: Option<localization_editor::SaveDir>,
    budget: ReadinessTimeout,
}

impl<'plan> LocalizationBuildJob<'plan> {
    /// Accept a Workbench plan in an explicit profile and the `.st` to
    /// build from.
    pub fn new(
        plan: &'plan LaunchPlan,
        table: localization_editor::StringTable,
    ) -> Result<Self, PreflightErr> {
        ensure_workbench_job_plan(plan)?;
        Ok(Self {
            plan,
            table,
            save_dir: None,
            budget: BUILD_BUDGET,
        })
    }

    /// `-saveDir` — where the built tables land.
    #[must_use]
    pub fn with_save_dir(mut self, dir: localization_editor::SaveDir) -> Self {
        self.save_dir = Some(dir);
        self
    }

    /// Replace the default budget.
    #[must_use]
    pub const fn with_budget(mut self, budget: ReadinessTimeout) -> Self {
        self.budget = budget;
        self
    }

    fn module_args(&self) -> Vec<OsString> {
        let mut args: Vec<OsString> = vec![
            "-wbModule=LocalizationEditor".into(),
            "-load".into(),
            self.table.as_str().into(),
            "-build".into(),
        ];
        if let Some(dir) = &self.save_dir {
            args.push("-saveDir".into());
            args.push(dir.as_str().into());
        }
        args
    }

    /// Run the build to its exit.
    pub fn run(&self) -> Result<JobReport, LaunchErr> {
        run_module_job(self.plan, self.module_args(), None, self.budget)
    }
}

/// The navmesh generation job (`-wbModule=NavmeshGeneratorMain
/// -autogenerate <world> [projects]`).
///
/// Live status: driven by the gated suite against the fixture world.
#[derive(Debug)]
pub struct NavmeshJob<'plan> {
    plan: &'plan LaunchPlan,
    generate: navmesh_generator_main::Autogenerate,
    save_dir: Option<navmesh_generator_main::SaveDir>,
    budget: ReadinessTimeout,
}

impl<'plan> NavmeshJob<'plan> {
    /// Accept a Workbench plan in an explicit profile and a parsed
    /// autogenerate request.
    pub fn new(
        plan: &'plan LaunchPlan,
        generate: navmesh_generator_main::Autogenerate,
    ) -> Result<Self, PreflightErr> {
        ensure_workbench_job_plan(plan)?;
        Ok(Self {
            plan,
            generate,
            save_dir: None,
            budget: BUILD_BUDGET,
        })
    }

    /// `-saveDir` — where the generated data is exported.
    #[must_use]
    pub fn with_save_dir(mut self, dir: navmesh_generator_main::SaveDir) -> Self {
        self.save_dir = Some(dir);
        self
    }

    /// Replace the default budget.
    #[must_use]
    pub const fn with_budget(mut self, budget: ReadinessTimeout) -> Self {
        self.budget = budget;
        self
    }

    fn module_args(&self) -> Vec<OsString> {
        // `-run` is here on the wiki's general rule — it is what
        // launches a module — after the live 2026-08-16 pass showed
        // the module never engaging without it (unlike build-data and
        // pack, which dispatch on their own).
        let mut args: Vec<OsString> = vec![
            "-wbModule=NavmeshGeneratorMain".into(),
            "-run".into(),
            "-autogenerate".into(),
            self.generate.world.as_str().into(),
        ];
        match &self.generate.projects {
            None => {}
            Some(navmesh_generator_main::NavmeshProjects::All) => args.push("ALL".into()),
            Some(navmesh_generator_main::NavmeshProjects::Named(names)) => {
                args.push(joined_names(names).into());
            }
        }
        if let Some(dir) = &self.save_dir {
            args.push("-saveDir".into());
            args.push(dir.0.as_str().into());
        }
        args
    }

    /// Run the generation to its exit.
    pub fn run(&self) -> Result<JobReport, LaunchErr> {
        run_module_job(self.plan, self.module_args(), None, self.budget)
    }
}

/// The refusals every Workbench job shares: the role, the qualified
/// image, and an explicit profile (a job writes its resource-database
/// cache on init, and pointing that at the interactive default profile
/// would mutate state a real session depends on).
fn ensure_workbench_job_plan(plan: &LaunchPlan) -> Result<(), PreflightErr> {
    ensure_plan_role(plan, EngineRole::Workbench)?;
    ensure_qualified(EngineRole::Workbench, plan.executable())?;
    workbench_job_profile(plan).map(|_| ())
}

fn workbench_job_profile(plan: &LaunchPlan) -> Result<&Path, PreflightErr> {
    match plan.profile() {
        LaunchProfile::Directory(profile) => Ok(profile),
        LaunchProfile::EngineDefault => Err(PreflightErr::ProfileNotPlanned {
            role: EngineRole::Workbench,
        }),
    }
}

/// Comma-join parsed list names — the argv form `-includeTypes` and
/// the navmesh project list share.
fn joined_names(names: &nonempty::NonEmpty<ListName>) -> String {
    names
        .iter()
        .map(ListName::as_str)
        .collect::<Vec<_>>()
        .join(",")
}

/// The shared run shape of the vocabulary jobs: base argv, launch id,
/// an optional backend login (general scope, before the module block),
/// then the module block, to exit.
fn run_module_job(
    plan: &LaunchPlan,
    module_args: Vec<OsString>,
    login: Option<&wb::WbBackendLogin>,
    budget: ReadinessTimeout,
) -> Result<JobReport, LaunchErr> {
    let profile = workbench_job_profile(plan)?;
    let mut args = job_base_args(plan, profile)?;
    let launch_id = LaunchId::generate();
    args.push(launch_id.argument().into());
    if let Some(login) = login {
        args.push("-wbBackendLogin".into());
        args.push(login.user.as_str().into());
        args.push(login.password.expose().into());
    }
    args.extend(module_args);

    let (exit_code, waited, pid) = run_to_exit(plan, &args, budget)?;
    Ok(JobReport {
        pid,
        launch_id: launch_id.token().to_string(),
        exit_code,
        succeeded: exit_code == Some(0),
        waited,
    })
}

/// The argv every headless job shares: the plan's values plus the
/// proven `-noThrow -scriptAuthorizeAll` baseline.
fn job_base_args(
    plan: &LaunchPlan,
    profile: &std::path::Path,
) -> Result<Vec<OsString>, PreflightErr> {
    // Validate the plan before creating the profile: a missing executable,
    // project, or add-on root must leave caller-owned filesystem state alone.
    // `run_to_exit` rechecks again immediately before spawn so a machine
    // change between argument construction and launch is still caught.
    ensure_machine(plan)?;
    std::fs::create_dir_all(profile).map_err(|source| PreflightErr::ProfileUnusable {
        path: profile.to_path_buf(),
        source,
    })?;
    ensure_profile_free(profile)?;
    Ok(vec![
        "-addonsDir".into(),
        plan.addons_dir_argument().into(),
        "-profile".into(),
        EnginePath::plain(profile).into(),
        "-noThrow".into(),
        "-scriptAuthorizeAll".into(),
        "-gproj".into(),
        EnginePath::plain(plan.target_gproj()).into(),
    ])
}

/// Spawn and wait for exit inside the budget; on timeout the job is
/// terminated and the timeout reported.
fn run_to_exit(
    plan: &LaunchPlan,
    args: &[OsString],
    budget: ReadinessTimeout,
) -> Result<(Option<i32>, Duration, NonZeroU32), LaunchErr> {
    ensure_machine(plan)?;
    let mut command = Command::new(plan.executable());
    command
        .current_dir(plan.working_dir())
        .args(args)
        .stdout(Stdio::null())
        .stderr(Stdio::null());

    let mut supervised = Supervised::spawn(&mut command, plan.executable())?;
    let started = Instant::now();
    loop {
        let state = match readiness_state(&mut supervised, None) {
            Ok(state) => state,
            Err(error) => return Err(cleanup_readiness_failure(&mut supervised, error)),
        };
        if let ProcessState::Exited { code } = state {
            return Ok((code, started.elapsed(), supervised.pid));
        }
        if started.elapsed() >= budget.duration() {
            let pid = supervised.pid;
            let error = ReadinessErr::TimedOut {
                pid,
                waited: started.elapsed(),
                budget,
                console_log: None,
            };
            return Err(cleanup_readiness_failure(&mut supervised, error));
        }
        std::thread::sleep(JOB_POLL_INTERVAL);
    }
}

/// The `script.log` beside the session log the job's launch id names,
/// where the compile diagnostic lands (§3a).
fn script_log_of(
    profile: &std::path::Path,
    token: &str,
    pid: NonZeroU32,
) -> Result<Option<PathBuf>, ReadinessErr> {
    let Some(console_log) = crate::launch::runtime::supervise::find_session_log(profile, token)
        .map_err(|source| ReadinessErr::LogSearchUnreadable {
            pid,
            profile: profile.to_path_buf(),
            source,
        })?
    else {
        return Ok(None);
    };
    let Some(session_dir) = console_log.parent() else {
        return Ok(None);
    };
    let script_log = session_dir.join("script.log");
    match std::fs::metadata(&script_log) {
        Ok(metadata) if metadata.is_file() => Ok(Some(script_log)),
        Ok(_) => Err(ReadinessErr::LogSearchUnreadable {
            pid,
            profile: profile.to_path_buf(),
            source: std::io::Error::new(
                std::io::ErrorKind::InvalidData,
                format!("'{}' is not a file", script_log.display()),
            ),
        }),
        Err(source) if source.kind() == std::io::ErrorKind::NotFound => Ok(None),
        Err(source) => Err(ReadinessErr::LogSearchUnreadable {
            pid,
            profile: profile.to_path_buf(),
            source,
        }),
    }
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    reason = "job argument tests use fail-fast extraction to expose invalid fixture setup"
)]
mod tests {
    use crate::{Acquire, AddonStore, EngineRole, LaunchPlan, ProjectRef};

    use super::*;

    /// A plan against the checked-in fixture, for argv composition only
    /// — nothing here spawns.
    fn fixture_plan(profile: &std::path::Path) -> (AddonStore, LaunchPlan) {
        let gproj = std::path::Path::new(env!("CARGO_MANIFEST_DIR"))
            .join("tests")
            .join("fixture-addons")
            .join("DuctFixtureAssets")
            .join("DuctFixtureAssets.gproj");
        let mut store = AddonStore::discover().expect("discover the store");
        let plan = store
            .prepare_in_profile(
                EngineRole::Workbench,
                ProjectRef::Gproj(gproj),
                Acquire::Refuse,
                profile.to_path_buf(),
            )
            .expect("the fixture resolves");
        (store, plan)
    }

    fn strings(args: &[OsString]) -> Vec<String> {
        args.iter()
            .map(|arg| arg.to_string_lossy().into_owned())
            .collect()
    }

    /// The module blocks the jobs without a live pass emit — pinned
    /// statically because no live run validates them: publish (never
    /// runnable in a test) and localization build (no fixture `.st`),
    /// plus the pack and navmesh shapes the live drivers then confirm.
    #[test]
    #[cfg_attr(
        not(windows),
        ignore = "plan preparation resolves a Windows Steam installation"
    )]
    fn module_job_argv_matches_the_recorded_recipes() {
        let temp = tempfile::tempdir().expect("temp dir");
        let profile = temp.path().join("p");
        let (_store, plan) = fixture_plan(&profile);

        let pack = PackJob::new(&plan).expect("accepted").with_output_dir(
            wb::PackAddonDir::try_from(r"C:\out\paks".to_string()).expect("a lexical path"),
        );
        assert_eq!(
            strings(&pack.module_args()),
            [
                "-wbModule=ResourceManager",
                "-packAddon",
                "-packAddonDir",
                r"C:\out\paks",
            ]
        );

        let publish = PublishJob::new(&plan)
            .expect("accepted")
            .with_pack_first()
            .with_version(
                wb::PublishAddonVersion::try_from("1.2.3".to_string()).expect("a version"),
            )
            .with_change_note(
                wb::PublishAddonChangeNote::try_from("fixed things".to_string()).expect("a note"),
            );
        assert_eq!(
            strings(&publish.module_args()),
            [
                "-wbModule=ResourceManager",
                "-packAddon",
                "-publishAddon",
                "-publishAddonVersion",
                "1.2.3",
                "-publishAddonChangeNote",
                "fixed things",
            ]
        );

        let localization = LocalizationBuildJob::new(
            &plan,
            localization_editor::StringTable::try_from("Localization/Table.st".to_string())
                .expect("a string-table path"),
        )
        .expect("accepted")
        .with_save_dir(
            localization_editor::SaveDir::try_from(r"C:\out\loc".to_string())
                .expect("a lexical path"),
        );
        assert_eq!(
            strings(&localization.module_args()),
            [
                "-wbModule=LocalizationEditor",
                "-load",
                "Localization/Table.st",
                "-build",
                "-saveDir",
                r"C:\out\loc",
            ]
        );
    }

    /// The build-data switch back-fill and the navmesh shape, pinned
    /// the same way.
    #[test]
    #[cfg_attr(
        not(windows),
        ignore = "plan preparation resolves a Windows Steam installation"
    )]
    fn build_and_navmesh_argv_match_the_recorded_recipes() {
        let temp = tempfile::tempdir().expect("temp dir");
        let profile = temp.path().join("p");
        let (_store, plan) = fixture_plan(&profile);

        let navmesh = NavmeshJob::new(
            &plan,
            navmesh_generator_main::Autogenerate::try_from((
                "Worlds/DTF_SaveTarget.ent".to_string(),
                Some("ALL".to_string()),
            ))
            .expect("a parsed request"),
        )
        .expect("accepted");
        assert_eq!(
            strings(&navmesh.module_args()),
            [
                "-wbModule=NavmeshGeneratorMain",
                "-run",
                "-autogenerate",
                "Worlds/DTF_SaveTarget.ent",
                "ALL",
            ]
        );

        let build = BuildDataJob::new(
            &plan,
            resource_manager::BuildData::try_from((
                "PC".to_string(),
                r"C:\out\data".to_string(),
                None,
            ))
            .expect("a parsed request"),
        )
        .expect("accepted")
        .with_meta_files()
        .with_include_types(
            resource_manager::IncludeTypes::try_from(vec!["edds".to_string(), "xob".to_string()])
                .expect("parsed types"),
        )
        .with_filter_tags(
            resource_manager::FilterTags::try_from("a&b".to_string()).expect("an expression"),
        );
        assert_eq!(
            strings(&build.module_args()),
            [
                "-wbModule=ResourceManager",
                "-builddata",
                "PC",
                r"C:\out\data",
                "-metaFiles",
                "-includeTypes",
                "edds,xob",
                "-filterTags",
                "a&b",
            ]
        );
    }
}
