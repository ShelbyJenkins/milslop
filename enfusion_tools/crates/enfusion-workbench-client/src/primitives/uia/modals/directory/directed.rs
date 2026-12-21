use std::{
    io,
    mem::size_of,
    time::{Duration, Instant},
};

use uiautomation::{UIAutomation, UIElement, types::Point};
use windows_sys::Win32::{
    Foundation::{HWND, POINT},
    Globalization::{CSTR_EQUAL, CompareStringOrdinal},
    System::StationsAndDesktops::{
        CloseDesktop, DESKTOP_READOBJECTS, GetThreadDesktop, GetUserObjectInformationW, HDESK,
        OpenInputDesktop, UOI_NAME,
    },
    UI::{
        Input::KeyboardAndMouse::IsWindowEnabled,
        WindowsAndMessaging::{
            GA_ROOT, GetAncestor, GetWindowInfo, GetWindowThreadProcessId, SMTO_ABORTIFHUNG,
            SMTO_BLOCK, SMTO_ERRORONEXIT, SendMessageTimeoutW, WINDOWINFO, WM_LBUTTONDOWN,
            WM_LBUTTONUP, WindowFromPoint,
        },
    },
};

use crate::WindowSnapshot;

use super::{ResourceProjectErr, ensure_time, project_row, resolve_observed_root};

const LEFT_BUTTON_DOWN: usize = 0x0001;
const MESSAGE_TIMEOUT: Duration = Duration::from_millis(200);

pub(super) fn click(
    automation: &UIAutomation,
    picker: &WindowSnapshot,
    project: &str,
    row: &UIElement,
    deadline: Instant,
) -> Result<(), ResourceProjectErr> {
    let bounds = row.get_bounding_rectangle()?;
    let point = row.get_clickable_point()?.unwrap_or_else(|| {
        Point::new(
            i32::midpoint(bounds.get_left(), bounds.get_right()),
            i32::midpoint(bounds.get_top(), bounds.get_bottom()),
        )
    });
    if !(bounds.get_left()..bounds.get_right()).contains(&point.get_x())
        || !(bounds.get_top()..bounds.get_bottom()).contains(&point.get_y())
    {
        return Err(directed("the UI Automation point is outside the row"));
    }

    let pid = picker.process_id();
    let runtime = row.get_runtime_id()?;
    let mut previous = None;
    for (message, buttons) in [(WM_LBUTTONDOWN, LEFT_BUTTON_DOWN), (WM_LBUTTONUP, 0)] {
        ensure_time(deadline)?;
        let root = resolve_observed_root(automation, pid, picker)?;
        let (_, current) = project_row(automation, &root, project, deadline)?;
        if current.get_runtime_id()? != runtime || !current.is_enabled()? {
            return Err(directed("the project row changed"));
        }
        let picker_hwnd = root.get_native_window_handle()?.as_ref().0;
        let receiver = receiver(
            automation,
            picker_hwnd,
            pid.get(),
            &current,
            point,
            &runtime,
        )?;
        let location = client_point(receiver.hwnd, point)?;
        if let Some(before) = previous.replace((receiver, location))
            && before != (receiver, location)
        {
            return Err(directed(
                "the receiving window or client coordinates changed",
            ));
        }
        require_private_desktop(receiver.thread)?;
        let remaining = deadline
            .saturating_duration_since(Instant::now())
            .min(MESSAGE_TIMEOUT);
        let millis = u32::try_from(remaining.as_millis()).unwrap_or_default();
        if millis == 0 {
            return Err(ResourceProjectErr::Deadline);
        }
        // SAFETY: The HWND is the exact picker or its child on a verified non-input desktop.
        // Both message parameters are integer data, and no result buffer is required.
        let sent = unsafe {
            SendMessageTimeoutW(
                receiver.hwnd,
                message,
                buttons,
                location,
                SMTO_ABORTIFHUNG | SMTO_BLOCK | SMTO_ERRORONEXIT,
                millis,
                std::ptr::null_mut(),
            )
        };
        if sent == 0 {
            return Err(directed("the window-directed message did not complete"));
        }
    }
    Ok(())
}

#[derive(Clone, Copy, PartialEq, Eq)]
struct Receiver {
    hwnd: HWND,
    thread: u32,
}

fn receiver(
    automation: &UIAutomation,
    picker: HWND,
    pid: u32,
    row: &UIElement,
    point: Point,
    runtime: &[i32],
) -> Result<Receiver, ResourceProjectErr> {
    let hit = automation.element_from_point(point)?;
    if hit.get_process_id()? != pid
        || hit.get_runtime_id()? != runtime
        || !automation.compare_elements(&hit, row)?
    {
        return Err(directed(
            "the hit test did not resolve the exact project row",
        ));
    }
    let point = POINT {
        x: point.get_x(),
        y: point.get_y(),
    };
    // SAFETY: WindowFromPoint looks up the receiving window on the caller's desktop.
    let hwnd = unsafe { WindowFromPoint(point) };
    if picker.is_null() || hwnd.is_null() {
        return Err(directed("the project row has no receiving window"));
    }
    let mut receiver_pid = 0;
    // SAFETY: `hwnd` came from WindowFromPoint and an absent ancestor returns null.
    let ancestor = unsafe { GetAncestor(hwnd, GA_ROOT) };
    // SAFETY: The PID out parameter is valid and a stale HWND returns zero.
    let thread = unsafe { GetWindowThreadProcessId(hwnd, &raw mut receiver_pid) };
    // SAFETY: The picker HWND is an opaque handle obtained from UI Automation.
    let enabled = unsafe { IsWindowEnabled(picker) };
    if ancestor != picker || receiver_pid != pid || thread == 0 || enabled == 0 {
        return Err(directed(
            "the receiver does not belong to the enabled picker",
        ));
    }
    Ok(Receiver { hwnd, thread })
}

fn client_point(hwnd: HWND, point: Point) -> Result<isize, ResourceProjectErr> {
    let cb_size = u32::try_from(size_of::<WINDOWINFO>())
        .map_err(|_| directed("invalid window information size"))?;
    let mut window = WINDOWINFO {
        cbSize: cb_size,
        ..WINDOWINFO::default()
    };
    // SAFETY: The HWND was verified and WINDOWINFO's writable buffer and size are valid.
    if unsafe { GetWindowInfo(hwnd, &raw mut window) } == 0 {
        return Err(io::Error::last_os_error().into());
    }
    let rect = window.rcClient;
    let x = point.get_x();
    let y = point.get_y();
    if !(rect.left..rect.right).contains(&x) || !(rect.top..rect.bottom).contains(&y) {
        return Err(directed(
            "the row point is outside the receiver's client area",
        ));
    }
    let to_client = |screen: i32, origin: i32| {
        screen
            .checked_sub(origin)
            .and_then(|offset| i16::try_from(offset).ok())
            .ok_or_else(|| directed("the client coordinate could not be represented"))
    };
    let [x0, x1] = to_client(x, rect.left)?.to_le_bytes();
    let [y0, y1] = to_client(y, rect.top)?.to_le_bytes();
    isize::try_from(u32::from_le_bytes([x0, x1, y0, y1]))
        .map_err(|_| directed("the packed client point could not be represented"))
}

fn require_private_desktop(thread: u32) -> Result<(), ResourceProjectErr> {
    // SAFETY: The target desktop handle is borrowed from the verified receiving thread.
    let target = unsafe { GetThreadDesktop(thread) };
    // SAFETY: WindowFromPoint bound the receiver to this window station. The returned
    // input desktop is opened for reads only and is closed below.
    let input = unsafe { OpenInputDesktop(0, 0, DESKTOP_READOBJECTS) };
    if input.is_null() {
        return Err(io::Error::last_os_error().into());
    }
    let input_name = desktop_name(input);
    // SAFETY: We own the handle returned by OpenInputDesktop.
    unsafe { CloseDesktop(input) };
    let (input_name, input_len) = input_name?;
    let (target_name, target_len) = desktop_name(target)?;
    // SAFETY: Both buffers are valid for their explicit UTF-16 lengths.
    let comparison = unsafe {
        CompareStringOrdinal(
            target_name.as_ptr(),
            target_len,
            input_name.as_ptr(),
            input_len,
            1,
        )
    };
    match comparison {
        CSTR_EQUAL => Err(ResourceProjectErr::InputDesktop),
        0 => Err(io::Error::last_os_error().into()),
        _ => Ok(()),
    }
}

fn desktop_name(desktop: HDESK) -> Result<([u16; 256], i32), ResourceProjectErr> {
    if desktop.is_null() {
        return Err(directed("the receiving desktop could not be identified"));
    }
    let mut name = [0_u16; 256];
    let mut needed = 0;
    let capacity = u32::try_from(size_of::<[u16; 256]>())
        .map_err(|_| directed("invalid desktop information size"))?;
    // SAFETY: The buffer is aligned and writable for `capacity` bytes and `needed` is valid.
    if unsafe {
        GetUserObjectInformationW(
            desktop,
            UOI_NAME,
            name.as_mut_ptr().cast(),
            capacity,
            &raw mut needed,
        )
    } == 0
    {
        return Err(io::Error::last_os_error().into());
    }
    let len = name
        .iter()
        .position(|unit| *unit == 0)
        .filter(|length| *length != 0)
        .and_then(|length| i32::try_from(length).ok())
        .ok_or_else(|| directed("the native desktop name was unavailable"))?;
    Ok((name, len))
}

const fn directed(reason: &'static str) -> ResourceProjectErr {
    ResourceProjectErr::Directed { reason }
}
