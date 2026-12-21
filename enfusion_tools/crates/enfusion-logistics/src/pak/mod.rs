//! enfusion-logistics - Structural PAK operations
//! =============================================
//!
//! Provides structural Enfusion PAK discovery, reading, extraction, and
//! writing. Archive provenance and exact virtual paths are retained; callers
//! own game-specific selection, precedence, and interpretation policy.

mod catalog;
mod extract;
mod path;
mod write;

pub use catalog::{PakEntry, PakErr, PakFiles, PakPath, PakPaths};
pub use extract::{
    PAK_EXTRACTION_MANIFEST, PakExtractErr, PakExtractLayout, PakExtractManifest,
    PakExtractOptions, PakExtractProgress, PakExtractPublication, PakExtractedEntry, PakExtraction,
};
pub use path::{PakArchiveNamespace, PakPathErr, PakVirtualPath};
pub use write::{PakWriteEntry, PakWriteErr, PakWriteOutcome, PakWriter};
