//! duct-ops-enfusion - Log severity and signature selection
//! =======================================================

use std::collections::BTreeSet;

use enfusion_logistics::launch::runtime::log::triage;

use super::*;

#[derive(Clone, Copy, Debug, Eq, Ord, PartialEq, PartialOrd, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum Level {
    Info,
    Warning,
    Error,
    Fatal,
}

#[derive(Clone, Debug)]
pub struct Levels(BTreeSet<Level>);

impl Default for Levels {
    fn default() -> Self {
        Self(BTreeSet::from([Level::Error, Level::Fatal]))
    }
}

impl FromStr for Levels {
    type Err = &'static str;

    fn from_str(value: &str) -> Result<Self, Self::Err> {
        let mut levels = BTreeSet::new();
        for name in value.split(',') {
            let level = match name {
                "info" => Level::Info,
                "warning" => Level::Warning,
                "error" => Level::Error,
                "fatal" => Level::Fatal,
                _ => {
                    return Err(
                        "expected a comma-separated selection of info, warning, error or fatal",
                    );
                }
            };
            if !levels.insert(level) {
                return Err("levels must not contain duplicate severities");
            }
        }
        Ok(Self(levels))
    }
}

#[derive(Clone, Debug)]
pub struct Pattern(String);

impl FromStr for Pattern {
    type Err = &'static str;

    fn from_str(value: &str) -> Result<Self, Self::Err> {
        if value.is_empty() {
            return Err("pattern must not be empty");
        }
        Ok(Self(value.to_lowercase()))
    }
}

pub enum FilterMode {
    Entries(Levels),
    SignaturesOnly,
}

pub struct Filter {
    pub mode: FilterMode,
    pub pattern: Option<Pattern>,
}

#[derive(Clone, Copy, Debug, Eq, Ord, PartialEq, PartialOrd, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum LogKind {
    Console,
    Error,
}

#[derive(Debug, Serialize)]
pub struct Entry {
    pub log: LogKind,
    pub line_number: usize,
    pub level: Level,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub signal: Option<&'static str>,
    pub line: String,
}

impl Filter {
    pub(super) fn entry(&self, line: &str, line_number: usize, log: LogKind) -> Option<Entry> {
        if self
            .pattern
            .as_ref()
            .is_some_and(|p| !line.to_lowercase().contains(&p.0))
        {
            return None;
        }
        let level = if line.contains("(F):") {
            Level::Fatal
        } else if line.contains("(E):") {
            Level::Error
        } else if line.contains("(W):") {
            Level::Warning
        } else {
            Level::Info
        };
        let signal = triage(line)
            .first()
            .map(|finding| signal_name(finding.signal));
        if signal.is_none()
            && !matches!(&self.mode, FilterMode::Entries(levels) if levels.0.contains(&level))
        {
            return None;
        }
        Some(Entry {
            log,
            line_number,
            level,
            signal,
            line: redact(line.trim()),
        })
    }
}

pub(super) const fn signal_name(signal: LogSignal) -> &'static str {
    match signal {
        LogSignal::CliParams => "cli_params",
        LogSignal::WorldLoaded => "world_loaded",
        LogSignal::UnknownApiFunc => "unknown_api_func",
        LogSignal::ApiCallFailed => "api_call_failed",
        LogSignal::AddonDependencyFailure => "addon_dependency_failure",
        LogSignal::ScriptModuleCompileFailure => "script_module_compile_failure",
        LogSignal::GamelibInitFailure => "gamelib_init_failure",
        LogSignal::Crashed => "crashed",
        LogSignal::CrashReporterStarted => "crash_reporter_started",
        LogSignal::ScriptError => "script_error",
        LogSignal::StartupComplete => "startup_complete",
        LogSignal::GameEnteredMenu => "game_entered_menu",
        LogSignal::GameWorldNotFound => "game_world_not_found",
        LogSignal::GameAddonMissing => "game_addon_missing",
        LogSignal::GameMissionLoaded => "game_mission_loaded",
        LogSignal::MilSlopHostStarted => "mil_slop_host_started",
        LogSignal::GameNoGameMode => "game_no_game_mode",
        LogSignal::ServerAddonsReady => "server_addons_ready",
        LogSignal::JoinConnectFailed => "join_connect_failed",
        LogSignal::JoinAddressMissing => "join_address_missing",
        LogSignal::GameInitFailed => "game_init_failed",
    }
}
