//! Native object framing and loose resource identities.

use std::path::{Component, Path, PathBuf};

use thiserror::Error;

use crate::host_path::HostPath;

/// A resource path relative to its project, with portable file names.
#[derive(Clone, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct ResourceRelativePath {
    slash_path: String,
    host_path: PathBuf,
}

#[derive(Clone, Copy, Debug, Eq, Error, PartialEq)]
#[error("expected a project-relative resource path with valid file names")]
pub struct ResourceRelativePathErr;

impl ResourceRelativePath {
    pub fn new(path: impl Into<String>) -> Result<Self, ResourceRelativePathErr> {
        let slash_path = path.into();
        let mut host_path = PathBuf::new();
        for component in slash_path.split('/') {
            if matches!(component, "" | "." | "..")
                || HostPath::validate_windows_component(component).is_err()
            {
                return Err(ResourceRelativePathErr);
            }
            host_path.push(component);
        }
        Ok(Self {
            slash_path,
            host_path,
        })
    }

    pub fn from_path(path: &Path) -> Result<Self, ResourceRelativePathErr> {
        let mut components = Vec::new();
        for component in path.components() {
            let Component::Normal(name) = component else {
                return Err(ResourceRelativePathErr);
            };
            components.push(name.to_str().ok_or(ResourceRelativePathErr)?);
        }
        Self::new(components.join("/"))
    }

    #[must_use]
    pub fn as_str(&self) -> &str {
        &self.slash_path
    }

    #[must_use]
    pub fn as_path(&self) -> &Path {
        &self.host_path
    }
}

#[must_use]
pub fn native_object<'text>(text: &'text str, class: &str) -> Option<&'text str> {
    let body = text
        .trim_start_matches('\u{feff}')
        .trim()
        .strip_prefix(class)?
        .trim_start()
        .strip_prefix('{')?
        .strip_suffix('}')?
        .trim();
    let (mut nested, mut quoted, mut escaped) = (0usize, false, false);
    for character in body.chars() {
        match character {
            _ if escaped => escaped = false,
            '\\' if quoted => escaped = true,
            '"' => quoted = !quoted,
            '{' if !quoted => nested = nested.checked_add(1)?,
            '}' if !quoted => nested = nested.checked_sub(1)?,
            _ => {}
        }
    }
    (nested == 0 && !quoted && !body.is_empty()).then_some(body)
}

pub fn metadata_resource_name(text: &str) -> Option<&str> {
    let body = native_object(text, "MetaFileClass")?;
    let (field, value) = body.split_once(char::is_whitespace)?;
    if field != "Name" {
        return None;
    }
    let (name, _) = value.trim_start().strip_prefix('"')?.split_once('"')?;
    Some(name)
}

#[must_use]
pub fn resource_name_parts(name: &str) -> Option<(&str, &str)> {
    let (guid, path) = name.strip_prefix('{')?.split_once('}')?;
    (guid.len() == 16
        && guid != "0000000000000000"
        && guid.bytes().all(|digit| digit.is_ascii_hexdigit()))
    .then_some((guid, path))
}
