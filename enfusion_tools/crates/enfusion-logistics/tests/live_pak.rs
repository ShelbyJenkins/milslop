#![expect(
    clippy::expect_used,
    reason = "the ignored live driver stops immediately with operation-specific qualification context"
)]

use enfusion_logistics::pak::PakFiles;

#[test]
#[ignore = "requires GAME_DATA_LIVE_PAKS pointing to a read-only installed-game addons directory"]
fn live_catalog_verifies_and_reads_an_entry() {
    let addons_dir = std::env::var_os("GAME_DATA_LIVE_PAKS")
        .expect("set GAME_DATA_LIVE_PAKS to an installed-game addons directory");
    let catalog = PakFiles::from_addons_dir(addons_dir.as_ref()).expect("open live PAK catalog");

    catalog.verify().expect("verify before live read");
    let entry = catalog
        .files()
        .find(|entry| entry.len() <= 1024 * 1024)
        .expect("live catalog should contain a reasonably small entry");
    let expected = entry.len();
    let bytes = entry.read().expect("read live PAK entry");
    assert_eq!(
        u64::try_from(bytes.len()).expect("entry length fits u64"),
        expected
    );
    catalog.verify().expect("verify after live read");
}
