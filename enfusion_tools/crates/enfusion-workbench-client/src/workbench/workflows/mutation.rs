//! Workbench mutation admission across CLI processes on the same desktop session.

use std::{
    io,
    num::NonZeroU32,
    os::windows::io::{FromRawHandle, OwnedHandle},
    ptr,
};

use thiserror::Error;
use windows_sys::Win32::{
    Foundation::{ERROR_ALREADY_EXISTS, ERROR_SUCCESS, GetLastError, SetLastError},
    System::Threading::CreateMutexW,
};

#[derive(Debug, Error)]
pub enum WorkbenchMutationErr {
    #[error("a client is already mutating Workbench process {pid}")]
    Busy { pid: NonZeroU32 },
    #[error("could not reserve Workbench process {pid} for mutation: {source}")]
    Reservation {
        pid: NonZeroU32,
        #[source]
        source: io::Error,
    },
}

pub struct WorkbenchMutation {
    _handle: OwnedHandle,
}

impl WorkbenchMutation {
    pub fn acquire(pid: NonZeroU32, creation: u64) -> Result<Self, WorkbenchMutationErr> {
        let name: Vec<u16> = format!("Local\\EnfusionTools.WorkbenchMutation.{pid}.{creation}")
            .encode_utf16()
            .chain([0])
            .collect();
        // SAFETY: Clear this thread's last error before examining the result.
        unsafe { SetLastError(ERROR_SUCCESS) };
        // SAFETY: The name is terminated and lives through the call. Default
        // security makes the handle noninheritable. No thread claims ownership:
        // only the existence of the kernel object marks the reservation.
        let handle = unsafe { CreateMutexW(ptr::null(), 0, name.as_ptr()) };
        // SAFETY: Read this thread's error set by the immediately preceding call.
        let error = unsafe { GetLastError() };
        if handle.is_null() {
            return Err(WorkbenchMutationErr::Reservation {
                pid,
                source: io::Error::from_raw_os_error(error.cast_signed()),
            });
        }
        // SAFETY: The non-null returned handle is owned by this process and must
        // be closed exactly once. An existing object also returns a new handle.
        let handle = unsafe { OwnedHandle::from_raw_handle(handle) };
        if error == ERROR_ALREADY_EXISTS {
            return Err(WorkbenchMutationErr::Busy { pid });
        }
        Ok(Self { _handle: handle })
    }
}
