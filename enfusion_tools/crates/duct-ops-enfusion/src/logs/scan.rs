//! duct-ops-enfusion - Session inventory and globally bounded entries
//! ================================================================

use std::{collections::BTreeMap, fs, io::Read as _};

use super::*;

#[derive(Debug, Serialize)]
#[serde(tag = "state", rename = "listed")]
pub struct ListedLogs {
    pub observed_at: String,
    pub total_sessions: usize,
    pub omitted_sessions: usize,
    pub gaps: Vec<Gap>,
    pub sessions: Vec<ListedSession>,
}

#[derive(Debug, Serialize)]
#[serde(tag = "state", rename = "scanned")]
pub struct LogScan {
    pub observed_at: String,
    pub total_sessions: usize,
    pub omitted_sessions: usize,
    pub total_entries: usize,
    pub omitted_entries: usize,
    pub gaps: Vec<Gap>,
    pub sessions: Vec<ScannedSession>,
}

#[derive(Debug, Serialize)]
pub struct ListedSession {
    pub role: Role,
    pub console_log: LogFile,
    pub error_log: LogFile,
}

#[derive(Debug, Serialize)]
pub struct ScannedSession {
    #[serde(flatten)]
    pub session: ListedSession,
    pub entries: Vec<Entry>,
}

#[derive(Debug, Serialize)]
#[serde(tag = "status", rename_all = "snake_case")]
pub enum LogFile {
    Missing {
        path: String,
    },
    Unreadable {
        path: String,
        message: String,
    },
    #[serde(untagged)]
    Scanned(ScannedLog),
}

#[derive(Debug, Serialize)]
#[serde(tag = "status", rename = "scanned")]
pub struct ScannedLog {
    pub path: String,
    pub line_count: usize,
    pub modified_at: String,
}

impl LogKind {
    pub(super) const fn filename(self) -> &'static str {
        match self {
            Self::Console => "console.log",
            Self::Error => "error.log",
        }
    }
}

impl ScannedLog {
    pub(super) fn load(session_dir: &Path, kind: LogKind) -> Result<(Self, String), Refusal> {
        let path = session_dir.join(kind.filename());
        let name = path_text(&path)?;
        let read_failure = |source| Refusal::ArtifactRead {
            path: redact(&name),
            source,
        };
        let directory = fs::canonicalize(session_dir).map_err(read_failure)?;
        let resolved = fs::canonicalize(&path).map_err(read_failure)?;
        if resolved.parent() != Some(&directory)
            || !resolved
                .file_name()
                .is_some_and(|n| n.eq_ignore_ascii_case(kind.filename()))
        {
            return Err(Refusal::ArtifactOutsideSession {
                path: redact(&name),
            });
        }
        let mut file = fs::File::open(resolved).map_err(read_failure)?;
        let mut contents = String::new();
        file.read_to_string(&mut contents).map_err(read_failure)?;
        let time = file
            .metadata()
            .and_then(|m| m.modified())
            .map_err(read_failure)?;
        let modified = Timestamp::try_from(time)
            .map_err(io::Error::other)
            .map_err(read_failure)?;
        Ok((
            Self {
                path: name,
                line_count: contents.lines().count(),
                modified_at: timestamp(modified),
            },
            contents,
        ))
    }
}

impl ListedSession {
    fn observe(
        session: &Session,
        gaps: &mut Vec<Gap>,
        mut visit: impl FnMut(LogKind, &str),
    ) -> Result<Self, Refusal> {
        let mut observe = |kind: LogKind| {
            let failure = match ScannedLog::load(session.log.session_dir(), kind) {
                Ok((file, contents)) => {
                    visit(kind, &contents);
                    return Ok(LogFile::Scanned(file));
                }
                Err(failure) => failure,
            };
            let path = path_text(&session.log.session_dir().join(kind.filename()))?;
            let message = if let Refusal::ArtifactRead { source, .. } = failure {
                if source.kind() == io::ErrorKind::NotFound {
                    return Ok(LogFile::Missing { path });
                }
                redact(&source.to_string())
            } else if matches!(failure, Refusal::ArtifactOutsideSession { .. }) {
                failure.to_string()
            } else {
                return Err(failure);
            };
            gaps.push(Gap::new(
                session.role,
                "log_unreadable",
                Some(path.clone()),
                None,
                &message,
            ));
            Ok(LogFile::Unreadable { path, message })
        };
        Ok(Self {
            role: session.role,
            console_log: observe(LogKind::Console)?,
            error_log: observe(LogKind::Error)?,
        })
    }
}

impl ListedLogs {
    pub fn list(profiles: &[LogProfile], max_sessions: Limit<100>) -> Result<Self, Refusal> {
        let mut catalog = Catalog::observe(profiles, Order::Chronological)?;
        let total_sessions = catalog.sessions.len();
        let omitted_sessions = catalog.select(max_sessions)?;
        let sessions = catalog
            .sessions
            .iter()
            .map(|s| ListedSession::observe(s, &mut catalog.gaps, |_, _| {}))
            .collect::<Result<_, _>>()?;
        Ok(Self {
            observed_at: timestamp(Timestamp::now()),
            total_sessions,
            omitted_sessions,
            gaps: Gap::ordered(catalog.gaps),
            sessions,
        })
    }
}

impl LogScan {
    pub fn scan(
        profiles: &[LogProfile],
        max_sessions: Limit<100>,
        max_entries: Limit<1000>,
        filter: &Filter,
    ) -> Result<Self, Refusal> {
        let mut catalog = Catalog::observe(profiles, Order::LiveFirst)?;
        let total_sessions = catalog.sessions.len();
        let omitted_sessions = catalog.select(max_sessions)?;
        let mut sessions = Vec::new();
        let mut newest = BTreeMap::new();
        let mut total_entries = 0_usize;
        for (index, session) in catalog.sessions.iter().enumerate() {
            let name = session
                .log
                .session_dir()
                .file_name()
                .and_then(|s| s.to_str())
                .unwrap_or_default();
            let mut parts = name.split('_').skip(1);
            let date = parts.next().unwrap_or_default();
            let session_time = parts.next().unwrap_or_default().replace('-', ":");
            let files = ListedSession::observe(session, &mut catalog.gaps, |kind, contents| {
                for (number, line) in (1..).zip(contents.lines()) {
                    if let Some(entry) = filter.entry(line, number, kind) {
                        total_entries = total_entries.saturating_add(1);
                        let time = line
                            .split_whitespace()
                            .next()
                            .filter(|t| t.contains(':'))
                            .unwrap_or(&session_time);
                        newest.insert((date, time.to_owned(), name, index, kind, number), entry);
                        if newest.len() > max_entries.0.get() {
                            newest.pop_first();
                        }
                    }
                }
            })?;
            sessions.push(ScannedSession {
                session: files,
                entries: Vec::new(),
            });
        }
        let omitted_entries = total_entries.saturating_sub(newest.len());
        for ((_, _, _, index, _, _), entry) in newest {
            #[expect(
                clippy::indexing_slicing,
                reason = "each index belongs to the session pushed during the same enumeration"
            )]
            sessions[index].entries.push(entry);
        }
        debug_assert_eq!(
            sessions.iter().map(|s| s.entries.len()).sum::<usize>(),
            total_entries.min(max_entries.0.get()),
            "global entry limit must retain the exact bounded count"
        );
        Ok(Self {
            observed_at: timestamp(Timestamp::now()),
            total_sessions,
            omitted_sessions,
            total_entries,
            omitted_entries,
            gaps: Gap::ordered(catalog.gaps),
            sessions,
        })
    }
}
