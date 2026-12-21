//! Stock prefab handlers.
//! ======================
//!
//! `GetPrefabChildInfo` ships in `WorkbenchGameCommon/ResourceInfo.c` and
//! reads an indexed node from a prefab container. The generic metadata and
//! filesystem queries in `EnfusionBlenderTools/AssetLibraryUtils.c` are also
//! exposed here; Blender interchange handlers remain unsupported.

use serde::{Deserialize, Serialize};
use serde_json::Value;

use super::Stock;
use crate::CallErr;

#[derive(Debug, Clone, Serialize)]
struct GetPrefabGuidRequest<'a> {
    #[serde(rename = "prefabPath")]
    prefab_path: &'a str,
}

#[derive(Debug, Clone, PartialEq, Eq, Deserialize, Serialize)]
pub struct GetPrefabGuidResponse {
    #[serde(default)]
    pub message: String,
    pub guid: String,
}

#[derive(Debug, Clone, Serialize)]
struct GetPrefabChildInfoRequest<'a> {
    #[serde(rename = "resourceName")]
    resource_name: &'a str,
    #[serde(rename = "childIdx")]
    child_idx: &'a [i64],
    #[serde(rename = "expandResource")]
    expand_resource: bool,
}

/// `GetPrefabChildInfo` uses the same packed resource-info convention as
/// [`super::resources::GetResourceInfoResponse`]. On success the resource
/// identity fields are empty and the reached node is carried in `data`.
#[derive(Debug, Clone, PartialEq, Deserialize, Serialize)]
pub struct GetPrefabChildInfoResponse {
    /// Raw `InfoStatus`; see
    /// [`super::resources::GetResourceInfoResponse::status`].
    #[serde(default)]
    pub status: Option<Value>,
    #[serde(default)]
    pub message: String,
    #[serde(rename = "resourceName", default)]
    pub resource_name: String,
    #[serde(rename = "absolutePath", default)]
    pub absolute_path: String,
    /// The reached container node. `None` means the key was absent, which
    /// is the handler's failure signal.
    #[serde(default, deserialize_with = "crate::PresentValue::deserialize")]
    pub data: Option<Value>,
}

#[derive(Debug, Clone, Serialize)]
struct LocatePrefabsFromPathRequest<'a> {
    #[serde(rename = "selectedProject")]
    selected_project: &'a str,
    #[serde(rename = "projectPath")]
    project_path: &'a str,
    #[serde(rename = "selectedFolder")]
    selected_folder: &'a str,
}

#[derive(Debug, Clone, PartialEq, Eq, Deserialize, Serialize)]
pub struct LocatePrefabsFromPathResponse {
    #[serde(default)]
    pub message: String,
    /// Refused wholesale when the concatenated path strings exceed about
    /// 500,000 bytes (reported by the handler as a 512 kB limit).
    #[serde(rename = "prefabsPaths", default)]
    pub prefabs_paths: Vec<String>,
}

impl Stock<'_> {
    /// `GetPrefabGUID` reads the GUID from metadata at `prefab_path`.
    /// The stock handler does not enforce a `.et` suffix; readable metadata
    /// is its only type-independent precondition.
    pub async fn get_prefab_guid(
        &self,
        prefab_path: &str,
    ) -> Result<GetPrefabGuidResponse, CallErr> {
        self.call("GetPrefabGUID", GetPrefabGuidRequest { prefab_path })
            .await
    }

    /// `GetPrefabChildInfo` reads an index path into a prefab container
    /// hierarchy without opening an editor or loading an add-on helper.
    pub async fn get_prefab_child_info(
        &self,
        resource_name: &str,
        child_idx: &[i64],
        expand_resource: bool,
    ) -> Result<GetPrefabChildInfoResponse, CallErr> {
        self.call(
            "GetPrefabChildInfo",
            GetPrefabChildInfoRequest {
                resource_name,
                child_idx,
                expand_resource,
            },
        )
        .await
    }

    /// `LocatePrefabsFromPath` performs the stock handler's raw `.et`
    /// filesystem scan. It trusts `project_path`, checks `selected_folder`
    /// with substring containment, and delegates to `FileIO.FindFiles`.
    /// Therefore this low-level query is not a safe authorization or path
    /// containment boundary and is not suitable as a public search route.
    pub async fn locate_prefabs_from_path(
        &self,
        selected_project: &str,
        project_path: &str,
        selected_folder: &str,
    ) -> Result<LocatePrefabsFromPathResponse, CallErr> {
        self.call(
            "LocatePrefabsFromPath",
            LocatePrefabsFromPathRequest {
                selected_project,
                project_path,
                selected_folder,
            },
        )
        .await
    }
}

#[cfg(test)]
#[expect(
    clippy::unwrap_used,
    reason = "prefab request-shape tests fail immediately when a static JSON fixture cannot be serialized"
)]
mod tests {
    use serde_json::json;

    use super::*;

    #[test]
    fn request_shapes_match_the_wire() {
        assert_eq!(
            serde_json::to_value(GetPrefabGuidRequest {
                prefab_path: "C:/mod/Prefabs/P.et",
            })
            .unwrap(),
            json!({ "prefabPath": "C:/mod/Prefabs/P.et" })
        );
        assert_eq!(
            serde_json::to_value(GetPrefabChildInfoRequest {
                resource_name: "{ABC}Prefabs/P.et",
                child_idx: &[0, 2],
                expand_resource: false,
            })
            .unwrap(),
            json!({
                "resourceName": "{ABC}Prefabs/P.et",
                "childIdx": [0, 2],
                "expandResource": false
            })
        );
        assert_eq!(
            serde_json::to_value(LocatePrefabsFromPathRequest {
                selected_project: "MyProject",
                project_path: "C:/mod",
                selected_folder: "C:/mod/Prefabs",
            })
            .unwrap(),
            json!({
                "selectedProject": "MyProject",
                "projectPath": "C:/mod",
                "selectedFolder": "C:/mod/Prefabs"
            })
        );
    }
}
