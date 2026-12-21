//! Project-root auto-save names and removal after their editor has closed.

use std::{
    ffi::OsString,
    fs::{self, File, OpenOptions},
    io,
    os::windows::{fs::OpenOptionsExt, io::AsRawHandle},
    path::Path,
    time::{SystemTime, UNIX_EPOCH},
};

use enfusion_logistics::launch::EnginePath;
use windows_sys::Win32::Storage::FileSystem::{
    DELETE, FILE_DISPOSITION_INFO, FILE_FLAG_BACKUP_SEMANTICS, FILE_FLAG_OPEN_REPARSE_POINT,
    FILE_GENERIC_READ, FILE_SHARE_READ, FileDispositionInfo, SetFileInformationByHandle,
};

use super::resource_file::{
    is_reparse, metadata_resource_name, resource_name_parts, sibling_layer,
};

#[derive(Clone, Copy, PartialEq, Eq)]
pub enum AutoSave {
    Effect,
    Tree,
    World,
}

impl AutoSave {
    pub const ALL: [Self; 3] = [Self::Effect, Self::Tree, Self::World];

    const fn pattern(self) -> (&'static str, &'static str) {
        match self {
            Self::Effect => ("UnsavedEffect_", ".ptc"),
            Self::Tree => ("UnsavedTree_", ".bt"),
            Self::World => ("UnsavedWorld_", ".ent"),
        }
    }

    pub fn filename(self, ordinal: u64) -> String {
        let seconds = SystemTime::now()
            .duration_since(UNIX_EPOCH)
            .map_or(0, |elapsed| elapsed.as_secs())
            .saturating_add(ordinal);
        let (prefix, suffix) = self.pattern();
        format!("{prefix}{seconds}{suffix}")
    }

    fn matches(self, name: &str) -> bool {
        let (prefix, suffix) = self.pattern();
        name.strip_prefix(prefix)
            .and_then(|rest| rest.strip_suffix(suffix))
            .is_some_and(|digits| !digits.is_empty() && digits.bytes().all(|b| b.is_ascii_digit()))
    }

    pub fn remove_empty(root: &Path, kinds: &[Self]) -> Vec<String> {
        let Ok(names) = fs::read_dir(root).and_then(|entries| {
            entries
                .map(|e| e.map(|e| e.file_name()))
                .collect::<io::Result<Vec<_>>>()
        }) else {
            return Vec::new();
        };
        let mut removed = Vec::new();
        for name in &names {
            let Some(name) = name.to_str() else { continue };
            let Some(kind) = kinds.iter().find(|kind| kind.matches(name)) else {
                continue;
            };
            let path = root.join(name);
            if kind.remove(&path, name, &names).is_some() {
                removed.push(EnginePath::plain(&path));
            }
        }
        removed.sort_unstable();
        removed
    }

    fn remove(self, path: &Path, name: &str, siblings: &[OsString]) -> Option<()> {
        let stem = path.file_stem()?.to_str()?;
        let lower_stem = stem.to_ascii_lowercase();
        if self != Self::Tree
            && siblings
                .iter()
                .any(|entry| sibling_layer(entry, &lower_stem))
        {
            return None;
        }
        let main = open_entry(path).ok()?;
        let text = io::read_to_string(&main).ok()?;
        let mut layers = Vec::new();
        match self {
            Self::Effect => text
                .lines()
                .eq(include_str!("../../primitives/files/collection/default.ptc").lines())
                .then_some(())?,
            Self::Tree => {
                let tree = format!(
                    "BehaviorTree {{ Name \"{name}\" Nodes {{ RootNode Root {{ Name \"Root\" EditorPos -48 -48 }} }} }}"
                );
                text.split_ascii_whitespace()
                    .eq(tree.split_ascii_whitespace())
                    .then_some(())?;
            }
            Self::World => {
                if !text.trim().is_empty() {
                    return None;
                }
                let folder = path.with_file_name(format!("{stem}_Layers"));
                match open_entry(&folder) {
                    Ok(dir) => {
                        for entry in fs::read_dir(&folder).ok()? {
                            let entry = entry.ok()?;
                            if entry.file_name() != "default.layer" {
                                return None;
                            }
                            let layer = open_entry(&entry.path()).ok()?;
                            let text = io::read_to_string(&layer).ok()?;
                            let tokens: Vec<_> = text.split_ascii_whitespace().collect();
                            // A new World holds one World entity. Deleting it leaves no byte.
                            match tokens.as_slice() {
                                [] => (),
                                [
                                    "GenericWorldEntity",
                                    "world",
                                    "{",
                                    "BSP",
                                    tree @ ..,
                                    "blockSize",
                                    "100",
                                    "1500",
                                    "100",
                                    "}",
                                ] if tree.iter().all(|node| node.parse::<i32>().is_ok()) => (),
                                _ => return None,
                            }
                            layers.push(layer);
                        }
                        layers.push(dir);
                    }
                    Err(e) if e.kind() == io::ErrorKind::NotFound => (),
                    Err(_) => return None,
                }
            }
        }

        let meta = match open_entry(&path.with_file_name(format!("{name}.meta"))) {
            Ok(meta) => {
                let text = io::read_to_string(&meta).ok()?;
                let (_, resource) = resource_name_parts(metadata_resource_name(&text)?)?;
                if resource != name {
                    return None;
                }
                Some(meta)
            }
            Err(e) if e.kind() == io::ErrorKind::NotFound => None,
            Err(_) => return None,
        };
        // All members have been checked and are held against writes and renames.
        // Remove children before directories. Leave the main file for a retry on failure.
        for file in layers.into_iter().chain(meta).chain([main]) {
            let disposition = FILE_DISPOSITION_INFO { DeleteFile: true };
            // SAFETY: file owns a live DELETE handle. The pointer and size describe
            // the initialized FILE_DISPOSITION_INFO for this synchronous call.
            if unsafe {
                SetFileInformationByHandle(
                    file.as_raw_handle(),
                    FileDispositionInfo,
                    (&raw const disposition).cast(),
                    u32::try_from(size_of_val(&disposition)).ok()?,
                )
            } == 0
            {
                return None;
            }
        }
        Some(())
    }
}

fn open_entry(path: &Path) -> io::Result<File> {
    let file = OpenOptions::new()
        .access_mode(FILE_GENERIC_READ | DELETE)
        .share_mode(FILE_SHARE_READ)
        .custom_flags(FILE_FLAG_OPEN_REPARSE_POINT | FILE_FLAG_BACKUP_SEMANTICS)
        .open(path)?;
    let meta = file.metadata()?;
    if is_reparse(&meta) || meta.permissions().readonly() {
        return Err(io::ErrorKind::InvalidData.into());
    }
    Ok(file)
}
