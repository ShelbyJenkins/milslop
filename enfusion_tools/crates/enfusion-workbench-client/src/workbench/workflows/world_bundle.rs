//! Stable disk snapshots of a named world's discoverable files. The layouts
//! describe candidates on disk and do not establish the editor's dirty set.

use std::{
    collections::{BTreeMap, BTreeSet},
    ffi::OsStr,
    fs::{self, File, OpenOptions},
    io::{self, BufRead, BufReader},
    os::windows::fs::{MetadataExt, OpenOptionsExt},
    path::{Path, PathBuf},
    time::Instant,
};

use enfusion_logistics::{launch::EnginePath, pak::PakArchiveNamespace};
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use thiserror::Error;

use super::resource_file::{SaveAccess, is_reparse};

const FILE_SHARE_READ: u32 = 0x0001;
const FILE_SHARE_WRITE: u32 = 0x0002;
const FILE_FLAG_OPEN_REPARSE_POINT: u32 = 0x0020_0000;
const FILE_FLAG_BACKUP_SEMANTICS: u32 = 0x0200_0000;
/// What the closing prompt appends to the name of a layer it will delete.
const DELETED: &str = " (deleted)";

#[derive(Debug, Error)]
pub enum WorldBundleErr {
    #[error("the deadline elapsed while reading the World bundle")]
    Deadline,
    #[error("could not read World bundle entry '{path}': {source}", path = EnginePath::plain(.path))]
    Io {
        path: PathBuf,
        #[source]
        source: io::Error,
    },
    #[error("could not acquire save access to World bundle entry '{path}': {source}", path = EnginePath::plain(.path))]
    SaveAccess {
        path: PathBuf,
        #[source]
        source: io::Error,
    },
    #[error("World bundle entry '{path}' changed or could not be safely identified", path = EnginePath::plain(.path))]
    UnexpectedEntry { path: PathBuf },
    #[error("the World bundle observations refer to different worlds")]
    DifferentWorld,
    #[error("the World bundle changed after verification")]
    ChangedAfterVerification,
    #[error("an exact World write expectation requires at least one file")]
    EmptyExpectation,
    #[error("expected World file '{path}' is outside the exact bundle layout", path = EnginePath::plain(.path))]
    ExpectedOutsideBundle { path: PathBuf },
    #[error("expected World file '{path}' already has the predicted state", path = EnginePath::plain(.path))]
    ExpectedUnchanged { path: PathBuf },
    #[error("only a World layer or its sidecar can be expected to disappear: '{path}'", path = EnginePath::plain(.path))]
    UnsupportedRemoval { path: PathBuf },
    #[error("unplanned World bundle change at '{path}'", path = EnginePath::plain(.path))]
    UnexpectedChange { path: PathBuf },
    #[error("World layer file '{path}' was expected to be removed", path = EnginePath::plain(.path))]
    RemovalMismatch { path: PathBuf },
    #[error("the save did not write World file '{path}'", path = EnginePath::plain(.path))]
    NotRewritten { path: PathBuf },
    #[error(
        "the World Editor's closing prompt lists '{row}', which is not a file of the open World"
    )]
    UnknownAnnouncement { row: String },
    #[error("the World Editor's closing prompt does not list the open World")]
    UnannouncedWorld,
}

/// A change the World Editor announced for a file in the named World's bundle.
#[derive(Clone, Copy, Debug, Deserialize, Eq, PartialEq, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum WorldFileChange {
    Remove,
    /// A write, with the file's last write time before the save. A new
    /// file has none.
    Rewrite(Option<u64>),
}

impl WorldFileChange {
    /// Whether the file at `path` shows this change from `before` to `after`.
    fn shown(&self, path: &Path, before: Option<&[u8; 32]>, after: Option<&[u8; 32]>) -> bool {
        match self {
            Self::Remove => after.is_none(),
            // Workbench rewrites a saved file even when its bytes stay the same.
            Self::Rewrite(written) => {
                after.is_some()
                    && (before != after
                        || last_write_time(path).is_ok_and(|now| Some(now) != *written))
            }
        }
    }
}

/// The changes a World save should make, to exactly these files.
#[derive(Debug)]
pub struct ExpectedWorldFiles(BTreeMap<PathBuf, WorldFileChange>);

impl ExpectedWorldFiles {
    /// Writes and layer removals, keyed by paths relative to the named World's parent.
    pub fn from_changes(files: BTreeMap<PathBuf, WorldFileChange>) -> Result<Self, WorldBundleErr> {
        if files.is_empty() {
            return Err(WorldBundleErr::EmptyExpectation);
        }
        let mut normalized = BTreeMap::new();
        for (path, digest) in files {
            let relative = PakArchiveNamespace::from_path(&path)
                .map_err(|_| WorldBundleErr::ExpectedOutsideBundle { path: path.clone() })?;
            if normalized
                .insert(relative.as_path().to_owned(), digest)
                .is_some()
            {
                return Err(unexpected(&path));
            }
        }
        Ok(Self(normalized))
    }
}

/// Comparison with the disk observations stored before a pending World save.
#[derive(Clone, Copy, Debug, Eq, PartialEq, Serialize)]
#[serde(rename_all = "snake_case")]
pub enum WorldSaveFiles {
    Unrecorded,
    Unchanged,
    MatchingBundle,
    Diverged,
}

#[derive(Debug, Deserialize, Eq, PartialEq, Serialize)]
pub struct WorldSaveEvidence {
    before: BTreeMap<PathBuf, [u8; 32]>,
    expected: BTreeMap<PathBuf, WorldFileChange>,
}

impl WorldSaveEvidence {
    pub fn inspect(
        &self,
        canonical_world: &Path,
        deadline: Instant,
    ) -> Result<WorldSaveFiles, WorldBundleErr> {
        let layout = WorldLayout::new(canonical_world)?;
        if !self.before.contains_key(Path::new(layout.world_name))
            || self
                .before
                .keys()
                .any(|path| PakArchiveNamespace::from_path(path).is_err() || !layout.contains(path))
        {
            return Err(unexpected(canonical_world));
        }
        let before = WorldBundle {
            world: canonical_world.to_owned(),
            files: self
                .before
                .iter()
                .map(|(relative, digest)| (layout.parent.join(relative), *digest))
                .collect(),
        };
        let expected = ExpectedWorldFiles::from_changes(self.expected.clone())?;
        before.validate_expected_files(&expected)?;
        let after = WorldBundle::capture(canonical_world, deadline)?;
        match before.verify_expected_files(&after, &expected) {
            Ok(()) => Ok(WorldSaveFiles::MatchingBundle),
            Err(_) if before == after => Ok(WorldSaveFiles::Unchanged),
            Err(
                WorldBundleErr::UnexpectedChange { .. }
                | WorldBundleErr::RemovalMismatch { .. }
                | WorldBundleErr::NotRewritten { .. },
            ) => Ok(WorldSaveFiles::Diverged),
            Err(err) => Err(err),
        }
    }
}

#[derive(Debug, Eq, PartialEq)]
pub(super) struct WorldBundle {
    world: PathBuf,
    files: BTreeMap<PathBuf, [u8; 32]>,
}

impl WorldBundle {
    pub fn world_path(&self) -> &Path {
        &self.world
    }

    pub fn files(&self) -> impl Iterator<Item = &Path> {
        self.files.keys().map(PathBuf::as_path)
    }

    pub fn contains(&self, file: &Path) -> bool {
        self.files.contains_key(file)
    }

    /// The changes the World Editor's closing prompt announces for its next
    /// save. Each row is a name and a `$project:path`. `held` are the
    /// editor's paths for the layers it still holds.
    pub fn announced(
        &self,
        project: &str,
        rows: &[(String, String)],
        held: &[String],
    ) -> Result<ExpectedWorldFiles, WorldBundleErr> {
        let layout = WorldLayout::new(&self.world)?;
        let prefix = format!("${project}:");
        let unknown = |row: &str| WorldBundleErr::UnknownAnnouncement { row: row.into() };
        let shown = |row: &str| {
            row.strip_prefix(&prefix)
                .and_then(|path| PakArchiveNamespace::new(path).ok())
                .ok_or_else(|| unknown(row))
        };
        let existing = |path: &Path| {
            self.files
                .keys()
                .find(|file| file.as_os_str().eq_ignore_ascii_case(path.as_os_str()))
        };
        // The World's own row locates the project root.
        let mut root = None;
        for (_, row) in rows {
            let relative = shown(row)?;
            let depth = relative.as_path().components().count();
            if let Some(base) = self.world.ancestors().nth(depth)
                && existing(&base.join(relative.as_path())) == Some(&self.world)
            {
                root = Some(base);
            }
        }
        let root = root.ok_or(WorldBundleErr::UnannouncedWorld)?;
        let mut changes = BTreeMap::new();
        for (name, row) in rows {
            let path = root.join(shown(row)?.as_path());
            let extension = path
                .extension()
                .and_then(OsStr::to_str)
                .map(str::to_ascii_lowercase);
            let (file, change) = match (name.strip_suffix(DELETED), extension.as_deref()) {
                // The prompt drops a deleted layer's folder, so its file is one
                // with that name whose layer the editor no longer holds. A
                // layer that was never saved has no file.
                (Some(_), Some("layer")) => {
                    for file in self.files.keys() {
                        let named = file
                            .file_name()
                            .zip(path.file_name())
                            .is_some_and(|(file, shown)| file.eq_ignore_ascii_case(shown));
                        let gone = |layer: String| {
                            !held.iter().any(|held| held.eq_ignore_ascii_case(&layer))
                        };
                        if named && layout.layer_path(file).is_some_and(gone) {
                            let relative =
                                file.strip_prefix(layout.parent).map_err(|_| unknown(row))?;
                            changes.insert(relative.to_owned(), WorldFileChange::Remove);
                        }
                    }
                    continue;
                }
                (None, Some("ent" | "layer")) => match existing(&path) {
                    Some(file) => (
                        file.clone(),
                        WorldFileChange::Rewrite(Some(last_write_time(file)?)),
                    ),
                    None => (path, WorldFileChange::Rewrite(None)),
                },
                // A folder of layers.
                (None, None) => continue,
                _ => return Err(unknown(row)),
            };
            let relative = file.strip_prefix(layout.parent).map_err(|_| unknown(row))?;
            changes.insert(relative.to_owned(), change);
        }
        ExpectedWorldFiles::from_changes(changes)
    }

    pub fn capture(world: &Path, deadline: Instant) -> Result<Self, WorldBundleErr> {
        let layout = WorldLayout::new(world)?;
        let mut directories = BTreeMap::new();
        let ancestors: Vec<_> = layout.parent.ancestors().collect();
        for directory in ancestors.into_iter().rev() {
            pin_directory(
                &mut directories,
                directory,
                FILE_SHARE_READ | FILE_SHARE_WRITE,
                deadline,
            )?;
        }

        let candidates = layout.candidates(&mut directories, deadline)?;
        let mut files = BTreeMap::new();
        let mut handles = Vec::new();
        for path in &candidates {
            let (digest, file) = snapshot_file(path, deadline)?;
            files.insert(path.clone(), digest);
            handles.push(file);
        }
        if layout.candidates(&mut directories, deadline)? != candidates {
            return Err(unexpected(layout.parent));
        }
        ensure_time(deadline)?;
        drop(handles);
        Ok(Self {
            world: world.into(),
            files,
        })
    }

    pub fn changed_files(&self, after: &Self) -> Result<Vec<PathBuf>, WorldBundleErr> {
        if self.world != after.world {
            return Err(WorldBundleErr::DifferentWorld);
        }
        let candidates: BTreeSet<_> = self.files.keys().chain(after.files.keys()).collect();
        Ok(candidates
            .into_iter()
            .filter(|path| self.files.get(*path) != after.files.get(*path))
            .cloned()
            .collect())
    }

    pub fn verify_current(&self, deadline: Instant) -> Result<(), WorldBundleErr> {
        if *self != Self::capture(&self.world, deadline)? {
            return Err(WorldBundleErr::ChangedAfterVerification);
        }
        Ok(())
    }

    pub fn save_evidence(
        &self,
        expected: &ExpectedWorldFiles,
    ) -> Result<WorldSaveEvidence, WorldBundleErr> {
        let parent = self.world.parent().ok_or_else(|| unexpected(&self.world))?;
        let before = self
            .files
            .iter()
            .map(|(path, digest)| {
                let relative = path.strip_prefix(parent).map_err(|_| unexpected(path))?;
                Ok((relative.to_owned(), *digest))
            })
            .collect::<Result<_, WorldBundleErr>>()?;
        Ok(WorldSaveEvidence {
            before,
            expected: expected.0.clone(),
        })
    }

    pub fn validate_expected_files(
        &self,
        expected: &ExpectedWorldFiles,
    ) -> Result<(), WorldBundleErr> {
        let layout = WorldLayout::new(&self.world)?;
        for (relative, change) in &expected.0 {
            let path = layout.parent.join(relative);
            if !layout.contains(relative) {
                return Err(WorldBundleErr::ExpectedOutsideBundle { path });
            }
            if *change == WorldFileChange::Remove
                && !relative
                    .file_name()
                    .and_then(|name| name.to_str())
                    .is_some_and(layer_file)
            {
                return Err(WorldBundleErr::UnsupportedRemoval { path });
            }
            if *change == WorldFileChange::Remove && !self.files.contains_key(&path) {
                return Err(WorldBundleErr::ExpectedUnchanged { path });
            }
        }
        Ok(())
    }

    pub fn verify_save_access(
        &self,
        expected: &ExpectedWorldFiles,
        deadline: Instant,
    ) -> Result<(), WorldBundleErr> {
        self.validate_expected_files(expected)?;
        let parent = self.world.parent().ok_or_else(|| unexpected(&self.world))?;
        for (relative, change) in &expected.0 {
            ensure_time(deadline)?;
            let path = parent.join(relative);
            if self.files.contains_key(&path) {
                let access = match change {
                    WorldFileChange::Rewrite(_) => SaveAccess::WriteFile,
                    WorldFileChange::Remove => SaveAccess::RemoveFile,
                };
                check_save_access(&path, access)?;
            } else {
                match fs::symlink_metadata(&path) {
                    Ok(_) => return Err(unexpected(&path)),
                    Err(error) if error.kind() == io::ErrorKind::NotFound => (),
                    Err(source) => return Err(at_path(&path, source)),
                }
                check_creation_access(&path, parent, deadline)?;
            }
        }
        Ok(())
    }

    pub fn verify_expected_files(
        &self,
        after: &Self,
        expected: &ExpectedWorldFiles,
    ) -> Result<(), WorldBundleErr> {
        self.validate_expected_files(expected)?;
        let changes = self.changed_files(after)?;
        let parent = self.world.parent().ok_or_else(|| unexpected(&self.world))?;
        for path in changes {
            if !path
                .strip_prefix(parent)
                .is_ok_and(|relative| expected.0.contains_key(relative))
            {
                return Err(WorldBundleErr::UnexpectedChange { path });
            }
        }
        for (relative, change) in &expected.0 {
            let path = parent.join(relative);
            if !change.shown(&path, self.files.get(&path), after.files.get(&path)) {
                return Err(match change {
                    WorldFileChange::Remove => WorldBundleErr::RemovalMismatch { path },
                    WorldFileChange::Rewrite(_) => WorldBundleErr::NotRewritten { path },
                });
            }
        }
        Ok(())
    }
}

fn check_creation_access(
    path: &Path,
    world_parent: &Path,
    deadline: Instant,
) -> Result<(), WorldBundleErr> {
    let mut directory = path.parent().ok_or_else(|| unexpected(path))?;
    let mut access = SaveAccess::AddFile;
    loop {
        ensure_time(deadline)?;
        if !directory.starts_with(world_parent) {
            return Err(unexpected(directory));
        }
        match fs::symlink_metadata(directory) {
            Ok(_) => return check_save_access(directory, access),
            Err(error) if error.kind() == io::ErrorKind::NotFound => {
                directory = directory.parent().ok_or_else(|| unexpected(directory))?;
                access = SaveAccess::AddDirectory;
            }
            Err(source) => return Err(at_path(directory, source)),
        }
    }
}

fn check_save_access(path: &Path, access: SaveAccess) -> Result<(), WorldBundleErr> {
    access
        .check(path)
        .map_err(|source| WorldBundleErr::SaveAccess {
            path: path.into(),
            source,
        })
}

struct WorldLayout<'a> {
    world: &'a Path,
    parent: &'a Path,
    world_name: &'a str,
    world_meta_name: String,
    layer_prefix: String,
    layer_directory: String,
}

impl<'a> WorldLayout<'a> {
    fn new(world: &'a Path) -> Result<Self, WorldBundleErr> {
        if !world.is_absolute()
            || !world
                .extension()
                .is_some_and(|ext| ext.eq_ignore_ascii_case("ent"))
        {
            return Err(unexpected(world));
        }
        let parent = world.parent().ok_or_else(|| unexpected(world))?;
        let world_name = world
            .file_name()
            .and_then(|name| name.to_str())
            .ok_or_else(|| unexpected(world))?;
        let stem = world
            .file_stem()
            .and_then(|name| name.to_str())
            .ok_or_else(|| unexpected(world))?;
        Ok(Self {
            world,
            parent,
            world_name,
            world_meta_name: format!("{world_name}.meta"),
            layer_prefix: format!("{}_", stem.to_ascii_lowercase()),
            layer_directory: format!("{stem}_Layers"),
        })
    }

    fn contains(&self, relative: &Path) -> bool {
        let Some(name) = relative.file_name().and_then(|name| name.to_str()) else {
            return false;
        };
        if relative == Path::new(name) {
            return name == self.world_name
                || name.eq_ignore_ascii_case(&self.world_meta_name)
                || self.sibling_layer(name);
        }
        relative.components().next().is_some_and(|first| {
            first
                .as_os_str()
                .eq_ignore_ascii_case(&self.layer_directory)
        }) && layer_file(name)
    }

    fn sibling_layer(&self, name: &str) -> bool {
        layer_file(name) && name.to_ascii_lowercase().starts_with(&self.layer_prefix)
    }

    /// The editor's path for the layer stored in `file`: its folders and
    /// name, joined by `/`.
    fn layer_path(&self, file: &Path) -> Option<String> {
        let mut parts = file
            .strip_prefix(self.parent)
            .ok()?
            .components()
            .map(|part| part.as_os_str().to_str())
            .collect::<Option<Vec<_>>>()?;
        let name = Path::new(parts.pop()?).file_stem()?.to_str()?;
        match parts.split_first() {
            None => name.get(self.layer_prefix.len()..).map(str::to_owned),
            Some((directory, folders)) if directory.eq_ignore_ascii_case(&self.layer_directory) => {
                Some(
                    folders
                        .iter()
                        .chain([&name])
                        .copied()
                        .collect::<Vec<_>>()
                        .join("/"),
                )
            }
            Some(_) => None,
        }
    }

    fn candidates(
        &self,
        directories: &mut BTreeMap<PathBuf, File>,
        deadline: Instant,
    ) -> Result<BTreeSet<PathBuf>, WorldBundleErr> {
        let mut paths = BTreeSet::from([self.world.to_owned()]);
        let mut nested = Vec::new();
        for entry in fs::read_dir(self.parent).map_err(|source| at_path(self.parent, source))? {
            ensure_time(deadline)?;
            let entry = entry.map_err(|source| at_path(self.parent, source))?;
            let name = entry.file_name();
            let Some(name) = name.to_str() else {
                continue;
            };
            if name.eq_ignore_ascii_case(&self.layer_directory) {
                nested.push(entry.path());
            } else if name.eq_ignore_ascii_case(&self.world_meta_name) || self.sibling_layer(name) {
                paths.insert(entry.path());
            }
        }
        while let Some(directory) = nested.pop() {
            pin_directory(directories, &directory, FILE_SHARE_READ, deadline)?;
            for entry in fs::read_dir(&directory).map_err(|source| at_path(&directory, source))? {
                ensure_time(deadline)?;
                let entry = entry.map_err(|source| at_path(&directory, source))?;
                let path = entry.path();
                let metadata =
                    fs::symlink_metadata(&path).map_err(|source| at_path(&path, source))?;
                if is_reparse(&metadata) {
                    return Err(unexpected(&path));
                }
                if metadata.is_dir() {
                    nested.push(path);
                } else if entry.file_name().to_str().is_some_and(layer_file) {
                    paths.insert(path);
                }
            }
        }
        Ok(paths)
    }
}

fn pin_directory(
    directories: &mut BTreeMap<PathBuf, File>,
    path: &Path,
    share_mode: u32,
    deadline: Instant,
) -> Result<(), WorldBundleErr> {
    ensure_time(deadline)?;
    if directories.contains_key(path) {
        return Ok(());
    }
    let handle = OpenOptions::new()
        .read(true)
        .share_mode(share_mode)
        .custom_flags(FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS)
        .open(path)
        .map_err(|source| at_path(path, source))?;
    let metadata = handle.metadata().map_err(|source| at_path(path, source))?;
    if !metadata.is_dir() || is_reparse(&metadata) || !canonical_spelling(path)? {
        return Err(unexpected(path));
    }
    directories.insert(path.to_owned(), handle);
    Ok(())
}

fn snapshot_file(path: &Path, deadline: Instant) -> Result<([u8; 32], File), WorldBundleErr> {
    ensure_time(deadline)?;
    let file = OpenOptions::new()
        .read(true)
        .share_mode(FILE_SHARE_READ)
        .custom_flags(FILE_FLAG_OPEN_REPARSE_POINT)
        .open(path)
        .map_err(|source| at_path(path, source))?;
    let before = file.metadata().map_err(|source| at_path(path, source))?;
    if !before.is_file() || is_reparse(&before) || !canonical_spelling(path)? {
        return Err(unexpected(path));
    }
    let mut hash = Sha256::new();
    let mut reader = BufReader::new(&file);
    loop {
        ensure_time(deadline)?;
        let bytes = reader.fill_buf().map_err(|source| at_path(path, source))?;
        if bytes.is_empty() {
            break;
        }
        let read = bytes.len();
        hash.update(bytes);
        reader.consume(read);
    }
    let after = file.metadata().map_err(|source| at_path(path, source))?;
    if before.len() != after.len()
        || before.creation_time() != after.creation_time()
        || before.last_write_time() != after.last_write_time()
        || !canonical_spelling(path)?
    {
        return Err(unexpected(path));
    }
    Ok((hash.finalize().into(), file))
}

fn last_write_time(path: &Path) -> Result<u64, WorldBundleErr> {
    fs::metadata(path)
        .map(|metadata| metadata.last_write_time())
        .map_err(|source| at_path(path, source))
}

fn layer_file(name: &str) -> bool {
    let path = Path::new(name);
    path.extension().is_some_and(|extension| {
        extension.eq_ignore_ascii_case("layer")
            || (extension.eq_ignore_ascii_case("meta")
                && path.file_stem().is_some_and(|stem| {
                    Path::new(stem)
                        .extension()
                        .is_some_and(|extension| extension.eq_ignore_ascii_case("layer"))
                }))
    })
}

fn canonical_spelling(path: &Path) -> Result<bool, WorldBundleErr> {
    Ok(path
        .canonicalize()
        .map_err(|source| at_path(path, source))?
        == path)
}

fn ensure_time(deadline: Instant) -> Result<(), WorldBundleErr> {
    if Instant::now() >= deadline {
        return Err(WorldBundleErr::Deadline);
    }
    Ok(())
}

fn at_path(path: &Path, source: io::Error) -> WorldBundleErr {
    WorldBundleErr::Io {
        path: path.into(),
        source,
    }
}

fn unexpected(path: &Path) -> WorldBundleErr {
    WorldBundleErr::UnexpectedEntry { path: path.into() }
}
