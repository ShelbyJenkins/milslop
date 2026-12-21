use std::{
    fmt::Write as _,
    fs::{self, File},
    path::{Path, PathBuf},
};

use enfusion_logistics::{AddonProvenance, AddonStore, LaunchPlan, StoreErr, launch::EnginePath};
use sha2::{Digest as _, Sha256};

use crate::{Refusal, game::GameRole};

pub fn directory() -> Result<PathBuf, StoreErr> {
    Ok(AddonStore::platform_state_dir()?.join("duct-tale-enfusion"))
}

pub enum ProjectProfile {
    Game(GameRole),
    Workbench,
}

impl ProjectProfile {
    /// Both the role and the canonical project path identify a managed profile.
    pub fn directory(self, canonical_gproj: &Path) -> Result<PathBuf, Refusal> {
        let prefix = match self {
            Self::Game(role) => role.command(),
            Self::Workbench => "workbench",
        };
        let digest = path_key(canonical_gproj)?;
        Ok(directory()
            .map_err(Refusal::GameDirectory)?
            .join("profiles")
            .join(format!("{prefix}-{digest}")))
    }
}

fn path_key(canonical: &Path) -> Result<String, Refusal> {
    let key = canonical
        .to_str()
        .ok_or(Refusal::NonUnicodePath)?
        .to_lowercase();
    Ok(hex(Sha256::digest(key)))
}

pub(crate) fn hex(bytes: impl IntoIterator<Item = u8>) -> String {
    let mut digest = String::new();
    for byte in bytes {
        let _ = write!(digest, "{byte:02x}");
    }
    digest
}

/// Editors can share checkouts. Packing requires exclusive access across hosts.
#[derive(Clone, Copy)]
pub enum WorkbenchUse {
    Editor,
    Publish,
}

impl WorkbenchUse {
    pub fn checkout_folders(plan: &LaunchPlan) -> impl Iterator<Item = &PathBuf> {
        std::iter::once(plan.target())
            .chain(plan.resolved())
            .filter(|addon| {
                matches!(
                    addon.provenance,
                    AddonProvenance::ProjectRoot | AddonProvenance::ExtraRoot
                )
            })
            .map(|addon| &addon.path)
    }

    pub fn lock(self, plan: &LaunchPlan) -> Result<Vec<File>, Refusal> {
        let root = directory()
            .map_err(Refusal::Inventory)?
            .join("workbench-locks");
        fs::create_dir_all(&root).map_err(Refusal::WorkbenchLock)?;
        let mut locks = Vec::new();
        let mut acquire = |key: String, subject: String| {
            let file = File::options()
                .create(true)
                .truncate(false)
                .read(true)
                .write(true)
                .open(root.join(key))
                .map_err(Refusal::WorkbenchLock)?;
            match self {
                Self::Editor => file.try_lock_shared(),
                Self::Publish => file.try_lock(),
            }
            .map_err(|cause| match cause {
                fs::TryLockError::WouldBlock => Refusal::WorkbenchBusy(subject),
                fs::TryLockError::Error(error) => Refusal::WorkbenchLock(error),
            })?;
            locks.push(file);
            Ok::<_, Refusal>(())
        };
        if matches!(self, Self::Publish) {
            let id = plan.target().id.to_string();
            acquire(id.clone(), id)?;
        }
        for folder in Self::checkout_folders(plan) {
            acquire(path_key(folder)?, EnginePath::plain(folder))?;
        }
        Ok(locks)
    }
}
