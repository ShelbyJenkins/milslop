# Anim Editor

Animation workspace - `.aw`. Animation Editor is a standalone,
single-workspace surface without document tabs.

## Save workflow

The toolbar's `Save Workspace` and `Save Animations` buttons show pending
edits. The window title identifies the workspace even while it is dirty.
See [saving a bound workspace](#save-for-bound-document) for the files each
action can write.

# Window and Tab Behavior

The editor root HWND is the surface identity. A title is document state, not a
replacement for process and window correlation.

## Window Identity

### Retained UI Automation profile

[LIVE] The Animation Editor root is discoverable by expected Workbench PID and
exact AutomationId. Closing a clean editor removed that window without a modal.

| Relationship | AutomationId | Control type | Name | Patterns and state | Selector and action |
|---|---|---|---|---|---|
| Top-level editor root and prospective owner of editor modals | `Arma4WorkbenchApp.AnimEditor` | `Window` | `Animation Editor` when no workspace is open; otherwise the dynamic title patterns below | Enabled in the modal-free capture; selection is not applicable; exposes the `Raise` secondary action | Enumerate top-level HWNDs owned by the expected Workbench PID, require this AutomationId, read `Name` as state, and use `Raise` only when foreground activation is required |
| Active-workspace dirty signal beneath the editor's main toolbar | `Arma4WorkbenchApp.AnimEditor.mainToolBar.QToolButton` | `Button` | `Save Workspace` | Disabled for the freshly opened bound workspace; the same captured runtime identity becomes enabled after an in-memory workspace mutation | Resolve below the captured editor HWND by AutomationId, control type, and exact name; retain the fresh runtime ID and poll that identity. Reject a missing, duplicate, renamed, or replaced control instead of inferring dirtiness from another toolbar button |

The HWND is valid only while that root remains open. Closing removes the root,
and reopening requires PID-scoped enumeration and UI Automation capture again.

### Editor Root AutomationId

The editor root AutomationId is `Arma4WorkbenchApp.AnimEditor`.

### Workbench Process

The UI Automation root is matched to a native top-level window owned by the expected Workbench PID.

### Editor HWND

The root HWND is the editor target for the current session. Closing destroys it, so reopening requires a fresh capture. Auxiliary top-level windows are not document identities.

### Window Cardinality

One Animation Editor root and one active workspace are supported per Workbench process.

### Fresh-Open Title

The no-document title is `Animation Editor`.

### Unbound Clean Title

Animation workspaces are named during creation. The bare editor is an open surface without a document, not an unbound workspace.

### Unbound Dirty Title

Animation Editor does not expose an unbound workspace state.

### Bound Clean Title

A bound workspace uses `Animation Editor - <file_name>.aw`.

[LIVE] A workspace in a project subfolder showed its project-relative path,
`Animation Editor - <folder>/<file_name>.aw`.

### Bound Dirty Title

[LIVE] A dirty workspace retains `Animation Editor - <file_name>.aw` and does
not gain `*`. The `Save Workspace` button is the qualified dirty signal: it is
disabled when the bound workspace opens clean and the same captured runtime
identity becomes enabled after an in-memory mutation. Runtime identity is
session-scoped and must be captured again with each editor HWND.

### Active-Document Title Behavior

The editor has one workspace and no document tabs. The title names that workspace when bound.

### Module Presence

`Workbench.GetModule(AnimEditor)` can already be non-null because of session restore and remains supplementary to the live window.

### Close Observation

Absence of the `Arma4WorkbenchApp.AnimEditor` root is the close signal. Module presence alone is not a close postcondition.

## Document Multiplicity

### Unbound Documents Allowed

No. New workspaces are created path-first.

### Simultaneous Documents

Animation Editor exposes one replaceable workspace surface and no document tabs.

### Duplicate Names

Only one workspace can be active in the editor.

### Open Behavior

[LIVE] Opening a bound workspace targets the single surface. Reopening the identical saved workspace retains that surface; dirty replacement is handled in the modal-qualification wave.

### Save Scope

`AnimEditor.Save()` affects the one active workspace.

### Close Scope

`CloseModule(AnimEditor)` closes the editor window and workspace while leaving Workbench alive; emergency force kill terminates the whole process.

## Tab Identity

The Animation Editor has one document window. Capture its HWND in the selected
Workbench process and read the title to identify the document.

# Modals

Modal qualification records the Workbench PID, owner HWND, modal HWND, root
AutomationId, text, actionable controls, source correlation, and dismissal
postcondition.

## Modal Trigger Inventory

Opening and clean close are modal-free. Dirty close opens Save Changes. Bound UI duplication opens editor-specific dialogs. Save All, quit, play, reload, and external-write behavior remain incompletely qualified.

| Operation | No workspace | Bound clean | Bound dirty | Unbound clean | Unbound dirty |
|---|---|---|---|---|---|
| Open editor | [LIVE] Modal-free; opens the bare editor root | Existing-root behavior is pending | Existing-root behavior is pending | Not applicable | Not applicable |
| Open existing | [LIVE] Modal-free | [LIVE] Reopening the identical workspace retains the surface without a modal | Replacement behavior is pending | Not applicable | Not applicable |
| Save | Not applicable | [LIVE] Modal-free bound save | [LIVE] Modal-free through File > Save Workspace; a file that cannot be written opens a `Save Workspace` message box | Not applicable | Not applicable |
| Save As | Not applicable | Deferred; native `Duplicate Workspace` dialog qualification is outside the current Save As recipe wave | Deferred | Not applicable | Not applicable |
| Rebind | [LIVE] Initial binding is modal-free | Clean replacement is pending | Dirty replacement is pending | Not applicable | Not applicable |
| Close document | Not applicable; no separate document-close surface | Same as close editor | Same as close editor | Not applicable | Not applicable |
| Close editor | [LIVE] Modal-free | [LIVE] Modal-free | [LIVE] One attributed `Save Changes`; `No` closes without a follow-up and preserves the `.aw` | Not applicable | Not applicable |
| Reload | [LIVE] Native reload fails while the editor is open, with no modal | [LIVE] Same | Pending | Not applicable | Not applicable |

## Save Modal

Dirty close opens `Save Changes` with `Save changes before closing?` and `Yes`, `No`, and `Cancel`. The prompt does not name the workspace, so attribution requires the owner HWND and bound title. `No` discarded the qualified mutation; the other UIA outcomes remain pending.

| Relationship | AutomationId | Control type | Name or text | State and pattern | Selector and action |
|---|---|---|---|---|---|
| Owned modal root created by closing the captured dirty workspace | `Arma4WorkbenchApp.QMessageBox` | `Window` | `Save Changes` | Enabled and modal to the captured Animation Editor HWND | Capture the visible-window baseline before close, then accept one new modal owned by that HWND in the expected Workbench PID and require the complete control profile below |
| Prompt text beneath the modal root | `Arma4WorkbenchApp.QMessageBox.qt_msgbox_label` | `Text` | `Save changes before closing?` | Read-only semantic text; it does not name the workspace | Require the exact text and attribute the source through the owner HWND plus the previously captured bound `.aw` path |
| Action container beneath the modal root | `Arma4WorkbenchApp.QMessageBox.qt_msgbox_buttonbox` | `Group` | Empty | Enabled container for the three actions | Resolve below the captured modal root; do not use it as the action target |
| Save action in the action container | `Arma4WorkbenchApp.QMessageBox.qt_msgbox_buttonbox.QPushButton` | `Button` | `Yes` | Enabled; shares its AutomationId with the other actions | Match AutomationId, control type, and exact name together; save outcome remains pending |
| Qualified discard action in the action container | `Arma4WorkbenchApp.QMessageBox.qt_msgbox_buttonbox.QPushButton` | `Button` | `No` | Enabled; shares its AutomationId with the other actions | Match AutomationId, control type, and exact name together, invoke it, require the modal and captured editor HWND to disappear, require no follow-up modal, and require the bound `.aw` bytes to remain unchanged |
| Cancel action in the action container | `Arma4WorkbenchApp.QMessageBox.qt_msgbox_buttonbox.QPushButton` | `Button` | `Cancel` | Enabled; shares its AutomationId with the other actions | Match AutomationId, control type, and exact name together; cancel outcome remains pending |

## Save As Modal

There is no literal Save As command. `Duplicate Workspace` is the UI equivalent and opens a custom mapping dialog, then `Choose a file` with fixed `.aw`. Their complete AutomationIds and cancel postconditions are not qualified.

## External Modification / Reload Modal

No Animation Editor reload-dialog shape or safe action outcome has been recorded.

## Destination Collision / Overwrite Modal

Duplicate-workspace destination collision behavior has not been recorded.

## Other Blocking Modals

`New Workspace` opens `Arma4WorkbenchApp.AnimNewWorkspaceDialog`; its name edit is `Arma4WorkbenchApp.AnimNewWorkspaceDialog.standartLineEdit`. Creation can raise `Missing preview model.` The remaining controls and safe dismissal behavior are incomplete.

# Core Actions

## Save for *bound* document

[LIVE] The File menu and toolbar have `Save Workspace` and `Save Animations`.
Both were disabled on a clean workspace. Adding an animation group enabled
`Save Workspace` only. A workspace with no template took no edit: the
Animation Sets add button asked for a group name and then showed an `Error`
box. A base-game template took none either: the box said `Cannot add the
group.` and the workspace stayed saved.

[LIVE] `AnimEditor.Save()` returned false and left an unsaved workspace
unsaved. `ExecuteAction` with `File`, `Save Workspace` saved it and disabled
the button. A save wrote only the files whose content changed, with LF line
endings and no final newline. The first save of hand-written files rewrote
all of them and added the `Debug`, `AudioTesting` and `IkTesting` blocks.
Saving a clean workspace changed no file.

[LIVE] With a read-only template, `Save Workspace` opened a `Save Workspace`
message box, `Cannot save anim set template <resource>`, with `OK`.
`ExecuteAction` did not answer while the box stayed open.

[LIVE] `save-all` reads the title's path in the selected project. It collects
the workspace and every `.ast`, `.asi`, `.agr`, `.agf`, `.asy` and `.aex`
resource that these files name. Each one in the selected project must be a
registered, writable file. A packed one is left out, because Workbench writes
no packed file. One that is a file of another project stops the save before
dispatch. After File > Save Workspace it verifies a clean editor, a changed
file and unchanged metadata. A dirty workspace saved, with its own graph and
with a base-game graph, and `close` saved one and exited with code 0. A
read-only template and a workspace that named a graph of another project
were refused before dispatch.

[LIVE] A clip opened from the editor's File Browser shows in the preview. A
preview button opens a menu with Add Generic Event, Add Weighted Event and
Add Audio Event. An added event enabled both `Save Workspace` and `Save
Animations`. Closing the editor then opened the same `Save Changes` box,
which names no file.

[LIVE] File > Save Animations wrote the event into the clip's `.txa` source
and rebuilt the `.anm`. It left `Save Workspace` enabled, and that save then
wrote nothing. File > Save Workspace alone wrote the same two files and
disabled both buttons. The first save of a hand-written `.anm.meta` rewrote
it. For a clip with no `.txa`, Save Animations opened a `Save Animation
Changes` message box and the log said `Cannot open source TXA animation.`

[LIVE] The editor does not name its unsaved clips. While `Save Animations` is
enabled, `save-all` therefore also collects every `.anm` and `.txa` file of
the selected project before File > Save Workspace. `save-all`,
`reload-scripts`, `close-editor animation` and `close` each saved a clip with
an added event.

[UNVERIFIED] An unsaved clip of another project. Nothing tells the client
that it is unsaved.

[LIVE] `close` exited with code 0 with a clean bound workspace open.
`ReloadScripts` answered `Compilation failed` while the Animation Editor was
open, with or without a workspace, and succeeded once the editor was closed.
The log said `Game Scripts reloading is not implemented in 'Animation Editor'
workbench module!`. `reload-scripts` therefore closes the editor after the
saves, reloads, and opens the editor again on the workspace its title named.
It did so with an unsaved workspace and with no workspace.

## Save As for *bound* document

[LIVE] Saving the workspace, copying the `.aw`, registering the copy and binding it opened the new workspace.

## Save As for *unbound* document

Not applicable: Animation Editor does not permit unbound workspaces.

## Graceful Close

[LIVE] `close-editor animation` saved a dirty workspace, closed the editor and left the
other open editors as they were.

## Close and Discard Unsaved

[LIVE] For a bound `.aw` workspace, the `Save Workspace` runtime identity was
captured while disabled, observed enabled after the workspace mutation, and
retained as the pre-close dirty signal. The modal watch began before the
editor-scoped close dispatch, attributed the complete `Save Changes` profile
to the captured editor HWND, and invoked the exact `No` action. No follow-up
modal appeared, the captured editor HWND disappeared, and the `.aw` source
remained byte-for-byte unchanged. Force kill remains process-wide and does not
satisfy this action.
