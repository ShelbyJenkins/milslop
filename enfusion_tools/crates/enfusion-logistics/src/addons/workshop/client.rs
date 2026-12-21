//! enfusion-logistics - Workshop client
//! =========================================
//!
//! [`WorkshopClient`] owns the shared transport and bounded metadata cache
//! used by catalog lookups and searches.

use std::{
    collections::HashMap,
    io::Read,
    num::NonZeroUsize,
    sync::{Arc, Mutex, PoisonError},
    time::{Duration, Instant},
};

use crate::{AddonVersion, ModId};

use super::{
    MAX_WORKSHOP_PAGE_BYTES,
    metadata::{LookupSubject, MetadataErr, MetadataLookup, MetadataParser, RevisionPage},
    search::{SearchPage, SearchQuery, SearchRequest},
};

/// Canonical public Workshop collection URL.
pub const WORKSHOP_URL: &str = "https://reforger.armaplatform.com/workshop/";

/// Default lifetime of a cached metadata lookup before it is treated as
/// stale and refetched.
///
/// A day tolerates a caller re-reading the same add-on many times in one
/// session without hammering the Workshop, while staying short enough that
/// acquisition pinning "current version" from a cached read downloads a
/// revision that really was current within the last day, not an arbitrarily
/// old one.
pub const DEFAULT_METADATA_CACHE_TTL: Duration = Duration::from_secs(24 * 60 * 60);

/// Default number of lookups retained before the oldest is evicted.
///
/// Retained metadata measures single-digit kilobytes per add-on, so a
/// full-catalog-sized cache would still be modest; the bound exists so a
/// long-lived process cannot grow without limit, not because the entries are
/// expensive.
pub const DEFAULT_METADATA_CACHE_CAPACITY: usize = 2_000;

/// Whether a lookup may be answered from the shared cache.
///
/// Named rather than a `bool` because a lookup already carries an optional
/// revision beside it: `lookup(id, None, false)` says nothing about which
/// `false` is meant, while `lookup(id, None, Freshness::Cached)` does.
#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
pub enum Freshness {
    /// Answer from the cache whenever a fresh entry exists.
    #[default]
    Cached,
    /// Request a fresh Workshop page and repopulate the local cache.
    Refresh,
}

/// Defensive maximum number of revision-history pages one pinned lookup walks.
const MAX_CHANGELOG_PAGES: u32 = 64;

/// Synchronous client for public Arma Reforger Workshop metadata.
///
/// Every client carries an in-memory cache of remote lookups, keyed by
/// identity and requested revision and shared across every [`Clone`] of the
/// client — cloning is cheap (the same pattern `reqwest::blocking::Client`
/// already uses) and every clone should see the same cached answers rather
/// than starting cold. The TTL and capacity are per-handle settings over
/// that shared storage: configure them before cloning, or clones will judge
/// the same entries by different rules.
///
/// The underlying HTTP client pools connections, so a batch of lookups pays
/// the TLS handshake at most once and each subsequent request costs a single
/// round trip. Lookups are therefore issued sequentially: concurrency would
/// buy nothing measurable and would make a blocking library spawn threads its
/// callers did not ask for.
#[derive(Clone, Debug)]
pub struct WorkshopClient {
    http: reqwest::blocking::Client,
    base_url: reqwest::Url,
    cache: Arc<Mutex<HashMap<CacheKey, CacheEntry>>>,
    cache_ttl: Duration,
    cache_capacity: NonZeroUsize,
}

#[derive(Clone, Debug, Eq, Hash, PartialEq)]
struct CacheKey {
    id: ModId,
    version: Option<AddonVersion>,
}

#[derive(Clone, Debug)]
struct CacheEntry {
    lookup: MetadataLookup,
    fetched_at: Instant,
}

impl WorkshopClient {
    /// Construct a client for the canonical public Workshop.
    pub fn new() -> Result<Self, MetadataErr> {
        Self::with_base_url(WORKSHOP_URL)
    }

    /// Construct a client for a caller-selected compatible Workshop mirror.
    pub fn with_base_url(base_url: &str) -> Result<Self, MetadataErr> {
        let mut base_url =
            reqwest::Url::parse(base_url).map_err(|source| MetadataErr::BaseUrl {
                value: base_url.to_owned(),
                message: source.to_string(),
            })?;
        if !matches!(base_url.scheme(), "http" | "https")
            || base_url.cannot_be_a_base()
            || base_url.query().is_some()
            || base_url.fragment().is_some()
        {
            return Err(MetadataErr::BaseUrl {
                value: base_url.to_string(),
                message: "expected an HTTP(S) base URL without query or fragment".to_owned(),
            });
        }
        if !base_url.path().ends_with('/') {
            let path = format!("{}/", base_url.path());
            base_url.set_path(&path);
        }
        let http = reqwest::blocking::Client::builder()
            .connect_timeout(Duration::from_secs(10))
            .timeout(Duration::from_secs(30))
            .redirect(reqwest::redirect::Policy::limited(3))
            .user_agent(concat!(
                "reforger/",
                env!("CARGO_PKG_VERSION"),
                " (+https://github.com/ShelbyJenkins/duct-tale)"
            ))
            .build()
            .map_err(MetadataErr::Client)?;
        Ok(Self {
            http,
            base_url,
            cache: Arc::new(Mutex::new(HashMap::new())),
            cache_ttl: DEFAULT_METADATA_CACHE_TTL,
            #[expect(
                clippy::expect_used,
                reason = "the public default cache-capacity constant is statically non-zero"
            )]
            cache_capacity: NonZeroUsize::new(DEFAULT_METADATA_CACHE_CAPACITY)
                .expect("default cache capacity is non-zero"),
        })
    }

    /// Override the default cache lifetime.
    ///
    /// Caching itself cannot be turned off — every client shares one cache
    /// across its clones by construction — but a caller that wants shorter
    /// staleness tolerance, or a test that wants a near-zero TTL, can ask
    /// for a different lifetime than [`DEFAULT_METADATA_CACHE_TTL`]. Passing
    /// [`Freshness::Refresh`] to [`Self::lookup`] bypasses the cache
    /// entirely for one call without changing this setting.
    #[must_use]
    pub const fn with_cache_ttl(mut self, ttl: Duration) -> Self {
        self.cache_ttl = ttl;
        self
    }

    /// Override how many lookups the cache retains.
    #[must_use]
    pub const fn with_cache_capacity(mut self, capacity: NonZeroUsize) -> Self {
        self.cache_capacity = capacity;
        self
    }

    /// Fetch published metadata for one add-on.
    ///
    /// `version` selects a published revision; `None` asks for whichever
    /// revision is current. A pinned lookup reports that revision's own
    /// changelog, size, game version, scenarios, and dependency
    /// identities, and still reports the add-on's current revision alongside
    /// them.
    ///
    /// [`Freshness::Cached`] is served from the shared cache when a fresh
    /// entry exists; [`Freshness::Refresh`] bypasses and repopulates the cache
    /// unconditionally. Both "no such add-on" and "no such revision" are
    /// cached answers; transport and contract failures are never cached.
    pub fn lookup(
        &self,
        id: ModId,
        version: Option<&AddonVersion>,
        freshness: Freshness,
    ) -> Result<MetadataLookup, MetadataErr> {
        let key = CacheKey {
            id,
            version: version.cloned(),
        };
        if freshness == Freshness::Cached {
            if let Some(lookup) = self.cached(&key) {
                return Ok(lookup);
            }
        }
        let lookup = match version {
            Some(version) => self.fetch_revision(id, version, freshness)?,
            None => self.fetch_current(id, freshness)?,
        };
        self.store(key, lookup.clone());
        Ok(lookup)
    }

    /// Look up every requested add-on's current revision in order.
    ///
    /// One failed lookup does not sink the batch: each identity carries its
    /// own result. Cached identities cost nothing, and the rest reuse a
    /// single pooled connection.
    #[must_use]
    pub fn lookup_many(
        &self,
        ids: &[ModId],
        freshness: Freshness,
    ) -> Vec<(ModId, Result<MetadataLookup, MetadataErr>)> {
        ids.iter()
            .map(|&id| (id, self.lookup(id, None, freshness)))
            .collect()
    }
    /// A cached lookup, if one exists and has not exceeded the cache's TTL.
    fn cached(&self, key: &CacheKey) -> Option<MetadataLookup> {
        let cache = self.cache.lock().unwrap_or_else(PoisonError::into_inner);
        let entry = cache.get(key)?;
        if entry.fetched_at.elapsed() > self.cache_ttl {
            return None;
        }
        let lookup = entry.lookup.clone();
        drop(cache);
        Some(lookup)
    }

    fn store(&self, key: CacheKey, lookup: MetadataLookup) {
        let fetched_at = Instant::now();
        let mut cache = self.cache.lock().unwrap_or_else(PoisonError::into_inner);
        if !cache.contains_key(&key) {
            while cache.len() >= self.cache_capacity.get() {
                let Some(oldest) = cache
                    .iter()
                    .min_by_key(|(_, entry)| entry.fetched_at)
                    .map(|(key, _)| key.clone())
                else {
                    break;
                };
                cache.remove(&oldest);
            }
        }
        cache.insert(key, CacheEntry { lookup, fetched_at });
    }

    /// Read the add-on detail page and describe its current revision.
    fn fetch_current(
        &self,
        id: ModId,
        freshness: Freshness,
    ) -> Result<MetadataLookup, MetadataErr> {
        let subject = LookupSubject::Addon(id);
        let url = self.metadata_url(&id.to_string(), freshness)?;
        let Some(body) = self.fetch_page(url, &subject)? else {
            return Ok(MetadataLookup::NotFound { id });
        };
        let metadata = MetadataParser::item_page(&body, id)?;
        Ok(MetadataLookup::Found {
            metadata: Box::new(metadata),
        })
    }
    /// Walk the revision history until the requested revision is found.
    fn fetch_revision(
        &self,
        id: ModId,
        version: &AddonVersion,
        freshness: Freshness,
    ) -> Result<MetadataLookup, MetadataErr> {
        let subject = LookupSubject::Revision {
            id,
            version: version.clone(),
        };
        let mut page = 1_u32;
        loop {
            let url = self.metadata_url(&format!("{id}/changelog?page={page}"), freshness)?;
            let Some(body) = self.fetch_page(url, &subject)? else {
                return Ok(MetadataLookup::NotFound { id });
            };
            match MetadataParser::changelog_page(&body, id, version, page)? {
                RevisionPage::Found(metadata) => {
                    return Ok(MetadataLookup::Found { metadata });
                }
                RevisionPage::Absent {
                    exhausted: true,
                    recent_versions,
                } => {
                    return Ok(MetadataLookup::VersionNotFound {
                        id,
                        version: version.clone(),
                        recent_versions,
                    });
                }
                RevisionPage::Absent {
                    exhausted: false, ..
                } => {}
            }
            if page >= MAX_CHANGELOG_PAGES {
                return Err(MetadataErr::Contract {
                    subject,
                    message: format!(
                        "revision history exceeds the {MAX_CHANGELOG_PAGES}-page walk limit"
                    ),
                });
            }
            page = page.checked_add(1).ok_or_else(|| MetadataErr::Contract {
                subject: subject.clone(),
                message: "revision-history page counter overflowed".to_owned(),
            })?;
        }
    }
    fn metadata_url(&self, path: &str, freshness: Freshness) -> Result<reqwest::Url, MetadataErr> {
        let mut url = self
            .base_url
            .join(path)
            .map_err(|source| MetadataErr::BaseUrl {
                value: self.base_url.to_string(),
                message: source.to_string(),
            })?;
        // The Workshop CDN serves hour-old pages even with Cache-Control: no-cache.
        if freshness == Freshness::Refresh {
            url.query_pairs_mut()
                .append_pair("_refresh", &uuid::Uuid::new_v4().simple().to_string());
        }
        Ok(url)
    }

    /// Fetch one server-rendered page, or `None` when the Workshop answers 404.
    fn fetch_page(
        &self,
        url: reqwest::Url,
        subject: &LookupSubject,
    ) -> Result<Option<String>, MetadataErr> {
        let response = self
            .http
            .get(url)
            .send()
            .map_err(|source| MetadataErr::Request {
                subject: subject.clone(),
                source,
            })?;
        let status = response.status();
        if status == reqwest::StatusCode::NOT_FOUND {
            return Ok(None);
        }
        if !status.is_success() {
            return Err(MetadataErr::HttpStatus {
                subject: subject.clone(),
                status: status.as_u16(),
            });
        }
        if let Some(found) = response.content_length() {
            if found > MAX_WORKSHOP_PAGE_BYTES {
                return Err(MetadataErr::PageTooLarge {
                    subject: subject.clone(),
                    found,
                });
            }
        }

        let mut body = Vec::new();
        response
            .take(MAX_WORKSHOP_PAGE_BYTES + 1)
            .read_to_end(&mut body)
            .map_err(|source| MetadataErr::Read {
                subject: subject.clone(),
                source,
            })?;
        let found = u64::try_from(body.len()).unwrap_or(u64::MAX);
        if found > MAX_WORKSHOP_PAGE_BYTES {
            return Err(MetadataErr::PageTooLarge {
                subject: subject.clone(),
                found,
            });
        }
        String::from_utf8(body)
            .map(Some)
            .map_err(|source| MetadataErr::PageShape {
                subject: subject.clone(),
                message: format!("Workshop page is not UTF-8: {source}"),
            })
    }

    /// Read one page of the public Workshop listing.
    ///
    /// Never cached, and never served from the metadata cache: this is a view
    /// of a catalog other people are publishing into.
    pub fn search(&self, query: &SearchQuery) -> Result<SearchPage, MetadataErr> {
        SearchRequest::validate(query)?;
        let url = SearchRequest::listing_url(&self.base_url, query);
        let Some(body) = self.fetch_page(url, &LookupSubject::Listing)? else {
            return Err(MetadataErr::HttpStatus {
                subject: LookupSubject::Listing,
                status: 404,
            });
        };
        SearchRequest::parse_listing(query, &body)
    }
}

/// Test-only access to cache priming without widening [`WorkshopClient`].
#[cfg(test)]
pub struct WorkshopFixture;

#[cfg(test)]
impl WorkshopFixture {
    pub fn prime(
        client: &WorkshopClient,
        id: ModId,
        version: Option<AddonVersion>,
        lookup: MetadataLookup,
    ) {
        client.store(CacheKey { id, version }, lookup);
    }
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    clippy::panic,
    reason = "cache fixture assertions stop immediately with invariant context"
)]
mod tests {
    use super::*;
    use crate::testkit::unit::version;
    use std::{
        io::{BufRead as _, BufReader, Write as _},
        net::{TcpListener, TcpStream},
    };

    const RHS: ModId = ModId::new(0x595F_2BF2_F448_36FB);

    #[test]
    fn a_fresh_entry_is_served_from_cache() {
        let client = WorkshopClient::new().expect("client builds without network access");
        let key = CacheKey {
            id: RHS,
            version: None,
        };
        client.store(key.clone(), MetadataLookup::NotFound { id: RHS });

        assert_eq!(
            client.cached(&key),
            Some(MetadataLookup::NotFound { id: RHS })
        );
    }

    /// A pinned lookup and an unpinned one describe different revisions, so
    /// they must never answer from each other's cache entry.
    #[test]
    fn pinned_and_unpinned_lookups_do_not_share_a_cache_entry() {
        let client = WorkshopClient::new().expect("client builds without network access");
        let unpinned = CacheKey {
            id: RHS,
            version: None,
        };
        client.store(unpinned, MetadataLookup::NotFound { id: RHS });

        let pinned = CacheKey {
            id: RHS,
            version: Some(version("0.15.5104")),
        };
        assert_eq!(client.cached(&pinned), None);
    }

    /// The two `Freshness` answers must actually differ at a live entry.
    /// Pointed at a deterministic loopback server, a cache hit still answers
    /// from memory while a bypass reaches the server and surfaces its status.
    #[test]
    fn refresh_bypasses_a_fresh_entry_and_cached_does_not() {
        let listener = TcpListener::bind(("127.0.0.1", 0)).expect("bind loopback fixture server");
        let address = listener.local_addr().expect("read loopback address");
        let server = std::thread::spawn(move || {
            let (mut stream, _) = listener.accept().expect("accept Workshop request");
            {
                let mut reader = BufReader::new(&mut stream);
                let mut line = String::new();
                loop {
                    line.clear();
                    let read = reader.read_line(&mut line).expect("read fixture request");
                    if read == 0 || line == "\r\n" {
                        break;
                    }
                }
            }
            stream
                .write_all(
                    b"HTTP/1.1 503 Service Unavailable\r\nContent-Length: 0\r\nConnection: close\r\n\r\n",
                )
                .expect("write fixture response");
        });
        let client = WorkshopClient::with_base_url(&format!("http://{address}/workshop/"))
            .expect("a loopback base builds");
        let key = CacheKey {
            id: RHS,
            version: None,
        };
        client.store(key, MetadataLookup::NotFound { id: RHS });

        assert_eq!(
            client
                .lookup(RHS, None, Freshness::Cached)
                .expect("a fresh entry answers without the network"),
            MetadataLookup::NotFound { id: RHS }
        );
        let refreshed = client.lookup(RHS, None, Freshness::Refresh);
        if !matches!(refreshed, Err(MetadataErr::HttpStatus { status: 503, .. })) {
            // Unblock the fixture thread before failing if a regression skipped
            // the refresh entirely.
            if let Ok(mut stream) = TcpStream::connect(address) {
                let _ = stream.write_all(b"GET / HTTP/1.1\r\nHost: fixture\r\n\r\n");
            }
            let _ = server.join();
            panic!("a refresh must reach the fixture server, got {refreshed:?}");
        }
        server.join().expect("fixture server must not panic");
    }

    #[test]
    fn an_expired_entry_is_not_served() {
        let client = WorkshopClient::new()
            .expect("client builds without network access")
            .with_cache_ttl(Duration::from_millis(1));
        let key = CacheKey {
            id: RHS,
            version: None,
        };
        let fetched_at = Instant::now()
            .checked_sub(Duration::from_millis(2))
            .expect("the monotonic clock can represent a two-millisecond-old fixture");
        client
            .cache
            .lock()
            .unwrap_or_else(PoisonError::into_inner)
            .insert(
                key.clone(),
                CacheEntry {
                    lookup: MetadataLookup::NotFound { id: RHS },
                    fetched_at,
                },
            );

        assert_eq!(client.cached(&key), None);
    }

    #[test]
    fn the_oldest_entry_is_evicted_at_capacity() {
        let client = WorkshopClient::new()
            .expect("client builds without network access")
            .with_cache_capacity(NonZeroUsize::new(2).expect("two is non-zero"));
        let first = CacheKey {
            id: ModId::new(1),
            version: None,
        };
        let second = CacheKey {
            id: ModId::new(2),
            version: None,
        };
        let third = CacheKey {
            id: ModId::new(3),
            version: None,
        };
        let now = Instant::now();
        let first_fetched = now
            .checked_sub(Duration::from_millis(2))
            .expect("the monotonic clock can represent the fixture");
        let second_fetched = now
            .checked_sub(Duration::from_millis(1))
            .expect("the monotonic clock can represent the fixture");
        {
            let mut cache = client.cache.lock().unwrap_or_else(PoisonError::into_inner);
            cache.insert(
                first.clone(),
                CacheEntry {
                    lookup: MetadataLookup::NotFound { id: first.id },
                    fetched_at: first_fetched,
                },
            );
            cache.insert(
                second.clone(),
                CacheEntry {
                    lookup: MetadataLookup::NotFound { id: second.id },
                    fetched_at: second_fetched,
                },
            );
        }
        client.store(third.clone(), MetadataLookup::NotFound { id: third.id });

        assert_eq!(client.cached(&first), None);
        assert!(client.cached(&second).is_some());
        assert!(client.cached(&third).is_some());
    }

    /// Cloning a client shares the cache rather than starting cold, which is
    /// what lets a `Downloader` and its caller avoid refetching each other's
    /// lookups.
    #[test]
    fn clones_share_one_cache() {
        let client = WorkshopClient::new().expect("client builds without network access");
        let clone = client.clone();
        let key = CacheKey {
            id: RHS,
            version: None,
        };
        client.store(key.clone(), MetadataLookup::NotFound { id: RHS });

        assert!(clone.cached(&key).is_some());
    }
}
