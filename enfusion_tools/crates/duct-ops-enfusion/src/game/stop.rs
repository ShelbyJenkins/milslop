use std::{fs, io, num::NonZeroU32, path::Path};

use enfusion_logistics::{
    EffectiveProfile, StopOutcome,
    launch::{LaunchId, find_run, runtime::host},
};
use serde::Serialize;

use super::GameRole;
use crate::{Refusal, addons::AbsolutePath, logs::CrashEvidence};

#[derive(Debug, Serialize)]
#[serde(tag = "state", rename_all = "snake_case")]
pub enum Stopped {
    Stopped {
        pid: NonZeroU32,
        #[serde(flatten)]
        outcome: Outcome,
    },
    AlreadyStopped {
        #[serde(skip_serializing_if = "Option::is_none")]
        pid: Option<NonZeroU32>,
        #[serde(skip_serializing_if = "Option::is_none")]
        crash_log: Option<CrashEvidence>,
    },
}

#[derive(Debug, Serialize)]
#[serde(tag = "outcome", rename_all = "snake_case")]
pub enum Outcome {
    ClosedGracefully { waited_ms: u128 },
    EndedConcurrently { waited_ms: u128 },
    ForceKilled,
}

pub fn with_game<T>(
    role: GameRole,
    id: &LaunchId,
    profile: &AbsolutePath,
    gone: impl FnOnce(Option<NonZeroU32>, Option<&Path>) -> Result<T, Refusal>,
    live: impl FnOnce(&host::EngineProcess, Option<&Path>) -> Result<T, Refusal>,
) -> Result<T, Refusal> {
    let lookup = || {
        let mut run = find_run(id, profile.as_ref()).map_err(Refusal::GameLookup)?;
        let count = run.live.len();
        if count > 1 {
            return Err(Refusal::GameAmbiguous { count });
        }
        Ok((run.live.pop(), run.console_log))
    };
    let (process, log) = lookup()?;
    let Some(process) = process else {
        return gone(None, log.as_deref());
    };
    let pid = process.process.pid;
    // A PID may have been recycled since discovery. Pin it before verifying
    // its marker again, and keep the handle through the operation.
    #[cfg(windows)]
    let pin = host::process_creation_time(pid)
        .ok_or_else(|| io::Error::other(format!("could not read creation time of pid {pid}")))
        .and_then(|created| host::ProcessExitWatch::attach(pid, created));
    #[cfg(not(windows))]
    let pin: io::Result<()> = Err(io::ErrorKind::Unsupported.into());
    let (verified, log) = lookup()?;
    let Some(process) = verified else {
        return gone(Some(pid), log.as_deref());
    };
    if process.process.pid != pid {
        return Err(Refusal::GameLookup(io::Error::other(
            "the process carrying the launch ID changed",
        )));
    }
    let _pin = pin.map_err(Refusal::GameLookup)?;
    let evidence = process
        .evidence
        .as_ref()
        .ok_or(Refusal::GameProfile { pid })?;
    let selector = match role {
        GameRole::Standalone => Some("-world"),
        GameRole::ListenServer => Some("-server"),
        GameRole::Join if process.process.is_retail_launcher() => Some("-ductJoin"),
        GameRole::Join => Some("-client"),
        GameRole::Dedicated => None,
    };
    if process.process.game_kind() != Some(role.kind())
        || (process.process.is_retail_launcher() && role != GameRole::Join)
        || selector.is_some_and(|flag| !evidence.redacted_arguments().iter().any(|arg| arg == flag))
    {
        return Err(Refusal::GameRole {
            pid,
            image: process.process.image,
        });
    }
    let EffectiveProfile::Explicit(claim) = &evidence.profile else {
        return Err(Refusal::GameProfile { pid });
    };
    if !Path::new(claim).is_absolute()
        || fs::canonicalize(claim).map_err(Refusal::GameLookup)?
            != fs::canonicalize(profile.as_ref()).map_err(Refusal::GameLookup)?
    {
        return Err(Refusal::GameProfile { pid });
    }
    live(&process, log.as_deref())
}

impl Stopped {
    pub fn stop(role: GameRole, id: &LaunchId, profile: &AbsolutePath) -> Result<Self, Refusal> {
        let gone = |pid, console: Option<&Path>| {
            Ok(Self::AlreadyStopped {
                pid,
                crash_log: console.and_then(|path| CrashEvidence::read(role.kind(), path)),
            })
        };
        with_game(role, id, profile, gone, |process, console| {
            let pid = process.process.pid;
            #[cfg(windows)]
            if process.process.is_retail_launcher() {
                return super::Retail::close(pid, console).map_err(Refusal::GameLookup);
            }
            let stopped = host::stop_game_pid(pid, role.kind())?;
            let outcome = match stopped.outcome {
                StopOutcome::AlreadyExited => {
                    return gone(Some(pid), console);
                }
                StopOutcome::ClosedGracefully { waited } => Outcome::ClosedGracefully {
                    waited_ms: waited.as_millis(),
                },
                StopOutcome::EndedConcurrently { waited } => Outcome::EndedConcurrently {
                    waited_ms: waited.as_millis(),
                },
                StopOutcome::ForceKilled => Outcome::ForceKilled,
                #[expect(
                    clippy::unreachable,
                    reason = "only a graceful-only stop can return TimedOut"
                )]
                StopOutcome::TimedOut { .. } => {
                    unreachable!("the escalating stop policy returned a graceful-only outcome")
                }
            };
            Ok(Self::Stopped { pid, outcome })
        })
    }
}
