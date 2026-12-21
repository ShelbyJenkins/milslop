//! enfusion-logistics - Public Workshop catalog
//! =================================================
//!
//! The Workshop's server-rendered pages provide both remote metadata and
//! catalog search. [`WorkshopClient`] owns the shared transport and metadata
//! cache; lookup and search retain their distinct response models while
//! decoding the same strict embedded-page contract.

pub mod acquisition;
mod client;
mod metadata;
mod search;

pub use acquisition::{
    AcquisitionErr, AcquisitionReport, AcquisitionState, AddonRequest, Downloader, DurationRole,
    TargetRole,
};
pub use client::{
    DEFAULT_METADATA_CACHE_CAPACITY, DEFAULT_METADATA_CACHE_TTL, Freshness, WORKSHOP_URL,
    WorkshopClient,
};
pub use metadata::{
    AddonMetadata, LookupSubject, MetadataErr, MetadataLookup, WorkshopAuthor, WorkshopDependency,
    WorkshopScenario,
};
pub use search::{SearchHit, SearchPage, SearchQuery, SortOrder};

#[cfg(test)]
pub use client::WorkshopFixture;

/// Defensive maximum for one server-rendered Workshop page.
const MAX_WORKSHOP_PAGE_BYTES: u64 = 16 * 1024 * 1024;
