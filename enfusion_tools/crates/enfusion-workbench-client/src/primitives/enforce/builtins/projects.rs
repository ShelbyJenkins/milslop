//! Stock `NetApiHandler` project handlers. `docs/NET_API.md` §3
//! "Projects".
//!
//! Success payloads' `status` echo fields are not modeled: the [`Stock`]
//! facet validates them and returns [`CallErr::Rejected`] before typed
//! deserialization, so these response types only see success shapes.

use serde::{Deserialize, Serialize};

use super::Stock;
use crate::CallErr;

#[derive(Debug, Clone, PartialEq, Eq, Deserialize, Serialize)]
pub struct GetLoadedProjectsResponse {
    #[serde(rename = "Loaded Projects")]
    pub loaded_projects: Vec<String>,
}

#[derive(Debug, Clone, Serialize)]
struct LocateProjectRequest<'a> {
    path: &'a str,
}

#[derive(Debug, Clone, PartialEq, Eq, Deserialize, Serialize)]
pub struct LocateProjectResponse {
    #[serde(default)]
    pub message: String,
    #[serde(rename = "projectName")]
    pub project_name: String,
    #[serde(rename = "projectPath")]
    pub project_path: String,
}

impl Stock<'_> {
    /// `GetLoadedProjects` — the reliable way to answer "did my project
    /// actually load?", and the single most useful diagnostic in the whole
    /// API. Cross-reference with the Workbench log's
    /// `Addon '...' dependency '...' can't be added` lines when a project
    /// you expect is missing — see `docs/NET_API.md`.
    ///
    /// The stock script happens to live under `EnfusionBlenderTools`, but
    /// this is a generic project query: no Blender installation or
    /// interchange format is involved.
    pub async fn get_loaded_projects(&self) -> Result<GetLoadedProjectsResponse, CallErr> {
        self.call("GetLoadedProjects", ()).await
    }

    /// `LocateProject` resolves a filesystem path to a loaded project.
    ///
    /// The stock implementation uses case- and slash-sensitive substring
    /// containment against each loaded add-on root. It is useful for
    /// discovery, but it is not a safe authorization or containment
    /// boundary.
    pub async fn locate_project(&self, path: &str) -> Result<LocateProjectResponse, CallErr> {
        self.call("LocateProject", LocateProjectRequest { path })
            .await
    }
}
