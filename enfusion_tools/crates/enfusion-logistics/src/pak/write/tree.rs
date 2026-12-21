use std::{collections::BTreeMap, path::Path};

use super::*;

pub struct WriteTree<C> {
    pub root: WriteNode<C>,
}

pub struct WriteNode<C> {
    pub name: String,
    pub kind: WriteKind<C>,
}

pub enum WriteKind<C> {
    Directory(BTreeMap<String, WriteNode<C>>),
    File {
        content: C,
        len: u32,
        archive_offset: Option<u32>,
    },
}

#[derive(Clone, Copy, Debug, Default, Eq, PartialEq)]
pub struct WriteStats {
    pub files: usize,
    pub directories: usize,
    pub input_bytes: u64,
}

impl<C> WriteTree<C> {
    pub const fn empty() -> Self {
        Self {
            root: WriteNode {
                name: String::new(),
                kind: WriteKind::Directory(BTreeMap::new()),
            },
        }
    }

    pub const fn from_root(root: WriteNode<C>) -> Self {
        Self { root }
    }

    pub fn insert(
        &mut self,
        components: &[String],
        content: C,
        len: u32,
        virtual_path: &str,
    ) -> Result<(), PakWriteErr> {
        self.root.insert(components, content, len, virtual_path)
    }
}

impl<C> WriteNode<C> {
    #[expect(
        clippy::expect_used,
        reason = "PakVirtualPath construction establishes at least one component before tree insertion"
    )]
    fn insert(
        &mut self,
        components: &[String],
        content: C,
        len: u32,
        virtual_path: &str,
    ) -> Result<(), PakWriteErr> {
        let WriteKind::Directory(children) = &mut self.kind else {
            return Err(PakWriteErr::PathConflict {
                virtual_path: virtual_path.to_owned(),
                existing_kind: "file",
            });
        };
        let (name, remaining) = components
            .split_first()
            .expect("validated virtual paths contain at least one component");
        if remaining.is_empty() {
            if let Some(existing) = children.get(name) {
                return Err(PakWriteErr::PathConflict {
                    virtual_path: virtual_path.to_owned(),
                    existing_kind: existing.kind.label(),
                });
            }
            children.insert(
                name.clone(),
                Self {
                    name: name.clone(),
                    kind: WriteKind::File {
                        content,
                        len,
                        archive_offset: None,
                    },
                },
            );
            return Ok(());
        }

        let child = children.entry(name.clone()).or_insert_with(|| Self {
            name: name.clone(),
            kind: WriteKind::Directory(BTreeMap::new()),
        });
        child.insert(remaining, content, len, virtual_path)
    }

    pub fn stats(&self, archive: &Path, is_root: bool) -> Result<WriteStats, PakWriteErr> {
        match &self.kind {
            WriteKind::Directory(children) => {
                let mut stats = WriteStats {
                    directories: usize::from(!is_root),
                    ..WriteStats::default()
                };
                for child in children.values() {
                    let child_stats = child.stats(archive, false)?;
                    stats.files = stats.files.checked_add(child_stats.files).ok_or_else(|| {
                        PakWriteErr::ArchiveLimit {
                            archive: archive.to_path_buf(),
                            reason: "file count exceeds usize",
                        }
                    })?;
                    stats.directories = stats
                        .directories
                        .checked_add(child_stats.directories)
                        .ok_or_else(|| PakWriteErr::ArchiveLimit {
                            archive: archive.to_path_buf(),
                            reason: "directory count exceeds usize",
                        })?;
                    stats.input_bytes = stats
                        .input_bytes
                        .checked_add(child_stats.input_bytes)
                        .ok_or_else(|| PakWriteErr::ArchiveLimit {
                            archive: archive.to_path_buf(),
                            reason: "input byte count exceeds u64",
                        })?;
                }
                Ok(stats)
            }
            WriteKind::File { len, .. } => Ok(WriteStats {
                files: 1,
                directories: 0,
                input_bytes: u64::from(*len),
            }),
        }
    }

    pub fn encoded_len(&self, archive: &Path) -> Result<u64, PakWriteErr> {
        let own_len = match &self.kind {
            WriteKind::Directory(_) => 6_u64,
            WriteKind::File { .. } => 26_u64,
        }
        .checked_add(
            u64::try_from(self.name.len()).map_err(|_| PakWriteErr::ArchiveLimit {
                archive: archive.to_path_buf(),
                reason: "entry name length exceeds u64",
            })?,
        )
        .ok_or_else(|| PakWriteErr::ArchiveLimit {
            archive: archive.to_path_buf(),
            reason: "file index length exceeds u64",
        })?;
        match &self.kind {
            WriteKind::Directory(children) => {
                u32::try_from(children.len()).map_err(|_| PakWriteErr::ArchiveLimit {
                    archive: archive.to_path_buf(),
                    reason: "directory child count exceeds u32",
                })?;
                children.values().try_fold(own_len, |length, child| {
                    length
                        .checked_add(child.encoded_len(archive)?)
                        .ok_or_else(|| PakWriteErr::ArchiveLimit {
                            archive: archive.to_path_buf(),
                            reason: "file index length exceeds u64",
                        })
                })
            }
            WriteKind::File { .. } => Ok(own_len),
        }
    }
}

impl<C> WriteKind<C> {
    const fn label(&self) -> &'static str {
        match self {
            Self::Directory(_) => "directory",
            Self::File { .. } => "file",
        }
    }
}
