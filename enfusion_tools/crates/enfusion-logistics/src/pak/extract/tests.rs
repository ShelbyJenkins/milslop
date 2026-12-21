#![expect(
    clippy::expect_used,
    clippy::indexing_slicing,
    reason = "manifest regression fixtures fail fast while extracting their required JSON fields"
)]

use std::{
    fs,
    path::{Path, PathBuf},
    sync::atomic::{AtomicU32, Ordering},
};

use super::{super::PakWriter, *};

/// A self-deleting temporary directory. Local to these tests because the
/// crate carries no dev-dependencies and no shared test support.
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
}

impl Drop for TempTree {
    fn drop(&mut self) {
        let _ = fs::remove_dir_all(&self.0);
    }
}

/// The reported total and the persisted manifest are two different
/// audiences for the same number. Rendering the first is the point of
/// [`ByteSize`]; rendering the second would destroy the artifact, since
/// verification re-reads it and re-sums it.
#[test]
fn the_reported_total_renders_while_the_manifest_keeps_exact_lengths() {
    let tree = TempTree::new("extract-sizes");
    let source = tree.root().join("source");
    fs::create_dir_all(&source).expect("create the fixture source directory");
    fs::write(source.join("alpha.c"), vec![b'a'; 1500]).expect("write the first fixture file");
    fs::write(source.join("beta.c"), vec![b'b'; 2500]).expect("write the second fixture file");
    let archive = tree.root().join("content.pak");
    PakWriter::pack_directory(&source, &archive).expect("pack the fixture archive");

    let extraction = PakFiles::from_pak_paths([&archive])
        .expect("open the fixture archive")
        .extract(
            &tree.root().join("out"),
            PakExtractOptions::new().with_manifest(PakExtractManifest::Entries),
        )
        .expect("extract the fixture archive");

    assert_eq!(extraction.file_count(), 2);
    assert_eq!(extraction.total_bytes().as_u64(), 4000);
    assert_eq!(
        extraction.total_bytes().display().si().to_string(),
        "4.0 kB"
    );

    let manifest_path = extraction
        .manifest_path()
        .expect("a manifest was requested, so one was written");
    let manifest: serde_json::Value =
        serde_json::from_slice(&fs::read(manifest_path).expect("read the written manifest"))
            .expect("the manifest is JSON");
    let lengths = manifest["entries"]
        .as_array()
        .expect("the manifest lists entries")
        .iter()
        .map(|entry| {
            entry["decompressed_len"]
                .as_u64()
                .expect("a manifest length is an exact integer, not a rendered size")
        })
        .collect::<Vec<_>>();

    assert_eq!(lengths.len(), 2);
    assert_eq!(
        lengths.iter().sum::<u64>(),
        extraction.total_bytes().as_u64(),
        "the manifest must still account for the reported total"
    );
}
