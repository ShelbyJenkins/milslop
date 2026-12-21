//! enfusion-logistics - Public Workshop search
//! ===============================================
//!
//! The Workshop's own listing page is the search surface: the same
//! `__NEXT_DATA__` payload the detail pages carry, holding one page of
//! results and the total number of matches.
//!
//! There is no query language. The service matches whitespace-separated terms
//! as case-insensitive substrings, all of which must match — `AND`, `OR`, `-`,
//! `+`, and quotation marks are matched literally, so a caller that spells a
//! query the way a search engine would gets zero results rather than a
//! refinement. Tags are free text rather than a maintained vocabulary, and an
//! add-on carrying any one of them matches.
//!
//! Search results are never cached. A listing is a view of a catalog that
//! changes as people publish, and it is cheap to re-ask; caching it would
//! trade a real answer for a stale one to save one round trip.

use std::num::NonZeroU32;

use crate::{AddonVersion, ByteSize, ModId};

use super::metadata::{
    AuthorContract, EmbeddedPayload, LookupSubject, MetadataErr, NextData, TagContract,
    WorkshopAuthor,
};

#[cfg(test)]
use super::client::WORKSHOP_URL;

/// Maximum accepted UTF-8 byte length of search text.
const MAX_SEARCH_TEXT_BYTES: usize = 256;
/// Maximum accepted UTF-8 byte length of one tag.
const MAX_TAG_BYTES: usize = 64;
/// Maximum accepted number of tags in one query.
const MAX_TAGS: usize = 16;

/// One page of the public Workshop listing to ask for.
///
/// The default query is the unfiltered listing, sorted by popularity, first
/// page — exactly what the Workshop's own landing page shows.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct SearchQuery {
    text: Option<String>,
    tags: Vec<String>,
    sort: SortOrder,
    page: NonZeroU32,
}

impl Default for SearchQuery {
    fn default() -> Self {
        Self {
            text: None,
            tags: Vec::new(),
            sort: SortOrder::default(),
            page: NonZeroU32::MIN,
        }
    }
}

impl SearchQuery {
    /// Build the unfiltered first page, sorted by popularity.
    #[must_use]
    pub fn new() -> Self {
        Self::default()
    }

    /// Match add-ons whose text contains every whitespace-separated term.
    #[must_use]
    pub fn with_text(mut self, text: impl Into<String>) -> Self {
        self.text = Some(text.into());
        self
    }

    /// Match add-ons carrying any one of these tags.
    #[must_use]
    pub fn with_tags<I, T>(mut self, tags: I) -> Self
    where
        I: IntoIterator<Item = T>,
        T: Into<String>,
    {
        self.tags = tags.into_iter().map(Into::into).collect();
        self
    }

    /// Order the results.
    #[must_use]
    pub const fn with_sort(mut self, sort: SortOrder) -> Self {
        self.sort = sort;
        self
    }

    /// Select which page of results to read. Pages are one-based.
    #[must_use]
    pub const fn with_page(mut self, page: NonZeroU32) -> Self {
        self.page = page;
        self
    }

    /// Free-text terms this query matches on.
    #[must_use]
    pub fn text(&self) -> Option<&str> {
        self.text.as_deref()
    }

    /// Tags this query matches on.
    #[must_use]
    pub fn tags(&self) -> &[String] {
        &self.tags
    }

    /// Result ordering.
    #[must_use]
    pub const fn sort(&self) -> SortOrder {
        self.sort
    }

    /// One-based page number.
    #[must_use]
    pub const fn page(&self) -> NonZeroU32 {
        self.page
    }
}

/// Order the Workshop applies to a listing.
#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
pub enum SortOrder {
    /// Most popular first. The Workshop's own default.
    #[default]
    Popularity,
    /// Most recently updated first.
    Newest,
    /// Most subscribed first.
    Subscribers,
    /// Smallest download first.
    VersionSize,
}

impl SortOrder {
    /// The value the Workshop's `sort` parameter takes.
    #[must_use]
    pub const fn as_parameter(self) -> &'static str {
        match self {
            Self::Popularity => "popularity",
            Self::Newest => "newest",
            Self::Subscribers => "subscribers",
            Self::VersionSize => "version_size",
        }
    }
}

/// One page of Workshop search results.
#[derive(Clone, Debug, PartialEq)]
pub struct SearchPage {
    /// Free-text terms the Workshop reported matching on.
    pub text: Option<String>,
    /// Tags the query asked for.
    ///
    /// Echoed from the request: the listing payload reports the text and page
    /// it answered but not the tags or ordering it applied.
    pub tags: Vec<String>,
    /// Ordering the query asked for.
    pub sort: SortOrder,
    /// One-based page the Workshop reported answering.
    pub page: NonZeroU32,
    /// Total matches across every page, not just this one.
    pub total_count: u64,
    /// Matches on this page, in the requested order.
    pub results: Vec<SearchHit>,
}

/// One add-on in a page of search results.
///
/// Deliberately smaller than [`crate::AddonMetadata`]: enough to recognize an
/// add-on and decide whether to look it up, and no description, changelog,
/// dependency list, or revision history. A page of sixteen full metadata
/// records would cost more context than the choice it informs is worth.
#[derive(Clone, Debug, PartialEq)]
pub struct SearchHit {
    /// Published add-on identity.
    pub id: ModId,
    /// Published display name.
    pub name: String,
    /// Short Workshop summary.
    pub summary: String,
    /// Primary publisher identity.
    pub author: WorkshopAuthor,
    /// Published tag names.
    pub tags: Vec<String>,
    /// Current published revision.
    pub current_version: AddonVersion,
    /// Current revision's exact download size.
    pub current_version_size: ByteSize,
    /// Mean rating, from zero to one.
    pub average_rating: f64,
    /// Number of ratings behind the mean.
    pub rating_count: u64,
    /// Reported subscriber count.
    pub subscriber_count: u64,
    /// Server timestamp at which the add-on was created.
    pub created_at: String,
    /// Server timestamp of the latest add-on update.
    pub updated_at: String,
}

impl SearchHit {
    fn from_contract(
        subject: &LookupSubject,
        contract: SearchRowContract,
    ) -> Result<Self, MetadataErr> {
        if contract.kind != "addon" {
            return Err(MetadataErr::Contract {
                subject: subject.clone(),
                message: format!(
                    "listing row {} has type {:?}, expected \"addon\"",
                    contract.id, contract.kind
                ),
            });
        }
        Ok(Self {
            id: contract.id,
            name: contract.name,
            summary: contract.summary,
            author: WorkshopAuthor {
                id: contract.author.id,
                username: contract.author.username,
            },
            tags: contract.tags.into_iter().map(|tag| tag.name).collect(),
            current_version: contract.current_version_number,
            current_version_size: ByteSize::b(contract.current_version_size),
            average_rating: contract.average_rating,
            rating_count: contract.rating_count,
            subscriber_count: contract.subscriber_count,
            created_at: contract.created_at,
            updated_at: contract.updated_at,
        })
    }
}

/// Validates and decodes one Workshop listing request.
pub struct SearchRequest;

impl SearchRequest {
    pub fn validate(query: &SearchQuery) -> Result<(), MetadataErr> {
        let reject = |message: String| MetadataErr::Query { message };
        if let Some(text) = &query.text {
            if text.trim().is_empty() {
                return Err(reject("search text is empty".to_owned()));
            }
            if text.len() > MAX_SEARCH_TEXT_BYTES {
                return Err(reject(format!(
                    "search text is {} bytes; maximum is {MAX_SEARCH_TEXT_BYTES}",
                    text.len()
                )));
            }
            if let Some(found) = text.chars().find(|character| character.is_control()) {
                return Err(reject(format!(
                    "search text contains control character {found:?}"
                )));
            }
        }
        if query.tags.len() > MAX_TAGS {
            return Err(reject(format!(
                "query carries {} tags; maximum is {MAX_TAGS}",
                query.tags.len()
            )));
        }
        for tag in &query.tags {
            if tag.trim().is_empty() {
                return Err(reject("a tag is empty".to_owned()));
            }
            if tag.len() > MAX_TAG_BYTES {
                return Err(reject(format!(
                    "tag {tag:?} is {} bytes; maximum is {MAX_TAG_BYTES}",
                    tag.len()
                )));
            }
            if let Some(found) = tag.chars().find(|character| character.is_control()) {
                return Err(reject(format!(
                    "tag {tag:?} contains control character {found:?}"
                )));
            }
        }
        Ok(())
    }

    /// Decode one listing page into search results.
    ///
    /// The pure half of [`crate::WorkshopClient::search`], split from the transport so the
    /// page-fixture tests drive the same decoding and page-echo checks the
    /// live path runs rather than a copy of them.
    pub fn parse_listing(query: &SearchQuery, html: &str) -> Result<SearchPage, MetadataErr> {
        let subject = LookupSubject::Listing;
        let payload = EmbeddedPayload::read(&subject, html)?;
        let contract: NextData<SearchPageProps, serde::de::IgnoredAny> =
            serde_json::from_str(payload).map_err(|source| MetadataErr::Decode {
                subject: subject.clone(),
                source,
            })?;
        let props = contract.props.page_props;
        let page = NonZeroU32::new(props.page).ok_or_else(|| MetadataErr::Contract {
            subject: subject.clone(),
            message: "listing reported page zero".to_owned(),
        })?;
        if page != query.page {
            return Err(MetadataErr::Contract {
                subject: subject.clone(),
                message: format!("page {} was answered with page {page}", query.page),
            });
        }
        let mut results = Vec::with_capacity(props.assets.rows.len());
        for row in props.assets.rows {
            results.push(SearchHit::from_contract(&subject, row)?);
        }
        Ok(SearchPage {
            // The listing reports absent text as an empty string; an empty
            // string is "no text filter", not "matched nothing".
            text: Some(props.search).filter(|text| !text.is_empty()),
            tags: query.tags.clone(),
            sort: query.sort,
            page,
            total_count: props.assets.count,
            results,
        })
    }

    /// Build the listing URL.
    ///
    /// The listing lives at the collection path without a trailing slash;
    /// tags repeat the parameter rather than joining with commas, which the
    /// service reads as one tag containing commas and matches nothing.
    pub fn listing_url(base_url: &reqwest::Url, query: &SearchQuery) -> reqwest::Url {
        let mut url = base_url.clone();
        let path = url.path().trim_end_matches('/').to_owned();
        url.set_path(&path);
        {
            let mut pairs = url.query_pairs_mut();
            if let Some(text) = &query.text {
                pairs.append_pair("search", text);
            }
            for tag in &query.tags {
                pairs.append_pair("tags", tag);
            }
            pairs.append_pair("sort", query.sort.as_parameter());
            pairs.append_pair("page", &query.page.to_string());
        }
        url
    }
}

#[derive(serde::Deserialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
struct SearchPageProps {
    search: String,
    page: u32,
    assets: SearchAssetsContract,
}

#[derive(serde::Deserialize)]
#[serde(deny_unknown_fields)]
struct SearchAssetsContract {
    count: u64,
    rows: Vec<SearchRowContract>,
}

/// A listing row, which is a strict subset of the detail page's asset: no
/// description, license, screenshots, scenarios, revision history, or
/// dependencies. Modeled separately rather than as an optional-field version
/// of the detail contract, so a field disappearing from either route stays a
/// loud decode failure on that route.
#[derive(serde::Deserialize)]
#[serde(rename_all = "camelCase", deny_unknown_fields)]
#[expect(
    dead_code,
    reason = "unused fields are strict schema sentinels for the captured Workshop contract"
)]
struct SearchRowContract {
    id: ModId,
    name: String,
    #[serde(rename = "type")]
    kind: String,
    summary: String,
    unlisted: bool,
    private: bool,
    blocked: bool,
    average_rating: f64,
    rating_count: u64,
    subscriber_count: u64,
    current_version_number: AddonVersion,
    current_version_size: u64,
    previews: Vec<serde_json::Value>,
    meta: Option<serde_json::Value>,
    created_at: String,
    updated_at: String,
    current_version_id: u64,
    dependency_tree: serde_json::Value,
    tags: Vec<TagContract>,
    author: AuthorContract,
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    clippy::indexing_slicing,
    reason = "listing-fixture assertions stop immediately with Workshop-contract context"
)]
mod tests {
    use super::*;

    const SEARCH_PAGE: &str = include_str!("../../../tests/pages/search_page1.html");

    /// Drive the production listing decoder against a fixture page.
    fn parse(html: &str, query: &SearchQuery) -> Result<SearchPage, MetadataErr> {
        SearchRequest::parse_listing(query, html)
    }

    fn listing_url(query: &SearchQuery) -> reqwest::Url {
        let base = reqwest::Url::parse(WORKSHOP_URL).expect("canonical Workshop URL parses");
        SearchRequest::listing_url(&base, query)
    }

    #[test]
    fn a_listing_page_decodes_into_hits() {
        let query = SearchQuery::new().with_text("helicopter");

        let page = parse(SEARCH_PAGE, &query).expect("fixture listing decodes");

        assert_eq!(page.text.as_deref(), Some("helicopter"));
        assert_eq!(page.page, NonZeroU32::MIN);
        assert_eq!(page.total_count, 608);
        assert_eq!(page.results.len(), 4);
        let first = &page.results[0];
        assert_eq!(first.id, ModId::new(0xAAAA_AAAA_AAAA_AAA3));
        assert_eq!(first.name, "Example Add-on 4");
        assert_eq!(first.author.username, "Example Author 2");
        assert_eq!(first.current_version_size, ByteSize::b(3_014_916));
        assert_ne!(first.summary, "");
        assert!(first.tags.contains(&"EFFECTS".to_owned()));
    }

    #[test]
    fn tags_repeat_the_parameter_rather_than_joining() {
        let url = listing_url(
            &SearchQuery::new()
                .with_text("hawk")
                .with_tags(["GPS", "VEHICLES"])
                .with_sort(SortOrder::Newest)
                .with_page(NonZeroU32::new(3).expect("three is non-zero")),
        );

        assert_eq!(
            url.as_str(),
            "https://reforger.armaplatform.com/workshop?search=hawk&tags=GPS&tags=VEHICLES&sort=newest&page=3"
        );
    }

    /// The collection path carries a trailing slash for joining add-on IDs
    /// onto; the listing route does not accept one.
    #[test]
    fn the_listing_path_drops_the_collection_trailing_slash() {
        let url = listing_url(&SearchQuery::new());

        assert_eq!(url.path(), "/workshop");
        assert_eq!(
            url.as_str(),
            "https://reforger.armaplatform.com/workshop?sort=popularity&page=1"
        );
    }

    #[test]
    fn every_sort_order_has_a_parameter() {
        assert_eq!(SortOrder::Popularity.as_parameter(), "popularity");
        assert_eq!(SortOrder::Newest.as_parameter(), "newest");
        assert_eq!(SortOrder::Subscribers.as_parameter(), "subscribers");
        assert_eq!(SortOrder::VersionSize.as_parameter(), "version_size");
        assert_eq!(SortOrder::default(), SortOrder::Popularity);
    }

    #[test]
    fn blank_and_oversized_query_text_is_refused() {
        for text in [String::new(), "   ".to_owned(), "x".repeat(257)] {
            let query = SearchQuery::new().with_text(text.clone());
            let error = SearchRequest::validate(&query)
                .expect_err("blank or oversized text is not a query");
            assert!(matches!(error, MetadataErr::Query { .. }));
        }
    }

    #[test]
    fn blank_and_oversized_tags_are_refused() {
        let query = SearchQuery::new().with_tags([" "]);
        let error = SearchRequest::validate(&query).expect_err("a blank tag is not a filter");
        assert!(matches!(error, MetadataErr::Query { .. }));

        let query = SearchQuery::new().with_tags(std::iter::repeat_n("VEHICLES", MAX_TAGS + 1));
        let error = SearchRequest::validate(&query).expect_err("too many tags is not a filter");
        assert!(matches!(error, MetadataErr::Query { .. }));
    }

    #[test]
    fn control_characters_are_refused() {
        let query = SearchQuery::new().with_text("heli\ncopter");
        let error = SearchRequest::validate(&query)
            .expect_err("control characters do not belong in a URL parameter");
        assert!(matches!(error, MetadataErr::Query { .. }));
    }

    /// A listing answering as a different page than the query asked for is a
    /// contract failure: trusting it would report the wrong slice of results.
    #[test]
    fn a_listing_answering_the_wrong_page_is_refused() {
        let query = SearchQuery::new().with_page(NonZeroU32::new(3).expect("three is non-zero"));

        let error = parse(SEARCH_PAGE, &query).expect_err("the fixture listing is page one");

        assert!(
            matches!(&error, MetadataErr::Contract { message, .. } if message.contains("page 3 was answered with page 1")),
            "expected a page-echo contract mismatch, got {error}"
        );
    }

    /// Contract drift in a listing row must fail the page, not degrade it.
    #[test]
    fn an_unmodeled_listing_field_fails_the_decode() {
        let payload = r#"{"props":{"pageProps":{"search":"","page":1,
            "assets":{"count":0,"rows":[]},"surprise":true}},"query":{}}"#;

        let decoded: Result<NextData<SearchPageProps, serde::de::IgnoredAny>, _> =
            serde_json::from_str(payload);

        assert!(
            decoded.is_err(),
            "an unmodeled listing field must not decode"
        );
    }
}
