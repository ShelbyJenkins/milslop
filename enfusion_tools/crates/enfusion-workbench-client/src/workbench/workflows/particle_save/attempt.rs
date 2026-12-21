//! Pending records prevent further Workbench mutations while a save is unresolved.

use std::{
    ffi::OsString,
    fs::{self, OpenOptions},
    io::{self, Read, Write},
    num::NonZeroU32,
    os::windows::{
        ffi::OsStringExt,
        fs::{MetadataExt, OpenOptionsExt},
    },
    path::{Path, PathBuf},
    ptr, slice,
};

use enfusion_logistics::launch::EnginePath;
use serde::{Deserialize, Serialize};
use windows_sys::Win32::{
    Globalization::lstrlenW,
    System::Com::CoTaskMemFree,
    UI::Shell::{FOLDERID_LocalAppData, SHGetKnownFolderPath},
};

use super::ParticleSaveAsErr;
use crate::workbench::workflows::world_bundle::WorldSaveEvidence;

const MAX_RECORD_BYTES: u64 = 4 * 1024 * 1024;

pub struct Attempt(PathBuf);

#[derive(Clone, Debug, Deserialize, Eq, PartialEq, Serialize)]
pub struct RegisteredEffect {
    pub resource: String,
    pub fingerprints: [[u8; 32]; 2],
}

#[derive(Eq, PartialEq)]
pub(super) struct ParticleAttempt {
    pub record: PathBuf,
    pub destination: PathBuf,
    pub bound: Option<RegisteredEffect>,
}

enum SaveEvidence {
    FreshParticle,
    BoundParticle(RegisteredEffect),
    World(WorldSaveEvidence),
}

#[derive(Deserialize, Serialize)]
struct AttemptRecord {
    pid: NonZeroU32,
    process_creation_time: u64,
    destination: PathBuf,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    world: Option<WorldSaveEvidence>,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    bound: Option<RegisteredEffect>,
}

impl Attempt {
    pub fn available_record(pid: NonZeroU32, created: u64) -> Result<PathBuf, ParticleSaveAsErr> {
        let record = Self::record_path(pid, created)?;
        Self::require_absent(record, |record| ParticleSaveAsErr::AlreadyPending {
            record,
        })
    }

    pub fn available_world_record(
        pid: NonZeroU32,
        created: u64,
    ) -> Result<PathBuf, ParticleSaveAsErr> {
        let record = Self::record_path_in("PendingWorldSaves", pid, created)?;
        Self::require_absent(record, |record| ParticleSaveAsErr::WorldPending { record })
    }

    fn require_absent(
        record: PathBuf,
        exists: impl FnOnce(PathBuf) -> ParticleSaveAsErr,
    ) -> Result<PathBuf, ParticleSaveAsErr> {
        match fs::symlink_metadata(&record) {
            Ok(_) => Err(exists(record)),
            Err(error) if error.kind() == io::ErrorKind::NotFound => Ok(record),
            Err(source) => Err(ParticleSaveAsErr::Record { record, source }),
        }
    }

    pub(super) fn read(
        pid: NonZeroU32,
        created: u64,
    ) -> Result<Option<ParticleAttempt>, ParticleSaveAsErr> {
        Ok(
            Self::read_record(Self::record_path(pid, created)?, pid, created)?.map(
                |(record, data)| ParticleAttempt {
                    record,
                    destination: data.destination,
                    bound: data.bound,
                },
            ),
        )
    }

    pub fn read_world(
        pid: NonZeroU32,
        created: u64,
    ) -> Result<Option<(PathBuf, PathBuf, Option<WorldSaveEvidence>)>, ParticleSaveAsErr> {
        let path = Self::record_path_in("PendingWorldSaves", pid, created)?;
        Ok(Self::read_record(path, pid, created)?
            .map(|(record, data)| (record, data.destination, data.world)))
    }

    fn read_record(
        record: PathBuf,
        pid: NonZeroU32,
        created: u64,
    ) -> Result<Option<(PathBuf, AttemptRecord)>, ParticleSaveAsErr> {
        const FILE_FLAG_OPEN_REPARSE_POINT: u32 = 0x0020_0000;
        const FILE_ATTRIBUTE_REPARSE_POINT: u32 = 0x400;

        let read_error = |source| ParticleSaveAsErr::ReadRecord {
            record: record.clone(),
            source,
        };
        let file = match OpenOptions::new()
            .read(true)
            .custom_flags(FILE_FLAG_OPEN_REPARSE_POINT)
            .open(&record)
        {
            Ok(file) => file,
            Err(error) if error.kind() == io::ErrorKind::NotFound => return Ok(None),
            Err(error) => return Err(read_error(error)),
        };
        let metadata = file.metadata().map_err(read_error)?;
        if !metadata.is_file() || metadata.file_attributes() & FILE_ATTRIBUTE_REPARSE_POINT != 0 {
            return Err(read_error(io::Error::new(
                io::ErrorKind::InvalidData,
                "expected a regular attempt record",
            )));
        }
        let mut data = Vec::new();
        file.take(MAX_RECORD_BYTES + 1)
            .read_to_end(&mut data)
            .map_err(read_error)?;
        if u64::try_from(data.len()).map_or(true, |length| length > MAX_RECORD_BYTES) {
            return Err(read_error(io::Error::new(
                io::ErrorKind::InvalidData,
                "attempt record is too large",
            )));
        }
        let data: AttemptRecord = serde_json::from_slice(&data)
            .map_err(io::Error::from)
            .map_err(read_error)?;
        if data.pid != pid
            || data.process_creation_time != created
            || !data.destination.is_absolute()
            || (data.bound.is_some() && data.world.is_some())
        {
            return Err(read_error(io::Error::new(
                io::ErrorKind::InvalidData,
                "attempt record does not identify the inspected process and an absolute destination",
            )));
        }
        Ok(Some((record, data)))
    }

    fn record_path(pid: NonZeroU32, created: u64) -> Result<PathBuf, ParticleSaveAsErr> {
        Self::record_path_in("PendingParticleSaves", pid, created)
    }

    fn record_path_in(
        folder: &str,
        pid: NonZeroU32,
        created: u64,
    ) -> Result<PathBuf, ParticleSaveAsErr> {
        Ok(local_app_data()?
            .join("EnfusionTools")
            .join(folder)
            .join(format!("{pid}-{created}.json")))
    }

    pub fn begin(
        path: PathBuf,
        pid: NonZeroU32,
        created: u64,
        destination: &Path,
    ) -> Result<Self, ParticleSaveAsErr> {
        Self::write_record(path, pid, created, destination, SaveEvidence::FreshParticle)
    }

    pub fn begin_bound(
        path: PathBuf,
        pid: NonZeroU32,
        created: u64,
        destination: &Path,
        evidence: RegisteredEffect,
    ) -> Result<Self, ParticleSaveAsErr> {
        Self::write_record(
            path,
            pid,
            created,
            destination,
            SaveEvidence::BoundParticle(evidence),
        )
    }

    pub fn begin_world(
        path: PathBuf,
        pid: NonZeroU32,
        created: u64,
        destination: &Path,
        evidence: WorldSaveEvidence,
    ) -> Result<Self, ParticleSaveAsErr> {
        Self::write_record(
            path,
            pid,
            created,
            destination,
            SaveEvidence::World(evidence),
        )
    }

    fn write_record(
        path: PathBuf,
        pid: NonZeroU32,
        created: u64,
        destination: &Path,
        evidence: SaveEvidence,
    ) -> Result<Self, ParticleSaveAsErr> {
        let write_error = |source| ParticleSaveAsErr::Record {
            record: path.clone(),
            source,
        };
        let (world, bound) = match evidence {
            SaveEvidence::FreshParticle => (None, None),
            SaveEvidence::BoundParticle(bound) => (None, Some(bound)),
            SaveEvidence::World(world) => (Some(world), None),
        };
        let is_world = world.is_some();
        let data = AttemptRecord {
            pid,
            process_creation_time: created,
            destination: EnginePath::plain(destination).into(),
            world,
            bound,
        };
        let mut bytes = serde_json::to_vec(&data)
            .map_err(io::Error::from)
            .map_err(write_error)?;
        bytes.push(b'\n');
        if u64::try_from(bytes.len()).map_or(true, |length| length > MAX_RECORD_BYTES) {
            return Err(write_error(io::Error::new(
                io::ErrorKind::InvalidData,
                "attempt record is too large",
            )));
        }
        let directory = path.parent().ok_or(ParticleSaveAsErr::RecordDirectory)?;
        fs::create_dir_all(directory).map_err(write_error)?;
        let mut file = OpenOptions::new()
            .write(true)
            .create_new(true)
            .open(&path)
            .map_err(|source| {
                if source.kind() != io::ErrorKind::AlreadyExists {
                    write_error(source)
                } else if is_world {
                    ParticleSaveAsErr::WorldPending {
                        record: path.clone(),
                    }
                } else {
                    ParticleSaveAsErr::AlreadyPending {
                        record: path.clone(),
                    }
                }
            })?;
        let write = file.write_all(&bytes).and_then(|()| file.sync_all());
        drop(file);
        if let Err(source) = write {
            let _ = fs::remove_file(&path);
            return Err(write_error(source));
        }
        Ok(Self(path))
    }

    pub fn into_record(self) -> PathBuf {
        self.0
    }

    pub fn settle(self) -> Option<PathBuf> {
        (!Self::remove(&self.0)).then_some(self.0)
    }

    /// Remove a record read back from disk. Reports whether it is gone.
    pub fn remove(record: &Path) -> bool {
        match fs::remove_file(record) {
            Ok(()) => true,
            Err(error) => error.kind() == io::ErrorKind::NotFound,
        }
    }
}

fn local_app_data() -> Result<PathBuf, ParticleSaveAsErr> {
    let mut raw = ptr::null_mut();
    // SAFETY: The known-folder GUID and output storage are valid. The null token
    // selects the current Windows user.
    let status =
        unsafe { SHGetKnownFolderPath(&FOLDERID_LocalAppData, 0, ptr::null_mut(), &raw mut raw) };
    let result = if status >= 0 && !raw.is_null() {
        // SAFETY: A successful result points to a NUL-terminated UTF-16 path.
        let length = unsafe { lstrlenW(raw) };
        usize::try_from(length).ok().map(|length| {
            // SAFETY: lstrlenW measured the live allocation excluding the terminator.
            let units = unsafe { slice::from_raw_parts(raw, length) };
            PathBuf::from(OsString::from_wide(units))
        })
    } else {
        None
    };
    // SAFETY: The API allocates non-null results with CoTaskMemAlloc. Freeing
    // a null pointer is allowed, and the path above owns its copied contents.
    unsafe { CoTaskMemFree(raw.cast()) };
    result
        .filter(|path| path.is_absolute())
        .ok_or(ParticleSaveAsErr::RecordDirectory)
}
