# Particle Editor

`ParticleEditor` edits `.ptc` particle effects in a standalone,
single-document window. It permits one unbound document and does not use
document tabs.

[LIVE] `enfusion-workbench editor-status particle` reports closed, unnamed,
and bound windows on the Workbench desktop, including clean and dirty states.
Bound results carry the add-on-qualified title label. From a separate desktop,
the command reports an inconclusive observation.

## Save workflow

A clean Particle Editor document requires no action. Save a bound dirty
document through the native module save route. An unbound dirty
`Unnamed Effect` requires a fresh `.ptc` destination inside its project.
`particle-save-as` takes that destination from the caller and the shared save
workflow chooses `UnsavedEffect_<unix seconds>.ptc` in the project root.
The Particle pipeline opens Save As, enters the project-relative Windows path,
and accepts the picker owned by the Particle Editor.

# Window and Tab Behavior

The Particle Editor window is the authoritative surface identity. Module
presence is supplementary because it remains latched after the window closes.

## Window Identity

### Retained UI Automation profile

[LIVE] The Particle Editor root is discoverable by expected Workbench PID and
exact AutomationId. Closing a clean editor removed that window without a modal.

| Relationship | AutomationId | Control type | Name | Patterns and state | Selector and action |
|---|---|---|---|---|---|
| Top-level single-document editor root and prospective owner of editor modals | `Arma4WorkbenchApp.ParticleEditorMain` | `Window` | `Particle Editor - Unnamed Effect` for the pristine unbound document; otherwise the document title patterns below | Enabled in the modal-free capture; selection is not applicable; exposes the `Raise` secondary action | Enumerate top-level HWNDs owned by the expected Workbench PID, require this AutomationId, read `Name` as document state, and use `Raise` only when foreground activation is required |

The HWND is valid only while that root remains open. Closing removes the root,
and reopening requires PID-scoped enumeration and UI Automation capture again.

### Editor Root AutomationId

The Particle Editor root AutomationId is
`Arma4WorkbenchApp.ParticleEditorMain`.

### Workbench Process

Window capture enumerates top-level windows owned by the Workbench PID. The
Particle Editor is the matching window whose title starts with
`Particle Editor - `.

### Editor HWND

The matching top-level window supplies the editor HWND. Closing the editor
destroys that window, so every reopened editor must be captured again rather
than reusing a serialized HWND.

### Window Cardinality

One Particle Editor window was observed per Workbench process. State capture
requires exactly one matching window and rejects multiple matches as an
ambiguous state.

### Fresh-Open Title

The title is `Particle Editor - Unnamed Effect`.

### Unbound Clean Title

A pristine unbound document uses `Particle Editor - Unnamed Effect`.

### Unbound Dirty Title

A dirty unbound document uses `Particle Editor - Unnamed Effect*`.

### Bound Clean Title

The title is `Particle Editor - <AddonID>/<RelativePath>.ptc`. This spelling
is distinct from the resource ID accepted by `SetOpenedResource` and from the
`$AddonID:RelativePath` spelling used elsewhere in Workbench.

### Bound Dirty Title

The bound clean title gains a trailing `*`.

### Active-Document Title Behavior

Particle Editor has one document and no inactive documents. Its title always
describes that document and carries its dirty marker.

### Module Presence

`Workbench.GetModule(ParticleEditor)` becomes non-null when the module first
opens and remains non-null after `CloseModule`. Module presence therefore
cannot prove that the editor window is currently open.

### Close Observation

A closed editor has no top-level window with the Particle title prefix. An
open editor with a pristine unbound document has the `Unnamed Effect` window.
The window channel, not module presence, distinguishes these states.

## Document Multiplicity

### Unbound Documents Allowed

Particle Editor permits one unbound document, represented by `Unnamed
Effect`.

### Simultaneous Documents

The editor exposes one replaceable document surface. It has no document tabs
and no second document window.

### Duplicate Names

Only one Particle document can be open, so duplicate document names cannot
coexist in one Particle Editor.

### Open Behavior

[LIVE] Opening a resource targets the existing single document surface;
reopening the identical clean resource retains that same surface. Rebinding a
dirty surface opens the save-changes modal and must not be used as document
selection.

### Save Scope

`ParticleEditor.Save()` affects the editor's only document. There is no
per-tab or multi-document save scope.

### Close Scope

`Workbench.CloseModule(ParticleEditor)` and the module instance `Close()`
destroy the Particle Editor window and its document binding while leaving the
Workbench process alive. The module handle remains present. The emergency
force-kill path terminates the entire Workbench process and is not an
editor-scoped close.

## Tab Identity

The Particle Editor has one document window. Capture its HWND in the selected
Workbench process and read the title to identify the document.

# Modals

Every Particle modal must be correlated with the Workbench PID and the
captured Particle Editor HWND. Prompt text alone is insufficient when it does
not name the document.

## Modal Trigger Inventory

- Opening the editor and opening a bound resource while pristine are
  modal-free.
- Saving a bound document is modal-free unless an external file modification
  has already queued a reload prompt.
- Saving an unbound document opens Save As.
- Rebinding or closing a dirty document opens Save Changes.
- [LIVE] Closing a dirty bound document blocks the close request until the
  attributed Save Changes modal is resolved.
- Closing a clean document is modal-free.
- An external write to the bound resource can open Reload.
- Save All, quit, play-mode entry, and reload have not all been qualified in
  every Particle document state.

| Operation | No editor | Bound clean | Bound dirty | Unbound clean | Unbound dirty |
|---|---|---|---|---|---|
| Open editor | [LIVE] Modal-free; creates the pristine unbound placeholder | Existing-root behavior is pending | Existing-root behavior is pending | Existing-root behavior is pending | Existing-root behavior is pending |
| Open existing | [LIVE] Modal-free initial open | [LIVE] Clean open/rebind is modal-free | Opens Save Changes before replacement; complete action outcomes remain pending | [LIVE] Binding while pristine is modal-free | [LIVE] Binding while dirty opens Save Changes and does not provide a modal-free path |
| Save | Not applicable | [LIVE] Modal-free | [LIVE] Modal-free unless an external-write Reload prompt is already queued | Save is never called by the workflow | [LIVE] Opens Save As |
| Save As | Not applicable | Deferred; host composition is separate from picker qualification | Deferred | Not called by the workflow | [LIVE] The attributed picker saves a basename in the selected add-on directory |
| Rebind | Not applicable | [LIVE] Clean rebind is modal-free | Dirty rebind opens Save Changes | [LIVE] Pristine bind is modal-free | [LIVE] Dirty bind opens Save Changes and cannot preserve the unbound edits |
| Close document | Same as close editor | Same as close editor | Same as close editor | Same as close editor | Same as close editor |
| Close editor | Not applicable | [LIVE] Modal-free | [LIVE] One attributed `Particle editor` prompt; `No` closes without a follow-up and preserves the `.ptc` | [LIVE] Modal-free | [LIVE] One attributed `Particle editor` prompt; `No` closes the editor |
| Enter play mode | Pending | [LIVE] Modal-free | Pending | Pending | [LIVE] Modal-free. Native Play leaves the effect dirty, so `play` saves it first |
| External write | Not applicable | [LIVE] Can open blocking `Reload`; action profile remains pending | [LIVE] Races the same `Reload` prompt and subsequent save | Not applicable | Not applicable |

## Save Modal

Closing or rebinding a dirty Particle document opens a message box titled
`Particle editor` with the text `Do you want to save changes?` and buttons
`Yes`, `No`, and `Cancel`. Its root AutomationId is
`Arma4WorkbenchApp.QMessageBox`.

[LIVE] The modal belongs to the expected Workbench process and is attributed
to the Particle Editor HWND captured before close. The modal does not name its
source document, so that owner relation and the pre-operation Particle title
are required for attribution. Its message text has AutomationId
`Arma4WorkbenchApp.QMessageBox.qt_msgbox_label`; the button box has
AutomationId `Arma4WorkbenchApp.QMessageBox.qt_msgbox_buttonbox`.

The `Yes`, `No`, and `Cancel` buttons all expose the same AutomationId,
`Arma4WorkbenchApp.QMessageBox.qt_msgbox_buttonbox.QPushButton`. A resolver
must therefore retain the captured button name, control kind, and runtime ID;
AutomationId alone cannot select an action. [LIVE] Invoking the captured `No`
control dismissed the modal, unblocked the close request, and closed the
captured editor HWND without a follow-up prompt. A pristine unbound document
does not raise this prompt; a dirty unbound document does.

[LIVE] Invoking the captured `Cancel` control dismissed the prompt that a
native close raised on a dirty unbound document. The close request returned,
the same window stayed on `Unnamed Effect*`, and a following `save-all` saved
those edits.

## Save As Modal

`Save()` on an unbound document opens `Save particle effect`, using root
AutomationId `Arma4WorkbenchApp.FileDlg`. The filename edit is
`Arma4WorkbenchApp.FileDlg.fileNameEdit`; the OK and Cancel buttons are
`Arma4WorkbenchApp.FileDlg.okButton` and
`Arma4WorkbenchApp.FileDlg.cancelButton`. The picker fixes `.ptc` and suggests
`unnamed`.

The picker is matched to the editor HWND captured before `Save()`. [LIVE]
With the intended add-on selected in the resource tree, UIA can enter the
basename, and the picker supplies the `.ptc` extension. Workbench can default
to the helper add-on even when NET API identifies the intended project. In a
private probe, accepting that default produced a success notification and
bound the effect in the helper add-on. Verify the current add-on and the
project-relative filename before OK. Verify the file, metadata and clean editor
binding after OK.

[LIVE] UIA selection changed the selected add-on while the resource tree
stayed collapsed. `ExpandCollapse.Expand` returned with the row still
collapsed. Entering a nested filename from that selection closed the picker
without creating the expected file or binding the editor. A window-directed
click on the private desktop made the intended add-on current. The picker then
accepted `\`-separated project-relative filename text and saved the edited
effect at the exact nested path. The same editor bound cleanly and the helper
add-on received no copy.

[LIVE] UIA can set the filename and invoke OK on a private desktop while
the native `EWC_ParticleSave` request is outstanding. The request can time
out after dispatch even when the destination contains the intended effect
and the same editor window shows the clean bound resource. Reconcile both
observations before reporting success after a timeout. The generic
`EWC_ModSave` handler can also time out after the request is flushed.
The follow-up `GetLoadedProjects` can time out even after the editor binds
the saved effect. Verify NET API readiness independently of the save result.

[LIVE] Native `ExecuteAction` for File > Save Effect also opened the owned
picker and saved the effect. Its reply and the following `GetLoadedProjects`,
`EWC_Ping`, and `EWC_WorldBinding` calls timed out after dispatch.

[LIVE] Invoking File > Save Effect through UI Automation opened the picker
on the private desktop. Its Windows handle had the original Particle window
as its owner and shared its PID and thread. `GetLoadedProjects` and `EWC_Ping`
answered while the picker stayed open. The modal observer missed it, and a
separate UI Automation client stalled on property reads after resolving the
exact picker handle.

[LIVE] A click posted only to the verified File > Save Effect menu window on
an inactive desktop opened a picker that UI Automation could resolve. The
authored effect, metadata, and clean binding matched the requested path.
The World remained dirty with its original files, and both NET API reads
answered at the same helper generation after the save.

[LIVE] `ResourceFileDialog::cancel` dismisses the captured picker and leaves
the same window on `Unnamed Effect*` without writing the `.ptc` or `.meta`.
Calling Cancel again on that dismissed picker returns `ModalChanged`.
`EWC_ParticleSave` can report `saved: 1, bound: 0` after cancellation. Verify
picker dismissal, editor state and the destination to settle the result.

[LIVE] `save-all` cancelled a picker that another caller's native `Save()`
had left open, before its first NET API call. It then saved the same dirty
effect through its own picker.

[LIVE] A script dialog that opened while `particle-save-as` held its picker
made the command cancel the picker and report `cancelled` with the dialog
named. The dialog stayed open, the editor stayed on `Unnamed Effect*`, no
file was written and no pending record remained.

[LIVE] Workbench parented that script dialog to the picker. Once the dialog
had closed, `save-all` saved the same editor's effect through a new picker.

[LIVE] The File menu closes without triggering Save Effect when a posted
click lands where the previous posted click did. Qt compares the release
point with the last pointer position it saw before the menu opened. Posted
pointer moves, with or without the button held, did not make such a click
reliable. About one Expand in ten also left the menu closed.

[LIVE] The client checks each posted click. Once the menu reports closed, a
picker that the click opened is already listed. If nothing opened, it expands
the menu again and clicks a quarter of the item away, for three attempts.
Ten saves in a row in one editor each opened their picker this way.

[LIVE] `particle-save-as` cancelled its picker when another writer occupied
the destination after the picker opened. It reported `cancelled`, kept the
other writer's file and left no record. `save-all` then saved the same
editor's effect through a new picker.

## External Modification / Reload Modal

An external rewrite of the bound `.ptc` can open a native `Reload` dialog
stating that the file was modified by another program. The dialog blocks the
editor message loop. The same operation sometimes completes before the
watcher raises the prompt, so a subsequent save races it.

The complete control identities, clean-versus-dirty differences, and safe
UIA action outcomes have not been qualified for Particle Editor. Repeated
editor-originated saves do not raise Reload.

## Destination Collision / Overwrite Modal

No Particle destination-collision modal or inline rejection behavior has
been recorded.

## Other Blocking Modals

`+ Add` in the Emitters pane opens the editor-specific `Create New Emitter`
dialog. It is not a Save, Save As, Reload, or destination-collision prompt.
The live UIA capture reported root AutomationId
`Arma4WorkbenchApp.QInputDialog`, a name edit with AutomationId
`Arma4WorkbenchApp.QInputDialog.QLineEdit`, and an unnamed
`Arma4WorkbenchApp.QDialogButtonBox` containing `OK` and `Cancel` buttons.

The dialog is exposed beneath the Particle Editor root and asks `Enter new
emitter name`; its initial generated name was selected in the edit field.
Its modal HWND, exact owner relation, and the accept/cancel postconditions
remain unqualified. The caller must therefore treat it as an unknown
Particle-specific interruption rather than classify it from its text alone.

Registering a copy that includes the source `.meta` was observed to hang, but
no modal was captured; the supported bound Save As recipe avoids that state by
never copying `.meta`.

# Core Actions

## Open Editor

`Workbench.OpenModule(ParticleEditor)` creates the
`Particle Editor - Unnamed Effect` window. Reopening after a clean close
creates another pristine unbound document rather than restoring the prior
binding.

## Open New Document

Stage the [empty effect](../../primitives/files/collection/default.ptc) at the
destination, register it with `RegisterResourceFile(path, true)`, open Particle
Editor, and call `SetOpenedResource` while the editor is pristine. Authoring can
then begin and ordinary `Save()` persists it.

This is an open/create operation, not Save As for an already-dirty unbound
document. Binding after authoring is unsafe: it raises Save Changes and
`SetOpenedResource` opens the destination rather than preserving the current
in-memory content.

## Open Existing Document

[LIVE] `particle-open` resolved the registered `.ptc` identity and called
`SetOpenedResource` on the pristine editor. The same window showed the clean
binding. Repeating the request returned `already_open`. A closed editor and
an attempt to replace a different bound document were both refused. The
command also refused to reopen the same effect while it was dirty and
preserved its edits.

## Save for *bound* document

`ParticleEditor.Save()` performs an unconditional write without a Save As
dialog when the module is already bound. Repeated saves are safe. The editor's
in-memory copy overwrites an out-of-band disk edit, but an external write can
race the Reload modal and must therefore be avoided while the resource is
open.

## Save As for *bound* document

The source `.meta` must not be copied. Copying it duplicates the GUID and can
hang registration; leaving it behind allows `RegisterResourceFile` to create
a fresh identity. Whether the generated `.meta` preserves any non-default
source metadata remains unqualified.

[LIVE] After a real dirty edit, `Save()` cleared the dirty marker. Copying the
main file without its `.meta`, registering the copy, and binding it in the
still-clean editor produced a distinct resource GUID and selected the copied
document. The fixture had no layer siblings.

There is no native `SaveAs` member, and `ParticleEditor` exposes zero
containers in both bound and unbound states, so container saving is not an
alternative.

## Save As for *unbound* document

`Save()` opens the custom Save As picker. `SetOpenedResource` cannot be used
as Save As: on a dirty unbound document it first raises Save Changes and, if
continued, opens the target rather than writing the existing content.
`ParticleEditor` has no container to save under another path.

On a verified inactive desktop, the CLI opens File > Save Effect through the
exact menu window. Other admitted sessions use native `Save()`. The CLI
checks that the path and its companions are fresh before dispatch and again
before accepting the verified active add-on and filename. Success requires the
original window's clean binding and matching effect and metadata files at the
requested path. The pending record prevents a second dispatch after an
ambiguous outcome. See the [CLI contract](../../../README.md#particle-save-as).

[LIVE] `particle-save-as` persisted the authored emitter to the requested
nested path and bound the same editor cleanly. The `.ptc.meta` named the
registered resource, the helper add-on received no copy, and the pending
record cleared. The CLI refused a pristine effect and an occupied destination
before opening a picker. The occupied file kept its original bytes.

[LIVE] The pending record survived termination of the CLI with its picker
open. A retry reported the record after verifying host identity, before
depending on the blocked NET API, including from a caller with a different
temporary directory. `particle-save-status` then cancelled the picker, which
preserved the same dirty editor and left the destination absent, and removed
the record as `not_saved`. The next `save-all` saved the effect.

[LIVE] After a CLI terminated once its effect file existed,
`particle-save-status` found the same editor clean and bound to the complete
bundle and removed the record as `saved`. Run beside a CLI that was still
saving, it reported `unresolved` and that save finished. A `save-all` of a
named effect terminated as its record appeared left the bytes unchanged and
the editor dirty. `particle-save-status` removed that record as `not_saved`
and the next `save-all` saved the effect in place.

[LIVE] With the Particle Editor closed, `particle-save-status` removed the
record from the files alone. It reported `not_saved` after the picker was
cancelled and the effect discarded with No, and `saved` after the effect was
saved and its editor closed.

[LIVE] `save-all` saved a dirty unbound effect as
`UnsavedEffect_<unix seconds>.ptc` in the project root and bound the same
editor to it. Workbench wrote the effect with LF line endings and no final
newline.

[LIVE] Copying and pasting the default emitter and then deleting the copy
leaves the unnamed effect dirty with its original contents. Undoing the paste
instead returns the effect to its clean state.

## Graceful Close

`Workbench.CloseModule(ParticleEditor)` and the instance `Close()` use the
same editor-scoped route. With a clean bound document, the window disappears,
the file remains byte-identical, and Workbench stays alive. Reopening starts
with a fresh unbound document.

The native Boolean return is only a dispatch result and is not a close
postcondition. A dirty document can leave the window alive behind Save
Changes; Close and Discard Unsaved is the separate item for that modal path.

[LIVE] With the untouched `Unnamed Effect` open, `save-all` saved nothing,
`reload-scripts` reloaded and kept the same window, `close-editor particle`
closed it and `close` exited with code 0.

[LIVE] `close-editor particle` closed an editor bound to a clean
`UnsavedEffect_<digits>.ptc` that held the default effect, then deleted the
file and its `.meta`. Workbench raised no prompt and kept answering. The same
command kept an `UnsavedEffect` file that held an authored emitter.

## Close and Discard Unsaved

[LIVE] Closing a dirty bound effect or a dirty `Unnamed Effect` opened the
Particle Editor save prompt. Invoking `No` on the prompt owned by the
captured editor HWND closed that window. For the bound effect, the close
request returned, no second prompt appeared, and the file kept its bytes.
