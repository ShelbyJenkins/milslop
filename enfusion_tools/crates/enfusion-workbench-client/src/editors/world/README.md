# World Editor

World Editor holds one `.ent` document. Its layer files may be siblings or live in a nested `<stem>_Layers/` directory. The editor also permits an unbound empty world.

## Save workflow

An ordinary close saves pending edits before closing. For a dirty bound world,
the CLI reads the files to write and remove from the editor's closing prompt,
checks write and removal access for them, and verifies after saving that
exactly those files were written or removed. A dirty unbound world saves to
a new file in the project root through its Save As picker.

# Window and Tab Behavior

The editor HWND is the document-target boundary because this editor has no document tabs.

## Window Identity

### Retained UI Automation profile

[LIVE] The World Editor root is discoverable by expected Workbench PID and
exact AutomationId. Closing a clean editor removed that window without a modal.

| Relationship | AutomationId | Control type | Name | Patterns and state | Selector and action |
|---|---|---|---|---|---|
| Top-level single-world editor root and prospective owner of editor modals | `Arma4WorkbenchApp.worldEditorMain` | `Window` | `World Editor - Unnamed empty world` for the pristine unbound world; otherwise the world title patterns below | Enabled in the modal-free capture; selection is not applicable; exposes the `Raise` secondary action | Enumerate top-level HWNDs owned by the expected Workbench PID, require this AutomationId, read `Name` as world state, and use `Raise` only when foreground activation is required |

The HWND is valid only while that root remains open. Closing removes the root,
and reopening requires PID-scoped enumeration and UI Automation capture again.

### Editor Root AutomationId

The root AutomationId is `Arma4WorkbenchApp.worldEditorMain`.

### Workbench Process

The root and native HWND are constrained to the expected Workbench PID.

### Editor HWND

The one world is targeted by the World Editor HWND, which must be recaptured after reopen.

### Window Cardinality

One World Editor window and one active world are supported per Workbench process.

### Fresh-Open Title

The fresh title is `World Editor - Unnamed empty world`.

### Unbound Clean Title

A pristine unbound world uses `World Editor - Unnamed empty world`.

### Unbound Dirty Title

[LIVE] A dirty unbound world uses `World Editor - Unnamed empty world*`.

### Bound Clean Title

A bound root is named `World Editor - <resource>`; script binding reports the authoritative resource path.

### Bound Dirty Title

[LIVE] A dirty bound world adds a trailing `*`; the observed fixture title
was `World Editor - DuctFixtureAssets/Worlds/DTF_SaveTarget.ent*`.

### Active-Document Title Behavior

There is one world and no inactive document. The title describes the current root.

### Module Presence

The binding handler reports editor presence, API availability, world presence, resource path, and prefab-edit mode. A module handle alone is not document proof.

### Close Observation

Absence of the `Arma4WorkbenchApp.worldEditorMain` root is the editor-close signal.

## Document Multiplicity

### Unbound Documents Allowed

Yes. Opening the editor creates one `Unnamed empty world`.

### Simultaneous Documents

One replaceable world is open at a time, without tabs.

### Duplicate Names

Only one world can be active.

### Open Behavior

[LIVE] Opening a distinct resource replaces the one active root. Reopening an identical clean resource retains that same root; replacing a dirty document remains guarded by its save-changes modal.

### Save Scope

Save affects the active world bundle, including its layer sidecars.

### Close Scope

Module close targets World Editor; process exit and force kill affect every Workbench surface.

## Tab Identity

The World Editor has one document window. Capture its HWND in the selected
Workbench process and read the title to identify the document.

# Modals

Modal capture records PID, owner HWND, modal HWND, AutomationId, text, controls,
source correlation, action outcome, and dismissal postcondition.

## Modal Trigger Inventory

Open, bound save, host-composed Save As, and clean close are qualified. Dirty close opens the World-specific save-set dialog. Save All, quit, reload, and external writes remain incomplete.

[LIVE] `SwitchToGameMode` started Play with no prompt and no save while the
bound world was dirty, alone and beside a dirty unbound Particle effect. Both
stayed dirty through Play and after `SwitchToEditMode`, and no project file
changed. Each switch takes effect after the handler replies. Full-screen
Play adds a top-level `World Editor - Playing in Fullscreen` window
(`Arma4WorkbenchApp.QMainWindow`), which closes on return to edit mode.

[LIVE] `play` saved a dirty bound world and a dirty unbound Particle effect,
then started Play in that world. During Play, `play`, `save-all` and
`reload-scripts` refused and Play continued. `stop-play` returned to edit
mode with the same clean editors and unchanged files.

| Operation | No editor | Bound clean | Bound dirty | Unbound clean | Unbound dirty |
|---|---|---|---|---|---|
| Open editor | [LIVE] Modal-free; creates the pristine unnamed world | Existing-root behavior is pending | Existing-root behavior is pending | Existing-root behavior is pending | Existing-root behavior is pending |
| Open existing | [LIVE] Modal-free initial open | Clean replacement behavior is pending | Dirty replacement behavior is pending | Pristine replacement behavior is pending | Dirty replacement behavior is pending |
| Save | Not applicable | [LIVE] Modal-free bound save | [LIVE] Guarded save verifies expected writes and removals | Save is not required | [LIVE] File > Save World opens Save As, which `save-all` completes |
| Save As | Not applicable | Deferred; host composition is separate from picker qualification | Deferred | Not required by the workflow | Deferred; the current unbound container route is not qualified |
| Rebind | Not applicable | Clean rebind is pending | Dirty rebind and save-set behavior are pending | Pristine bind behavior is pending | Dirty bind behavior is pending |
| Close document | Same as close editor | Same as close editor | Same as close editor | Same as close editor | Same as close editor |
| Close editor | Not applicable | [LIVE] Modal-free | [LIVE] CLI saves and verifies the bundle before closing the editor | [LIVE] Modal-free | [LIVE] One attributed Yes/No/Cancel box titled `World editor - closing` |
| Enter play mode | [LIVE] `play` refuses; Play needs a bound world | [LIVE] Modal-free | [LIVE] Modal-free. Native Play does not save, so `play` saves first | [LIVE] `play` refuses; Play needs a bound world | [LIVE] `play` saves the world to a new file, then plays it |
| External write | Not applicable | Pending for both `.ent` and `.layer` | Pending for both `.ent` and `.layer` | Not applicable | Not applicable |

## Save Modal

[LIVE] Native dirty close opens `World editor - closing` with resource rows,
`All`, `None`, `Settings`, `Yes`, `No`, and `Cancel`. The save question
is the group's semantic name. The dialog listed an edited layer and omitted
untouched layers. It omitted the containing folder from a deleted layer's
path. The live layer inventory distinguished it from a same-basename file in
another folder. Cancel preserved the dirty editor and every file.

[LIVE] `save-all` cancelled a save-set dialog that another caller's native
close had left open, before its first NET API call, and then saved the World
in the same window.

[LIVE] Each row of the resource tree is three `TreeItem` cells: a checkbox
cell, a name and a `$project:path`. The first row is the world. A layer to
write shows its file path, in the nested and in the sibling layer layout. A
layer to delete shows ` (deleted)` after its name and a path without its
folder. A layer folder shows a path with no file extension. The count label
counts every row.

| Relationship | AutomationId | Control type | Name or text | State and pattern | Selector and action |
|---|---|---|---|---|---|
| Owned dirty-close modal root | `Arma4WorkbenchApp.SaveChangesDialog` | `Window` | `World editor - closing` | Modal to the captured World Editor HWND and blocks the close dispatch until resolved | Capture the visible-window baseline before close, then accept one new modal owned by the captured World Editor HWND in the expected Workbench PID and require the complete profile below |
| Save action beneath the modal root | `Arma4WorkbenchApp.SaveChangesDialog.buttonYes` | `Button` | `Yes` | Present for the selected resource set; outcome remains pending | Match the unique AutomationId, control type, and exact name together |
| Qualified discard action beneath the modal root | `Arma4WorkbenchApp.SaveChangesDialog.buttonNo` | `Button` | `No` | Enabled in the qualified bound-dirty flow | Invoke only after the owner and file-tree correlation succeeds; require the modal and captured editor HWND to disappear, no follow-up modal, and the full source bundle to remain unchanged |
| Cancel action beneath the modal root | `Arma4WorkbenchApp.SaveChangesDialog.buttonCancel` | `Button` | `Cancel` | Invoking it dismisses the dialog and keeps the dirty editor and its files | Match the unique AutomationId, control type, and exact name together |
| Save-question and resource-selection group | `Arma4WorkbenchApp.SaveChangesDialog.messageGroupBox` | `Group` | `Do you want to save changes?` | Contains the resource tree, selection actions, and count label | Require this exact relationship and semantic name; no separate text control carries the question |
| Resource tree beneath the message group | `Arma4WorkbenchApp.SaveChangesDialog.messageGroupBox.fileTree` | `Tree` | Empty | Contains the dirty world and layer hierarchy | Resolve beneath the message group and retain all descendant resource rows before choosing an action |
| Resource rows beneath the resource tree | `Arma4WorkbenchApp.SaveChangesDialog.messageGroupBox.fileTree` | `TreeItem` | World stem, bound `.ent` resource path, layer name, and bound `.layer` resource path; structural rows may be unnamed | A one-layer world exposes both the `.ent` and layer resources | Require the previously observed bound world path and every expected layer path. Treat a missing, additional, or differently named resource as an unknown modal shape |
| Select-all action beneath the message group | `Arma4WorkbenchApp.SaveChangesDialog.messageGroupBox.buttonSelectAll` | `Button` | `All` | Present; save-selection outcome remains pending | Retain for later save qualification; it is not needed for discard |
| Select-none action beneath the message group | `Arma4WorkbenchApp.SaveChangesDialog.messageGroupBox.buttonSelectNone` | `Button` | `None` | Present; save-selection outcome remains pending | Retain for later save qualification; it is not needed for discard |
| Selection-settings action beneath the message group | `Arma4WorkbenchApp.SaveChangesDialog.messageGroupBox.buttonSettings` | `Button` | `Settings` | Present; outcome remains pending | Retain as an editor-specific blocking branch and do not invoke during discard |
| Selection summary beneath the message group | `Arma4WorkbenchApp.SaveChangesDialog.messageGroupBox.selectionLabel` | `Text` | `<selected> file(s) selected, <total> file(s) total` | Read-only dynamic summary; the qualified one-layer bundle reported both resources selected | Parse only after the tree-resource correlation succeeds; selection semantics remain pending |

## Save As Modal

[LIVE] `Save World As` opens `Save world as` at `Arma4WorkbenchApp.FileDlg`
with a fixed `.ent` suffix. After a failed layer write, selecting the loaded
add-on root and entering a fresh basename saved a registered world copy
with the authored layer. Workbench rebound the same window to the copy.
The original bundle kept the exact bytes observed after the failed save.

[LIVE] File > Save World on a dirty unbound world opens the same picker,
owned by the World Editor window. This picker has no filter box.

[LIVE] With the selected project row, a project-relative filename can name
an existing subfolder. Entering a missing folder made Workbench create the
folder and show a clean title for the destination, but it wrote no `.ent`.
`world-save-as` checks the folder before opening the picker.

## External Modification / Reload Modal

No complete reload-dialog shape or safe policy for `.ent` and `.layer` changes is recorded.

## Destination Collision / Overwrite Modal

Collision behavior for the `.ent` and renamed layer bundle is not recorded.

## Other Blocking Modals

No complete inventory exists beyond the save-set and resource-picker dialogs.

# Core Actions

## Save for *bound* document

[LIVE] A native `WorldEditor.Save()` reported success and cleared the dirty
marker with an edited layer locked for writes. The locked layer kept its prior
bytes. A second save after releasing the lock left those bytes in place.
The guarded CLI refused the held write and removal locks before dispatch and
verified the intended layer edit and deletion after unlock.

[LIVE] A `save-all` terminated after writing its World record and before
dispatch left the files unchanged and the editor dirty, and
`world-save-status` removed the record as `not_saved`. After a mixed save
terminated at its Particle picker, `world-save-status` cancelled the picker,
matched the expected bundle against the clean editor and removed the record
as `saved`. A World that saved differently than expected kept its record with
`diverged` files. After the dirty World Editor was closed with No,
`world-save-status` removed the record as `not_saved` from the unchanged
files alone.

[LIVE] A save rewrote every file its closing prompt listed, including a
layer whose bytes did not change, and left each unlisted layer with its bytes
and write time. `save-all` saved an edited, an added and a deleted layer
from the prompt's list. It refused a layer locked
for writes before dispatch, which left the files and the dirty editor as
they were. A save stopped after its record was written settled as
`not_saved`, and a later save finished.

[LIVE] A save that deleted one layer and added another wrote the new layer
and left it listed in the next closing prompt, with the editor dirty. A
second save cleared it. `save-all` saves again until the editor is clean.

[LIVE] In the sibling layer layout, a World holding a layer folder created
through the script API stayed dirty after every save, and the first save
after a layer was deleted and another added did not write the new layer.

[LIVE] A layer created and deleted through the script API before any save
left the World dirty with only the `.ent` in its closing prompt. File > Save
World and File > Force Save All rewrote their files and the dirty marker
stayed, so `save-all` ended `unresolved`.

[LIVE] The closing prompt names a deleted layer without its folder. The
client reads the layers the editor still holds from `EWC_WorldLayers` and
expects the removal of each file with that name whose layer is gone. With
`DT_Twin` saved in two folders, deleting one removed its file and left the
other with its bytes and write time.

## Save As for *bound* document

[LIVE] A probe saved the source, copied the `.ent` and its sibling layers,
registered the destination and bound it.

[LIVE] With a World open outside Play, `GetGame().GetWorldEditor()` returns
null. File > Save World As binds the same window to the registered copy. A
World with a parent kept its `Parent` resource name. Workbench wrote
`DTF_Copy.ent` and `DTF_Copy.ent.meta`. Under `DTF_Copy_Layers/` it wrote
`default.layer`, `Group/Child.layer`, `Group/Inner.layer` and
`Group/Deep/Marker.layer`. The unsaved entity appeared in the copy's
`default.layer`. A further edit and `save-all` wrote to that layer again.
All six original files kept their bytes across both saves.

## Save As for *unbound* document

World Editor exposes a root container, and the private route calls `BaseContainerTools.SaveContainer`, then registers and binds the result. `SaveContainer` returned `false` before binding, so the save goes through the picker.

[LIVE] File > Save World opens the picker for a pristine unnamed World too.
`world-save-as Worlds/DTF_Empty.ent` wrote the `.ent`, its `.ent.meta` and
`DTF_Empty_Layers/default.layer` in `Worlds/`. The editor stayed open on
the registered file with no unsaved marker.

[LIVE] Saving a dirty unnamed World to a caller-chosen name put its
unsaved entity in the new `default.layer`.

[LIVE] `save-all` saves a dirty unbound world to
`UnsavedWorld_<unix seconds>.ent` in the project root. It dispatches File >
Save World, selects the project's row in the picker, enters the file name and
accepts. It then verifies that the same window shows the registered world
with no dirty marker. Workbench wrote the `.ent`, an `.ent.meta` with
`ENTResourceClass` and `UnsavedWorld_<unix seconds>_Layers/default.layer`.
`close-editor world` then saved a further edit to that world.

[LIVE] A new unnamed World contains one `GenericWorldEntity world`.
Creating and deleting another entity leaves that World entity in
`default.layer` with a `BSP` number list and `blockSize 100 1500 100`. Deleting the
World entity itself leaves a zero-byte `default.layer`. Both saves write
a zero-byte `.ent` and an `.ent.meta` naming the World resource.

[LIVE] A `save-all` terminated with the picker open left the picker, the
dirty unbound world and no file. The next `save-all` cancelled the picker and
saved the world. A picker cancelled by hand during the save ended the command
as `unresolved` with no file and the world still dirty, and the next save
stored it. A `save-all` terminated once the `.ent` existed left the world
saved and bound. None of the three left a pending record.

[LIVE] `close` saved a dirty unbound world the same way and exited with code
0. The new layer file held the edit after the exit.

[LIVE] With the name of the new layer folder taken while the picker was
open, `save-all` cancelled the picker before any write and reported
`unresolved`. The world stayed dirty and unbound, no record was kept, and the
next save stored it. Workbench had already created the layer folder when the
`.ent` appeared, so no run produced a world file without its layers.

## Graceful Close

[LIVE] `close-editor world` saved the expected bundle, destroyed the captured
editor window and verified that World Editor stopped. The same Workbench
process continued serving the selected project.

[LIVE] `save-all`, `reload-scripts`, `close-editor world` and `close` passed
a World Editor on its untouched unbound world.

## Close and Discard Unsaved

[LIVE] A script-side `CreateEntity` mutation produced the bound dirty title
before close. The modal watch began before the editor-scoped dispatch, matched
the captured owner HWND, required the bound `.ent` and layer resource rows,
and invoked the unique `No` button. No follow-up modal appeared, the captured
World Editor HWND disappeared, and every file in the source world bundle
remained byte-for-byte unchanged.

[LIVE] The same editor-scoped discard route is also qualified for an unbound
dirty world; that prompt has no bound document path to correlate. Workbench
exit or force kill remains process-wide and does not satisfy this action.
