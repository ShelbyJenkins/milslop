//! Helper package installation
//! ===========================
//!
//! Converges the managed helper files to the embedded payload. The manifest is
//! the ownership boundary: repair may replace current payload files and remove
//! retired files named by the previous manifest, but it never touches unknown
//! files.

use std::{
    collections::BTreeMap,
    fs,
    io::{self, ErrorKind},
    path::{Component, Path, PathBuf},
};

use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use thiserror::Error;

use super::{
    super::super::MANIFEST_FILE_NAME,
    payload::{lower_hex, payload},
};

type EmbeddedFiles = BTreeMap<&'static str, &'static str>;

/// Environmental failures encountered while installing or repairing the
/// helper package.
///
/// Content differences are not errors; [`install`] repairs them.
#[derive(Debug, Error)]
pub enum HelperInstallError {
    /// The target directory is a symlink.
    #[error("helper install target is a symlink, refusing to write through it: {path}")]
    SymlinkedTarget { path: String },

    /// The target exists but is not a directory.
    #[error("helper install target exists and is not a directory: {path}")]
    NotADirectory { path: String },

    /// An I/O operation failed on a managed path.
    #[error("i/o error on '{path}' while installing the helper package: {source}")]
    Io {
        path: String,
        #[source]
        source: io::Error,
    },
}

#[derive(Debug, Serialize, Deserialize)]
struct Manifest {
    files: Vec<ManifestEntry>,
}

impl Manifest {
    fn read(addon_dir: &Path) -> Option<Self> {
        let bytes = fs::read(addon_dir.join(MANIFEST_FILE_NAME)).ok()?;
        serde_json::from_slice(&bytes).ok()
    }

    fn for_embedded_files(files: &EmbeddedFiles) -> Self {
        Self {
            files: files
                .iter()
                .map(|(name, content)| ManifestEntry {
                    name: (*name).to_string(),
                    sha256: sha256_hex(content.as_bytes()),
                })
                .collect(),
        }
    }

    #[expect(
        clippy::expect_used,
        reason = "this derived strings-only manifest has no fallible JSON value to encode"
    )]
    fn to_pretty_json(&self) -> String {
        let mut json =
            serde_json::to_string_pretty(self).expect("a manifest of strings must serialize");
        json.push('\n');
        json
    }
}

#[derive(Debug, Serialize, Deserialize)]
struct ManifestEntry {
    name: String,
    sha256: String,
}

impl ManifestEntry {
    /// Resolves a manifest name only when joining it cannot escape the add-on
    /// directory.
    fn path_below(&self, addon_dir: &Path) -> Option<PathBuf> {
        let relative = Path::new(&self.name);
        (!self.name.is_empty()
            && relative
                .components()
                .all(|component| matches!(component, Component::Normal(_))))
        .then(|| addon_dir.join(relative))
    }
}

trait IoResultExt<T> {
    fn at_path(self, path: &Path) -> Result<T, HelperInstallError>;
}

impl<T> IoResultExt<T> for io::Result<T> {
    fn at_path(self, path: &Path) -> Result<T, HelperInstallError> {
        self.map_err(|source| HelperInstallError::Io {
            path: path.display().to_string(),
            source,
        })
    }
}

fn embedded_files() -> EmbeddedFiles {
    payload().collect()
}

fn sha256_hex(bytes: &[u8]) -> String {
    lower_hex(&Sha256::digest(bytes))
}

fn file_matches(path: &Path, expected: &[u8]) -> bool {
    fs::read(path).is_ok_and(|actual| actual == expected)
}

fn ensure_addon_directory(addon_dir: &Path) -> Result<(), HelperInstallError> {
    match fs::symlink_metadata(addon_dir) {
        Ok(metadata) if metadata.file_type().is_symlink() => {
            Err(HelperInstallError::SymlinkedTarget {
                path: addon_dir.display().to_string(),
            })
        }
        Ok(metadata) if !metadata.is_dir() => Err(HelperInstallError::NotADirectory {
            path: addon_dir.display().to_string(),
        }),
        Ok(_) => Ok(()),
        Err(error) if error.kind() == ErrorKind::NotFound => {
            fs::create_dir_all(addon_dir).at_path(addon_dir)
        }
        Err(source) => Err(HelperInstallError::Io {
            path: addon_dir.display().to_string(),
            source,
        }),
    }
}

fn write_embedded_files(
    addon_dir: &Path,
    files: &EmbeddedFiles,
) -> Result<bool, HelperInstallError> {
    let mut changed = false;

    for (name, content) in files {
        let path = addon_dir.join(name);
        if file_matches(&path, content.as_bytes()) {
            continue;
        }

        if let Some(parent) = path.parent() {
            fs::create_dir_all(parent).at_path(parent)?;
        }
        fs::write(&path, content.as_bytes()).at_path(&path)?;
        changed = true;
    }

    Ok(changed)
}

fn remove_retired_files(
    addon_dir: &Path,
    previous: Option<Manifest>,
    files: &EmbeddedFiles,
) -> Result<bool, HelperInstallError> {
    let Some(previous) = previous else {
        return Ok(false);
    };
    let mut changed = false;

    for entry in previous.files {
        if files.contains_key(entry.name.as_str()) {
            continue;
        }
        let Some(path) = entry.path_below(addon_dir) else {
            continue;
        };

        match fs::remove_file(&path) {
            Ok(()) => changed = true,
            Err(error) if error.kind() == ErrorKind::NotFound => {}
            Err(error) => return Err(error).at_path(&path),
        }
    }

    Ok(changed)
}

fn write_manifest(addon_dir: &Path, files: &EmbeddedFiles) -> Result<(), HelperInstallError> {
    let manifest = Manifest::for_embedded_files(files).to_pretty_json();
    let path = addon_dir.join(MANIFEST_FILE_NAME);

    if file_matches(&path, manifest.as_bytes()) {
        return Ok(());
    }

    fs::write(&path, manifest).at_path(&path)
}

/// Installs or repairs the embedded add-on at `addon_dir`.
///
/// The operation is idempotent. It returns `true` only when managed add-on
/// content changed; rewriting the ownership manifest alone returns `false`
/// because Workbench does not compile it. A `true` result means a running
/// Workbench still has the previous handlers until restart or relaunch.
///
/// The conventional target is [`super::super::ADDON_DIR_NAME`] below an add-on root.
/// The installer refuses a symlinked target, preserves files absent from the
/// previous manifest, and ignores unsafe paths in a corrupt manifest.
pub fn install(addon_dir: &Path) -> Result<bool, HelperInstallError> {
    ensure_addon_directory(addon_dir)?;

    let previous = Manifest::read(addon_dir);
    let files = embedded_files();
    let content_changed = write_embedded_files(addon_dir, &files)?;
    let retired_file_removed = remove_retired_files(addon_dir, previous, &files)?;
    write_manifest(addon_dir, &files)?;

    Ok(content_changed || retired_file_removed)
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    clippy::panic,
    clippy::print_stderr,
    reason = "helper-package filesystem fixtures fail fast and report when the host cannot create a symlink fixture"
)]
mod tests {
    use super::{super::super::ADDON_DIR_NAME, *};

    fn addon_dir(root: &tempfile::TempDir) -> PathBuf {
        root.path().join(ADDON_DIR_NAME)
    }

    #[test]
    fn install_converges_and_is_idempotent() {
        let root = tempfile::tempdir().expect("tempdir");
        let dir = addon_dir(&root);

        assert!(
            install(&dir).expect("first install"),
            "first install writes"
        );
        assert!(
            !install(&dir).expect("second install"),
            "converged install reports no change"
        );

        for (name, content) in payload() {
            let on_disk = fs::read(dir.join(name)).expect("managed file readable");
            assert_eq!(on_disk, content.as_bytes(), "exact bytes for {name}");
        }
    }

    #[test]
    fn manifest_records_sorted_names_and_content_hashes() {
        let root = tempfile::tempdir().expect("tempdir");
        let dir = addon_dir(&root);
        install(&dir).expect("install");

        let manifest: Manifest = serde_json::from_slice(
            &fs::read(dir.join(MANIFEST_FILE_NAME)).expect("manifest readable"),
        )
        .expect("manifest parses");
        assert_eq!(manifest.files.len(), payload().len());
        let names: Vec<&str> = manifest
            .files
            .iter()
            .map(|entry| entry.name.as_str())
            .collect();
        let mut sorted = names.clone();
        sorted.sort_unstable();
        assert_eq!(names, sorted, "manifest is sorted by name");

        let files = embedded_files();
        for entry in &manifest.files {
            let content = files
                .get(entry.name.as_str())
                .expect("every manifest entry names an embedded file");
            assert_eq!(
                entry.sha256,
                sha256_hex(content.as_bytes()),
                "manifest hash for {}",
                entry.name
            );
        }
    }

    #[test]
    fn install_repairs_an_edited_managed_file() {
        let root = tempfile::tempdir().expect("tempdir");
        let dir = addon_dir(&root);
        install(&dir).expect("install");

        let target = dir.join("Scripts/WorkbenchGame/EWC/EWC_Ping.c");
        let expected = fs::read(&target).expect("installed handler");
        fs::write(&target, "// locally hacked\n").expect("edit file");

        assert!(install(&dir).expect("repair"), "repair rewrites");
        assert_eq!(fs::read(target).expect("repaired handler"), expected);
    }

    #[test]
    fn install_restores_a_missing_managed_file() {
        let root = tempfile::tempdir().expect("tempdir");
        let dir = addon_dir(&root);
        install(&dir).expect("install");

        let project = dir.join("addon.gproj");
        let expected = fs::read(&project).expect("installed project");
        fs::remove_file(&project).expect("delete managed file");
        assert!(install(&dir).expect("repair"));
        assert_eq!(fs::read(project).expect("restored project"), expected);
    }

    #[test]
    fn install_repairs_only_the_manifest_when_content_is_current() {
        let root = tempfile::tempdir().expect("tempdir");
        let dir = addon_dir(&root);
        install(&dir).expect("install");

        let path = dir.join(MANIFEST_FILE_NAME);
        let expected = fs::read(&path).expect("installed manifest");
        for damaged in [
            "not json",
            r#"{"files":[]}"#,
            r#"{"files":[{"name":"retired.c","sha256":""}]}"#,
            r#"{"files":[{"name":"addon.gproj","sha256":""},{"name":"addon.gproj","sha256":""}]}"#,
        ] {
            fs::write(&path, damaged).expect("damage manifest");
            assert!(!install(&dir).expect("repair manifest"));
            assert_eq!(fs::read(&path).expect("repaired manifest"), expected);
        }
    }

    #[test]
    fn install_deletes_retired_managed_files_only() {
        let root = tempfile::tempdir().expect("tempdir");
        let dir = addon_dir(&root);
        install(&dir).expect("install");

        let retired_relative = "Scripts/WorkbenchGame/EWC/EWC_Retired.c";
        let retired = dir.join(retired_relative);
        fs::write(&retired, "// retired handler\n").expect("write retired");
        let foreign = dir.join("Scripts/WorkbenchGame/EWC/UserExperiment.c");
        fs::write(&foreign, "// user's own\n").expect("write foreign");

        let mut manifest = Manifest::read(&dir).expect("manifest parses");
        manifest.files.push(ManifestEntry {
            name: retired_relative.to_string(),
            sha256: sha256_hex(b"// retired handler\n"),
        });
        fs::write(
            dir.join(MANIFEST_FILE_NAME),
            serde_json::to_vec(&manifest).expect("serialize"),
        )
        .expect("write manifest");

        assert!(install(&dir).expect("repair"), "deletion counts as change");
        assert!(!retired.exists(), "retired managed file removed");
        assert!(foreign.exists(), "unknown file preserved");
    }

    #[test]
    fn install_ignores_traversal_names_in_manifest() {
        let root = tempfile::tempdir().expect("tempdir");
        let dir = addon_dir(&root);
        install(&dir).expect("install");

        let outside = root.path().join("outside.txt");
        fs::write(&outside, "not yours").expect("write outside");

        let mut manifest = Manifest::read(&dir).expect("manifest parses");
        manifest.files.push(ManifestEntry {
            name: "../outside.txt".to_string(),
            sha256: sha256_hex(b"not yours"),
        });
        fs::write(
            dir.join(MANIFEST_FILE_NAME),
            serde_json::to_vec(&manifest).expect("serialize"),
        )
        .expect("write manifest");

        install(&dir).expect("repair");
        assert!(outside.exists(), "traversal name in manifest is ignored");
    }

    #[test]
    fn install_refuses_file_target() {
        let root = tempfile::tempdir().expect("tempdir");
        let dir = addon_dir(&root);
        fs::write(&dir, "a file where the dir should be").expect("write file");

        match install(&dir) {
            Err(HelperInstallError::NotADirectory { .. }) => {}
            other => panic!("expected NotADirectory, got {other:?}"),
        }
    }

    #[test]
    fn install_refuses_symlinked_target() {
        let root = tempfile::tempdir().expect("tempdir");
        let real = root.path().join("real");
        fs::create_dir(&real).expect("create real dir");
        let link = root.path().join(ADDON_DIR_NAME);

        if std::os::windows::fs::symlink_dir(&real, &link).is_err() {
            eprintln!("skipping: cannot create symlinks in this environment");
            return;
        }

        match install(&link) {
            Err(HelperInstallError::SymlinkedTarget { .. }) => {}
            other => panic!("expected SymlinkedTarget, got {other:?}"),
        }
    }
}
