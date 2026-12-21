# Procedural Animation Editor

Procedural animation projects and signals - `.pap` and `.siga`. The editor is a standalone multi-document tabbed surface.

## Save workflow

Enumerate every document tab. Save each bound dirty tab by its captured runtime identity; no procedural-animation document can be unbound. Clean tabs require no action. Correlate any unexpected modal with the editor HWND and selected captured tab before resolving it.

# Window and Tab Behavior

The editor root HWND and captured tab runtime identities are the targeting boundary.

## Window Identity

### Retained UI Automation profile

[LIVE] The Procedural Animation Editor root is discoverable by expected
Workbench PID and exact AutomationId. Closing a clean editor removed that window without a modal.

| Relationship | AutomationId | Control type | Name | Patterns and state | Selector and action |
|---|---|---|---|---|---|
| Top-level editor root shared by all procedural-animation tabs and prospective owner of editor modals | `Arma4WorkbenchApp.ProcAnimEditorMainWindow` | `Window` | `Procedural Animation Editor` with no document; otherwise the selected-document title patterns below | Enabled in the modal-free capture; selection is not applicable; exposes the `Raise` secondary action | Enumerate top-level HWNDs owned by the expected Workbench PID, require this AutomationId, read `Name` as active-document state, and use `Raise` only when foreground activation is required |

The HWND is shared by all tabs and is valid only while the root remains open.
Closing removes the root, and reopening requires PID-scoped enumeration and UI
Automation capture again.

### Editor Root AutomationId

The root AutomationId is `Arma4WorkbenchApp.ProcAnimEditorMainWindow`.

### Workbench Process

The root and HWND are constrained to the expected Workbench PID.

### Editor HWND

All document tabs share one editor HWND, which must be recaptured after reopen.

### Window Cardinality

One Procedural Animation Editor root hosts multiple documents.

### Fresh-Open Title

The no-document title is `Procedural Animation Editor`.

### Unbound Clean Title

Documents are named and bound when created.

### Unbound Dirty Title

The editor does not permit an unbound document.

### Bound Clean Title

[LIVE] Selecting a bound document uses
`Procedural Animation Editor - $<AddonID>:<resource_path>` for both `.pap`
and `.siga` documents.

### Bound Dirty Title

[LIVE] A dirty `.pap` or `.siga` adds a trailing `*` to the bound title.

### Active-Document Title Behavior

Selecting a tab changes the window title to the active document.

### Module Presence

Module presence can be restored or latched and does not replace root-window observation.

### Close Observation

Absence of the Procedural Animation Editor UI Automation root is the close signal.

## Document Multiplicity

### Unbound Documents Allowed

No. Projects and signals are named and saved when created.

### Simultaneous Documents

[LIVE] The maximum observed count is two simultaneous document tabs. `.pap`
and `.siga` are both tabbed document types; two is an observed count, not an
asserted engine limit.

### Duplicate Names

Duplicate basenames can coexist with distinct runtime IDs.

### Open Behavior

[LIVE] Distinct resources open as tabs. Reopening an identical saved resource selects its existing runtime-ID tab and does not create another tab.

### Save Scope

Save acts on the selected captured tab.

### Close Scope

Module close affects the editor window; force kill affects the entire Workbench process.

## Tab Identity

### Retained UI Automation profile

[LIVE] Qualification opens two bound `.pap` resources named `Duplicate.pap`
from separate project-relative directories under one freshly captured
Procedural Animation Editor root. Each document target is the Workbench PID,
the shared editor HWND, the tab runtime ID, its observed label, the tab-bar
AutomationId, and whether the tab was selected at capture. The PID, HWND, and
runtime ID are session-scoped evidence only and must be recaptured for each
operation.

| Relationship | AutomationId | Control type | Name | Patterns and state | Selector and action |
|---|---|---|---|---|---|
| Document selection container under the Procedural Animation Editor root | `Arma4WorkbenchApp.ProcAnimEditorMainWindow.centralwidget.tabWidget.qt_tabwidget_tabbar` | `Tab` | Current document label | Selection pattern; exactly one tab is selected while documents are open | Resolve only below the captured editor HWND in the expected Workbench PID |
| Child document tab | Same as its selection container | `TabItem` | `.pap` or `.siga` filename with optional trailing dirty `*`; duplicate names are allowed | Selection-item pattern, runtime ID, and selected-at-capture state | Select by the captured runtime ID, then re-observe the selected tab and active title before acting |

The qualification opens `First/Duplicate.pap` and `Second/Duplicate.pap`,
captures both targets, selects and saves each in turn, and verifies that the
selected title names the target just saved. A visible label never selects a
document. Selection, a dirty-marker change, and Save preserve the target; Save
As creates a new tab target. A close, reopen, or Workbench restart invalidates
all captured targets even when a later UIA runtime ID happens to have the same
numeric value, so every later action must start with a fresh PID-scoped root
and tab capture.

For a close-triggered modal, begin the watch with the captured target baseline.
Accept a prompt only when its PID and owner HWND match that baseline and the
currently selected captured tab identifies a sole source document. If selection
is unavailable after a preceding dismissal, the only permitted fallback is one
unconsumed captured target for that verified owner; otherwise fail closed as
ambiguous.

### Tab Bar AutomationId

`Arma4WorkbenchApp.ProcAnimEditorMainWindow.centralwidget.tabWidget.qt_tabwidget_tabbar`.

### Tab Control Shape

Exactly one document tab is selected and inactive tabs are captured.

### Runtime Identity

The runtime ID survives selection, dirty-state changes, and Save. Save As opens the renamed procedural-animation document with a different runtime ID. Reload-modal behavior remains pending.

### Bound Clean Label

Labels include a `.pap` or `.siga` filename.

### Bound Dirty Label

Bound `.pap` and `.siga` tabs retain their project-relative paths and have a trailing marker, for example `PrivateManualDirtyLabels/PrivateDirtyProcAnim.pap*` and `PrivateManualDirtyLabels/PrivateDirtyProcAnim.siga*`.

### Unbound Clean Label

No unbound document tab can exist.

### Unbound Dirty Label

No unbound document tab can exist.

### Inactive Dirty Visibility

An inactive dirty `.pap` tab preserves its trailing marker, for example `PrivateProcAnimInactiveDirty/First.pap*` after selecting a second document tab.

### Active-Document Correlation

The selected tab correlates with the document named by the window title.

### Exact Targeting

Live duplicate-basename qualification selected and saved each runtime ID independently.

### Modal Attribution

With two dirty `Duplicate.siga` tabs from different resources, the watcher attributed each close prompt by Workbench PID, owner HWND, and selected tab runtime ID, then dismissed both prompts. The prompt named only the shared filename.

# Modals

Modal capture records PID, owner HWND, modal HWND, AutomationId, text, controls,
source-document correlation, and the dismissal postcondition.

## Modal Trigger Inventory

Open, bound save, bound Save As composition, and clean close are qualified.
Dirty `.siga` and `.pap` close raise an attributed Save Changes modal.
Choosing `No` for the qualified `.pap` whole-editor close produces no
follow-up modal, closes the captured editor HWND, and preserves the source
bytes. Other operations remain incomplete.

| Operation | No document | Bound clean | Bound dirty | Unbound clean | Unbound dirty |
|---|---|---|---|---|---|
| Open editor | [LIVE] Modal-free; opens the editor root | Existing-root behavior is pending | Existing-root behavior is pending | Not applicable | Not applicable |
| Open existing | [LIVE] Modal-free | [LIVE] Additional clean `.pap` resources open as tabs | Opening while another tab is dirty is pending | Not applicable | Not applicable |
| Save | Not applicable | [LIVE] Modal-free active-document save | [LIVE] Modal-free through File > Save All for `.pap` and `.siga` | Not applicable | Not applicable |
| Save As | Not applicable | Deferred; host composition is qualified separately from native picker behavior | Deferred | Not applicable | Not applicable |
| Rebind | Not applicable; Procedural Animation uses document tabs | Not applicable | Not applicable | Not applicable | Not applicable |
| Close document | Not applicable | Clean tab-close behavior is pending | Dirty `.pap` and `.siga` expose a document-naming save prompt; complete per-type outcomes remain pending | Not applicable | Not applicable |
| Close editor | [LIVE] Modal-free | [LIVE] Modal-free | [LIVE] One attributed `.pap` prompt; `No` closes without a follow-up and preserves the source. `.siga` and multi-tab sequences remain pending | Not applicable | Not applicable |

## Save Modal

A dirty `.siga` or `.pap` tab opens a document-specific message box whose
title and semantic text are `Save changes to '<project_relative_path>'?`.
The `.pap` qualification retained
`PrivateProcAnimCloseModal/DirtyClose.pap`, so the prompt corroborates the
selected captured tab by full visible path rather than basename alone.

The modal root AutomationId is `Arma4WorkbenchApp.QMessageBox`; its text label
is `Arma4WorkbenchApp.QMessageBox.qt_msgbox_label`, and its button box is
`Arma4WorkbenchApp.QMessageBox.qt_msgbox_buttonbox`. `Yes`, `No`, and `Cancel`
share AutomationId
`Arma4WorkbenchApp.QMessageBox.qt_msgbox_buttonbox.QPushButton`; retain their
names, control types, and runtime IDs together.

For the qualified `.pap` whole-editor close, Workbench PID, owner HWND, and
selected `PrivateProcAnimCloseModal/DirtyClose.pap*` tab runtime identity
attributed the modal. Choosing `No` produced no follow-up modal, closed the
captured editor HWND, and left the `.pap` bytes unchanged. Save and Cancel
outcomes remain pending.

## Save As Modal

For `.siga`, Save As opens `Create Signal` at `Arma4WorkbenchApp.FileDlg`, uses the shared filename/OK/Cancel IDs, fixes `.siga`, and suggests `_Copy`. The `.pap` shape and full cancellation outcome are pending.

## External Modification / Reload Modal

No reload-dialog shape or safe outcome is recorded.

## Destination Collision / Overwrite Modal

Collision behavior is not recorded for `.pap` or `.siga`.

## Other Blocking Modals

No complete procedural-animation validation-modal inventory exists.

# Core Actions

## Save for *bound* document

[LIVE] `ProcAnimEditor.Save()` returned false and left a dirty document
dirty. `ExecuteAction` with `File`, `Save All` saved every dirty tab and
changed only the document files. The `Constants` toolbar button made a `.pap`
dirty, and `Value` a `.siga`.

[LIVE] A tab label is the project-relative path. `save-all` reads each dirty
tab's project and path from the selected title. It selects a dirty tab that
is not selected, and then the original tab again. The file must be a
registered resource in the selected project. After File > Save All it
verifies clean tabs and changed bytes for every planned document. A dirty
`.pap` and `.siga` saved in one run and kept the original selection. A
read-only `.pap` was refused before dispatch and stayed dirty.

[LIVE] `close` saved a dirty `.pap` and exited with code 0. `reload-scripts`
saved a dirty `.pap`, reloaded, and left the editor open with the same clean
tab.

## Save As for *bound* document

[LIVE] A probe saved the document, copied its file, registered the copy and bound it.

## Save As for *unbound* document

Not applicable because these documents cannot be unbound.

## Graceful Close

[LIVE] `close-editor procedural-animation` saved a dirty document, closed the editor and left the
other open editors as they were.

## Close and Discard Unsaved

[LIVE] A dirty bound `.pap` tab is attributed by its Workbench PID, editor
HWND, and selected captured tab runtime identity. The persistent driver adds
one constants node, waits for the tab's trailing `*`, begins the modal watch
before close dispatch, matches the owned document-specific prompt, invokes
`No`, observes no follow-up modal, observes the captured HWND close, and
verifies that the source bytes are unchanged. `.siga` discard is also
qualified; Save, Cancel, and multi-document whole-editor close behavior remain
pending. Force kill remains process-wide.
