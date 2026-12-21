use std::{collections::HashSet, ffi::c_void, io, num::NonZeroU32};

use uiautomation::{
    UIAutomation, UIElement,
    patterns::UIWindowPattern,
    types::{ControlType, Handle, TreeScope, UIProperty},
    variants::Variant,
};
use windows_sys::Win32::{
    Foundation::{HWND, LPARAM, TRUE},
    System::Com::{COINIT_MULTITHREADED, CoInitializeEx, CoUninitialize},
    UI::{
        Input::KeyboardAndMouse::IsWindowEnabled,
        WindowsAndMessaging::{
            EnumWindows, GW_OWNER, GetWindow, GetWindowThreadProcessId, IsWindowVisible,
        },
    },
};

use thiserror::Error;

use crate::workbench::uia::observe::{
    ControlSnapshot, InvalidWindowHandleErr, ModalEvidence, WindowHandle, WindowSnapshot,
};

pub struct Automation {
    pub client: UIAutomation,
    // Fields drop in order. Release the client before leaving COM.
    _apartment: ComApartment,
}

struct ComApartment;

impl Automation {
    pub fn new() -> Result<Self, String> {
        // SAFETY: the reserved pointer is null and the flag selects an MTA.
        let result =
            unsafe { CoInitializeEx(std::ptr::null(), COINIT_MULTITHREADED.cast_unsigned()) };
        if result < 0 {
            return Err(format!("CoInitializeEx failed with HRESULT {result:#x}"));
        }
        let apartment = ComApartment;
        Ok(Self {
            client: UIAutomation::new_direct().map_err(|error| error.to_string())?,
            _apartment: apartment,
        })
    }
}

impl Drop for ComApartment {
    fn drop(&mut self) {
        // SAFETY: balances one successful initialization on this thread.
        unsafe { CoUninitialize() };
    }
}

/// Persistent identity of the Qt message box the Workbench raises for its
/// save prompts, shared between modal-evidence detection here and save-modal
/// recognition in the dialog primitives.
pub const QT_MESSAGE_BOX_AUTOMATION_ID: &str = "Arma4WorkbenchApp.QMessageBox";
pub const QT_MESSAGE_BOX_CLASS: &str = "QMessageBox";

pub struct ObservedWindow {
    pub snapshot: WindowSnapshot,
    pub modal: Option<ObservedModal>,
}

pub struct ObservedModal {
    pub evidence: ModalEvidence,
    pub controls: Vec<ControlSnapshot>,
}

#[derive(Debug, Clone, PartialEq, Eq, Error)]
pub enum RootRunErr {
    #[error("the UI Automation worker stopped before reporting the window operation")]
    ServiceStopped,
    #[error("the observed Workbench window changed or is no longer available")]
    Changed,
    #[error("could not revalidate the observed Workbench window: {message}")]
    Automation { message: String },
}

#[expect(
    clippy::as_conversions,
    reason = "EnumWindows requires a pointer/LPARAM round trip"
)]
pub fn visible_process_windows(pid: NonZeroU32) -> io::Result<Vec<WindowHandle>> {
    struct Context {
        pid: u32,
        windows: Vec<WindowHandle>,
    }

    unsafe extern "system" fn enumerate(hwnd: HWND, lparam: LPARAM) -> windows_sys::core::BOOL {
        // SAFETY: `lparam` is the exclusive context pointer supplied to the
        // synchronous `EnumWindows` invocation below.
        let context = unsafe { &mut *(lparam as *mut Context) };
        let mut owner_pid = 0_u32;

        // SAFETY: `hwnd` is supplied by EnumWindows and `owner_pid` is a live
        // stack out-parameter for this callback.
        unsafe { GetWindowThreadProcessId(hwnd, &raw mut owner_pid) };
        if owner_pid != context.pid {
            return TRUE;
        }
        // SAFETY: querying visibility does not retain the enumerated handle.
        if unsafe { IsWindowVisible(hwnd) } != 0
            && let Ok(window) = window_handle(hwnd)
        {
            context.windows.push(window);
        }
        TRUE
    }

    let mut context = Context {
        pid: pid.get(),
        windows: Vec::new(),
    };
    // SAFETY: the callback borrows `context` only during this synchronous
    // call and always requests continued enumeration.
    let completed = unsafe { EnumWindows(Some(enumerate), (&raw mut context) as LPARAM) };
    if completed == 0 {
        Err(io::Error::last_os_error())
    } else {
        Ok(context.windows)
    }
}

pub fn capture_window(
    automation: &UIAutomation,
    pid: NonZeroU32,
    handle: WindowHandle,
) -> Result<ObservedWindow, String> {
    let (snapshot, root) = capture_window_snapshot(automation, pid, handle)?;

    let uia_modal = root
        .get_pattern::<UIWindowPattern>()
        .and_then(|pattern| pattern.is_modal())
        .unwrap_or(false);
    let disabled_owner = snapshot.owner().filter(|owner| !window_is_enabled(*owner));
    let evidence = if snapshot.automation_id() == QT_MESSAGE_BOX_AUTOMATION_ID
        && snapshot.class_name() == QT_MESSAGE_BOX_CLASS
    {
        // The UIA Window pattern is not reliably modal during Qt's open
        // event. This persistent identity is present on the settled save
        // prompts captured from every editor and is independent of prompt
        // title or body text.
        Some(ModalEvidence::StableQtMessageBoxIdentity)
    } else {
        match (uia_modal, disabled_owner) {
            (true, Some(owner)) => Some(ModalEvidence::UiaWindowPatternAndDisabledOwner(owner)),
            (true, None) => Some(ModalEvidence::UiaWindowPattern),
            (false, Some(owner)) => Some(ModalEvidence::DisabledOwner(owner)),
            (false, None) => None,
        }
    };
    let modal = match evidence {
        Some(evidence) => Some(ObservedModal {
            evidence,
            controls: capture_controls(automation, &root, handle)?,
        }),
        None => None,
    };

    Ok(ObservedWindow { snapshot, modal })
}

fn capture_window_snapshot(
    automation: &UIAutomation,
    pid: NonZeroU32,
    handle: WindowHandle,
) -> Result<(WindowSnapshot, UIElement), String> {
    let actual_pid = process_id(handle)
        .ok_or_else(|| format!("window {handle} no longer identifies a live process"))?;
    if actual_pid != pid {
        return Err(format!(
            "window {handle} moved from Workbench process {pid} to process {actual_pid}"
        ));
    }

    let root = automation
        .element_from_handle(Handle::from(handle.as_raw()))
        .map_err(|error| format!("failed to capture window {handle}: {error}"))?;
    let root_pid = root
        .get_process_id()
        .map_err(|error| format!("failed to read process for window {handle}: {error}"))?;
    if root_pid != pid.get() {
        return Err(format!(
            "UI Automation resolved window {handle} to process {root_pid}, expected {pid}"
        ));
    }

    let owner_chain = owner_chain(handle);
    let snapshot = WindowSnapshot::new(
        pid,
        handle,
        owner_chain,
        property(&root, handle, "name", UIElement::get_name)?,
        property(&root, handle, "AutomationId", UIElement::get_automation_id)?,
        property(&root, handle, "class name", UIElement::get_classname)?,
        property(&root, handle, "framework id", UIElement::get_framework_id)?,
        root.is_enabled().map_err(|error| {
            format!("failed to read enabled state for window {handle}: {error}")
        })?,
        root.get_runtime_id()
            .map_err(|error| format!("failed to read runtime id for window {handle}: {error}"))?,
    );
    Ok((snapshot, root))
}

/// The elements of one control type in `scope` of `root`, filtered by UI
/// Automation instead of read one at a time.
#[expect(
    clippy::as_conversions,
    reason = "a control type's discriminant is its UI Automation identifier"
)]
pub fn elements_of_type(
    automation: &UIAutomation,
    root: &UIElement,
    scope: TreeScope,
    control: ControlType,
) -> uiautomation::Result<Vec<UIElement>> {
    let condition = automation.create_property_condition(
        UIProperty::ControlType,
        Variant::from(control as i32),
        None,
    )?;
    root.find_all(scope, &condition)
}

/// The elements under `root` whose `AutomationId` is `id`. Qt builds an ID from
/// the names of an element's ancestors, so each prefix of `id` names one of
/// them and the search reads one level of children at a time. Reading every
/// control of a large editor takes seconds.
pub fn elements_by_id(
    automation: &UIAutomation,
    root: &UIElement,
    id: &str,
) -> uiautomation::Result<Vec<UIElement>> {
    let mut prefix = root.get_automation_id()?;
    let Some(path) = id
        .strip_prefix(prefix.as_str())
        .and_then(|rest| rest.strip_prefix('.'))
    else {
        return Ok(Vec::new());
    };
    let mut found = vec![root.clone()];
    for name in path.split('.') {
        prefix.push('.');
        prefix.push_str(name);
        let condition = automation.create_property_condition(
            UIProperty::AutomationId,
            prefix.as_str().into(),
            None,
        )?;
        let mut children = Vec::new();
        for parent in &found {
            children.extend(parent.find_all(TreeScope::Children, &condition)?);
        }
        found = children;
    }
    Ok(found)
}

pub fn resolve_observed_root(
    automation: &UIAutomation,
    pid: NonZeroU32,
    observed: &WindowSnapshot,
) -> Result<UIElement, RootRunErr> {
    let handle = observed.handle();
    if observed.process_id() != pid
        || observed.runtime_id().is_empty()
        || process_id(handle) != Some(pid)
    {
        return Err(RootRunErr::Changed);
    }

    let capture = capture_window_snapshot(automation, pid, handle);
    if process_id(handle) != Some(pid) || owner_chain(handle) != observed.owner_chain() {
        return Err(RootRunErr::Changed);
    }
    let (current, root) = capture.map_err(|message| RootRunErr::Automation { message })?;
    if current.automation_id() != observed.automation_id()
        || current.runtime_id() != observed.runtime_id()
        || current.title() != observed.title()
        || current.owner_chain() != observed.owner_chain()
    {
        return Err(RootRunErr::Changed);
    }

    Ok(root)
}

pub fn related_editors(
    modal: &WindowSnapshot,
    watched_editors: &[WindowHandle],
) -> Vec<WindowHandle> {
    let mut related = watched_editors
        .iter()
        .copied()
        .filter(|editor| modal.owner_chain().contains(editor))
        .collect::<Vec<_>>();
    related.sort_unstable();
    related.dedup();
    if !related.is_empty() {
        return related;
    }

    // Some Qt close paths destroy or detach the native owner while creating
    // the message box. Only use the disabled-window fallback when it names
    // exactly one watched editor; ambiguity must remain visible upstream.
    let mut disabled = watched_editors
        .iter()
        .copied()
        .filter(|editor| !window_is_enabled(*editor))
        .collect::<Vec<_>>();
    disabled.sort_unstable();
    disabled.dedup();
    if disabled.len() == 1 {
        disabled
    } else {
        Vec::new()
    }
}

pub fn process_id(handle: WindowHandle) -> Option<NonZeroU32> {
    let mut pid = 0_u32;
    // SAFETY: the out-parameter is valid; a stale HWND reports zero.
    unsafe { GetWindowThreadProcessId(hwnd(handle), &raw mut pid) };
    NonZeroU32::new(pid)
}

#[derive(Debug, Error)]
pub enum WindowObservationErr {
    #[error("failed to enumerate visible windows for Workbench process {pid}: {source}")]
    Enumeration {
        pid: NonZeroU32,
        #[source]
        source: io::Error,
    },

    #[error("failed to capture Workbench window {window}: {message}")]
    Capture {
        window: WindowHandle,
        message: String,
    },

    #[error("the UI Automation worker stopped before window observation completed")]
    ServiceStopped,
}

pub fn observe_windows(
    automation: &UIAutomation,
    pid: NonZeroU32,
) -> Result<Vec<WindowSnapshot>, WindowObservationErr> {
    let handles = visible_process_windows(pid)
        .map_err(|source| WindowObservationErr::Enumeration { pid, source })?;
    handles
        .into_iter()
        .map(|window| {
            capture_window_snapshot(automation, pid, window)
                .map(|(snapshot, _root)| snapshot)
                .map_err(|message| WindowObservationErr::Capture { window, message })
        })
        .collect()
}

pub fn is_input_indicator(window: &WindowSnapshot) -> bool {
    window.framework_id() == "Win32"
        && window.owner().is_none()
        && window.title().is_empty()
        && matches!(
            (window.class_name(), window.automation_id()),
            (
                "UAC_InputIndicatorOverlayWnd",
                "Input Indicator overlay window"
            ) | ("UAC Input Indicator", "")
        )
}

fn capture_controls(
    automation: &UIAutomation,
    root: &UIElement,
    handle: WindowHandle,
) -> Result<Vec<ControlSnapshot>, String> {
    let condition = automation
        .create_true_condition()
        .map_err(|error| format!("failed to create control query for modal {handle}: {error}"))?;
    let descendants = root
        .find_all(TreeScope::Descendants, &condition)
        .map_err(|error| format!("failed to enumerate controls for modal {handle}: {error}"))?;

    descendants
        .into_iter()
        .map(|control| {
            let control_type = control.get_control_type().map_err(|error| {
                format!("failed to read a control type for modal {handle}: {error}")
            })?;
            Ok(ControlSnapshot::new(
                control_type,
                control.get_name().map_err(|error| {
                    format!("failed to read a control name for modal {handle}: {error}")
                })?,
                control.get_automation_id().map_err(|error| {
                    format!("failed to read a control AutomationId for modal {handle}: {error}")
                })?,
                control.get_runtime_id().map_err(|error| {
                    format!("failed to read a control runtime id for modal {handle}: {error}")
                })?,
                control.is_enabled().map_err(|error| {
                    format!("failed to read a control enabled state for modal {handle}: {error}")
                })?,
            ))
        })
        .collect()
}

fn property(
    element: &UIElement,
    handle: WindowHandle,
    property: &'static str,
    read: fn(&UIElement) -> uiautomation::Result<String>,
) -> Result<String, String> {
    read(element).map_err(|error| format!("failed to read {property} for window {handle}: {error}"))
}

fn owner_chain(handle: WindowHandle) -> Vec<WindowHandle> {
    let mut owners = Vec::new();
    let mut seen = HashSet::new();
    let mut current = hwnd(handle);
    loop {
        // SAFETY: `current` is either the captured top-level HWND or an owner
        // returned by the preceding GetWindow call.
        let owner = unsafe { GetWindow(current, GW_OWNER) };
        if owner.is_null() {
            return owners;
        }
        let Ok(owner_handle) = window_handle(owner) else {
            return owners;
        };
        if !seen.insert(owner_handle) {
            return owners;
        }
        owners.push(owner_handle);
        current = owner;
    }
}

fn window_is_enabled(handle: WindowHandle) -> bool {
    // SAFETY: the query accepts stale HWNDs and returns false for them.
    (unsafe { IsWindowEnabled(hwnd(handle)) }) != 0
}

#[expect(
    clippy::as_conversions,
    reason = "Win32 returns opaque HWND pointers whose process-local numeric identity is captured in WindowHandle"
)]
fn window_handle(hwnd: HWND) -> Result<WindowHandle, InvalidWindowHandleErr> {
    WindowHandle::from_raw(hwnd as isize)
}

const fn hwnd(handle: WindowHandle) -> HWND {
    std::ptr::with_exposed_provenance_mut::<c_void>(handle.as_raw().cast_unsigned())
}
