//! Asset-pipeline write handlers.
//! ==============================
//!
//! Everything here **performs real work** (registers files, edits `.meta`
//! import configs, writes `.emat`s, rebuilds runtime data). Schemas were
//! read from `WorkbenchGameCommon/ResourceInfo.c`.
//!
//! Blender-specific interchange, animation, reporting, and dialog handlers
//! are unsupported. They have no request types, methods, fixtures, or live
//! probes in this crate. The generic texture and material handlers remain
//! because they are stock Workbench resource operations independent of
//! Blender.
//!
//! The supported handlers use `ExportResult` on build 24548213 \[LIVE]. A
//! successful `ExportTextureResource` answers exactly
//! `{"status":0,"message":"","resourcePath":"<absolute path>"}` — with
//! `resourceName`, `absolutePath`, and `data` **absent from the frame**.
//! These wrappers previously deserialized
//! [`GetResourceInfoResponse`](crate::GetResourceInfoResponse),
//! which accepted such a frame silently because every field defaults:
//! `resourcePath` was dropped on the floor and the caller got three empty
//! strings and a `None`. They now return [`ExportResult`].

use serde::{Deserialize, Serialize};
use serde_json::Value;

use super::Stock;
use crate::CallErr;

#[derive(Debug, Clone, PartialEq, Eq, Serialize)]
pub struct ExportTextureResourceRequest {
    #[serde(rename = "sourcePath")]
    pub source_path: String,
    /// Copied to when it differs from `source_path`. The handler does
    /// **not** validate this lands inside a project (its own TODO admits
    /// it) — the caller must.
    #[serde(rename = "destinationPath")]
    pub destination_path: String,
}

/// One material parameter for [`ExportMaterialResourceRequest`]. `value`s
/// equal to the class default are cleared rather than serialized;
/// `"None"`/empty clears the parameter.
#[derive(Debug, Clone, PartialEq, Eq, Serialize)]
pub struct MatParam {
    pub name: String,
    pub value: String,
}

/// `ExportMaterialResource` — create or edit an `.emat`. Material CRUD
/// without any editor open.
#[derive(Debug, Clone, PartialEq, Eq, Serialize)]
pub struct ExportMaterialResourceRequest {
    /// `true`: create a fresh container of class `type` at
    /// `resource_path`. `false`: edit the existing material named by
    /// `resource_name`/`resource_path`.
    pub create: bool,
    #[serde(rename = "resourceName")]
    pub resource_name: String,
    #[serde(rename = "resourcePath")]
    pub resource_path: String,
    /// Material class, e.g. `"MatPBRBasic"`.
    #[serde(rename = "type")]
    pub material_type: String,
    pub data: Vec<MatParam>,
}

/// Reply shape of the `Export*` handlers on build 24548213 — the source's
/// `ExportResult { ExportStatus status; string resourcePath; string message; }`.
///
/// Live-observed frame (2026-08-13, `ExportTextureResource`, success):
///
/// ```json
/// {"status":0,"message":"","resourcePath":"C:/…/Textures/DTF_Fixture_bn.png"}
/// ```
///
/// Nothing else is present — no `resourceName`, no `absolutePath`, no
/// `data`.
#[derive(Debug, Clone, PartialEq, Deserialize, Serialize)]
pub struct ExportResult {
    /// `ExportStatus`, the same numeric encoding as `InfoStatus`: `0` is
    /// `OK`, `1` is `ERROR` (issue #88).
    ///
    /// In practice a caller sees only success here, because the [`Stock`]
    /// facet maps the observed error status `1` to [`CallErr::Rejected`]
    /// before deserialization. Kept on the type so a frame that reaches a
    /// caller is still self-describing.
    #[serde(default)]
    pub status: Option<Value>,
    /// Engine diagnostic. Empty on success in every observed frame.
    #[serde(default)]
    pub message: String,
    /// Absolute path the handler reports for the exported resource.
    ///
    /// **This is not a promise that the file exists.** Live 2026-08-13,
    /// `ExportTextureResource` with a destination different from its
    /// source returned `status: 0` and a `resourcePath` naming the
    /// destination, while creating **only** `<stem>.edds.meta` — neither
    /// the destination `.png` nor a `.edds` was written. Verify on disk
    /// before treating this as a produced artifact.
    #[serde(rename = "resourcePath", default)]
    pub resource_path: String,
}

impl Stock<'_> {
    /// `ExportTextureResource` — copy (when paths differ), register,
    /// auto-fix texture type by filename suffix, rebuild.
    pub async fn export_texture_resource(
        &self,
        request: ExportTextureResourceRequest,
    ) -> Result<ExportResult, CallErr> {
        self.call("ExportTextureResource", request).await
    }

    /// `ExportMaterialResource` — material create/edit; see
    /// [`ExportMaterialResourceRequest`].
    ///
    /// **Live findings (`docs/NET_API.md`):** the
    /// target must already be **registered** ("Resource with absolute
    /// path … not found" otherwise — the required flow is write file →
    /// `RegisterResource` → export), and calling it against a 0-byte
    /// registered `.emat` **hung the entire NET API** until the process
    /// was killed. Only call it on registered files with a valid
    /// container body.
    pub async fn export_material_resource(
        &self,
        request: ExportMaterialResourceRequest,
    ) -> Result<ExportResult, CallErr> {
        self.call("ExportMaterialResource", request).await
    }
}

#[cfg(test)]
#[expect(
    clippy::unwrap_used,
    reason = "export request-shape tests fail immediately when a static JSON fixture cannot be serialized"
)]
mod tests {
    use serde_json::json;

    use super::*;

    #[test]
    fn request_shapes_match_the_wire() {
        assert_eq!(
            serde_json::to_value(ExportMaterialResourceRequest {
                create: true,
                resource_name: String::new(),
                resource_path: "C:/mod/m.emat".into(),
                material_type: "MatPBRBasic".into(),
                data: vec![MatParam {
                    name: "BaseColor".into(),
                    value: "{DEF}t.edds".into(),
                }],
            })
            .unwrap(),
            json!({
                "create": true,
                "resourceName": "",
                "resourcePath": "C:/mod/m.emat",
                "type": "MatPBRBasic",
                "data": [{ "name": "BaseColor", "value": "{DEF}t.edds" }]
            })
        );
    }
}
