use std::fmt::{self, Display, Formatter};

use typed_path::{
    Utf8TypedPath, Utf8UnixPath, Utf8WindowsComponent, Utf8WindowsPath, Utf8WindowsPrefix,
};

use crate::{ParamErr, host_path::HostPath};

#[derive(Clone, Copy, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub enum Platform {
    Linux,
    Windows,
}

impl Display for Platform {
    fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
        formatter.write_str(match self {
            Self::Linux => "Linux",
            Self::Windows => "Windows",
        })
    }
}

#[derive(Clone, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct LaunchPath {
    platform: Platform,
    text: String,
}

impl LaunchPath {
    pub fn parse_any(
        parameter: &'static str,
        raw: impl Into<String>,
    ) -> Result<Self, ParamErr<String>> {
        let text = Self::emittable_text(parameter, raw)?;

        // A backslash is a legal character in a Linux file name, so only a
        // Windows prefix or a leading separator marks the path as Windows.
        // Deferring to `typed-path` keeps this in step with the parser that
        // splits the components below.
        let platform = match Utf8TypedPath::derive(&text) {
            Utf8TypedPath::Windows(_) => Platform::Windows,
            Utf8TypedPath::Unix(_) => Platform::Linux,
        };

        if platform == Platform::Windows {
            if let Err(message) = Self::illegal_windows_path(&text) {
                return Err(ParamErr::new(parameter, text, message));
            }
        }

        Ok(Self { platform, text })
    }

    /// Parses text that must be a Windows path, regardless of the platform
    /// its spelling alone would suggest.
    ///
    /// [`Self::parse_any`] reads `configs/server.json` as a Linux path
    /// because nothing in the spelling claims Windows. A caller that
    /// already knows the target platform — a generated Windows server
    /// config, a value that must land on a Windows host — pins the
    /// interpretation instead of deriving it, and gets Windows name
    /// legality enforced on every component.
    pub fn parse_windows(
        parameter: &'static str,
        raw: impl Into<String>,
    ) -> Result<Self, ParamErr<String>> {
        let text = Self::emittable_text(parameter, raw)?;
        if let Err(message) = Self::illegal_windows_path(&text) {
            return Err(ParamErr::new(parameter, text, message));
        }
        Ok(Self {
            platform: Platform::Windows,
            text,
        })
    }

    /// Parses text that must be a Linux path, regardless of the platform
    /// its spelling alone would suggest.
    ///
    /// The pin matters on a Windows machine writing configs for a Linux
    /// box: `C:\server\config.json` stays a *relative* Unix name (one odd
    /// component), so a caller requiring [`Self::is_absolute`] still
    /// refuses it. Beyond the shared emittability checks there is no
    /// per-component legality to enforce; any NUL-free name is legal on a
    /// Linux filesystem.
    pub fn parse_linux(
        parameter: &'static str,
        raw: impl Into<String>,
    ) -> Result<Self, ParamErr<String>> {
        let text = Self::emittable_text(parameter, raw)?;
        Ok(Self {
            platform: Platform::Linux,
            text,
        })
    }

    /// The checks every constructor applies before any platform question:
    /// text this crate can safely emit into argv or a generated config.
    fn emittable_text(
        parameter: &'static str,
        raw: impl Into<String>,
    ) -> Result<String, ParamErr<String>> {
        let text = raw.into();
        if text.is_empty() {
            return Err(ParamErr::new(parameter, text, "the path is empty"));
        }
        if text.contains('\0') {
            return Err(ParamErr::new(parameter, text, "the path contains a NUL"));
        }
        if text.chars().any(char::is_control) {
            return Err(ParamErr::new(
                parameter,
                text,
                "the path contains a control character",
            ));
        }
        Ok(text)
    }

    fn illegal_windows_path(text: &str) -> Result<(), &'static str> {
        for component in Utf8WindowsPath::new(text).components() {
            match component {
                Utf8WindowsComponent::Prefix(prefix) => match prefix.kind() {
                    // A verbatim spelling is a canonicalize result leaking
                    // through an input boundary. The engine loads through
                    // it, but its NET API matches resources by string
                    // comparison against argv spellings, so a verbatim
                    // `-gproj`/`-addonsDir` silently broke registration
                    // live until the prefix was dropped (see the argv
                    // composition note in `launch::workbench`). Canonical
                    // identity stays in plans; a parameter carries the
                    // plain spelling of the same path.
                    Utf8WindowsPrefix::Verbatim(_)
                    | Utf8WindowsPrefix::VerbatimUNC(..)
                    | Utf8WindowsPrefix::VerbatimDisk(_) => {
                        return Err(
                            r"the path uses a verbatim \\?\ prefix; pass the plain spelling",
                        );
                    }
                    Utf8WindowsPrefix::DeviceNS(_) => {
                        return Err(r"the path uses the \\.\ device namespace");
                    }
                    // A `\\server\share` path stays accepted: nothing
                    // downstream is known to break on one, and refusing a
                    // legal location is policy each consumer must choose.
                    Utf8WindowsPrefix::UNC(..) | Utf8WindowsPrefix::Disk(_) => {}
                },
                Utf8WindowsComponent::Normal(name) => {
                    if HostPath::validate_windows_component(name).is_err() {
                        return Err("a path component is not a legal Windows file name");
                    }
                }
                Utf8WindowsComponent::RootDir
                | Utf8WindowsComponent::CurDir
                | Utf8WindowsComponent::ParentDir => {}
            }
        }
        Ok(())
    }

    #[must_use]
    pub const fn platform(&self) -> Platform {
        self.platform
    }

    /// Whether this path is absolute under its platform's lexical rules,
    /// independent of the host compiling the launcher.
    ///
    /// The stored platform is authoritative: a pinned path answers under
    /// the pinned platform's rules even when its spelling alone would
    /// derive the other platform.
    #[must_use]
    pub fn is_absolute(&self) -> bool {
        match self.platform {
            Platform::Windows => Utf8WindowsPath::new(&self.text).is_absolute(),
            Platform::Linux => Utf8UnixPath::new(&self.text).is_absolute(),
        }
    }

    #[must_use]
    pub fn as_str(&self) -> &str {
        &self.text
    }

    #[must_use]
    pub fn into_string(self) -> String {
        self.text
    }
}

impl Display for LaunchPath {
    fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
        formatter.write_str(&self.text)
    }
}

impl AsRef<str> for LaunchPath {
    fn as_ref(&self) -> &str {
        &self.text
    }
}

#[derive(Clone, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub struct ListPath(LaunchPath);

impl ListPath {
    pub fn parse_any(
        parameter: &'static str,
        raw: impl Into<String>,
    ) -> Result<Self, ParamErr<String>> {
        Self::refuse_separator(parameter, LaunchPath::parse_any(parameter, raw)?)
    }

    fn refuse_separator(
        parameter: &'static str,
        path: LaunchPath,
    ) -> Result<Self, ParamErr<String>> {
        if path.as_str().contains(',') {
            return Err(ParamErr::new(
                parameter,
                path.into_string(),
                "the path contains a comma, which separates entries in this parameter",
            ));
        }
        Ok(Self(path))
    }

    #[must_use]
    pub const fn platform(&self) -> Platform {
        self.0.platform()
    }

    #[must_use]
    pub fn as_str(&self) -> &str {
        self.0.as_str()
    }

    #[must_use]
    pub fn into_launch_path(self) -> LaunchPath {
        self.0
    }
}

impl Display for ListPath {
    fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
        formatter.write_str(self.as_str())
    }
}

impl AsRef<str> for ListPath {
    fn as_ref(&self) -> &str {
        self.as_str()
    }
}
