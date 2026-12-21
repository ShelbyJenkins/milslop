use std::{
    fmt::Write as _,
    fs::{self, OpenOptions},
    io::{BufWriter, Read, Write},
    num::NonZeroUsize,
    path::Path,
    sync::{
        atomic::{AtomicBool, Ordering},
        mpsc,
    },
    thread,
};

use sha2::{Digest, Sha256};

use super::{output::ExtractionOutput, plan::PlannedEntry, *};

const COPY_BUFFER_BYTES: usize = 64 * 1024;

/// The most threads extraction will use when the caller does not choose.
///
/// Writing an entry is dominated by the per-file create and close, which is
/// kernel work on the containing directory rather than bandwidth, so it
/// scales with threads but sub-linearly: the directory index and any scanning
/// filter driver serialize part of the same path. Past a handful of threads
/// the contention grows faster than the throughput, so a large core count is
/// not spent in full.
const MAX_EXTRACTION_THREADS: usize = 8;

// Extraction hands slices of its plan to scoped threads that share the
// catalog. That is sound only while the catalog can be shared and an entry
// can move, and both come from types this crate does not own.
const _: () = {
    const fn assert_sync<T: Sync>() {}
    const fn assert_send<T: Send>() {}
    assert_sync::<PakFiles>();
    assert_send::<PakEntry<'static>>();
};

pub struct EntryWriter;

impl EntryWriter {
    /// Writes the whole plan and returns the inventory in plan order.
    ///
    /// The plan is split into contiguous batches, one per thread. Two properties
    /// of planning make that safe without any lock over the output: every
    /// destination was proved unique before the first write, so no two threads
    /// target one file, and directory creation already treats an existing
    /// directory as success, so threads may race to create a shared parent.
    ///
    /// Progress is reported by the calling thread rather than the writers, which
    /// keeps the observer off the concurrency and out of the public bounds. Each
    /// completed entry travels back over a channel, is placed at its planned
    /// index, and is reported from there. Placement by index is what makes the
    /// returned inventory independent of completion order, and therefore of the
    /// thread count.
    #[expect(
        clippy::expect_used,
        reason = "writer indices and byte totals come from the complete overflow-checked extraction plan"
    )]
    pub fn write(
        root: &Path,
        planned: Vec<PlannedEntry<'_>>,
        include_hash: bool,
        planned_bytes: u64,
        observe: &mut dyn FnMut(PakExtractProgress<'_>),
    ) -> Result<Vec<PakExtractedEntry>, PakExtractErr> {
        let planned_files = planned.len();
        let Some(planned_files) = NonZeroUsize::new(planned_files) else {
            return Ok(Vec::new());
        };
        let threads = Self::threads().min(planned_files);
        let batch_size = planned_files.get().div_ceil(threads.get());

        let mut indexed = planned.into_iter().enumerate();
        let batches = (0..threads.get())
            .map(|_| indexed.by_ref().take(batch_size).collect::<Vec<_>>())
            .take_while(|batch| !batch.is_empty())
            .collect::<Vec<_>>();

        // A failing writer stops the others rather than letting them extract the
        // rest of a build that is already going to be discarded.
        let abandoned = AtomicBool::new(false);
        let mut placed = (0..planned_files.get())
            .map(|_| None)
            .collect::<Vec<Option<PakExtractedEntry>>>();
        let mut written_files = 0_usize;
        let mut written_bytes = 0_u64;

        thread::scope(|scope| {
            let (send, receive) = mpsc::channel::<(usize, PakExtractedEntry)>();
            let mut writers = Vec::with_capacity(threads.get());
            for batch in batches {
                let send = send.clone();
                let abandoned = &abandoned;
                writers.push(scope.spawn(move || -> Result<(), PakExtractErr> {
                    for (index, item) in batch {
                        if abandoned.load(Ordering::Relaxed) {
                            return Ok(());
                        }
                        let sha256 = match Self::write_entry(root, &item, include_hash) {
                            Ok(sha256) => sha256,
                            Err(error) => {
                                abandoned.store(true, Ordering::Relaxed);
                                return Err(error);
                            }
                        };
                        let written = PakExtractedEntry {
                            archive_path: item.entry.archive_path().to_path_buf(),
                            archive_namespace: item.archive_namespace.as_str().to_owned(),
                            virtual_path: item.entry.path().to_owned(),
                            relative_path: item.relative_path,
                            relative_slash_path: item.relative_slash_path,
                            decompressed_len: ByteSize::b(item.entry.len()),
                            sha256,
                        };
                        if send.send((index, written)).is_err() {
                            return Ok(());
                        }
                    }
                    Ok(())
                }));
            }
            // The receive loop below ends when every sender is gone, so the one
            // held here has to go first or it waits on itself.
            drop(send);

            while let Ok((index, written)) = receive.recv() {
                written_files = written_files
                    .checked_add(1)
                    .expect("each completion belongs to one slot in the planned file count");
                written_bytes = written_bytes
                    .checked_add(written.decompressed_len.as_u64())
                    .expect("planned bytes summed without overflow before the first write");
                let slot = placed
                    .get_mut(index)
                    .expect("writer indices originate from enumeration of the placement vector");
                let written = slot.insert(written);
                observe(PakExtractProgress {
                    written,
                    written_files,
                    planned_files: planned_files.get(),
                    written_bytes,
                    planned_bytes,
                });
            }

            for writer in writers {
                // A writer that panicked keeps panicking in the caller, which is
                // what a panic inside the serial loop used to do.
                match writer.join() {
                    Ok(result) => result?,
                    Err(panic) => std::panic::resume_unwind(panic),
                }
            }
            Ok(())
        })?;

        let extracted = placed
            .into_iter()
            .collect::<Option<Vec<_>>>()
            .expect("every planned entry was placed, because no writer stopped without an error");
        debug_assert_eq!(
            extracted.len(),
            planned_files.get(),
            "the extraction inventory lost or gained an entry against its plan"
        );
        debug_assert_eq!(
            written_bytes, planned_bytes,
            "the extraction wrote a different byte total than its plan predicted"
        );
        Ok(extracted)
    }

    #[expect(
        clippy::expect_used,
        reason = "available parallelism and the configured maximum are both nonzero"
    )]
    fn threads() -> NonZeroUsize {
        let available = thread::available_parallelism().unwrap_or(NonZeroUsize::MIN);
        NonZeroUsize::new(available.get().min(MAX_EXTRACTION_THREADS))
            .expect("both operands of the minimum are nonzero")
    }

    #[expect(
        clippy::expect_used,
        reason = "Read cannot report more initialized bytes than the buffer it received"
    )]
    fn write_entry(
        root: &Path,
        item: &PlannedEntry<'_>,
        include_hash: bool,
    ) -> Result<Option<String>, PakExtractErr> {
        let mut reader = item.entry.open().map_err(PakExtractErr::Pak)?;
        let Some(parent) = item.relative_path.parent() else {
            return Err(PakExtractErr::InvalidDestination {
                path: item.relative_path.clone(),
                reason: "entry destination has no parent",
            });
        };
        ExtractionOutput::ensure_directory_chain(root, parent)?;
        let output_path = root.join(&item.relative_path);
        debug_assert!(output_path.starts_with(root));
        let file = OpenOptions::new()
            .write(true)
            .create_new(true)
            .open(&output_path)
            .map_err(|source| PakExtractErr::Io {
                operation: "create an extracted file",
                path: output_path.clone(),
                source,
            })?;
        let mut writer = BufWriter::new(file);
        let result = (|| {
            let read_limit = item.entry.len().saturating_add(1);
            let mut limited = (&mut reader).take(read_limit);
            let mut buffer = vec![0_u8; COPY_BUFFER_BYTES];
            let mut actual = 0_u64;
            let mut hasher = include_hash.then(Sha256::new);
            loop {
                let count = limited
                    .read(&mut buffer)
                    .map_err(|source| PakExtractErr::Io {
                        operation: "read a decompressed PAK entry",
                        path: item.entry.archive_path().to_path_buf(),
                        source,
                    })?;
                if count == 0 {
                    break;
                }
                let bytes = buffer
                    .get(..count)
                    .expect("Read returned a count within the supplied buffer");
                writer
                    .write_all(bytes)
                    .map_err(|source| PakExtractErr::Io {
                        operation: "write an extracted file",
                        path: output_path.clone(),
                        source,
                    })?;
                if let Some(hasher) = &mut hasher {
                    hasher.update(bytes);
                }
                let count = u64::try_from(count).map_err(|_| PakExtractErr::LengthOverflow {
                    archive: item.entry.archive_path().to_path_buf(),
                    virtual_path: item.entry.path().to_owned(),
                })?;
                actual =
                    actual
                        .checked_add(count)
                        .ok_or_else(|| PakExtractErr::LengthOverflow {
                            archive: item.entry.archive_path().to_path_buf(),
                            virtual_path: item.entry.path().to_owned(),
                        })?;
            }
            writer.flush().map_err(|source| PakExtractErr::Io {
                operation: "flush an extracted file",
                path: output_path.clone(),
                source,
            })?;
            if actual != item.entry.len() {
                return Err(PakExtractErr::LengthMismatch {
                    archive: item.entry.archive_path().to_path_buf(),
                    virtual_path: item.entry.path().to_owned(),
                    expected: item.entry.len(),
                    actual,
                });
            }
            writer
                .get_ref()
                .sync_all()
                .map_err(|source| PakExtractErr::Io {
                    operation: "sync an extracted file",
                    path: output_path.clone(),
                    source,
                })?;
            Ok(hasher.map(|hasher| {
                let mut hex = String::new();
                for byte in hasher.finalize() {
                    let _ = write!(hex, "{byte:02x}");
                }
                hex
            }))
        })();

        if result.is_err() {
            drop(writer);
            let _ = fs::remove_file(&output_path);
        }
        result
    }
}
