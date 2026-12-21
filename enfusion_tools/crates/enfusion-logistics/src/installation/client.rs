//! enfusion-logistics - Game-client Workshop directories
//! ======================================================
//!
//! The game client's conventional Workshop location is derived from Windows
//! Documents evidence, including `OneDrive` redirection when it contains the
//! actual Reforger data. Derivation is an explicit convenience; core inventory
//! and acquisition APIs continue to require caller-supplied paths.

#[cfg(windows)]
mod windows {
    use std::{
        ffi::{OsString, c_void},
        os::windows::ffi::OsStringExt,
        path::PathBuf,
        ptr,
    };

    use super::ClientPathErr;

    const MAX_KNOWN_FOLDER_UNITS: usize = 32_768;
    const DOCUMENTS_FOLDER: Guid = Guid {
        data1: 0xfdd3_9ad0,
        data2: 0x238f,
        data3: 0x46af,
        data4: [0xad, 0xb4, 0x6c, 0x85, 0x48, 0x03, 0x69, 0xc7],
    };

    #[repr(C)]
    struct Guid {
        data1: u32,
        data2: u16,
        data3: u16,
        data4: [u8; 8],
    }

    #[link(name = "shell32")]
    unsafe extern "system" {
        fn SHGetKnownFolderPath(
            folder_id: *const Guid,
            flags: u32,
            token: *mut c_void,
            path: *mut *mut u16,
        ) -> i32;
    }

    #[link(name = "ole32")]
    unsafe extern "system" {
        fn CoTaskMemFree(memory: *mut c_void);
    }

    struct KnownFolderAllocation(*mut u16);

    impl Drop for KnownFolderAllocation {
        fn drop(&mut self) {
            // SAFETY: SHGetKnownFolderPath allocates successful results with
            // CoTaskMemAlloc, and this guard owns that non-null allocation.
            unsafe { CoTaskMemFree(self.0.cast()) };
        }
    }

    pub fn documents() -> Result<PathBuf, ClientPathErr> {
        let mut raw_path = ptr::null_mut();
        // SAFETY: DOCUMENTS_FOLDER is a valid GUID, flags and token are valid
        // null values, and raw_path points to writable pointer storage.
        let result = unsafe {
            SHGetKnownFolderPath(&DOCUMENTS_FOLDER, 0, ptr::null_mut(), &raw mut raw_path)
        };
        if result < 0 {
            return Err(ClientPathErr::KnownFolder { code: result });
        }
        if raw_path.is_null() {
            return Err(ClientPathErr::KnownFolderShape {
                message: "Windows returned a null pointer",
            });
        }
        let allocation = KnownFolderAllocation(raw_path);
        let mut length = None;
        for offset in 0..MAX_KNOWN_FOLDER_UNITS {
            // SAFETY: the successful Windows allocation is a null-terminated
            // UTF-16 path, and the defensive upper bound avoids unbounded
            // pointer arithmetic.
            let unit = unsafe { allocation.0.add(offset) };
            // SAFETY: `unit` points into that same successful Windows
            // allocation at the currently bounded offset.
            if unsafe { *unit } == 0 {
                length = Some(offset);
                break;
            }
        }
        let Some(length) = length else {
            return Err(ClientPathErr::KnownFolderShape {
                message: "path has no terminator within the defensive limit",
            });
        };
        if length == 0 {
            return Err(ClientPathErr::KnownFolderShape {
                message: "path is empty",
            });
        }
        // SAFETY: length was found by scanning the owned allocation and does
        // not include the null terminator.
        let units = unsafe { std::slice::from_raw_parts(allocation.0, length) };
        Ok(PathBuf::from(OsString::from_wide(units)))
    }
}
use std::path::{Path, PathBuf};

use thiserror::Error;

/// Conventional Arma Reforger client directories below a Documents folder.
#[derive(Clone, Debug, Eq, PartialEq, serde::Serialize)]
pub struct ClientWorkshop {
    documents: PathBuf,
    download_directory: PathBuf,
    addons_root: PathBuf,
}

impl ClientWorkshop {
    /// Derive the conventional client location from an explicit Documents path.
    pub fn from_documents(documents: impl Into<PathBuf>) -> Result<Self, ClientPathErr> {
        let documents = documents.into();
        if documents.as_os_str().is_empty() || !documents.is_absolute() {
            return Err(ClientPathErr::InvalidDocuments {
                path: documents,
                message: "Documents path must be absolute and non-empty",
            });
        }
        let download_directory = documents.join("My Games").join("ArmaReforger");
        let addons_root = download_directory.join("addons");
        debug_assert_eq!(addons_root.parent(), Some(download_directory.as_path()));
        Ok(Self {
            documents,
            download_directory,
            addons_root,
        })
    }

    /// Resolve the Windows Documents known folder and derive the client paths.
    ///
    /// This performs no filesystem mutation and does not require either
    /// derived directory to exist yet.
    pub fn discover() -> Result<Self, ClientPathErr> {
        #[cfg(windows)]
        {
            let known_documents = windows::documents();
            let mut candidates = Vec::new();
            if let Ok(documents) = &known_documents {
                candidates.push(Self::from_documents(documents)?);
            }
            for documents in documents_candidates() {
                if let Ok(candidate) = Self::from_documents(documents) {
                    candidates.push(candidate);
                }
            }
            candidates.sort_by(|left, right| left.documents.cmp(&right.documents));
            candidates.dedup_by(|left, right| left.documents == right.documents);

            let best_score = candidates
                .iter()
                .map(Self::evidence_score)
                .max()
                .unwrap_or(0);
            let mut best = candidates
                .iter()
                .filter(|candidate| Self::evidence_score(candidate) == best_score);
            let selected = best.next().cloned();
            if best.next().is_some() {
                return Err(ClientPathErr::Ambiguous {
                    candidates: candidates
                        .into_iter()
                        .filter(|candidate| Self::evidence_score(candidate) == best_score)
                        .map(|candidate| candidate.download_directory)
                        .collect(),
                });
            }
            selected.map_or_else(
                || {
                    Err(known_documents
                        .err()
                        .unwrap_or(ClientPathErr::KnownFolderShape {
                            message: "no Documents candidates were available",
                        }))
                },
                Ok,
            )
        }
        #[cfg(not(windows))]
        {
            Err(ClientPathErr::UnsupportedHost)
        }
    }

    /// Documents directory from which the client paths were derived.
    #[must_use]
    pub fn documents(&self) -> &Path {
        &self.documents
    }

    /// Directory suitable for the dedicated server's `-addonDownloadDir`.
    #[must_use]
    pub fn download_directory(&self) -> &Path {
        &self.download_directory
    }

    /// `addons` root suitable for [`crate::Inventory::scan`].
    #[must_use]
    pub fn addons_root(&self) -> &Path {
        &self.addons_root
    }

    #[cfg(windows)]
    fn evidence_score(candidate: &Self) -> u8 {
        if candidate.addons_root.is_dir() {
            3
        } else if candidate.download_directory.is_dir() {
            2
        } else {
            u8::from(candidate.documents.is_dir())
        }
    }
}

/// The Windows Documents known folder.
///
/// Exposed on its own, separate from [`ClientWorkshop`], because Documents
/// is the root every Reforger per-user tree hangs off: the Workshop
/// directories this module derives, and the `My Games/<product>/profile`
/// trees other crates resolve for logs and settings. Known Folder
/// redirection is ordinary Windows configuration — a relocated Documents,
/// a consumer `OneDrive`, an enterprise `OneDrive - <Organization>` — and no
/// join of `%USERPROFILE%` finds any of them. This asks Windows instead of
/// guessing.
///
/// Performs no filesystem check: the returned directory is what Windows
/// says Documents is, whether or not anything has been created under it.
pub fn documents_folder() -> Result<PathBuf, ClientPathErr> {
    #[cfg(windows)]
    {
        windows::documents()
    }
    #[cfg(not(windows))]
    {
        Err(ClientPathErr::UnsupportedHost)
    }
}

/// The default profile directory the engine derives for a product name.
///
/// `-profile` accepts a bare *name* as well as a path, which the engine
/// resolves to `Documents\My Games\<product>\profile`. A caller working
/// out which directory a launch is using — or which `profile/addons`
/// directory the engine will implicitly search — needs the same mapping
/// the engine applies, not an approximation of it.
///
/// When the known folder answers, that answer is the whole result and no
/// other candidate is considered — including when the product has never
/// run and the directory does not exist yet. Windows has said where the
/// product will write; a stale `profile` left in an old `Documents` by a
/// pre-redirection run is not evidence against that. Only when the known
/// folder cannot answer do the [`documents_candidates`] guesses compete,
/// and there existence is the only tiebreaker left, because this arm is
/// locating a profile that is already there.
pub fn default_profile_dir(product: &str) -> Result<PathBuf, ClientPathErr> {
    let leaf = Path::new("My Games").join(product).join("profile");
    if let Ok(documents) = documents_folder() {
        return Ok(documents.join(leaf));
    }
    documents_candidates()
        .into_iter()
        .map(|documents| documents.join(&leaf))
        .find(|candidate| candidate.is_dir())
        .ok_or_else(|| ClientPathErr::ProfileNotFound {
            product: product.to_string(),
        })
}

/// Every place `Documents` might be when the known-folder API cannot say.
///
/// The companion to [`documents_folder`], for the case where it fails.
/// `OneDrive` covers a synced Documents in its consumer and enterprise
/// forms, `USERPROFILE` an unredirected one. Duplicates are dropped —
/// `OneDrive` and `OneDriveConsumer` routinely name the same directory —
/// and nothing here is checked against the filesystem, because what counts
/// as evidence differs by caller: a prospective download target need not
/// exist yet, while a profile being located must.
///
/// Every entry is a guess, and the order says which guess is least bad
/// rather than which is right: the redirected forms come first because a
/// bare `%USERPROFILE%` join is exactly what gets a redirected Documents
/// wrong. A caller that can rank candidates on its own evidence should do
/// that instead of trusting this order — [`ClientWorkshop::discover`] does,
/// and refuses to guess when two candidates tie.
///
/// Shared rather than reimplemented per caller. Two copies of this list
/// drift into disagreeing about which `OneDrive` variants exist, and the
/// symptom is a Reforger tree that one part of the workspace finds and
/// another reports missing.
#[must_use]
pub fn documents_candidates() -> Vec<PathBuf> {
    let mut candidates: Vec<PathBuf> = Vec::new();
    for variable in [
        "OneDrive",
        "OneDriveCommercial",
        "OneDriveConsumer",
        "USERPROFILE",
    ] {
        let Some(root) = std::env::var_os(variable) else {
            continue;
        };
        let candidate = PathBuf::from(root).join("Documents");
        if !candidates.contains(&candidate) {
            candidates.push(candidate);
        }
    }
    candidates
}

/// Failure to derive the game client's conventional Workshop location.
#[derive(Clone, Debug, Eq, Error, PartialEq)]
pub enum ClientPathErr {
    /// The supplied Documents path was not usable for deterministic derivation.
    #[error("invalid Documents path '{path}': {message}")]
    InvalidDocuments {
        /// Rejected Documents path.
        path: PathBuf,
        /// Validation detail.
        message: &'static str,
    },
    /// The Windows Documents known-folder lookup failed.
    #[error("Windows Documents known-folder lookup failed: {code:#010x}")]
    KnownFolder {
        /// HRESULT returned by Windows.
        code: i32,
    },
    /// Windows returned an unusable known-folder string.
    #[error("Windows Documents known-folder path is invalid: {message}")]
    KnownFolderShape {
        /// Shape mismatch detail.
        message: &'static str,
    },
    /// More than one equally supported client location was found.
    #[error(fmt = fmt_ambiguous)]
    Ambiguous {
        /// Equally supported download-directory candidates.
        candidates: Vec<PathBuf>,
    },
    /// No default profile directory exists for the product and the known
    /// folder could not name where one would be created.
    #[error(
        "no default profile directory exists for {product} and Windows could not say where \
         Documents is"
    )]
    ProfileNotFound {
        /// Product folder name below `My Games`.
        product: String,
    },
    /// The host has no supported Arma Reforger client location convention.
    #[error("the conventional Arma Reforger client directory is available only on Windows")]
    UnsupportedHost,
}

fn fmt_ambiguous(
    candidates: &[PathBuf],
    formatter: &mut std::fmt::Formatter<'_>,
) -> std::fmt::Result {
    write!(
        formatter,
        "more than one conventional Reforger client directory has equal evidence: {}",
        candidates
            .iter()
            .map(|path| format!("'{}'", path.display()))
            .collect::<Vec<_>>()
            .join(", ")
    )
}

#[cfg(test)]
#[expect(
    clippy::expect_used,
    reason = "filesystem fixture setup stops immediately with explicit Documents-path context"
)]
mod tests {
    use super::*;

    #[test]
    fn explicit_documents_must_be_absolute_and_non_empty() {
        for rejected in [PathBuf::new(), PathBuf::from("relative/Documents")] {
            assert_eq!(
                ClientWorkshop::from_documents(&rejected),
                Err(ClientPathErr::InvalidDocuments {
                    path: rejected,
                    message: "Documents path must be absolute and non-empty",
                })
            );
        }
    }

    #[test]
    fn explicit_documents_derives_paths_without_requiring_them_to_exist() {
        let temp = tempfile::tempdir().expect("create Documents fixture root");
        let documents = temp.path().join("not-created-documents");

        let workshop = ClientWorkshop::from_documents(&documents)
            .expect("an absolute path derives without requiring existence");

        assert_eq!(workshop.documents(), documents);
        assert_eq!(
            workshop.download_directory(),
            documents.join("My Games").join("ArmaReforger")
        );
        assert_eq!(
            workshop.addons_root(),
            documents
                .join("My Games")
                .join("ArmaReforger")
                .join("addons")
        );
    }

    /// Asserted as properties rather than against a fixed list, because the
    /// function reads the real environment and the set of variables present
    /// is a fact about the machine, not about this code. Both properties
    /// hold on a host with none of them set, where the result is empty.
    #[test]
    fn every_documents_candidate_is_distinct_and_names_documents() {
        let candidates = documents_candidates();
        for candidate in &candidates {
            assert_eq!(
                candidate.file_name().and_then(|name| name.to_str()),
                Some("Documents"),
                "{} does not name a Documents folder",
                candidate.display()
            );
        }
        // `OneDrive` and `OneDriveConsumer` routinely hold the same value,
        // and a caller that takes the first existing candidate would
        // otherwise probe one directory twice while believing it had two.
        let mut distinct = candidates.clone();
        distinct.sort();
        distinct.dedup();
        assert_eq!(distinct.len(), candidates.len(), "{candidates:?}");
    }
}
