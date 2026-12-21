use std::io;

pub fn keep_cli_streams_private() -> io::Result<()> {
    use std::os::windows::io::AsRawHandle as _;
    use windows_sys::Win32::Foundation::{
        HANDLE_FLAG_INHERIT, INVALID_HANDLE_VALUE, SetHandleInformation,
    };

    // A detached engine inheriting even an unused copy of the caller's pipe
    // keeps it open after the CLI exits, so readers never receive EOF.
    for handle in [
        io::stdin().as_raw_handle(),
        io::stdout().as_raw_handle(),
        io::stderr().as_raw_handle(),
    ] {
        if !handle.is_null() && handle != INVALID_HANDLE_VALUE {
            // SAFETY: The borrowed standard handle stays live. Only its inheritance flag changes.
            if unsafe { SetHandleInformation(handle, HANDLE_FLAG_INHERIT, 0) } == 0 {
                return Err(io::Error::last_os_error());
            }
        }
    }
    Ok(())
}
