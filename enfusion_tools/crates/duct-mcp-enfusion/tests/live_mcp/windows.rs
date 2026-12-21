use super::*;
use windows_sys::Win32::{
    Foundation::{HWND, LPARAM, SetLastError},
    System::StationsAndDesktops::{
        CloseDesktop, DESKTOP_READOBJECTS, EnumDesktopWindows, EnumDesktopsW,
        GetProcessWindowStation, OpenDesktopW,
    },
    UI::WindowsAndMessaging::{EnumChildWindows, GetWindowThreadProcessId},
};

impl Process {
    pub fn check_interactive_desktops(&self) -> Result {
        struct Scan {
            pid: u32,
            windows: usize,
            desktops: usize,
            error: Option<io::Error>,
        }
        unsafe extern "system" fn count(window: HWND, data: LPARAM) -> i32 {
            // SAFETY: the enumeration is synchronous and supplies a window and our live scan.
            let scan = unsafe { &mut *(data as *mut Scan) };
            let mut owner = 0;
            unsafe { GetWindowThreadProcessId(window, &mut owner) };
            scan.windows += usize::from(owner == scan.pid);
            1
        }
        unsafe extern "system" fn top(window: HWND, data: LPARAM) -> i32 {
            // SAFETY: both callbacks finish before the outer enumeration returns.
            unsafe {
                count(window, data);
                EnumChildWindows(window, Some(count), data);
            }
            1
        }
        unsafe extern "system" fn desktop(name: *const u16, data: LPARAM) -> i32 {
            // SAFETY: Windows supplies a terminated desktop name in the calling station.
            let handle = unsafe { OpenDesktopW(name, 0, 0, DESKTOP_READOBJECTS) };
            let result = if handle.is_null() {
                Err(io::Error::last_os_error())
            } else {
                // An empty desktop returns zero without setting a Win32 error.
                // SAFETY: the last-error slot is thread-local and the desktop and scan outlive the callbacks.
                unsafe { SetLastError(0) };
                let ok = unsafe { EnumDesktopWindows(handle, Some(top), data) };
                let error = io::Error::last_os_error();
                let result = if ok == 0 && error.raw_os_error() != Some(0) {
                    Err(error)
                } else {
                    Ok(())
                };
                unsafe { CloseDesktop(handle) };
                result
            };
            // SAFETY: no inner callback still holds a reference to this scan.
            let scan = unsafe { &mut *(data as *mut Scan) };
            scan.desktops += 1;
            scan.error = result.err();
            i32::from(scan.error.is_none())
        }
        assert!(duct_mcp_enfusion::EndpointName::current_desktop()?.starts_with("WinSta0\\"));
        let mut scan = Scan {
            pid: self.pid,
            windows: 0,
            desktops: 0,
            error: None,
        };
        // SAFETY: the station belongs to this process and scan outlives all callbacks.
        let ok = unsafe {
            EnumDesktopsW(
                GetProcessWindowStation(),
                Some(desktop),
                (&raw mut scan) as LPARAM,
            )
        };
        if let Some(error) = scan.error {
            return Err(error.into());
        }
        if ok == 0 {
            return Err(io::Error::last_os_error().into());
        }
        assert!(scan.desktops > 0);
        assert_eq!(scan.windows, 0, "game has a window on WinSta0");
        println!(
            "WinSta0 desktops enumerated: {}, client windows: {}",
            scan.desktops, scan.windows
        );
        Ok(())
    }
}
