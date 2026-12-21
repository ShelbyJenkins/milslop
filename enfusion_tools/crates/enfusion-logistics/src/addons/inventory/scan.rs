//! enfusion-logistics - Inventory scanning
//! ============================================
//!
//! Scans explicit roots into a deterministic snapshot while retaining every
//! incomplete, malformed, unreadable, or unsafe candidate as a diagnostic.

use super::{
    model::{GprojLocationInternals, InstalledAddonInternals, ManifestReadErr},
    *,
};

impl Inventory {
    /// Scan one Workshop add-on root.
    #[must_use]
    pub fn scan(root: impl Into<PathBuf>) -> Self {
        Self::scan_with(root, std::iter::empty::<PathBuf>())
    }

    /// Scan one required root followed by any additional roots.
    #[must_use]
    pub fn scan_with<I, P>(root: impl Into<PathBuf>, additional_roots: I) -> Self
    where
        I: IntoIterator<Item = P>,
        P: Into<PathBuf>,
    {
        let mut requested_roots = std::iter::once(root.into())
            .chain(additional_roots.into_iter().map(Into::into))
            .collect::<Vec<_>>();
        requested_roots.sort();

        let mut inventory = Self {
            roots: Vec::new(),
            addons: Vec::new(),
            gproj_locations: Vec::new(),
            issues: Vec::new(),
        };
        for requested_root in requested_roots {
            inventory.scan_root(&requested_root);
        }
        inventory.addons.sort_by(|left, right| {
            left.id()
                .cmp(&right.id())
                .then_with(|| left.root().cmp(right.root()))
                .then_with(|| left.path().cmp(right.path()))
        });
        inventory.gproj_locations.sort_by(|left, right| {
            left.id()
                .cmp(&right.id())
                .then_with(|| left.root().cmp(right.root()))
                .then_with(|| left.gproj_path().cmp(right.gproj_path()))
        });
        inventory.issues.sort_by(|left, right| {
            left.path
                .cmp(&right.path)
                .then_with(|| left.kind.cmp(&right.kind))
                .then_with(|| left.message.cmp(&right.message))
        });
        inventory
    }

    fn scan_root(&mut self, requested_root: &Path) {
        let metadata = match fs::symlink_metadata(requested_root) {
            Ok(metadata) => metadata,
            Err(source) => {
                self.issue(
                    InventoryIssueKind::RootUnavailable,
                    requested_root,
                    format!(
                        "could not inspect Workshop root '{}': {source}",
                        requested_root.display()
                    ),
                );
                return;
            }
        };
        if metadata.file_type().is_symlink() || !metadata.is_dir() {
            self.issue(
                InventoryIssueKind::UnsafePath,
                requested_root,
                format!(
                    "Workshop root '{}' is not a direct directory",
                    requested_root.display()
                ),
            );
            return;
        }
        let canonical_root = match fs::canonicalize(requested_root) {
            Ok(path) => path,
            Err(source) => {
                self.issue(
                    InventoryIssueKind::RootUnavailable,
                    requested_root,
                    format!(
                        "could not resolve Workshop root '{}': {source}",
                        requested_root.display()
                    ),
                );
                return;
            }
        };
        if self.roots.contains(&canonical_root) {
            self.issue(
                InventoryIssueKind::DuplicateRoot,
                requested_root,
                format!(
                    "Workshop root '{}' resolves to an already scanned root",
                    requested_root.display()
                ),
            );
            return;
        }
        self.roots.push(canonical_root.clone());

        let entries = match fs::read_dir(&canonical_root) {
            Ok(entries) => entries,
            Err(source) => {
                self.issue(
                    InventoryIssueKind::ReadDirectory,
                    &canonical_root,
                    format!(
                        "could not read Workshop root '{}': {source}",
                        canonical_root.display()
                    ),
                );
                return;
            }
        };
        let mut entries = entries.collect::<Vec<_>>();
        entries.sort_by(|left, right| match (left, right) {
            (Ok(left), Ok(right)) => left.file_name().cmp(&right.file_name()),
            (Err(_), Ok(_)) => std::cmp::Ordering::Greater,
            (Ok(_), Err(_)) => std::cmp::Ordering::Less,
            (Err(_), Err(_)) => std::cmp::Ordering::Equal,
        });

        for entry in entries {
            match entry {
                Ok(entry) => self.scan_entry(&canonical_root, &entry),
                Err(source) => self.issue(
                    InventoryIssueKind::ReadDirectory,
                    &canonical_root,
                    format!(
                        "could not read an entry below Workshop root '{}': {source}",
                        canonical_root.display()
                    ),
                ),
            }
        }
    }

    fn scan_entry(&mut self, canonical_root: &Path, entry: &fs::DirEntry) {
        let Some(directory) = self.direct_directory_candidate(entry) else {
            return;
        };
        let Some(manifest) = self.manifest_candidate(canonical_root, directory) else {
            return;
        };
        let Some(candidate) = self.canonical_manifest_candidate(canonical_root, manifest) else {
            return;
        };
        let Some(addon) = self.installed_addon(canonical_root, candidate) else {
            return;
        };
        self.record_addon(addon);
    }

    fn direct_directory_candidate(&mut self, entry: &fs::DirEntry) -> Option<DirectoryCandidate> {
        let path = entry.path();
        let directory_id = Self::id_from_directory_name(&entry.file_name());
        let file_type = match entry.file_type() {
            Ok(file_type) => file_type,
            Err(source) => {
                if directory_id.is_some() {
                    self.issue(
                        InventoryIssueKind::ReadDirectory,
                        &path,
                        format!(
                            "could not inspect add-on candidate '{}': {source}",
                            path.display()
                        ),
                    );
                }
                return None;
            }
        };
        if file_type.is_symlink() {
            if directory_id.is_some() {
                self.issue(
                    InventoryIssueKind::UnsafePath,
                    &path,
                    format!("add-on candidate '{}' is a symbolic link", path.display()),
                );
            }
            return None;
        }
        if !file_type.is_dir() {
            return None;
        }
        Some(DirectoryCandidate { path, directory_id })
    }

    fn manifest_candidate(
        &mut self,
        canonical_root: &Path,
        directory: DirectoryCandidate,
    ) -> Option<ManifestCandidate> {
        let manifest_path = directory.path.join(SERVER_DATA_FILE_NAME);
        let manifest_metadata = match fs::symlink_metadata(&manifest_path) {
            Ok(metadata) => metadata,
            Err(source) if source.kind() == ErrorKind::NotFound => {
                match self.scan_gproj(canonical_root, &directory.path) {
                    GprojScan::Resolved(location) => {
                        self.gproj_locations.push(location);
                        return None;
                    }
                    GprojScan::Ambiguous => {
                        self.issue(
                            InventoryIssueKind::MultipleGproj,
                            &directory.path,
                            format!(
                                "add-on candidate '{}' contains more than one .gproj file",
                                directory.path.display()
                            ),
                        );
                        return None;
                    }
                    GprojScan::NoCandidate => {}
                }
                if directory.directory_id.is_some() {
                    self.issue(
                        InventoryIssueKind::IncompleteDownload,
                        &directory.path,
                        format!(
                            "add-on candidate '{}' has no {SERVER_DATA_FILE_NAME}",
                            directory.path.display()
                        ),
                    );
                }
                return None;
            }
            Err(source) => {
                if directory.directory_id.is_some() {
                    self.issue(
                        InventoryIssueKind::ReadManifest,
                        &manifest_path,
                        format!("could not inspect '{}': {source}", manifest_path.display()),
                    );
                }
                return None;
            }
        };
        if manifest_metadata.file_type().is_symlink() || !manifest_metadata.is_file() {
            self.issue(
                InventoryIssueKind::UnsafePath,
                &manifest_path,
                format!("'{}' is not a direct regular file", manifest_path.display()),
            );
            return None;
        }
        if manifest_metadata.len() > MAX_SERVER_DATA_BYTES {
            self.issue(
                InventoryIssueKind::ManifestTooLarge,
                &manifest_path,
                format!(
                    "'{}' is {} bytes; maximum is {MAX_SERVER_DATA_BYTES}",
                    manifest_path.display(),
                    manifest_metadata.len()
                ),
            );
            return None;
        }
        Some(ManifestCandidate {
            directory,
            path: manifest_path,
        })
    }

    fn canonical_manifest_candidate(
        &mut self,
        canonical_root: &Path,
        manifest: ManifestCandidate,
    ) -> Option<CanonicalManifestCandidate> {
        let canonical_path = match fs::canonicalize(&manifest.directory.path) {
            Ok(canonical_path)
                if canonical_path.parent() == Some(canonical_root)
                    && canonical_path != canonical_root =>
            {
                canonical_path
            }
            Ok(canonical_path) => {
                self.issue(
                    InventoryIssueKind::UnsafePath,
                    &manifest.directory.path,
                    format!(
                        "add-on candidate '{}' resolves outside root '{}' as '{}'",
                        manifest.directory.path.display(),
                        canonical_root.display(),
                        canonical_path.display()
                    ),
                );
                return None;
            }
            Err(source) => {
                self.issue(
                    InventoryIssueKind::UnsafePath,
                    &manifest.directory.path,
                    format!(
                        "could not resolve add-on candidate '{}': {source}",
                        manifest.directory.path.display()
                    ),
                );
                return None;
            }
        };
        Some(CanonicalManifestCandidate {
            manifest,
            path: canonical_path,
        })
    }

    fn installed_addon(
        &mut self,
        canonical_root: &Path,
        candidate: CanonicalManifestCandidate,
    ) -> Option<InstalledAddon> {
        let manifest = match InstalledAddon::read_manifest(&candidate.manifest.path) {
            Ok(manifest) => manifest,
            Err(ManifestReadErr::Io(source)) => {
                self.issue(
                    InventoryIssueKind::ReadManifest,
                    &candidate.manifest.path,
                    format!(
                        "could not read '{}': {source}",
                        candidate.manifest.path.display()
                    ),
                );
                return None;
            }
            Err(ManifestReadErr::TooLarge { found }) => {
                self.issue(
                    InventoryIssueKind::ManifestTooLarge,
                    &candidate.manifest.path,
                    format!(
                        "'{}' grew to {found} bytes while being read; maximum is {MAX_SERVER_DATA_BYTES}",
                        candidate.manifest.path.display()
                    ),
                );
                return None;
            }
            Err(ManifestReadErr::Decode(source)) => {
                self.issue(
                    InventoryIssueKind::InvalidManifest,
                    &candidate.manifest.path,
                    format!(
                        "could not decode '{}': {source}",
                        candidate.manifest.path.display()
                    ),
                );
                return None;
            }
        };
        if let Some(directory_id) = candidate.manifest.directory.directory_id {
            if directory_id != manifest.id {
                self.issue(
                    InventoryIssueKind::IdentityMismatch,
                    &candidate.manifest.directory.path,
                    format!(
                        "directory identifies add-on {directory_id}, but {SERVER_DATA_FILE_NAME} identifies {}",
                        manifest.id
                    ),
                );
                return None;
            }
        }
        if manifest.name.trim().is_empty() {
            self.issue(
                InventoryIssueKind::InvalidManifest,
                &candidate.manifest.path,
                format!(
                    "'{}' has an empty add-on name",
                    candidate.manifest.path.display()
                ),
            );
            return None;
        }
        let project = match self.scan_gproj(canonical_root, &candidate.path) {
            GprojScan::Resolved(project)
                if project.id() == manifest.id && project.path() == candidate.path =>
            {
                Some(project)
            }
            GprojScan::Resolved(_) | GprojScan::NoCandidate | GprojScan::Ambiguous => None,
        };
        Some(InstalledAddon::from_manifest(
            canonical_root,
            candidate.path,
            manifest,
            project,
        ))
    }

    fn record_addon(&mut self, addon: InstalledAddon) {
        if addon.is_corrupted() {
            self.issue(
                InventoryIssueKind::Corrupted,
                addon.path(),
                format!(
                    "add-on {} at '{}' is marked corrupted",
                    addon.id(),
                    addon.path().display()
                ),
            );
        }
        self.addons.push(addon);
    }

    fn scan_gproj(&mut self, canonical_root: &Path, path: &Path) -> GprojScan {
        let entries = match fs::read_dir(path) {
            Ok(entries) => entries,
            Err(source) => {
                self.issue(
                    InventoryIssueKind::ReadDirectory,
                    path,
                    format!(
                        "could not read add-on candidate '{}': {source}",
                        path.display()
                    ),
                );
                return GprojScan::NoCandidate;
            }
        };

        let mut candidates = Vec::new();
        for entry in entries {
            let entry = match entry {
                Ok(entry) => entry,
                Err(source) => {
                    self.issue(
                        InventoryIssueKind::ReadDirectory,
                        path,
                        format!(
                            "could not read an entry below add-on candidate '{}': {source}",
                            path.display()
                        ),
                    );
                    continue;
                }
            };
            if let Some(candidate_path) = gproj_candidate(&entry) {
                candidates.push(candidate_path);
            }
        }

        let [gproj_path] = candidates.as_slice() else {
            return if candidates.is_empty() {
                GprojScan::NoCandidate
            } else {
                GprojScan::Ambiguous
            };
        };
        // Re-canonicalize `path` rather than trusting the caller's copy —
        // the same defensive comparison `scan_entry` already applies to
        // `InstalledAddon` candidates, guarding the same class of
        // filesystem-identity surprise (case folding, junctions).
        let Ok(canonical_path) = fs::canonicalize(path) else {
            return GprojScan::NoCandidate;
        };
        let Ok(canonical_gproj) = fs::canonicalize(gproj_path) else {
            return GprojScan::NoCandidate;
        };
        if canonical_gproj.parent() != Some(canonical_path.as_path()) {
            return GprojScan::NoCandidate;
        }
        let Ok(content) = read_gproj_text(&canonical_gproj) else {
            return GprojScan::NoCandidate;
        };
        let identity = GprojIdentity::parse(&content);
        let Some(id) = identity.guid else {
            return GprojScan::NoCandidate;
        };
        GprojScan::Resolved(GprojLocation::from_gproj_identity(
            id,
            identity,
            canonical_gproj,
            canonical_path,
            canonical_root,
        ))
    }

    fn id_from_directory_name(name: &OsStr) -> Option<ModId> {
        let name = name.to_str()?;
        let (_, id) = name.rsplit_once('_')?;
        id.parse().ok()
    }

    fn issue(&mut self, kind: InventoryIssueKind, path: &Path, message: String) {
        self.issues.push(InventoryIssue {
            kind,
            path: path.to_path_buf(),
            message,
        });
    }
}

struct DirectoryCandidate {
    path: PathBuf,
    directory_id: Option<ModId>,
}

struct ManifestCandidate {
    directory: DirectoryCandidate,
    path: PathBuf,
}

struct CanonicalManifestCandidate {
    manifest: ManifestCandidate,
    path: PathBuf,
}

/// Outcome of looking for exactly one identifiable `.gproj` directly inside
/// one candidate add-on directory.
enum GprojScan {
    /// No `.gproj` file, or the one found couldn't be read or had no GUID.
    NoCandidate,
    /// Exactly one `.gproj` file, readable, with a declared GUID.
    Resolved(GprojLocation),
    /// More than one `.gproj` file — the directory can't be resolved to a
    /// single identity.
    Ambiguous,
}
/// Match plain project files without following links.
fn gproj_candidate(entry: &fs::DirEntry) -> Option<PathBuf> {
    let path = entry.path();
    let has_gproj_extension = path
        .extension()
        .and_then(OsStr::to_str)
        .is_some_and(|extension| extension.eq_ignore_ascii_case("gproj"));
    (has_gproj_extension && entry.file_type().ok()?.is_file()).then_some(path)
}

/// What a one-level `*.gproj` search of a directory turned up.
#[derive(Clone, Debug, Eq, PartialEq)]
pub enum GprojCandidates {
    /// No `.gproj` file directly inside the directory.
    None,
    /// Exactly one — the only case a caller can act on.
    One(PathBuf),
    /// Several, with nothing to choose between them.
    Ambiguous(Vec<PathBuf>),
}

/// Every plain-file `*.gproj` directly inside `dir`, one level deep.
///
/// Bounded to `dir`'s own children, the same depth every add-on candidate
/// in a scan is held to. The returned paths are as-joined, not
/// canonicalized — a caller that needs canonical identity must do that
/// itself.
///
/// Unlike the scan this shares its matching rules with, entries that cannot
/// be read are skipped silently instead of recorded as an inventory issue:
/// a caller resolving one known add-on has nowhere to file a diagnostic,
/// and a `.gproj` it cannot see is indistinguishable from one that is not
/// there.
pub fn find_gproj_candidates(dir: &Path) -> std::io::Result<GprojCandidates> {
    let mut candidates = Vec::new();
    for entry in fs::read_dir(dir)? {
        let Ok(entry) = entry else {
            continue;
        };
        if let Some(candidate) = gproj_candidate(&entry) {
            candidates.push(candidate);
        }
    }
    Ok(match candidates.len() {
        0 => GprojCandidates::None,
        1 => GprojCandidates::One(candidates.remove(0)),
        _ => GprojCandidates::Ambiguous(candidates),
    })
}

/// Category of a retained inventory diagnostic.
#[derive(Clone, Copy, Debug, Eq, Ord, PartialEq, PartialOrd, serde::Serialize)]
#[serde(rename_all = "snake_case")]
pub enum InventoryIssueKind {
    /// A requested root could not be inspected or resolved.
    RootUnavailable,
    /// Two requested paths resolved to the same root.
    DuplicateRoot,
    /// A directory could not be enumerated.
    ReadDirectory,
    /// An add-on-shaped directory lacks its completion manifest.
    IncompleteDownload,
    /// A completion manifest could not be read.
    ReadManifest,
    /// A completion manifest exceeded the defensive size limit.
    ManifestTooLarge,
    /// A completion manifest did not match the observed JSON contract.
    InvalidManifest,
    /// A directory name and its manifest identify different add-ons.
    IdentityMismatch,
    /// A path was indirect or escaped its scanned root.
    UnsafePath,
    /// A complete manifest marked its revision corrupted.
    Corrupted,
    /// A candidate directory with no `ServerData.json` contained more than
    /// one `.gproj` file, so it can't be resolved to a single identity.
    MultipleGproj,
}

/// One partial-state or invalid-entry diagnostic from inventory scanning.
#[derive(Clone, Debug, Eq, PartialEq, serde::Serialize)]
pub struct InventoryIssue {
    /// Programmatic diagnostic category.
    pub kind: InventoryIssueKind,
    /// Most relevant filesystem path.
    pub path: PathBuf,
    /// Human-readable diagnostic detail.
    pub message: String,
}
#[cfg(test)]
#[expect(
    clippy::expect_used,
    clippy::indexing_slicing,
    clippy::unwrap_used,
    reason = "fixture setup and assertions stop immediately with inventory-specific context"
)]
mod tests {
    use super::*;
    use crate::testkit::unit::{write_gproj, write_installed};

    #[test]
    fn find_gproj_candidates_reports_none_one_and_ambiguous() {
        let temp = tempfile::tempdir().expect("temp dir");
        let empty = temp.path().join("empty");
        fs::create_dir_all(&empty).unwrap();
        assert_eq!(
            find_gproj_candidates(&empty).expect("read empty dir"),
            GprojCandidates::None
        );

        let one = temp.path().join("one");
        write_gproj(&one, "Only.gproj", "1111111111111111", &[]);
        assert!(matches!(
            find_gproj_candidates(&one).expect("read one-candidate dir"),
            GprojCandidates::One(path) if path.file_name().unwrap() == "Only.gproj"
        ));

        let many = temp.path().join("many");
        write_gproj(&many, "A.gproj", "1111111111111111", &[]);
        write_gproj(&many, "B.gproj", "2222222222222222", &[]);
        assert!(matches!(
            find_gproj_candidates(&many).expect("read two-candidate dir"),
            GprojCandidates::Ambiguous(paths) if paths.len() == 2
        ));
    }

    #[test]
    fn find_gproj_candidates_matches_the_extension_case_insensitively() {
        let temp = tempfile::tempdir().expect("temp dir");
        let dir = temp.path().join("upper");
        write_gproj(&dir, "Shouty.GPROJ", "1111111111111111", &[]);
        assert!(matches!(
            find_gproj_candidates(&dir).expect("read dir"),
            GprojCandidates::One(_)
        ));
    }

    #[test]
    fn find_gproj_candidates_ignores_directories_and_other_extensions() {
        let temp = tempfile::tempdir().expect("temp dir");
        let dir = temp.path().join("mixed");
        fs::create_dir_all(dir.join("Nested.gproj")).expect("a directory named like a project");
        fs::write(dir.join("notes.txt"), b"").expect("write unrelated file");
        assert_eq!(
            find_gproj_candidates(&dir).expect("read dir"),
            GprojCandidates::None
        );
    }

    #[test]
    fn find_gproj_candidates_surfaces_an_unreadable_directory() {
        let temp = tempfile::tempdir().expect("temp dir");
        assert!(
            find_gproj_candidates(&temp.path().join("absent")).is_err(),
            "a missing directory is an error, not an empty result"
        );
    }

    #[test]
    fn resolves_a_bare_gproj_one_level_deep_like_the_base_game_layout() {
        let temp = tempfile::tempdir().expect("temp dir");
        // Mirrors `<addons_dir>/data/ArmaReforger.gproj` — a directory name
        // bearing no relation to the GUID, one level under the scanned root.
        write_gproj(
            &temp.path().join("data"),
            "ArmaReforger.gproj",
            "58D0FB3206B6F859",
            &[],
        );

        let inventory = Inventory::scan(temp.path());
        assert!(inventory.issues().is_empty(), "{:?}", inventory.issues());
        assert_eq!(inventory.addons(), []);
        assert_eq!(inventory.gproj_locations().len(), 1);
        let location = &inventory.gproj_locations()[0];
        assert_eq!(location.id(), ModId::new(0x58D0_FB32_06B6_F859));
        assert_eq!(
            location.path(),
            fs::canonicalize(temp.path().join("data")).expect("canonicalize expected path")
        );
    }

    #[test]
    fn multiple_gproj_files_in_one_directory_is_an_issue_not_a_location() {
        let temp = tempfile::tempdir().expect("temp dir");
        let dir = temp.path().join("Ambiguous");
        fs::create_dir_all(&dir).expect("create ambiguous directory");
        fs::write(
            dir.join("One.gproj"),
            "GameProject {\n GUID \"1111111111111111\"\n}\n",
        )
        .expect("write first .gproj");
        fs::write(
            dir.join("Two.gproj"),
            "GameProject {\n GUID \"2222222222222222\"\n}\n",
        )
        .expect("write second .gproj");

        let inventory = Inventory::scan(temp.path());
        assert_eq!(inventory.gproj_locations(), []);
        assert_eq!(inventory.issues().len(), 1);
        assert_eq!(
            inventory.issues()[0].kind,
            InventoryIssueKind::MultipleGproj
        );
    }

    #[test]
    fn installed_addon_behavior_is_unchanged_when_server_data_is_present() {
        let temp = tempfile::tempdir().expect("temp dir");
        write_installed(temp.path(), "BaconSuppressors", "5AB301290317994A");

        let inventory = Inventory::scan(temp.path());
        assert_eq!(inventory.addons().len(), 1);
        assert_eq!(inventory.gproj_locations(), []);
        assert!(inventory.issues().is_empty(), "{:?}", inventory.issues());
    }

    #[test]
    fn a_directory_with_no_gproj_at_all_is_silently_skipped_as_before() {
        let temp = tempfile::tempdir().expect("temp dir");
        fs::create_dir_all(temp.path().join("JustScripts")).expect("create empty candidate");
        fs::write(
            temp.path().join("JustScripts").join("notes.txt"),
            "nothing add-on-shaped here",
        )
        .expect("write unrelated file");

        let inventory = Inventory::scan(temp.path());
        assert_eq!(inventory.addons(), []);
        assert_eq!(inventory.gproj_locations(), []);
        assert!(inventory.issues().is_empty(), "{:?}", inventory.issues());
    }

    #[test]
    fn locate_any_finds_both_installed_and_bare_gproj_shapes() {
        let temp = tempfile::tempdir().expect("temp dir");
        write_installed(temp.path(), "BaconSuppressors", "5AB301290317994A");
        write_gproj(
            &temp.path().join("MilSlopEveron"),
            "MilSlopEveron.gproj",
            "2B1C8E0B26D77770",
            &[],
        );

        let inventory = Inventory::scan(temp.path());
        let installed_id: ModId = "5AB301290317994A".parse().expect("valid fixture GUID");
        let bare_id: ModId = "2B1C8E0B26D77770".parse().expect("valid fixture GUID");

        assert!(matches!(
            inventory.locate_any(installed_id).next(),
            Some(AddonLocation::Installed(_))
        ));
        assert!(matches!(
            inventory.locate_any(bare_id).next(),
            Some(AddonLocation::Gproj(_))
        ));
        assert!(
            inventory
                .locate_any(ModId::new(0xFFFF_FFFF_FFFF_FFFF))
                .next()
                .is_none()
        );
    }
    #[test]
    fn manifest_boundary_accepts_the_limit_and_classifies_rejections() {
        let temp = tempfile::tempdir().expect("temp dir");
        let exact = write_installed(temp.path(), "Exact", "1111111111111111");
        let exact_manifest = exact.join(SERVER_DATA_FILE_NAME);
        let maximum = usize::try_from(MAX_SERVER_DATA_BYTES).expect("fixture bound fits usize");
        let mut payload = fs::read(&exact_manifest).expect("read fixture manifest");
        assert!(payload.len() < maximum, "fixture must leave padding room");
        payload.resize(maximum, b' ');
        fs::write(&exact_manifest, &payload).expect("pad manifest to the exact boundary");

        let exact_scan = Inventory::scan(temp.path());
        assert_eq!(exact_scan.addons().len(), 1);
        assert!(exact_scan.issues().is_empty(), "{:?}", exact_scan.issues());

        payload.push(b' ');
        fs::write(&exact_manifest, &payload).expect("grow manifest beyond the boundary");
        let invalid = temp.path().join("Invalid_2222222222222222");
        fs::create_dir(&invalid).expect("create invalid-manifest add-on");
        fs::write(invalid.join(SERVER_DATA_FILE_NAME), [0xff])
            .expect("write invalid UTF-8 manifest");

        let rejected = Inventory::scan(temp.path());
        assert_eq!(rejected.addons(), []);
        assert_eq!(rejected.issues().len(), 2, "{:?}", rejected.issues());
        assert!(rejected.issues().iter().any(|issue| {
            issue.kind == InventoryIssueKind::ManifestTooLarge
                && issue.path.file_name() == Some(OsStr::new(SERVER_DATA_FILE_NAME))
        }));
        assert!(
            rejected
                .issues()
                .iter()
                .any(|issue| issue.kind == InventoryIssueKind::InvalidManifest)
        );
    }
}
