//! duct-ops-enfusion - Searchable game sources
//! ==========================================
//!
//! Reports the two Git working trees after corpus preparation and Git finalization.

use std::num::NonZeroU64;

use enfusion_logistics::{Installation, game_data::SourceCorpusOutcome, launch::EnginePath};
use jiff::Timestamp;
use serde::Serialize;

use crate::{Refusal, report::timestamp};

#[derive(Debug, Serialize)]
pub struct PreparedCorpus {
    pub state: CorpusState,
    pub source_roots: SourceRoots,
    pub corpus_identity: String,
    pub file_count: NonZeroU64,
    pub total_bytes: u64,
    pub checked_at: String,
}

#[derive(Debug, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum CorpusState {
    Built,
    Reused,
}

#[derive(Debug, Serialize)]
pub struct SourceRoots {
    pub bohemia_repository: String,
    pub extracted_pak_repository: String,
}

impl PreparedCorpus {
    pub fn prepare() -> Result<Self, Refusal> {
        let input = Installation::resolve()?.game()?.game_data()?;
        let checked_at = Timestamp::now();
        let directory = crate::state::directory()
            .map_err(Refusal::CorpusDirectory)?
            .join("source-corpus");
        let (state, corpus) = match input.prepare_source_corpus(directory)? {
            SourceCorpusOutcome::Built(corpus) => (CorpusState::Built, corpus),
            SourceCorpusOutcome::Reused(corpus) => (CorpusState::Reused, corpus),
        };
        Ok(Self {
            state,
            source_roots: SourceRoots {
                bohemia_repository: EnginePath::plain(corpus.bohemia_repository_root()),
                extracted_pak_repository: EnginePath::plain(corpus.extracted_pak_repository_root()),
            },
            corpus_identity: corpus.identity().to_owned(),
            file_count: corpus.file_count(),
            total_bytes: corpus.total_bytes(),
            checked_at: timestamp(checked_at),
        })
    }
}
