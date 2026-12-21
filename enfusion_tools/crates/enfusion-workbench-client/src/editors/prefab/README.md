# World Editor, prefab edit mode

A mode of the World Editor that edits prefabs in a scene of its own, in place
of a World.

## Mode

[LIVE] The Resource Manager's `Edit Prefab` button, shown for an open prefab,
puts the World Editor in this mode and opens the editor when it is closed.
`ExecuteAction` with Edit > Edit Prefab on the Resource Manager returns true
and does not enter the mode. Neither does the World Editor's Edit > Edit
Selected Prefab on a selected prefab instance.

[LIVE] The window title is `World Editor - Prefab edit mode`, with a trailing
`*` while a prefab has unsaved changes. `IsPrefabEditMode()` is true and the
world path is empty. The editor holds a world entity and the prefab's entity,
whose ancestor is the prefab. The prefab's tab in the Resource Manager stays
open and shows no unsaved marker.

[LIVE] The File menu has Save Prefabs in place of Save World, enabled only
while a prefab has unsaved changes. The Game menu is disabled.

[LIVE] Module `Save()` opens the `Save world as` picker, which holds the NET
API reply until it closes. The client does not call it in this mode.

[LIVE] A script's `SetVariableValue` or `CreateComponent` on the shown entity
changes the scene, marks nothing unsaved and is dropped when the editor
closes. `SetVariableValue` on that entity's ancestor changes the prefab and
marks it unsaved.

## Save and close

[LIVE] Closing the editor with unsaved changes opens `World editor - closing`,
the save-set dialog a World uses, with one row per prefab: its name and
`$project:path`. Cancel keeps the mode and the changes. With nothing unsaved
the editor closes without asking, which ends the mode.

[LIVE] File > Save Prefabs writes the prefab file, keeps its metadata and
clears the marker.

The client reads the unsaved files from the closing prompt and cancels it.
Each must be a registered file of the selected project. It saves through
File > Save Prefabs and verifies changed bytes, unchanged metadata and a
clean title.

[LIVE] With nothing unsaved, `save-all` passed with no file written.
`save-all`, `reload-scripts`, `close-editor world` and `close` each saved an
edited prefab first, and the mode stayed open across the script reload.
`play` saved the prefab and then refused, because the mode has no World. An
edited prefab of another project stopped `save-all`, `reload-scripts`,
`close-editor world` and `close` before any save, with the title still
unsaved.

[UNVERIFIED] More than one unsaved prefab, such as after Apply to prefab on a
nested prefab. A change made in the property grid: the changes above were
made by script.
