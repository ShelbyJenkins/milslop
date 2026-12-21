//! enfusion-logistics - Reforger game data
//! =======================================
//!
//! Reforger-specific source selection and derived artifacts over the structural
//! mechanics in [`crate::pak`]: the central searchable source corpus backed by
//! Bohemia and generated Git repositories, and the packed-content index that
//! answers whether a Workbench address is shipped.

mod packed_index;
mod source_corpus;

pub use packed_index::{PackedIndex, PackedIndexErr};
pub use source_corpus::{
    GameDataInput, SourceCorpus, SourceCorpusErr, SourceCorpusOutcome, SourceCorpusPhase,
    SourceCorpusProgress,
};
