//! enfusion-logistics - Run re-attachment
//! ======================================
//!
//! Given a launch-id token, answer what remains of the run it labeled:
//! a live process (found by its own argv), a log on disk (found by the
//! echoed token), both, or neither. This is what makes a held-and-then
//! -dropped run addressable again — the token survives what a handle
//! does not.
//!
//! Attribution, never authority: a match here labels a process; whether
//! anything may control it is decided solely by holding a handle, which
//! this query deliberately does not take.

use std::{
    io,
    path::{Path, PathBuf},
};

use crate::launch::runtime::{
    host::EngineProcess,
    supervise::{LaunchId, find_session_log},
};

/// What remains of one launch-id's run.
#[derive(Clone, Debug)]
pub struct RunAttachment {
    /// Every live process whose own argv carries the token. Empty means
    /// "no readable process carries it" — a process whose argv cannot be
    /// read is not proven absent. More than one match remains visible
    /// rather than choosing between spoofed or duplicated evidence.
    pub live: Vec<EngineProcess>,
    /// The `console.log` echoing the token beneath the searched
    /// profile, when one exists.
    pub console_log: Option<PathBuf>,
}

/// Search the process table and one profile's session logs for a
/// launch-id token. The token is a validated [`LaunchId`], so an empty or
/// arbitrary substring search cannot be expressed.
///
/// # Errors
///
/// The process-table or log-directory read failing is an error, never an
/// empty answer — `Unsupported` off Windows. An absent log is not an error;
/// absence is the finding. Every matching process is returned so ambiguous
/// live evidence remains visible.
pub fn find_run(launch_id: &LaunchId, profile_dir: &Path) -> io::Result<RunAttachment> {
    let live = crate::launch::runtime::host::engine_processes()?
        .into_iter()
        .filter(|process| {
            process.evidence.as_ref().is_some_and(|evidence| {
                evidence.markers.launch_id.as_deref() == Some(launch_id.token())
            })
        })
        .collect();
    Ok(RunAttachment {
        live,
        console_log: find_session_log(profile_dir, launch_id.token())?,
    })
}
