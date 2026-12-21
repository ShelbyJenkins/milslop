# Script Editor

Enforce Script source - `.c`. Script Editor is a standalone multi-document
tabbed editor; scripts are always created with a path.

## Save workflow

Enumerate all `.c` document tabs. Save every bound dirty tab by its captured runtime identity; Script Editor cannot contain an unbound document. Clean tabs require no action. If an unexpected close prompt appears, attribute it to the owner HWND and selected captured tab before choosing save, discard, or cancel.

# Window and Tab Behavior

The editor HWND and captured tab runtime ID form the document-target boundary.

## Window Identity

### Retained UI Automation profile

[LIVE] The Script Editor root is discoverable by expected Workbench PID and
exact AutomationId. Closing a clean editor removed that window without a modal.

| Relationship | AutomationId | Control type | Name | Patterns and state | Selector and action |
|---|---|---|---|---|---|
| Top-level editor root shared by all script tabs and prospective owner of editor modals | `Arma4WorkbenchApp.ScriptEditorMain` | `Window` | `Script Editor - Debugging: ArmaReforgerWorkbenchSteamDiag.exe on port: 1000 - Configuration: WORKBENCH` in the qualified configuration | Enabled in the modal-free capture; selection is not applicable; exposes the `Raise` secondary action | Enumerate top-level HWNDs owned by the expected Workbench PID, require this AutomationId, treat `Name` as debugger context rather than document identity, and use `Raise` only when foreground activation is required |

The HWND is shared by all tabs and is valid only while the root remains open.
Closing removes the root, and reopening requires PID-scoped enumeration and UI
Automation capture again.

### Editor Root AutomationId

The root AutomationId is `Arma4WorkbenchApp.ScriptEditorMain`.

### Workbench Process

The root and native HWND are constrained to the expected Workbench PID.

### Editor HWND

All script tabs share one editor HWND, which must be recaptured after reopen.

### Window Cardinality

One Script Editor root hosts multiple document tabs.

### Fresh-Open Title

The title is `Script Editor - Debugging: ArmaReforgerWorkbenchSteamDiag.exe on port: 1000 - Configuration: WORKBENCH` in the qualified configuration.

### Unbound Clean Title

Script documents are created path-first and cannot be unbound.

### Unbound Dirty Title

Script Editor has no unbound script state.

### Bound Clean Title

The top-level debugger title does not change when a `.c` tab is selected.

### Bound Dirty Title

The top-level debugger title remains unchanged; dirty state appears only on the tab label.

[LIVE] With a dirty selected tab the window title also ended in `*`, and
File > Save All removed it.

### Active-Document Title Behavior

Changing tabs does not change the top-level title. Active identity comes from the selected tab and `GetCurrentFile`.

### Module Presence

Script state does not rely on a latched module-presence query; the UI Automation root is the open-surface proof.

### Close Observation

Absence of the `Arma4WorkbenchApp.ScriptEditorMain` root is the close signal.

## Document Multiplicity

### Unbound Documents Allowed

No. New scripts are created path-first by the Workbench Resource Browser.

### Simultaneous Documents

[LIVE] The maximum observed count is two simultaneous `.c` tabs in one Script
Editor window. Two is an observed count, not an asserted engine limit.

### Duplicate Names

Different resources with the same basename coexist with distinct UI Automation runtime IDs.

### Open Behavior

[LIVE] Distinct resources open as tabs. Reopening an identical saved script selects its existing runtime-ID tab and does not create another tab.

### Save Scope

Saving the active file targets the selected tab.

### Close Scope

Tab close can prompt independently. Module close targets Script Editor; force kill terminates Workbench.

## Tab Identity

### Retained UI Automation profile

[LIVE] Two bound scripts with the same visible label were opened
in one Script Editor, independently dirtied, closed through two consecutive
document-scoped prompts, and one was reopened. The complete retained target
shape is the Workbench PID, owner editor HWND, tab runtime ID, observed label,
selection-container AutomationId, and selected-at-capture flag.

| Relationship | AutomationId | Control type | Name | Patterns and state | Selector and action |
|---|---|---|---|---|---|
| Document selection container under the Script Editor root | `Arma4WorkbenchApp.ScriptEditorMain.centralwidget.splitter.codeTab.qt_tabwidget_tabbar` | `Tab` | Selected tab label, such as `Duplicate.c` or `Duplicate.c*` | Selection pattern; exactly one document tab is selected while documents are open | Resolve only beneath the captured owner HWND in the expected Workbench PID |
| Child document tab | Same as its selection container | `TabItem` | Basename with an optional trailing dirty `*`; duplicate names are allowed | Selection-item pattern, runtime ID, and selected state | Select by the captured runtime ID, then re-observe the selected tab and current script before acting |

HWND and runtime-ID values are per-session evidence only. Each target must be
freshly captured for the current Workbench PID and open owner HWND; two equal
`Duplicate.c` labels are distinguished by their different captured runtime
identities and selected-at-capture state.

Selection, dirtying, and Save preserve a live target. Save As opens the new
identity in another tab. Closing a sibling can transiently invalidate the
sole remaining tab's runtime ID while a close prompt owns focus. After both
tabs were discarded, reopening the first script reused its original runtime
ID and owner HWND; that reuse is not identity survival, so a closed target is
always invalid and must be recaptured after reopen.

### Tab Bar AutomationId

`Arma4WorkbenchApp.ScriptEditorMain.centralwidget.splitter.codeTab.qt_tabwidget_tabbar`.

### Tab Control Shape

UI Automation exposes exactly one selected document tab and zero or more inactive tabs.

### Runtime Identity

The runtime ID survives selection, dirty-state changes, and Save. Save As
opens the renamed script as a new tab with a different runtime ID. A sibling
close can transiently rebuild the Qt tab bar and make the remaining captured
runtime ID unobservable while the prompt is open. Closing invalidates the
target even when a later reopen reuses the same numeric runtime ID.

### Bound Clean Label

A clean tab label contains the `.c` filename.

### Bound Dirty Label

A dirty tab uses a trailing `*`, for example `ScriptSaveProbe.c*`.

### Unbound Clean Label

No unbound script tab can exist.

### Unbound Dirty Label

No unbound script tab can exist.

### Inactive Dirty Visibility

An inactive dirty tab preserves its trailing marker: `First.c*` remains marked after selecting a second script tab.

### Active-Document Correlation

The selected tab basename must match `EWC_ScriptEditor` `getCurrentFile`; a mismatch is an error.

### Exact Targeting

Live duplicate-basename qualification saved each captured runtime identity independently.

### Modal Attribution

[LIVE] Two dirty `Duplicate.c` tabs from different resources were
closed in sequence. Each document close produced an owned `Close file` root
with AutomationId `Arma4WorkbenchApp.QMessageBox`, semantic text `Do you want
to save file changes?`, and `Yes`, `No`, and `Cancel` controls. The prompt
omits the script name.

The first prompt was attributed by Workbench PID, owner HWND, and the selected
captured tab runtime ID. After `No` dismissed it, Qt transiently invalidated
the sole remaining tab's old runtime ID. The second prompt was therefore
attributed only by the narrow follow-up rule: the same verified owner HWND and
exactly one not-yet-consumed captured document. `No` dismissed both prompts,
both tabs closed, and reopening succeeded. Elimination is not allowed while
two candidate documents remain.

# Modals

Modal capture records PID, owner HWND, modal HWND, AutomationId, controls,
selected tab identity, action outcome, and dismissal postcondition.

## Modal Trigger Inventory

Open, existing-file open, bound save, host-composed bound Save As, and clean
close are qualified. A bound-dirty whole-editor close produces one Save
Changes modal and blocks the close until it is resolved; `No` closes the
captured editor HWND without a follow-up. Dirty document-tab close has a
separate `Close file` title variant. Save All, quit, play, reload, and
external writes remain incomplete.

| Operation | No document | Bound clean | Bound dirty | Unbound clean | Unbound dirty |
|---|---|---|---|---|---|
| Open editor | [LIVE] Modal-free; opens the debugger/editor root | Existing-root behavior is pending | Existing-root behavior is pending | Not applicable | Not applicable |
| Open existing | [LIVE] Modal-free | [LIVE] Additional clean scripts open as tabs | Opening while another tab is dirty is pending | Not applicable | Not applicable |
| Save | Not applicable | [LIVE] Modal-free active-document save | [LIVE] Modal-free through File > Save All | Not applicable | Not applicable |
| Save As | Not applicable | Deferred; host composition is separate from UI dialog qualification | Deferred | Not applicable | Not applicable |
| Rebind | Not applicable; Script Editor uses tabs | Not applicable | Not applicable | Not applicable | Not applicable |
| Close document | Not applicable | Clean tab-close behavior is pending | [LIVE] One `Close file` prompt for the selected dirty tab; action outcomes beyond discard remain pending | Not applicable | Not applicable |
| Close editor | [LIVE] Modal-free | [LIVE] Modal-free | [LIVE] One bound-dirty tab produces an attributed save prompt; `No` closes without a follow-up. Script Debugger disconnect can precede the save sequence and remains pending | Not applicable | Not applicable |

## Save Modal

Dirty document-tab close opens `Close file` with `Do you want to save file
changes?` and `Yes`, `No`, `Cancel`. A bound-dirty whole-editor close produced
`Script editor - closing` with `Do you want to save changes?`; it was owned by
the captured editor HWND and used root AutomationId
`Arma4WorkbenchApp.QMessageBox`. Its text label has AutomationId
`Arma4WorkbenchApp.QMessageBox.qt_msgbox_label`, and its button box has
AutomationId `Arma4WorkbenchApp.QMessageBox.qt_msgbox_buttonbox`.

`Yes`, `No`, and `Cancel` are buttons with the shared AutomationId
`Arma4WorkbenchApp.QMessageBox.qt_msgbox_buttonbox.QPushButton`. Their names,
control type, and captured runtime IDs must therefore be retained together;
the AutomationId alone cannot target the intended action. The selected
captured `DTF_Types.c*` tab runtime identity, Workbench PID, and owner HWND
attributed the whole-editor-close prompt. `No` dismissed the modal, produced
no follow-up modal, and closed that editor HWND. The prompt itself does not
name the script. `No` also discarded two duplicate-name dirty tabs in sequence
for document-tab close. Save, Cancel, and complete multi-prompt profiles
remain pending.

## Save As Modal

Script Editor exposes `Save All` but no Save As, New, or Open command. Existing unbound tabs cannot occur, so there is no Script Editor Save As modal.

## External Modification / Reload Modal

No file-modification reload-dialog shape or safe action outcome is recorded. Script runtime reload is a separate operation and does not answer this modal requirement.

## Destination Collision / Overwrite Modal

The bound Save As composition copies a `.c` file, but existing-destination behavior has not been qualified as a modal or rejection path.

## Other Blocking Modals

Resource Browser `Create > Script` opens a custom `Choose Name` dialog. Its
complete identity, collision behavior, and safe cancellation are not
qualified. A whole-module Script close also exposed a separate blocking
message with semantic text `Script Debugger` and `Game disconnected.` before
the document save prompts. Its root/control profile and safe resolution are
still unqualified.

# Core Actions

## Save for *bound* document

[LIVE] `ScriptEditor.Save()` and `ExecuteAction` with `File`, `Save` returned
false and left a dirty selected tab dirty. `ExecuteAction` with `File`,
`Save All` returned true, wrote every dirty script and cleared the tab and
title markers.

[LIVE] `save-all` reads each dirty tab's project-relative path from
`getCurrentFile`. It selects a dirty tab that is not selected, and then the
original tab again. Each file must be inside the selected project. After
File > Save All it verifies clean tabs and changed bytes for every planned
script. Two dirty tabs saved in one run and kept the original selection. Two
scripts that share a file name in different folders were each saved to their
own file, one at a time and together. A read-only script was refused before
dispatch and stayed dirty.

[LIVE] `close` saved a dirty script and exited with code 0 while the Script
Editor was open. `reload-scripts` saved a dirty script, reloaded, and left
the Script Editor open with the same clean tab. A clean tab does not name its
file, so only the scripts saved by the command are rechecked afterward.

## Save As for *bound* document

[LIVE] A probe saved the script, copied the `.c` and opened the copy.

## Save As for *unbound* document

Not applicable because Script Editor cannot contain an unbound script.

## Graceful Close

[LIVE] `close-editor script` saved a dirty script, closed the editor and left the
other open editors as they were.

## Close and Discard Unsaved

An isolated bound script was made dirty with a disposable editor-local newline.
The probe retained the selected-tab runtime identity, then matched
the owner-correlated `Script editor - closing` prompt with `Do you want to
save changes?`, invoked `No`, observed no follow-up modal, and observed the
captured HWND close. The pre-close watch must begin before the close dispatch,
because the modal blocks the Workbench message loop. The duplicate-label
document-tab case is recorded under Modal Attribution; complete multi-document
whole-editor close behavior remains pending. Workbench process termination is
only an emergency fallback.
