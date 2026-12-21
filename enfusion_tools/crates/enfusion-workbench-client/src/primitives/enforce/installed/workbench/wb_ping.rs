use std::num::NonZeroI64;

use serde::Deserialize;

use super::super::{
    ADDON_DIR_NAME, HELPER_ADDON_GUID, HELPER_PROTOCOL_VERSION, helper::source_tag,
};
use crate::{CallErr, WbClient};

/// A successful identity response from the managed Workbench helper.
#[derive(Debug, Clone, PartialEq, Deserialize)]
pub struct WbPing {
    /// `"edit"`, `"game"`, or `"no_world_editor"`.
    ///
    /// `"game"` is decided by `GetGame().InPlayMode()`, not by editor-API
    /// nullness - on build 24548213 `GetApi()` stays reachable through a
    /// full Play round trip, so the old API-nullness reading answered
    /// `"edit"` during live Play (#33). `"game"` therefore does *not* imply
    /// the editor document is unreachable.
    mode: String,
    #[serde(rename = "helperAddonId")]
    helper_addon_id: String,
    #[serde(rename = "helperAddonGuid")]
    helper_addon_guid: String,
    #[serde(rename = "helperProtocolVersion")]
    helper_protocol_version: String,
    #[serde(rename = "helperSourceTag")]
    helper_source_tag: String,
    /// Tick-seeded activation identity. Signed because the script-side seed
    /// is a 32-bit tick count that can wrap; zero is never valid.
    #[serde(rename = "runtimeGeneration")]
    runtime_generation: NonZeroI64,
}

impl WbPing {
    const HANDLER: &str = "EWC_Ping";

    /// Calls `EWC_Ping` and rejects a helper whose identity or protocol does
    /// not match the helper embedded in this client.
    pub async fn try_ping(client: &WbClient) -> Result<Self, CallErr> {
        let response: Self = client.helper().call_unverified(Self::HANDLER, ()).await?;
        if response.helper_addon_id != ADDON_DIR_NAME
            || response.helper_addon_guid != HELPER_ADDON_GUID
            || response.helper_protocol_version != HELPER_PROTOCOL_VERSION
        {
            return Err(CallErr::Rejected {
                api_func: Self::HANDLER.to_string(),
                message: format!(
                    "helper is not current: expected {ADDON_DIR_NAME} {HELPER_ADDON_GUID} protocol {HELPER_PROTOCOL_VERSION}, got '{}' '{}' protocol '{}'",
                    response.helper_addon_id,
                    response.helper_addon_guid,
                    response.helper_protocol_version
                ),
                code: Some("helper-not-current".to_string()),
            });
        }
        if response.helper_source_tag != source_tag() {
            return Err(CallErr::Rejected {
                api_func: Self::HANDLER.to_string(),
                message:
                    "the running Workbench helper does not match this client's embedded sources"
                        .into(),
                code: Some("helper-source-mismatch".into()),
            });
        }

        Ok(response)
    }

    #[must_use]
    pub fn mode(&self) -> &str {
        &self.mode
    }

    #[must_use]
    pub fn helper_source_tag(&self) -> &str {
        &self.helper_source_tag
    }

    #[must_use]
    pub const fn runtime_generation(&self) -> NonZeroI64 {
        self.runtime_generation
    }
}
