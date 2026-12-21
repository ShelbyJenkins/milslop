use std::{io, num::NonZeroU32};

use windows_sys::Win32::{
    Foundation::HANDLE,
    Globalization::{CSTR_EQUAL, CompareStringOrdinal},
    System::{
        StationsAndDesktops::{
            CloseDesktop, DESKTOP_READOBJECTS, GetProcessWindowStation, GetThreadDesktop,
            GetUserObjectInformationW, OpenInputDesktop, UOI_NAME,
        },
        Threading::GetCurrentThreadId,
    },
    UI::WindowsAndMessaging::GetWindowThreadProcessId,
};

use super::WindowHandle;

pub(super) fn current_thread() -> u32 {
    // SAFETY: This reads the calling thread's ID and has no parameters.
    unsafe { GetCurrentThreadId() }
}

pub(super) fn require_inactive(
    window: WindowHandle,
    expected_pid: NonZeroU32,
    caller_thread: u32,
) -> io::Result<()> {
    // SAFETY: Windows owns the borrowed station handle returned here.
    let station = unsafe { GetProcessWindowStation() };
    if !String::from_utf16_lossy(&name(station)?).eq_ignore_ascii_case("WinSta0") {
        return Err(io::Error::other("the caller is outside WinSta0"));
    }

    let mut actual_pid = 0;
    // SAFETY: The HWND is an opaque value and the PID output is writable.
    let target_thread = unsafe {
        GetWindowThreadProcessId(
            std::ptr::with_exposed_provenance_mut(window.as_raw().cast_unsigned()),
            &raw mut actual_pid,
        )
    };
    if target_thread == 0 || actual_pid != expected_pid.get() {
        return Err(io::Error::other("the Workbench window changed process"));
    }

    let caller = thread_desktop(caller_thread)?;
    let worker = thread_desktop(current_thread())?;
    let target = thread_desktop(target_thread)?;
    if !same_name(&caller, &worker)? || !same_name(&worker, &target)? {
        return Err(io::Error::other(
            "the caller and Workbench do not share the worker's desktop",
        ));
    }

    // SAFETY: This opens an owned input desktop handle for reads only.
    let input = unsafe { OpenInputDesktop(0, 0, DESKTOP_READOBJECTS) };
    if input.is_null() {
        return Err(io::Error::last_os_error());
    }
    let input_name = name(input);
    // SAFETY: The owned input handle is no longer needed after the name query.
    if unsafe { CloseDesktop(input) } == 0 {
        return Err(io::Error::last_os_error());
    }
    if same_name(&worker, &input_name?)? {
        return Err(io::Error::other(
            "the Workbench is on the active input desktop",
        ));
    }
    Ok(())
}

fn thread_desktop(thread: u32) -> io::Result<Vec<u16>> {
    // SAFETY: The thread ID is passed by value and Windows owns the returned handle.
    let handle = unsafe { GetThreadDesktop(thread) };
    name(handle)
}

fn name(handle: HANDLE) -> io::Result<Vec<u16>> {
    if handle.is_null() {
        return Err(io::Error::last_os_error());
    }
    let mut units = [0_u16; 256];
    let mut needed = 0;
    let size = u32::try_from(size_of_val(&units)).map_err(io::Error::other)?;
    // SAFETY: The UTF-16 and byte-count outputs are writable through this call.
    if unsafe {
        GetUserObjectInformationW(
            handle,
            UOI_NAME,
            units.as_mut_ptr().cast(),
            size,
            &raw mut needed,
        )
    } == 0
    {
        return Err(io::Error::last_os_error());
    }
    let length = units
        .iter()
        .position(|unit| *unit == 0)
        .filter(|len| *len != 0)
        .ok_or_else(|| io::Error::other("a station or desktop name was empty or unterminated"))?;
    Ok(units.into_iter().take(length).collect())
}

fn same_name(left: &[u16], right: &[u16]) -> io::Result<bool> {
    let left_len = i32::try_from(left.len()).map_err(io::Error::other)?;
    let right_len = i32::try_from(right.len()).map_err(io::Error::other)?;
    // SAFETY: Both name buffers are live and have their explicit UTF-16 lengths.
    match unsafe { CompareStringOrdinal(left.as_ptr(), left_len, right.as_ptr(), right_len, 1) } {
        0 => Err(io::Error::last_os_error()),
        result => Ok(result == CSTR_EQUAL),
    }
}
