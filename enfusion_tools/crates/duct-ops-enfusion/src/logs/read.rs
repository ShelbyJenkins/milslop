//! duct-ops-enfusion - Window of a discovered console or error log
//! ==============================================================

use enfusion_logistics::LogWindow;

use super::*;

#[derive(Debug, Serialize)]
#[serde(tag = "state", rename = "retrieved")]
pub struct LogRead {
    pub observed_at: String,
    pub role: Role,
    pub log: ScannedLog,
    pub from_line: NonZeroUsize,
    pub scanned_line_count: usize,
    pub entries: Vec<Entry>,
    pub next_line: NonZeroUsize,
    pub at_end: bool,
    pub gaps: Vec<Gap>,
}

impl LogRead {
    pub fn read(
        profiles: &[LogProfile],
        path: &AbsolutePath,
        from_line: NonZeroUsize,
        max_lines: Limit<1000>,
        filter: &Filter,
    ) -> Result<Self, Refusal> {
        let catalog = Catalog::observe(profiles, Order::Chronological)?;
        let name = path_text(path.as_ref())?;
        let path = Path::new(&name);
        let mut matches = catalog.sessions.iter().filter_map(|session| {
            let kind = if session.log.console_log() == path {
                LogKind::Console
            } else if session.log.session_dir().join("error.log") == path {
                LogKind::Error
            } else {
                return None;
            };
            Some((session, kind))
        });
        let Some((session, kind)) = matches.next() else {
            return Err(Refusal::ArtifactNotDiscovered {
                path: redact(&name),
                detail: catalog
                    .gaps
                    .iter()
                    .filter_map(|gap| {
                        gap.path
                            .as_ref()
                            .map(|p| format!(". {}: {}", redact(p), gap.message))
                    })
                    .collect(),
            });
        };
        let additional = matches.count();
        if additional > 0 {
            return Err(Refusal::ArtifactAmbiguous {
                path: redact(&name),
                matches: additional.saturating_add(1),
            });
        }
        let (log, contents) = ScannedLog::load(session.log.session_dir(), kind)?;
        let window = LogWindow::read_from(contents.as_bytes(), from_line, max_lines.0).map_err(
            |source| Refusal::ArtifactRead {
                path: redact(&log.path),
                source,
            },
        )?;
        let entries = window
            .lines
            .iter()
            .zip(from_line.get()..)
            .filter_map(|(line, number)| filter.entry(line, number, kind))
            .collect();
        Ok(Self {
            observed_at: timestamp(Timestamp::now()),
            role: session.role,
            log,
            from_line: window.from_line,
            scanned_line_count: window.lines.len(),
            entries,
            next_line: window.next_line,
            at_end: window.at_end,
            gaps: Gap::ordered(catalog.gaps),
        })
    }
}
