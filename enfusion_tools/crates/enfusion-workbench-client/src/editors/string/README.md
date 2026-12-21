# Localization Editor (String Table)

String table - `.st`, with language sidecars such as `<stem>.<locale>.conf`. Localization Editor is a standalone single-document window without tabs.

## Save workflow

A bare `String Editor` window has no table and requires no save. If the one bound table title ends in `*`, save it; a clean table requires no action. String tables are path-first and cannot be unbound. Attribute any unexpected modal to the captured String Editor HWND before resolving it.

# Window and Tab Behavior

The editor HWND is the document-target boundary because this editor has no document tabs.

## Window Identity

### Retained UI Automation profile

[LIVE] The String Editor root is discoverable by expected Workbench PID and
exact AutomationId. Closing a clean editor removed that window without a modal.

| Relationship | AutomationId | Control type | Name | Patterns and state | Selector and action |
|---|---|---|---|---|---|
| Top-level single-table editor root and prospective owner of editor modals | `Arma4WorkbenchApp.LocalizationEditorMain` | `Window` | `String Editor` with no table; otherwise the table title patterns below | Enabled in the modal-free capture; selection is not applicable; exposes the `Raise` secondary action | Enumerate top-level HWNDs owned by the expected Workbench PID, require this AutomationId, read `Name` as table state, and use `Raise` only when foreground activation is required |

The HWND is valid only while that root remains open. Closing removes the root,
and reopening requires PID-scoped enumeration and UI Automation capture again.

### Editor Root AutomationId

The root AutomationId is `Arma4WorkbenchApp.LocalizationEditorMain`.

### Workbench Process

The root and native HWND are constrained to the expected Workbench PID.

### Editor HWND

The single table is targeted by the String Editor HWND, which is recaptured after reopen.

### Window Cardinality

One String Editor window and one table are supported per Workbench process.

### Fresh-Open Title

The no-document title is `String Editor`.

### Unbound Clean Title

String tables are named and saved during creation; the bare window has no document.

### Unbound Dirty Title

Localization Editor does not permit an unbound table.

### Bound Clean Title

A bound table uses `String Editor - <absolute_or_resource_path>:<file_name>.st` as observed by Workbench.

[LIVE] A table bound from the loaded project showed `String Editor - <absolute
file path>` with forward slashes.

### Bound Dirty Title

The bound title gains a trailing `*`.

### Active-Document Title Behavior

There is one table and no inactive document. The window title is its state label.

### Module Presence

`GetModule(LocalizationEditor)` can be restored or latched and is supplementary to the live window.

### Close Observation

Absence of the `Arma4WorkbenchApp.LocalizationEditorMain` root is the close signal.

## Document Multiplicity

### Unbound Documents Allowed

No. New tables are path-first.

### Simultaneous Documents

Only one string table can be open, with no document tabs.

### Duplicate Names

One table means duplicate names cannot coexist.

### Open Behavior

Opening a table targets the single replaceable document surface; dirty replacement can require modal handling.

### Save Scope

Save affects the one active table.

### Close Scope

Module close targets the String Editor window; emergency force kill terminates all of Workbench.

## Tab Identity

The String Editor has one document window. Capture its HWND in the selected
Workbench process and read the title to identify the document.

# Modals

Modal capture records PID, owner HWND, modal HWND, AutomationId, text, controls,
source correlation, action outcome, and dismissal postcondition.

## Modal Trigger Inventory

Open, bound save, bound Save As composition, and clean close are qualified.
Dirty close opens one attributed Save Changes modal. Choosing `No` produces
no follow-up modal, closes the captured editor HWND, and preserves both the
`.st` and language-sidecar bytes. Save All, quit, play, reload, external
writes, and creation validation remain incomplete.

| Operation | No table | Bound clean | Bound dirty | Unbound clean | Unbound dirty |
|---|---|---|---|---|---|
| Open editor | [LIVE] Modal-free; opens the editor root | Existing-root behavior is pending | Existing-root behavior is pending | Not applicable | Not applicable |
| Open existing | [LIVE] Modal-free | Clean replacement behavior is pending | Dirty replacement behavior is pending | Not applicable | Not applicable |
| Save | Not applicable | [LIVE] Modal-free bound-table save | [LIVE] Helper-authored dirty table saves without a picker; complete user-edit coverage remains pending | Not applicable | Not applicable |
| Save As | Not applicable | Deferred; host composition is separate from picker qualification | Deferred | Not applicable | Not applicable |
| Rebind | [LIVE] Initial binding is modal-free | Clean replacement is pending | Dirty replacement is pending | Not applicable | Not applicable |
| Close document | Not applicable; no separate document-close surface | Same as close editor | Same as close editor | Not applicable | Not applicable |
| Close editor | [LIVE] Modal-free | [LIVE] Modal-free | [LIVE] One attributed `String Editor` prompt; `No` closes without a follow-up and preserves `.st` and locale sidecars | Not applicable | Not applicable |

## Save Modal

Dirty close opens `String Editor` with `Do you want to save changes?` and
`Yes`, `No`, `Cancel`. The modal root AutomationId is
`Arma4WorkbenchApp.QMessageBox`; its text label is
`Arma4WorkbenchApp.QMessageBox.qt_msgbox_label`, and its button box is
`Arma4WorkbenchApp.QMessageBox.qt_msgbox_buttonbox`.

`Yes`, `No`, and `Cancel` share AutomationId
`Arma4WorkbenchApp.QMessageBox.qt_msgbox_buttonbox.QPushButton`; retain their
names, control types, and runtime IDs together. The prompt does not name the
table, so attribution requires the Workbench PID, owner HWND, and previously
captured full dirty title. Choosing `No` produced no follow-up modal, closed
the captured HWND, and preserved the `.st` and `.en_us.conf` bytes. Save and
Cancel remain pending.

## Save As Modal

Localization Editor has no Save As command for an open table, and unbound tables cannot exist. `New` is a separate path-first creation dialog.

## External Modification / Reload Modal

No String Editor reload-dialog shape or safe resolution has been recorded.

## Destination Collision / Overwrite Modal

Collision behavior for `.st` and locale sidecars is not recorded.

## Other Blocking Modals

`New` opens `Create string table`, but its complete AutomationIds and safe dismissal behavior are not captured.

# Core Actions

## Save for *bound* document

[LIVE] `save-all` saves a dirty table through `EWC_Localization` `save`. The
title must name a registered `.st` inside the selected project. The client
checks write access to the table and its `<stem>.<locale>.conf` files before
dispatch, then verifies the clean title, changed table bytes and unchanged
metadata. The save changed only the `.st` for an inserted item with no text.

[LIVE] A read-only table was refused before dispatch and stayed dirty. A
table saved in the same run as a dirty unnamed Particle effect. `close` saved
a dirty table and exited with code 0. An open String Editor with no table did
not block `close`. `reload-scripts` saved a dirty table, reloaded, and left
the String Editor open on the same clean table.

## Save As for *bound* document

[LIVE] A probe saved the table, copied the `.st` and its `<stem>.*.conf` sidecars, registered the destination and bound it.

## Save As for *unbound* document

Not applicable because Localization Editor cannot contain an unbound table.

## Graceful Close

[LIVE] `close-editor localization` saved a dirty table, closed the editor and left the
other open editors as they were.

## Close and Discard Unsaved

An isolated `EWC_Localization` insertion made the bound string table dirty.
The persistent driver waited for the trailing `*`, retained the Workbench PID,
editor HWND, and full path, began the modal watch before close dispatch,
matched the owned prompt, invoked `No`, observed no follow-up modal, and
observed the captured HWND close. Both the `.st` source and `.en_us.conf`
sidecar remained byte-for-byte unchanged. Save and Cancel remain pending.
Force kill remains process-wide.
