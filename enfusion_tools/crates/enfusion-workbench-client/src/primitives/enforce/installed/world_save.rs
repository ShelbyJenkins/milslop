//! Dispatch one save for the exact named world.

use std::num::NonZeroI64;

use serde::{Deserialize, Serialize};

use crate::CallErr;

use super::{Helper, WbPing, WorldBindingResponse};

#[derive(Debug, Serialize)]
#[serde(rename_all = "camelCase")]
pub struct BoundWorldSaveExpectation<'world> {
    action: &'static str,
    expected_runtime_generation: NonZeroI64,
    expected_world_path: &'world str,
    expected_resource_name: &'world str,
}

impl<'world> BoundWorldSaveExpectation<'world> {
    pub const fn new(
        ping: &WbPing,
        binding: &'world WorldBindingResponse,
        resource_name: &'world str,
    ) -> Self {
        Self {
            action: "save-bound",
            expected_runtime_generation: ping.runtime_generation(),
            expected_world_path: binding.editor_world_path.as_str(),
            expected_resource_name: resource_name,
        }
    }
}

#[derive(Debug, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct BoundWorldSaveResponse {
    pub status: BoundWorldSaveStatus,
    pub code: String,
    pub message: String,
    #[serde(with = "crate::IntBool")]
    pub dispatch_attempted: bool,
    #[serde(with = "crate::IntBool")]
    pub save_accepted: bool,
}

#[derive(Debug, Clone, Copy, PartialEq, Eq, Deserialize)]
#[serde(rename_all = "lowercase")]
pub enum BoundWorldSaveStatus {
    Ok,
    Error,
}

impl Helper<'_> {
    /// Retain the native attempt and acceptance fields, including on refusal.
    pub(crate) async fn save_bound_world(
        &self,
        expectation: BoundWorldSaveExpectation<'_>,
    ) -> Result<BoundWorldSaveResponse, CallErr> {
        self.client.call("EWC_WorldSave", expectation, None).await
    }
}
