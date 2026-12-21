use std::{
    fs::{self, OpenOptions},
    io::{self, Read},
    path::Path,
};

use super::{
    content::{ReaderContent, WriteContent},
    encoder::PakEncoder,
    filesystem::PackFilesystem,
    tree::{WriteNode, WriteTree},
    *,
};

pub struct ArchiveWriter;

impl ArchiveWriter {
    pub fn write<R: Read, I: IntoIterator<Item = PakWriteEntry<R>>>(
        destination: &Path,
        entries: I,
    ) -> Result<PakWriteOutcome, PakWriteErr> {
        let destination = PackFilesystem::validate_output(destination)?;
        let mut tree = WriteTree::empty();
        for entry in entries {
            let PakWriteEntry {
                virtual_path,
                decompressed_len,
                reader,
            } = entry;
            let path = virtual_path.as_str().to_owned();
            let components = virtual_path
                .relative_slash_path()
                .split('/')
                .map(str::to_owned)
                .collect::<Vec<_>>();
            tree.insert(
                &components,
                ReaderContent {
                    virtual_path: path.clone(),
                    reader,
                },
                decompressed_len,
                &path,
            )?;
        }
        Self::write_tree(&destination, tree)
    }

    pub fn pack_directory(
        source: &Path,
        destination: &Path,
    ) -> Result<PakWriteOutcome, PakWriteErr> {
        let source = PackFilesystem::validate_source(source)?;
        let destination = PackFilesystem::validate_output(destination)?;
        if destination.starts_with(&source) {
            return Err(PakWriteErr::InvalidOutput {
                path: destination,
                reason: "archive output must be outside the source directory",
            });
        }
        let root = PackFilesystem::scan_root(&source)?;
        Self::write_tree(&destination, WriteTree::from_root(root))
    }

    fn write_tree<C: WriteContent>(
        destination: &Path,
        mut tree: WriteTree<C>,
    ) -> Result<PakWriteOutcome, PakWriteErr> {
        let stats = tree.root.stats(destination, true)?;
        Self::validate_archive_size(destination, &tree.root, stats.input_bytes)?;
        let mut output = OpenOptions::new()
            .write(true)
            .create_new(true)
            .open(destination)
            .map_err(|source| {
                if source.kind() == io::ErrorKind::AlreadyExists {
                    PakWriteErr::OutputExists {
                        path: destination.to_path_buf(),
                    }
                } else {
                    PakWriteErr::Io {
                        operation: "create the PAK archive",
                        path: destination.to_path_buf(),
                        source,
                    }
                }
            })?;
        let result = (|| {
            PakEncoder::new(destination, &mut output).encode(&mut tree.root)?;
            output.sync_all().map_err(|source| PakWriteErr::Io {
                operation: "sync the PAK archive",
                path: destination.to_path_buf(),
                source,
            })
        })();
        if let Err(error) = result {
            drop(output);
            let _ = fs::remove_file(destination);
            return Err(error);
        }
        Ok(PakWriteOutcome {
            archive_path: destination.to_path_buf(),
            file_count: stats.files,
            directory_count: stats.directories,
            input_bytes: stats.input_bytes,
        })
    }

    fn validate_archive_size<C>(
        archive: &Path,
        root: &WriteNode<C>,
        input_bytes: u64,
    ) -> Result<(), PakWriteErr> {
        let index_len = root.encoded_len(archive)?;
        let form_len = 56_u64
            .checked_add(input_bytes)
            .and_then(|length| length.checked_add(index_len))
            .ok_or_else(|| PakWriteErr::ArchiveLimit {
                archive: archive.to_path_buf(),
                reason: "encoded archive length exceeds u64",
            })?;
        u32::try_from(form_len).map_err(|_| PakWriteErr::ArchiveLimit {
            archive: archive.to_path_buf(),
            reason: "encoded archive exceeds the FORM u32 length",
        })?;
        u32::try_from(index_len).map_err(|_| PakWriteErr::ArchiveLimit {
            archive: archive.to_path_buf(),
            reason: "encoded file index exceeds the FILE u32 length",
        })?;
        Ok(())
    }
}
