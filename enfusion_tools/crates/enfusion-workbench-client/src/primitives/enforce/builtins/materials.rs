//! Stock material and validation handlers.
//! =======================================
//!
//! Request/response fields read directly from the handler sources
//! (`ValidateMaterialPlugin.c`, `ResourceInfo.c`) on 2026-08-08. One
//! schema changed versus what probe echoes had suggested:
//! `MaterialValidator` takes `mat_index` (an int).
//!
//! Every handler retained here ships in `ResourceInfo.c` or
//! `ValidateMaterialPlugin.c`; Blender-tool validators are unsupported.
//!
//! The validators reply with parallel `reports[]`/`severity[]` arrays on
//! the wire; this module zips them into [`ValidationReport`]s so callers
//! never index two arrays in lockstep.

use serde::{Deserialize, Serialize};

use super::Stock;
use crate::CallErr;

/// Validator report severity. Wire values 1/2/3; anything else is carried
/// as [`Severity::Unknown`] rather than guessed at.
#[derive(Debug, Clone, Copy, PartialEq, Eq, Serialize)]
pub enum Severity {
    Info,
    Warning,
    Error,
    Unknown(i64),
}

impl From<i64> for Severity {
    fn from(v: i64) -> Self {
        match v {
            1 => Self::Info,
            2 => Self::Warning,
            3 => Self::Error,
            other => Self::Unknown(other),
        }
    }
}

/// One zipped entry of a validator's `reports[]`/`severity[]` pair.
#[derive(Debug, Clone, PartialEq, Eq, Serialize)]
pub struct ValidationReport {
    pub message: String,
    /// `None` when the wire's `severity` array was shorter than `reports`.
    pub severity: Option<Severity>,
}

fn zip_reports(reports: Vec<String>, severity: &[i64]) -> Vec<ValidationReport> {
    reports
        .into_iter()
        .enumerate()
        .map(|(i, message)| ValidationReport {
            message,
            severity: severity.get(i).copied().map(Severity::from),
        })
        .collect()
}

#[derive(Debug, Clone, PartialEq, Eq, Deserialize, Serialize)]
pub struct GetGameMaterialsResponse {
    /// Full `{GUID}path.gamemat` catalogue — backs material asset search.
    pub data: Vec<String>,
}

#[derive(Debug, Clone, Copy, Serialize)]
struct MaterialValidatorRequest {
    /// Index into the material set collected by the Workbench-side
    /// validator plugin state — **not** a standalone identifier. Requires
    /// that plugin flow to have populated its material list first; calling
    /// cold with an arbitrary index reads whatever (if anything) is there.
    mat_index: i64,
}

#[derive(Debug, Clone, Deserialize)]
struct MaterialValidatorWire {
    #[serde(default)]
    mat_name: String,
    #[serde(default)]
    reports: Vec<String>,
    #[serde(default)]
    severity: Vec<i64>,
    #[serde(default)]
    abs_textures: Vec<String>,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize)]
pub struct MaterialValidatorResponse {
    pub mat_name: String,
    pub reports: Vec<ValidationReport>,
    pub abs_textures: Vec<String>,
}

impl From<MaterialValidatorWire> for MaterialValidatorResponse {
    fn from(wire: MaterialValidatorWire) -> Self {
        Self {
            mat_name: wire.mat_name,
            reports: zip_reports(wire.reports, &wire.severity),
            abs_textures: wire.abs_textures,
        }
    }
}

#[derive(Debug, Clone, Serialize)]
struct TextureValidatorRequest<'a> {
    texture_path: &'a str,
}

#[derive(Debug, Clone, Deserialize)]
struct TextureValidatorWire {
    #[serde(default)]
    reports: Vec<String>,
    #[serde(default)]
    severity: Vec<i64>,
}

#[derive(Debug, Clone, PartialEq, Eq, Serialize)]
pub struct TextureValidatorResponse {
    pub reports: Vec<ValidationReport>,
}

impl From<TextureValidatorWire> for TextureValidatorResponse {
    fn from(wire: TextureValidatorWire) -> Self {
        Self {
            reports: zip_reports(wire.reports, &wire.severity),
        }
    }
}

impl Stock<'_> {
    /// `GetGameMaterials` — the full catalogue, no params needed.
    pub async fn get_game_materials(&self) -> Result<GetGameMaterialsResponse, CallErr> {
        self.call("GetGameMaterials", ()).await
    }

    /// `MaterialValidator` — see the `mat_index` caveat above: this reads
    /// validator-plugin state, it is not a general "validate this material
    /// by name" call (open question C1 in `DESIGN.md`).
    pub async fn material_validator(
        &self,
        mat_index: i64,
    ) -> Result<MaterialValidatorResponse, CallErr> {
        let wire: MaterialValidatorWire = self
            .call("MaterialValidator", MaterialValidatorRequest { mat_index })
            .await?;
        Ok(wire.into())
    }

    /// `TextureValidator` — import-settings QA for one texture file.
    pub async fn texture_validator(
        &self,
        texture_path: &str,
    ) -> Result<TextureValidatorResponse, CallErr> {
        let wire: TextureValidatorWire = self
            .call("TextureValidator", TextureValidatorRequest { texture_path })
            .await?;
        Ok(wire.into())
    }
}

#[cfg(test)]
#[expect(
    clippy::indexing_slicing,
    clippy::unwrap_used,
    reason = "material endpoint tests use static, fixed-shape JSON fixtures whose parse failure is the test failure"
)]
mod tests {
    use serde_json::json;

    use super::*;

    #[test]
    fn request_shapes_match_the_wire() {
        assert_eq!(
            serde_json::to_value(MaterialValidatorRequest { mat_index: 2 }).unwrap(),
            json!({ "mat_index": 2 })
        );
        assert_eq!(
            serde_json::to_value(TextureValidatorRequest {
                texture_path: "C:/mod/t.png",
            })
            .unwrap(),
            json!({ "texture_path": "C:/mod/t.png" })
        );
    }

    #[test]
    fn parallel_arrays_zip_into_reports() {
        let wire: MaterialValidatorWire = serde_json::from_value(json!({
            "mat_name": "MatA",
            "reports": ["fine", "texture missing", "mystery"],
            "severity": [1, 3],
            "abs_textures": ["C:/t.png"]
        }))
        .unwrap();
        let response = MaterialValidatorResponse::from(wire);
        assert_eq!(response.mat_name, "MatA");
        assert_eq!(response.reports.len(), 3);
        assert_eq!(response.reports[0].severity, Some(Severity::Info));
        assert_eq!(response.reports[1].severity, Some(Severity::Error));
        // Short severity array → None, never a guess.
        assert_eq!(response.reports[2].severity, None);
        assert_eq!(response.abs_textures, ["C:/t.png"]);
    }

    #[test]
    fn unknown_severity_values_are_preserved() {
        assert_eq!(Severity::from(2), Severity::Warning);
        assert_eq!(Severity::from(7), Severity::Unknown(7));
    }
}
