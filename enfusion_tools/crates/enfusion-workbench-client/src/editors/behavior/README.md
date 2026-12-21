# Behavior Editor

AI behavior tree - `.bt`. Behavior Editor is a standalone multi-document
tabbed editor and permits unbound `*untitled` documents.

## Save workflow

Enumerate every document tab. Save each bound dirty tab by its captured runtime identity. Save each unbound dirty `*untitled` tab to a new project file through its Save As picker. Clean tabs require no action. If pre-filtering misses a document, correlate the resulting modal with the owner HWND and selected runtime identity; resolve a simple bound save or capture and cancel Save As.

# Window and Tab Behavior

The editor HWND and captured tab runtime ID form the document-target boundary.

## Window Identity

### Retained UI Automation profile

[LIVE] The Behavior Editor root is discoverable by expected Workbench PID and
exact AutomationId. Closing a clean editor removed that window without a modal.

| Relationship | AutomationId | Control type | Name | Patterns and state | Selector and action |
|---|---|---|---|---|---|
| Top-level editor root shared by all Behavior document tabs and prospective owner of editor modals | `Arma4WorkbenchApp.BehaviorEditorMain` | `Window` | `Behavior Editor - DuctFixtureAssets` in the clean fixture context; otherwise the active-document title patterns below | Enabled in the modal-free capture; selection is not applicable; exposes the `Raise` secondary action | Enumerate top-level HWNDs owned by the expected Workbench PID, require this AutomationId, read `Name` as project/active-document state, and use `Raise` only when foreground activation is required |

The HWND is shared by all tabs and is valid only while the root remains open.
Closing removes the root, and reopening requires PID-scoped enumeration and UI
Automation capture again.

### Editor Root AutomationId

`Arma4WorkbenchApp.BehaviorEditorMain` identifies the editor root.

### Workbench Process

The root and native HWND are captured only from the expected Workbench PID.

### Editor HWND

All Behavior tabs share one editor HWND, which must be recaptured after reopen.

### Window Cardinality

One Behavior Editor root hosts multiple document tabs.

### Fresh-Open Title

The blank editor uses `Behavior Editor - <project_context>`.

### Unbound Clean Title

A live `File > New` probe produced `*untitled` immediately. Behavior Editor therefore has no separately observable pristine unbound-document title; the window remains at the project-context title and the tab carries the document state.

### Unbound Dirty Title

The window remains `Behavior Editor - <project_context>` while the selected tab is `*untitled`; unbound identity and dirtiness live on the tab.

### Bound Clean Title

Selecting a saved tab uses `Behavior Editor - <project_context> - <resource_path>.bt`.

[LIVE] The resource path was `<project>/<project-relative path>`. The
project context named the helper add-on, not the document's project.

### Bound Dirty Title

[LIVE] The dirty marker remains on the tab; the bound top-level title stays `Behavior Editor - <project_context> - <resource_path>.bt` without `*`.

### Active-Document Title Behavior

Selecting a bound tab changes the title to its resource; selecting `*untitled` returns the title to project context.

### Module Presence

Module presence may be restored or latched and is not the open-window or document identity.

### Close Observation

Absence of the `Arma4WorkbenchApp.BehaviorEditorMain` root is the editor-close signal.

## Document Multiplicity

### Unbound Documents Allowed

Yes. File/New creates an unbound `*untitled` tab, and multiple document tabs are supported.

### Simultaneous Documents

[LIVE] The maximum observed count is two simultaneous behavior-tree tabs in
one window, including two distinct `*untitled` tabs. Two is an observed count,
not an asserted engine limit.

### Duplicate Names

Two bound resources with the same basename coexist with distinct UI Automation runtime IDs. Visible names are not unique identities.

### Open Behavior

[LIVE] Distinct resources open as tabs. Reopening an identical resource selects its existing tab with the same runtime identity. Two `New` actions create simultaneous `*untitled` tabs with distinct runtime identities.

### Save Scope

Save affects the selected tab. Its runtime ID distinguishes trees with the same display name.

### Close Scope

Tab close can prompt independently. Module close targets the editor window; emergency force kill terminates Workbench.

## Tab Identity

### Retained UI Automation profile

[LIVE] Qualification opens two bound `.bt` resources named `Duplicate.bt`
from separate project-relative directories under one freshly captured Behavior
Editor root. Each document target is the Workbench PID, the shared editor
HWND, the tab runtime ID, its observed label, the tab-bar AutomationId, and
whether the tab was selected at capture. The PID, HWND, and runtime ID are
session-scoped evidence only and must be recaptured for each operation.

| Relationship | AutomationId | Control type | Name | Patterns and state | Selector and action |
|---|---|---|---|---|---|
| Document selection container under the Behavior Editor root | `Arma4WorkbenchApp.BehaviorEditorMain.centralwidget.m_BehaviorEditorTabsWidget.qt_tabwidget_tabbar` | `Tab` | Current document label | Selection pattern; exactly one tab is selected while documents are open | Resolve only below the captured editor HWND in the expected Workbench PID |
| Child document tab | Same as its selection container | `TabItem` | Filename with optional leading dirty `*`; duplicate names and `*untitled` documents are allowed | Selection-item pattern, runtime ID, and selected-at-capture state | Select by the captured runtime ID, then re-observe the selected tab and active title before acting |

The qualification opens `First/Duplicate.bt` and `Second/Duplicate.bt`,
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

The document tab bar is `Arma4WorkbenchApp.BehaviorEditorMain.centralwidget.m_BehaviorEditorTabsWidget.qt_tabwidget_tabbar`.

### Tab Control Shape

UI Automation exposes one selected document tab and zero or more inactive tabs.

### Runtime Identity

The runtime ID survives selection, dirty-state changes, and Save. Save As opens the renamed behavior tree as a new tab with a different runtime ID, but its copy phase can raise Reload; it is unsafe for unattended use.

### Bound Clean Label

A clean bound tab exposes its `.bt` filename.

### Bound Dirty Label

A bound dirty tab has a leading marker, for example `*PrivateDirtyBehavior.bt`.

### Unbound Clean Label

`New` creates `*untitled` immediately, so no clean unbound label exists.

### Unbound Dirty Label

A new unsaved tree is labeled `*untitled`.

### Inactive Dirty Visibility

An inactive dirty unbound tab preserves its leading marker: `*untitled` remains marked after selecting a second `New` tab.

### Active-Document Correlation

The selected tab determines the resource suffix on the Behavior window title.

### Exact Targeting

Live duplicate-basename tests selected and saved each runtime ID independently.

### Modal Attribution

With two dirty `Duplicate.bt` tabs from different resources, the watcher attributed each close prompt by Workbench PID, owner HWND, and selected tab runtime ID, then dismissed both prompts. The prompt itself omitted the document name.

# Modals

Modal capture records the Workbench PID, owner HWND, modal HWND, AutomationId,
controls, selected tab identity, action outcome, and dismissal postcondition.

## Modal Trigger Inventory

Open, bound save, host-composed bound Save As, and clean close are qualified.
A whole-editor close with one bound dirty tab opens one attributed Save Changes
modal and blocks the close until it is resolved. Choosing `No` closes the
captured editor HWND, produces no follow-up modal, and preserves the on-disk
resource bytes. Unbound save opens Save As, and external writes can open
Reload. Save All, quit, play, and the remaining state combinations are
incomplete.

| Operation | No document | Bound clean | Bound dirty | Unbound clean | Unbound dirty |
|---|---|---|---|---|---|
| Open editor | [LIVE] Modal-free; opens the editor root | Existing-root behavior is pending | Existing-root behavior is pending | Not applicable | Existing-root behavior is pending |
| Open existing | [LIVE] Modal-free | [LIVE] Additional clean resources open as tabs | Opening while another tab is dirty is pending | Not applicable | Opening while `*untitled` is dirty is pending |
| Save | Not applicable | [LIVE] Modal-free active-tab save | [LIVE] Modal-free through File > Save | Not applicable | [LIVE] Opens Save As, which `save-all` completes |
| Save As | Not applicable | Deferred | Deferred | Not applicable | Deferred; capture-and-cancel is tracked by Save As Modal |
| Rebind | Not applicable; Behavior uses document tabs | Not applicable | Not applicable | Not applicable | Not applicable |
| Close document | Not applicable | Clean tab-close behavior is pending | [LIVE] One `Close file` prompt for the selected tab; `No` discards it | Not applicable | [LIVE] One `Close file` prompt for `*untitled`; `No` discards it |
| Close editor | [LIVE] Modal-free | [LIVE] Modal-free | [LIVE] One bound-dirty tab produces one attributed `Close file`; `No` closes without a follow-up and preserves the source. Multi-dirty ordering remains pending | Not applicable | Unbound-only and mixed whole-editor sequences are pending |
| External write | Not applicable | [LIVE] Can open `Reload`; safe action policy remains pending | [LIVE] Can open `Reload`; safe action policy remains pending | Not applicable | Not applicable |

## Save Modal

Dirty tab close and a whole-editor close with one bound dirty tab open `Close
file` with `Do you want to save file changes?` and `Yes`, `No`, `Cancel`. The
modal root AutomationId is `Arma4WorkbenchApp.QMessageBox`; its text label is
`Arma4WorkbenchApp.QMessageBox.qt_msgbox_label`, and its button box is
`Arma4WorkbenchApp.QMessageBox.qt_msgbox_buttonbox`.

`Yes`, `No`, and `Cancel` share AutomationId
`Arma4WorkbenchApp.QMessageBox.qt_msgbox_buttonbox.QPushButton`. Their names,
control types, and runtime IDs must be retained together because AutomationId
alone does not distinguish the action. The prompt does not name the tree.

For the qualified whole-editor close, the modal was attributed by Workbench
PID, owner editor HWND, and the selected captured `*DirtyClose.bt` tab runtime
identity. Choosing `No` produced no follow-up modal, closed the captured
editor HWND, and left the staged `.bt` bytes unchanged. Save and Cancel
outcomes remain pending.

## Save As Modal

Saving `*untitled` opens `Save behavior tree file as` at `Arma4WorkbenchApp.FileDlg`; shared filename, OK, and Cancel IDs apply and `.bt` is fixed.

[LIVE] `ExecuteAction` with `File`, `Save` on a selected `*untitled` tree
opened the picker, owned by the Behavior Editor window. NET API calls did not
answer while it was open. The call answered once the picker closed, with a
true native return after a save and after Cancel, and NET API answered again.
OK stayed disabled until a project row was selected in the resource tree.

## External Modification / Reload Modal

A live external write opened `Reload`, named the `.bt` resource, warned that local changes would be lost, and exposed `Yes`, `Yes to All`, `No`, and `No to All`. Control identities and safe policy for clean versus dirty tabs remain pending.

## Destination Collision / Overwrite Modal

Behavior Save As collision behavior is not recorded.

## Other Blocking Modals

No complete inventory of behavior validation or registration dialogs exists.

# Core Actions

## Open New Document

[LIVE] File > New opens a dirty `*untitled` tab.

## Save for *bound* document

[LIVE] `BehaviorEditor.Save()` returned false and left a dirty selected tree
dirty. `ExecuteAction` with `File`, `Save` saved the selected tree and changed
only its `.bt`. The File menu has no Save All. The `Sequence` toolbar button
made a tree dirty. `Edit`, `Group` opened a `Create Group` input dialog that
blocked NET API replies.

[LIVE] `save-all` reads each dirty tab's project and path from the selected
title. The file must be a registered resource in the selected project. It
then selects and saves each dirty tree in turn, the originally selected tab
last, and verifies clean tabs and changed bytes. Two dirty trees saved in one
run and kept the original selection. A dirty tree behind a clean selected one
saved, and the clean tab stayed selected. Two trees that share a file name in
different folders were each saved to their own file, one at a time and
together.

[LIVE] `reload-scripts` saved a dirty tree, reloaded, and left the Behavior
Editor open with the same clean tab.

## Save As for *bound* document

Copying a saved tree, registering it and opening the copy can raise Reload on the destination.

## Save As for *unbound* document

The Workbench API has no path-taking Save As route for the existing in-memory
tree, so the save goes through the picker.

[LIVE] `save-all` saves each `*untitled` tree to
`UnsavedTree_<unix seconds>.bt` in the project root. It selects the tab,
dispatches File > Save, selects the project's row in the picker, enters the
file name and accepts. It then verifies that a tab shows the file with no
dirty marker and that the file is a registered resource of the selected
project. Workbench wrote the `.bt` and a `.bt.meta` with
`BehaviorTreeResourceClass`.

[LIVE] A new tree has a `BehaviorTree` whose `Name` is its filename,
including `.bt`. Its only node is `RootNode Root`, named `Root` at
`EditorPos -48 -48`.

[LIVE] One untitled tree saved, and so did a named dirty tree with two
untitled trees in one run. `reload-scripts`, `close-editor behavior` and
`close` each saved an untitled tree first.

[LIVE] After the save the selected tab showed the new file and the window
title kept its untitled form. A script reload then changed the title to the
file's path. The tab list starts with the selected tab, so the client
compares the tabs without their order and does not compare the title.

[UNVERIFIED] A picker that cannot be pointed at the file is cancelled, which
leaves the tree untitled.

## Graceful Close

[LIVE] `close-editor behavior` saved a dirty tree, closed the editor and left the
other open editors as they were.

## Close and Discard Unsaved

Native File → New produced the unbound dirty `*untitled` tab. The probe
captured its runtime identity, invoked `No` on the attributed close
modal, and closed the captured Behavior Editor HWND.

A separate bound-dirty qualification retained the selected
`*DirtyClose.bt` runtime identity before dispatch, matched the owned `Close
file` modal, invoked `No`, observed no follow-up modal, observed the captured
HWND close, and verified that the source bytes were unchanged. The modal
watch must begin before close dispatch because the modal blocks the Workbench
message loop. Save, Cancel, and multi-document whole-editor close behavior
remain pending. Force kill is process-wide only.
