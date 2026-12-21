//! enfusion-logistics - Searchable source corpus
//! =============================================
//!
//! Maintains one central searchable source tree. Bohemia's tracked scripts
//! live in their upstream Git repository, while selected PAK resources absent
//! from that repository live in a second Git repository maintained here.
//! Temporary extraction keeps the last committed generated tree intact until
//! a complete replacement is ready.

use std::{
    collections::HashSet,
    error::Error,
    ffi::{OsStr, OsString},
    fmt::{self, Write as _},
    fs::{self, File, OpenOptions},
    io::{self, BufWriter, Write},
    num::NonZeroU64,
    path::{Path, PathBuf},
    process::{Command, Output},
    sync::atomic::{AtomicU64, Ordering},
};

use crate::{
    installation::{
        GameBinary,
        steam::{ContentSignalErr, SteamContentSignal},
    },
    pak::{
        PakErr, PakExtractErr, PakExtractLayout, PakExtractOptions, PakFiles, PakPaths,
        PakVirtualPath,
    },
};
use serde::{Deserialize, Serialize};
use thiserror::Error;

use super::packed_index::{PackedIndex, PackedIndexErr};

const FORMAT_REVISION: u32 = 2;
const FORMAT_FILE: &str = "FORMAT";
const LOCK_FILE: &str = ".lock";
const SOURCES_DIR: &str = "sources";
const REPOSITORY_DIR: &str = "repository";
const GENERATION_DIR: &str = "generation";
const MANIFEST_FILE: &str = "corpus-manifest.json";
const PENDING_MANIFEST_FILE: &str = "duct-tale-pending-corpus.json";
const STAGING_PREFIX: &str = ".generation-staging-";
const STAGING_SUFFIX: &str = ".tmp";
const REPOSITORY_REMOTE: &str =
    "https://github.com/BohemiaInteractive/Arma-Reforger-Script-Diff.git";
const REPOSITORY_PATHSPEC: &str = "scripts";
const GENERATED_BRANCH: &str = "main";
const GENERATED_AUTHOR_NAME: &str = "Duct Tale Source Corpus";
const GENERATED_AUTHOR_EMAIL: &str = "source-corpus@duct-tale.invalid";
const GIT_UPSTREAM_REF: &str = "@{upstream}";
const SIGNAL_VALUE_MAX_BYTES: usize = 4096;
const GAME_VERSION_MAX_BYTES: usize = 64;
const SOURCE_EXTENSIONS: &[&str] = &[
    ".acp",
    ".ae",
    ".aex",
    ".afm",
    ".agf",
    ".agr",
    ".asi",
    ".ast",
    ".asy",
    ".aw",
    ".bt",
    ".c",
    ".conf",
    ".ct",
    ".emat",
    ".et",
    ".gamemat",
    ".imageset",
    ".json",
    ".layout",
    ".pap",
    ".physmat",
    ".ptc",
    ".ragdoll",
    ".sig",
    ".siga",
    ".styles",
    ".txt",
    ".vhcsurf",
];

static UNIQUE_COUNTER: AtomicU64 = AtomicU64::new(0);

type ProgressSink<'a> = &'a mut dyn FnMut(SourceCorpusProgress<'_>);

/// Validated installed-game evidence used by Reforger game-data operations.
///
/// Construction rereads the Steam app manifest once and binds that exact
/// content identity to the game binary's validated base-game add-ons root.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct GameDataInput {
    addons_dir: PathBuf,
    signal: SteamContentSignal,
}

/// The current central source corpus.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct SourceCorpus {
    bohemia_repository_root: PathBuf,
    extracted_pak_repository_root: PathBuf,
    identity: String,
    file_count: NonZeroU64,
    total_bytes: u64,
}

/// Whether preparation reused the generated checkout or committed an update.
#[derive(Clone, Debug, Eq, PartialEq)]
pub enum SourceCorpusOutcome {
    /// The generated manifest already named the repository's game version.
    Reused(SourceCorpus),
    /// A complete generated replacement was extracted and committed.
    Built(SourceCorpus),
}

/// The named stage of source-corpus preparation.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum SourceCorpusPhase {
    /// Cloning, fetching, or fast-forwarding a corpus Git repository.
    Repository,
    /// Comparing the upstream game version with the generated manifest.
    Freshness,
    /// Enumerating the installed PAK snapshot.
    Discovery,
    /// Decompressing selected entries into temporary staging.
    Extraction,
    /// Re-reading inputs before the generated checkout is changed.
    Verification,
    /// Moving the completed staged tree into the generated checkout.
    Publication,
    /// Finalizing Git history after the working sources became searchable.
    GitFinalization,
}

/// One ordered observation of source-corpus preparation progress.
#[derive(Clone, Copy, Debug, Eq, PartialEq)]
pub enum SourceCorpusProgress<'a> {
    /// A Git operation that can block on local history or the network.
    Repository { operation: &'a str },
    /// The versions used for the freshness decision.
    Freshness {
        game_version: &'a str,
        generated_version: Option<&'a str>,
    },
    /// The installed archive snapshot is known.
    Discovered {
        archive_count: usize,
        archive_bytes: u64,
    },
    /// Entries decompressed into temporary staging so far.
    Extracting {
        destination: &'a str,
        files_done: usize,
        file_count: usize,
        extracted_bytes: u64,
        total_bytes: u64,
    },
    /// The archive or generated-repository state is being verified.
    Verifying,
    /// The complete staged tree is being moved into its permanent root.
    Publishing {
        game_version: &'a str,
        file_count: NonZeroU64,
        total_bytes: u64,
    },
    /// Both permanent provider roots are complete while generated Git history
    /// continues under the corpus lock.
    Searchable { corpus: &'a SourceCorpus },
}

/// An error validating, refreshing, building, or publishing a source corpus.
#[derive(Debug, Error)]
pub enum SourceCorpusErr {
    #[error(
        "invalid source-corpus configuration: {detail}{cause}",
        cause = SourceDisplay(.source.as_deref())
    )]
    Config {
        detail: String,
        #[source]
        source: Option<Box<dyn Error + Send + Sync>>,
    },
    #[error(
        "source-corpus Git operation failed: {detail}{cause}",
        cause = SourceDisplay(.source.as_deref())
    )]
    Git {
        detail: String,
        #[source]
        source: Option<Box<dyn Error + Send + Sync>>,
    },
    #[error(
        "could not identify source inputs: {detail}{cause}",
        cause = SourceDisplay(.source.as_deref())
    )]
    Inventory {
        detail: String,
        #[source]
        source: Option<Box<dyn Error + Send + Sync>>,
    },
    #[error(
        "source inputs changed during preparation: {detail}{cause}",
        cause = SourceDisplay(.source.as_deref())
    )]
    InputChanged {
        detail: String,
        #[source]
        source: Option<Box<dyn Error + Send + Sync>>,
    },
    #[error(
        "invalid source path: {detail}{cause}",
        cause = SourceDisplay(.source.as_deref())
    )]
    InvalidVirtualPath {
        detail: String,
        #[source]
        source: Option<Box<dyn Error + Send + Sync>>,
    },
    #[error(
        "source-corpus path collision: {detail}{cause}",
        cause = SourceDisplay(.source.as_deref())
    )]
    Collision {
        detail: String,
        #[source]
        source: Option<Box<dyn Error + Send + Sync>>,
    },
    #[error(
        "PAK entry length mismatch: {detail}{cause}",
        cause = SourceDisplay(.source.as_deref())
    )]
    LengthMismatch {
        detail: String,
        #[source]
        source: Option<Box<dyn Error + Send + Sync>>,
    },
    #[error(
        "source corpus would be empty: {detail}{cause}",
        cause = SourceDisplay(.source.as_deref())
    )]
    Empty {
        detail: String,
        #[source]
        source: Option<Box<dyn Error + Send + Sync>>,
    },
    #[error(
        "could not publish source corpus: {detail}{cause}",
        cause = SourceDisplay(.source.as_deref())
    )]
    Publish {
        detail: String,
        #[source]
        source: Option<Box<dyn Error + Send + Sync>>,
    },
    #[error(
        "source-corpus filesystem operation failed: {detail}{cause}",
        cause = SourceDisplay(.source.as_deref())
    )]
    Io {
        detail: String,
        #[source]
        source: Option<Box<dyn Error + Send + Sync>>,
    },
}

#[derive(Clone, Debug, Eq, PartialEq)]
struct SourceCorpusConfig {
    addons_dir: PathBuf,
    corpus_dir: PathBuf,
    signal: SteamContentSignal,
}

#[derive(Clone, Debug, Deserialize, Eq, PartialEq, Serialize)]
#[serde(deny_unknown_fields)]
struct CorpusManifest {
    game_version: String,
    repository_commit: String,
    steam_signal: String,
    file_count: u64,
    total_bytes: u64,
}

#[derive(Clone, Debug, Eq, PartialEq)]
struct ValidManifest {
    game_version: GameVersion,
    repository_commit: GitCommit,
    steam_signal: String,
    file_count: NonZeroU64,
    total_bytes: u64,
}

#[derive(Clone, Debug, Eq, PartialEq)]
struct GameVersion(String);

#[derive(Clone, Debug, Eq, PartialEq)]
struct GitCommit(String);

struct CorpusLayout {
    corpus: PathBuf,
    sources: PathBuf,
    repository: PathBuf,
    generation: PathBuf,
}

struct Repository {
    git: GitWorkingTree,
    game_version: GameVersion,
    commit: GitCommit,
}

struct GeneratedRepository {
    git: GitWorkingTree,
}

struct GitWorkingTree {
    root: PathBuf,
}

struct BuildContext<'a> {
    layout: &'a CorpusLayout,
    config: &'a SourceCorpusConfig,
    repository: &'a Repository,
    generated: &'a GeneratedRepository,
    repository_paths: &'a HashSet<String>,
    paths: PakPaths,
    staging_dir: PathBuf,
}

impl GameBinary {
    /// Captures the installed game data used by corpus and packed-index work.
    ///
    /// The Steam app manifest is reread so an installation being updated is
    /// rejected instead of being paired with stale content identity.
    pub fn game_data(&self) -> Result<GameDataInput, ContentSignalErr> {
        Ok(GameDataInput {
            addons_dir: self.addons_dir().to_path_buf(),
            signal: self.build()?,
        })
    }
}

impl GameDataInput {
    /// Refreshes or reuses the central searchable source corpus.
    pub fn prepare_source_corpus(
        &self,
        corpus_dir: impl Into<PathBuf>,
    ) -> Result<SourceCorpusOutcome, SourceCorpusErr> {
        self.prepare_source_corpus_observed(corpus_dir, |_| {})
    }

    /// Refreshes or reuses the corpus and reports progress synchronously.
    pub fn prepare_source_corpus_observed(
        &self,
        corpus_dir: impl Into<PathBuf>,
        observe: impl FnMut(SourceCorpusProgress<'_>),
    ) -> Result<SourceCorpusOutcome, SourceCorpusErr> {
        SourceCorpus::prepare_observed(SourceCorpusConfig::new(self, corpus_dir), observe)
    }

    /// Indexes every packed virtual path shipped below this game-data root.
    pub fn packed_index(&self) -> Result<PackedIndex, PackedIndexErr> {
        PackedIndex::build(&self.addons_dir)
    }
}

impl SourceCorpusConfig {
    fn new(input: &GameDataInput, corpus_dir: impl Into<PathBuf>) -> Self {
        Self {
            addons_dir: input.addons_dir.clone(),
            corpus_dir: corpus_dir.into(),
            signal: input.signal.clone(),
        }
    }
}

impl SourceCorpus {
    fn prepare_observed(
        config: SourceCorpusConfig,
        mut observe: impl FnMut(SourceCorpusProgress<'_>),
    ) -> Result<SourceCorpusOutcome, SourceCorpusErr> {
        let observe: ProgressSink<'_> = &mut observe;
        let (layout, config) = CorpusLayout::prepare(config)?;
        let _lock = acquire_corpus_lock(&layout.corpus)?;
        layout.initialize()?;
        layout.remove_stale_staging()?;

        let repository = Repository::prepare(&layout.repository, &mut *observe)?;
        let generated = GeneratedRepository::prepare(&layout.generation, &mut *observe)?;
        if let Some(pending) = generated.read_pending_manifest()? {
            if pending.game_version == repository.game_version {
                let corpus = Self::from_manifest(&layout, &pending);
                observe(SourceCorpusProgress::Searchable { corpus: &corpus });
            }
            generated.finalize_pending(&pending)?;
        }
        generated.git.require_clean("generated repository")?;
        let current = generated.read_manifest()?;
        observe(SourceCorpusProgress::Freshness {
            game_version: repository.game_version.as_str(),
            generated_version: current
                .as_ref()
                .map(|manifest| manifest.game_version.as_str()),
        });

        if let Some(manifest) = current
            && manifest.game_version == repository.game_version
        {
            generated.validate_reusable(&manifest)?;
            return Ok(SourceCorpusOutcome::Reused(manifest.into_corpus(&layout)));
        }

        let repository_paths = repository.tracked_paths()?;
        let paths = PakPaths::discover(&config.addons_dir).map_err(map_discovery_error)?;
        let archive_bytes = paths
            .iter()
            .try_fold(0_u64, |total, record| total.checked_add(record.len()));
        let archive_bytes = archive_bytes.ok_or_else(|| {
            SourceCorpusErr::inventory(format!(
                "archive byte total below {} overflowed u64",
                config.addons_dir.display()
            ))
        })?;
        observe(SourceCorpusProgress::Discovered {
            archive_count: paths.iter().count(),
            archive_bytes,
        });

        BuildContext::new(
            &layout,
            &config,
            &repository,
            &generated,
            &repository_paths,
            paths,
        )
        .run(observe)
    }

    /// Returns the permanent root of Bohemia's script repository.
    #[must_use]
    pub fn bohemia_repository_root(&self) -> &Path {
        &self.bohemia_repository_root
    }

    /// Returns the permanent root of the extracted-PAK repository.
    #[must_use]
    pub fn extracted_pak_repository_root(&self) -> &Path {
        &self.extracted_pak_repository_root
    }

    /// Returns the game version from the upstream repository commit message.
    #[must_use]
    pub fn identity(&self) -> &str {
        &self.identity
    }

    /// Returns the number of generated PAK files after repository exclusion.
    #[must_use]
    pub const fn file_count(&self) -> NonZeroU64 {
        self.file_count
    }

    /// Returns the checked byte sum of generated PAK files.
    #[must_use]
    pub const fn total_bytes(&self) -> u64 {
        self.total_bytes
    }

    fn from_manifest(layout: &CorpusLayout, manifest: &ValidManifest) -> Self {
        Self {
            bohemia_repository_root: plain_path(&layout.repository),
            extracted_pak_repository_root: plain_path(&layout.generation),
            identity: manifest.game_version.as_str().to_owned(),
            file_count: manifest.file_count,
            total_bytes: manifest.total_bytes,
        }
    }
}

impl SourceCorpusPhase {
    /// Returns the stable kebab-case phase name.
    #[must_use]
    pub const fn as_str(self) -> &'static str {
        match self {
            Self::Repository => "repository",
            Self::Freshness => "freshness",
            Self::Discovery => "discovery",
            Self::Extraction => "extraction",
            Self::Verification => "verification",
            Self::Publication => "publication",
            Self::GitFinalization => "git-finalization",
        }
    }
}

impl SourceCorpusProgress<'_> {
    /// Returns the preparation phase this report belongs to.
    #[must_use]
    pub const fn phase(&self) -> SourceCorpusPhase {
        match self {
            Self::Repository { .. } => SourceCorpusPhase::Repository,
            Self::Freshness { .. } => SourceCorpusPhase::Freshness,
            Self::Discovered { .. } => SourceCorpusPhase::Discovery,
            Self::Extracting { .. } => SourceCorpusPhase::Extraction,
            Self::Verifying => SourceCorpusPhase::Verification,
            Self::Publishing { .. } => SourceCorpusPhase::Publication,
            Self::Searchable { .. } => SourceCorpusPhase::GitFinalization,
        }
    }
}

impl SourceCorpusOutcome {
    /// Returns the prepared corpus regardless of its freshness outcome.
    #[must_use]
    pub const fn corpus(&self) -> &SourceCorpus {
        match self {
            Self::Reused(corpus) | Self::Built(corpus) => corpus,
        }
    }

    /// Consumes the outcome and returns the prepared corpus.
    #[must_use]
    pub fn into_corpus(self) -> SourceCorpus {
        match self {
            Self::Reused(corpus) | Self::Built(corpus) => corpus,
        }
    }
}

impl SourceCorpusErr {
    fn config(detail: impl Into<String>) -> Self {
        Self::Config {
            detail: detail.into(),
            source: None,
        }
    }

    fn config_source(
        detail: impl Into<String>,
        source: impl Error + Send + Sync + 'static,
    ) -> Self {
        Self::Config {
            detail: detail.into(),
            source: Some(Box::new(source)),
        }
    }

    fn git(detail: impl Into<String>) -> Self {
        Self::Git {
            detail: detail.into(),
            source: None,
        }
    }

    fn git_source(detail: impl Into<String>, source: impl Error + Send + Sync + 'static) -> Self {
        Self::Git {
            detail: detail.into(),
            source: Some(Box::new(source)),
        }
    }

    fn inventory(detail: impl Into<String>) -> Self {
        Self::Inventory {
            detail: detail.into(),
            source: None,
        }
    }

    fn inventory_source(
        detail: impl Into<String>,
        source: impl Error + Send + Sync + 'static,
    ) -> Self {
        Self::Inventory {
            detail: detail.into(),
            source: Some(Box::new(source)),
        }
    }

    fn input_changed(detail: impl Into<String>) -> Self {
        Self::InputChanged {
            detail: detail.into(),
            source: None,
        }
    }

    fn invalid_virtual_path(detail: impl Into<String>) -> Self {
        Self::InvalidVirtualPath {
            detail: detail.into(),
            source: None,
        }
    }

    fn collision(detail: impl Into<String>) -> Self {
        Self::Collision {
            detail: detail.into(),
            source: None,
        }
    }

    fn length_mismatch(detail: impl Into<String>) -> Self {
        Self::LengthMismatch {
            detail: detail.into(),
            source: None,
        }
    }

    fn empty(detail: impl Into<String>) -> Self {
        Self::Empty {
            detail: detail.into(),
            source: None,
        }
    }

    fn publish(detail: impl Into<String>) -> Self {
        Self::Publish {
            detail: detail.into(),
            source: None,
        }
    }

    fn publish_source(
        detail: impl Into<String>,
        source: impl Error + Send + Sync + 'static,
    ) -> Self {
        Self::Publish {
            detail: detail.into(),
            source: Some(Box::new(source)),
        }
    }

    fn io_source(detail: impl Into<String>, source: impl Error + Send + Sync + 'static) -> Self {
        Self::Io {
            detail: detail.into(),
            source: Some(Box::new(source)),
        }
    }

    fn attach_recovery(&mut self, recovery: impl fmt::Display) {
        let detail = match self {
            Self::Config { detail, .. }
            | Self::Git { detail, .. }
            | Self::Inventory { detail, .. }
            | Self::InputChanged { detail, .. }
            | Self::InvalidVirtualPath { detail, .. }
            | Self::Collision { detail, .. }
            | Self::LengthMismatch { detail, .. }
            | Self::Empty { detail, .. }
            | Self::Publish { detail, .. }
            | Self::Io { detail, .. } => detail,
        };
        let _ = write!(detail, "; recovery also failed: {recovery}");
    }
}

struct SourceDisplay<'a>(Option<&'a (dyn Error + Send + Sync)>);

impl fmt::Display for SourceDisplay<'_> {
    fn fmt(&self, formatter: &mut fmt::Formatter<'_>) -> fmt::Result {
        self.0
            .map_or(Ok(()), |source| write!(formatter, ": {source}"))
    }
}

impl GameVersion {
    fn parse(value: impl Into<String>) -> Result<Self, SourceCorpusErr> {
        let value = value.into();
        if value.is_empty() || value.len() > GAME_VERSION_MAX_BYTES {
            return Err(SourceCorpusErr::inventory(format!(
                "repository commit message {value:?} is not a game version of at most {GAME_VERSION_MAX_BYTES} bytes"
            )));
        }
        let mut components = value.split('.');
        for ordinal in 1..=4 {
            let Some(component) = components.next() else {
                return Err(SourceCorpusErr::inventory(format!(
                    "repository commit message {value:?} has fewer than four game-version components"
                )));
            };
            if component.is_empty()
                || !component.bytes().all(|byte| byte.is_ascii_digit())
                || component.parse::<u32>().is_err()
            {
                return Err(SourceCorpusErr::inventory(format!(
                    "repository commit message {value:?} has invalid component {ordinal}"
                )));
            }
        }
        if components.next().is_some() {
            return Err(SourceCorpusErr::inventory(format!(
                "repository commit message {value:?} has more than four game-version components"
            )));
        }
        Ok(Self(value))
    }

    fn as_str(&self) -> &str {
        &self.0
    }
}

impl GitCommit {
    fn parse(value: impl Into<String>) -> Result<Self, SourceCorpusErr> {
        let value = value.into();
        if value.len() != 40
            || !value
                .bytes()
                .all(|byte| byte.is_ascii_digit() || matches!(byte, b'a'..=b'f'))
        {
            return Err(SourceCorpusErr::git(format!(
                "Git reported invalid commit identity {value:?}"
            )));
        }
        Ok(Self(value))
    }

    fn as_str(&self) -> &str {
        &self.0
    }
}

impl CorpusManifest {
    fn validate(self) -> Result<ValidManifest, SourceCorpusErr> {
        let game_version = GameVersion::parse(self.game_version)?;
        let repository_commit = GitCommit::parse(self.repository_commit)?;
        if self.steam_signal.is_empty() || self.steam_signal.len() > SIGNAL_VALUE_MAX_BYTES {
            return Err(SourceCorpusErr::inventory(format!(
                "generated manifest steam signal is empty or exceeds {SIGNAL_VALUE_MAX_BYTES} bytes"
            )));
        }
        let file_count = NonZeroU64::new(self.file_count).ok_or_else(|| {
            SourceCorpusErr::empty("generated manifest records no PAK source files")
        })?;
        Ok(ValidManifest {
            game_version,
            repository_commit,
            steam_signal: self.steam_signal,
            file_count,
            total_bytes: self.total_bytes,
        })
    }
}

impl ValidManifest {
    fn new(
        repository: &Repository,
        signal: &SteamContentSignal,
        file_count: NonZeroU64,
        total_bytes: u64,
    ) -> Self {
        Self {
            game_version: repository.game_version.clone(),
            repository_commit: repository.commit.clone(),
            steam_signal: signal.value().to_owned(),
            file_count,
            total_bytes,
        }
    }

    fn serialized(&self) -> CorpusManifest {
        CorpusManifest {
            game_version: self.game_version.as_str().to_owned(),
            repository_commit: self.repository_commit.as_str().to_owned(),
            steam_signal: self.steam_signal.clone(),
            file_count: self.file_count.get(),
            total_bytes: self.total_bytes,
        }
    }

    fn into_corpus(self, layout: &CorpusLayout) -> SourceCorpus {
        SourceCorpus::from_manifest(layout, &self)
    }
}

impl CorpusLayout {
    fn prepare(
        mut config: SourceCorpusConfig,
    ) -> Result<(Self, SourceCorpusConfig), SourceCorpusErr> {
        let signal_len = config.signal.value().len();
        if signal_len == 0 || signal_len > SIGNAL_VALUE_MAX_BYTES {
            return Err(SourceCorpusErr::config(format!(
                "installed-content signal is {signal_len} bytes; expected 1..={SIGNAL_VALUE_MAX_BYTES}"
            )));
        }
        if !config.addons_dir.is_absolute() {
            return Err(SourceCorpusErr::config(format!(
                "add-ons directory {} is not absolute",
                config.addons_dir.display()
            )));
        }
        if !config.corpus_dir.is_absolute() {
            return Err(SourceCorpusErr::config(format!(
                "corpus directory {} is not absolute",
                config.corpus_dir.display()
            )));
        }

        let addons_dir = canonical_normal_directory(&config.addons_dir, "add-ons")?;
        let (planned_corpus_dir, needs_create) = plan_corpus_directory(&config.corpus_dir)?;
        if planned_corpus_dir.parent().is_none() {
            return Err(SourceCorpusErr::config(format!(
                "corpus directory {} is a filesystem root",
                planned_corpus_dir.display()
            )));
        }
        if addons_dir.starts_with(&planned_corpus_dir)
            || planned_corpus_dir.starts_with(&addons_dir)
        {
            return Err(SourceCorpusErr::config(format!(
                "add-ons directory {} and corpus directory {} contain or equal one another",
                addons_dir.display(),
                planned_corpus_dir.display()
            )));
        }

        if needs_create {
            create_planned_corpus_directory(&planned_corpus_dir)?;
        }
        let corpus_dir = canonical_normal_directory(&planned_corpus_dir, "corpus")?;
        if corpus_dir != planned_corpus_dir {
            return Err(SourceCorpusErr::config(format!(
                "corpus directory {} resolved unexpectedly to {}",
                planned_corpus_dir.display(),
                corpus_dir.display()
            )));
        }

        let sources_dir = corpus_dir.join(SOURCES_DIR);

        config.addons_dir = addons_dir;
        config.corpus_dir.clone_from(&corpus_dir);
        Ok((
            Self {
                repository: sources_dir.join(REPOSITORY_DIR),
                generation: sources_dir.join(GENERATION_DIR),
                corpus: corpus_dir,
                sources: sources_dir,
            },
            config,
        ))
    }

    fn staging_dir(&self) -> PathBuf {
        self.corpus.join(format!(
            "{STAGING_PREFIX}{}-{}{STAGING_SUFFIX}",
            std::process::id(),
            next_unique()
        ))
    }

    fn initialize(&self) -> Result<(), SourceCorpusErr> {
        ensure_format(&self.corpus)?;
        validate_corpus_root_entries(&self.corpus)?;
        let sources_dir = ensure_owned_directory(&self.corpus, SOURCES_DIR)?;
        debug_assert_eq!(sources_dir, self.sources);
        validate_sources_entries(&sources_dir)
    }

    fn remove_stale_staging(&self) -> Result<(), SourceCorpusErr> {
        for entry in read_sorted_directory(&self.corpus)? {
            let Some(name) = entry.file_name().to_str().map(str::to_owned) else {
                continue;
            };
            if is_staging_name(&name) {
                remove_owned_tree(&entry.path(), &self.corpus)?;
            }
        }
        Ok(())
    }
}

impl Repository {
    fn prepare(path: &Path, observe: ProgressSink<'_>) -> Result<Self, SourceCorpusErr> {
        let git = if path_exists(path)? {
            let git = GitWorkingTree::new(path);
            git.validate_root("Bohemia repository")?;
            git.require_clean("Bohemia repository")?;
            let remote = git.text(
                ["remote", "get-url", "origin"],
                "read the Bohemia repository origin",
            )?;
            if remote != REPOSITORY_REMOTE {
                return Err(SourceCorpusErr::config(format!(
                    "Bohemia repository origin is {remote:?}; expected {REPOSITORY_REMOTE:?}"
                )));
            }

            observe(SourceCorpusProgress::Repository {
                operation: "fetching the Bohemia repository",
            });
            git.checked(
                ["fetch", "--prune", "origin"],
                "fetch the Bohemia repository",
            )?;
            observe(SourceCorpusProgress::Repository {
                operation: "fast-forwarding the Bohemia repository",
            });
            git.checked(
                ["merge", "--ff-only", GIT_UPSTREAM_REF],
                "fast-forward the Bohemia repository",
            )?;
            let head = git
                .reference_commit("HEAD")?
                .ok_or_else(|| SourceCorpusErr::git("Bohemia repository has no HEAD commit"))?;
            let upstream = git.reference_commit(GIT_UPSTREAM_REF)?.ok_or_else(|| {
                SourceCorpusErr::git("Bohemia repository branch has no configured upstream")
            })?;
            if head != upstream {
                return Err(SourceCorpusErr::git(format!(
                    "Bohemia repository HEAD {} does not equal upstream {} after fast-forward",
                    head.as_str(),
                    upstream.as_str()
                )));
            }
            git.require_clean("Bohemia repository")?;
            git
        } else {
            observe(SourceCorpusProgress::Repository {
                operation: "cloning the Bohemia repository",
            });
            match GitWorkingTree::clone(REPOSITORY_REMOTE, path) {
                Ok(git) => git,
                Err(mut error) => {
                    if path_exists(path)?
                        && let Some(parent) = path.parent()
                        && let Err(cleanup) = remove_owned_tree(path, parent)
                    {
                        error.attach_recovery(cleanup);
                    }
                    return Err(error);
                }
            }
        };

        git.validate_root("Bohemia repository")?;
        let commit = git
            .reference_commit("HEAD")?
            .ok_or_else(|| SourceCorpusErr::git("Bohemia repository has no HEAD commit"))?;
        let message = git.text(
            ["show", "-s", "--format=%B", "HEAD"],
            "read the Bohemia repository commit message",
        )?;
        let game_version = GameVersion::parse(message)?;
        Ok(Self {
            git,
            game_version,
            commit,
        })
    }

    fn tracked_paths(&self) -> Result<HashSet<String>, SourceCorpusErr> {
        let output = self.git.bytes(
            ["ls-files", "-z", "--", REPOSITORY_PATHSPEC],
            "enumerate tracked Bohemia script paths",
        )?;
        if !output.is_empty() && output.last() != Some(&0) {
            return Err(SourceCorpusErr::git(
                "git ls-files returned a non-NUL-terminated tracked-path stream",
            ));
        }

        let mut paths = HashSet::new();
        for raw in output
            .split(|byte| *byte == 0)
            .filter(|path| !path.is_empty())
        {
            let raw = std::str::from_utf8(raw).map_err(|source| {
                SourceCorpusErr::inventory_source(
                    "Bohemia repository contains a non-UTF-8 tracked script path",
                    source,
                )
            })?;
            let normalized = Self::normalized_tracked_path(raw)?;
            if !paths.insert(normalized.clone()) {
                return Err(SourceCorpusErr::inventory(format!(
                    "Bohemia repository reported tracked path {normalized:?} more than once"
                )));
            }
        }
        if paths.is_empty() {
            return Err(SourceCorpusErr::inventory(
                "Bohemia repository contains no tracked paths below scripts",
            ));
        }
        Ok(paths)
    }

    fn normalized_tracked_path(path: &str) -> Result<String, SourceCorpusErr> {
        let normalized = path.replace('\\', "/");
        let normalized = normalized.strip_prefix('/').unwrap_or(&normalized);
        let virtual_path = PakVirtualPath::new(format!("/{normalized}")).map_err(|source| {
            SourceCorpusErr::invalid_virtual_path(format!(
                "tracked repository path {path:?} is invalid after normalization: {source}"
            ))
        })?;
        virtual_path.extraction_path().map_err(|source| {
            SourceCorpusErr::invalid_virtual_path(format!(
                "tracked repository path {path:?} cannot be represented on this host: {source}"
            ))
        })?;
        Ok(virtual_path.relative_slash_path().to_owned())
    }
}

impl GeneratedRepository {
    fn prepare(path: &Path, observe: ProgressSink<'_>) -> Result<Self, SourceCorpusErr> {
        if !path_exists(path)? {
            create_new_directory(path)?;
            observe(SourceCorpusProgress::Repository {
                operation: "initializing the generated repository",
            });
            let git = GitWorkingTree::new(path);
            if let Err(mut error) = git.checked(
                ["init", "--initial-branch", GENERATED_BRANCH],
                "initialize the generated repository",
            ) {
                if let Some(parent) = path.parent()
                    && let Err(cleanup) = remove_owned_tree(path, parent)
                {
                    error.attach_recovery(cleanup);
                }
                return Err(error);
            }
            git.checked(
                ["config", "core.autocrlf", "false"],
                "disable generated-repository line-ending conversion",
            )?;
            let repository = Self { git };
            repository.validate_metadata_directory()?;
            return Ok(repository);
        }

        let git = GitWorkingTree::new(path);
        git.validate_root("generated repository")?;
        let autocrlf = git.text(
            ["config", "--get", "core.autocrlf"],
            "read generated-repository line-ending policy",
        )?;
        if autocrlf != "false" {
            return Err(SourceCorpusErr::config(format!(
                "generated repository core.autocrlf is {autocrlf:?}; expected \"false\""
            )));
        }
        let repository = Self { git };
        repository.validate_metadata_directory()?;
        Ok(repository)
    }

    fn validate_metadata_directory(&self) -> Result<(), SourceCorpusErr> {
        let path = self.git.root.join(".git");
        let metadata = fs::symlink_metadata(&path).map_err(|source| {
            SourceCorpusErr::io_source(
                format!(
                    "could not inspect generated Git metadata directory {}",
                    path.display()
                ),
                source,
            )
        })?;
        if metadata.is_dir() && !is_reparse(&metadata) {
            return Ok(());
        }
        Err(SourceCorpusErr::config(format!(
            "generated Git metadata {} must be a normal, non-reparse directory",
            path.display()
        )))
    }

    fn read_manifest(&self) -> Result<Option<ValidManifest>, SourceCorpusErr> {
        let path = self.git.root.join(MANIFEST_FILE);
        let metadata = match fs::symlink_metadata(&path) {
            Ok(metadata) => metadata,
            Err(source) if source.kind() == io::ErrorKind::NotFound => return Ok(None),
            Err(source) => {
                return Err(SourceCorpusErr::io_source(
                    format!("could not inspect generated manifest {}", path.display()),
                    source,
                ));
            }
        };
        if !metadata.is_file() || is_reparse(&metadata) {
            return Err(SourceCorpusErr::config(format!(
                "generated manifest {} must be a normal, non-reparse file",
                path.display()
            )));
        }
        let bytes = fs::read(&path).map_err(|source| {
            SourceCorpusErr::io_source(
                format!("could not read generated manifest {}", path.display()),
                source,
            )
        })?;
        let Ok(manifest) = serde_json::from_slice::<CorpusManifest>(&bytes) else {
            return Ok(None);
        };
        Ok(manifest.validate().ok())
    }

    fn read_pending_manifest(&self) -> Result<Option<ValidManifest>, SourceCorpusErr> {
        let path = self.pending_manifest_path();
        let metadata = match fs::symlink_metadata(&path) {
            Ok(metadata) => metadata,
            Err(source) if source.kind() == io::ErrorKind::NotFound => return Ok(None),
            Err(source) => {
                return Err(SourceCorpusErr::io_source(
                    format!(
                        "could not inspect pending Git finalization {}",
                        path.display()
                    ),
                    source,
                ));
            }
        };
        if !metadata.is_file() || is_reparse(&metadata) {
            return Err(SourceCorpusErr::config(format!(
                "pending Git finalization {} must be a normal, non-reparse file",
                path.display()
            )));
        }
        let bytes = fs::read(&path).map_err(|source| {
            SourceCorpusErr::io_source(
                format!("could not read pending Git finalization {}", path.display()),
                source,
            )
        })?;
        let manifest = serde_json::from_slice::<CorpusManifest>(&bytes).map_err(|source| {
            SourceCorpusErr::inventory_source(
                format!("pending Git finalization {} is invalid", path.display()),
                source,
            )
        })?;
        manifest.validate().map(Some)
    }

    fn validate_reusable(&self, manifest: &ValidManifest) -> Result<(), SourceCorpusErr> {
        self.git.require_clean("generated repository")?;
        let head = self
            .git
            .reference_commit("HEAD")?
            .ok_or_else(|| SourceCorpusErr::git("generated repository has no HEAD commit"))?;
        let tracked_manifest = self.git.checked_status(
            ["ls-files", "--error-unmatch", "--", MANIFEST_FILE],
            "verify the generated manifest is tracked",
        )?;
        if !tracked_manifest.status.success() {
            return Err(SourceCorpusErr::git(format!(
                "generated manifest {MANIFEST_FILE:?} is not tracked by HEAD"
            )));
        }
        self.ensure_tag(&manifest.game_version, &head)
    }

    fn install_searchable(
        &self,
        staging: &Path,
        manifest: &ValidManifest,
    ) -> Result<(), SourceCorpusErr> {
        self.git.require_clean("generated repository")?;
        if path_exists(&self.pending_manifest_path())? {
            return Err(SourceCorpusErr::publish(
                "generated repository already has pending Git finalization",
            ));
        }
        let old_head = self.git.reference_commit("HEAD")?;
        if let Some(tagged) = self.git.reference_commit(&format!(
            "refs/tags/{}^{{commit}}",
            manifest.game_version.as_str()
        ))? {
            return Err(SourceCorpusErr::publish(format!(
                "generated tag {} already points to {}; refusing to move a historical identity",
                manifest.game_version.as_str(),
                tagged.as_str()
            )));
        }

        let result = (|| {
            self.replace_working_files(staging)?;
            write_manifest(&self.pending_manifest_path(), &manifest.serialized())
        })();
        if let Err(mut error) = result {
            match path_exists(&self.pending_manifest_path()) {
                Ok(true) => {
                    if let Err(cleanup) = self.remove_pending_manifest() {
                        error.attach_recovery(cleanup);
                    }
                }
                Ok(false) => {}
                Err(inspect) => error.attach_recovery(inspect),
            }
            let current_head = self.git.reference_commit("HEAD");
            if current_head.as_ref().is_ok_and(|head| head == &old_head)
                && let Err(recovery) = self.restore(old_head.as_ref())
            {
                error.attach_recovery(recovery);
            }
            return Err(error);
        }
        Ok(())
    }

    fn finalize_pending(&self, manifest: &ValidManifest) -> Result<(), SourceCorpusErr> {
        let current = self.read_manifest()?.ok_or_else(|| {
            SourceCorpusErr::publish("searchable generated repository has no valid manifest")
        })?;
        if current != *manifest {
            return Err(SourceCorpusErr::publish(
                "searchable generated manifest differs from its pending Git finalization",
            ));
        }

        if self.read_head_manifest()?.as_ref() == Some(manifest) {
            if !self.git.is_clean()? {
                return Err(SourceCorpusErr::publish(
                    "generated HEAD already records the pending version but its worktree has later changes",
                ));
            }
            let head = self
                .git
                .reference_commit("HEAD")?
                .ok_or_else(|| SourceCorpusErr::git("generated repository has no HEAD commit"))?;
            self.validate_tracked_manifest()?;
            self.ensure_tag(&manifest.game_version, &head)?;
            return self.remove_pending_manifest();
        }

        if let Some(tagged) = self.git.reference_commit(&format!(
            "refs/tags/{}^{{commit}}",
            manifest.game_version.as_str()
        ))? {
            return Err(SourceCorpusErr::publish(format!(
                "generated tag {} already points to {} while its worktree remains uncommitted",
                manifest.game_version.as_str(),
                tagged.as_str()
            )));
        }

        self.git.checked(
            ["add", "--all", "--force", "--", "."],
            "stage the generated corpus replacement",
        )?;
        let changed = self.git.checked_status(
            ["diff", "--cached", "--quiet", "--exit-code"],
            "inspect the staged generated corpus replacement",
        )?;
        if changed.status.success() {
            return Err(SourceCorpusErr::publish(format!(
                "game version {} required a refresh but produced no generated-repository change",
                manifest.game_version.as_str()
            )));
        }
        if changed.status.code() != Some(1) {
            return Err(GitWorkingTree::failed_output(
                "inspect the staged generated corpus replacement",
                &changed,
            ));
        }

        let message = format!("Import Reforger {} corpus", manifest.game_version.as_str());
        let arguments = [
            OsString::from("-c"),
            OsString::from(format!("user.name={GENERATED_AUTHOR_NAME}")),
            OsString::from("-c"),
            OsString::from(format!("user.email={GENERATED_AUTHOR_EMAIL}")),
            OsString::from("commit"),
            OsString::from("--no-gpg-sign"),
            OsString::from("--no-verify"),
            OsString::from("--message"),
            OsString::from(message),
        ];
        self.git
            .checked(arguments, "commit the generated corpus replacement")?;
        self.git.checked(
            ["tag", "--no-sign", manifest.game_version.as_str()],
            "tag the generated corpus commit",
        )?;
        let head = self
            .git
            .reference_commit("HEAD")?
            .ok_or_else(|| SourceCorpusErr::git("generated commit did not establish HEAD"))?;
        self.ensure_tag(&manifest.game_version, &head)?;
        self.git.require_clean("generated repository")?;
        self.remove_pending_manifest()
    }

    fn read_head_manifest(&self) -> Result<Option<ValidManifest>, SourceCorpusErr> {
        if self.git.reference_commit("HEAD")?.is_none() {
            return Ok(None);
        }
        let bytes = self.git.bytes(
            ["show", &format!("HEAD:{MANIFEST_FILE}")],
            "read the generated HEAD manifest",
        )?;
        let manifest = serde_json::from_slice::<CorpusManifest>(&bytes).map_err(|source| {
            SourceCorpusErr::inventory_source("generated HEAD manifest is invalid", source)
        })?;
        manifest.validate().map(Some)
    }

    fn validate_tracked_manifest(&self) -> Result<(), SourceCorpusErr> {
        let tracked_manifest = self.git.checked_status(
            ["ls-files", "--error-unmatch", "--", MANIFEST_FILE],
            "verify the generated manifest is tracked",
        )?;
        if tracked_manifest.status.success() {
            return Ok(());
        }
        Err(SourceCorpusErr::git(format!(
            "generated manifest {MANIFEST_FILE:?} is not tracked by HEAD"
        )))
    }

    fn pending_manifest_path(&self) -> PathBuf {
        self.git.root.join(".git").join(PENDING_MANIFEST_FILE)
    }

    fn remove_pending_manifest(&self) -> Result<(), SourceCorpusErr> {
        let path = self.pending_manifest_path();
        let metadata = fs::symlink_metadata(&path).map_err(|source| {
            SourceCorpusErr::io_source(
                format!(
                    "could not inspect completed Git finalization {}",
                    path.display()
                ),
                source,
            )
        })?;
        if !metadata.is_file() || is_reparse(&metadata) {
            return Err(SourceCorpusErr::config(format!(
                "completed Git finalization {} must be a normal, non-reparse file",
                path.display()
            )));
        }
        fs::remove_file(&path).map_err(|source| {
            SourceCorpusErr::io_source(
                format!(
                    "could not clear completed Git finalization {}",
                    path.display()
                ),
                source,
            )
        })
    }

    fn ensure_tag(&self, version: &GameVersion, head: &GitCommit) -> Result<(), SourceCorpusErr> {
        let reference = format!("refs/tags/{}^{{commit}}", version.as_str());
        match self.git.reference_commit(&reference)? {
            Some(tagged) if tagged == *head => Ok(()),
            Some(tagged) => Err(SourceCorpusErr::git(format!(
                "generated tag {} points to {}, not current commit {}",
                version.as_str(),
                tagged.as_str(),
                head.as_str()
            ))),
            None => {
                self.git.checked(
                    ["tag", "--no-sign", version.as_str()],
                    "restore the generated corpus version tag",
                )?;
                Ok(())
            }
        }
    }

    fn replace_working_files(&self, staging: &Path) -> Result<(), SourceCorpusErr> {
        let staging_metadata = fs::symlink_metadata(staging).map_err(|source| {
            SourceCorpusErr::publish_source(
                format!("could not inspect completed staging {}", staging.display()),
                source,
            )
        })?;
        if !staging_metadata.is_dir() || is_reparse(&staging_metadata) {
            return Err(SourceCorpusErr::config(format!(
                "completed staging {} must be a normal, non-reparse directory",
                staging.display()
            )));
        }

        self.remove_working_files()?;
        for entry in read_sorted_directory(staging)? {
            let destination = self.git.root.join(entry.file_name());
            // Both roots are created below one validated corpus directory, so
            // publication can move the completed tree without copying it.
            Self::move_entry(&entry.path(), &destination)?;
        }
        Ok(())
    }

    fn remove_working_files(&self) -> Result<(), SourceCorpusErr> {
        for entry in read_sorted_directory(&self.git.root)? {
            if entry.file_name() == OsStr::new(".git") {
                continue;
            }
            remove_tree_entry(&entry.path())?;
        }
        Ok(())
    }

    fn move_entry(source: &Path, destination: &Path) -> Result<(), SourceCorpusErr> {
        let metadata = fs::symlink_metadata(source).map_err(|error| {
            SourceCorpusErr::io_source(
                format!("could not inspect staged entry {}", source.display()),
                error,
            )
        })?;
        if is_reparse(&metadata) {
            return Err(SourceCorpusErr::config(format!(
                "staged entry {} is a reparse point",
                source.display()
            )));
        }
        if !metadata.is_dir() && !metadata.is_file() {
            return Err(SourceCorpusErr::config(format!(
                "staged entry {} is not a normal file or directory",
                source.display()
            )));
        }
        fs::rename(source, destination).map_err(|error| {
            SourceCorpusErr::io_source(
                format!(
                    "could not move completed staged entry {} to {}",
                    source.display(),
                    destination.display()
                ),
                error,
            )
        })?;
        Ok(())
    }

    fn restore(&self, head: Option<&GitCommit>) -> Result<(), SourceCorpusErr> {
        match head {
            Some(head) => self.git.checked(
                ["read-tree", "--reset", head.as_str()],
                "restore the generated repository index",
            )?,
            None => self.git.checked(
                ["read-tree", "--empty"],
                "clear the initial generated repository index",
            )?,
        };
        self.remove_working_files()?;
        if head.is_some() {
            self.git.checked(
                ["checkout-index", "--all", "--force"],
                "restore the generated repository working files",
            )?;
        }
        self.git.require_clean("restored generated repository")
    }
}

impl GitWorkingTree {
    fn new(root: &Path) -> Self {
        Self {
            root: plain_path(root),
        }
    }

    fn clone(remote: &str, path: &Path) -> Result<Self, SourceCorpusErr> {
        let plain_path = plain_path(path);
        let mut command = Self::base_command();
        command
            .arg("clone")
            .arg("--origin")
            .arg("origin")
            .arg("--")
            .arg(remote)
            .arg(&plain_path);
        Self::checked_command(&mut command, "clone the Bohemia repository")?;
        Ok(Self::new(&plain_path))
    }

    fn validate_root(&self, label: &str) -> Result<(), SourceCorpusErr> {
        let expected = canonical_normal_directory(&self.root, label)?;
        let reported = self.text(
            ["rev-parse", "--show-toplevel"],
            &format!("locate the {label} worktree"),
        )?;
        let reported = PathBuf::from(reported);
        if !reported.is_absolute() {
            return Err(SourceCorpusErr::git(format!(
                "{label} reported non-absolute worktree root {}",
                reported.display()
            )));
        }
        let reported = canonical_normal_directory(&reported, label)?;
        if reported != expected {
            return Err(SourceCorpusErr::config(format!(
                "{label} at {} reported different worktree root {}",
                expected.display(),
                reported.display()
            )));
        }
        Ok(())
    }

    fn require_clean(&self, label: &str) -> Result<(), SourceCorpusErr> {
        if self.is_clean()? {
            return Ok(());
        }
        Err(SourceCorpusErr::git(format!(
            "{label} at {} has tracked or untracked working changes",
            self.root.display()
        )))
    }

    fn is_clean(&self) -> Result<bool, SourceCorpusErr> {
        let status = self.bytes(
            ["status", "--porcelain=v1", "-z", "--untracked-files=all"],
            "inspect the Git working state",
        )?;
        Ok(status.is_empty())
    }

    fn reference_commit(&self, reference: &str) -> Result<Option<GitCommit>, SourceCorpusErr> {
        let output = self.checked_status(
            ["rev-parse", "--verify", "--quiet", reference],
            &format!("resolve Git reference {reference}"),
        )?;
        if output.status.success() {
            return Self::trimmed_utf8(&output.stdout, "resolved Git commit")
                .and_then(GitCommit::parse)
                .map(Some);
        }
        if output.status.code() == Some(1) && output.stdout.is_empty() && output.stderr.is_empty() {
            return Ok(None);
        }
        Err(Self::failed_output(
            &format!("resolve Git reference {reference}"),
            &output,
        ))
    }

    fn text<I, S>(&self, arguments: I, operation: &str) -> Result<String, SourceCorpusErr>
    where
        I: IntoIterator<Item = S>,
        S: AsRef<OsStr>,
    {
        let output = self.bytes(arguments, operation)?;
        Self::trimmed_utf8(&output, operation)
    }

    fn bytes<I, S>(&self, arguments: I, operation: &str) -> Result<Vec<u8>, SourceCorpusErr>
    where
        I: IntoIterator<Item = S>,
        S: AsRef<OsStr>,
    {
        self.checked(arguments, operation)
            .map(|output| output.stdout)
    }

    fn checked<I, S>(&self, arguments: I, operation: &str) -> Result<Output, SourceCorpusErr>
    where
        I: IntoIterator<Item = S>,
        S: AsRef<OsStr>,
    {
        let output = self.checked_status(arguments, operation)?;
        if output.status.success() {
            Ok(output)
        } else {
            Err(Self::failed_output(operation, &output))
        }
    }

    fn checked_status<I, S>(&self, arguments: I, operation: &str) -> Result<Output, SourceCorpusErr>
    where
        I: IntoIterator<Item = S>,
        S: AsRef<OsStr>,
    {
        let mut command = Self::base_command();
        let mut safe_directory = OsString::from("safe.directory=");
        safe_directory.push(&self.root);
        command
            .arg("-c")
            .arg(safe_directory)
            .arg("-C")
            .arg(&self.root)
            .args(arguments);
        Self::output(&mut command, operation)
    }

    fn checked_command(command: &mut Command, operation: &str) -> Result<Output, SourceCorpusErr> {
        let output = Self::output(command, operation)?;
        if output.status.success() {
            Ok(output)
        } else {
            Err(Self::failed_output(operation, &output))
        }
    }

    fn output(command: &mut Command, operation: &str) -> Result<Output, SourceCorpusErr> {
        command.output().map_err(|source| {
            SourceCorpusErr::git_source(format!("could not execute Git to {operation}"), source)
        })
    }

    fn failed_output(operation: &str, output: &Output) -> SourceCorpusErr {
        let stderr = String::from_utf8_lossy(&output.stderr);
        let stdout = String::from_utf8_lossy(&output.stdout);
        let diagnosis = if !stderr.trim().is_empty() {
            stderr.trim()
        } else if !stdout.trim().is_empty() {
            stdout.trim()
        } else {
            "Git returned no diagnosis"
        };
        SourceCorpusErr::git(format!(
            "could not {operation}; exit status {}: {diagnosis}",
            output.status
        ))
    }

    fn trimmed_utf8(bytes: &[u8], label: &str) -> Result<String, SourceCorpusErr> {
        let text = std::str::from_utf8(bytes).map_err(|source| {
            SourceCorpusErr::git_source(format!("{label} was not valid UTF-8"), source)
        })?;
        Ok(text.trim_end_matches(['\r', '\n']).to_owned())
    }

    fn base_command() -> Command {
        let mut command = Command::new("git");
        command
            .env("GIT_TERMINAL_PROMPT", "0")
            .env("GCM_INTERACTIVE", "Never");
        #[cfg(windows)]
        {
            use std::os::windows::process::CommandExt as _;

            const CREATE_NO_WINDOW: u32 = 0x0800_0000;
            command.creation_flags(CREATE_NO_WINDOW);
        }
        command
    }
}

impl<'a> BuildContext<'a> {
    fn new(
        layout: &'a CorpusLayout,
        config: &'a SourceCorpusConfig,
        repository: &'a Repository,
        generated: &'a GeneratedRepository,
        repository_paths: &'a HashSet<String>,
        paths: PakPaths,
    ) -> Self {
        Self {
            staging_dir: layout.staging_dir(),
            layout,
            config,
            repository,
            generated,
            repository_paths,
            paths,
        }
    }

    fn run(self, observe: ProgressSink<'_>) -> Result<SourceCorpusOutcome, SourceCorpusErr> {
        let result = self.build(observe);
        match result {
            Ok(outcome) => {
                remove_owned_tree(&self.staging_dir, &self.layout.corpus)?;
                Ok(outcome)
            }
            Err(mut error) => {
                if let Err(cleanup) = remove_owned_tree(&self.staging_dir, &self.layout.corpus) {
                    error.attach_recovery(cleanup);
                }
                Err(error)
            }
        }
    }

    fn build(&self, observe: ProgressSink<'_>) -> Result<SourceCorpusOutcome, SourceCorpusErr> {
        let catalog = PakFiles::from_discovered(&self.paths).map_err(map_pak_error)?;
        observe(SourceCorpusProgress::Verifying);
        let extraction = catalog
            .extract_matching_observed(
                &self.staging_dir,
                PakExtractOptions::new().with_layout(PakExtractLayout::ArchiveScoped),
                |entry| {
                    has_selected_extension(entry.path())
                        && normalized_virtual_path(entry.path())
                            .is_none_or(|path| !self.repository_paths.contains(path.as_str()))
                },
                |progress| {
                    observe(SourceCorpusProgress::Extracting {
                        destination: progress.written().relative_slash_path(),
                        files_done: progress.written_files(),
                        file_count: progress.planned_files(),
                        extracted_bytes: progress.written_bytes(),
                        total_bytes: progress.planned_bytes(),
                    });
                },
            )
            .map_err(map_extract_error)?;
        let file_count = u64::try_from(extraction.file_count())
            .map_err(|source| {
                SourceCorpusErr::inventory_source("generated file count does not fit u64", source)
            })
            .and_then(|count| {
                NonZeroU64::new(count).ok_or_else(|| {
                    SourceCorpusErr::empty(format!(
                        "no PAK entries absent from the repository matched extensions {}",
                        SOURCE_EXTENSIONS.join(", ")
                    ))
                })
            })?;
        let total_bytes = extraction.total_bytes().as_u64();

        observe(SourceCorpusProgress::Verifying);
        let final_paths =
            PakPaths::discover(&self.config.addons_dir).map_err(map_discovery_error)?;
        if final_paths != self.paths {
            return Err(SourceCorpusErr::input_changed(format!(
                "archive path, length, or modified-time snapshot below {} changed during extraction",
                self.config.addons_dir.display()
            )));
        }
        if let Some(duplicate) = extraction.entries().iter().find(|entry| {
            normalized_virtual_path(entry.virtual_path())
                .is_some_and(|path| self.repository_paths.contains(path.as_str()))
        }) {
            return Err(SourceCorpusErr::collision(format!(
                "generated entry {:?} duplicates a tracked repository path",
                duplicate.virtual_path()
            )));
        }

        let manifest = ValidManifest::new(
            self.repository,
            &self.config.signal,
            file_count,
            total_bytes,
        );
        write_manifest(
            &self.staging_dir.join(MANIFEST_FILE),
            &manifest.serialized(),
        )?;
        observe(SourceCorpusProgress::Publishing {
            game_version: manifest.game_version.as_str(),
            file_count,
            total_bytes,
        });
        self.generated
            .install_searchable(&self.staging_dir, &manifest)?;
        let corpus = SourceCorpus::from_manifest(self.layout, &manifest);
        observe(SourceCorpusProgress::Searchable { corpus: &corpus });
        self.generated.finalize_pending(&manifest)?;
        Ok(SourceCorpusOutcome::Built(corpus))
    }
}

fn acquire_corpus_lock(corpus_dir: &Path) -> Result<File, SourceCorpusErr> {
    let path = corpus_dir.join(LOCK_FILE);
    match fs::symlink_metadata(&path) {
        Ok(metadata) if !metadata.is_file() || is_reparse(&metadata) => {
            return Err(SourceCorpusErr::config(format!(
                "corpus lock {} must be a normal, non-reparse file",
                path.display()
            )));
        }
        Ok(_) => {}
        Err(source) if source.kind() == io::ErrorKind::NotFound => {}
        Err(source) => {
            return Err(SourceCorpusErr::io_source(
                format!("could not inspect corpus lock {}", path.display()),
                source,
            ));
        }
    }
    let file = OpenOptions::new()
        .create(true)
        .truncate(false)
        .write(true)
        .open(&path)
        .map_err(|source| {
            SourceCorpusErr::io_source(
                format!("could not open corpus lock {}", path.display()),
                source,
            )
        })?;
    file.lock().map_err(|source| {
        SourceCorpusErr::io_source(
            format!("could not acquire corpus lock {}", path.display()),
            source,
        )
    })?;
    Ok(file)
}

fn canonical_normal_directory(path: &Path, label: &str) -> Result<PathBuf, SourceCorpusErr> {
    let metadata = fs::symlink_metadata(path).map_err(|source| {
        SourceCorpusErr::config_source(
            format!("could not inspect {label} directory {}", path.display()),
            source,
        )
    })?;
    if !metadata.is_dir() || is_reparse(&metadata) {
        return Err(SourceCorpusErr::config(format!(
            "{label} directory {} must be a normal, non-reparse directory",
            path.display()
        )));
    }
    fs::canonicalize(path).map_err(|source| {
        SourceCorpusErr::config_source(
            format!("could not resolve {label} directory {}", path.display()),
            source,
        )
    })
}

fn plan_corpus_directory(path: &Path) -> Result<(PathBuf, bool), SourceCorpusErr> {
    match fs::symlink_metadata(path) {
        Ok(_) => canonical_normal_directory(path, "corpus").map(|path| (path, false)),
        Err(source) if source.kind() == io::ErrorKind::NotFound => {
            let mut cursor = path;
            let mut missing = Vec::new();
            loop {
                match fs::symlink_metadata(cursor) {
                    Ok(_) => break,
                    Err(source) if source.kind() == io::ErrorKind::NotFound => {
                        let name = cursor.file_name().ok_or_else(|| {
                            SourceCorpusErr::config(format!(
                                "could not find an existing parent of corpus directory {}",
                                path.display()
                            ))
                        })?;
                        missing.push(name.to_os_string());
                        cursor = cursor.parent().ok_or_else(|| {
                            SourceCorpusErr::config(format!(
                                "could not find an existing parent of corpus directory {}",
                                path.display()
                            ))
                        })?;
                    }
                    Err(source) => {
                        return Err(SourceCorpusErr::config_source(
                            format!(
                                "could not inspect parent {} of corpus directory {}",
                                cursor.display(),
                                path.display()
                            ),
                            source,
                        ));
                    }
                }
            }
            let mut planned = canonical_normal_directory(cursor, "corpus parent")?;
            for component in missing.iter().rev() {
                planned.push(component);
            }
            Ok((planned, true))
        }
        Err(source) => Err(SourceCorpusErr::config_source(
            format!("could not inspect corpus directory {}", path.display()),
            source,
        )),
    }
}

fn create_planned_corpus_directory(path: &Path) -> Result<(), SourceCorpusErr> {
    let mut cursor = path;
    let mut missing = Vec::new();
    loop {
        match fs::symlink_metadata(cursor) {
            Ok(_) => break,
            Err(source) if source.kind() == io::ErrorKind::NotFound => {
                let name = cursor.file_name().ok_or_else(|| {
                    SourceCorpusErr::config(format!(
                        "could not find an existing parent of corpus directory {}",
                        path.display()
                    ))
                })?;
                missing.push(name.to_os_string());
                cursor = cursor.parent().ok_or_else(|| {
                    SourceCorpusErr::config(format!(
                        "could not find an existing parent of corpus directory {}",
                        path.display()
                    ))
                })?;
            }
            Err(source) => {
                return Err(SourceCorpusErr::config_source(
                    format!(
                        "could not inspect parent {} of corpus directory {}",
                        cursor.display(),
                        path.display()
                    ),
                    source,
                ));
            }
        }
    }

    let mut current = canonical_normal_directory(cursor, "corpus parent")?;
    for component in missing.iter().rev() {
        current.push(component);
        match fs::create_dir(&current) {
            Ok(()) => {}
            Err(source) if source.kind() == io::ErrorKind::AlreadyExists => {}
            Err(source) => {
                return Err(SourceCorpusErr::config_source(
                    format!("could not create corpus directory {}", current.display()),
                    source,
                ));
            }
        }
        let metadata = fs::symlink_metadata(&current).map_err(|source| {
            SourceCorpusErr::config_source(
                format!(
                    "could not inspect new corpus directory {}",
                    current.display()
                ),
                source,
            )
        })?;
        if !metadata.is_dir() || is_reparse(&metadata) {
            return Err(SourceCorpusErr::config(format!(
                "new corpus component {} is not a normal, non-reparse directory",
                current.display()
            )));
        }
    }
    Ok(())
}

fn ensure_owned_directory(parent: &Path, name: &str) -> Result<PathBuf, SourceCorpusErr> {
    let path = parent.join(name);
    match fs::symlink_metadata(&path) {
        Ok(metadata) => {
            if !metadata.is_dir() || is_reparse(&metadata) {
                return Err(SourceCorpusErr::config(format!(
                    "reserved corpus path {} must be a normal, non-reparse directory",
                    path.display()
                )));
            }
        }
        Err(source) if source.kind() == io::ErrorKind::NotFound => {
            fs::create_dir(&path).map_err(|source| {
                SourceCorpusErr::io_source(
                    format!(
                        "could not create reserved corpus directory {}",
                        path.display()
                    ),
                    source,
                )
            })?;
        }
        Err(source) => {
            return Err(SourceCorpusErr::io_source(
                format!("could not inspect reserved corpus path {}", path.display()),
                source,
            ));
        }
    }
    Ok(path)
}

fn ensure_format(corpus_dir: &Path) -> Result<(), SourceCorpusErr> {
    let marker = corpus_dir.join(FORMAT_FILE);
    match fs::symlink_metadata(&marker) {
        Ok(_) => return validate_format_marker(corpus_dir, &marker),
        Err(source) if source.kind() == io::ErrorKind::NotFound => {}
        Err(source) => {
            return Err(SourceCorpusErr::io_source(
                format!("could not inspect format marker {}", marker.display()),
                source,
            ));
        }
    }

    let entries = read_sorted_directory(corpus_dir)?;
    if entries.iter().any(|entry| {
        entry
            .file_name()
            .to_str()
            .is_none_or(|name| name != LOCK_FILE && !is_format_temporary(name))
    }) {
        panic_revision(corpus_dir, &marker, "missing from a nonempty corpus root");
    }

    let temporary = corpus_dir.join(format!(
        ".FORMAT-{}-{}.tmp",
        std::process::id(),
        next_unique()
    ));
    let mut file = OpenOptions::new()
        .write(true)
        .create_new(true)
        .open(&temporary)
        .map_err(|source| {
            SourceCorpusErr::io_source(
                format!(
                    "could not create temporary format marker {}",
                    temporary.display()
                ),
                source,
            )
        })?;
    let publish_result = (|| -> Result<(), SourceCorpusErr> {
        writeln!(file, "{FORMAT_REVISION}").map_err(|source| {
            SourceCorpusErr::io_source(
                format!(
                    "could not write temporary format marker {}",
                    temporary.display()
                ),
                source,
            )
        })?;
        file.flush().map_err(|source| {
            SourceCorpusErr::io_source(
                format!(
                    "could not flush temporary format marker {}",
                    temporary.display()
                ),
                source,
            )
        })?;
        file.sync_all().map_err(|source| {
            SourceCorpusErr::io_source(
                format!(
                    "could not sync temporary format marker {}",
                    temporary.display()
                ),
                source,
            )
        })?;
        drop(file);
        match fs::rename(&temporary, &marker) {
            Ok(()) => Ok(()),
            Err(_) if path_exists(&marker)? => {
                let _ = fs::remove_file(&temporary);
                validate_format_marker(corpus_dir, &marker)
            }
            Err(source) => Err(SourceCorpusErr::publish_source(
                format!(
                    "could not publish format marker {} from {}",
                    marker.display(),
                    temporary.display()
                ),
                source,
            )),
        }
    })();
    if publish_result.is_err() {
        let _ = fs::remove_file(&temporary);
    }
    publish_result
}

fn validate_format_marker(corpus_dir: &Path, marker: &Path) -> Result<(), SourceCorpusErr> {
    let metadata = fs::symlink_metadata(marker).map_err(|source| {
        SourceCorpusErr::io_source(
            format!("could not inspect format marker {}", marker.display()),
            source,
        )
    })?;
    if !metadata.is_file() || is_reparse(&metadata) {
        panic_revision(corpus_dir, marker, "not a normal, non-reparse file");
    }
    let bytes = fs::read(marker).map_err(|source| {
        SourceCorpusErr::io_source(
            format!("could not read format marker {}", marker.display()),
            source,
        )
    })?;
    let text = std::str::from_utf8(&bytes)
        .unwrap_or_else(|_| panic_revision(corpus_dir, marker, "malformed non-UTF-8 value"));
    let decimal = text.strip_suffix('\n').unwrap_or(text);
    let observed = decimal.parse::<u32>().unwrap_or_else(|_| {
        panic_revision(corpus_dir, marker, &format!("malformed value {text:?}"))
    });
    if observed != FORMAT_REVISION {
        panic_revision(corpus_dir, marker, &observed.to_string());
    }
    Ok(())
}

fn validate_corpus_root_entries(corpus_dir: &Path) -> Result<(), SourceCorpusErr> {
    for entry in read_sorted_directory(corpus_dir)? {
        let name = entry.file_name();
        let Some(name) = name.to_str() else {
            return Err(SourceCorpusErr::config(format!(
                "corpus root contains non-UTF-8 entry {}",
                entry.path().display()
            )));
        };
        if !matches!(name, FORMAT_FILE | SOURCES_DIR | LOCK_FILE)
            && !is_format_temporary(name)
            && !is_staging_name(name)
        {
            return Err(SourceCorpusErr::config(format!(
                "corpus root contains unrelated entry {}",
                entry.path().display()
            )));
        }
    }
    Ok(())
}

fn validate_sources_entries(sources_dir: &Path) -> Result<(), SourceCorpusErr> {
    for entry in read_sorted_directory(sources_dir)? {
        let name = entry.file_name();
        let Some(name) = name.to_str() else {
            return Err(SourceCorpusErr::config(format!(
                "sources directory contains non-UTF-8 entry {}",
                entry.path().display()
            )));
        };
        if !matches!(name, REPOSITORY_DIR | GENERATION_DIR) {
            return Err(SourceCorpusErr::config(format!(
                "sources directory contains unrelated entry {}",
                entry.path().display()
            )));
        }
    }
    Ok(())
}

fn is_format_temporary(name: &str) -> bool {
    name.strip_prefix(".FORMAT-")
        .and_then(|suffix| suffix.strip_suffix(".tmp"))
        .is_some()
}

fn is_staging_name(name: &str) -> bool {
    name.starts_with(STAGING_PREFIX) && name.ends_with(STAGING_SUFFIX)
}

#[expect(
    clippy::panic,
    reason = "a format revision mismatch intentionally stops development; no legacy migration exists"
)]
fn panic_revision(corpus_dir: &Path, path: &Path, observed: &str) -> ! {
    panic!(
        "source-corpus format revision mismatch: expected {FORMAT_REVISION}, observed {observed} at {}; no migration or cleanup was attempted; delete {} manually during development",
        path.display(),
        corpus_dir.display()
    )
}

fn write_manifest(path: &Path, manifest: &CorpusManifest) -> Result<(), SourceCorpusErr> {
    let file = OpenOptions::new()
        .write(true)
        .create_new(true)
        .open(path)
        .map_err(|source| {
            SourceCorpusErr::io_source(
                format!("could not create generated manifest {}", path.display()),
                source,
            )
        })?;
    let mut writer = BufWriter::new(file);
    serde_json::to_writer_pretty(&mut writer, manifest).map_err(|source| {
        SourceCorpusErr::inventory_source(
            format!("could not serialize generated manifest {}", path.display()),
            source,
        )
    })?;
    writer.write_all(b"\n").map_err(|source| {
        SourceCorpusErr::io_source(
            format!("could not write generated manifest {}", path.display()),
            source,
        )
    })?;
    writer.flush().map_err(|source| {
        SourceCorpusErr::io_source(
            format!("could not flush generated manifest {}", path.display()),
            source,
        )
    })?;
    writer.get_ref().sync_all().map_err(|source| {
        SourceCorpusErr::io_source(
            format!("could not sync generated manifest {}", path.display()),
            source,
        )
    })
}

fn normalized_virtual_path(path: &str) -> Option<String> {
    let virtual_path = PakVirtualPath::new(path.to_owned()).ok()?;
    virtual_path.extraction_path().ok()?;
    Some(virtual_path.relative_slash_path().to_owned())
}

fn has_selected_extension(path: &str) -> bool {
    let file_name = path.rsplit('/').next().unwrap_or(path);
    file_name
        .rsplit_once('.')
        .filter(|(stem, extension)| !stem.is_empty() && !extension.is_empty())
        .is_some_and(|(_, extension)| {
            SOURCE_EXTENSIONS.iter().any(|candidate| {
                candidate
                    .strip_prefix('.')
                    .is_some_and(|candidate| candidate.eq_ignore_ascii_case(extension))
            })
        })
}

fn map_discovery_error(source: PakErr) -> SourceCorpusErr {
    match source {
        PakErr::ArchiveChanged { path } => SourceCorpusErr::input_changed(format!(
            "archive changed while discovering inputs: {}",
            path.display()
        )),
        source @ (PakErr::Scan { .. }
        | PakErr::NoArchives { .. }
        | PakErr::NoPakPaths
        | PakErr::InvalidPath { .. }
        | PakErr::ArchiveOutsideAddons { .. }
        | PakErr::DuplicateArchive { .. }
        | PakErr::Open { .. }
        | PakErr::Inspect { .. }
        | PakErr::Map { .. }
        | PakErr::Parse { .. }
        | PakErr::MissingFileIndex { .. }
        | PakErr::Enumerate { .. }
        | PakErr::Read { .. }
        | PakErr::LengthMismatch { .. }) => {
            SourceCorpusErr::inventory_source("could not discover source PAK archives", source)
        }
    }
}

fn map_pak_error(source: PakErr) -> SourceCorpusErr {
    match source {
        PakErr::ArchiveChanged { path } => SourceCorpusErr::input_changed(format!(
            "archive changed while reading inputs: {}",
            path.display()
        )),
        source @ (PakErr::Scan { .. }
        | PakErr::NoArchives { .. }
        | PakErr::NoPakPaths
        | PakErr::InvalidPath { .. }
        | PakErr::ArchiveOutsideAddons { .. }
        | PakErr::DuplicateArchive { .. }
        | PakErr::Open { .. }
        | PakErr::Inspect { .. }
        | PakErr::Map { .. }
        | PakErr::Parse { .. }
        | PakErr::MissingFileIndex { .. }
        | PakErr::Enumerate { .. }
        | PakErr::Read { .. }
        | PakErr::LengthMismatch { .. }) => {
            SourceCorpusErr::inventory_source("could not open or read source PAK archives", source)
        }
    }
}

fn map_extract_error(source: PakExtractErr) -> SourceCorpusErr {
    match source {
        PakExtractErr::Pak(PakErr::ArchiveChanged { path }) => SourceCorpusErr::input_changed(
            format!("archive changed during extraction: {}", path.display()),
        ),
        PakExtractErr::DestinationCollision { .. } | PakExtractErr::NamespaceCollision { .. } => {
            SourceCorpusErr::collision(source.to_string())
        }
        PakExtractErr::UnsafePath { .. } => {
            SourceCorpusErr::invalid_virtual_path(source.to_string())
        }
        PakExtractErr::LengthMismatch { .. } => {
            SourceCorpusErr::length_mismatch(source.to_string())
        }
        source @ (PakExtractErr::Pak(_)
        | PakExtractErr::InvalidDestination { .. }
        | PakExtractErr::OutputExists { .. }
        | PakExtractErr::LengthOverflow { .. }
        | PakExtractErr::Io { .. }
        | PakExtractErr::Manifest { .. }
        | PakExtractErr::Publish { .. }
        | PakExtractErr::Cleanup { .. }) => SourceCorpusErr::inventory_source(
            "could not extract selected PAK source entries",
            source,
        ),
    }
}

fn create_new_directory(path: &Path) -> Result<(), SourceCorpusErr> {
    fs::create_dir(path).map_err(|source| {
        SourceCorpusErr::io_source(
            format!("could not create directory {}", path.display()),
            source,
        )
    })
}

fn read_sorted_directory(path: &Path) -> Result<Vec<fs::DirEntry>, SourceCorpusErr> {
    let entries = fs::read_dir(path).map_err(|source| {
        SourceCorpusErr::io_source(
            format!("could not read directory {}", path.display()),
            source,
        )
    })?;
    let mut entries = entries.collect::<Result<Vec<_>, _>>().map_err(|source| {
        SourceCorpusErr::io_source(
            format!("could not enumerate directory {}", path.display()),
            source,
        )
    })?;
    entries.sort_by_key(fs::DirEntry::path);
    Ok(entries)
}

fn remove_owned_tree(path: &Path, expected_parent: &Path) -> Result<(), SourceCorpusErr> {
    if path.parent() != Some(expected_parent) || path.file_name().is_none() {
        return Err(SourceCorpusErr::config(format!(
            "refusing to remove {} outside direct parent {}",
            path.display(),
            expected_parent.display()
        )));
    }
    let parent_metadata = fs::symlink_metadata(expected_parent).map_err(|source| {
        SourceCorpusErr::io_source(
            format!(
                "could not inspect removal parent {}",
                expected_parent.display()
            ),
            source,
        )
    })?;
    if !parent_metadata.is_dir() || is_reparse(&parent_metadata) {
        return Err(SourceCorpusErr::config(format!(
            "refusing to remove beneath unsafe parent {}",
            expected_parent.display()
        )));
    }
    remove_tree_entry(path)
}

fn remove_tree_entry(path: &Path) -> Result<(), SourceCorpusErr> {
    let metadata = match fs::symlink_metadata(path) {
        Ok(metadata) => metadata,
        Err(source) if source.kind() == io::ErrorKind::NotFound => return Ok(()),
        Err(source) => {
            return Err(SourceCorpusErr::io_source(
                format!("could not inspect cleanup target {}", path.display()),
                source,
            ));
        }
    };
    if is_reparse(&metadata) {
        let result = if metadata.is_dir() {
            fs::remove_dir(path)
        } else {
            fs::remove_file(path)
        };
        return result.map_err(|source| {
            SourceCorpusErr::io_source(
                format!("could not remove reparse point {}", path.display()),
                source,
            )
        });
    }
    if metadata.is_dir() {
        for entry in read_sorted_directory(path)? {
            remove_tree_entry(&entry.path())?;
        }
        fs::remove_dir(path).map_err(|source| {
            SourceCorpusErr::io_source(
                format!("could not remove directory {}", path.display()),
                source,
            )
        })
    } else {
        fs::remove_file(path).map_err(|source| {
            SourceCorpusErr::io_source(format!("could not remove file {}", path.display()), source)
        })
    }
}

fn path_exists(path: &Path) -> Result<bool, SourceCorpusErr> {
    match fs::symlink_metadata(path) {
        Ok(_) => Ok(true),
        Err(source) if source.kind() == io::ErrorKind::NotFound => Ok(false),
        Err(source) => Err(SourceCorpusErr::io_source(
            format!("could not inspect path {}", path.display()),
            source,
        )),
    }
}

fn next_unique() -> u64 {
    UNIQUE_COUNTER.fetch_add(1, Ordering::Relaxed)
}

#[cfg(not(windows))]
fn plain_path(path: &Path) -> PathBuf {
    path.to_path_buf()
}

#[cfg(windows)]
fn plain_path(path: &Path) -> PathBuf {
    let raw = path.to_string_lossy();
    if let Some(unc) = raw.strip_prefix(r"\\?\UNC\") {
        return PathBuf::from(format!(r"\\{unc}"));
    }
    if let Some(plain) = raw.strip_prefix(r"\\?\")
        && plain
            .as_bytes()
            .first()
            .is_some_and(u8::is_ascii_alphabetic)
        && plain.as_bytes().get(1) == Some(&b':')
    {
        return PathBuf::from(plain);
    }
    path.to_path_buf()
}

#[cfg(not(windows))]
fn is_reparse(metadata: &fs::Metadata) -> bool {
    metadata.file_type().is_symlink()
}

#[cfg(windows)]
fn is_reparse(metadata: &fs::Metadata) -> bool {
    use std::os::windows::fs::MetadataExt as _;

    const FILE_ATTRIBUTE_REPARSE_POINT: u32 = 0x400;
    metadata.file_type().is_symlink()
        || metadata.file_attributes() & FILE_ATTRIBUTE_REPARSE_POINT != 0
}
