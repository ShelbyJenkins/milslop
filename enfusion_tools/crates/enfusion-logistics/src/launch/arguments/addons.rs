use std::fmt::{self, Display, Formatter};

use crate::ModId;
use nonempty::NonEmpty;

use crate::{
    ParamErr,
    launch::arguments::{
        path::{LaunchPath, ListPath},
        value::ListName,
    },
};

#[derive(Clone, Debug, Eq, Hash, Ord, PartialEq, PartialOrd)]
pub enum AddonId {
    Guid(ModId),
    Name(ListName),
}

impl AddonId {
    pub fn parse(
        parameter: &'static str,
        raw: impl Into<String>,
    ) -> Result<Self, ParamErr<String>> {
        let raw = raw.into();
        if let Ok(guid) = raw.parse::<ModId>() {
            return Ok(Self::Guid(guid));
        }
        ListName::parse(parameter, raw).map(Self::Name)
    }
}

impl Display for AddonId {
    fn fmt(&self, formatter: &mut Formatter<'_>) -> fmt::Result {
        match self {
            Self::Guid(guid) => write!(formatter, "{guid}"),
            Self::Name(name) => formatter.write_str(name.as_str()),
        }
    }
}

/// `-addons` takes a list of mod IDs (specified in their gproj files, without brackets) to be
/// loaded on game start, separated by a comma `,`.
///
/// Mods are searched in `profile/addons`, in `<executableDir>/addons` and in directories
/// specified by `-addonsDir`.
///
/// Mod IDs can be:
///
/// - GUIDs (preferred - found in `.gproj`)
/// - Project ID (found in `.gproj`)
/// - Sub-directory name (fallback solution)
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct Addons(pub NonEmpty<AddonId>);

impl TryFrom<Vec<String>> for Addons {
    type Error = ParamErr<String>;

    fn try_from(values: Vec<String>) -> Result<Self, Self::Error> {
        let mut values = values.into_iter();
        let Some(head) = values.next() else {
            return Err(ParamErr::new(
                "-addons",
                String::new(),
                "at least one mod ID is required",
            ));
        };
        let head = AddonId::parse("-addons", head)?;
        let tail = values
            .map(|value| AddonId::parse("-addons", value))
            .collect::<Result<Vec<_>, _>>()?;
        Ok(Self(NonEmpty { head, tail }))
    }
}

/// `-addonsDir` specifies additional directories in which the game must look for mods to load,
/// separated by a comma `,`.
///
/// By default, the game looks into:
///
/// - `Documents/My Games/ArmaReforger/profile/addons`
/// - `<executableDir>/addons`
///
/// It is recommended to use absolute paths to Mod directories even though the provided path can
/// be relative to the executable location.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct AddonsDir(pub NonEmpty<ListPath>);

impl TryFrom<Vec<String>> for AddonsDir {
    type Error = ParamErr<String>;

    fn try_from(values: Vec<String>) -> Result<Self, Self::Error> {
        let mut values = values.into_iter();
        let Some(head) = values.next() else {
            return Err(ParamErr::new(
                "-addonsDir",
                String::new(),
                "at least one directory is required",
            ));
        };
        let head = ListPath::parse_any("-addonsDir", head)?;
        let tail = values
            .map(|value| ListPath::parse_any("-addonsDir", value))
            .collect::<Result<Vec<_>, _>>()?;
        Ok(Self(NonEmpty { head, tail }))
    }
}

/// `-addonDownloadDir` specifies where the game and the Workshop should download addons.
/// Downloaded addons will be stored in addons subfolder inside of target directory.
///
/// It is recommended to use absolute paths to Mod directories even though the provided path can
/// be relative to the executable location.
///
/// It is not necessary to combine this command with `addonsDir` parameter.
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct AddonDownloadDir(pub LaunchPath);

impl TryFrom<String> for AddonDownloadDir {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        LaunchPath::parse_any("-addonDownloadDir", raw).map(Self)
    }
}

/// `-addonTempDir` specifies the directory for temporary content. The default temporary
/// directory is:
///
/// - before 1.4.0: `%localappdata%/Temp/<addon>/<temp data>` on Windows or
///   `/tmp/<addon>/<temp data>` on Linux
/// - since 1.4.0: `<addonsDir>/<addon>/temp/<temp data>`
#[derive(Clone, Debug, Eq, PartialEq)]
pub struct AddonTempDir(pub LaunchPath);

impl TryFrom<String> for AddonTempDir {
    type Error = ParamErr<String>;

    fn try_from(raw: String) -> Result<Self, Self::Error> {
        LaunchPath::parse_any("-addonTempDir", raw).map(Self)
    }
}
