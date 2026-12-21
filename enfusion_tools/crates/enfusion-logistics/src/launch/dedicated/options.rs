//! Launch options for the dedicated server.

use std::ffi::OsString;

use crate::launch::{
    arguments::{display, logging, session},
    options::{
        BackendOptions, EngineData, FailureHandling, LogOptions, ReplicationTuning, ScriptOptions,
        SessionPersistence, Simulation, push_flag, push_value,
    },
};

/// Options for the dedicated-server executable.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct DedicatedOptions {
    /// A helper installed under the launch profile for a checkout launch.
    pub helper: Option<crate::ModId>,
    pub replication: ReplicationTuning,
    pub simulation: Simulation,
    pub persistence: SessionPersistence,
    pub logs: LogOptions,
    pub failure: FailureHandling,
    pub scripting: ScriptOptions,
    pub backend: BackendOptions,
    pub engine_data: EngineData,

    /// `-maxFPS` — a headless server without a cap burns a core for
    /// nothing, so the default caps it.
    pub max_fps: Option<display::MaxFps>,

    /// `-logStats` performance logging, with an optional interval.
    pub log_stats: Option<logging::LogStats>,

    /// `-autoreload` reloads the scenario when the session ends.
    pub autoreload: Option<session::Autoreload>,

    /// `-playerLimits` per-faction player caps.
    pub player_limits: Option<session::PlayerLimits>,

    /// `-logVoting` logs the voting system's activity.
    pub log_voting: bool,

    /// `-autoshutdown` ensures the correct server shutdown process.
    pub autoshutdown: bool,

    /// `-listScenarios` prints scenario `.conf` paths into the log.
    pub list_scenarios: bool,

    /// `-enableNightGrain` enables night grain in multiplayer.
    pub night_grain: bool,
}

impl Default for DedicatedOptions {
    /// The live-proven baseline (`LAUNCH_ARGS.md` §9.1): FPS capped at
    /// 30, error dialogs disabled, crash reporter disabled.
    #[expect(
        clippy::expect_used,
        reason = "the literal default frame rate of 30 is nonzero"
    )]
    fn default() -> Self {
        Self {
            helper: None,
            replication: ReplicationTuning::default(),
            simulation: Simulation::default(),
            persistence: SessionPersistence::default(),
            logs: LogOptions::default(),
            failure: FailureHandling {
                no_dialogs: true,
                disable_crash_reporter: true,
                ..FailureHandling::default()
            },
            scripting: ScriptOptions::default(),
            backend: BackendOptions::default(),
            engine_data: EngineData::default(),
            max_fps: Some(display::MaxFps(
                std::num::NonZeroU32::new(30).expect("thirty is not zero"),
            )),
            log_stats: None,
            autoreload: None,
            player_limits: None,
            log_voting: false,
            autoshutdown: false,
            list_scenarios: false,
            night_grain: false,
        }
    }
}

impl DedicatedOptions {
    pub(crate) fn push_args(&self, args: &mut Vec<OsString>) {
        if let Some(fps) = &self.max_fps {
            push_value(args, "-maxFPS", fps.0.to_string());
        }
        self.replication.push_args(args);
        self.simulation.push_args(args);
        self.persistence.push_args(args);
        self.logs.push_args(args);
        self.failure.push_args(args);
        self.scripting.push_args(args);
        self.backend.push_args(args);
        self.engine_data.push_args(args);
        match &self.log_stats {
            None => {}
            Some(logging::LogStats(None)) => push_flag(args, "-logStats"),
            Some(logging::LogStats(Some(interval))) => {
                push_value(args, "-logStats", interval.to_string());
            }
        }
        if let Some(autoreload) = &self.autoreload {
            push_value(args, "-autoreload", autoreload.to_string());
        }
        if let Some(limits) = &self.player_limits {
            let value = limits
                .0
                .iter()
                .map(ToString::to_string)
                .collect::<Vec<_>>()
                .join(",");
            push_value(args, "-playerLimits", value);
        }
        if self.log_voting {
            push_flag(args, "-logVoting");
        }
        if self.autoshutdown {
            push_flag(args, "-autoshutdown");
        }
        if self.list_scenarios {
            push_flag(args, "-listScenarios");
        }
        if self.night_grain {
            push_flag(args, "-enableNightGrain");
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    /// The default dedicated options serialize to exactly the proven
    /// baseline argv the live suite hosts with.
    #[test]
    fn default_dedicated_options_are_the_proven_baseline() {
        let mut args = Vec::new();
        DedicatedOptions::default().push_args(&mut args);
        let args: Vec<String> = args
            .iter()
            .map(|arg| arg.to_string_lossy().into_owned())
            .collect();
        assert_eq!(args, ["-maxFPS", "30", "-noThrow", "-disableCrashReporter"]);
    }
}
