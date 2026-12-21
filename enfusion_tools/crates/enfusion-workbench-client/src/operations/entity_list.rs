//! Filtered pages of entities in World Editor order.

use std::num::NonZeroU32;

use serde::{Deserialize, Serialize};

use crate::{CallErr, Outcome, WorkbenchInspection, workbench::Read};

#[derive(Clone, Debug, Default, Serialize)]
#[serde(rename_all = "camelCase")]
#[cfg_attr(feature = "cli", derive(clap::Args))]
pub struct EntityList {
    /// Matches to skip.
    #[cfg_attr(feature = "cli", arg(long, default_value_t))]
    pub offset: u32,
    /// Rows to return: 50 when omitted, and never more than 200.
    #[cfg_attr(feature = "cli", arg(long))]
    #[serde(skip_serializing_if = "Option::is_none")]
    pub limit: Option<NonZeroU32>,
    /// Case-sensitive substring of the name, class or resource name.
    #[cfg_attr(feature = "cli", arg(long, default_value = ""))]
    pub query: String,
    /// Case-sensitive substring of the class name.
    #[cfg_attr(feature = "cli", arg(long, default_value = ""))]
    pub class_name: String,
    /// Only entities of this layer.
    #[cfg_attr(feature = "cli", arg(long))]
    #[serde(skip_serializing_if = "Option::is_none")]
    pub layer_id: Option<u32>,
    /// Only entities of this sub-scene.
    #[cfg_attr(feature = "cli", arg(long))]
    #[serde(skip_serializing_if = "Option::is_none")]
    pub sub_scene: Option<u32>,
}

#[derive(Debug, Deserialize, Serialize)]
#[serde(
    tag = "state",
    rename = "listed",
    rename_all(deserialize = "camelCase")
)]
pub struct EntityPage {
    pub total_count: u32,
    pub returned_count: u32,
    pub offset: u32,
    #[serde(deserialize_with = "crate::IntBool::deserialize")]
    pub has_more: bool,
    // Workbench omits an empty registered array from the reply.
    #[serde(default)]
    pub entities: Vec<ListedEntity>,
}

#[derive(Debug, Deserialize, Serialize)]
#[serde(rename_all(deserialize = "camelCase"))]
pub struct ListedEntity {
    pub id: String,
    pub name: String,
    pub class_name: String,
    pub position: String,
    pub resource_name: String,
    pub layer_id: i32,
    pub sub_scene: i32,
}

impl Read for EntityList {
    const HANDLER: &'static str = "EWC_EntityList";
    type Request = Self;
    type Reply = EntityPage;

    fn request(&self) -> Self::Request {
        self.clone()
    }
}

impl WorkbenchInspection<'_> {
    /// Read one page and count all entities matching the filters.
    pub async fn entity_list(&self, list: &EntityList) -> Result<Outcome<EntityPage>, CallErr> {
        self.read(list).await
    }
}
