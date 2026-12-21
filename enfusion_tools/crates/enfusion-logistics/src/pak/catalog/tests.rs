#![expect(
    clippy::expect_used,
    clippy::panic,
    reason = "PAK regression fixtures fail fast while constructing and extracting exact error variants"
)]

use std::{
    fs,
    path::{Path, PathBuf},
    sync::atomic::{AtomicU32, Ordering},
};

use super::{
    archive::{ArchiveSnapshot, IndexedFile, MAX_SECOND_BUFFER_PREALLOC},
    *,
};

struct TempTree(PathBuf);

impl TempTree {
    fn new(label: &str) -> Self {
        static COUNTER: AtomicU32 = AtomicU32::new(0);

        let path = std::env::temp_dir().join(format!(
            "game-data-pak-{label}-{}-{}",
            std::process::id(),
            COUNTER.fetch_add(1, Ordering::Relaxed)
        ));
        fs::create_dir(&path).expect("create temporary tree");
        Self(fs::canonicalize(path).expect("canonicalize temporary tree"))
    }

    fn root(&self) -> &Path {
        &self.0
    }

    fn file(&self, relative: &str) -> PathBuf {
        let path = self.0.join(relative);
        if let Some(parent) = path.parent() {
            fs::create_dir_all(parent).expect("create test file parent");
        }
        fs::write(&path, []).expect("write test file");
        path
    }
}

impl Drop for TempTree {
    fn drop(&mut self) {
        let _ = fs::remove_dir_all(&self.0);
    }
}

#[test]
fn second_buffer_initial_reservation_is_capped() {
    let small = IndexedFile {
        path: "/small.c".to_owned(),
        decompressed_len: 32,
    };
    let large = IndexedFile {
        path: "/large.c".to_owned(),
        decompressed_len: u64::MAX,
    };

    assert_eq!(small.read_capacity(), 32);
    assert_eq!(large.read_capacity(), MAX_SECOND_BUFFER_PREALLOC);
}

#[test]
fn decompressed_length_mismatch_is_a_release_error() {
    let file = IndexedFile {
        path: "/scripts/example.c".to_owned(),
        decompressed_len: 12,
    };
    let error = file
        .validate_read_length(Path::new("data.pak"), 11)
        .expect_err("different decompressed length must fail");

    assert!(matches!(
        error,
        PakErr::LengthMismatch {
            expected: 12,
            actual: 11,
            ..
        }
    ));
}

#[test]
fn archive_snapshot_detects_a_length_change() {
    static COUNTER: AtomicU32 = AtomicU32::new(0);

    let path = std::env::temp_dir().join(format!(
        "game-data-pak-snapshot-{}-{}.pak",
        std::process::id(),
        COUNTER.fetch_add(1, Ordering::Relaxed)
    ));
    fs::write(&path, b"before").expect("write initial archive stand-in");
    let snapshot = ArchiveSnapshot::from_path(&path).expect("capture archive snapshot");
    fs::write(&path, b"after, with a different length").expect("change archive stand-in");

    let error = snapshot
        .verify(&path)
        .expect_err("changed archive must fail verification");
    assert!(matches!(error, PakErr::ArchiveChanged { .. }));

    fs::remove_file(path).expect("remove archive stand-in");
}

#[test]
fn discovery_requires_at_least_one_archive() {
    let tree = TempTree::new("empty");

    let error = PakPaths::discover(tree.root()).expect_err("empty tree must fail");

    assert!(matches!(error, PakErr::NoArchives { .. }));
}

#[test]
fn discovery_is_sorted_and_extension_matching_is_case_insensitive() {
    let tree = TempTree::new("ordering");
    tree.file("z.PAK");
    tree.file("nested/m.PaK");
    tree.file("a.pak");
    tree.file("ignored.txt");

    let paths = PakPaths::discover(tree.root()).expect("discover archives");
    let relative_paths = paths
        .iter()
        .map(|record| record.relative_path().to_string_lossy().replace('\\', "/"))
        .collect::<Vec<_>>();

    assert_eq!(relative_paths, ["a.pak", "nested/m.PaK", "z.PAK"]);
    assert_eq!(paths.archive_count(), 3);
}

#[test]
fn discovered_archive_must_remain_below_the_addons_root() {
    let addons = TempTree::new("outside-root");
    let outside = TempTree::new("outside-file");
    let path = outside.file("outside.pak");
    let metadata = fs::metadata(&path).expect("inspect outside archive");

    let error = PakPath::from_discovered(addons.root(), path, &metadata)
        .expect_err("outside archive must fail");

    assert!(matches!(error, PakErr::ArchiveOutsideAddons { .. }));
}

#[test]
fn explicit_archive_paths_reject_duplicates_before_opening() {
    let tree = TempTree::new("duplicate");
    let archive = tree.file("data.pak");

    let Err(error) = PakFiles::from_pak_paths([archive.clone(), archive]) else {
        panic!("duplicate archive must fail");
    };

    assert!(matches!(error, PakErr::DuplicateArchive { .. }));
}

#[cfg(unix)]
#[test]
fn discovery_skips_symlinked_directories() {
    let addons = TempTree::new("symlink-root");
    let outside = TempTree::new("symlink-target");
    outside.file("hidden.pak");
    std::os::unix::fs::symlink(outside.root(), addons.root().join("linked"))
        .expect("create directory symlink");

    let error = PakPaths::discover(addons.root()).expect_err("linked archive must be skipped");

    assert!(matches!(error, PakErr::NoArchives { .. }));
}

#[cfg(windows)]
#[test]
fn discovery_skips_junctioned_directories() {
    let addons = TempTree::new("junction-root");
    let outside = TempTree::new("junction-target");
    outside.file("hidden.pak");
    let junction = addons.root().join("linked");
    let status = std::process::Command::new("cmd")
        .args([
            "/C",
            "mklink",
            "/J",
            &junction.to_string_lossy(),
            &outside.root().to_string_lossy(),
        ])
        .status()
        .expect("run mklink");
    assert!(status.success(), "mklink /J failed");

    let error = PakPaths::discover(addons.root()).expect_err("junction archive must be skipped");
    assert!(matches!(error, PakErr::NoArchives { .. }));

    fs::remove_dir(junction).expect("remove directory junction");
}
