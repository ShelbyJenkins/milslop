//! enfusion-logistics - Workshop metadata
//! ===========================================
//!
//! Published add-on models and strict embedded-page contracts decode current
//! and historical Workshop revision metadata.

use std::{
    collections::BTreeSet,
    fmt::{self, Display, Formatter},
    io,
};

use crate::{AddonVersion, ByteSize, ModId};
use thiserror::Error;

use super::MAX_WORKSHOP_PAGE_BYTES;

/// What one Workshop request was asking about.
///
/// Carried by every [`MetadataErr`] so a failure names the add-on, the
/// revision, or the listing it came from rather than only the transport fault.
#[derive(Clone, Debug, Eq, PartialEq)]
pub enum LookupSubject {
    /// One add-on's current revision.
    Addon(ModId),
    /// One exact published revision of an add-on.
    Revision {
        /// Requested add-on.
        id: ModId,
        /// Requested revision.
        version: AddonVersion,
    },
    /// One page of the public search listing.
    Listing,
}

impl Display for LookupSubject {
    fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
        match self {
            Self::Addon(id) => write!(formatter, "add-on {id}"),
            Self::Revision { id, version } => {
                write!(formatter, "add-on {id} revision {version}")
            }
            Self::Listing => formatter.write_str("search listing"),
        }
    }
}

/// Typed outcome of one public Workshop lookup.
#[derive(Clone, Debug, Eq, PartialEq)]
pub enum MetadataLookup {
    /// The add-on exists and its metadata contract was valid.
    Found {
        /// Published metadata for the requested revision.
        metadata: Box<AddonMetadata>,
    },
    /// The Workshop returned HTTP 404 for the requested identity.
    NotFound {
        /// Identity that was not published.
        id: ModId,
    },
    /// The add-on exists, but the requested revision is not in its history.
    VersionNotFound {
        /// Requested add-on.
        id: ModId,
        /// Revision that was not published.
        version: AddonVersion,
        /// Revisions the Workshop lists as most recent, newest first.
        recent_versions: Vec<AddonVersion>,
    },
}

/// Public Workshop metadata for one add-on revision.
///
/// Fields split in two. Most describe the add-on itself and read the same
/// whichever revision was requested. [`Self::changelog`],
/// [`Self::version_size`], [`Self::game_version`], and
/// [`Self::scenarios`] describe the *requested* revision, which is the
/// current one unless [`Self::requested_version`] says otherwise.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct AddonMetadata {
    /// Published add-on identity.
    pub id: ModId,
    /// Published display name.
    pub name: String,
    /// Short Workshop summary.
    pub summary: String,
    /// Full Workshop description.
    pub description: String,
    /// Published license name.
    pub license: String,
    /// Primary publisher identity.
    pub author: WorkshopAuthor,
    /// Revision this lookup asked for, absent when it asked for the current one.
    pub requested_version: Option<AddonVersion>,
    /// Current published revision.
    pub current_version: AddonVersion,
    /// Requested revision's exact download size.
    pub version_size: ByteSize,
    /// Changelog published for the requested revision.
    pub changelog: String,
    /// Game version the requested revision declares.
    pub game_version: String,
    /// Scenarios the requested revision exposes.
    ///
    /// The one source of a published scenario's engine reference: local
    /// manifests record empty scenario lists on current builds (both
    /// writers, live-checked 2026-08-15), and [`WorkshopScenario::game_id`]
    /// carries a resource GUID that is not derivable from the add-on's own
    /// identity.
    pub scenarios: Vec<WorkshopScenario>,
    /// Revisions the Workshop lists as most recent, newest first.
    ///
    /// The Workshop caps this list; it is not the whole history.
    pub recent_versions: Vec<AddonVersion>,
    /// Direct dependencies of the requested revision.
    ///
    /// Only direct dependencies, never a nested tree: a caller that needs a
    /// dependency's own dependencies looks that dependency up.
    pub dependencies: Vec<WorkshopDependency>,
    /// Total downloads reported by the Workshop.
    pub download_total: u64,
    /// Server timestamp at which the add-on was created.
    pub created_at: String,
    /// Server timestamp of the latest add-on update.
    pub updated_at: String,
    /// Published tag names.
    pub tags: Vec<String>,
    /// Whether Workshop access is blocked.
    pub blocked: bool,
    /// Whether Workshop access is private.
    pub private: bool,
    /// Whether the add-on is omitted from public listings.
    pub unlisted: bool,
    /// Whether the Workshop marks the add-on obsolete.
    pub obsolete: bool,
}

impl AddonMetadata {
    /// Fill in every asset-level field, leaving the revision-level ones at
    /// values the caller replaces.
    fn from_asset(asset: AssetContract) -> Self {
        Self {
            id: asset.id,
            name: asset.name,
            summary: asset.summary,
            description: asset.description,
            license: asset.license,
            author: WorkshopAuthor {
                id: asset.author.id,
                username: asset.author.username,
            },
            requested_version: None,
            current_version: asset.current_version_number,
            version_size: ByteSize::b(asset.current_version_size),
            changelog: String::new(),
            game_version: asset.game_version,
            scenarios: Vec::new(),
            recent_versions: Vec::new(),
            dependencies: Vec::new(),
            download_total: 0,
            created_at: asset.created_at,
            updated_at: asset.updated_at,
            tags: asset.tags.into_iter().map(|tag| tag.name).collect(),
            blocked: asset.blocked,
            private: asset.private,
            unlisted: asset.unlisted,
            obsolete: asset.obsolete,
        }
    }

    fn from_revision(
        subject: &LookupSubject,
        asset: AssetContract,
        row: ChangelogRowContract,
        recent_versions: Vec<AddonVersion>,
        download_total: u64,
    ) -> Result<Self, MetadataErr> {
        if row.asset_id != asset.id {
            return Err(MetadataErr::Contract {
                subject: subject.clone(),
                message: format!("revision {} belongs to asset {}", row.version, row.asset_id),
            });
        }
        if row.dependency_tree.asset_id != asset.id {
            return Err(MetadataErr::Contract {
                subject: subject.clone(),
                message: format!(
                    "revision {} carries a dependency tree for asset {}",
                    row.version, row.dependency_tree.asset_id
                ),
            });
        }
        if row.dependency_tree.version != row.version {
            return Err(MetadataErr::Contract {
                subject: subject.clone(),
                message: format!(
                    "revision {} carries a dependency tree for revision {}",
                    row.version, row.dependency_tree.version
                ),
            });
        }

        // The published dependency tree names each dependency and pins its
        // exact revision, but the Workshop exposes it only for the current
        // revision. Historical revisions expose identities alone, so the
        // richer form is used whenever the requested revision is current.
        let dependencies = if row.version == asset.current_version_number {
            asset
                .dependencies
                .iter()
                .map(WorkshopDependency::published)
                .collect()
        } else {
            row.dependency_tree
                .dependencies_full
                .iter()
                .filter(|dependency| dependency.layer == 0)
                .map(WorkshopDependency::historical)
                .collect()
        };

        let scenarios = row
            .scenarios
            .iter()
            .map(WorkshopScenario::from_contract)
            .collect();
        Ok(Self {
            requested_version: Some(row.version),
            version_size: ByteSize::b(row.total_file_size),
            changelog: row.changelog,
            game_version: row.game_version,
            scenarios,
            recent_versions,
            dependencies,
            download_total,
            ..Self::from_asset(asset)
        })
    }
}

/// One published scenario of an add-on revision.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct WorkshopScenario {
    /// Display name the Workshop lists the scenario under.
    pub name: String,
    /// The engine resource reference a launch selects the scenario by,
    /// e.g. `{C5EAD55037EB4751}Missions/RHS_CombatOps_MSV.conf`. The
    /// braced GUID is a resource identity, not the add-on's own mod ID,
    /// so this reference cannot be reconstructed locally.
    pub game_id: String,
    /// Player count the scenario advertises.
    pub player_count: u64,
}

impl WorkshopScenario {
    fn from_contract(contract: &ScenarioContract) -> Self {
        Self {
            name: contract.name.clone(),
            game_id: contract.game_id.clone(),
            player_count: contract.player_count,
        }
    }
}

/// Public publisher identity attached to an add-on.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct WorkshopAuthor {
    /// Workshop account identity.
    pub id: String,
    /// Workshop display name.
    pub username: String,
}

/// One direct dependency of a published revision.
///
/// Everything but the identity is optional because the Workshop exposes the
/// named, version-pinned, sized form only for an add-on's current revision.
/// Ask for a historical revision and it names the required add-ons and nothing
/// more; look one of them up to learn the rest.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct WorkshopDependency {
    /// Required add-on identity.
    pub id: ModId,
    /// Required add-on name, when the Workshop published one.
    pub name: Option<String>,
    /// Required revision, when the Workshop published one.
    pub version: Option<AddonVersion>,
    /// Exact published download size of the required revision, when known.
    pub total_file_size: Option<ByteSize>,
}

impl WorkshopDependency {
    /// Build from the current revision's fully described dependency entry.
    fn published(contract: &DependencyContract) -> Self {
        Self {
            id: contract.asset.id,
            name: Some(contract.asset.name.clone()),
            version: Some(contract.version.clone()),
            total_file_size: Some(ByteSize::b(contract.total_file_size)),
        }
    }

    /// Build from a historical revision's identity-only dependency entry.
    fn historical(contract: &DependencyRefContract) -> Self {
        Self {
            id: contract.id,
            name: None,
            version: contract.version.clone(),
            total_file_size: None,
        }
    }
}

/// Failure to build the client, fetch a page, or validate its contract.
#[derive(Debug, Error)]
pub enum MetadataErr {
    /// The blocking HTTP client could not be initialized.
    #[error("could not initialize HTTP client: {0}")]
    Client(#[source] reqwest::Error),
    /// A caller-selected base URL was invalid.
    #[error("invalid Workshop base URL {value:?}: {message}")]
    BaseUrl {
        /// Rejected URL.
        value: String,
        /// Validation detail.
        message: String,
    },
    /// A search query could not be expressed as a request.
    #[error("invalid Workshop search query: {message}")]
    Query {
        /// Validation detail.
        message: String,
    },
    /// The HTTP request failed before a response was available.
    #[error("could not fetch Workshop {subject}: {source}")]
    Request {
        /// What was being fetched.
        subject: LookupSubject,
        /// Transport failure.
        source: reqwest::Error,
    },
    /// The Workshop returned a non-success status other than 404.
    #[error("Workshop {subject} returned HTTP {status}")]
    HttpStatus {
        /// What was being fetched.
        subject: LookupSubject,
        /// HTTP status code.
        status: u16,
    },
    /// The response body could not be read.
    #[error("could not read Workshop {subject}: {source}")]
    Read {
        /// What was being fetched.
        subject: LookupSubject,
        /// Body read failure.
        source: io::Error,
    },
    /// The response exceeded the defensive size limit.
    #[error("Workshop {subject} response is {found} bytes; maximum is {MAX_WORKSHOP_PAGE_BYTES}")]
    PageTooLarge {
        /// What was being fetched.
        subject: LookupSubject,
        /// Reported or observed response bytes.
        found: u64,
    },
    /// The HTML did not contain a usable server-rendered payload.
    #[error("Workshop {subject} contract mismatch: {message}")]
    PageShape {
        /// What was being fetched.
        subject: LookupSubject,
        /// Shape mismatch detail.
        message: String,
    },
    /// Embedded Workshop JSON did not match the observed schema.
    #[error("Workshop {subject} JSON shape changed: {source}")]
    Decode {
        /// What was being fetched.
        subject: LookupSubject,
        /// Strict JSON decoding failure.
        source: serde_json::Error,
    },
    /// Decoded identities or revision relationships disagreed.
    #[error("Workshop {subject} contract mismatch: {message}")]
    Contract {
        /// What was being fetched.
        subject: LookupSubject,
        /// Contract mismatch detail.
        message: String,
    },
}

/// What one changelog page said about the revision being walked toward.
///
/// The per-page answer [`MetadataParser::changelog_page`] hands back to
/// the walk in `fetch_revision`, which owns the decision to continue, stop
/// with `VersionNotFound`, or refuse an over-long history.
#[derive(Debug)]
pub enum RevisionPage {
    /// The requested revision is on this page.
    Found(Box<AddonMetadata>),
    /// The requested revision is not on this page. `exhausted` says whether
    /// this page ends the history, which is what makes "no such revision"
    /// provable; `recent_versions` carries the revisions that do exist for
    /// that answer.
    Absent {
        exhausted: bool,
        recent_versions: Vec<AddonVersion>,
    },
}

/// Strict decoder for Workshop detail and changelog pages.
pub struct MetadataParser;

impl MetadataParser {
    /// Decode one detail page into current-revision metadata.
    ///
    /// The pure half of [`crate::WorkshopClient::lookup`], split from the transport so
    /// the page-fixture tests drive the same decoding, identity checks, and
    /// field selection the live path runs rather than a copy of them.
    pub fn item_page(html: &str, id: ModId) -> Result<AddonMetadata, MetadataErr> {
        let subject = LookupSubject::Addon(id);
        let payload = EmbeddedPayload::read(&subject, html)?;
        let contract: NextData<ItemPageProps, IdentityQuery> = serde_json::from_str(payload)
            .map_err(|source| MetadataErr::Decode {
                subject: subject.clone(),
                source,
            })?;
        if contract.query.id != id {
            return Err(MetadataErr::Contract {
                subject,
                message: format!("page query identity is {}", contract.query.id),
            });
        }
        let ItemPageProps {
            path_id,
            asset,
            asset_version_detail,
            get_asset_download_total,
        } = contract.props.page_props;
        let recent_versions =
            Self::validate_page(&subject, path_id, &asset, &asset_version_detail, id)?;

        let dependencies = asset
            .dependencies
            .iter()
            .map(WorkshopDependency::published)
            .collect();
        let scenarios = asset
            .scenarios
            .iter()
            .map(WorkshopScenario::from_contract)
            .collect();
        Ok(AddonMetadata {
            requested_version: None,
            version_size: ByteSize::b(asset.current_version_size),
            changelog: asset_version_detail.changelog,
            game_version: asset.game_version.clone(),
            scenarios,
            recent_versions,
            dependencies,
            download_total: get_asset_download_total.total,
            ..AddonMetadata::from_asset(asset)
        })
    }

    /// Decode one changelog page and look for the requested revision on it.
    ///
    /// The pure half of [`crate::WorkshopClient::lookup`], split from the transport so
    /// the page-fixture tests drive the same decoding, identity checks, and
    /// page-echo checks the live walk runs rather than a copy of them.
    /// `expected_page` is the page the walk asked for; a page answering as a
    /// different one is a contract failure, not a miss.
    pub fn changelog_page(
        html: &str,
        id: ModId,
        version: &AddonVersion,
        expected_page: u32,
    ) -> Result<RevisionPage, MetadataErr> {
        let subject = LookupSubject::Revision {
            id,
            version: version.clone(),
        };
        let payload = EmbeddedPayload::read(&subject, html)?;
        let contract: NextData<ChangelogPageProps, IdentityQuery> =
            serde_json::from_str(payload).map_err(|source| MetadataErr::Decode {
                subject: subject.clone(),
                source,
            })?;
        if contract.query.id != id {
            return Err(MetadataErr::Contract {
                subject,
                message: format!("page query identity is {}", contract.query.id),
            });
        }
        let ChangelogPageProps {
            path_id,
            asset,
            asset_version_detail,
            get_asset_download_total,
            changelogs,
            page: answered_page,
            per_page,
        } = contract.props.page_props;
        if answered_page != expected_page {
            return Err(MetadataErr::Contract {
                subject,
                message: format!(
                    "history page {expected_page} was answered with page {answered_page}"
                ),
            });
        }
        if per_page == 0 {
            return Err(MetadataErr::Contract {
                subject,
                message: "history page reports a page size of zero".to_owned(),
            });
        }
        let recent_versions =
            Self::validate_page(&subject, path_id, &asset, &asset_version_detail, id)?;

        let mut rows = changelogs.rows;
        if let Some(index) = rows.iter().position(|row| &row.version == version) {
            let row = rows.swap_remove(index);
            return Ok(RevisionPage::Found(Box::new(AddonMetadata::from_revision(
                &subject,
                asset,
                row,
                recent_versions,
                get_asset_download_total.total,
            )?)));
        }

        let seen = u64::from(expected_page)
            .checked_mul(u64::from(per_page))
            .ok_or_else(|| MetadataErr::Contract {
                subject: subject.clone(),
                message: "revision-history pagination count overflowed".to_owned(),
            })?;
        Ok(RevisionPage::Absent {
            exhausted: seen >= changelogs.count,
            recent_versions,
        })
    }

    fn validate_page(
        subject: &LookupSubject,
        path_id: ModId,
        asset: &AssetContract,
        detail: &AssetVersionDetailContract,
        requested_id: ModId,
    ) -> Result<Vec<AddonVersion>, MetadataErr> {
        let mismatch = |message: String| MetadataErr::Contract {
            subject: subject.clone(),
            message,
        };
        if path_id != requested_id {
            return Err(mismatch(format!("page path identity is {path_id}")));
        }
        if asset.id != requested_id {
            return Err(mismatch(format!("asset.id is {}", asset.id)));
        }
        if asset.kind != "addon" {
            return Err(mismatch(format!(
                "asset.type is {:?}, expected \"addon\"",
                asset.kind
            )));
        }
        if asset.name.trim().is_empty() || asset.author.username.trim().is_empty() {
            return Err(mismatch(
                "asset name or author username is empty".to_owned(),
            ));
        }

        let mut seen = BTreeSet::new();
        let mut current_matches = 0_usize;
        let mut recent_versions = Vec::with_capacity(asset.versions.len());
        for version in &asset.versions {
            if version.asset_id != requested_id {
                return Err(mismatch(format!(
                    "revision {} belongs to asset {}",
                    version.version, version.asset_id
                )));
            }
            if !seen.insert(version.version.clone()) {
                return Err(mismatch(format!(
                    "revision {} appears more than once",
                    version.version
                )));
            }
            if version.version == asset.current_version_number {
                current_matches = 1;
                if version.total_file_size != asset.current_version_size {
                    return Err(mismatch(format!(
                        "current revision size is {}, but its history entry says {}",
                        asset.current_version_size, version.total_file_size
                    )));
                }
            }
            recent_versions.push(version.version.clone());
        }
        if current_matches != 1 {
            return Err(mismatch(format!(
                "current revision {} appears {current_matches} times in revision history",
                asset.current_version_number
            )));
        }
        if detail.dependencies.len() != asset.dependencies.len() {
            return Err(mismatch(format!(
                "current revision detail lists {} dependencies, but the asset lists {}",
                detail.dependencies.len(),
                asset.dependencies.len()
            )));
        }
        if detail.scenarios.len() != asset.scenarios.len() {
            return Err(mismatch(format!(
                "current revision detail lists {} scenarios, but the asset lists {}",
                detail.scenarios.len(),
                asset.scenarios.len()
            )));
        }
        Ok(recent_versions)
    }
}

#[derive(serde::Deserialize)]
struct IdentityQuery {
    id: ModId,
}

#[derive(serde::Deserialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
struct ItemPageProps {
    path_id: ModId,
    asset: AssetContract,
    asset_version_detail: AssetVersionDetailContract,
    get_asset_download_total: DownloadTotalContract,
}

#[derive(serde::Deserialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
struct ChangelogPageProps {
    path_id: ModId,
    asset: AssetContract,
    asset_version_detail: AssetVersionDetailContract,
    get_asset_download_total: DownloadTotalContract,
    changelogs: ChangelogsContract,
    page: u32,
    per_page: u32,
}

#[derive(serde::Deserialize)]
#[serde(deny_unknown_fields)]
struct ChangelogsContract {
    count: u64,
    rows: Vec<ChangelogRowContract>,
}

#[derive(serde::Deserialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
#[expect(
    dead_code,
    reason = "unused fields are strict schema sentinels for the captured Workshop contract"
)]
struct ChangelogRowContract {
    platform_compatibility_value: serde_json::Value,
    id: String,
    version: AddonVersion,
    processing: String,
    changelog: String,
    approved: bool,
    published: bool,
    game_version: String,
    min_game_version: serde_json::Value,
    platform_compatibility: serde_json::Value,
    total_file_size: u64,
    total_deduplicated_file_size: u64,
    stolen_content_percentage_estimate: serde_json::Value,
    scenarios: Vec<ScenarioContract>,
    meta: Option<serde_json::Value>,
    deleted_at: Option<serde_json::Value>,
    milestone: bool,
    created_at: String,
    updated_at: String,
    asset_id: ModId,
    dependency_tree: ChangelogDependencyTreeContract,
}

#[derive(serde::Deserialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
#[expect(
    dead_code,
    reason = "unused fields are strict schema sentinels for the captured Workshop contract"
)]
struct ScenarioContract {
    name: String,
    image: Option<serde_json::Value>,
    game_id: String,
    game_mode: serde_json::Value,
    author_name: serde_json::Value,
    description: serde_json::Value,
    player_count: u64,
}

#[derive(serde::Deserialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
#[expect(
    dead_code,
    reason = "unused fields are strict schema sentinels for the captured Workshop contract"
)]
struct ChangelogDependencyTreeContract {
    platform_compatibility_value: serde_json::Value,
    access: String,
    access_value: u64,
    asset_id: ModId,
    asset_version_id: u64,
    version: AddonVersion,
    game_version: String,
    platform_compatibility: serde_json::Value,
    deleted_at: Option<serde_json::Value>,
    unlisted: bool,
    private: bool,
    blocked: bool,
    dependencies: Vec<ModId>,
    dependencies_full: Vec<DependencyRefContract>,
}

#[derive(serde::Deserialize)]
#[serde(deny_unknown_fields)]
struct DependencyRefContract {
    id: ModId,
    layer: u32,
    version: Option<AddonVersion>,
}

#[derive(serde::Deserialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
#[expect(
    dead_code,
    reason = "unused fields are strict schema sentinels for the captured Workshop contract"
)]
struct AssetContract {
    average_rating: f64,
    id: ModId,
    name: String,
    #[serde(rename = "type")]
    kind: String,
    summary: String,
    description: String,
    license: String,
    license_text: Option<String>,
    unlisted: bool,
    private: bool,
    blocked: bool,
    rating_count: u64,
    subscriber_count: u64,
    current_version_number: AddonVersion,
    current_version_size: u64,
    previews: Vec<serde_json::Value>,
    screenshots: Vec<serde_json::Value>,
    meta: Option<serde_json::Value>,
    created_at: String,
    updated_at: String,
    current_version_id: u64,
    author: AuthorContract,
    contributors: Vec<serde_json::Value>,
    tags: Vec<TagContract>,
    dependency_tree: serde_json::Value,
    reported: bool,
    ratings: serde_json::Value,
    game_version: String,
    obsolete: bool,
    scenarios: Vec<ScenarioContract>,
    versions: Vec<VersionContract>,
    dependencies: Vec<DependencyContract>,
}

#[derive(serde::Deserialize)]
#[serde(deny_unknown_fields)]
struct AssetVersionDetailContract {
    changelog: String,
    scenarios: Vec<serde_json::Value>,
    dependencies: Vec<serde_json::Value>,
}

#[derive(serde::Deserialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
#[expect(
    dead_code,
    reason = "unused fields are strict schema sentinels for the captured Workshop contract"
)]
struct VersionContract {
    version: AddonVersion,
    approved: bool,
    published: bool,
    game_version: String,
    min_game_version: serde_json::Value,
    platform_compatibility: u64,
    total_file_size: u64,
    meta: Option<serde_json::Value>,
    milestone: bool,
    created_at: String,
    updated_at: String,
    asset_id: ModId,
    scenarios_count: usize,
    dependencies_count: usize,
}

#[derive(serde::Deserialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
#[expect(
    dead_code,
    reason = "unused fields are strict schema sentinels for the captured Workshop contract"
)]
struct DependencyContract {
    dependencies: Vec<Self>,
    version: AddonVersion,
    blocked: bool,
    private: bool,
    published: bool,
    total_file_size: u64,
    asset: DependencyAssetContract,
}

#[derive(serde::Deserialize)]
#[serde(deny_unknown_fields)]
struct DependencyAssetContract {
    id: ModId,
    name: String,
}

#[derive(serde::Deserialize)]
#[serde(deny_unknown_fields)]
struct DownloadTotalContract {
    total: u64,
}

const NEXT_DATA_ID: &str = "id=\"__NEXT_DATA__\"";
const SCRIPT_END: &str = "</script>";

/// Extracts the embedded server-rendered JSON payload.
pub struct EmbeddedPayload;

impl EmbeddedPayload {
    /// Extract the server-rendered JSON payload embedded in a Workshop page.
    pub fn read<'html>(
        subject: &LookupSubject,
        html: &'html str,
    ) -> Result<&'html str, MetadataErr> {
        let marker = html
            .find(NEXT_DATA_ID)
            .ok_or_else(|| MetadataErr::PageShape {
                subject: subject.clone(),
                message: "Workshop page has no __NEXT_DATA__ element".to_owned(),
            })?;
        let after_marker = html.get(marker..).ok_or_else(|| MetadataErr::PageShape {
            subject: subject.clone(),
            message: "Workshop __NEXT_DATA__ marker was not on a text boundary".to_owned(),
        })?;
        let opening = after_marker
            .find('>')
            .and_then(|relative| marker.checked_add(relative))
            .and_then(|offset| offset.checked_add(1))
            .ok_or_else(|| MetadataErr::PageShape {
                subject: subject.clone(),
                message: "Workshop __NEXT_DATA__ element has no opening terminator".to_owned(),
            })?;
        let after_opening = html.get(opening..).ok_or_else(|| MetadataErr::PageShape {
            subject: subject.clone(),
            message: "Workshop __NEXT_DATA__ payload was not on a text boundary".to_owned(),
        })?;
        let closing = after_opening
            .find(SCRIPT_END)
            .and_then(|relative| opening.checked_add(relative))
            .ok_or_else(|| MetadataErr::PageShape {
                subject: subject.clone(),
                message: "Workshop __NEXT_DATA__ element has no closing tag".to_owned(),
            })?;
        let payload = html
            .get(opening..closing)
            .ok_or_else(|| MetadataErr::PageShape {
                subject: subject.clone(),
                message: "Workshop __NEXT_DATA__ payload range was invalid".to_owned(),
            })?;
        if payload.trim().is_empty() {
            return Err(MetadataErr::PageShape {
                subject: subject.clone(),
                message: "Workshop __NEXT_DATA__ payload is empty".to_owned(),
            });
        }
        Ok(payload)
    }
}

#[derive(serde::Deserialize)]
pub struct NextData<P, Q> {
    pub props: NextProps<P>,
    pub query: Q,
}

#[derive(serde::Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct NextProps<P> {
    pub page_props: P,
}

#[derive(serde::Deserialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
#[expect(
    dead_code,
    reason = "unused fields are strict schema sentinels for the captured Workshop contract"
)]
pub struct AuthorContract {
    roles: Option<serde_json::Value>,
    pub id: String,
    pub username: String,
    personal_blocked: Option<bool>,
}

#[derive(serde::Deserialize)]
#[serde(deny_unknown_fields)]
#[expect(
    dead_code,
    reason = "unused fields are strict schema sentinels for the captured Workshop contract"
)]
pub struct TagContract {
    pub name: String,
    category: Option<serde_json::Value>,
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    clippy::indexing_slicing,
    clippy::panic,
    reason = "page-fixture assertions stop immediately with Workshop-contract context"
)]
mod tests {
    use super::*;
    use crate::testkit::unit::version;

    const ITEM_PAGE: &str = include_str!("../../../tests/pages/item.html");
    const CHANGELOG_PAGE_ONE: &str = include_str!("../../../tests/pages/changelog_page1.html");
    const CHANGELOG_PAGE_TWO: &str = include_str!("../../../tests/pages/changelog_page2.html");

    const ADDON: ModId = ModId::new(0x0123_4567_89AB_CDEF);

    /// Drive the production detail-page decoder against a fixture page.
    fn parse_item(html: &str, id: ModId) -> Result<AddonMetadata, MetadataErr> {
        MetadataParser::item_page(html, id)
    }

    /// Drive the production changelog-page decoder against a fixture page.
    /// `expected_page` must match the page the fixture reports answering.
    fn parse_revision(
        html: &str,
        id: ModId,
        wanted: &AddonVersion,
        expected_page: u32,
    ) -> Result<RevisionPage, MetadataErr> {
        MetadataParser::changelog_page(html, id, wanted, expected_page)
    }

    #[test]
    fn a_detail_page_decodes_into_current_revision_metadata() {
        let metadata = parse_item(ITEM_PAGE, ADDON).expect("fixture detail page decodes");

        assert_eq!(metadata.id, ADDON);
        assert_eq!(metadata.name, "Example Add-on 1");
        assert_eq!(metadata.author.username, "Example Author 1");
        assert_eq!(metadata.requested_version, None);
        assert_eq!(metadata.current_version, version("0.16.5150"));
        assert_eq!(metadata.version_size, ByteSize::b(204_219_382));
        assert_eq!(metadata.game_version, "1.8.0.10");
        assert_eq!(metadata.changelog, "Example changes 1.\r\n");
        assert_ne!(metadata.summary, "");
        assert_ne!(metadata.description, "");
    }

    /// The Workshop caps the detail page's revision list, so `recent_versions`
    /// is a recent window and the name has to keep saying so.
    #[test]
    fn a_detail_page_reports_only_the_revisions_it_publishes() {
        let metadata = parse_item(ITEM_PAGE, ADDON).expect("fixture detail page decodes");

        assert_eq!(metadata.recent_versions.len(), 10);
        assert_eq!(metadata.recent_versions[0], version("0.16.5150"));
        assert_eq!(metadata.recent_versions[0], metadata.current_version);
    }

    /// The current revision's dependencies arrive fully described, and the
    /// nested tree below them is deliberately dropped.
    #[test]
    fn current_dependencies_are_named_pinned_and_flat() {
        let metadata = parse_item(ITEM_PAGE, ADDON).expect("fixture detail page decodes");

        assert_eq!(metadata.dependencies.len(), 2);
        let first = &metadata.dependencies[0];
        assert_eq!(first.id, ModId::new(0xAAAA_AAAA_AAAA_AAA1));
        assert_eq!(first.name.as_deref(), Some("Example Add-on 2"));
        assert_eq!(first.version.as_ref(), Some(&version("0.16.5150")));
        assert_eq!(first.total_file_size, Some(ByteSize::b(6_343_204_665)));
    }

    /// Dropping the nesting loses nothing, and this is what makes that true
    /// rather than merely convenient: Enfusion declarations are flat, so an
    /// add-on names every add-on it needs and the published tree is always
    /// one level deep. Asserted against the page contract rather than the
    /// parsed metadata, since the parse is what discards the nesting — if the
    /// service ever populates it, this fails and
    /// `Downloader::resolve_requests` needs revisiting.
    #[test]
    fn the_published_dependency_tree_is_never_nested() {
        let subject = LookupSubject::Addon(ADDON);
        let payload = EmbeddedPayload::read(&subject, ITEM_PAGE).expect("payload is present");
        let contract: NextData<ItemPageProps, IdentityQuery> =
            serde_json::from_str(payload).expect("fixture detail page decodes");

        let dependencies = contract.props.page_props.asset.dependencies;
        assert!(!dependencies.is_empty(), "the fixture has dependencies");
        for dependency in &dependencies {
            assert!(
                dependency.dependencies.is_empty(),
                "{} published a nested dependency list",
                dependency.asset.id
            );
        }
    }

    #[test]
    fn a_changelog_page_answers_a_pinned_lookup_for_the_current_revision() {
        let outcome = parse_revision(CHANGELOG_PAGE_ONE, ADDON, &version("0.16.5150"), 1)
            .expect("fixture changelog page decodes");

        let RevisionPage::Found(metadata) = outcome else {
            panic!("the current revision is in the first history page");
        };
        assert_eq!(metadata.requested_version, Some(version("0.16.5150")));
        assert_eq!(metadata.current_version, version("0.16.5150"));
        assert_eq!(metadata.version_size, ByteSize::b(204_219_382));
        assert_eq!(metadata.scenarios.len(), 2);
        // The reference the page publishes is the launch selector, and its
        // braced GUID is a resource identity distinct from the mod's own.
        let first = &metadata.scenarios[0];
        assert_eq!(first.name, "Example Scenario 1");
        assert_eq!(first.game_id, "{0000000000000001}Missions/Example_1.conf");
        assert_eq!(first.player_count, 16);
        // Current revision, so the richly described dependency form applies.
        assert_eq!(metadata.dependencies.len(), 2);
        assert!(metadata.dependencies[0].name.is_some());
    }

    /// A historical revision reports its own changelog, size, and game
    /// version — not the current revision's.
    #[test]
    fn a_pinned_historical_revision_reports_its_own_fields() {
        let outcome = parse_revision(CHANGELOG_PAGE_ONE, ADDON, &version("0.15.5104"), 1)
            .expect("fixture changelog page decodes");

        let RevisionPage::Found(metadata) = outcome else {
            panic!("0.15.5104 is in the first history page");
        };
        assert_eq!(metadata.requested_version, Some(version("0.15.5104")));
        assert_eq!(metadata.current_version, version("0.16.5150"));
        assert_ne!(metadata.version_size, ByteSize::b(204_219_382));
        assert_ne!(metadata.game_version, "1.8.0.10");
    }

    /// Historical dependency entries are identities alone. Reporting them as
    /// named and pinned would be inventing data the Workshop never published.
    #[test]
    fn historical_dependencies_carry_identity_only() {
        let outcome = parse_revision(CHANGELOG_PAGE_ONE, ADDON, &version("0.15.5104"), 1)
            .expect("fixture changelog page decodes");

        let RevisionPage::Found(metadata) = outcome else {
            panic!("0.15.5104 is in the first history page");
        };
        assert_eq!(metadata.dependencies.len(), 2);
        for dependency in &metadata.dependencies {
            assert!(dependency.name.is_none());
            assert!(dependency.version.is_none());
            assert!(dependency.total_file_size.is_none());
        }
    }

    #[test]
    fn the_second_history_page_holds_older_revisions() {
        let outcome = parse_revision(CHANGELOG_PAGE_TWO, ADDON, &version("0.9.3094"), 2)
            .expect("fixture changelog page decodes");

        let RevisionPage::Found(metadata) = outcome else {
            panic!("0.9.3094 is in the second history page");
        };
        assert_eq!(metadata.requested_version, Some(version("0.9.3094")));
    }

    /// The last page of history is where "no such revision" becomes provable,
    /// and the answer carries the revisions that do exist.
    #[test]
    fn an_unpublished_revision_reports_the_recent_ones_instead() {
        let outcome = parse_revision(CHANGELOG_PAGE_TWO, ADDON, &version("99.99.9999"), 2)
            .expect("fixture changelog page decodes");

        let RevisionPage::Absent {
            exhausted,
            recent_versions,
        } = outcome
        else {
            panic!("99.99.9999 was never published");
        };
        assert!(exhausted, "the second page ends the history");
        assert_eq!(recent_versions[0], version("0.16.5150"));
    }

    /// A page answering as a different page than the walk asked for is a
    /// contract failure: trusting it could skip or repeat a slice of history.
    #[test]
    fn a_history_page_answering_the_wrong_page_is_refused() {
        let error = parse_revision(CHANGELOG_PAGE_TWO, ADDON, &version("0.9.3094"), 1)
            .expect_err("the fixture answers as page two");

        assert!(
            matches!(&error, MetadataErr::Contract { message, .. } if message.contains("answered with page 2")),
            "expected a page-echo contract mismatch, got {error}"
        );
    }

    /// The identity checks exist so a page fetched for one add-on can never be
    /// reported as another's. The query echo is the first of them to fire.
    #[test]
    fn a_page_for_a_different_add_on_is_refused() {
        let error = parse_item(ITEM_PAGE, ModId::new(0x0BAD_F00D_DEAD_C0DE))
            .expect_err("the fixture belongs to a different add-on");

        assert!(
            matches!(&error, MetadataErr::Contract { message, .. } if message.contains("page query identity")),
            "expected a query-identity contract mismatch, got {error}"
        );
    }

    #[test]
    fn malformed_embedded_payload_boundaries_are_refused_precisely() {
        let cases = [
            (
                "<html></html>",
                "Workshop page has no __NEXT_DATA__ element",
            ),
            (
                "<script id=\"__NEXT_DATA__\"",
                "Workshop __NEXT_DATA__ element has no opening terminator",
            ),
            (
                "<script id=\"__NEXT_DATA__\">{}",
                "Workshop __NEXT_DATA__ element has no closing tag",
            ),
            (
                "<script id=\"__NEXT_DATA__\">  </script>",
                "Workshop __NEXT_DATA__ payload is empty",
            ),
        ];

        for (html, expected) in cases {
            let error = EmbeddedPayload::read(&LookupSubject::Addon(ADDON), html)
                .expect_err("the malformed boundary must refuse");
            assert!(
                matches!(&error, MetadataErr::PageShape { message, .. } if message == expected),
                "expected {expected:?}, got {error}"
            );
        }
    }

    /// Unknown fields are the drift alarm: the crate would rather fail loudly
    /// than report metadata parsed against a schema that has moved.
    #[test]
    fn an_unmodeled_field_fails_the_decode() {
        let payload = r#"{"props":{"pageProps":{"pathId":"0123456789ABCDEF","asset":{},
            "assetVersionDetail":{},"getAssetDownloadTotal":{"total":1},"surprise":true}},
            "query":{"id":"0123456789ABCDEF"}}"#;

        let decoded: Result<NextData<ItemPageProps, IdentityQuery>, _> =
            serde_json::from_str(payload);

        assert!(decoded.is_err(), "an unmodeled page field must not decode");
    }

    #[test]
    fn subjects_name_what_was_being_fetched() {
        assert_eq!(
            LookupSubject::Addon(ADDON).to_string(),
            format!("add-on {ADDON}")
        );
        assert_eq!(
            LookupSubject::Revision {
                id: ADDON,
                version: version("1.2.3"),
            }
            .to_string(),
            format!("add-on {ADDON} revision 1.2.3")
        );
        assert_eq!(LookupSubject::Listing.to_string(), "search listing");
    }
}
