//! duct-ops-enfusion - Workshop search and metadata
//! ===============================================

use std::num::NonZeroU32;

use enfusion_logistics::{
    AddonMetadata, Freshness, MetadataLookup, SearchHit, SearchQuery, WorkshopAuthor,
    WorkshopClient,
};

use super::*;

#[derive(Debug, Serialize)]
#[serde(tag = "state", rename = "found")]
pub struct SearchResults {
    pub page: NonZeroU32,
    pub total_count: u64,
    pub results: Vec<Hit>,
}

#[derive(Debug, Serialize)]
pub struct Hit(#[serde(with = "HitFields")] pub SearchHit);

#[derive(Serialize)]
#[serde(remote = "SearchHit")]
struct HitFields {
    id: ModId,
    name: String,
    summary: String,
    #[serde(with = "Author")]
    author: WorkshopAuthor,
    tags: Vec<String>,
    current_version: AddonVersion,
    #[serde(getter = "current_version_size")]
    current_version_size: String,
    average_rating: f64,
    rating_count: u64,
    subscriber_count: u64,
    created_at: String,
    updated_at: String,
}

#[derive(Serialize)]
#[serde(remote = "WorkshopAuthor")]
struct Author {
    id: String,
    username: String,
}

#[derive(Debug, Serialize)]
pub struct AddonInfo {
    #[serde(flatten)]
    pub publication: Publication,
    pub installed: Vec<AddonCopy>,
    pub roots_searched: Vec<String>,
}

#[derive(Debug, Serialize)]
#[serde(tag = "state", rename_all = "snake_case")]
pub enum Publication {
    Found {
        metadata: Box<Metadata>,
    },
    NotFound {
        id: ModId,
    },
    VersionNotFound {
        id: ModId,
        version: AddonVersion,
        recent_versions: Vec<AddonVersion>,
    },
}

#[derive(Debug, Serialize)]
pub struct Metadata {
    pub id: ModId,
    pub name: String,
    pub summary: String,
    pub license: String,
    #[serde(with = "Author")]
    pub author: WorkshopAuthor,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub requested_version: Option<AddonVersion>,
    pub current_version: AddonVersion,
    pub version_size: String,
    pub changelog: String,
    pub game_version: String,
    pub scenarios: Vec<Scenario>,
    pub recent_versions: Vec<AddonVersion>,
    pub dependencies: Vec<PublishedDependency>,
    pub download_total: u64,
    pub created_at: String,
    pub updated_at: String,
    pub tags: Vec<String>,
    pub blocked: bool,
    pub private: bool,
    pub unlisted: bool,
    pub obsolete: bool,
}

#[derive(Debug, Serialize)]
pub struct Scenario {
    pub name: String,
    pub game_id: String,
    pub player_count: u64,
}

#[derive(Debug, Serialize)]
pub struct PublishedDependency {
    pub id: ModId,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub name: Option<String>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub version: Option<AddonVersion>,
    #[serde(skip_serializing_if = "Option::is_none")]
    pub total_file_size: Option<String>,
}

impl From<AddonMetadata> for Metadata {
    fn from(metadata: AddonMetadata) -> Self {
        Self {
            id: metadata.id,
            name: metadata.name,
            summary: metadata.summary,
            license: metadata.license,
            author: metadata.author,
            requested_version: metadata.requested_version,
            current_version: metadata.current_version,
            version_size: metadata.version_size.display().si().to_string(),
            changelog: metadata.changelog,
            game_version: metadata.game_version,
            scenarios: metadata
                .scenarios
                .into_iter()
                .map(|scenario| Scenario {
                    name: scenario.name,
                    game_id: scenario.game_id,
                    player_count: scenario.player_count,
                })
                .collect(),
            recent_versions: metadata.recent_versions,
            dependencies: metadata
                .dependencies
                .into_iter()
                .map(|dependency| PublishedDependency {
                    id: dependency.id,
                    name: dependency.name,
                    version: dependency.version,
                    total_file_size: dependency
                        .total_file_size
                        .map(|size| size.display().si().to_string()),
                })
                .collect(),
            download_total: metadata.download_total,
            created_at: metadata.created_at,
            updated_at: metadata.updated_at,
            tags: metadata.tags,
            blocked: metadata.blocked,
            private: metadata.private,
            unlisted: metadata.unlisted,
            obsolete: metadata.obsolete,
        }
    }
}

fn current_version_size(hit: &SearchHit) -> String {
    hit.current_version_size.display().si().to_string()
}

impl SearchResults {
    pub fn find(query: &SearchQuery) -> Result<Self, Refusal> {
        let page = WorkshopClient::new()?.search(query)?;
        Ok(Self {
            page: page.page,
            total_count: page.total_count,
            results: page.results.into_iter().map(Hit).collect(),
        })
    }
}

impl AddonInfo {
    pub fn find(
        id: ModId,
        version: Option<&AddonVersion>,
        addon_dirs: &[AbsolutePath],
    ) -> Result<Self, Refusal> {
        let publication = match WorkshopClient::new()?.lookup(id, version, Freshness::Refresh)? {
            MetadataLookup::Found { metadata } => Publication::Found {
                metadata: Box::new((*metadata).into()),
            },
            MetadataLookup::NotFound { id } => Publication::NotFound { id },
            MetadataLookup::VersionNotFound {
                id,
                version,
                recent_versions,
            } => Publication::VersionNotFound {
                id,
                version,
                recent_versions,
            },
        };
        let inventory = inventory::scan(addon_dirs)?;
        Ok(Self {
            publication,
            installed: inventory.locations(id).map(AddonCopy::from).collect(),
            roots_searched: inventory::roots(&inventory),
        })
    }
}
