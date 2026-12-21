//! enfusion-logistics - Store index
//! ====================================
//!
//! Builds and refreshes the canonical one-entry-per-GUID store index and
//! derives the combined host inventory from the store and read-only sources.

use super::*;

#[derive(Debug)]
pub struct StoreIndex(BTreeMap<ModId, InstalledAddon>);

impl StoreIndex {
    pub fn read(root: &Path) -> Result<Self, StoreErr> {
        let mut expected = BTreeMap::new();
        let entries = fs::read_dir(root).map_err(|source| StoreErr::InspectStore {
            path: root.to_path_buf(),
            source,
        })?;
        for entry in entries {
            let entry = entry.map_err(|source| StoreErr::InspectStore {
                path: root.to_path_buf(),
                source,
            })?;
            let name = entry.file_name();
            if name == OsStr::new(STAGING_DIR) {
                let path = entry.path();
                let metadata =
                    fs::symlink_metadata(&path).map_err(|source| StoreErr::PrepareStaging {
                        path: path.clone(),
                        source,
                    })?;
                if metadata.file_type().is_symlink() || !metadata.is_dir() {
                    return Err(StoreErr::PrepareStaging {
                        path,
                        source: io::Error::new(
                            ErrorKind::AlreadyExists,
                            "staging path exists but is not a direct directory",
                        ),
                    });
                }
                continue;
            }
            let path = entry.path();
            let Some(text) = name.to_str() else {
                return Err(StoreErr::InvalidEntry {
                    path,
                    message: "entry name is not valid UTF-8".to_owned(),
                });
            };
            let id = text.parse::<ModId>().map_err(|_| StoreErr::InvalidEntry {
                path: path.clone(),
                message: "entry name is not a sixteen-digit add-on GUID".to_owned(),
            })?;
            if text != id.to_string() {
                return Err(StoreErr::InvalidEntry {
                    path,
                    message: format!("entry name is not the canonical GUID string {id}"),
                });
            }
            let metadata =
                fs::symlink_metadata(&path).map_err(|source| StoreErr::InspectStore {
                    path: path.clone(),
                    source,
                })?;
            if metadata.file_type().is_symlink() || !metadata.is_dir() {
                return Err(StoreErr::EntryDamaged { id, path });
            }
            expected.insert(id, path);
        }

        let scan = Inventory::scan(root);
        let mut index = BTreeMap::new();
        for (id, path) in expected {
            let Some(addon) = scan
                .locations(id)
                .find(|addon| addon.path().file_name() == path.file_name())
            else {
                return Err(StoreErr::EntryDamaged { id, path });
            };
            index.insert(id, addon.clone());
        }
        Ok(Self(index))
    }

    pub fn get(&self, id: ModId) -> Option<&InstalledAddon> {
        self.0.get(&id)
    }
}

impl AddonStore {
    /// Resolve everything from platform evidence: the store root below the
    /// platform state directory, the Steam [`Installation`], and the
    /// client's Workshop download directory as a source.
    ///
    /// The store root is `<state>/duct-tale/addons` — `addons` last,
    /// because the dedicated server's `-addonDownloadDir` takes the
    /// *parent* and writes into its `addons` child, which is what lets a
    /// future acquisition target the store with zero translation.
    pub fn discover() -> Result<Self, StoreErr> {
        let root = Self::platform_state_dir()?
            .join(APPLICATION_DIR)
            .join("addons");
        let installation = Installation::resolve().map_err(StoreErr::Install)?;
        let client_workshop = Self::discover_client_workshop()?;
        let mut store = Self::new(root, installation)?;
        store.client_workshop = client_workshop;
        Ok(store)
    }

    /// Explicit-evidence core: a caller-supplied root and an already
    /// resolved [`Installation`]. No client Workshop directory is assumed;
    /// add sources with [`Self::with_source`].
    ///
    /// Creates the root and its shared staging parent, so construction is a
    /// mutation — a store that cannot exist cannot vendor, and discovering
    /// that at first use instead would attribute the failure to the wrong
    /// operation. Stale operation-owned staging children are left alone;
    /// deleting them cannot be made safe while another process may be active.
    pub fn new(root: impl Into<PathBuf>, installation: Installation) -> Result<Self, StoreErr> {
        let root = root.into();
        fs::create_dir_all(&root).map_err(|source| StoreErr::CreateRoot {
            path: root.clone(),
            source,
        })?;
        Vendor::ensure_staging_parent(&root)?;
        let index = StoreIndex::read(&root)?;
        Ok(Self {
            root,
            installation,
            client_workshop: None,
            extra_sources: Vec::new(),
            index,
        })
    }

    /// Add an operator-configured source directory — a dev tree outside
    /// the project's own root whose add-ons may be vendored. Sources are
    /// scanned, never emitted to the engine.
    #[must_use]
    pub fn with_source(mut self, source: impl Into<PathBuf>) -> Self {
        self.extra_sources.push(source.into());
        self
    }

    /// Re-derive everything captured at construction: the [`Installation`]
    /// snapshot, the client Workshop directory, and the store index. The
    /// recovery path after a Steam move or external store tampering.
    pub fn refresh(&mut self) -> Result<(), StoreErr> {
        let installation = Installation::resolve().map_err(StoreErr::Install)?;
        let client_workshop = Self::discover_client_workshop()?;
        Vendor::ensure_staging_parent(&self.root)?;
        let index = StoreIndex::read(&self.root)?;
        self.installation = installation;
        self.client_workshop = client_workshop;
        self.index = index;
        Ok(())
    }

    /// Store root — the directory whose children are add-ons.
    #[must_use]
    pub fn root(&self) -> &Path {
        &self.root
    }

    pub(super) fn canonical_root(&self) -> Result<PathBuf, StoreErr> {
        self.root
            .canonicalize()
            .map_err(|source| StoreErr::InspectStore {
                path: self.root.clone(),
                source,
            })
    }

    /// The held [`Installation`] snapshot.
    #[must_use]
    pub const fn installation(&self) -> &Installation {
        &self.installation
    }

    /// Scan every root on this host that can hold add-on content: the
    /// store, the client's Workshop download directory, the operator's
    /// extra sources, the base-game and dedicated-server `addons`
    /// directories, and the game profile's `addons`.
    ///
    /// This is the one derivation of the host's add-on content. The tool
    /// surface and the launch preflight both take this snapshot, so a
    /// launch and a report cannot disagree about what exists — there is
    /// only one derivation left to disagree with itself.
    ///
    /// A role that does not resolve, or a conventional directory that does
    /// not exist, contributes nothing rather than an issue: an uninstalled
    /// dedicated server is a fact about the machine, not a defect in the
    /// inventory. Extra sources are always scanned as named — the operator
    /// asserted them, so their absence *is* worth a diagnostic.
    #[must_use]
    pub fn host_inventory(&self) -> Inventory {
        let mut source_roots = Vec::new();
        if let Some(workshop) = &self.client_workshop {
            source_roots.push(workshop.addons_root().to_path_buf());
        }
        source_roots.extend(self.extra_sources.iter().cloned());
        #[cfg(feature = "workshop")]
        source_roots.extend(self.cached_revision_roots());
        Inventory::scan_with(
            self.root.clone(),
            source_roots.into_iter().chain(self.implicit_roots_all()),
        )
    }

    /// Every implicit engine root that exists for any resolvable role:
    /// base-game `addons`, dedicated-server `addons`, game profile
    /// `addons`. Directories the engine searches on its own; they are
    /// scanned but never emitted and their content is never vendored.
    fn implicit_roots_all(&self) -> Vec<PathBuf> {
        let mut roots = Vec::new();
        if let Ok(game) = self.installation.game() {
            roots.push(game.addons_dir().to_path_buf());
        }
        if let Ok(server) = self.installation.server() {
            let addons = server.install_dir().join("addons");
            if addons.is_dir() {
                roots.push(addons);
            }
        }
        if let Ok(profile) = default_profile_dir("ArmaReforger") {
            let addons = profile.join("addons");
            if addons.is_dir() {
                roots.push(addons);
            }
        }
        roots
    }
}

impl AddonStore {
    fn discover_client_workshop() -> Result<Option<ClientWorkshop>, StoreErr> {
        match ClientWorkshop::discover() {
            Ok(workshop) => Ok(Some(workshop)),
            Err(ClientPathErr::UnsupportedHost) => Ok(None),
            Err(source) => Err(StoreErr::Client(source)),
        }
    }

    /// Resolves the user's absolute local application data directory.
    #[cfg(windows)]
    pub fn platform_state_dir() -> Result<PathBuf, StoreErr> {
        Self::absolute_platform_path("LOCALAPPDATA")
    }

    /// Resolves the user's XDG state directory.
    #[cfg(unix)]
    pub fn platform_state_dir() -> Result<PathBuf, StoreErr> {
        if std::env::var_os("XDG_STATE_HOME").is_some() {
            return Self::absolute_platform_path("XDG_STATE_HOME");
        }
        Ok(Self::absolute_platform_path("HOME")?
            .join(".local")
            .join("state"))
    }

    #[cfg(any(unix, windows))]
    fn absolute_platform_path(key: &'static str) -> Result<PathBuf, StoreErr> {
        let path = std::env::var_os(key)
            .map(PathBuf::from)
            .ok_or(StoreErr::StateDirUnavailable { key })?;
        if !path.is_absolute() {
            return Err(StoreErr::StateDirNotAbsolute { key, path });
        }
        Ok(path)
    }

    /// Uses the temporary directory on platforms without a state-directory resolver.
    #[cfg(all(not(unix), not(windows)))]
    pub fn platform_state_dir() -> Result<PathBuf, StoreErr> {
        Ok(std::env::temp_dir())
    }
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    reason = "filesystem fixture setup and assertions stop immediately with store-invariant context"
)]
mod tests {
    use super::*;
    use crate::testkit::unit::{id, no_installation, write_installed};

    const ADDON: &str = "1111111111111111";

    fn vendor_fixture(
        store: &mut AddonStore,
        id: ModId,
        path: &Path,
    ) -> Result<StoreDisposition, StoreErr> {
        Vendor::ensure_revision(store, id, path, &"1.0.0".parse().expect("fixture revision"))
    }

    fn empty_store(temp: &Path) -> AddonStore {
        AddonStore::new(temp.join("store"), no_installation()).expect("construct fixture store")
    }

    #[test]
    fn vendoring_owns_bytes_and_is_idempotent() {
        let temp = tempfile::tempdir().expect("temp dir");
        let source = temp.path().join("source");
        let source_dir = write_installed(&source, "Thing", ADDON);
        let mut store = empty_store(temp.path());

        // Every store file owns bytes independently from the source.
        assert_eq!(
            vendor_fixture(&mut store, id(ADDON), &source_dir).expect("vendors"),
            StoreDisposition::Copied
        );
        let entry_path = store
            .index
            .get(id(ADDON))
            .expect("indexed")
            .path()
            .to_path_buf();
        assert_eq!(
            entry_path.file_name().and_then(|name| name.to_str()),
            Some(ADDON),
            "the entry's directory name is the GUID — one copy by construction"
        );
        fs::write(source_dir.join("data.pak"), b"source changed")
            .expect("mutate the source after vendoring");
        assert_eq!(
            fs::read(entry_path.join("data.pak")).expect("read vendored payload"),
            b"payload",
            "the store must own copied bytes rather than links into its source"
        );
        assert_eq!(
            vendor_fixture(&mut store, id(ADDON), &source_dir).expect("idempotent"),
            StoreDisposition::Present,
            "the stored revision owns its bytes"
        );
    }

    #[test]
    fn a_complete_entry_that_wins_a_rename_race_is_present() {
        let temp = tempfile::tempdir().expect("temp dir");
        let source = temp.path().join("source");
        let mut store = empty_store(temp.path());
        // A copy that appeared behind the index's back — another process
        // won a race — is Present, not an error.
        let other = "2222222222222222";
        let other_source = write_installed(&source, "Other", other);
        let raced = store.root().join(other);
        fs::create_dir_all(&raced).expect("create raced dir");
        fs::copy(
            other_source.join("ServerData.json"),
            raced.join("ServerData.json"),
        )
        .expect("plant manifest");
        assert_eq!(
            vendor_fixture(&mut store, id(other), &other_source).expect("lost race"),
            StoreDisposition::Present
        );
    }

    #[test]
    fn a_damaged_entry_that_wins_a_rename_race_is_refused() {
        let temp = tempfile::tempdir().expect("temp dir");
        let source = temp.path().join("source");
        let mut store = empty_store(temp.path());
        // A damaged entry — exists, has content, but does not scan
        // complete — fails loudly instead of being blessed as Present.
        // (An *empty* planted directory is simply replaced by the rename;
        // only a non-empty one can mask real damage.)
        let damaged = "3333333333333333";
        let damaged_source = write_installed(&source, "Damaged", damaged);
        let damaged_entry = store.root().join(damaged);
        fs::create_dir_all(&damaged_entry).expect("plant entry");
        fs::write(damaged_entry.join("data.pak"), b"partial").expect("plant partial content");
        let error = vendor_fixture(&mut store, id(damaged), &damaged_source)
            .expect_err("a damaged entry must refuse");
        assert!(matches!(error, StoreErr::EntryDamaged { .. }), "{error:?}");
    }

    #[test]
    fn a_source_that_is_not_the_requested_addon_is_refused_and_staging_cleaned() {
        let temp = tempfile::tempdir().expect("temp dir");
        let source = temp.path().join("source");
        // Directory claims 1111… by name, manifest declares 2222….
        let dir = source.join(format!("Liar_{ADDON}"));
        fs::create_dir_all(&dir).expect("create dir");
        fs::write(
            dir.join("ServerData.json"),
            r#"{"id":"2222222222222222","name":"Liar","revision":{"version":"1.0.0","gameVersion":"1.0.0","changelog":"","corrupted":false,"dependencies":[],"scenarios":[],"env":0}}"#,
        )
        .expect("write manifest");
        let mut store = empty_store(temp.path());

        let error =
            vendor_fixture(&mut store, id(ADDON), &dir).expect_err("a lying source must refuse");
        assert!(
            matches!(error, StoreErr::SourceNotTheAddon { id: reported, .. } if reported == id(ADDON)),
            "{error:?}"
        );
        assert!(
            store.index.get(id(ADDON)).is_none(),
            "nothing was installed"
        );
        let staging: Vec<_> = fs::read_dir(store.root().join(STAGING_DIR))
            .map(Iterator::collect)
            .unwrap_or_default();
        assert!(staging.is_empty(), "failed vendoring left staging debris");
    }

    #[test]
    fn construction_preserves_stale_staging_and_scans_are_blind_to_it() {
        let temp = tempfile::tempdir().expect("temp dir");
        let root = temp.path().join("store");
        let leftover = root.join(STAGING_DIR).join("1111111111111111-999");
        fs::create_dir_all(&leftover).expect("plant stale staging");
        fs::write(leftover.join("data.pak"), b"junk").expect("plant junk");

        let store = AddonStore::new(&root, no_installation()).expect("store");
        assert!(
            leftover.exists(),
            "construction cannot delete staging another process may own"
        );
        let inventory = store.host_inventory();
        assert_eq!(inventory.addons(), []);
        assert!(
            inventory.issues().is_empty(),
            "an empty store scans clean: {:?}",
            inventory.issues()
        );
    }

    #[test]
    fn construction_refuses_noncanonical_and_damaged_store_children() {
        let temp = tempfile::tempdir().expect("temp dir");

        let noncanonical_root = temp.path().join("noncanonical");
        fs::create_dir_all(noncanonical_root.join("abcdefabcdefabcd"))
            .expect("plant lowercase store child");
        let noncanonical = AddonStore::new(&noncanonical_root, no_installation())
            .expect_err("a store child must use the canonical GUID spelling");
        assert!(
            matches!(&noncanonical, StoreErr::InvalidEntry { message, .. }
                if message.contains("canonical GUID string")),
            "{noncanonical:?}"
        );

        let file_root = temp.path().join("direct-file");
        fs::create_dir_all(&file_root).expect("create direct-file root");
        fs::write(file_root.join(ADDON), b"not a directory").expect("plant GUID-named file");
        let direct_file = AddonStore::new(&file_root, no_installation())
            .expect_err("a GUID-named file is not a store entry");
        assert!(matches!(direct_file, StoreErr::EntryDamaged { .. }));

        let incomplete_root = temp.path().join("incomplete");
        fs::create_dir_all(incomplete_root.join(ADDON)).expect("plant incomplete store entry");
        let incomplete = AddonStore::new(&incomplete_root, no_installation())
            .expect_err("a canonical directory still needs a complete manifest");
        assert!(matches!(incomplete, StoreErr::EntryDamaged { .. }));
    }

    #[test]
    fn construction_refuses_a_non_directory_staging_path() {
        let temp = tempfile::tempdir().expect("temp dir");
        let root = temp.path().join("store");
        fs::create_dir(&root).expect("create store root");
        fs::write(root.join(STAGING_DIR), b"not a directory").expect("plant invalid staging path");

        let error = AddonStore::new(&root, no_installation())
            .expect_err("the staging parent must be a direct directory");

        assert!(matches!(error, StoreErr::PrepareStaging { .. }));
    }

    #[test]
    fn concurrent_staging_allocations_are_distinct_without_timing_assumptions() {
        const WORKERS: usize = 16;
        let temp = tempfile::tempdir().expect("temp dir");
        let staging_parent = temp.path().join(STAGING_DIR);
        fs::create_dir(&staging_parent).expect("create staging parent");
        let barrier = std::sync::Barrier::new(WORKERS);

        let paths = std::thread::scope(|scope| {
            let mut handles = Vec::with_capacity(WORKERS);
            for _ in 0..WORKERS {
                let barrier = &barrier;
                let staging_parent = &staging_parent;
                handles.push(scope.spawn(move || {
                    barrier.wait();
                    Vendor::create_staging_dir(id(ADDON), staging_parent)
                }));
            }
            handles
                .into_iter()
                .map(|handle| {
                    handle
                        .join()
                        .expect("staging worker must not panic")
                        .expect("staging allocation must succeed")
                })
                .collect::<Vec<_>>()
        });

        let unique = paths.iter().collect::<std::collections::BTreeSet<_>>();
        assert_eq!(unique.len(), WORKERS, "every worker owns one staging child");
        assert!(paths.iter().all(|path| path.is_dir()));
    }

    #[test]
    fn host_inventory_reads_the_store_and_every_source() {
        let temp = tempfile::tempdir().expect("temp dir");
        let source = temp.path().join("source");
        let source_dir = write_installed(&source, "Thing", ADDON);
        let other = "2222222222222222";
        write_installed(&source, "Other", other);
        let mut store = empty_store(temp.path()).with_source(&source);
        vendor_fixture(&mut store, id(ADDON), &source_dir).expect("vendors");

        let inventory = store.host_inventory();
        let mut seen: Vec<(ModId, PathBuf)> = inventory
            .addons()
            .iter()
            .map(|addon| (addon.id(), addon.root().to_path_buf()))
            .collect();
        seen.sort();
        // The vendored add-on appears twice — store copy and source copy —
        // and the un-vendored one once. One derivation sees all of it.
        assert_eq!(seen.len(), 3, "{seen:?}");
        assert_eq!(
            seen.iter()
                .filter(|(seen_id, _)| *seen_id == id(ADDON))
                .count(),
            2
        );
    }
}
