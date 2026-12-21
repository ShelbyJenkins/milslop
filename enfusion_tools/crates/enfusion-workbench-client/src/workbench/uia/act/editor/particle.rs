use std::{io, ptr};

use uiautomation::types::{ExpandCollapseState, Point};
use windows_sys::Win32::{
    Foundation::{HWND, LPARAM, POINT},
    UI::{
        Input::KeyboardAndMouse::IsWindowEnabled,
        WindowsAndMessaging::{
            GA_ROOT, GW_OWNER, GetAncestor, GetClassNameW, GetWindow, GetWindowInfo,
            GetWindowThreadProcessId, IsWindowVisible, PostMessageW, WINDOWINFO, WM_LBUTTONDOWN,
            WM_LBUTTONUP, WindowFromPoint,
        },
    },
};

use super::*;
use crate::{
    primitives::uia::editors::ParticleEditor, workbench::workflows::is_workbench_notification,
};

const DIRTY_UNNAMED: &str = "Particle Editor - Unnamed Effect*";
const FILE_ACTION: &str = "Arma4WorkbenchApp.ParticleEditorMain.menubar.QAction";
const MENU_POPUP: &str = "Arma4WorkbenchApp.ParticleEditorMain.menubar.QAction.QMenu";
const SAVE_ACTION: &str = "Arma4WorkbenchApp.ParticleEditorMain.menubar.QAction.QMenu.QAction";
const SAVE_EFFECT: &str = "Save Effect";
const NATIVE_POPUP_CLASS: &str = "Qt683QWindowPopupDropShadowSaveBits";
const MK_LBUTTON: usize = 1;
const MENU_OPEN_GRACE: Duration = Duration::from_millis(600);
const CLICK_SETTLE: Duration = Duration::from_millis(250);

#[derive(Debug, Error)]
pub enum ParticleMenuDispatchErr {
    /// No click was posted, or each posted click was seen to open nothing.
    #[error(transparent)]
    BeforePost(#[from] EditorMenuActionErr),
    #[error(transparent)]
    Ambiguous(EditorMenuActionErr),
}

impl ParticleMenuDispatchErr {
    pub(crate) const fn may_have_posted(&self) -> bool {
        matches!(self, Self::Ambiguous(_))
    }
}

impl EditorEndpoint {
    pub(crate) fn permits_private_particle_save(&self, created: u64) -> bool {
        let pid = self.uia.process_id();
        runs_as_created(pid, created)
            && desktop::require_inactive(self.window, pid, desktop::current_thread()).is_ok()
    }

    fn is_dirty_unnamed(&self, observed: &WindowSnapshot) -> bool {
        observed.handle() == self.window
            && observed.process_id() == self.uia.process_id()
            && observed.automation_id() == ParticleEditor::ROOT_AUTOMATION_ID
            && observed.class_name() == "ParticleEditor"
            && observed.framework_id() == "Qt"
            && observed.title() == DIRTY_UNNAMED
            && observed.owner().is_none()
            && observed.enabled()
            && !observed.runtime_id().is_empty()
    }

    pub(crate) async fn open_particle_save_inactive(
        &self,
        observed: WindowSnapshot,
        created: u64,
        deadline: Instant,
    ) -> Result<(), ParticleMenuDispatchErr> {
        let window = self.window;
        let pid = self.uia.process_id();
        if !self.is_dirty_unnamed(&observed) {
            return Err(EditorMenuActionErr::WindowUnavailable { window }.into());
        }
        let caller_thread = desktop::current_thread();
        let operation = self.uia.run_with_reply(move |automation, reply| {
            let check_pending = || {
                if reply.is_closed() {
                    return Err(ParticleMenuDispatchErr::Ambiguous(
                        EditorMenuActionErr::ServiceStopped,
                    ));
                }
                if Instant::now() >= deadline {
                    return Err(ParticleMenuDispatchErr::Ambiguous(particle_menu_error(
                        "the deadline elapsed",
                    )));
                }
                Ok(())
            };
            let verify_process = || {
                if !runs_as_created(pid, created) {
                    return Err(EditorMenuActionErr::WindowUnavailable { window });
                }
                desktop::require_inactive(window, pid, caller_thread)
                    .map_err(|error| particle_menu_error(error.to_string()))
            };
            check_pending()?;
            verify_process()?;
            let root = resolve_observed_root(automation, pid, &observed)
                .map_err(|error| particle_menu_error(error.to_string()))?;
            let file = exact_file_item(automation, &root, &observed)?;
            let file_runtime = file.get_runtime_id().map_err(uia_error)?;
            if file_runtime.is_empty() || !visible_action(&file, FILE_ACTION)? {
                return Err(particle_menu_error("the exact File menu item is unavailable").into());
            }
            let before_save: Vec<_> =
                save_effects(menu_items(automation, &root, pid, SAVE_EFFECT)?, &[])?
                    .into_iter()
                    .map(|(_, runtime)| runtime)
                    .collect();
            let expand = file
                .get_pattern::<UIExpandCollapsePattern>()
                .map_err(uia_error)?;
            let baseline = particle_ready_baseline(automation, &observed)?;
            // Qt closes the menu without triggering the item when the release
            // lands where it last saw the pointer, and the menu sometimes stays
            // closed or ignores a click for reasons not yet known. Each attempt
            // is checked for an effect, and the next one uses another point.
            let mut ignored = particle_menu_error("the File menu did not open");
            for off_centre in [false, true, false] {
                verify_process()?;
                check_pending()?;
                expand.expand().map_err(uia_error)?;
                let action = match wait_for_save_effect(
                    automation,
                    &observed,
                    &file_runtime,
                    &before_save,
                    check_pending,
                ) {
                    Ok(action) => action,
                    Err(ParticleMenuDispatchErr::BeforePost(error)) if is_collapsed(&expand) => {
                        ignored = error;
                        continue;
                    }
                    Err(error) => return Err(error),
                };
                let observe = || {
                    ClickTarget::observe(automation, &observed, &action, &file_runtime, off_centre)
                };
                let target = observe()?;
                let expanded = capture_particle_windows(automation, pid)?;
                target.verify_windows(&baseline, &expanded)?;
                verify_process()?;
                check_pending()?;
                let current_target = observe()?;
                if current_target != target {
                    return Err(particle_menu_error(format!(
                        "the exact Save Effect popup or click point changed from {target:?} to {current_target:?}"
                    ))
                    .into());
                }
                target.post(&observed, created, caller_thread, check_pending)?;
                if click_opened(automation, pid, &expand, &baseline, check_pending)? {
                    return Ok(());
                }
                ignored =
                    particle_menu_error("the File menu closed without triggering Save Effect");
            }
            Err(ignored.into())
        });
        timeout_at(deadline.into(), operation)
            .await
            .map_err(|_| {
                ParticleMenuDispatchErr::Ambiguous(particle_menu_error("the deadline elapsed"))
            })?
            .map_err(|_| ParticleMenuDispatchErr::Ambiguous(EditorMenuActionErr::ServiceStopped))?
    }
}

#[derive(Debug, PartialEq, Eq)]
struct ClickTarget {
    popup: WindowHandle,
    owner: HWND,
    thread: u32,
    menu_runtime: Vec<i32>,
    action_runtime: Vec<i32>,
    bounds: [i32; 4],
    screen: [i32; 2],
    location: LPARAM,
}

impl ClickTarget {
    fn observe(
        automation: &UIAutomation,
        editor: &WindowSnapshot,
        action: &UIElement,
        file_runtime: &[i32],
        off_centre: bool,
    ) -> Result<Self, EditorMenuActionErr> {
        let pid = editor.process_id();
        resolve_observed_root(automation, pid, editor)
            .map_err(|error| particle_menu_error(error.to_string()))?;
        if !visible_action(action, SAVE_ACTION)?
            || action.get_process_id().map_err(uia_error)? != pid.get()
        {
            return Err(particle_menu_error(
                "the exact Save Effect menu item changed",
            ));
        }
        let menu = file_popup(automation, action, pid, file_runtime)?;
        let rect = action.get_bounding_rectangle().map_err(uia_error)?;
        let [left, top, right, bottom] = [
            rect.get_left(),
            rect.get_top(),
            rect.get_right(),
            rect.get_bottom(),
        ];
        let bounds = [left, top, right, bottom];
        // A quarter of the item is further than the drag distance Qt compares
        // against, so a retry never releases where the previous attempt did.
        let shift = if off_centre {
            right.saturating_sub(left) / 4
        } else {
            0
        };
        let screen = [
            i32::midpoint(left, right).saturating_sub(shift),
            i32::midpoint(top, bottom),
        ];
        let [x, y] = screen;
        if !(left < x && x < right && top < y && y < bottom) {
            return Err(particle_menu_error(
                "Save Effect has no interior hit-test point",
            ));
        }
        let action_runtime = action.get_runtime_id().map_err(uia_error)?;
        let hit = automation
            .element_from_point(Point::new(x, y))
            .map_err(uia_error)?;
        if action_runtime.is_empty()
            || hit.get_process_id().map_err(uia_error)? != pid.get()
            || hit.get_runtime_id().map_err(uia_error)? != action_runtime
            || !automation
                .compare_elements(&hit, action)
                .map_err(uia_error)?
        {
            return Err(particle_menu_error(
                "the point did not resolve to the exact Save Effect item",
            ));
        }
        let native = native_window_at(screen);
        let editor_hwnd = hwnd(editor.handle());
        if native.is_null() || native == editor_hwnd {
            return Err(particle_menu_error(
                "Save Effect has no separate native popup receiver",
            ));
        }
        let popup = WindowHandle::from_raw(native.addr().cast_signed())
            .map_err(|error| particle_menu_error(error.to_string()))?;
        let thread = window_thread(native, pid)?;
        let owner = native_owner(native);
        if thread != window_thread(editor_hwnd, pid)?
            || (!owner.is_null() && owner != editor_hwnd)
            || !is_popup_receiver(native)?
        {
            return Err(particle_menu_error(
                "the receiver is not the exact Particle File popup",
            ));
        }
        let menu_runtime = menu.get_runtime_id().map_err(uia_error)?;
        let native_menu = automation
            .element_from_handle(Handle::from(popup.as_raw()))
            .map_err(uia_error)?;
        if menu_runtime.is_empty()
            || native_menu.get_runtime_id().map_err(uia_error)? != menu_runtime
            || !automation
                .compare_elements(&native_menu, &menu)
                .map_err(uia_error)?
        {
            return Err(particle_menu_error(
                "the native receiver does not resolve to the exact File popup",
            ));
        }
        Ok(Self {
            popup,
            owner,
            thread,
            menu_runtime,
            action_runtime,
            bounds,
            screen,
            location: client_location(native, screen)?,
        })
    }

    fn verify_windows(
        &self,
        baseline: &[WindowSnapshot],
        current: &[WindowSnapshot],
    ) -> Result<(), EditorMenuActionErr> {
        let extras: Vec<_> = current
            .iter()
            .filter(|window| window.handle() != self.popup && !baseline.contains(window))
            .collect();
        let has_only_optional_shadow = match extras.as_slice() {
            [] => true,
            [shadow] => {
                shadow.framework_id() == "Win32"
                    && shadow.class_name() == "SysShadow"
                    && shadow.automation_id().is_empty()
                    && shadow.title().is_empty()
                    && shadow.owner().is_none()
                    && shadow.enabled()
                    && !shadow.runtime_id().is_empty()
            }
            _ => false,
        };
        let popup = current.iter().find(|window| window.handle() == self.popup);
        if baseline.iter().all(|window| current.contains(window))
            && popup.is_some_and(|window| {
                window.automation_id() == MENU_POPUP
                    && window.class_name() == "QMenu"
                    && window.framework_id() == "Qt"
                    && window.enabled()
                    && window.runtime_id() == self.menu_runtime
            })
            && has_only_optional_shadow
        {
            return Ok(());
        }

        let mut changes = Vec::new();
        for before in baseline.iter().filter(|window| !current.contains(window)) {
            let after = current
                .iter()
                .find(|window| window.handle() == before.handle());
            match after {
                Some(after) => changes.push(format!("changed {before:?} to {after:?}")),
                None => changes.push(format!("lost {before:?}")),
            }
        }
        if !has_only_optional_shadow {
            changes.extend(extras.into_iter().filter_map(|window| {
                let new_handle = baseline
                    .iter()
                    .all(|before| before.handle() != window.handle());
                new_handle.then(|| format!("unexpected {window:?}"))
            }));
        }
        Err(particle_menu_error(format!(
            "the Workbench surfaces changed while selecting Save Effect. Expected popup HWND {} with runtime {:?}, captured {popup:?}. Surface differences {:?}",
            self.popup, self.menu_runtime, changes,
        )))
    }

    fn post(
        &self,
        editor: &WindowSnapshot,
        created: u64,
        caller_thread: u32,
        check_pending: impl Fn() -> Result<(), ParticleMenuDispatchErr>,
    ) -> Result<(), ParticleMenuDispatchErr> {
        let pid = editor.process_id();
        let editor_window = editor.handle();
        for (index, (message, button)) in [(WM_LBUTTONDOWN, MK_LBUTTON), (WM_LBUTTONUP, 0)]
            .into_iter()
            .enumerate()
        {
            let classify = |error| {
                if index == 0 {
                    ParticleMenuDispatchErr::BeforePost(error)
                } else {
                    ParticleMenuDispatchErr::Ambiguous(error)
                }
            };
            if !runs_as_created(pid, created)
                || window_thread(hwnd(editor_window), pid).map_err(classify)? != self.thread
            {
                return Err(classify(EditorMenuActionErr::WindowUnavailable {
                    window: editor_window,
                }));
            }
            self.verify_receiver(pid, caller_thread).map_err(classify)?;
            check_pending()?;
            // SAFETY: This posts integer button parameters only to the exact popup HWND
            // on the verified inactive desktop, without moving the cursor or focus.
            if unsafe { PostMessageW(hwnd(self.popup), message, button, self.location) } == 0 {
                return Err(classify(particle_menu_error(
                    io::Error::last_os_error().to_string(),
                )));
            }
        }
        Ok(())
    }

    fn verify_receiver(
        &self,
        pid: NonZeroU32,
        caller_thread: u32,
    ) -> Result<(), EditorMenuActionErr> {
        let native = hwnd(self.popup);
        if native_window_at(self.screen) != native
            || window_thread(native, pid)? != self.thread
            || native_owner(native) != self.owner
            || !is_popup_receiver(native)?
            || client_location(native, self.screen)? != self.location
        {
            return Err(particle_menu_error(
                "the exact native File popup changed before the click",
            ));
        }
        desktop::require_inactive(self.popup, pid, caller_thread)
            .map_err(|error| particle_menu_error(error.to_string()))
    }
}

fn wait_for_save_effect(
    automation: &UIAutomation,
    editor: &WindowSnapshot,
    file_runtime: &[i32],
    before_save: &[Vec<i32>],
    check_pending: impl Fn() -> Result<(), ParticleMenuDispatchErr>,
) -> Result<UIElement, ParticleMenuDispatchErr> {
    let pid = editor.process_id();
    let start = Instant::now();
    loop {
        check_pending()?;
        let root = resolve_observed_root(automation, pid, editor)
            .map_err(|error| particle_menu_error(error.to_string()))?;
        let file = exact_file_item(automation, &root, editor)?;
        if file.get_runtime_id().map_err(uia_error)? != file_runtime {
            return Err(particle_menu_error("the exact File menu changed after expansion").into());
        }
        let descendants = menu_items(automation, &file, pid, SAVE_EFFECT)?;
        let file_rows = descendants.len();
        let contained = save_effects(descendants, &[])?;
        let (choices, root_rows) = if contained.is_empty() {
            let from_root = menu_items(automation, &root, pid, SAVE_EFFECT)?;
            let count = from_root.len();
            (save_effects(from_root, before_save)?, count)
        } else {
            (contained, 0)
        };
        match choices.as_slice() {
            [(item, _)] => return Ok(item.clone()),
            [] => {
                let state = file
                    .get_pattern::<UIExpandCollapsePattern>()
                    .and_then(|pattern| pattern.get_state());
                // A menu still closed after the grace period will not open.
                let closed = start.elapsed() >= MENU_OPEN_GRACE
                    && matches!(state, Ok(ExpandCollapseState::Collapsed));
                if !closed && start.elapsed() < EDITOR_ACTION_WAIT {
                    std::thread::sleep(EDITOR_ACTION_POLL);
                    continue;
                }
                check_pending()?;
                return Err(particle_menu_error(format!(
                    "no enabled visible Save Effect action after {:?}; File state {state:?}; named rows beneath File: {file_rows}, beneath editor: {root_rows}",
                    start.elapsed(),
                )).into());
            }
            _ => {
                return Err(EditorMenuActionErr::ActionShape {
                    window: editor.handle(),
                    name: SAVE_EFFECT,
                    count: choices.len(),
                    waited: start.elapsed(),
                }
                .into());
            }
        }
    }
}

/// Whether the posted click opened anything. Qt handles the release, closes
/// the menu and runs the triggered action before it answers again, so once
/// the menu reports closed, a picker that the click opened is already listed.
fn click_opened(
    automation: &UIAutomation,
    pid: NonZeroU32,
    file: &UIExpandCollapsePattern,
    baseline: &[WindowSnapshot],
    check_pending: impl Fn() -> Result<(), ParticleMenuDispatchErr>,
) -> Result<bool, ParticleMenuDispatchErr> {
    let opened = || {
        let windows = capture_particle_windows(automation, pid)
            .map_err(ParticleMenuDispatchErr::Ambiguous)?;
        Ok(windows.iter().any(|window| {
            window.class_name() != "SysShadow"
                && baseline
                    .iter()
                    .all(|before| before.handle() != window.handle())
        }))
    };
    let start = Instant::now();
    loop {
        check_pending()?;
        if is_collapsed(file) {
            if opened()? {
                return Ok(true);
            }
            // An action that opens its picker a moment later still counts.
            std::thread::sleep(CLICK_SETTLE);
            return opened();
        }
        if start.elapsed() >= EDITOR_ACTION_WAIT {
            return Err(ParticleMenuDispatchErr::Ambiguous(particle_menu_error(
                "the File menu stayed open after the click",
            )));
        }
        std::thread::sleep(EDITOR_ACTION_POLL);
    }
}

fn is_collapsed(file: &UIExpandCollapsePattern) -> bool {
    matches!(file.get_state(), Ok(ExpandCollapseState::Collapsed))
}

fn exact_file_item(
    automation: &UIAutomation,
    root: &UIElement,
    editor: &WindowSnapshot,
) -> Result<UIElement, EditorMenuActionErr> {
    let file_menus = menu_items(automation, root, editor.process_id(), "File")?;
    let [file] = file_menus.as_slice() else {
        return Err(EditorMenuActionErr::FileMenuShape {
            window: editor.handle(),
            count: file_menus.len(),
        });
    };
    if file.get_automation_id().map_err(uia_error)? != FILE_ACTION {
        return Err(particle_menu_error(
            "the unique File menu has an unexpected identity",
        ));
    }
    Ok(file.clone())
}

fn save_effects(
    items: Vec<UIElement>,
    excluded: &[Vec<i32>],
) -> Result<Vec<(UIElement, Vec<i32>)>, EditorMenuActionErr> {
    let mut visible = Vec::new();
    for action in items {
        if visible_action(&action, SAVE_ACTION)? {
            let runtime = action.get_runtime_id().map_err(uia_error)?;
            if !runtime.is_empty() && !excluded.contains(&runtime) {
                visible.push((action, runtime));
            }
        }
    }
    Ok(visible)
}

fn file_popup(
    automation: &UIAutomation,
    action: &UIElement,
    pid: NonZeroU32,
    file_runtime: &[i32],
) -> Result<UIElement, EditorMenuActionErr> {
    let walker = automation.get_raw_view_walker().map_err(uia_error)?;
    let mut cursor = action.clone();
    let mut menu = None;
    for _ in 0..10 {
        cursor = walker.get_parent(&cursor).map_err(uia_error)?;
        if cursor.get_process_id().map_err(uia_error)? != pid.get() {
            break;
        }
        let control = cursor.get_control_type().map_err(uia_error)?;
        if control == ControlType::Menu
            && cursor.get_classname().map_err(uia_error)? == "QMenu"
            && cursor.get_framework_id().map_err(uia_error)? == "Qt"
            && visible_action(&cursor, MENU_POPUP)?
        {
            if menu.replace(cursor.clone()).is_some() {
                break;
            }
        } else if control == ControlType::MenuItem
            && cursor.get_name().map_err(uia_error)? == "File"
            && cursor.get_automation_id().map_err(uia_error)? == FILE_ACTION
            && cursor.get_runtime_id().map_err(uia_error)? == file_runtime
            && let Some(menu) = menu
        {
            return Ok(menu);
        }
    }
    Err(particle_menu_error(
        "Save Effect is not a member of the exact expanded File popup",
    ))
}

fn visible_action(item: &UIElement, expected_id: &str) -> Result<bool, EditorMenuActionErr> {
    Ok(item.get_automation_id().map_err(uia_error)? == expected_id
        && item.is_enabled().map_err(uia_error)?
        && !item.is_offscreen().map_err(uia_error)?)
}

fn capture_particle_windows(
    automation: &UIAutomation,
    pid: NonZeroU32,
) -> Result<Vec<WindowSnapshot>, EditorMenuActionErr> {
    Ok(observe_windows(automation, pid)
        .map_err(|error| particle_menu_error(error.to_string()))?
        .into_iter()
        .filter(|window| !is_input_indicator(window) && !is_workbench_notification(window))
        .collect())
}

fn particle_ready_baseline(
    automation: &UIAutomation,
    editor: &WindowSnapshot,
) -> Result<Vec<WindowSnapshot>, EditorMenuActionErr> {
    let windows = capture_particle_windows(automation, editor.process_id())?;
    if !windows.contains(editor)
        || windows.iter().any(|candidate| {
            !candidate.enabled()
                || candidate.owner().is_some()
                || matches!(candidate.class_name(), "QMenu" | "QMessageBox" | "#32770")
                || matches!(
                    candidate.automation_id(),
                    "Arma4WorkbenchApp.FileDlg" | "Arma4WorkbenchApp.SaveChangesDialog"
                )
        })
    {
        return Err(particle_menu_error(
            "the original Particle window changed or a prompt is already open",
        ));
    }
    Ok(windows)
}

const fn hwnd(window: WindowHandle) -> HWND {
    ptr::with_exposed_provenance_mut(window.as_raw().cast_unsigned())
}

fn native_window_at([x, y]: [i32; 2]) -> HWND {
    // SAFETY: This is a read-only hit test on the calling worker's desktop.
    unsafe { WindowFromPoint(POINT { x, y }) }
}

fn native_owner(window: HWND) -> HWND {
    // SAFETY: The HWND is opaque, and a missing owner is reported as null.
    unsafe { GetWindow(window, GW_OWNER) }
}

fn window_thread(window: HWND, pid: NonZeroU32) -> Result<u32, EditorMenuActionErr> {
    let mut actual_pid = 0;
    // SAFETY: The HWND is opaque and the PID output lives through the call.
    let thread = unsafe { GetWindowThreadProcessId(window, &raw mut actual_pid) };
    if thread == 0 || actual_pid != pid.get() {
        return Err(particle_menu_error(
            "the popup window does not belong to the inspected Workbench",
        ));
    }
    Ok(thread)
}

fn is_popup_receiver(window: HWND) -> Result<bool, EditorMenuActionErr> {
    // SAFETY: The HWND is opaque and the query returns zero for an invalid window.
    let enabled = unsafe { IsWindowEnabled(window) } != 0;
    // SAFETY: No handle or memory is retained by the visibility check.
    let visible = unsafe { IsWindowVisible(window) } != 0;
    // SAFETY: The HWND is opaque and a missing ancestor is reported as null.
    let top_level = unsafe { GetAncestor(window, GA_ROOT) } == window;
    let mut name = [0_u16; 256];
    let capacity =
        i32::try_from(name.len()).map_err(|error| particle_menu_error(error.to_string()))?;
    // SAFETY: The class output is writable for the explicit UTF-16 capacity.
    let length = unsafe { GetClassNameW(window, name.as_mut_ptr(), capacity) };
    let length = usize::try_from(length).map_err(|error| particle_menu_error(error.to_string()))?;
    let native_class = name.iter().take(length).copied();
    Ok(enabled && visible && top_level && native_class.eq(NATIVE_POPUP_CLASS.encode_utf16()))
}

fn client_location(window: HWND, [x, y]: [i32; 2]) -> Result<LPARAM, EditorMenuActionErr> {
    let cb_size = u32::try_from(size_of::<WINDOWINFO>())
        .map_err(|error| particle_menu_error(error.to_string()))?;
    let mut info = WINDOWINFO {
        cbSize: cb_size,
        ..WINDOWINFO::default()
    };
    // SAFETY: WINDOWINFO's writable output and its size field are valid through the call.
    if unsafe { GetWindowInfo(window, &raw mut info) } == 0 {
        return Err(particle_menu_error(io::Error::last_os_error().to_string()));
    }
    let rect = info.rcClient;
    if !((rect.left..rect.right).contains(&x) && (rect.top..rect.bottom).contains(&y)) {
        return Err(particle_menu_error(
            "Save Effect lies outside the popup client rectangle",
        ));
    }
    let offset = |screen: i32, start: i32| {
        screen
            .checked_sub(start)
            .and_then(|value| i16::try_from(value).ok())
            .ok_or_else(|| particle_menu_error("the popup client point could not be represented"))
    };
    let [x0, x1] = offset(x, rect.left)?.to_le_bytes();
    let [y0, y1] = offset(y, rect.top)?.to_le_bytes();
    isize::try_from(u32::from_le_bytes([x0, x1, y0, y1]))
        .map_err(|error| particle_menu_error(error.to_string()))
}

#[expect(
    clippy::needless_pass_by_value,
    reason = "map_err owns the UI Automation error"
)]
fn uia_error(error: uiautomation::Error) -> EditorMenuActionErr {
    particle_menu_error(error.to_string())
}

fn particle_menu_error(message: impl Into<String>) -> EditorMenuActionErr {
    EditorMenuActionErr::Automation {
        operation: "open Particle File > Save Effect on the inactive desktop",
        message: message.into(),
    }
}
