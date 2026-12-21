//! duct-ops-enfusion - Installation status
//! ======================================

use std::num::NonZeroU32;

use enfusion_logistics::{EngineRole, Installation, RoleDetail, steam::Diagnostic};
use serde::Serialize;

use crate::{Refusal, report::path_text};

#[derive(Debug, Serialize)]
#[serde(tag = "state", rename = "resolved")]
pub struct InstallationStatus {
    pub game: RoleSlot,
    pub server: RoleSlot,
    pub workbench: RoleSlot,
    #[serde(skip_serializing_if = "Vec::is_empty")]
    pub install_diagnostics: Vec<Diagnostic>,
}

#[derive(Debug, Serialize)]
#[serde(untagged)]
pub enum RoleSlot {
    Resolved(InstalledRole),
    Unresolved { app_id: NonZeroU32, message: String },
}

#[derive(Debug, Serialize)]
pub struct InstalledRole {
    pub app_id: NonZeroU32,
    pub install_dir: String,
    pub path: String,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub addons_dir: Option<String>,
    pub build: Option<Build>,
    pub version: Option<String>,
    #[serde(skip_serializing_if = "Vec::is_empty")]
    pub detail_failures: Vec<String>,
}

#[derive(Debug, Serialize)]
pub struct Build {
    pub scheme: &'static str,
    pub value: String,
}

impl InstallationStatus {
    /// Resolve all three roles afresh. Each slot carries its own resolution and detail failures.
    pub fn resolve() -> Result<Self, Refusal> {
        let installation = Installation::resolve()?;
        let mut install_diagnostics = installation.install_diagnostics().to_vec();
        for diagnostic in &mut install_diagnostics {
            if let Some(path) = &mut diagnostic.path {
                *path = path_text(path)?.into();
            }
        }
        Ok(Self {
            game: RoleSlot::read(&installation.detail(EngineRole::Game))?,
            server: RoleSlot::read(&installation.detail(EngineRole::Dedicated))?,
            workbench: RoleSlot::read(&installation.detail(EngineRole::Workbench))?,
            install_diagnostics,
        })
    }
}

impl RoleSlot {
    fn read(detail: &RoleDetail) -> Result<Self, Refusal> {
        let app_id = detail.app_id();
        let role = match detail.resolved() {
            Ok(role) => role,
            Err(cause) => {
                return Ok(Self::Unresolved {
                    app_id,
                    message: cause.to_string(),
                });
            }
        };
        let mut detail_failures = Vec::new();
        let build = match role.build() {
            Ok(signal) => Some(Build {
                scheme: signal.scheme(),
                value: signal.value().to_owned(),
            }),
            Err(cause) => {
                detail_failures.push(cause.to_string());
                None
            }
        };
        let version = match role.version() {
            Ok(version) => version.and_then(|version| version.product_version.clone()),
            Err(cause) => {
                detail_failures.push(cause.to_string());
                None
            }
        };
        Ok(Self::Resolved(InstalledRole {
            app_id,
            install_dir: path_text(role.install_dir())?,
            path: path_text(role.path())?,
            addons_dir: role.addons_dir().map(path_text).transpose()?,
            build,
            version,
            detail_failures,
        }))
    }
}
