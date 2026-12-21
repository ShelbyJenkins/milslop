//! enfusion-logistics - Test support
//! =====================================
//!
//! Deterministic fixture constructors shared by planning layer's colocated
//! unit tests.

#![expect(
    clippy::expect_used,
    reason = "fixture construction stops immediately with operation-specific context"
)]

use std::{
    fmt::Write as _,
    fs,
    path::{Path, PathBuf},
};

#[cfg(feature = "workshop")]
use crate::AddonVersion;
use crate::{Installation, ModId, SERVER_DATA_FILE_NAME};

/// Parse one statically valid fixture GUID.
pub fn id(raw: &str) -> ModId {
    raw.parse().expect("fixture GUID must be valid")
}

/// Parse one statically valid fixture revision.
#[cfg(feature = "workshop")]
pub fn version(raw: &str) -> AddonVersion {
    raw.parse().expect("fixture version must be valid")
}

/// Resolve an installation snapshot against no Steam roots.
pub fn no_installation() -> Installation {
    Installation::resolve_from(std::iter::empty::<PathBuf>())
        .expect("zero Steam roots must produce an empty installation snapshot")
}

/// Write one canonical project file, creating its containing directory.
pub fn write_gproj(
    directory: &Path,
    file_name: &str,
    guid: &str,
    dependencies: &[&str],
) -> PathBuf {
    fs::create_dir_all(directory).expect("create fixture project directory");
    let mut declared = String::new();
    for dependency in dependencies {
        writeln!(declared, "  \"{dependency}\"")
            .expect("write dependency into an in-memory fixture");
    }
    let project_name = file_name.strip_suffix(".gproj").unwrap_or(file_name);
    let content = format!(
        "GameProject {{\n ID \"{project_name}\"\n GUID \"{guid}\"\n Dependencies {{\n{declared} }}\n}}\n"
    );
    let path = directory.join(file_name);
    fs::write(&path, content).expect("write fixture project file");
    path
}

/// Write one complete installed add-on with independently mutable payload.
pub fn write_installed(root: &Path, name: &str, guid: &str) -> PathBuf {
    write_installed_with_dependencies(root, name, guid, &[])
}

/// Write one complete installed add-on with exact direct dependencies.
pub fn write_installed_with_dependencies(
    root: &Path,
    name: &str,
    guid: &str,
    dependencies: &[(&str, &str)],
) -> PathBuf {
    write_installed_revision(root, name, guid, "1.0.0", false, dependencies)
}

/// Write one installed revision with caller-selected state and dependencies.
pub fn write_installed_revision(
    root: &Path,
    name: &str,
    guid: &str,
    version: &str,
    corrupted: bool,
    dependencies: &[(&str, &str)],
) -> PathBuf {
    let directory = root.join(format!("{name}_{guid}"));
    fs::create_dir_all(&directory).expect("create fixture installed add-on directory");
    let dependencies = dependencies
        .iter()
        .map(|(id, version)| {
            serde_json::json!({
                "assetId": id,
                "assetName": "Fixture dependency",
                "version": version,
            })
        })
        .collect::<Vec<_>>();
    let manifest = serde_json::json!({
        "id": guid,
        "name": name,
        "revision": {
            "version": version,
            "gameVersion": "1.0.0",
            "changelog": "",
            "corrupted": corrupted,
            "dependencies": dependencies,
            "scenarios": [],
            "env": 0,
        }
    });
    fs::write(
        directory.join(SERVER_DATA_FILE_NAME),
        serde_json::to_vec(&manifest).expect("serialize fixture ServerData.json"),
    )
    .expect("write fixture ServerData.json");
    fs::write(directory.join("data.pak"), b"payload").expect("write fixture payload");
    directory
}
