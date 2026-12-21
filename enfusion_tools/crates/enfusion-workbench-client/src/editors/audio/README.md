# Audio Editor

Audio config projects, signals, and final mixes - `.acp`, `.sig`, and `.afm`. Audio Editor is a standalone multi-document tabbed editor.

## Save workflow

Enumerate every document tab. Save each bound dirty tab by its captured runtime identity; do not use the visible label as the target. Audio documents are path-first and cannot be unbound. Clean tabs require no action, and an unexpected modal is attributed to the owner HWND and selected captured tab before it is resolved.

# Window and Tab Behavior

The editor root HWND and captured tab runtime identities are the targeting boundary.

## Window Identity

### Retained UI Automation profile

[LIVE] The Audio Editor root is discoverable by expected Workbench PID and
exact AutomationId. Closing a clean editor removed that window without a modal.

| Relationship | AutomationId | Control type | Name | Patterns and state | Selector and action |
|---|---|---|---|---|---|
| Top-level editor root shared by all Audio document tabs and prospective owner of editor modals | `Arma4WorkbenchApp.AudioEditorMainWindow` | `Window` | `AudioEditor` with no document; otherwise the selected-document title patterns below | Enabled in the modal-free capture; selection is not applicable; exposes the `Raise` secondary action | Enumerate top-level HWNDs owned by the expected Workbench PID, require this AutomationId, read `Name` as active-document state, and use `Raise` only when foreground activation is required |

The HWND is shared by all tabs and is valid only while the root remains open.
Closing removes the root, and reopening requires PID-scoped enumeration and UI
Automation capture again.

### Editor Root AutomationId

The root AutomationId is `Arma4WorkbenchApp.AudioEditorMainWindow`.

### Workbench Process

The UI Automation root and native HWND are constrained to the expected Workbench PID.

### Editor HWND

All document tabs share the Audio Editor root HWND. Reopening requires a new capture.

### Window Cardinality

One Audio Editor root hosts multiple documents in one Workbench process.

### Fresh-Open Title

The fresh top-level native window title is `AudioEditor`. The earlier
`Audio Editor` spelling was not reproduced and is not used for identity.

### Unbound Clean Title

Documents are named and bound when created.

### Unbound Dirty Title

The editor does not permit an unbound document.

### Bound Clean Title

Selecting a bound tab changes the title to `Audio Editor - $<AddonID>:<resource_path>` for `.acp`, `.sig`, or `.afm`.

### Bound Dirty Title

[LIVE] The selected dirty document uses `Audio Editor - $<AddonID>:<resource_path>*` for `.acp`, `.sig`, and `.afm`.

### Active-Document Title Behavior

Selecting a tab changes the window title to that document. Inactive documents remain available through UI Automation rather than the title.

### Module Presence

`GetModule(AudioEditor)` may be non-null from session restore and is not sufficient to prove a live window or document.

### Close Observation

Absence of the Audio Editor UI Automation root is the editor-close signal.

## Document Multiplicity

### Unbound Documents Allowed

No. All three document types are named and saved when created.

### Simultaneous Documents

[LIVE] The maximum observed count is two simultaneous document tabs in one
editor window. `.acp`, `.sig`, and `.afm` are all tabbed document types; two
is an observed count, not an asserted engine limit.

### Duplicate Names

Two resources with the same basename can coexist and have distinct UI Automation runtime IDs.

### Open Behavior

[LIVE] Opening distinct resources creates or selects tabs. Reopening an identical saved resource selects its existing runtime-ID tab and does not create another tab.

### Save Scope

The tab runtime ID distinguishes documents with the same display name.

### Close Scope

Module close affects the Audio Editor window; document-tab close has separate dirty prompting. Force kill affects all of Workbench.

## Tab Identity

### Retained UI Automation profile

[LIVE] Qualification opens two bound `.acp` resources named `Duplicate.acp`
from separate project-relative directories under one freshly captured Audio
Editor root. Each document target is the Workbench PID, the shared editor
HWND, the tab runtime ID, its observed label, the tab-bar AutomationId, and
whether the tab was selected at capture. The PID, HWND, and runtime ID are
session-scoped evidence only and must be recaptured for each operation.

| Relationship | AutomationId | Control type | Name | Patterns and state | Selector and action |
|---|---|---|---|---|---|
| Document selection container under the Audio Editor root | `Arma4WorkbenchApp.AudioEditorMainWindow.centralwidget.tabWidget.qt_tabwidget_tabbar` | `Tab` | Current document label | Selection pattern; exactly one tab is selected while documents are open | Resolve only below the captured editor HWND in the expected Workbench PID |
| Child document tab | Same as its selection container | `TabItem` | Filename with optional trailing dirty `*`; duplicate names are allowed | Selection-item pattern, runtime ID, and selected-at-capture state | Select by the captured runtime ID, then re-observe the selected tab and active title before acting |

The qualification opens `First/Duplicate.acp` and `Second/Duplicate.acp`,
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

`Arma4WorkbenchApp.AudioEditorMainWindow.centralwidget.tabWidget.qt_tabwidget_tabbar`.

### Tab Control Shape

UI Automation exposes document tabs with exactly one selected tab; other tabs are captured as inactive.

### Runtime Identity

The runtime ID survives selection, dirty-state changes, and Save. Save As opens the renamed audio document as a new tab with a different runtime ID.

### Bound Clean Label

Labels include the bound filename and one of `.acp`, `.sig`, or `.afm`.

### Bound Dirty Label

A bound dirty tab retains its project-relative path and has a trailing marker, for example `PrivateManualDirtyLabels/PrivateDirtyAudio.acp*`.

### Unbound Clean Label

No unbound document tab can exist.

### Unbound Dirty Label

No unbound document tab can exist.

### Inactive Dirty Visibility

An inactive dirty tab preserves its trailing marker, for example `PrivateAudioInactiveDirty/First.acp*` after selecting a second document tab.

### Active-Document Correlation

The selected tab and window title identify the same active document.

### Exact Targeting

Live duplicate-basename qualification saved each captured runtime ID without writing the other document.

### Modal Attribution

With two dirty `Duplicate.sig` tabs from different resources, the watcher attributed each close prompt by Workbench PID, owner HWND, and selected tab runtime ID, then dismissed both prompts. The prompt named only the shared filename.

# Modals

Modal capture records PID, owner HWND, modal HWND, AutomationId, text, controls,
source-document correlation, and the dismissal postcondition.

## Modal Trigger Inventory

Open, bound save, bound Save As composition, and clean close were qualified.
Dirty `.sig` and `.acp` close raise an attributed Save Changes modal. Choosing
`No` for the qualified `.acp` whole-editor close produces no follow-up modal,
closes the captured editor HWND, and preserves the source bytes. Save All,
quit, play, reload, external writes, and `.afm` remain incomplete.

| Operation | No document | Bound clean | Bound dirty | Unbound clean | Unbound dirty |
|---|---|---|---|---|---|
| Open editor | [LIVE] Modal-free; opens the editor root | Existing-root behavior is pending | Existing-root behavior is pending | Not applicable | Not applicable |
| Open existing | [LIVE] Modal-free | [LIVE] Additional clean resources open as document tabs | Opening while another tab is dirty is pending | Not applicable | Not applicable |
| Save | Not applicable | [LIVE] Modal-free active-document save | [LIVE] Modal-free through File > Save and File > Save All for `.acp`, `.sig`, and `.afm` | Not applicable | Not applicable |
| Save As | Not applicable | Deferred; host composition is qualified separately from native picker behavior | Deferred | Not applicable | Not applicable |
| Rebind | Not applicable; Audio uses document tabs | Not applicable | Not applicable | Not applicable | Not applicable |
| Close document | Not applicable | Clean tab-close behavior is pending | Dirty tab close exposes a document-naming save prompt for `.sig` and `.acp`; full per-type action outcomes remain pending | Not applicable | Not applicable |
| Close editor | [LIVE] Modal-free | [LIVE] Modal-free | [LIVE] One attributed `.acp` prompt; `No` closes without a follow-up and preserves the source. `.sig`, `.afm`, and multi-tab sequences remain pending | Not applicable | Not applicable |

## Save Modal

A dirty `.sig` or `.acp` tab opens a document-specific message box whose title
and semantic text are `Save changes to '<project_relative_path>'?`. The `.acp`
qualification retained the full path
`PrivateAudioCloseModal/DirtyClose.acp`; the prompt therefore carries enough
text to corroborate the selected captured tab rather than only its basename.

The modal root AutomationId is `Arma4WorkbenchApp.QMessageBox`; its text label
is `Arma4WorkbenchApp.QMessageBox.qt_msgbox_label`, and its button box is
`Arma4WorkbenchApp.QMessageBox.qt_msgbox_buttonbox`. `Yes`, `No`, and `Cancel`
share AutomationId
`Arma4WorkbenchApp.QMessageBox.qt_msgbox_buttonbox.QPushButton`, so their
names, control types, and runtime IDs must be retained together.

For the qualified `.acp` whole-editor close, Workbench PID, owner HWND, and
selected `PrivateAudioCloseModal/DirtyClose.acp*` tab runtime identity
attributed the modal. Choosing `No` produced no follow-up modal, closed the
captured Audio Editor HWND, and left the `.acp` bytes unchanged. The `.afm`,
Save, and Cancel outcomes remain pending.

## Save As Modal

For `.sig`, Save As opens `Create Signal` at `Arma4WorkbenchApp.FileDlg`; filename, OK, and Cancel use the shared child IDs and the default stem ends in `_Copy`. `.acp` and `.afm` shapes and cancel postconditions remain pending.

## External Modification / Reload Modal

No Audio Editor reload-dialog shape or safe resolution has been recorded.

## Destination Collision / Overwrite Modal

Collision behavior is not recorded for any Audio document type.

## Other Blocking Modals

No complete inventory of Audio project, signal, or final-mix validation dialogs exists.

# Core Actions

## Save for *bound* document

[LIVE] `AudioEditor.Save()` returned false and left a dirty selected document
dirty. `ExecuteAction` with `File`, `Save` saved the selected tab only, and
`File`, `Save All` saved every dirty tab. Each save changed only the document
file. The `Bus` toolbar button made an `.acp` and an `.afm` dirty, and `Value`
a `.sig`. `Edit`, `Create Group` with nothing selected returned true and
changed nothing.

[LIVE] A tab label is the project-relative path. `save-all` reads each dirty
tab's project and path from the selected title. It selects a dirty tab that
is not selected, and then the original tab again. The file must be a
registered resource in the selected project. After File > Save All it
verifies clean tabs and changed bytes for every planned document. A dirty
`.acp`, `.sig` and `.afm` saved in one run and kept the original selection.

[LIVE] `close` saved a dirty `.acp` and exited with code 0. `reload-scripts`
saved a dirty `.acp`, reloaded, and left the Audio Editor open with the same
clean tab.

## Save As for *bound* document

[LIVE] Saving the active document, copying its file, registering the copy and binding it opened the destination.

## Save As for *unbound* document

Not applicable because Audio documents cannot be unbound.

## Graceful Close

[LIVE] `close-editor audio` saved a dirty document, closed the editor and left the
other open editors as they were.

## Close and Discard Unsaved

Live-qualified for bound `.sig` and `.acp` tabs. The `.acp` qualification
retained its selected-tab runtime identity before dispatch, matched the owned
document-specific modal, invoked `No`, observed no follow-up modal, observed
the captured HWND close, and verified that the source bytes were unchanged.
The modal watch must begin before close dispatch because the modal blocks the
Workbench message loop. `.afm`, Save, Cancel, and multi-document whole-editor
close behavior remain pending. Process force kill remains only an emergency
fallback.
