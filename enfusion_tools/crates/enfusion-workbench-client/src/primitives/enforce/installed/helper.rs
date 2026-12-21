//! The `EWC_*` dispatch facet — how every installed primitive reaches the
//! helper add-on.
//!
//! None of these handlers exist on a bare Workbench. They come from an add-on
//! of `NetApiHandler` subclasses loaded via the `-addons <GUID>` launch flag
//! (never as a `.gproj` dependency — no project is modified). The current
//! implementation is `DuctWorkbenchHelper`, sourced from this crate's
//! `helper-addon/`, `src/primitives/enforce/installed/scripts/`, and
//! `src/editors/` trees and deployed by [`super::install_helper`]
//! (GUID [`super::HELPER_ADDON_GUID`]; force-load it through the launcher's
//! `-addons` option when spawning). Without the add-on, every call here fails
//! as [`crate::CallErr::Rejected`] with the code `helper-missing`.
//!
//! [`Helper::call_current`] and [`Helper::call_unverified`] are the dispatch
//! the sibling primitive modules build on; each primitive owns its own
//! request and response shapes.

mod installation;
mod payload;

use std::time::Duration;

use serde::{Deserialize, Serialize, de::DeserializeOwned};
use serde_json::Value;

use super::ADDON_DIR_NAME;
use crate::{CallErr, NetApiStatus, ProtocolErr, WbClient};

pub use installation::{HelperInstallError, install as install_helper};
pub(super) use payload::source_tag;

/// `EWC_WorldBinding` — cheap current-binding query.
///
/// Still shaped as a bare wire struct rather than a primitive of its own; it
/// is the last caller of this module's typed surface.
#[derive(Debug, Clone, PartialEq, Deserialize, Serialize)]
pub struct WorldBindingResponse {
    /// `WorldEditorAPI.GetWorldPath` — empty outside edit mode or on an
    /// unnamed world.
    #[serde(rename = "editorWorldPath", default)]
    pub editor_world_path: String,
    /// `GetGame().GetWorldFile()` — empty when `GetGame()` is null.
    #[serde(rename = "gameWorldFile", default)]
    pub game_world_file: String,
    #[serde(rename = "isPrefabEditMode", with = "crate::IntBool", default)]
    pub is_prefab_edit_mode: bool,
    #[serde(rename = "hasWorldEditor", with = "crate::IntBool", default)]
    pub has_world_editor: bool,
    #[serde(rename = "hasApi", with = "crate::IntBool", default)]
    pub has_api: bool,
    #[serde(rename = "hasWorld", with = "crate::IntBool", default)]
    pub has_world: bool,
    #[serde(rename = "hasGame", with = "crate::IntBool", default)]
    pub has_game: bool,
    #[serde(rename = "inPlayMode", with = "crate::IntBool", default)]
    pub in_play_mode: bool,
}

/// The helper-add-on tier: `EWC_*` handlers. Requires the
/// `DuctWorkbenchHelper` add-on loaded via `-addons`.
#[derive(Debug, Clone, Copy)]
pub struct Helper<'c> {
    pub(crate) client: &'c WbClient,
}

impl Helper<'_> {
    /// Calls one helper handler without first checking helper identity.
    ///
    /// The helper family owns a flat payload verdict: every response carries
    /// string `status`, with optional `code` and `message` rejection detail.
    /// The generic NET API client deliberately does not assign meaning to
    /// those endpoint fields.
    pub(crate) async fn call_unverified<P: Serialize, R: DeserializeOwned>(
        &self,
        api_func: &str,
        params: P,
    ) -> Result<R, CallErr> {
        self.call_unverified_within(api_func, params, None).await
    }

    /// [`Self::call_unverified`] with a reply `budget` other than the
    /// transport's default.
    pub(crate) async fn call_unverified_within<P: Serialize, R: DeserializeOwned>(
        &self,
        api_func: &str,
        params: P,
        budget: Option<Duration>,
    ) -> Result<R, CallErr> {
        let response = match self.client.call_raw(api_func, params, budget).await {
            Err(CallErr::Protocol(ProtocolErr::EnvelopeStatus {
                status: NetApiStatus::UndefinedApiFunc,
                ..
            })) => {
                return Err(CallErr::Rejected {
                    api_func: api_func.to_string(),
                    message: format!(
                        "the helper add-on {ADDON_DIR_NAME} is not loaded or its scripts are not compiled"
                    ),
                    code: Some("helper-missing".to_string()),
                });
            }
            response => response?,
        };
        match response.get("status") {
            Some(Value::String(status)) if status.eq_ignore_ascii_case("ok") => {}
            Some(Value::String(status)) if status.eq_ignore_ascii_case("error") => {
                let message = response
                    .get("message")
                    .and_then(Value::as_str)
                    .unwrap_or("<no message>")
                    .to_string();
                let code = response
                    .get("code")
                    .and_then(Value::as_str)
                    .filter(|code| !code.is_empty())
                    .map(str::to_string);
                return Err(CallErr::Rejected {
                    api_func: api_func.to_string(),
                    message,
                    code,
                });
            }
            Some(status) => {
                return Err(CallErr::InvalidHandlerResponse {
                    api_func: api_func.to_string(),
                    reason: format!("unknown helper status {status}"),
                });
            }
            None => {
                return Err(CallErr::InvalidHandlerResponse {
                    api_func: api_func.to_string(),
                    reason: "missing helper status".to_string(),
                });
            }
        }

        serde_json::from_value(response).map_err(|source| CallErr::Deserialize {
            api_func: api_func.to_string(),
            source,
        })
    }

    /// Proves the loaded helper is the one this binary embeds, then dispatches.
    pub(crate) async fn call_current<P: Serialize, R: DeserializeOwned>(
        &self,
        api_func: &str,
        params: P,
    ) -> Result<R, CallErr> {
        super::WbPing::try_ping(self.client).await?;
        self.call_unverified(api_func, params).await
    }

    /// `EWC_WorldBinding` — cheap current-binding query (editor and game
    /// views).
    pub async fn world_binding(&self) -> Result<WorldBindingResponse, CallErr> {
        self.call_current("EWC_WorldBinding", ()).await
    }
}
