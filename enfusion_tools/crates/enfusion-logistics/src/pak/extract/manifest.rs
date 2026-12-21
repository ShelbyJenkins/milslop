use std::{
    fs::OpenOptions,
    io::{BufWriter, Write},
    path::Path,
};

use serde::Serialize;

use super::*;

const MANIFEST_FORMAT_REVISION: u32 = 1;

pub struct ManifestWriter;

#[derive(Serialize)]
struct Manifest<'a> {
    format_revision: u32,
    entries: Vec<ManifestEntry<'a>>,
}

/// One entry of the persisted extraction manifest.
///
/// `decompressed_len` stays an exact integer even though
/// [`PakExtractedEntry::decompressed_len`] reports a [`ByteSize`]. The
/// manifest is a versioned machine artifact read back to verify an
/// extraction, so its lengths have to survive a round trip; a rendered
/// `1.2 MB` would not.
#[derive(Serialize)]
struct ManifestEntry<'a> {
    archive_namespace: &'a str,
    virtual_path: &'a str,
    extracted_path: &'a str,
    decompressed_len: u64,
    sha256: Option<&'a str>,
}

impl ManifestWriter {
    pub fn write(root: &Path, entries: &[PakExtractedEntry]) -> Result<(), PakExtractErr> {
        let path = root.join(PAK_EXTRACTION_MANIFEST);
        let file = OpenOptions::new()
            .write(true)
            .create_new(true)
            .open(&path)
            .map_err(|source| PakExtractErr::Io {
                operation: "create the extraction manifest",
                path: path.clone(),
                source,
            })?;
        let manifest = Manifest {
            format_revision: MANIFEST_FORMAT_REVISION,
            entries: entries
                .iter()
                .map(|entry| ManifestEntry {
                    archive_namespace: &entry.archive_namespace,
                    virtual_path: &entry.virtual_path,
                    extracted_path: &entry.relative_slash_path,
                    decompressed_len: entry.decompressed_len.as_u64(),
                    sha256: entry.sha256.as_deref(),
                })
                .collect(),
        };
        let mut writer = BufWriter::new(file);
        serde_json::to_writer_pretty(&mut writer, &manifest).map_err(|source| {
            PakExtractErr::Manifest {
                path: path.clone(),
                source,
            }
        })?;
        writer
            .write_all(b"\n")
            .map_err(|source| PakExtractErr::Io {
                operation: "write the extraction manifest",
                path: path.clone(),
                source,
            })?;
        writer.flush().map_err(|source| PakExtractErr::Io {
            operation: "flush the extraction manifest",
            path: path.clone(),
            source,
        })?;
        writer
            .get_ref()
            .sync_all()
            .map_err(|source| PakExtractErr::Io {
                operation: "sync the extraction manifest",
                path,
                source,
            })
    }
}
