//! Shared launch-option groups and their argv serialization.
//!
//! Deliberately absent from every group here: the executable, the
//! working directory, `-addonsDir`, `-addons`, `-gproj`, and `-profile`.
//! Those are the plan's values — carrying them in an options struct
//! would let a launch spell a contradiction of the plan it runs under,
//! and the way to forbid that state is for the fields not to exist.
//! Sessions emit the plan-owned arguments themselves and append these
//! groups after.
//!
//! Serialization is one `push_args` per group, emitting only what is
//! set: every flag spelling lives beside the typed field that carries
//! its value, so the writer and the dictionary cannot drift apart.

use std::ffi::OsString;

use crate::launch::arguments::{display, engine, logging, network, scripting, session, simulation};

pub(crate) fn push_flag(args: &mut Vec<OsString>, flag: &str) {
    args.push(flag.into());
}

pub(crate) fn push_value(args: &mut Vec<OsString>, flag: &str, value: impl Into<OsString>) {
    args.push(flag.into());
    args.push(value.into());
}

#[derive(Clone, Debug, Default, Eq, PartialEq)]
pub struct LogOptions {
    pub level: Option<logging::LogLevel>,
    pub time_format: Option<logging::LogTime>,
    pub keep: Option<logging::KeepNumOfLogs>,

    /// `-logAppend` makes logs to not be emptied on game start, keeping the history.
    pub append: bool,

    /// `-logFS` logs every File System's read/write operation in `filesystem.log`. This option is
    /// very demanding and can produce a big file in a short time, so it is to be used with caution
    /// for debug purpose only.
    pub file_system: bool,

    /// `-log-rdb-checksum` enables logging detailed information about RDB checksum computation (GUID
    /// and path in order in which they are added to checksum) for RDB checksum issues debugging.
    pub rdb_checksum: bool,

    /// `-log-scr-checksum` enables the logging of all script files used in compilation and their
    /// checksums.
    pub script_checksum: bool,

    /// `-backendLog` enables backend communication logging.
    pub backend_log: bool,
}

#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
pub struct FailureHandling {
    pub minidump: Option<engine::Minidump>,
    pub freeze_check: Option<engine::FreezeCheck>,
    pub freeze_check_mode: Option<engine::FreezeCheckMode>,

    /// `-noThrow` disables all kinds of error message dialogs. (VMEs, asserts, crashes, ...).
    pub no_dialogs: bool,

    /// `-disableCrashReporter` disables the Crash Reporter from appearing/sending reports
    /// automatically.
    pub disable_crash_reporter: bool,

    /// `-silentCrashReport` suppresses the Crash Reporter's dialog and automatically sends the
    /// report without any user input or message.
    ///
    /// was `noCrashDialog` before 1.0.0
    pub silent_crash_report: bool,

    /// `-keepCrashFiles` prevents Crash Reporter from cleaning crash files on successful crash
    /// sending.
    pub keep_crash_files: bool,
}

#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub struct ScriptDebugger {
    pub address: scripting::Debugger,
    pub port: scripting::DebuggerPort,
}

impl Default for ScriptDebugger {
    fn default() -> Self {
        Self {
            address: scripting::Debugger::LOCALHOST,
            port: scripting::DebuggerPort::DEFAULT,
        }
    }
}

#[derive(Clone, Debug, Default, Eq, PartialEq)]
pub struct ScriptOptions {
    pub defines: Vec<scripting::ScrDefine>,
    pub vm_error_mode: Option<scripting::VmErrorMode>,
    pub debugger: Option<ScriptDebugger>,

    /// `-scriptAuthorizeAll` disables the security popup about `RunCmd`, `RunProcess`, `KillProcess`
    /// and (outside of profile directory) `FileIO` operations.
    pub authorize_all: bool,

    /// `-checkInstance` turns on script VM's memory allocations logging.
    pub check_instance: bool,

    /// `-scriptExtProfiler` turns on script VM's support for external Script Profiling.
    ///
    /// The External Profiler can also be enabled through the Diag Menu: Diag Menu > Statistics >
    /// Script prof. external set to `true`.
    pub external_profiler: bool,

    /// This parameter only works on diag exe!
    ///
    /// `-scrNoInline` disables inline optimisation for debug purposes.
    pub no_inline: bool,
}

#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
pub struct BackendOptions {
    /// `-noBackend` disables backend-related http communication.
    pub no_backend: bool,

    /// `-backendDisableStorage` disables use of storage, no loads or saves can be performed both
    /// online and local.
    pub disable_storage: bool,

    /// `-backendFreshSession` skips the initial load request from dedicated server's configuration
    /// file or from script - the DS Session basically starts as a brand new one, the rest of
    /// functionalities is not affected (saves, runtime loads, etc).
    pub fresh_session: bool,

    /// `-backendLocalStorage` forces Save & Load of player and general data normally sent
    /// to/received from the backend to work with local JSON files in profile folder instead.
    pub local_storage: bool,
}

#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub struct WindowPosition {
    pub x: display::PosX,
    pub y: display::PosY,
}

#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub struct WindowSize {
    pub width: display::ScreenWidth,
    pub height: display::ScreenHeight,
}

#[derive(Clone, Copy, Debug, Default, Eq, Hash, PartialEq)]
pub enum WindowMode {
    #[default]
    Fullscreen,

    /// `-window` starts the game windowed (fullscreen by default).
    Windowed {
        position: Option<WindowPosition>,
        size: Option<WindowSize>,
    },
}

#[derive(Clone, Debug, Default, Eq, PartialEq)]
pub struct Presentation {
    pub window: WindowMode,
    pub gpu_adapter: Option<display::GpuAdapter>,
    pub max_fps: Option<display::MaxFps>,
    pub settings: Option<display::Cfg>,
    pub language: Option<display::Language>,

    /// `-noSound` disables the sound system processing.
    pub no_sound: bool,

    /// `-noSplash` skips splash screens on game load.
    pub no_splash: bool,

    /// `-forceUpdate` forces the application to render and update even when the window is out of
    /// focus.
    ///
    /// Previously known as `-noPause` in earlier titles.
    pub force_update: bool,

    /// `-noFocus` prevents window focus stealing on game initialization.
    pub no_focus: bool,
}

#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
pub enum AiPolicy {
    #[default]
    Default,

    /// `-disableAI` disables `AIWorld` initialisation and ticking.
    Disabled,

    Limited {
        limit: Option<simulation::AiLimit>,
        partial_sim: Option<simulation::AiPartialSim>,
    },
}

#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
pub struct JobSystem {
    pub short_workers: Option<simulation::JobsysShortWorkerCount>,
    pub long_workers: Option<simulation::JobsysLongWorkerCount>,

    /// `-singleThreadedUpdate` disables multithreaded update.
    pub single_threaded_update: bool,
}

#[derive(Clone, Debug, Default, Eq, PartialEq)]
pub struct Simulation {
    pub ai: AiPolicy,
    pub navmesh_streaming: Option<simulation::DisableNavmeshStreaming>,
    pub jobs: JobSystem,
}

#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
pub struct EngineData {
    /// `-generateShaders` forces shaders generation.
    pub generate_shaders: bool,

    /// `-disableShadersBuild` disables shaders generation.
    pub disable_shaders_build: bool,
}

#[derive(Clone, Copy, Debug, Eq, Hash, PartialEq)]
pub struct SteamQueryBinding {
    pub address: network::A2sIpAddress,
    pub port: network::A2sPort,
}

#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
pub struct ServerBinding {
    pub address: Option<network::BindIp>,
    pub port: Option<network::BindPort>,
    pub steam_query: Option<SteamQueryBinding>,
}

#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
pub struct ReplicationTuning {
    pub dynamic_simulation: Option<network::Nds>,
    pub spatial_resolution: Option<network::NwkResolution>,
    pub staggering_budget: Option<network::StaggeringBudget>,
    pub streaming_budget: Option<network::StreamingBudget>,
    pub streams_delta: Option<network::StreamsDelta>,
    pub timeout: Option<network::RplTimeoutMs>,

    /// `-rplEncodeAsLongJobs` makes replication use long encoding jobs instead of short ones.
    pub encode_as_long_jobs: bool,
}

#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
pub struct SessionPersistence {
    pub load_save: Option<session::LoadSessionSave>,

    /// `-keepSessionSave` keeps any save data for completed playthroughs on the game's end screen.
    pub keep_save: bool,
}

impl Presentation {
    pub(crate) fn push_args(&self, args: &mut Vec<OsString>) {
        match &self.window {
            WindowMode::Fullscreen => {}
            WindowMode::Windowed { position, size } => {
                push_flag(args, "-window");
                if let Some(position) = position {
                    push_value(args, "-posX", position.x.0.to_string());
                    push_value(args, "-posY", position.y.0.to_string());
                }
                if let Some(size) = size {
                    push_value(args, "-screenWidth", size.width.0.to_string());
                    push_value(args, "-screenHeight", size.height.0.to_string());
                }
            }
        }
        if let Some(adapter) = &self.gpu_adapter {
            push_value(args, "-GPUAdapter", adapter.0.to_string());
        }
        if let Some(fps) = &self.max_fps {
            push_value(args, "-maxFPS", fps.0.to_string());
        }
        if let Some(settings) = &self.settings {
            push_value(args, "-cfg", settings.0.as_str());
        }
        if let Some(language) = &self.language {
            push_value(args, "-language", language.code());
        }
        if self.no_sound {
            push_flag(args, "-noSound");
        }
        if self.no_splash {
            push_flag(args, "-noSplash");
        }
        if self.force_update {
            push_flag(args, "-forceUpdate");
        }
        if self.no_focus {
            push_flag(args, "-noFocus");
        }
    }
}

impl LogOptions {
    pub(crate) fn push_args(&self, args: &mut Vec<OsString>) {
        if let Some(level) = &self.level {
            push_value(args, "-logLevel", level.code());
        }
        if let Some(format) = &self.time_format {
            push_value(args, "-logTime", format.code());
        }
        if let Some(keep) = &self.keep {
            push_value(args, "-keepNumOfLogs", keep.0.to_string());
        }
        if self.append {
            push_flag(args, "-logAppend");
        }
        if self.file_system {
            push_flag(args, "-logFS");
        }
        if self.rdb_checksum {
            push_flag(args, "-log-rdb-checksum");
        }
        if self.script_checksum {
            push_flag(args, "-log-scr-checksum");
        }
        if self.backend_log {
            push_flag(args, "-backendLog");
        }
    }
}

impl FailureHandling {
    pub(crate) fn push_args(&self, args: &mut Vec<OsString>) {
        if let Some(minidump) = &self.minidump {
            push_value(args, "-minidump", minidump.code());
        }
        if let Some(check) = &self.freeze_check {
            push_value(args, "-freezeCheck", check.to_string());
        }
        if let Some(mode) = &self.freeze_check_mode {
            push_value(args, "-freezeCheckMode", mode.code());
        }
        if self.no_dialogs {
            push_flag(args, "-noThrow");
        }
        if self.disable_crash_reporter {
            push_flag(args, "-disableCrashReporter");
        }
        if self.silent_crash_report {
            push_flag(args, "-silentCrashReport");
        }
        if self.keep_crash_files {
            push_flag(args, "-keepCrashFiles");
        }
    }
}

impl ScriptOptions {
    pub(crate) fn push_args(&self, args: &mut Vec<OsString>) {
        for define in &self.defines {
            push_value(args, "-scrDefine", define.0.as_str());
        }
        if let Some(mode) = &self.vm_error_mode {
            push_value(args, "-VMErrorMode", mode.code());
        }
        if let Some(debugger) = &self.debugger {
            push_value(args, "-debugger", debugger.address.0.to_string());
            push_value(args, "-debuggerPort", debugger.port.0.to_string());
        }
        if self.authorize_all {
            push_flag(args, "-scriptAuthorizeAll");
        }
        if self.check_instance {
            push_flag(args, "-checkInstance");
        }
        if self.external_profiler {
            push_flag(args, "-scriptExtProfiler");
        }
        if self.no_inline {
            push_flag(args, "-scrNoInline");
        }
    }
}

impl BackendOptions {
    pub(crate) fn push_args(self, args: &mut Vec<OsString>) {
        if self.no_backend {
            push_flag(args, "-noBackend");
        }
        if self.disable_storage {
            push_flag(args, "-backendDisableStorage");
        }
        if self.fresh_session {
            push_flag(args, "-backendFreshSession");
        }
        if self.local_storage {
            push_flag(args, "-backendLocalStorage");
        }
    }
}

impl EngineData {
    pub(crate) fn push_args(self, args: &mut Vec<OsString>) {
        if self.generate_shaders {
            push_flag(args, "-generateShaders");
        }
        if self.disable_shaders_build {
            push_flag(args, "-disableShadersBuild");
        }
    }
}

impl Simulation {
    pub(crate) fn push_args(&self, args: &mut Vec<OsString>) {
        match &self.ai {
            AiPolicy::Default => {}
            AiPolicy::Disabled => push_flag(args, "-disableAI"),
            AiPolicy::Limited { limit, partial_sim } => {
                if let Some(limit) = limit {
                    push_value(args, "-aiLimit", i32::from(*limit).to_string());
                }
                if let Some(batches) = partial_sim {
                    push_value(args, "-aiPartialSim", batches.0.to_string());
                }
            }
        }
        match &self.navmesh_streaming {
            None => {}
            Some(simulation::DisableNavmeshStreaming::All) => {
                push_flag(args, "-disableNavmeshStreaming");
            }
            Some(simulation::DisableNavmeshStreaming::Projects(projects)) => {
                let list = projects
                    .iter()
                    .map(|project| project.as_str().to_owned())
                    .collect::<Vec<_>>()
                    .join(",");
                push_value(args, "-disableNavmeshStreaming", list);
            }
        }
        if let Some(short) = &self.jobs.short_workers {
            push_value(args, "-jobsysShortWorkerCount", short.0.to_string());
        }
        if let Some(long) = &self.jobs.long_workers {
            push_value(args, "-jobsysLongWorkerCount", long.0.to_string());
        }
        if self.jobs.single_threaded_update {
            push_flag(args, "-singleThreadedUpdate");
        }
    }
}

impl SessionPersistence {
    pub(crate) fn push_args(&self, args: &mut Vec<OsString>) {
        match &self.load_save {
            None => {}
            Some(session::LoadSessionSave(None)) => push_flag(args, "-loadSessionSave"),
            Some(session::LoadSessionSave(Some(save))) => {
                push_value(args, "-loadSessionSave", save.to_string());
            }
        }
        if self.keep_save {
            push_flag(args, "-keepSessionSave");
        }
    }
}

impl ReplicationTuning {
    pub(crate) fn push_args(&self, args: &mut Vec<OsString>) {
        if let Some(nds) = &self.dynamic_simulation {
            push_value(args, "-nds", nds.to_string());
        }
        if let Some(resolution) = &self.spatial_resolution {
            push_value(args, "-nwkResolution", resolution.get().to_string());
        }
        if let Some(budget) = &self.staggering_budget {
            push_value(args, "-staggeringBudget", u16::from(*budget).to_string());
        }
        if let Some(budget) = &self.streaming_budget {
            push_value(args, "-streamingBudget", u32::from(*budget).to_string());
        }
        if let Some(delta) = &self.streams_delta {
            push_value(args, "-streamsDelta", u16::from(*delta).to_string());
        }
        if let Some(timeout) = &self.timeout {
            push_value(args, "-rpl-timeout-ms", timeout.0.to_string());
        }
        if self.encode_as_long_jobs {
            push_flag(args, "-rplEncodeAsLongJobs");
        }
    }
}

impl ServerBinding {
    pub(crate) fn push_args(&self, args: &mut Vec<OsString>) {
        if let Some(address) = &self.address {
            push_value(args, "-bindIP", address.0.to_string());
        }
        if let Some(port) = &self.port {
            push_value(args, "-bindPort", port.0.to_string());
        }
        if let Some(query) = &self.steam_query {
            push_value(args, "-a2sIpAddress", query.address.0.to_string());
            push_value(args, "-a2sPort", query.port.0.to_string());
        }
    }
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    reason = "argument-construction tests use fail-fast extraction to expose a violated fixture contract"
)]
mod tests {
    use std::num::{NonZeroU16, NonZeroU32};

    use super::*;

    fn strings(args: &[OsString]) -> Vec<String> {
        args.iter()
            .map(|arg| arg.to_string_lossy().into_owned())
            .collect()
    }

    /// Defaults emit nothing: every group is opt-in, so an untouched
    /// options value cannot leak a flag into a proven argv.
    #[test]
    fn default_groups_serialize_to_nothing() {
        let mut args = Vec::new();
        Presentation::default().push_args(&mut args);
        LogOptions::default().push_args(&mut args);
        FailureHandling::default().push_args(&mut args);
        ScriptOptions::default().push_args(&mut args);
        BackendOptions::default().push_args(&mut args);
        EngineData::default().push_args(&mut args);
        Simulation::default().push_args(&mut args);
        SessionPersistence::default().push_args(&mut args);
        ReplicationTuning::default().push_args(&mut args);
        ServerBinding::default().push_args(&mut args);
        assert_eq!(args, Vec::<OsString>::new());
    }

    /// The spellings this crate writes, pinned per group so a drifted
    /// flag fails here instead of silently confusing the engine.
    #[test]
    fn set_fields_serialize_with_their_documented_spellings() {
        let mut args = Vec::new();
        Presentation {
            window: WindowMode::Windowed {
                position: Some(WindowPosition {
                    x: display::PosX(10),
                    y: display::PosY(20),
                }),
                size: Some(WindowSize {
                    width: display::ScreenWidth(NonZeroU32::new(1280).expect("nonzero")),
                    height: display::ScreenHeight(NonZeroU32::new(720).expect("nonzero")),
                }),
            },
            max_fps: Some(display::MaxFps(NonZeroU32::new(60).expect("nonzero"))),
            no_splash: true,
            no_focus: true,
            ..Presentation::default()
        }
        .push_args(&mut args);
        assert_eq!(
            strings(&args),
            [
                "-window",
                "-posX",
                "10",
                "-posY",
                "20",
                "-screenWidth",
                "1280",
                "-screenHeight",
                "720",
                "-maxFPS",
                "60",
                "-noSplash",
                "-noFocus",
            ]
        );

        let mut args = Vec::new();
        FailureHandling {
            freeze_check: Some(engine::FreezeCheck::Disabled),
            no_dialogs: true,
            disable_crash_reporter: true,
            ..FailureHandling::default()
        }
        .push_args(&mut args);
        assert_eq!(
            strings(&args),
            ["-freezeCheck", "0", "-noThrow", "-disableCrashReporter"]
        );

        let mut args = Vec::new();
        LogOptions {
            keep: Some(logging::KeepNumOfLogs::DEFAULT),
            append: true,
            ..LogOptions::default()
        }
        .push_args(&mut args);
        assert_eq!(strings(&args), ["-keepNumOfLogs", "10", "-logAppend"]);

        let mut args = Vec::new();
        Simulation {
            ai: AiPolicy::Disabled,
            ..Simulation::default()
        }
        .push_args(&mut args);
        assert_eq!(strings(&args), ["-disableAI"]);

        let mut args = Vec::new();
        ServerBinding {
            port: Some(network::BindPort(NonZeroU16::new(2001).expect("nonzero"))),
            ..ServerBinding::default()
        }
        .push_args(&mut args);
        assert_eq!(strings(&args), ["-bindPort", "2001"]);
    }
}
