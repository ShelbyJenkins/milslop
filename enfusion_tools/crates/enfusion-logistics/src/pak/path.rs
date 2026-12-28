//! enfusion-logistics - PAK paths
//! ==============================
//!
//! Validates exact virtual paths for entries in a PAK archive.

use thiserror::Error;

use crate::host_path::HostPath;

/// An exact, structurally valid absolute path in a PAK archive.
#[derive(Clone, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct PakVirtualPath {
    exact: String,
}

/// An invalid archive entry path.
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
