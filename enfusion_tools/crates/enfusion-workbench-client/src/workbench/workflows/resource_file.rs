//! enfusion-workbench-client - Resource file evidence
//! =================================================
//!
//! Verify native object framing and extract identities from loose metadata.

use std::{
    ffi::OsStr,
    fs::{Metadata, OpenOptions},
    io,
    os::windows::fs::{MetadataExt, OpenOptionsExt},
    path::{Component, Path},
};

use enfusion_logistics::launch::{EnginePath, arguments::path::LaunchPath};
pub use enfusion_logistics::resource::{
    metadata_resource_name, native_object, resource_name_parts,
};

/// The filename before the suffix that the native save picker supplies.
pub fn picker_stem<'a>(requested: &'a Path, extension: &str) -> Option<&'a str> {
    if requested.to_str()?.ends_with(['/', '\\'])
        || requested.components().any(|component| {
            matches!(component, Component::ParentDir)
                || (!requested.is_absolute() && !matches!(component, Component::Normal(_)))
        })
        || !requested.extension()?.eq_ignore_ascii_case(extension)
    {
        return None;
    }
    LaunchPath::parse_windows("save destination", EnginePath::plain(requested)).ok()?;
    let stem = requested.file_stem()?.to_str()?;
    if matches!(stem, "." | "..") {
        return None;
    }
    LaunchPath::parse_windows("picker filename", stem).ok()?;
    Some(stem)
}

pub enum SaveAccess {
    WriteFile,
    RemoveFile,
    AddFile,
    AddDirectory,
}

impl SaveAccess {
    pub fn check(self, path: &Path) -> io::Result<()> {
        const FILE_SHARE_ALL: u32 = 0x0007;
        const FILE_WRITE_DATA: u32 = 0x0002;
        const FILE_ADD_FILE: u32 = 0x0002;
        const FILE_ADD_SUBDIRECTORY: u32 = 0x0004;
        const FILE_READ_ATTRIBUTES: u32 = 0x0080;
        const DELETE: u32 = 0x0001_0000;
        const FILE_FLAG_OPEN_REPARSE_POINT: u32 = 0x0020_0000;
        const FILE_FLAG_BACKUP_SEMANTICS: u32 = 0x0200_0000;
        let access = match self {
            Self::WriteFile => FILE_WRITE_DATA,
            Self::RemoveFile => DELETE,
            Self::AddFile => FILE_ADD_FILE,
            Self::AddDirectory => FILE_ADD_SUBDIRECTORY,
        };
        let directory = matches!(self, Self::AddFile | Self::AddDirectory);
        let flags = FILE_FLAG_OPEN_REPARSE_POINT
            | if directory {
                FILE_FLAG_BACKUP_SEMANTICS
            } else {
                0
            };
        let handle = OpenOptions::new()
            .access_mode(access | FILE_READ_ATTRIBUTES)
            .share_mode(FILE_SHARE_ALL)
            .custom_flags(flags)
            .open(path)?;
        let metadata = handle.metadata()?;
        if is_reparse(&metadata)
            || (directory && !metadata.is_dir())
            || (!directory && !metadata.is_file())
            || path.canonicalize()? != path
        {
            return Err(io::Error::new(
                io::ErrorKind::InvalidData,
                "the path changed or no longer identifies the expected file or directory",
            ));
        }
        if !directory && metadata.permissions().readonly() {
            return Err(io::Error::new(
                io::ErrorKind::PermissionDenied,
                "read-only file",
            ));
        }
        Ok(())
    }
}

pub fn is_reparse(metadata: &Metadata) -> bool {
    const FILE_ATTRIBUTE_REPARSE_POINT: u32 = 0x400;
    metadata.file_attributes() & FILE_ATTRIBUTE_REPARSE_POINT != 0
}

pub fn sibling_layer(name: &OsStr, lower_stem: &str) -> bool {
    let name = name.to_string_lossy().to_lowercase();
    name.strip_suffix(".layer")
        .or_else(|| name.strip_suffix(".layer.meta"))
        .and_then(|stem| stem.strip_prefix(lower_stem))
        .is_some_and(|suffix| suffix.is_empty() || suffix.starts_with('_'))
}
