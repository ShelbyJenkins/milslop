//! Launch options for the game executable's three modes.
//!
//! The mode itself — plain client, listen server, join — is
//! [`crate::launch::GameMode`]'s enum, so a launch cannot spell `-world`
//! and `-client` together, or host and join at once: the shapes do not
//! compose. What lives here is the option surface, split by where an
//! option is meaningful. [`GameOptions`] applies to the executable in
//! every mode; [`ListenOptions`] only to a process that hosts;
//! [`JoinOptions`] only to a process that connects. Putting a binding on
//! a join or a connect identity on a listen server is therefore not a
//! validation failure but a type error.

use std::ffi::OsString;

use crate::launch::{
    arguments::{network, session},
    options::{
        BackendOptions, EngineData, FailureHandling, LogOptions, Presentation, ReplicationTuning,
        ScriptOptions, ServerBinding, SessionPersistence, Simulation, push_flag, push_value,
    },
};

/// Options every game-executable mode accepts.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct GameOptions {
    /// A helper installed under the launch profile's add-ons directory.
    pub helper: Option<crate::ModId>,
    pub presentation: Presentation,
    pub logs: LogOptions,
    pub failure: FailureHandling,
    pub simulation: Simulation,
    pub persistence: SessionPersistence,
    pub scripting: ScriptOptions,
    pub backend: BackendOptions,
    pub engine_data: EngineData,
}

impl Default for GameOptions {
    /// The live-proven baseline (`LAUNCH_ARGS.md` §8.1): splash skipped,
    /// error dialogs disabled, crash reporter disabled. Everything else
    /// stays engine-default.
    fn default() -> Self {
        Self {
            helper: None,
            presentation: Presentation {
                no_splash: true,
                ..Presentation::default()
            },
            failure: FailureHandling {
                no_dialogs: true,
                disable_crash_reporter: true,
                ..FailureHandling::default()
            },
            logs: LogOptions::default(),
            simulation: Simulation::default(),
            persistence: SessionPersistence::default(),
            scripting: ScriptOptions::default(),
            backend: BackendOptions::default(),
            engine_data: EngineData::default(),
        }
    }
}

impl GameOptions {
    pub(crate) fn push_args(&self, args: &mut Vec<OsString>) {
        self.presentation.push_args(args);
        self.logs.push_args(args);
        self.failure.push_args(args);
        self.simulation.push_args(args);
        self.persistence.push_args(args);
        self.scripting.push_args(args);
        self.backend.push_args(args);
        self.engine_data.push_args(args);
    }
}

/// Options only a hosting process has: the socket it binds, the
/// replication it serves, and the session shape it enforces.
#[derive(Clone, Debug, Default, Eq, PartialEq)]
pub struct ListenOptions {
    pub binding: ServerBinding,
    pub replication: ReplicationTuning,
    pub player_limits: Option<session::PlayerLimits>,

    /// `-enableNightGrain` enables night grain in multiplayer (dedicated
    /// or hosted). Single player always has night grain disabled.
    pub night_grain: bool,
}

impl ListenOptions {
    pub(crate) fn push_args(&self, args: &mut Vec<OsString>) {
        self.binding.push_args(args);
        self.replication.push_args(args);
        if let Some(limits) = &self.player_limits {
            let value = limits
                .0
                .iter()
                .map(ToString::to_string)
                .collect::<Vec<_>>()
                .join(",");
            push_value(args, "-playerLimits", value);
        }
        if self.night_grain {
            push_flag(args, "-enableNightGrain");
        }
    }
}

/// Who the joining player is to the server.
#[derive(Clone, Debug, Default, Eq, PartialEq)]
pub enum ServerIdentity {
    #[default]
    Anonymous,
    Player(session::UserName),
    Admin {
        user_name: session::UserName,
        password: session::AdminPassword,
    },
}

/// Replication-validation switches for a joining client.
///
/// Every switch here only works on the diag executable, which is the one
/// image this crate launch-qualifies anyway.
#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
pub struct ConnectionValidation {
    pub timeout: Option<network::RplTimeoutMs>,

    /// `-rpl-timeout-disable` disables the client/server timeout.
    /// Strictly for debugging: a dead connection then degrades the
    /// server until it runs out of memory.
    pub disable_timeout: bool,

    /// `-rpl-validation-rdb-disable` disables the validation of the
    /// client's resource database. Data mismatch may bring undefined
    /// behaviour.
    pub disable_resource_database: bool,

    /// `-rpl-validation-scr-disable` disables the validation of the
    /// client's scripts checksum.
    pub disable_scripts: bool,

    /// `-rpl-validation-version-disable` disables the validation of the
    /// client's executable version.
    pub disable_version: bool,

    /// `-rpl-validation-devbin-disable` allows mixing developer and
    /// non-developer binaries in one session.
    pub disable_developer_binary: bool,
}

/// Options only a joining process has: who it is and what validation it
/// runs against the server.
#[derive(Clone, Debug, Default, Eq, PartialEq)]
pub struct JoinOptions {
    pub identity: ServerIdentity,
    pub validation: ConnectionValidation,
}

impl JoinOptions {
    pub(crate) fn push_args(&self, args: &mut Vec<OsString>) {
        match &self.identity {
            ServerIdentity::Anonymous => {}
            ServerIdentity::Player(user_name) => {
                push_value(args, "-userName", user_name.0.as_str());
            }
            ServerIdentity::Admin {
                user_name,
                password,
            } => {
                push_value(args, "-userName", user_name.0.as_str());
                push_value(args, "-adminPassword", password.0.expose());
            }
        }
        let validation = &self.validation;
        if let Some(timeout) = &validation.timeout {
            push_value(args, "-rpl-timeout-ms", timeout.0.to_string());
        }
        if validation.disable_timeout {
            push_flag(args, "-rpl-timeout-disable");
        }
        if validation.disable_resource_database {
            push_flag(args, "-rpl-validation-rdb-disable");
        }
        if validation.disable_scripts {
            push_flag(args, "-rpl-validation-scr-disable");
        }
        if validation.disable_version {
            push_flag(args, "-rpl-validation-version-disable");
        }
        if validation.disable_developer_binary {
            push_flag(args, "-rpl-validation-devbin-disable");
        }
    }
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    reason = "game argument tests use fail-fast extraction to expose invalid test setup"
)]
mod tests {
    use super::*;

    fn strings(args: &[OsString]) -> Vec<String> {
        args.iter()
            .map(|arg| arg.to_string_lossy().into_owned())
            .collect()
    }

    /// The default game options serialize to exactly the proven baseline
    /// argv — the flags every live pass ran with, nothing else.
    #[test]
    fn default_game_options_are_the_proven_baseline() {
        let mut args = Vec::new();
        GameOptions::default().push_args(&mut args);
        assert_eq!(
            strings(&args),
            ["-noSplash", "-noThrow", "-disableCrashReporter"]
        );
    }

    #[test]
    fn join_identity_and_validation_serialize_only_what_is_set() {
        let mut args = Vec::new();
        JoinOptions::default().push_args(&mut args);
        assert_eq!(args, Vec::<OsString>::new());

        let mut args = Vec::new();
        JoinOptions {
            identity: ServerIdentity::Player(session::UserName(
                crate::launch::arguments::value::ListName::parse("-userName", "duct")
                    .expect("valid name"),
            )),
            validation: ConnectionValidation {
                disable_version: true,
                ..ConnectionValidation::default()
            },
        }
        .push_args(&mut args);
        assert_eq!(
            strings(&args),
            ["-userName", "duct", "-rpl-validation-version-disable"]
        );
    }
}
