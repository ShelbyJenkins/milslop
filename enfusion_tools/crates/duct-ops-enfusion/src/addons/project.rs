//! duct-ops-enfusion - Project dependencies
//! =======================================

use std::{fs, path::PathBuf};

use enfusion_logistics::{
    AddonLocation, DependencyFinding, GprojIdentity, read_gproj_text, resolve_dependencies,
};

use super::*;

#[derive(Debug, Serialize)]
#[serde(tag = "state", rename = "resolved")]
pub struct ProjectDependencies {
    pub id: Option<String>,
    pub guid: Option<ModId>,
    pub declared_dependencies: Vec<ModId>,
    pub resolved_dependencies: Vec<ResolvedDependency>,
    pub findings: Vec<DependencyFinding>,
    pub blocked: bool,
    pub roots_searched: Vec<String>,
}

#[derive(Debug, Serialize)]
pub struct ResolvedDependency {
    pub guid: ModId,
    pub source: DependencySource,
    pub path: String,
}

#[derive(Debug, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum DependencySource {
    Installed,
    Gproj,
}

impl ProjectDependencies {
    pub fn resolve(gproj: &AbsolutePath, addon_dirs: &[AbsolutePath]) -> Result<Self, Refusal> {
        let read_failure = |source| Refusal::ProjectRead {
            path: EnginePath::plain(gproj.as_ref()),
            source,
        };
        let canonical = fs::canonicalize(gproj).map_err(|cause| read_failure(cause.into()))?;
        let identity = GprojIdentity::parse(&read_gproj_text(&canonical).map_err(read_failure)?);
        let inventory = inventory::scan(addon_dirs)?;
        let mut resolution = resolve_dependencies(&canonical, &identity, &inventory);
        let blocked = resolution.is_blocked();
        for finding in &mut resolution.findings {
            let plain = |path: &mut PathBuf| *path = EnginePath::plain(path).into();
            match finding {
                DependencyFinding::Ambiguous { locations, .. } => {
                    locations.iter_mut().for_each(plain);
                }
                DependencyFinding::TargetGuidMissing { gproj } => plain(gproj),
                DependencyFinding::TargetCollision {
                    canonical, others, ..
                } => {
                    plain(canonical);
                    others.iter_mut().for_each(plain);
                }
                DependencyFinding::Missing { .. } | DependencyFinding::MalformedGuid { .. } => {}
            }
        }
        Ok(Self {
            id: identity.id,
            guid: identity.guid,
            declared_dependencies: identity.dependencies,
            resolved_dependencies: resolution
                .resolved
                .iter()
                .map(|dep| ResolvedDependency {
                    guid: dep.guid,
                    source: match dep.location {
                        AddonLocation::Installed(_) => DependencySource::Installed,
                        AddonLocation::Gproj(_) => DependencySource::Gproj,
                    },
                    path: EnginePath::plain(dep.location.path()),
                })
                .collect(),
            findings: resolution.findings,
            blocked,
            roots_searched: inventory::roots(&inventory),
        })
    }
}
