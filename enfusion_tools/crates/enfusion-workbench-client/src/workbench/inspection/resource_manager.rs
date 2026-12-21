//! Read the Resource Manager containers exposed by the current helper.

use std::num::NonZeroI64;

use serde::{Deserialize, Serialize};

use crate::{CallErr, primitives::WbPing};

use super::{InspectErr, WorkbenchInspection};

const INVENTORY: &str = "EWC_RmContainerInventory";

/// The containers reported by the native Resource Manager API.
#[derive(Debug, Eq, PartialEq, Serialize)]
pub struct ResourceManagerInventory {
    generation: NonZeroI64,
    #[serde(skip)]
    helper_source_tag: String,
    has_game: bool,
    in_play_mode: bool,
    manager_available: bool,
    containers: Vec<ResourceManagerContainer>,
}

/// An exposed container in native index order. A name can be empty.
#[derive(Debug, Deserialize, Eq, PartialEq, Serialize)]
pub struct ResourceManagerContainer {
    #[serde(deserialize_with = "crate::IntBool::deserialize")]
    available: bool,
    #[serde(rename(deserialize = "resourceName"))]
    resource_name: String,
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct InventoryRequest {
    expected_runtime_generation: NonZeroI64,
}

#[derive(Deserialize)]
#[serde(rename_all = "camelCase")]
struct InventoryReply {
    runtime_generation: NonZeroI64,
    #[serde(with = "crate::IntBool")]
    has_game: bool,
    #[serde(with = "crate::IntBool")]
    in_play_mode: bool,
    #[serde(with = "crate::IntBool")]
    resource_manager_available: bool,
    container_count: usize,
    containers: Vec<ResourceManagerContainer>,
}

impl ResourceManagerInventory {
    #[must_use]
    pub const fn manager_available(&self) -> bool {
        self.manager_available
    }

    #[must_use]
    pub fn containers(&self) -> &[ResourceManagerContainer] {
        &self.containers
    }

    #[must_use]
    pub const fn in_play_mode(&self) -> bool {
        self.in_play_mode
    }

    #[must_use]
    pub const fn runtime_generation(&self) -> NonZeroI64 {
        self.generation
    }

    /// The container slots of an available Resource Manager outside Play.
    pub(crate) const fn slot_count(&self) -> Option<i32> {
        if !self.manager_available || self.in_play_mode {
            return None;
        }
        match self.containers.as_slice() {
            [] => Some(0),
            [_] => Some(1),
            _ => None,
        }
    }

    /// Whether the selected document exposes a container. A config exposes none.
    pub(crate) fn exposes_document(&self) -> bool {
        self.containers
            .first()
            .is_some_and(ResourceManagerContainer::available)
    }

    pub(crate) const fn permits_guarded_close(&self) -> bool {
        self.has_game && self.slot_count().is_some()
    }

    pub(crate) fn same_context(&self, other: &Self) -> bool {
        self.helper_source_tag == other.helper_source_tag
            && self.has_game == other.has_game
            && self.in_play_mode == other.in_play_mode
            && self.manager_available == other.manager_available
            && self.containers == other.containers
    }
}

impl ResourceManagerContainer {
    #[must_use]
    pub const fn available(&self) -> bool {
        self.available
    }

    #[must_use]
    pub fn resource_name(&self) -> &str {
        &self.resource_name
    }
}

impl WorkbenchInspection<'_> {
    /// Observe the exposed Resource Manager container set and helper generation.
    /// The reply gives container presence and names. Dirtiness is unspecified.
    pub async fn resource_manager_inventory(&self) -> Result<ResourceManagerInventory, InspectErr> {
        self.loaded_projects().await?;
        let client = self.guarded_client();
        self.checked(async {
            let before = WbPing::try_ping(&client).await?;
            let reply: InventoryReply = client
                .helper()
                .call_unverified(
                    INVENTORY,
                    InventoryRequest {
                        expected_runtime_generation: before.runtime_generation(),
                    },
                )
                .await?;
            let after = WbPing::try_ping(&client).await?;
            if reply.runtime_generation != before.runtime_generation()
                || reply.runtime_generation != after.runtime_generation()
                || before.helper_source_tag() != after.helper_source_tag()
                || before.mode() != after.mode()
                || reply.in_play_mode != (after.mode() == "game")
            {
                return Err(invalid_inventory(
                    "the Workbench helper or Play state changed",
                ));
            }
            if reply.container_count != reply.containers.len()
                || (!reply.resource_manager_available && reply.container_count != 0)
                || (!reply.has_game && reply.in_play_mode)
                || reply
                    .containers
                    .iter()
                    .any(|item| !item.available && !item.resource_name.is_empty())
            {
                return Err(invalid_inventory("the native container fields disagree"));
            }
            Ok(ResourceManagerInventory {
                generation: reply.runtime_generation,
                helper_source_tag: after.helper_source_tag().into(),
                has_game: reply.has_game,
                in_play_mode: reply.in_play_mode,
                manager_available: reply.resource_manager_available,
                containers: reply.containers,
            })
        })
        .await?
        .map_err(Into::into)
    }
}

fn invalid_inventory(reason: &str) -> CallErr {
    CallErr::InvalidHandlerResponse {
        api_func: INVENTORY.into(),
        reason: reason.into(),
    }
}
