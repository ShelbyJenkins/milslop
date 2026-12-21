//! enfusion-logistics - Packed content index
//! =========================================
//!
//! Answers one question the Workbench NET API cannot: *is this address
//! shipped inside a `.pak`?*
//!
//! `GetResourceInfo` resolves through loose `.meta` files on disk and a `.pak`
//! ships none, so no address form reaches shipped content — the handler is a
//! source-project tool. Worse, it answers the identical `Resource not found`
//! for packed content, an absent path, and an unregistered file alike, so the
//! reply cannot be read for the cause. Without an out-of-band answer a caller
//! is left guessing, and the guess that used to be made — "not registered, go
//! register it" — is unusable advice for content that lives in an archive.
//!
//! This index is that out-of-band answer. It sits in `game_data` rather than
//! [`crate::pak`] because that module deliberately stops short of it:
//! "archive provenance and exact virtual paths are retained; callers own
//! game-specific selection, precedence, and interpretation policy". Mapping a
//! Workbench resource address onto a PAK virtual path is exactly that
//! interpretation.
//!
//! **No precedence is applied.** One virtual path can appear in several
//! archives, and a lookup returns all of them. Choosing between them is a
//! policy this index refuses to invent on the caller's behalf, for the same
//! reason [`crate::pak`] refuses to invent it here.

use std::{
    collections::BTreeMap,
    path::{Path, PathBuf},
};

use crate::pak::{PakErr, PakFiles};
use thiserror::Error;

/// The installed archives could not be indexed.
#[derive(Debug, Error)]
pub enum PackedIndexErr {
    #[error("could not read the installed archives under {addons_dir}")]
    Archives {
        addons_dir: PathBuf,
        #[source]
        source: PakErr,
    },
}

/// Which archives contain a given virtual path.
#[derive(Debug, Clone, Default)]
pub struct PackedIndex {
    /// Lowercased `/`-rooted virtual path to the archives carrying it.
    ///
    /// Lowercased because Enfusion resource addressing is case-insensitive on
    /// Windows and callers routinely mix cases; the archive names are kept as
    /// they appear on disk.
    entries: BTreeMap<String, Vec<String>>,
    archive_count: usize,
}

impl PackedIndex {
    /// Index every archive under an installation's `addons` directory.
    ///
    /// Cost is one pass over the archive tables, not over their contents, but
    /// it is not free — the base game ships tens of thousands of entries
    /// across eighteen archives. Build once and hold it.
    pub fn build(addons_dir: &Path) -> Result<Self, PackedIndexErr> {
        let archives =
            PakFiles::from_addons_dir(addons_dir).map_err(|source| PackedIndexErr::Archives {
                addons_dir: addons_dir.to_path_buf(),
                source,
            })?;
        let archive_count = archives.archive_count();
        let mut entries: BTreeMap<String, Vec<String>> = BTreeMap::new();
        for entry in archives.files() {
            let archive = entry.archive_path().file_name().map_or_else(
                || entry.archive_path().display().to_string(),
                |name| name.to_string_lossy().into_owned(),
            );
            let key = entry.path().to_ascii_lowercase();
            let carriers = entries.entry(key).or_default();
            if !carriers.contains(&archive) {
                carriers.push(archive);
            }
        }
        Ok(Self {
            entries,
            archive_count,
        })
    }

    /// Build from explicit `(virtual path, archive)` pairs.
    ///
    /// The archive-reading path is only one source of these; this exists so a
    /// caller can index from a manifest it already holds, and so the lookup
    /// behavior is testable without an installed game.
    pub fn from_pairs<I, P, A>(pairs: I) -> Self
    where
        I: IntoIterator<Item = (P, A)>,
        P: AsRef<str>,
        A: Into<String>,
    {
        let mut entries: BTreeMap<String, Vec<String>> = BTreeMap::new();
        let mut archives: Vec<String> = Vec::new();
        for (path, archive) in pairs {
            let archive = archive.into();
            if !archives.contains(&archive) {
                archives.push(archive.clone());
            }
            let carriers = entries
                .entry(path.as_ref().to_ascii_lowercase())
                .or_default();
            if !carriers.contains(&archive) {
                carriers.push(archive);
            }
        }
        Self {
            archive_count: archives.len(),
            entries,
        }
    }

    /// Archives carrying this address, empty when it is not packed.
    ///
    /// An empty slice is a real answer — "consulted, and this is not shipped
    /// content" — and callers must not conflate it with never having asked.
    #[must_use]
    pub fn lookup(&self, address: &str) -> &[String] {
        Self::normalize(address).map_or(&[], |key| {
            self.entries.get(&key).map_or(&[][..], Vec::as_slice)
        })
    }

    /// Number of archives indexed.
    #[must_use]
    pub const fn archive_count(&self) -> usize {
        self.archive_count
    }

    /// Number of distinct virtual paths indexed.
    #[must_use]
    pub fn len(&self) -> usize {
        self.entries.len()
    }

    #[must_use]
    pub fn is_empty(&self) -> bool {
        self.entries.is_empty()
    }

    /// Map a Workbench resource address onto a PAK virtual path.
    ///
    /// Handles the three shapes a resource address arrives in:
    ///
    /// - `{63890962B5851224}Assets/.../Apis.emat` — a `ResourceName`, whose
    ///   GUID belongs to the resource and says nothing about the archive.
    /// - `$ArmaReforger:worlds/.../MainMenuWorld.ent` — an add-on prefixed
    ///   path, the form `GetWorldPath()` reports.
    /// - `worlds/.../MainMenuWorld.ent` — bare, either separator.
    #[must_use]
    pub fn normalize(address: &str) -> Option<String> {
        let address = address.trim();
        let relative = if let Some(rest) = address.strip_prefix('{') {
            rest.split_once('}').map(|(_, path)| path)?
        } else if let Some(rest) = address.strip_prefix('$') {
            rest.split_once(':').map(|(_, path)| path)?
        } else {
            address
        };
        let relative = relative.replace('\\', "/");
        let relative = relative.trim_start_matches('/');
        if relative.is_empty() {
            return None;
        }
        Some(format!("/{}", relative.to_ascii_lowercase()))
    }
}

#[cfg(test)]
mod tests {
    use super::PackedIndex;

    #[test]
    fn a_resource_name_drops_its_guid() {
        assert_eq!(
            PackedIndex::normalize("{63890962B5851224}Assets/Animals/Apis/Data/Apis.emat"),
            Some("/assets/animals/apis/data/apis.emat".to_string())
        );
    }

    #[test]
    fn an_addon_prefixed_path_drops_its_prefix() {
        assert_eq!(
            PackedIndex::normalize("$ArmaReforger:worlds/MainMenuWorld/MainMenuWorld.ent"),
            Some("/worlds/mainmenuworld/mainmenuworld.ent".to_string())
        );
    }

    #[test]
    fn separators_and_case_are_normalised() {
        assert_eq!(
            PackedIndex::normalize(r"Worlds\MainMenuWorld\MainMenuWorld.ent"),
            PackedIndex::normalize("worlds/mainmenuworld/mainmenuworld.ent")
        );
    }

    #[test]
    fn an_unterminated_guid_is_not_an_address() {
        assert_eq!(PackedIndex::normalize("{63890962B5851224"), None);
        assert_eq!(PackedIndex::normalize("{}"), None);
        assert_eq!(PackedIndex::normalize(""), None);
    }

    /// One virtual path can be carried by several archives, and the index
    /// reports all of them rather than choosing.
    #[test]
    fn every_carrying_archive_is_reported() {
        let index = PackedIndex::from_pairs([
            ("/worlds/a.ent", "ArmaReforger.pak"),
            ("/worlds/a.ent", "ArmaReforger_patch.pak"),
            ("/worlds/b.ent", "ArmaReforger.pak"),
        ]);
        assert_eq!(
            index.lookup("{ABCDEF0123456789}worlds/a.ent"),
            ["ArmaReforger.pak", "ArmaReforger_patch.pak"]
        );
        assert_eq!(index.archive_count(), 2);
        assert_eq!(index.len(), 2);
    }

    /// "Consulted, and not shipped" is a real answer, distinct from not asking.
    #[test]
    fn an_unpacked_address_looks_up_empty() {
        let index = PackedIndex::from_pairs([("/worlds/a.ent", "ArmaReforger.pak")]);
        let expected: &[String] = &[];
        assert_eq!(index.lookup("worlds/nothing_here.ent"), expected);
    }
}
