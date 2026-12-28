//! enfusion-logistics - Searchable source corpus
//! =============================================
//!
//! Maintains a local checkout of Bohemia's published Enforce scripts.

use std::{
    ffi::{OsStr, OsString},
    fs::{self, File, OpenOptions},
    io,
    num::NonZeroU64,
    path::{Path, PathBuf},
    process::Command,
};

use thiserror::Error;

use crate::{host_path::HostPath, launch::EnginePath};

const REPOSITORY_REMOTE: &str =
    "https://github.com/BohemiaInteractive/Arma-Reforger-Script-Diff.git";
const GIT_UPSTREAM_REF: &str = "@{upstream}";

/// An error preparing the official script checkout.
#[derive(Debug, Error)]
pub enum SourceCorpusErr {
    #[error("invalid source corpus: {0}")]
    Invalid(String),
    #[error("could not {operation} at {path}: {source}")]
    Io {
        operation: &'static str,
        path: PathBuf,
        #[source]
        source: io::Error,
    },
    #[error("could not run Git to {operation}: {source}")]
    GitCommand {
        operation: &'static str,
        #[source]
        source: io::Error,
    },
    #[error("could not {operation}: {detail}")]
    Git {
        operation: &'static str,
        detail: String,
    },
}

/// Searchable scripts published in Bohemia's upstream Git repository.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct SourceCorpus {
    repository: PathBuf,
    game_version: String,
    file_count: NonZeroU64,
    total_bytes: u64,
}

/// Whether preparation changed the script checkout.
#[derive(Clone, Debug, Eq, PartialEq)]
pub enum SourceCorpusOutcome {
    Built(SourceCorpus),
    Reused(SourceCorpus),
}

struct ScriptRepository(PathBuf);

impl SourceCorpus {
    /// Clones or fast-forwards Bohemia's script repository beneath an absolute
    /// corpus directory. Refuses to update a dirty or diverged checkout.
    pub fn prepare(directory: impl AsRef<Path>) -> Result<SourceCorpusOutcome, SourceCorpusErr> {
        let directory = directory.as_ref();
        if !directory.is_absolute() {
            return Err(SourceCorpusErr::Invalid(format!(
                "directory {} must be absolute",
                directory.display()
            )));
        }
        let directory = ensure_directory(directory)?;
        let _lock = lock_corpus(&directory.join(".lock"))?;
        let sources = ensure_directory(&directory.join("sources"))?;
        let repository = ScriptRepository(sources.join("repository"));
        let changed = repository.refresh()?;
        let game_version = repository.git(
            ["show", "-s", "--format=%B", "HEAD"],
            "read the Bohemia repository game version",
        )?;
        if game_version.split('.').count() != 4
            || !game_version.split('.').all(|component| {
                component.bytes().all(|byte| byte.is_ascii_digit())
                    && component.parse::<u32>().is_ok()
            })
        {
            return Err(SourceCorpusErr::Invalid(format!(
                "Bohemia repository commit message {game_version:?} is not a game version"
            )));
        }
        let (file_count, total_bytes) = repository.script_totals()?;
        let corpus = Self {
            repository: plain_path(&repository.0),
            game_version,
            file_count,
            total_bytes,
        };
        if changed {
            Ok(SourceCorpusOutcome::Built(corpus))
        } else {
            Ok(SourceCorpusOutcome::Reused(corpus))
        }
    }

    /// Returns the root of Bohemia's script repository.
    pub fn bohemia_repository_root(&self) -> &Path {
        &self.repository
    }

    /// Returns the game version declared by the checked-out commit.
    pub fn identity(&self) -> &str {
        &self.game_version
    }

    /// Returns the number of tracked files in the scripts tree.
    pub const fn file_count(&self) -> NonZeroU64 {
        self.file_count
    }

    /// Returns the total size of the tracked script blobs in bytes.
    pub const fn total_bytes(&self) -> u64 {
        self.total_bytes
    }
}

impl SourceCorpusOutcome {
    pub const fn corpus(&self) -> &SourceCorpus {
        match self {
            Self::Built(corpus) | Self::Reused(corpus) => corpus,
        }
    }

    pub fn into_corpus(self) -> SourceCorpus {
        match self {
            Self::Built(corpus) | Self::Reused(corpus) => corpus,
        }
    }
}

impl ScriptRepository {
    fn refresh(&self) -> Result<bool, SourceCorpusErr> {
        if metadata(&self.0)?.is_none() {
            let mut command = git_command();
            command.args(["clone", "--origin", "origin", "--", REPOSITORY_REMOTE]);
            command.arg(plain_path(&self.0));
            run_git(&mut command, "clone the Bohemia repository")?;
            self.validate_worktree()?;
            return Ok(true);
        }
        self.validate_worktree()?;
        let remote = self.git(
            ["config", "--get", "remote.origin.url"],
            "read the Bohemia repository origin",
        )?;
        if remote != REPOSITORY_REMOTE {
            return Err(SourceCorpusErr::Invalid(format!(
                "repository origin is {remote:?}; expected {REPOSITORY_REMOTE:?}"
            )));
        }

        let before = self.git(
            ["rev-parse", "--verify", "HEAD"],
            "resolve the current commit",
        )?;
        self.git(
            ["fetch", "--prune", "origin"],
            "fetch the Bohemia repository",
        )?;
        let upstream = self.git(
            ["rev-parse", "--verify", GIT_UPSTREAM_REF],
            "resolve the upstream commit",
        )?;
        if before == upstream {
            return Ok(false);
        }
        self.git(
            ["merge", "--ff-only", &upstream],
            "fast-forward the Bohemia repository",
        )?;
        let after = self.git(
            ["rev-parse", "--verify", "HEAD"],
            "resolve the updated commit",
        )?;
        if after != upstream {
            return Err(SourceCorpusErr::Invalid(format!(
                "repository HEAD {after} differs from upstream {upstream}"
            )));
        }
        Ok(true)
    }

    fn validate_worktree(&self) -> Result<(), SourceCorpusErr> {
        let expected = canonical_directory(&self.0)?;
        let reported = self.git(
            ["rev-parse", "--show-toplevel"],
            "locate the Bohemia repository worktree",
        )?;
        let reported = Path::new(&reported);
        if !reported.is_absolute() || canonical_directory(reported)? != expected {
            return Err(SourceCorpusErr::Invalid(format!(
                "{} is not the root of the Bohemia repository",
                self.0.display()
            )));
        }
        let status = self.git(
            ["status", "--porcelain=v1", "--untracked-files=all"],
            "check the Bohemia repository working tree",
        )?;
        if !status.is_empty() {
            return Err(SourceCorpusErr::Invalid(format!(
                "repository at {} has working changes",
                self.0.display()
            )));
        }
        Ok(())
    }

    fn script_totals(&self) -> Result<(NonZeroU64, u64), SourceCorpusErr> {
        let inventory = self.git(
            [
                "ls-tree",
                "-r",
                "--format=%(objectmode) %(objectsize)",
                "HEAD",
                "--",
                "scripts",
            ],
            "enumerate tracked scripts",
        )?;
        let mut count = 0;
        let mut total_bytes = 0_u64;
        for entry in inventory.lines() {
            let Some((mode, size)) = entry.split_once(' ') else {
                return Err(SourceCorpusErr::Invalid(format!(
                    "invalid Git tree entry {entry:?}"
                )));
            };
            if !matches!(mode, "100644" | "100755") {
                continue;
            }
            let size = size
                .parse::<u64>()
                .map_err(|_| SourceCorpusErr::Invalid(format!("invalid Git blob size {size:?}")))?;
            total_bytes = total_bytes.checked_add(size).ok_or_else(|| {
                SourceCorpusErr::Invalid("tracked script size exceeds u64".to_owned())
            })?;
            count += 1;
        }
        let count = NonZeroU64::new(count).ok_or_else(|| {
            SourceCorpusErr::Invalid("Bohemia repository contains no tracked scripts".to_owned())
        })?;
        Ok((count, total_bytes))
    }

    fn git(
        &self,
        args: impl IntoIterator<Item = impl AsRef<OsStr>>,
        operation: &'static str,
    ) -> Result<String, SourceCorpusErr> {
        let path = plain_path(&self.0);
        let mut safe_directory = OsString::from("safe.directory=");
        safe_directory.push(&path);
        let mut command = git_command();
        command
            .arg("-c")
            .arg(safe_directory)
            .arg("-C")
            .arg(path)
            .args(args);
        run_git(&mut command, operation)
    }
}

fn metadata(path: &Path) -> Result<Option<fs::Metadata>, SourceCorpusErr> {
    match fs::symlink_metadata(path) {
        Ok(value) => Ok(Some(value)),
        Err(source) if source.kind() == io::ErrorKind::NotFound => Ok(None),
        Err(source) => Err(SourceCorpusErr::Io {
            operation: "inspect path",
            path: path.to_owned(),
            source,
        }),
    }
}

fn ensure_directory(path: &Path) -> Result<PathBuf, SourceCorpusErr> {
    fs::create_dir_all(path).map_err(|source| SourceCorpusErr::Io {
        operation: "create corpus directory",
        path: path.to_owned(),
        source,
    })?;
    canonical_directory(path)
}

fn canonical_directory(path: &Path) -> Result<PathBuf, SourceCorpusErr> {
    if !metadata(path)?.is_some_and(|value| value.is_dir() && !HostPath::is_reparse(&value)) {
        return Err(SourceCorpusErr::Invalid(format!(
            "{} must be a normal directory",
            path.display()
        )));
    }
    fs::canonicalize(path).map_err(|source| SourceCorpusErr::Io {
        operation: "resolve corpus directory",
        path: path.to_owned(),
        source,
    })
}

fn lock_corpus(path: &Path) -> Result<File, SourceCorpusErr> {
    if metadata(path)?.is_some_and(|value| !value.is_file() || HostPath::is_reparse(&value)) {
        return Err(SourceCorpusErr::Invalid(format!(
            "corpus lock {} must be a normal file",
            path.display()
        )));
    }
    let file = OpenOptions::new()
        .create(true)
        .truncate(false)
        .write(true)
        .open(path)
        .map_err(|source| SourceCorpusErr::Io {
            operation: "open corpus lock",
            path: path.to_owned(),
            source,
        })?;
    file.lock().map_err(|source| SourceCorpusErr::Io {
        operation: "acquire corpus lock",
        path: path.to_owned(),
        source,
    })?;
    Ok(file)
}

fn git_command() -> Command {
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

fn run_git(command: &mut Command, operation: &'static str) -> Result<String, SourceCorpusErr> {
    let output = command
        .output()
        .map_err(|source| SourceCorpusErr::GitCommand { operation, source })?;
    if !output.status.success() {
        return Err(SourceCorpusErr::Git {
            operation,
            detail: format!(
                "{}: {}",
                output.status,
                String::from_utf8_lossy(&output.stderr).trim()
            ),
        });
    }
    String::from_utf8(output.stdout)
        .map(|text| text.trim_end_matches(['\r', '\n']).to_owned())
        .map_err(|source| SourceCorpusErr::Git {
            operation,
            detail: format!("Git returned invalid UTF-8: {source}"),
        })
}

fn plain_path(path: &Path) -> PathBuf {
    if cfg!(windows) && path.to_str().is_some() {
        PathBuf::from(EnginePath::plain(path))
    } else {
        path.to_owned()
    }
}
