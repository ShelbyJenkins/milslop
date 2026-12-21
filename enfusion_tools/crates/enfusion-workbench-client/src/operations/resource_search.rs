//! Pages of the resources Workbench's resource database finds, sorted by path.

use std::num::NonZeroU32;

use serde::{Deserialize, Serialize};

use crate::{CallErr, Outcome, WorkbenchInspection, workbench::Read};

#[derive(Clone, Debug, Default, Serialize)]
#[cfg_attr(feature = "cli", derive(clap::Args))]
pub struct ResourceSearch {
    /// Matches to skip.
    #[cfg_attr(feature = "cli", arg(long, default_value_t))]
    pub offset: u32,
    /// Rows to return: 50 when omitted, and never more than 200.
    #[cfg_attr(feature = "cli", arg(long))]
    #[serde(skip_serializing_if = "Option::is_none")]
    pub limit: Option<NonZeroU32>,
    /// Folder to search, such as $ArmaReforger:Prefabs/Weapons. Every loaded add-on when omitted.
    #[cfg_attr(feature = "cli", arg(long, default_value = ""))]
    pub root: String,
    /// File extension without the dot, such as et. Repeat for more.
    #[cfg_attr(feature = "cli", arg(long = "extension"))]
    pub extensions: Vec<String>,
    /// Text the file name must contain, ignoring case. Repeat to require more.
    #[cfg_attr(feature = "cli", arg(long = "term"))]
    pub terms: Vec<String>,
}

#[derive(Debug, Deserialize, Serialize)]
#[serde(
    tag = "state",
    rename = "listed",
    rename_all(deserialize = "camelCase")
)]
pub struct ResourcePage {
    pub total_count: u32,
    pub returned_count: u32,
    pub offset: u32,
    #[serde(deserialize_with = "crate::IntBool::deserialize")]
    pub has_more: bool,
    // Workbench omits an empty registered array from the reply.
    #[serde(default)]
    pub resources: Vec<FoundResource>,
}

#[derive(Debug, Deserialize, Serialize)]
#[serde(rename_all(deserialize = "camelCase"))]
pub struct FoundResource {
    pub resource_name: String,
    pub path: String,
}

impl Read for ResourceSearch {
    const HANDLER: &'static str = "EWC_ResourceSearch";
    type Request = Self;
    type Reply = ResourcePage;

    fn request(&self) -> Self::Request {
        self.clone()
    }
}

impl WorkbenchInspection<'_> {
    /// Read one page and count all resources matching the filters.
    pub async fn resource_search(
        &self,
        search: &ResourceSearch,
    ) -> Result<Outcome<ResourcePage>, CallErr> {
        self.read(search).await
    }
}
