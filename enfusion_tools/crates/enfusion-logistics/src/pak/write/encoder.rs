use std::{
    fs::File,
    io::{Seek, SeekFrom, Write},
    path::Path,
};

use super::{
    content::WriteContent,
    tree::{WriteKind, WriteNode},
    *,
};

const PAK_VERSION: u32 = 0x0001_0003;
const HEAD_PAYLOAD_LEN: u32 = 0x1c;
const FIXED_TIMESTAMP: u32 = 0x0042_0000;
const FORM_LENGTH_OFFSET: u64 = 4;
const DATA_LENGTH_OFFSET: u64 = 52;

pub struct PakEncoder<'a> {
    archive_path: &'a Path,
    output: &'a mut File,
}

impl<'a> PakEncoder<'a> {
    pub const fn new(archive_path: &'a Path, output: &'a mut File) -> Self {
        Self {
            archive_path,
            output,
        }
    }

    pub fn encode<C: WriteContent>(&mut self, root: &mut WriteNode<C>) -> Result<(), PakWriteErr> {
        self.write_all(b"FORM")?;
        self.write_be_u32(0)?;
        self.write_all(b"PAC1")?;
        self.write_all(b"HEAD")?;
        self.write_be_u32(HEAD_PAYLOAD_LEN)?;
        self.write_le_u32(PAK_VERSION)?;
        self.write_all(&[0; 24])?;
        self.write_all(b"DATA")?;
        self.write_be_u32(0)?;

        let data_start = self.position()?;
        self.write_entry_data(root, "/")?;
        let data_end = self.position()?;
        let data_len =
            data_end
                .checked_sub(data_start)
                .ok_or_else(|| PakWriteErr::ArchiveLimit {
                    archive: self.archive_path.to_path_buf(),
                    reason: "DATA write position moved before its start",
                })?;
        let data_len = u32::try_from(data_len).map_err(|_| PakWriteErr::ArchiveLimit {
            archive: self.archive_path.to_path_buf(),
            reason: "DATA chunk length exceeds u32",
        })?;
        self.patch_be_u32(DATA_LENGTH_OFFSET, data_len)?;

        self.write_all(b"FILE")?;
        let file_length_offset = self.position()?;
        self.write_be_u32(0)?;
        let file_start = self.position()?;
        self.write_index(root)?;
        let file_end = self.position()?;
        let file_len =
            file_end
                .checked_sub(file_start)
                .ok_or_else(|| PakWriteErr::ArchiveLimit {
                    archive: self.archive_path.to_path_buf(),
                    reason: "FILE write position moved before its start",
                })?;
        let file_len = u32::try_from(file_len).map_err(|_| PakWriteErr::ArchiveLimit {
            archive: self.archive_path.to_path_buf(),
            reason: "FILE chunk length exceeds u32",
        })?;
        self.patch_be_u32(file_length_offset, file_len)?;

        let archive_end = self.position()?;
        let form_len = archive_end
            .checked_sub(8)
            .ok_or_else(|| PakWriteErr::ArchiveLimit {
                archive: self.archive_path.to_path_buf(),
                reason: "archive write position precedes the FORM header",
            })?;
        let form_len = u32::try_from(form_len).map_err(|_| PakWriteErr::ArchiveLimit {
            archive: self.archive_path.to_path_buf(),
            reason: "FORM chunk length exceeds u32",
        })?;
        self.patch_be_u32(FORM_LENGTH_OFFSET, form_len)?;
        self.output.flush().map_err(|source| PakWriteErr::Io {
            operation: "flush the PAK archive",
            path: self.archive_path.to_path_buf(),
            source,
        })
    }

    fn write_entry_data<C: WriteContent>(
        &mut self,
        node: &mut WriteNode<C>,
        parent: &str,
    ) -> Result<(), PakWriteErr> {
        let virtual_path = if node.name.is_empty() {
            "/".to_owned()
        } else if parent == "/" {
            format!("/{}", node.name)
        } else {
            format!("{parent}/{}", node.name)
        };
        match &mut node.kind {
            WriteKind::Directory(children) => {
                for child in children.values_mut() {
                    self.write_entry_data(child, &virtual_path)?;
                }
            }
            WriteKind::File {
                content,
                len,
                archive_offset,
            } => {
                let offset =
                    u32::try_from(self.position()?).map_err(|_| PakWriteErr::ArchiveLimit {
                        archive: self.archive_path.to_path_buf(),
                        reason: "file archive offset exceeds u32",
                    })?;
                *archive_offset = Some(offset);
                content.copy_to(self.output, &virtual_path, *len)?;
            }
        }
        Ok(())
    }

    #[expect(
        clippy::expect_used,
        reason = "encode writes every file body and assigns its offset before writing the index"
    )]
    fn write_index<C>(&mut self, node: &WriteNode<C>) -> Result<(), PakWriteErr> {
        let name_len = u8::try_from(node.name.len()).map_err(|_| PakWriteErr::ArchiveLimit {
            archive: self.archive_path.to_path_buf(),
            reason: "entry name length exceeds u8",
        })?;
        match &node.kind {
            WriteKind::Directory(children) => {
                self.write_all(&[0, name_len])?;
                self.write_all(node.name.as_bytes())?;
                let child_count =
                    u32::try_from(children.len()).map_err(|_| PakWriteErr::ArchiveLimit {
                        archive: self.archive_path.to_path_buf(),
                        reason: "directory child count exceeds u32",
                    })?;
                self.write_le_u32(child_count)?;
                for child in children.values() {
                    self.write_index(child)?;
                }
            }
            WriteKind::File {
                len,
                archive_offset,
                ..
            } => {
                let archive_offset = archive_offset
                    .expect("file offsets are assigned before the FILE chunk is written");
                self.write_all(&[1, name_len])?;
                self.write_all(node.name.as_bytes())?;
                self.write_le_u32(archive_offset)?;
                self.write_le_u32(*len)?;
                self.write_le_u32(*len)?;
                self.write_le_u32(0)?;
                self.write_le_u16(0)?;
                self.write_all(&[0, 0])?;
                self.write_le_u32(FIXED_TIMESTAMP)?;
            }
        }
        Ok(())
    }

    fn position(&mut self) -> Result<u64, PakWriteErr> {
        self.output
            .stream_position()
            .map_err(|source| PakWriteErr::Io {
                operation: "query the PAK write position",
                path: self.archive_path.to_path_buf(),
                source,
            })
    }

    fn patch_be_u32(&mut self, offset: u64, value: u32) -> Result<(), PakWriteErr> {
        let end = self.position()?;
        self.output
            .seek(SeekFrom::Start(offset))
            .map_err(|source| PakWriteErr::Io {
                operation: "seek while finalizing the PAK archive",
                path: self.archive_path.to_path_buf(),
                source,
            })?;
        self.write_be_u32(value)?;
        self.output
            .seek(SeekFrom::Start(end))
            .map_err(|source| PakWriteErr::Io {
                operation: "restore the PAK write position",
                path: self.archive_path.to_path_buf(),
                source,
            })?;
        Ok(())
    }

    fn write_all(&mut self, bytes: &[u8]) -> Result<(), PakWriteErr> {
        self.output
            .write_all(bytes)
            .map_err(|source| PakWriteErr::Io {
                operation: "write the PAK archive",
                path: self.archive_path.to_path_buf(),
                source,
            })
    }

    fn write_be_u32(&mut self, value: u32) -> Result<(), PakWriteErr> {
        self.write_all(&value.to_be_bytes())
    }

    fn write_le_u32(&mut self, value: u32) -> Result<(), PakWriteErr> {
        self.write_all(&value.to_le_bytes())
    }

    fn write_le_u16(&mut self, value: u16) -> Result<(), PakWriteErr> {
        self.write_all(&value.to_le_bytes())
    }
}
