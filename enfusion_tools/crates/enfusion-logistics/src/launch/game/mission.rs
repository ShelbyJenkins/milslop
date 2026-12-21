//! An explicit mission wins. Automatic selection requires a single local mission.

use std::{
    fs,
    io::Read,
    path::{Path, PathBuf},
};

use crate::{
    EngineRole, LaunchPlan, MissionScanErr, ParamErr,
    addons::project::MAX_MISSION_BYTES,
    enumerate_missions,
    host_path::HostPath,
    launch::{EnginePath, arguments::session::World},
    resource::{metadata_resource_name, resource_name_parts},
};

/// A mission or scenario reference in the engine's resource form,
/// ready to be passed as `-world` or written as a configuration's
/// `scenarioId`.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct MissionRef(World);

impl MissionRef {
    /// An operator-supplied reference, taken as given after lexical
    /// validation.
    ///
    /// Published scenarios require an explicit resource reference.
    pub fn explicit(raw: impl Into<String>) -> Result<Self, ParamErr<String>> {
        World::try_from(raw.into()).map(Self)
    }

    /// Auto-select the plan target's only mission.
    ///
    /// Dedicated scenarios use the mission's resource GUID from its sidecar.
    /// Clients can resolve the bare path even when no sidecar exists.
    pub fn auto(plan: &LaunchPlan) -> Result<Self, MissionSelectErr> {
        let project = &plan.target().path;
        let mission = Self::auto_from(project)?;
        if plan.role() != EngineRole::Dedicated {
            return Ok(mission);
        }

        let meta = project.join(format!("{}.meta", mission.as_str()));
        let unreadable = |source| MissionScanErr::Io {
            path: EnginePath::plain(&meta).into(),
            source,
        };
        let info = fs::symlink_metadata(&meta).map_err(unreadable)?;
        if !info.is_file() || HostPath::is_reparse(&info) || info.len() > MAX_MISSION_BYTES {
            return Err(ParamErr::new(
                "mission metadata",
                EnginePath::plain(&meta),
                "expected a regular file up to 4 MiB",
            )
            .into());
        }
        let mut text = String::new();
        fs::File::open(&meta)
            .map_err(unreadable)?
            .take(MAX_MISSION_BYTES)
            .read_to_string(&mut text)
            .map_err(unreadable)?;
        let (guid, _) = metadata_resource_name(&text)
            .and_then(resource_name_parts)
            .filter(|(_, path)| path.eq_ignore_ascii_case(mission.as_str()))
            .ok_or_else(|| {
                ParamErr::new(
                    "mission metadata",
                    EnginePath::plain(&meta),
                    "expected a resource GUID and the selected mission path in Name",
                )
            })?;
        Ok(Self::explicit(format!(
            "{{{}}}{}",
            guid.to_ascii_uppercase(),
            mission.as_str()
        ))?)
    }

    fn auto_from(project: &Path) -> Result<Self, MissionSelectErr> {
        let project = project.to_path_buf();
        let missions = enumerate_missions(&project)?;
        let mission = match missions.as_slice() {
            [only] => only,
            [] => return Err(MissionSelectErr::NoMissions { project }),
            _ => {
                return Err(MissionSelectErr::Ambiguous { project, missions });
            }
        };

        let path = mission.to_str().ok_or_else(|| {
            ParamErr::new(
                "-world",
                mission.display().to_string(),
                "the mission path is not valid UTF-8",
            )
        })?;
        Ok(Self::explicit(
            path.replace(std::path::MAIN_SEPARATOR, "/"),
        )?)
    }

    /// The reference text.
    #[must_use]
    pub fn as_str(&self) -> &str {
        self.0.0.as_str()
    }
}

/// Why no mission reference could be settled for a launch.
#[derive(Debug, thiserror::Error)]
pub enum MissionSelectErr {
    /// The target's mission area could not be enumerated.
    #[error(transparent)]
    Scan(#[from] MissionScanErr),

    /// The target holds no missions, so there is nothing to select.
    #[error("'{}' holds no Missions/*.conf to auto-select; pass a reference explicitly", project.display())]
    NoMissions { project: PathBuf },

    /// The target holds several missions and nothing distinguishes them.
    #[error(
        "'{}' holds {} missions and auto-selection demands exactly one; pass one explicitly: {}",
        project.display(),
        missions.len(),
        missions.iter().map(|m| m.display().to_string()).collect::<Vec<_>>().join(", ")
    )]
    Ambiguous {
        project: PathBuf,
        missions: Vec<PathBuf>,
    },

    /// The constructed reference is not a legal parameter value.
    #[error(transparent)]
    Reference(#[from] ParamErr<String>),
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    reason = "mission parser tests use Result and Option extraction as assertion oracles"
)]
mod tests {
    use super::*;

    fn project_with(missions: &[&str]) -> tempfile::TempDir {
        let temp = tempfile::tempdir().expect("temp dir");
        for mission in missions {
            let path = temp.path().join("Missions").join(mission);
            std::fs::create_dir_all(path.parent().expect("parent")).expect("dirs");
            std::fs::write(&path, "{}").expect("write mission");
        }
        temp
    }

    #[test]
    fn exactly_one_mission_builds_a_bare_relative_reference() {
        let temp = project_with(&["Only_Skirmish.conf"]);
        let reference = MissionRef::auto_from(temp.path()).expect("one mission selects itself");
        assert_eq!(
            reference.as_str(),
            "Missions/Only_Skirmish.conf",
            "the reference uses forward slashes whatever the host separator is"
        );
        assert!(
            !reference.as_str().starts_with('{'),
            "a client can select the mission without metadata"
        );
    }

    #[test]
    fn none_or_several_missions_refuse_selection() {
        let empty = project_with(&[]);
        assert!(matches!(
            MissionRef::auto_from(empty.path()),
            Err(MissionSelectErr::NoMissions { .. })
        ));

        let several = project_with(&["A.conf", "B.conf"]);
        let error =
            MissionRef::auto_from(several.path()).expect_err("guessing between missions refuses");
        assert!(
            matches!(&error, MissionSelectErr::Ambiguous { missions, .. } if missions.len() == 2),
            "{error:?}"
        );
    }

    #[test]
    fn explicit_references_parse_and_malformed_ones_refuse() {
        MissionRef::explicit("{ECC61978EDCC2B5A}Missions/23_Campaign.conf")
            .expect("the GUID-braced form is accepted");
        MissionRef::explicit("Missions/23_Campaign.conf")
            .expect("the bare relative form is accepted; the engine resolves it");
        MissionRef::explicit("").expect_err("an empty reference refuses");
        MissionRef::explicit("Missions/bad\u{7}.conf").expect_err("control characters refuse");
    }
}
