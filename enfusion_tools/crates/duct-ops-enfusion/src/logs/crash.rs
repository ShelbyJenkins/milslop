use enfusion_logistics::{GameProcessKind, launch::runtime::log::triage};

use super::*;

#[derive(Debug, Serialize)]
pub struct CrashEvidence {
    signal: &'static str,
    line_number: usize,
    line: String,
    path: String,
}

impl CrashEvidence {
    pub(crate) fn read(role: GameProcessKind, console: &Path) -> Option<Self> {
        let session = console.parent()?;
        [LogKind::Console, LogKind::Error]
            .into_iter()
            .find_map(|kind| {
                let (file, contents) = ScannedLog::load(session, kind).ok()?;
                triage(&contents).into_iter().find_map(|finding| {
                    let signal = if matches!(
                        finding.signal,
                        LogSignal::Crashed | LogSignal::GameInitFailed
                    ) || (role == GameProcessKind::DedicatedServer
                        && finding.signal == LogSignal::GamelibInitFailure)
                    {
                        entries::signal_name(finding.signal)
                    } else if role == GameProcessKind::DedicatedServer
                        && finding.signal == LogSignal::GameAddonMissing
                    {
                        "addon_missing"
                    } else {
                        return None;
                    };
                    Some(Self {
                        signal,
                        line_number: finding.line_number,
                        line: redact(&finding.line),
                        path: file.path.clone(),
                    })
                })
            })
    }
}
