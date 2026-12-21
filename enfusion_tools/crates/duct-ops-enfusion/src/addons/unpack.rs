//! duct-ops-enfusion - Installed add-on extraction
//! ==============================================

use enfusion_logistics::pak::{PakExtractErr, PakExtractOptions, PakFiles};

use super::*;

#[derive(Debug, Serialize)]
#[serde(tag = "state", rename = "extracted")]
pub struct Extraction {
    pub id: ModId,
    pub source: String,
    pub root: String,
    pub file_count: usize,
    pub total_bytes: String,
}

impl Extraction {
    pub fn extract(
        id: ModId,
        target_directory: &AbsolutePath,
        path: Option<&AbsolutePath>,
        addon_dirs: &[AbsolutePath],
    ) -> Result<Self, Refusal> {
        let inventory = inventory::scan(addon_dirs)?;
        let addon = match path {
            Some(path) => inventory.lookup_by_path(path)?,
            None => inventory.lookup_by_id(id)?,
        };
        if addon.id() != id {
            return Err(Refusal::IdentityMismatch {
                path: EnginePath::plain(addon.path()),
                requested: id,
                found: addon.id(),
            });
        }
        let archives = PakFiles::from_addons_dir(addon.path()).map_err(PakExtractErr::Pak)?;
        let extraction = archives.extract(target_directory.as_ref(), PakExtractOptions::new())?;
        Ok(Self {
            id,
            source: EnginePath::plain(addon.path()),
            root: EnginePath::plain(extraction.root()),
            file_count: extraction.file_count(),
            total_bytes: extraction.total_bytes().display().si().to_string(),
        })
    }
}
