//! Launch options for an interactive Workbench session.
//!
//! Deliberately the *interactive* surface only. A finite headless job —
//! validate, data build — is a different launch shape with a different
//! verdict (an exit code, not a log-settled readiness), and lives as its
//! own type in [`crate::launch`], where `-wbsilent` belongs to the job by
//! construction and cannot be spelled on a session that intends to keep
//! a window. The old combined configuration, where one struct carried a
//! project, a module job, and packaging flags at once, is exactly the
//! shape that let invalid combinations exist, and was retired for it.
//!
//! `-forcesettings` is deliberately absent here: the settings source is
//! the session's own single-valued choice (engine registry, a caller
//! file, or a managed endpoint file this crate generates), owned by
//! [`crate::launch::WorkbenchSession`] so two sources can never be spelled
//! onto one argv.

use std::ffi::OsString;

use crate::launch::{
    arguments::{addons::Addons, engine, workbench as wb},
    options::{
        BackendOptions, EngineData, FailureHandling, LogOptions, Presentation, ScriptOptions,
        push_flag, push_value,
    },
};

/// Options for an interactive Workbench session.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct WorkbenchOptions {
    pub presentation: Presentation,
    pub logs: LogOptions,
    pub failure: FailureHandling,
    pub scripting: ScriptOptions,
    pub backend: BackendOptions,
    pub engine_data: EngineData,

    /// `-addons` force-loads add-ons by ID beyond the target project's
    /// dependency graph. The engine searches its usual roots — the
    /// plan's emitted `-addonsDir` directories among them — so the
    /// add-on's bytes ride a root the plan already proves. The proven
    /// consumer is a script-tier client loading a helper add-on the
    /// target project deliberately does not declare
    /// (`enfusion-workbench-client`'s managed helper).
    pub addons: Option<Addons>,

    /// `-diagMenu` overrides where diagnostic-menu settings are stored.
    pub diag_menu: Option<engine::DiagMenu>,

    /// `-clearSettings` clears all Workbench user preferences.
    pub clear_settings: bool,

    /// `-exitAfterInit` exits once initialisation and startup parameters
    /// complete.
    pub exit_after_init: bool,

    /// `-rebuild-database-only` exits when the database file is
    /// refreshed.
    pub rebuild_database_only: bool,

    /// `-enableWARP` allows a DirectX WARP virtual device.
    pub enable_warp: bool,

    /// `-noGameScriptsOnInit` skips game-script compilation on init.
    pub no_game_scripts_on_init: bool,
}

impl Default for WorkbenchOptions {
    /// The live-proven baseline (`LAUNCH_ARGS.md` §1): error dialogs
    /// disabled, script operations pre-authorized.
    fn default() -> Self {
        Self {
            presentation: Presentation::default(),
            logs: LogOptions::default(),
            failure: FailureHandling {
                no_dialogs: true,
                ..FailureHandling::default()
            },
            scripting: ScriptOptions {
                authorize_all: true,
                ..ScriptOptions::default()
            },
            backend: BackendOptions::default(),
            engine_data: EngineData::default(),
            addons: None,
            diag_menu: None,
            clear_settings: false,
            exit_after_init: false,
            rebuild_database_only: false,
            enable_warp: false,
            no_game_scripts_on_init: false,
        }
    }
}

impl WorkbenchOptions {
    pub(crate) fn push_args(&self, args: &mut Vec<OsString>) {
        self.presentation.push_args(args);
        self.logs.push_args(args);
        self.failure.push_args(args);
        self.scripting.push_args(args);
        self.backend.push_args(args);
        self.engine_data.push_args(args);
        if let Some(addons) = &self.addons {
            let list = addons
                .0
                .iter()
                .map(ToString::to_string)
                .collect::<Vec<_>>()
                .join(",");
            push_value(args, "-addons", list);
        }
        if let Some(diag) = &self.diag_menu {
            push_value(args, "-diagMenu", diag.0.as_str());
        }
        if self.clear_settings {
            push_flag(args, "-clearSettings");
        }
        if self.exit_after_init {
            push_flag(args, "-exitAfterInit");
        }
        if self.rebuild_database_only {
            push_flag(args, "-rebuild-database-only");
        }
        if self.enable_warp {
            push_flag(args, "-enableWARP");
        }
        if self.no_game_scripts_on_init {
            push_flag(args, "-noGameScriptsOnInit");
        }
    }
}

/// What an interactive module open loads, split by the evidence its
/// readiness can wait for.
///
/// A world load leaves its own line in the log (`Entities load '…'`,
/// `HOST_STATE.md` §3), so a session opening one can settle on the load
/// itself. Any other file leaves no load marker this crate has
/// captured, so readiness stays the startup marker — the split is in
/// the type because the caller knows what it is loading and the session
/// cannot guess it from a path.
#[derive(Clone, Debug, Eq, PartialEq)]
pub enum ModuleLoad {
    /// A world (`.ent`); readiness waits for the World Editor's own
    /// world-loaded line.
    World(wb::Load),
    /// Anything else; readiness stays the startup marker.
    File(wb::Load),
}

impl ModuleLoad {
    pub(crate) const fn path(&self) -> &wb::Load {
        match self {
            Self::World(path) | Self::File(path) => path,
        }
    }
}

/// One interactive `-wbModule` block: the module, what it opens, and an
/// optional plugin.
///
/// Serialized **after every general argument** — the engine hands
/// everything after the module selector to that module, so a general
/// flag placed behind it silently becomes a module argument
/// (`LAUNCH_ARGS.md` module control). `-run` is what actually opens the
/// module; the headless jobs in [`crate::launch`] deliberately omit
/// it because their work dispatches on its own.
///
/// One block, not a list: repeated `-wbModule` blocks are recorded
/// vocabulary, but no use exists yet and a second block returns with
/// one.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct ModuleOpen {
    /// Which module to open.
    pub module: wb::WbModule,
    /// `-load` — a file the module opens on start.
    pub load: Option<ModuleLoad>,
    /// `-plugin=<name>` — a Workbench plugin run inside the module.
    /// Plugin *arguments* are deliberately unspelled: they are the
    /// plugin's own vocabulary, and a raw-string pass-through returns
    /// with a concrete use, not before.
    pub plugin: Option<wb::Plugin>,
}

impl ModuleOpen {
    /// Open a module with nothing loaded.
    #[must_use]
    pub const fn new(module: wb::WbModule) -> Self {
        Self {
            module,
            load: None,
            plugin: None,
        }
    }

    pub(crate) fn push_args(&self, args: &mut Vec<OsString>) {
        args.push(format!("-wbModule={}", self.module.arg_value()).into());
        push_flag(args, "-run");
        if let Some(load) = &self.load {
            push_value(args, "-load", load.path().0.as_str());
        }
        if let Some(plugin) = &self.plugin {
            args.push(format!("-plugin={}", plugin.0.as_str()).into());
        }
    }
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    reason = "Workbench argument tests use fail-fast extraction to expose invalid test setup"
)]
mod tests {
    use super::*;

    /// The default Workbench options serialize to exactly the proven
    /// baseline argv.
    #[test]
    fn default_workbench_options_are_the_proven_baseline() {
        let mut args = Vec::new();
        WorkbenchOptions::default().push_args(&mut args);
        let args: Vec<String> = args
            .iter()
            .map(|arg| arg.to_string_lossy().into_owned())
            .collect();
        assert_eq!(args, ["-noThrow", "-scriptAuthorizeAll"]);
    }

    /// Force-loaded add-ons ride the general arguments as one
    /// comma-joined `-addons` list, the separator the engine documents.
    #[test]
    fn forced_addons_emit_one_comma_joined_list() {
        let options = WorkbenchOptions {
            addons: Some(
                Addons::try_from(vec![
                    "4D74249D90703F46".to_string(),
                    "DuctFixtureAssets".to_string(),
                ])
                .expect("a GUID and a project ID are both spellable mod IDs"),
            ),
            ..WorkbenchOptions::default()
        };
        let mut args = Vec::new();
        options.push_args(&mut args);
        let args: Vec<String> = args
            .iter()
            .map(|arg| arg.to_string_lossy().into_owned())
            .collect();
        assert_eq!(
            args,
            [
                "-noThrow",
                "-scriptAuthorizeAll",
                "-addons",
                "4D74249D90703F46,DuctFixtureAssets",
            ]
        );
    }

    /// A module block emits the live-captured spellings in the recorded
    /// order: selector with its required `=`, `-run`, the load, then
    /// the plugin with its required `=`.
    #[test]
    fn a_module_block_emits_selector_run_load_then_plugin() {
        let mut open = ModuleOpen::new(wb::WbModule::WorldEditor);
        open.load = Some(ModuleLoad::World(
            wb::Load::try_from("Worlds/DTF_SaveTarget.ent".to_string()).expect("a lexical path"),
        ));
        open.plugin =
            Some(wb::Plugin::try_from("ResavePlugin".to_string()).expect("a plugin name"));
        let mut args = Vec::new();
        open.push_args(&mut args);
        let args: Vec<String> = args
            .iter()
            .map(|arg| arg.to_string_lossy().into_owned())
            .collect();
        assert_eq!(
            args,
            [
                "-wbModule=WorldEditor",
                "-run",
                "-load",
                "Worlds/DTF_SaveTarget.ent",
                "-plugin=ResavePlugin",
            ]
        );
    }
}
