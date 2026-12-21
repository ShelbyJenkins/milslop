//! duct-ops-enfusion - Add-on inventory
//! ===================================

use std::{
    io,
    path::{Path, PathBuf},
    str::FromStr,
};

use enfusion_logistics::{AddonLocation, AddonStore, InstalledAddon, Inventory, InventoryIssue};

use super::*;

#[derive(Clone, Debug)]
pub struct AbsolutePath(PathBuf);

impl FromStr for AbsolutePath {
    type Err = io::Error;

    fn from_str(value: &str) -> io::Result<Self> {
        std::path::absolute(value).map(Self)
    }
}

impl AsRef<Path> for AbsolutePath {
    fn as_ref(&self) -> &Path {
        &self.0
    }
}

#[derive(Debug, Serialize)]
#[serde(tag = "state", rename = "listed")]
pub struct Installed {
    pub roots: Vec<String>,
    pub addons: Vec<AddonEntry>,
    pub issues: Vec<InventoryIssue>,
}

#[derive(Debug, Serialize)]
#[serde(untagged)]
pub enum AddonEntry {
    Single {
        id: ModId,
        #[serde(flatten)]
        details: CopyDetails,
    },
    Multiple {
        id: ModId,
        locations: Vec<AddonCopy>,
    },
}

#[derive(Debug, Serialize)]
pub struct AddonCopy {
    pub path: String,
    #[serde(flatten)]
    pub details: CopyDetails,
}

#[derive(Debug, Serialize)]
pub struct CopyDetails {
    pub name: String,
    pub version: AddonVersion,
    pub corrupted: bool,
    pub dependencies: Vec<ModId>,
}

impl From<&InstalledAddon> for AddonCopy {
    fn from(addon: &InstalledAddon) -> Self {
        Self {
            path: EnginePath::plain(addon.path()),
            details: addon.into(),
        }
    }
}

impl From<&InstalledAddon> for CopyDetails {
    fn from(addon: &InstalledAddon) -> Self {
        Self {
            name: addon.name().to_owned(),
            version: addon.version().clone(),
            corrupted: addon.is_corrupted(),
            dependencies: AddonLocation::Installed(addon).dependency_ids(),
        }
    }
}

impl Installed {
    pub fn list(addon_dirs: &[AbsolutePath]) -> Result<Self, Refusal> {
        let inventory = scan(addon_dirs)?;
        let addons = inventory
            .addons()
            .chunk_by(|a, b| a.id() == b.id())
            .filter_map(|copies| {
                let (first, rest) = copies.split_first()?;
                let id = first.id();
                Some(if rest.is_empty() {
                    AddonEntry::Single {
                        id,
                        details: first.into(),
                    }
                } else {
                    AddonEntry::Multiple {
                        id,
                        locations: copies.iter().map(AddonCopy::from).collect(),
                    }
                })
            })
            .collect();
        Ok(Self {
            roots: roots(&inventory),
            addons,
            issues: inventory
                .issues()
                .iter()
                .cloned()
                .map(plain_issue)
                .collect(),
        })
    }
}

pub fn scan(dirs: &[AbsolutePath]) -> Result<Inventory, Refusal> {
    let mut store = AddonStore::discover()?;
    for dir in dirs {
        store = store.with_source(dir.as_ref());
    }
    Ok(store.host_inventory())
}

pub fn roots(inventory: &Inventory) -> Vec<String> {
    inventory
        .roots()
        .iter()
        .map(|path| EnginePath::plain(path))
        .collect()
}

pub fn plain_issue(mut issue: InventoryIssue) -> InventoryIssue {
    issue.path = EnginePath::plain(&issue.path).into();
    issue
}
