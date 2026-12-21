use super::*;
use enfusion_logistics::{
    AddonProvenance, GameOutcome, GprojCandidates, GprojIdentity, LaunchErr, LaunchPlan,
    PlannedAddon, ReadinessErr, find_gproj_candidates, launch::runtime::log::LogSignal,
    read_gproj_text,
};
use std::{
    fs::File,
    io::{BufRead, BufReader},
};

/// A Workshop revision selected for a run, with its path if the engine reads that copy directly.
#[derive(Debug, serde::Deserialize, Serialize)]
pub struct WorkshopRevision {
    pub id: ModId,
    pub version: AddonVersion,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub fixed_copy: Option<String>,
}

impl WorkshopRevision {
    #[must_use]
    pub fn from_addon(addon: &PlannedAddon) -> Option<Self> {
        Some(Self {
            id: addon.id,
            version: addon.version.clone()?,
            fixed_copy: matches!(
                addon.provenance,
                AddonProvenance::ProjectRoot | AddonProvenance::BaseGame
            )
            .then(|| EnginePath::plain(&addon.path)),
        })
    }

    /// Use the engine's first named dependency failure in this launch's own log.
    pub fn startup(plan: &LaunchPlan, error: &LaunchErr) -> Option<Self> {
        let LaunchErr::Readiness(readiness) = error else {
            return None;
        };
        let (log, lines) = if let ReadinessErr::FatalLogSignal {
            finding,
            console_log,
            ..
        } = readiness
        {
            if matches!(
                finding.signal,
                LogSignal::AddonDependencyFailure | LogSignal::GameAddonMissing
            ) {
                return Self::from_line(plan, &finding.line);
            }
            if !matches!(
                finding.signal,
                LogSignal::GameInitFailed | LogSignal::GamelibInitFailure
            ) {
                return None;
            }
            (console_log, finding.line_number)
        } else if let ReadinessErr::GameUnexpected {
            observed: GameOutcome::AddonMissingFatal,
            console_log: Some(log),
            ..
        } = readiness
        {
            (log, usize::MAX)
        } else {
            return None;
        };
        let line = BufReader::new(File::open(log).ok()?)
            .lines()
            .take(lines)
            .map_while(Result::ok)
            .find(|line| {
                line.contains("(E): Addon '") && line.ends_with("' can't be added")
                    || line.contains("(E): Game addon '") && line.ends_with("' not found")
            })?;
        Self::from_line(plan, &line)
    }

    fn from_line(plan: &LaunchPlan, line: &str) -> Option<Self> {
        let (_, message) = line.split_once("(E): ")?;
        let (parent, dependency) = if let Some(id) = message
            .strip_prefix("Game addon '")
            .and_then(|s| s.strip_suffix("' not found"))
        {
            (None, id)
        } else {
            let (parent, dependency) = message
                .strip_prefix("Addon '")?
                .strip_suffix("' can't be added")?
                .split_once("' dependency '")?;
            (Some(parent), dependency)
        };
        let id = dependency.parse::<ModId>().ok()?;
        if let Some(addon) = plan.resolved().iter().find(|addon| addon.id == id) {
            return Self::from_addon(addon);
        }
        let parent = parent?;
        if plan.target_identity().id.as_deref() == Some(parent) {
            return None;
        }
        let mut matches = plan.resolved().iter().filter(|addon| {
            if addon.version.is_none() {
                return addon.name.as_deref() == Some(parent);
            }
            let Ok(GprojCandidates::One(path)) = find_gproj_candidates(&addon.path) else {
                return false;
            };
            read_gproj_text(&path).is_ok_and(|text| {
                let project = GprojIdentity::parse(&text);
                project.guid == Some(addon.id) && project.id.as_deref() == Some(parent)
            })
        });
        let first = matches.next()?;
        if matches.next().is_some() {
            return None;
        }
        Self::from_addon(first)
    }
}
