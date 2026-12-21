//! enfusion-logistics - PAK paths
//! ==============================
//!
//! Validates exact PAK virtual paths and archive namespaces, then translates
//! them to strict host-relative extraction paths without sanitizing names.

use std::path::{Component, Path, PathBuf};

use thiserror::Error;

use crate::host_path::{HostPath, WindowsComponentErr};

/// An exact, structurally valid absolute path in a PAK archive.
#[derive(Clone, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct PakVirtualPath {
    exact: String,
}

/// A caller-visible archive identity used to scope extracted files.
#[derive(Clone, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct PakArchiveNamespace {
    slash_path: String,
    relative_path: PathBuf,
}

/// A virtual path or archive namespace that cannot be represented safely.
#[derive(Clone, Debug, Eq, Error, PartialEq)]
#[error("invalid PAK path {path:?}: {reason}")]
pub struct PakPathErr {
    path: String,
    reason: String,
}

impl PakVirtualPath {
    /// Validates an exact PAK path without applying host filename policy.
    pub fn new(path: impl Into<String>) -> Result<Self, PakPathErr> {
        let exact = path.into();
        let Some(relative) = exact.strip_prefix('/') else {
            return Err(PakPathErr::new(
                exact,
                "must have exactly one leading slash",
            ));
        };
        if relative.starts_with('/') {
            return Err(PakPathErr::new(
                exact,
                "must have exactly one leading slash",
            ));
        }
        validate_virtual_components(&exact, relative)?;
        Ok(Self { exact })
    }

    /// Returns the exact absolute virtual path.
    #[must_use]
    pub fn as_str(&self) -> &str {
        &self.exact
    }

    /// Returns the exact path without its leading slash.
    #[must_use]
    #[expect(
        clippy::expect_used,
        reason = "PakVirtualPath construction establishes exactly one leading slash"
    )]
    pub fn relative_slash_path(&self) -> &str {
        self.exact
            .strip_prefix('/')
            .expect("PakVirtualPath always has one leading slash")
    }

    /// Translates the virtual path to a strict host-relative path.
    ///
    /// The operation rejects unrepresentable components rather than changing
    /// them, so the returned path always preserves the original spelling.
    pub fn extraction_path(&self) -> Result<PathBuf, PakPathErr> {
        let relative = self.relative_slash_path();
        let mut output = PathBuf::new();
        for component in relative.split('/') {
            validate_host_component(&self.exact, component)?;
            output.push(component);
        }
        debug_assert!(!output.is_absolute());
        debug_assert!(!output.as_os_str().is_empty());
        Ok(output)
    }
}

impl PakArchiveNamespace {
    /// Validates a forward-slash-separated, strict host-relative namespace.
    pub fn new(path: impl Into<String>) -> Result<Self, PakPathErr> {
        let slash_path = path.into();
        if slash_path.starts_with('/') {
            return Err(PakPathErr::new(slash_path, "must be relative"));
        }
        validate_virtual_components(&slash_path, &slash_path)?;

        let mut relative_path = PathBuf::new();
        for component in slash_path.split('/') {
            validate_host_component(&slash_path, component)?;
            relative_path.push(component);
        }
        debug_assert!(!relative_path.is_absolute());
        Ok(Self {
            slash_path,
            relative_path,
        })
    }

    /// Converts a normal relative host path to an extraction namespace.
    pub fn from_path(path: &Path) -> Result<Self, PakPathErr> {
        let mut components = Vec::new();
        for component in path.components() {
            let Component::Normal(component) = component else {
                return Err(PakPathErr::new(
                    path.display().to_string(),
                    "contains root, prefix, or traversal syntax",
                ));
            };
            let Some(component) = component.to_str() else {
                return Err(PakPathErr::new(
                    path.display().to_string(),
                    "is not valid UTF-8",
                ));
            };
            components.push(component);
        }
        if components.is_empty() {
            return Err(PakPathErr::new(
                path.display().to_string(),
                "has no components",
            ));
        }
        Self::new(components.join("/"))
    }

    /// Returns the namespace with forward-slash separators.
    #[must_use]
    pub fn as_str(&self) -> &str {
        &self.slash_path
    }

    /// Returns the strict host-relative namespace path.
    #[must_use]
    pub fn as_path(&self) -> &Path {
        &self.relative_path
    }
}

impl PakPathErr {
    fn new(path: impl Into<String>, reason: impl Into<String>) -> Self {
        Self {
            path: path.into(),
            reason: reason.into(),
        }
    }

    fn component_too_long(path: &str, len: usize) -> Self {
        Self::new(
            path,
            format!(
                "contains a {len}-byte component; the PAK component limit is {}",
                u8::MAX
            ),
        )
    }

    /// Returns the rejected path.
    #[must_use]
    pub fn path(&self) -> &str {
        &self.path
    }

    /// Returns why the path was rejected.
    #[must_use]
    pub fn reason(&self) -> &str {
        &self.reason
    }
}

fn validate_virtual_components(display: &str, relative: &str) -> Result<(), PakPathErr> {
    if relative.is_empty() {
        return Err(PakPathErr::new(display, "has no components"));
    }
    if relative.contains('\0') {
        return Err(PakPathErr::new(display, "contains NUL"));
    }
    if relative.contains('\\') {
        return Err(PakPathErr::new(display, "contains a backslash"));
    }
    for component in relative.split('/') {
        if component.is_empty() {
            return Err(PakPathErr::new(
                display,
                "contains an empty or repeated component",
            ));
        }
        if matches!(component, "." | "..") {
            return Err(PakPathErr::new(display, "contains a dot component"));
        }
        if component.len() > HostPath::MAX_COMPONENT_BYTES {
            return Err(PakPathErr::component_too_long(display, component.len()));
        }
    }
    Ok(())
}

fn validate_host_component(display: &str, component: &str) -> Result<(), PakPathErr> {
    HostPath::validate_windows_component(component).map_err(|reason| match reason {
        WindowsComponentErr::IllegalCharacter => PakPathErr::new(
            display,
            format!("component {component:?} contains a Windows filename character"),
        ),
        WindowsComponentErr::ReservedDeviceBasename => PakPathErr::new(
            display,
            format!("component {component:?} has a Windows reserved device basename"),
        ),
        WindowsComponentErr::TooLong { len } => PakPathErr::component_too_long(display, len),
        WindowsComponentErr::TrailingSpaceOrDot => PakPathErr::new(
            display,
            format!("component {component:?} ends with a space or dot"),
        ),
    })
}
