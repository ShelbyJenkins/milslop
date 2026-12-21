//! Stock resource handlers. `docs/NET_API.md` §3 "Projects & paths" and
//! "Resource pipeline".
//!
//! Request/response field names in this module were read directly from the
//! installed stock handlers in `WorkbenchGameCommon/ResourceInfo.c`,
//! `EnfusionBlenderTools/EBTEmatUtils.c`,
//! `EnfusionBlenderTools/CheckGUID.c`, and
//! `EnfusionBlenderTools/AssetLibraryUtils.c`. The latter directory also
//! contains generic resource-database queries; directory placement does not
//! make those queries Blender integrations.

use serde::{Deserialize, Serialize};
use serde_json::Value;

use super::Stock;
use crate::CallErr;

#[derive(Debug, Clone, Serialize)]
struct GetResourceInfoRequest<'a> {
    path: &'a str,
    #[serde(rename = "expandResource")]
    expand_resource: bool,
}

/// Shared reply shape of the `ResourceInfo.c` handlers. Missing resources
/// answer with this shape too: empty resource fields and a diagnostic
/// `message`, rather than a `status:"ERROR"` rejection.
///
/// Field-by-field from `ResourceInfo` in build 24548213's
/// `WorkbenchGameCommon/ResourceInfo.c`. The constructor calls `RegAll()`
/// and then `UnregV("data")` when the packed payload is null, so **a
/// failure omits `data` entirely rather than sending JSON `null`.
/// [`Self::data`] is `Option<Value>` to keep an omitted key distinct from
/// an explicit JSON `null`.
#[derive(Debug, Clone, PartialEq, Deserialize, Serialize)]
pub struct GetResourceInfoResponse {
    /// Handler-side `InfoStatus`. **Live-qualified 2026-08-13:
    /// a JSON number — `0` = `OK`, `1` = `ERROR`** — on every frame of both
    /// probe runs, success and failure alike. The [`WbClient::stock`](crate::WbClient::stock) facet recognizes
    /// `0` and `1`, returning [`CallErr::Rejected`] for the observed error
    /// value and rejecting any unknown verdict as an invalid handler reply.
    ///
    /// Still `Option<Value>` rather than a typed enum: the number is the
    /// observed encoding for `ResourceInfo`, not a contract the engine
    /// promises, and no other handler family has been swept for numeric
    /// status yet. Prefer [`Self::is_ok`] over reading this directly.
    #[serde(default)]
    pub status: Option<Value>,
    #[serde(default)]
    pub message: String,
    #[serde(rename = "resourceName", default)]
    pub resource_name: String,
    #[serde(rename = "absolutePath", default)]
    pub absolute_path: String,
    /// A typed dump keyed by resource class — textures get
    /// `TextureSourcePath`/`PostFix`/`ColorSpace`/`Conversion`/
    /// `ContainsMips`, materials get `ShaderClass` + vars, and
    /// `EntityTemplateResourceClass`/`GameMaterialResourceClass`/
    /// `CONFResourceClass` get `ClassName` + vars.
    ///
    /// **`expand_resource` expands resource *references*.** With it on,
    /// a `{GUID}path` string field becomes a nested `ResourceInfo` object.
    /// It made no difference for `CONFResourceClass` or
    /// `EntityTemplateResourceClass` only because neither fixture holds a
    /// resource reference; on a material the payload grew from 3211 to
    /// 3527 bytes (issue #86). Cost scales with how many references the
    /// resource carries.
    ///
    /// Nested frames inherit the packed-content limit below, so an
    /// expanded resource reports its shipped dependencies as
    /// `status: 1`, `Resource not found`.
    ///
    /// `None` means the key was **absent**, which is the handler's in-band
    /// failure signal (confirmed across every observed failure). A
    /// present-but-null `data` reads as `Some(Value::Null)`; see
    /// `crate::wire::present_value`. No frame has yet produced one.
    #[serde(default, deserialize_with = "crate::PresentValue::deserialize")]
    pub data: Option<Value>,
}

impl GetResourceInfoResponse {
    /// Whether the handler reported success, per the live-qualified
    /// `InfoStatus` encoding: the number `0` is `OK`, `1` is `ERROR`
    /// (issue #91).
    ///
    /// Returns `None` when `status` is absent or is neither of those — an
    /// encoding this build was not observed to produce. `None` means
    /// "cannot tell from this field", not "failed"; fall back to
    /// [`Self::data`] presence, which is the handler's other in-band
    /// signal. Deliberately not a `bool`: silently mapping an unrecognized
    /// encoding to `false` is how the string-only mapper in `client.rs`
    /// came to miss every numeric failure.
    #[must_use]
    pub fn is_ok(&self) -> Option<bool> {
        match self.status.as_ref()?.as_u64()? {
            0 => Some(true),
            1 => Some(false),
            _ => None,
        }
    }
}

#[derive(Debug, Clone, Serialize)]
struct RegisterResourceRequest {
    path: Vec<String>,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Deserialize, Serialize)]
pub struct RegisterResourceResponse {
    /// Script-side `bool`, `0`/`1` on the wire.
    #[serde(rename = "Output", with = "crate::IntBool")]
    pub output: bool,
}

#[derive(Debug, Clone, Serialize)]
struct GetRelativePathRequest<'a> {
    #[serde(rename = "absPath")]
    abs_path: &'a str,
}

#[derive(Debug, Clone, PartialEq, Eq, Deserialize, Serialize)]
pub struct GetRelativePathResponse {
    #[serde(rename = "relPath", default)]
    pub rel_path: String,
    #[serde(rename = "errorString", default)]
    pub error_string: String,
}

#[derive(Debug, Clone, Serialize)]
struct CheckGuidRequest<'a> {
    /// Any resource GUID, without braces. The stock handler's wire field is
    /// nevertheless named `matName`.
    #[serde(rename = "matName")]
    guid: &'a str,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Deserialize, Serialize)]
pub struct CheckGuidResponse {
    /// Script-side `bool`, encoded as `0`/`1` on the wire.
    #[serde(with = "crate::IntBool")]
    pub exists: bool,
}

#[derive(Debug, Clone, Serialize)]
struct GetPathToAssetsFromGuidsRequest {
    guids: Vec<String>,
}

#[derive(Debug, Clone, PartialEq, Eq, Deserialize, Serialize)]
pub struct GetPathToAssetsFromGuidsResponse {
    /// Absolute paths for resources the stock handler classifies as `.et`.
    #[serde(rename = "prefabsPaths", default)]
    pub prefabs_paths: Vec<String>,
    /// Known resources that resolve but are not classified as `.et`.
    #[serde(rename = "invalidGuids", default)]
    pub invalid_guids: Vec<String>,
}

impl Stock<'_> {
    /// `GetResourceInfo` — structured asset inspection without
    /// hand-parsing `.meta` files.
    ///
    /// **Path resolution changed in build 24548213** \[SRC]. The separate
    /// absolute-path and resource-name factories were replaced by one
    /// `ResourceInfo.CreateFromString`, whose `GetMetaFileFromString`
    /// tries three forms in order:
    ///
    /// 1. `FilePath.IsAbsolutePath` — and this branch now **short-circuits
    ///    to not-found when `FileIO.FileExists` is false**, before the
    ///    resource database is consulted at all.
    /// 2. the string as a path relative to the current project.
    /// 3. the string as a `ResourceName`, reduced to its `GetPath()`.
    ///
    /// Workbench 1.9.0.37 resolves loose resources from project-relative
    /// paths, `{GUID}relative/path`, and slash-normalized absolute paths.
    ///
    /// **This handler cannot see packed content.** `GetMetaFileFromString`
    /// resolves through loose `.meta` files and a `.pak` build ships none,
    /// so shipped resources are unreachable at every address form —
    /// including a valid `ResourceName` read out of the game's own data,
    /// and including the world the instance currently has open. It is a
    /// source-project tool (issue #86).
    ///
    /// `expand_resource` expands resource references into nested
    /// `ResourceInfo` objects; see [`GetResourceInfoResponse::data`].
    ///
    /// A refusal payload omits `data` and reports `status: 1`. A registered
    /// Particle resource can resolve to its engine name and be refused as an
    /// unsupported class. A lookup miss leaves the resource name empty.
    ///
    /// Although the handler encodes failure inside an otherwise successful
    /// dispatcher frame, the [`Stock`] facet maps numeric status `1` to
    /// [`CallErr::Rejected`] before typed deserialization. A successful typed
    /// call has the observed numeric success status `0`.
    pub async fn get_resource_info(
        &self,
        path: &str,
        expand_resource: bool,
    ) -> Result<GetResourceInfoResponse, CallErr> {
        self.call(
            "GetResourceInfo",
            GetResourceInfoRequest {
                path,
                expand_resource,
            },
        )
        .await
    }

    pub(crate) async fn get_resource_info_reply(
        &self,
        path: &str,
    ) -> Result<GetResourceInfoResponse, CallErr> {
        self.client
            .call(
                "GetResourceInfo",
                GetResourceInfoRequest {
                    path,
                    expand_resource: false,
                },
                None,
            )
            .await
    }

    /// `RegisterResource` — for each absolute path: creates the `.meta` if
    /// missing, **builds runtime data** (`RebuildResourceFile`), and
    /// auto-fixes texture import settings.
    ///
    /// **Live-verified limits (`docs/NET_API.md`):**
    /// `.c` files are silently refused — `Output=0` and no `.meta`
    /// written, in every location and slash form (`.emat` registers
    /// fine). Script files are therefore not registrable resources at
    /// all in this build, which supersedes the earlier assumption that a
    /// freshly registered `.c` merely stayed out of the compile set.
    pub async fn register_resource(
        &self,
        paths: &[impl AsRef<str>],
    ) -> Result<RegisterResourceResponse, CallErr> {
        let path = paths.iter().map(|p| p.as_ref().to_string()).collect();
        self.call("RegisterResource", RegisterResourceRequest { path })
            .await
    }

    /// `GetRelativePath` converts an absolute path with readable metadata to
    /// its `{GUID}relative/path` resource name. Strings already beginning
    /// with `{` pass through unchanged. A missing resource is not a status
    /// rejection: it can answer with an empty [`GetRelativePathResponse::rel_path`]
    /// and a populated [`GetRelativePathResponse::error_string`].
    pub async fn get_relative_path(
        &self,
        abs_path: &str,
    ) -> Result<GetRelativePathResponse, CallErr> {
        self.call("GetRelativePath", GetRelativePathRequest { abs_path })
            .await
    }

    /// `CheckGUID` reports whether any resource with this GUID exists.
    /// Pass the 16 hexadecimal characters without braces. The result says
    /// nothing about resource type.
    pub async fn check_guid(&self, guid: &str) -> Result<CheckGuidResponse, CallErr> {
        self.call("CheckGUID", CheckGuidRequest { guid }).await
    }

    /// `GetPathToAssetsFromGuids` resolves only resources the stock handler
    /// considers `.et` prefabs. A known non-prefab GUID is returned through
    /// [`GetPathToAssetsFromGuidsResponse::invalid_guids`]; a completely
    /// unknown GUID may be omitted from both response arrays.
    pub async fn get_path_to_assets_from_guids(
        &self,
        guids: &[impl AsRef<str>],
    ) -> Result<GetPathToAssetsFromGuidsResponse, CallErr> {
        let guids = guids.iter().map(|guid| guid.as_ref().to_string()).collect();
        self.call(
            "GetPathToAssetsFromGuids",
            GetPathToAssetsFromGuidsRequest { guids },
        )
        .await
    }
}

#[cfg(test)]
#[expect(
    clippy::unwrap_used,
    reason = "resource endpoint tests use static JSON fixtures whose parse failure is the test failure"
)]
mod tests {
    use serde_json::json;

    use super::*;

    #[test]
    fn request_shapes_match_the_wire() {
        assert_eq!(
            serde_json::to_value(GetResourceInfoRequest {
                path: "Configs/a.conf",
                expand_resource: true,
            })
            .unwrap(),
            json!({ "path": "Configs/a.conf", "expandResource": true })
        );
        assert_eq!(
            serde_json::to_value(RegisterResourceRequest {
                path: vec!["C:/mod/a.conf".into()],
            })
            .unwrap(),
            json!({ "path": ["C:/mod/a.conf"] })
        );
        assert_eq!(
            serde_json::to_value(GetRelativePathRequest {
                abs_path: "C:/mod/a.et",
            })
            .unwrap(),
            json!({ "absPath": "C:/mod/a.et" })
        );
        assert_eq!(
            serde_json::to_value(CheckGuidRequest {
                guid: "B061EA33C97C515B",
            })
            .unwrap(),
            json!({ "matName": "B061EA33C97C515B" })
        );
        assert_eq!(
            serde_json::to_value(GetPathToAssetsFromGuidsRequest {
                guids: vec!["B061EA33C97C515B".into()],
            })
            .unwrap(),
            json!({ "guids": ["B061EA33C97C515B"] })
        );
    }

    /// The handler unregisters `data` when its payload is null, so an
    /// omitted key and an explicit null are different wire states. Only
    /// the first one occurs today, but the type must not collapse them —
    /// the omitted case is how failures answer.
    #[test]
    fn omitted_and_null_resource_data_stay_distinct() {
        let omitted: GetResourceInfoResponse = serde_json::from_value(json!({
            "status": 1,
            "message": "Resource not found: C:/mod/missing.et",
            "resourceName": "",
            "absolutePath": "",
        }))
        .unwrap();
        assert_eq!(omitted.data, None);
        assert_eq!(omitted.status, Some(json!(1)));

        let explicit_null: GetResourceInfoResponse = serde_json::from_value(json!({
            "message": "",
            "data": Value::Null,
        }))
        .unwrap();
        assert_eq!(explicit_null.data, Some(Value::Null));
    }

    #[test]
    fn script_int_bools_parse() {
        let r: RegisterResourceResponse = serde_json::from_value(json!({ "Output": 1 })).unwrap();
        assert!(r.output);
        let r: CheckGuidResponse = serde_json::from_value(json!({ "exists": 0 })).unwrap();
        assert!(!r.exists);
    }

    #[test]
    fn relative_path_preserves_present_empty_path_and_diagnostic() {
        let response: GetRelativePathResponse = serde_json::from_value(json!({
            "relPath": "",
            "errorString": "No Resource found at given absolute path C:/mod/missing.et",
        }))
        .unwrap();
        assert!(response.rel_path.is_empty());
        assert_eq!(
            response.error_string,
            "No Resource found at given absolute path C:/mod/missing.et"
        );
    }
}
