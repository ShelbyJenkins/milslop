//! Workbench client Particle Save As destination
//! =============================================
//!
//! The picker adds `.ptc` to a path relative to the active add-on. Keep the
//! entered path and the disk proof tied to one canonical path.

use std::{
    fs::{self, OpenOptions},
    io::{self, Read},
    num::NonZeroU32,
    path::{Path, PathBuf},
};

use enfusion_logistics::{launch::EnginePath, resource::ResourceRelativePath};
use sha2::{Digest, Sha256};
use thiserror::Error;

use super::super::AutoSave;
use crate::{
    uia::editors::ParticleEditor,
    workbench::workflows::resource_file::{
        SaveAccess, is_reparse, metadata_resource_name, native_object, picker_stem,
        resource_name_parts, sibling_layer,
    },
};

/// A destination could not be admitted or verified on disk.
#[derive(Debug, Error)]
pub enum DestinationErr {
    #[error("'{path}' is not a Windows-safe .ptc destination", path = EnginePath::plain(.path))]
    InvalidPath { path: PathBuf },

    #[error("'{project_id}' is not a valid Particle project label")]
    InvalidProjectId { project_id: String },

    #[error("the destination parent '{path}' is not a directory inside the project", path = EnginePath::plain(.path))]
    OutsideProject { path: PathBuf },

    #[error("the canonical destination parent changed at '{path}'", path = EnginePath::plain(.path))]
    ParentChanged { path: PathBuf },

    #[error("a file or companion already exists at '{path}'", path = EnginePath::plain(.path))]
    Occupied { path: PathBuf },

    #[error("the saved path '{path}' is not the expected regular file", path = EnginePath::plain(.path))]
    UnexpectedFile { path: PathBuf },

    #[error("could not inspect the destination path '{path}': {source}", path = EnginePath::plain(.path))]
    Io {
        path: PathBuf,
        #[source]
        source: io::Error,
    },
}

#[derive(Clone)]
pub struct Destination {
    parent: PathBuf,
    path: PathBuf,
    meta_path: PathBuf,
    layer_stem: String,
    relative_name: String,
    picker_filename: String,
    expected_clean_title: String,
}

impl Destination {
    pub fn resolve(
        root: &Path,
        project_id: &str,
        requested: &Path,
    ) -> Result<Self, DestinationErr> {
        let invalid = || DestinationErr::InvalidPath {
            path: requested.to_owned(),
        };
        let stem = picker_stem(requested, "ptc").ok_or_else(invalid)?;
        if project_id.contains(['/', '\\']) || ResourceRelativePath::new(project_id).is_err() {
            return Err(DestinationErr::InvalidProjectId {
                project_id: project_id.into(),
            });
        }

        let root = root
            .canonicalize()
            .map_err(|source| path_io(root, source))?;
        let absolute = root.join(requested);
        let raw_parent = absolute.parent().ok_or_else(invalid)?;
        let parent = raw_parent
            .canonicalize()
            .map_err(|source| path_io(raw_parent, source))?;
        if !parent.starts_with(&root) || !directory(&parent)? {
            return Err(DestinationErr::OutsideProject { path: parent });
        }

        let path = parent.join(format!("{stem}.ptc"));
        let relative = path.strip_prefix(&root).map_err(|_| invalid())?;
        let namespace = ResourceRelativePath::from_path(relative).map_err(|_| invalid())?;
        let relative_name = namespace.as_str().to_owned();
        let picker_filename = relative_name
            .strip_suffix(".ptc")
            .ok_or_else(invalid)?
            .replace('/', "\\");
        let expected_clean_title = format!(
            "{}{project_id}/{relative_name}",
            ParticleEditor::TITLE_PREFIX
        );
        Ok(Self {
            parent,
            meta_path: path.with_extension("ptc.meta"),
            path,
            layer_stem: stem.to_lowercase(),
            relative_name,
            picker_filename,
            expected_clean_title,
        })
    }

    /// A project-root path for an effect whose caller chose no destination.
    pub fn unsaved(root: &Path, project_id: &str) -> Result<Self, DestinationErr> {
        Self::resolve(root, project_id, Path::new(&AutoSave::Effect.filename(0)))
    }

    pub fn path(&self) -> &Path {
        &self.path
    }

    pub(super) fn picker_filename(&self) -> &str {
        &self.picker_filename
    }

    pub fn expected_clean_title(&self) -> &str {
        &self.expected_clean_title
    }

    pub(super) fn files_present(&self) -> Result<bool, DestinationErr> {
        self.verify_parent()?;
        for path in [&self.path, &self.meta_path] {
            match fs::symlink_metadata(path) {
                Ok(_) => return Ok(true),
                Err(error) if error.kind() == io::ErrorKind::NotFound => {}
                Err(source) => return Err(path_io(path, source)),
            }
        }
        Ok(false)
    }

    pub fn verify_available(&self) -> Result<(), DestinationErr> {
        self.verify_parent()?;
        require_absent(&self.path)?;
        require_absent(&self.meta_path)?;
        self.verify_no_layers()
    }

    pub fn verify_new_save_access(&self) -> Result<(), DestinationErr> {
        self.verify_available()?;
        SaveAccess::AddFile
            .check(&self.parent)
            .map_err(|source| path_io(&self.parent, source))
    }

    pub fn verify_bound_save_access(&self) -> Result<(), DestinationErr> {
        self.verify_parent()?;
        SaveAccess::WriteFile
            .check(&self.path)
            .map_err(|source| path_io(&self.path, source))
    }

    pub fn verify_no_layers(&self) -> Result<(), DestinationErr> {
        self.verify_parent()?;
        for entry in self
            .parent
            .read_dir()
            .map_err(|source| path_io(&self.parent, source))?
        {
            let entry = entry.map_err(|source| path_io(&self.parent, source))?;
            if sibling_layer(&entry.file_name(), &self.layer_stem) {
                require_absent(&entry.path())?;
            }
        }
        Ok(())
    }

    pub(super) fn saved(&self) -> Result<bool, DestinationErr> {
        self.saved_fingerprint().map(|value| value.is_some())
    }

    pub fn saved_fingerprint(&self) -> Result<Option<[[u8; 32]; 2]>, DestinationErr> {
        self.fingerprint_matching(None)
    }

    pub fn registered_fingerprint(
        &self,
        resource: &str,
    ) -> Result<Option<[[u8; 32]; 2]>, DestinationErr> {
        self.fingerprint_matching(Some(resource))
    }

    fn fingerprint_matching(
        &self,
        resource: Option<&str>,
    ) -> Result<Option<[[u8; 32]; 2]>, DestinationErr> {
        self.verify_parent()?;
        let (Some(effect), Some(meta)) = (read_saved(&self.path)?, read_saved(&self.meta_path)?)
        else {
            return Ok(None);
        };
        let Some(body) = native_object(&effect, "EffectDef") else {
            return Ok(None);
        };
        let mut fields = body.split_whitespace();
        let valid_version = matches!(
            (fields.next(), fields.next()),
            (Some("Version"), Some(version)) if version.parse::<NonZeroU32>().is_ok()
        );
        let valid_identity = metadata_resource_name(&meta)
            .filter(|name| resource.is_none_or(|resource| resource.eq_ignore_ascii_case(name)))
            .and_then(resource_name_parts)
            .is_some_and(|(_, relative)| relative == self.relative_name);
        Ok((valid_version && valid_identity).then(|| {
            [
                Sha256::digest(effect.as_bytes()).into(),
                Sha256::digest(meta.as_bytes()).into(),
            ]
        }))
    }

    fn verify_parent(&self) -> Result<(), DestinationErr> {
        if self
            .parent
            .canonicalize()
            .map_err(|source| path_io(&self.parent, source))?
            != self.parent
            || !directory(&self.parent)?
        {
            return Err(DestinationErr::ParentChanged {
                path: self.parent.clone(),
            });
        }
        Ok(())
    }
}

fn directory(path: &Path) -> Result<bool, DestinationErr> {
    let metadata = fs::symlink_metadata(path).map_err(|source| path_io(path, source))?;
    Ok(metadata.is_dir() && !is_reparse(&metadata))
}

fn require_absent(path: &Path) -> Result<(), DestinationErr> {
    match fs::symlink_metadata(path) {
        Err(source) if source.kind() == io::ErrorKind::NotFound => Ok(()),
        Err(source) => Err(path_io(path, source)),
        Ok(_) => Err(DestinationErr::Occupied {
            path: path.to_owned(),
        }),
    }
}

fn read_saved(path: &Path) -> Result<Option<String>, DestinationErr> {
    match read_regular(path) {
        Ok(text) => Ok(Some(text)),
        Err(DestinationErr::Io { source, .. })
            if source.kind() == io::ErrorKind::NotFound
                || source.kind() == io::ErrorKind::InvalidData
                || (cfg!(windows) && source.raw_os_error() == Some(32)) =>
        {
            Ok(None)
        } // ERROR_SHARING_VIOLATION
        Err(source) => Err(source),
    }
}

fn read_regular(path: &Path) -> Result<String, DestinationErr> {
    let at_path = |source| path_io(path, source);
    let unexpected = || DestinationErr::UnexpectedFile {
        path: path.to_owned(),
    };
    let before = fs::symlink_metadata(path).map_err(at_path)?;
    if !before.is_file() || is_reparse(&before) || path.canonicalize().map_err(at_path)? != path {
        return Err(unexpected());
    }
    let mut options = OpenOptions::new();
    options.read(true);
    #[cfg(windows)]
    {
        use std::os::windows::fs::OpenOptionsExt as _;
        const FILE_FLAG_OPEN_REPARSE_POINT: u32 = 0x0020_0000;
        // Inspect the final entry itself if it is replaced before open.
        options.custom_flags(FILE_FLAG_OPEN_REPARSE_POINT);
    }
    let mut file = options.open(path).map_err(at_path)?;
    let opened = file.metadata().map_err(at_path)?;
    if !opened.is_file() || is_reparse(&opened) {
        return Err(unexpected());
    }
    let mut text = String::new();
    file.read_to_string(&mut text).map_err(at_path)?;
    if path.canonicalize().map_err(at_path)? != path {
        return Err(unexpected());
    }
    Ok(text)
}

fn path_io(path: &Path, source: io::Error) -> DestinationErr {
    DestinationErr::Io {
        path: path.to_owned(),
        source,
    }
}
