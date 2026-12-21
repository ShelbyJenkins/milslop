//! duct-ops-enfusion - Selected log profiles and their session inventory
//! ===================================================================

use std::{
    cmp::Ordering,
    collections::{BTreeMap, BTreeSet},
    fs,
    num::NonZeroU32,
    path::PathBuf,
};

use enfusion_logistics::{
    EffectiveProfile, EngineProcess, GameProcessKind, SessionSweepErr, default_profile_dir,
    launch::{LaunchId, find_run, runtime::host},
};

use super::*;

#[derive(Clone, Copy, Debug, Eq, Ord, PartialEq, PartialOrd, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum Role {
    GameClient,
    DedicatedServer,
    Workbench,
}

impl Role {
    fn of(process: &EngineProcess) -> Option<Self> {
        if process.process.is_workbench() {
            return Some(Self::Workbench);
        }
        Some(match process.process.game_kind()? {
            GameProcessKind::Client => Self::GameClient,
            GameProcessKind::DedicatedServer => Self::DedicatedServer,
        })
    }

    const fn default_product(self) -> Option<&'static str> {
        match self {
            Self::GameClient => Some("ArmaReforger"),
            Self::DedicatedServer => None,
            Self::Workbench => Some("ArmaReforgerWorkbench"),
        }
    }
}

#[derive(Clone, Debug)]
pub struct LogProfile {
    pub role: Role,
    pub directory: AbsolutePath,
}

#[derive(Clone, Debug, Eq, Ord, PartialEq, PartialOrd, Serialize)]
pub struct Gap {
    pub role: Role,
    pub code: &'static str,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub path: Option<String>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub pid: Option<NonZeroU32>,
    pub message: String,
}

impl Gap {
    pub(super) fn ordered(mut gaps: Vec<Self>) -> Vec<Self> {
        gaps.sort_by(|a, b| {
            a.role
                .cmp(&b.role)
                .then_with(|| a.code.cmp(b.code))
                .then_with(|| a.path.cmp(&b.path))
                .then_with(|| a.pid.cmp(&b.pid))
        });
        let mut seen = BTreeSet::new();
        gaps.retain(|gap| seen.insert(gap.clone()));
        gaps
    }

    pub(super) fn new(
        role: Role,
        code: &'static str,
        path: Option<String>,
        pid: Option<NonZeroU32>,
        message: &str,
    ) -> Self {
        Self {
            role,
            code,
            path,
            pid,
            message: redact(message),
        }
    }
}

#[derive(Clone, Copy, Eq, PartialEq)]
pub enum Order {
    Chronological,
    LiveFirst,
}

pub struct Session {
    pub role: Role,
    pub log: SessionLog,
    live: bool,
}

impl Session {
    fn chronological(&self, other: &Self) -> Ordering {
        self.log
            .session_dir()
            .file_name()
            .cmp(&other.log.session_dir().file_name())
            .then_with(|| self.role.cmp(&other.role))
            .then_with(|| self.log.session_dir().cmp(other.log.session_dir()))
    }
}

pub struct Catalog {
    pub sessions: Vec<Session>,
    pub gaps: Vec<Gap>,
}

impl Catalog {
    pub fn observe(profiles: &[LogProfile], order: Order) -> Result<Self, Refusal> {
        let mut gaps = Vec::new();
        let mut sources = BTreeMap::<PathBuf, Role>::new();
        for profile in profiles {
            sources
                .entry(PathBuf::from(path_text(profile.directory.as_ref())?))
                .and_modify(|role| *role = (*role).min(profile.role))
                .or_insert(profile.role);
        }
        let processes = if profiles.is_empty() {
            let processes = host::engine_processes().map_err(Refusal::EngineProcesses)?;
            Self::discover(&processes, &mut sources, &mut gaps)?;
            Some(processes)
        } else {
            None
        };
        let mut sessions = Vec::new();
        for (profile, role) in &sources {
            match SessionLog::enumerate(profile) {
                Ok(logs) => sessions.extend(logs.into_iter().map(|log| Session {
                    role: *role,
                    log,
                    live: false,
                })),
                Err(failure) => {
                    let (path, code, message) = match &failure {
                        SessionSweepErr::NoLogsRoot { profile } => (
                            profile,
                            "logs_root_missing",
                            "no supported logs directory exists beneath or beside this profile",
                        ),
                        SessionSweepErr::RootUnreadable { path, message } => {
                            (path, "logs_root_unreadable", message.as_str())
                        }
                    };
                    gaps.push(Gap::new(*role, code, Some(path_text(path)?), None, message));
                }
            }
        }
        let mut catalog = Self { sessions, gaps };
        if order == Order::LiveFirst && catalog.sessions.len() > 1 {
            match processes.map_or_else(host::engine_processes, Ok) {
                Ok(processes) => catalog.mark_live(&processes, &sources)?,
                Err(cause) => {
                    for (path, role) in &sources {
                        catalog.gaps.push(Gap::new(
                            *role,
                            "process_inventory_unavailable",
                            Some(path_text(path)?),
                            None,
                            &cause.to_string(),
                        ));
                    }
                }
            }
        }
        Ok(catalog)
    }

    fn discover(
        processes: &[EngineProcess],
        sources: &mut BTreeMap<PathBuf, Role>,
        gaps: &mut Vec<Gap>,
    ) -> Result<(), Refusal> {
        let mut include = |path: &Path, role| -> Result<(), Refusal> {
            sources
                .entry(PathBuf::from(path_text(path)?))
                .and_modify(|current| *current = (*current).min(role))
                .or_insert(role);
            Ok(())
        };
        for role in [Role::GameClient, Role::Workbench] {
            if let Some(product) = role.default_product() {
                match default_profile_dir(product) {
                    Ok(path) if path.is_absolute() => include(&path, role)?,
                    Ok(path) => {
                        gaps.push(Gap::new(
                            role,
                            "default_profile_unavailable",
                            None,
                            None,
                            &format!("default profile '{}' is relative", path_text(&path)?),
                        ));
                    }
                    Err(cause) => {
                        gaps.push(Gap::new(
                            role,
                            "default_profile_unavailable",
                            None,
                            None,
                            &cause.to_string(),
                        ));
                    }
                }
            }
        }
        for process in processes {
            let Some(role) = Role::of(process) else {
                continue;
            };
            let (code, message) = match process.evidence.as_ref().map(|e| &e.profile) {
                Some(EffectiveProfile::Explicit(path)) if Path::new(path).is_absolute() => {
                    include(Path::new(path), role)?;
                    continue;
                }
                Some(EffectiveProfile::Explicit(path)) => (
                    "relative_profile",
                    format!(
                        "the process named relative profile '{path}' and its working directory is unknown"
                    ),
                ),
                Some(EffectiveProfile::EngineDefault) if role == Role::DedicatedServer => (
                    "default_server_profile_unknown",
                    "a dedicated server has no supported default profile".to_owned(),
                ),
                Some(EffectiveProfile::EngineDefault) => continue,
                Some(EffectiveProfile::Indeterminate) => (
                    "profile_indeterminate",
                    "the process command line did not identify exactly one usable profile"
                        .to_owned(),
                ),
                None => (
                    "process_arguments_unavailable",
                    "the recognized process command line could not be read".to_owned(),
                ),
            };
            gaps.push(Gap::new(
                role,
                code,
                None,
                Some(process.process.pid),
                &message,
            ));
        }
        Ok(())
    }

    fn mark_live(
        &mut self,
        processes: &[EngineProcess],
        sources: &BTreeMap<PathBuf, Role>,
    ) -> Result<(), Refusal> {
        let mut live_dirs = BTreeSet::new();
        for process in processes {
            let Some(argv) = &process.evidence else {
                continue;
            };
            if let Some(dir) = argv.logs_dir() {
                live_dirs.extend(fs::canonicalize(dir).ok());
                continue;
            }
            let Some(id) = argv
                .markers
                .launch_id
                .as_deref()
                .and_then(|id| LaunchId::parse(id).ok())
            else {
                continue;
            };
            let mut matches = BTreeSet::new();
            for (profile, selected_role) in sources {
                match find_run(&id, profile) {
                    Ok(run) if matches!(run.live.as_slice(), [one] if one.process.pid == process.process.pid) => {
                        if let Some(dir) = run.console_log.as_deref().and_then(Path::parent) {
                            matches.extend(fs::canonicalize(dir).ok());
                        }
                    }
                    Ok(_) => {
                        matches.clear();
                        break;
                    }
                    Err(cause) => {
                        self.gaps.push(Gap::new(
                            *selected_role,
                            "log_unreadable",
                            Some(path_text(profile)?),
                            Some(process.process.pid),
                            &cause.to_string(),
                        ));
                    }
                }
            }
            if matches.len() == 1 {
                live_dirs.extend(matches);
            }
        }
        if !live_dirs.is_empty() {
            for session in &mut self.sessions {
                session.live = fs::canonicalize(session.log.session_dir())
                    .is_ok_and(|dir| live_dirs.contains(&dir));
            }
        }
        Ok(())
    }

    pub fn select(&mut self, maximum: Limit<100>) -> Result<usize, Refusal> {
        let maximum = maximum.0.get();
        let active = self.sessions.iter().filter(|s| s.live).count();
        if active > maximum {
            return Err(Refusal::LiveSessionLimit { active, maximum });
        }
        let omitted = self.sessions.len().saturating_sub(maximum);
        self.sessions
            .sort_by(|a, b| b.live.cmp(&a.live).then_with(|| b.chronological(a)));
        self.sessions.truncate(maximum);
        self.sessions
            .sort_by(|a, b| b.live.cmp(&a.live).then_with(|| a.chronological(b)));
        Ok(omitted)
    }
}
