# enfusion-workbench-client

Inspect resources, validate scripts and edit worlds in Arma Reforger
Workbench on Windows. Install Arma Reforger Tools from Steam and enable the
Workbench NET API.

## Connect from Rust

From your Rust project, use `cargo add --path` with the path to this
checkout's `enfusion_tools/crates/enfusion-workbench-client` directory.
Run the async calls on a Tokio runtime with I/O and timers enabled.

For an open Workbench, create a `WbClient` with its NET API port and call
`inspect_project` with the process ID, the `ID` field from the project file
and the path to that `.gproj`. Call `status().await` on the returned
`WorkbenchInspection` to check Workbench and World Editor readiness.

## Managed library sessions

To launch Workbench yourself, use `enfusion-logistics` with
`LaunchOrigin::library(custom_role)`. For `ReadinessTier::ManagedHelper`,
install the bundled add-on with `install_helper(&addon_root.join(ADDON_DIR_NAME))`
before launch and include `HELPER_ADDON_GUID` in the extra add-ons.

Keep the `RunningRun` returned by `WorkbenchSession::run_held()` alive.
Build `WorkbenchConnect` with the launch endpoints, project ID, exact
`.gproj` path, readiness tier and `ReadinessTiming`. Await
`connect(&mut running)` to verify the project and obtain a `(Workbench, Readiness)`
pair. Calls through the returned `Workbench` verify the PID and launch ID
before and after dispatch.

[SRC] The `cli` feature exposes `cli::Cli`. Use clap's `CommandFactory` to
inspect the command tree and `Parser::try_parse_from` to parse an argument
list. `changes_workbench()` includes commands that can settle a save record.
On a blocking thread, `run()` returns the JSON line, diagnostics and success
flag that the binary uses.

## CLI API

On Windows, install `enfusion-workbench` from the `enfusion_tools` folder:

```powershell
cargo install --locked --path crates/enfusion-workbench-client --features cli
```

Start with `status` on an open Workbench. Substitute its process ID and
loopback NET API port, then the project's `ID` and `.gproj` path.

```powershell
enfusion-workbench --pid 1234 --port 5775 --project-id MyMod --gproj C:\Projects\MyMod\addon.gproj status
```

Use the same options before each command. The CLI checks the process and
project before dispatch and verifies them again before reporting the result.

| Command | Result |
| --- | --- |
| `status` | Workbench and World Editor readiness and the loaded add-on IDs. |
| `resource-info ADDRESS` | Shallow metadata for an absolute path inside the project, a project-relative path, or `{GUID}path`. A registered project prefab returns its root container. On a stock lookup miss, `archive_matches` can report which installed archives contain the virtual path. |
| `resources [--root $ADDON:FOLDER] [--extension EXT] [--term TEXT] [--offset N] [--limit N]` | One page of the resources the loaded add-ons hold, sorted by path, with each `$Addon:` path, its `{GUID}path` resource name and the count of all matches. Repeated extensions widen the search. Repeated terms narrow it: each must appear in the file name, ignoring case. A loose file without metadata has an empty resource name. The default page size is 50 and the maximum is 200. |
| `register-resource PATH... [--timeout SECONDS]` | Register loose project files in one Workbench call, such as prefabs, effects, materials, textures and FBX models. Returns each verified resource name, and each failed path with its reason. |
| `rebuild-resource PATH [--timeout SECONDS]` | Rebuild a registered project `.fbx` using its stored import settings. Returns `rebuilt` when the `.xob` has a fresh write and its metadata retains the same resource name. |
| `editor-status particle` | The selected Workbench's Particle window state and dirty marker. A bound document includes the add-on-qualified label shown in Workbench. Run on the editor's desktop to observe its windows. |
| `editor-status all` | Observe all eight standalone editors and the Resource Manager's document tabs in one Workbench session. The client rechecks tab identities and dirty markers and reports inconclusive editors and unclassified windows. |
| `editor-status resource-manager` | Report exposed Resource Manager containers in native order, including unnamed entries and the helper generation. |
| `particle-open SOURCE` | Bind a registered project `.ptc` in an already open, pristine Particle Editor. Repeating the command for the same clean effect reports `already_open`. |
| `particle-save-as DESTINATION` | Save the selected Workbench's sole dirty unnamed Particle effect to a fresh `.ptc` path. |
| `particle-save-status` | Inspect a pending save record and the current files, editor, and picker, even while the picker blocks NET API replies. Remove the record once the outcome is certain. |
| `world-save-status` | Compare the files for a pending World save with the recorded baseline and expected bundle, using host evidence while NET API replies may be blocked. Remove the record once the outcome is certain. |
| `world-save-as DESTINATION` | Save the open World to a fresh project-relative or absolute `.ent` path in the selected project. Returns `saved` with the World destination and the files written. |
| `save-all` | Verify the saves for the supported dirty editors. |
| `close` | Verify saves, invoke native File > Exit, and recheck the saved files after Workbench exits. |
| `close-editor EDITOR` | Verify saves and close only the selected editor while Workbench stays running. `EDITOR` is `world`, `particle`, `animation`, `audio`, `behavior`, `localization`, `procedural-animation` or `script`. |
| `validate-scripts CONFIGURATION` | The engine's native compile result for saved scripts in the loaded projects, including errors and warnings. `PC` is an engine script configuration. The call has a five-minute deadline. |
| `reload-scripts CONFIGURATION` | Verify saves, validate the scripts, and prove a new helper generation on the same Workbench. |
| `play [--full-screen]` | Verify saves, then start Play in the World Editor's named World. |
| `stop-play` | Return Workbench from Play to edit mode. |
| `entity-create PREFAB [--x X] [--y Y] [--z Z] [--name NAME]` | Create one entity from a `{GUID}path` prefab in the current layer of the open World and read it back. |
| `entity-duplicate ID [--name NAME]` | Clone the entity and its children as one undo step. The `duplicated` result carries the new id, name, class, prefab, world position, parent, sub-scene and layer from `entity-get`. |
| `entity-delete ID` | Delete one entity of the open World by the id World Editor gave it. |
| `entity-get ID` | One entity of the open World by its editor id, including the sub-scene and layer id that own it. |
| `entity-list [--query TEXT] [--class-name TEXT] [--layer-id ID] [--sub-scene ID] [--offset N] [--limit N]` | One page of the open World's entities in editor order, each with its id, and the count of all matches. Text filters match case-sensitive substrings. The query searches the name, class and resource name. The default page size is 50 and the maximum is 200. |
| `entity-rename ID NAME` | Give the entity a nonempty name. |
| `entity-move ID X Y Z` | Set all three authored local coordinates. |
| `entity-rotate ID X Y Z` | Set the authored X/Y/Z angles in degrees. |
| `entity-reparent ID PARENT_ID` | Put the entity under another entity of the same sub-scene, keeping its local coordinates and angles. |
| `entity-properties ID [--path PATH]` | List up to 256 properties, with their types, values and origins. |
| `entity-property-get ID KEY [--path PATH]` | Read one property and whether its value is direct, inherited or the class default. |
| `entity-property-set ID KEY VALUE [--path PATH] [--expected-value TEXT]` | Author a direct string, resource, integer, bool (`0` or `1`), float or vector value. An expected value, including an empty string, must match the observed text. |
| `entity-property-clear ID KEY [--path PATH]` | Remove the direct override and read back the inherited or default value. |
| `entity-array-items ID KEY [--path PATH]` | Read the first 256 indexed classes and the complete object-array count. |
| `entity-array-add ID KEY CLASS [--path PATH] [--index N]` | Append an object, or insert it at the zero-based index. |
| `entity-array-remove ID KEY N [--path PATH]` | Remove one item of an entity or direct component array. A wholly inherited array refuses removal. |
| `entity-object-class-set ID KEY CLASS [--path PATH] [--index N]` | Change an existing object's class. Supply an index for an array element. |
| `entity-world-transform ID` | Read the world position and X/Y/Z angles in degrees of the entity's runtime instance. |
| `component-list ID` | Read all component classes in editor order, including duplicates and components supplied by the prefab. |
| `component-add ID CLASS` | Add one component, even when the entity already has that class. |
| `component-remove ID CLASS` | Remove one direct component. An absent class reports `already`, multiple matches refuse with `ambiguous-component`, and a prefab component refuses with `inherited-component` even when locally overridden. |
| `selection-get [--offset N] [--limit N]` | Read a page of the selection in selection order, with the same rows as `entity-list`. The default limit is 50 and the range is 1 to 200. Requires edit mode. |
| `selection-set [ID...]` | Select exactly these entities in order, or clear the selection with no ids. Up to 200 distinct ids fit in one verified page. Reports `already` for an exact match and leaves the World clean. |
| `layer-list` | List each layer's sub-scene, id, path and entity count, including empty layers. |
| `layer-info LAYER_ID [--sub-scene ID]` | Read the path, visibility, direct lock, hierarchy lock, active state and entity count. The hierarchy lock includes the layer itself and its ancestors. Omitting the sub-scene selects the current one. |
| `layer-active` | Read the active sub-scene and layer id. |
| `layer-activate LAYER_ID [--sub-scene ID]` | Make the layer and its sub-scene active. Returns `active` or `already` with the layer as `layer-info` reads it. Omitting the sub-scene selects the current one. The World's save state is preserved. |
| `layer-lock LAYER_ID [--sub-scene ID]` | Lock the layer itself. Returns `locked` or `already` with the layer as `layer-info` reads it. |
| `layer-unlock LAYER_ID [--sub-scene ID]` | Clear the layer's own lock. Returns `unlocked` or `already`. An ancestor's lock still applies. Both commands default to the current sub-scene and preserve the World's save state. |
| `terrain-bounds` | Read the minimum and maximum XYZ corners, X/Z heightmap resolution and cell size in metres. |
| `terrain-height X Z` | Read the terrain surface height in metres at the given world coordinates. |
| `terrain-sample X Z HALF_EXTENT [--step N]` | Read the heights of the heightmap points inside a square centred on X, Z. `--step N` takes every Nth point, counted from the terrain minimum, and defaults to 1. The square must lie within the terrain bounds and hold 1 to 4096 samples. The result gives the X and Z of the first sample, the spacing in metres, the columns and rows, and the heights row by row. Rows advance along +Z and X increases within a row. |
| `world-query-radius "X Y Z" RADIUS [--limit N] [--scope SCOPE] [--class-name TEXT] [--require-object]` | Query a sphere of radius 0.01 to 50000 m. Scope is `all` (default), `static` or `dynamic`. The class filter matches a case-sensitive substring. `--require-object` requires a visual object component. `total_count` counts every match and `without_editor_id` counts matches without an editor source. Only editor entities get rows, in engine query order. The row limit is 1 to 100 and defaults to 50. |
| `world-query-trace "X1 Y1 Z1" "X2 Y2 Z2" [--sphere R] [--box-min "X Y Z" --box-max "X Y Z"] [--targets LIST] [--target-layers MASK]` | Sweep a line, a sphere of radius 0.01 to 50000 m, or a box with local minimum and maximum corners. The segment and each box dimension can span up to 100000 m. Choose any of `entities,terrain,ocean` as comma-separated targets, defaulting to `entities,terrain`. The optional mask is a nonzero unsigned 32-bit physics layer mask. A miss returns `hit: null`. A hit gives the fraction travelled, distance, shape origin at impact, normal, collider, material, runtime class when available, and editor ID when the entity has one. |

Both spatial queries require World Editor outside Play. During Play its
spatial index can report an empty sphere and miss terrain present in the
edited World.

Each result is a JSON line on stdout with `pid`, `port`, `project_id` and
`result`. Exit code `0` means success, `1` means the operation failed and
`2` means a usage error. A compile with script errors, an unavailable
resource, an inconclusive editor observation, or a cancelled or pending save
emits its result on stdout and exits with code `1`. Admission, transport and
identity errors go to stderr.

`register-resource`, `rebuild-resource`, `particle-open`, `stop-play` and the entity and component edits
run through the [operation path](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_tools/crates/enfusion-workbench-client/DESIGN.md#operation-path).
Besides its own result, each reports `refused`, with a `code` and `message`,
when Workbench refused before it changed anything, and `unresolved`, with a
`reason`, when the result was not established. Both exit with code `1`.
`entity-get` reports `refused` when the helper has no answer, such as for an
unknown id.

When the selected Workbench has crashed, the command ends the
`CrashReporter.exe` it left on the NET API port, adds `workbench_crash` to
the JSON line and exits with code `1`. `reporters_closed` lists the ended
reporters. For a crash during the command, `crash_log` is the session's
`crash.log` and `fault` quotes the fault recorded there. `result` is `null`
when the command had none.

`world-save-status` exits with code `0` when it returns `no_pending`,
`settled` or `unresolved`. An unresolved result includes the record, World
destination and file evidence. `unrecorded` means the record contains only
the path. `unchanged`, `matching_bundle`, and `diverged` compare the current
files with the recorded baseline and expected writes.

On a resource lookup miss, `archive_matches` is an array of matching archive
paths when the installed catalog was checked, or `null` when no archive
verdict was available. Archive matches identify the virtual path.

`register-resource` sends every path to Workbench in one call and checks
each file on its own, so a failed path leaves the others registering. The
result is `registered` with each resource name, or `incomplete` with the
names that registered and each failed path's `code` and `message`. An
incomplete result exits with code `1`. An existing sidecar prevents another
registration at that path. Workbench refuses files that are not resources,
such as `.c` and `.txt`, which fail with `register-rejected`.

Workbench registers `.png`, `.jpg`, `.tif`, `.tga`, `.dds` and `.hdr` images
as textures. It writes `<stem>.edds.meta`, the command applies Workbench's
texture import fixes, and Workbench builds the `.edds` beside the source. It
refuses `.jpeg`, `.tiff`, `.eds` and a copied `.edds`, so register the
source image. A second image with the same stem is the same texture and
fails with `already-registered`.

Material registration creates metadata with runtime building disabled. A
material that is open in the Resource Manager is refused. Use
`resource-info` to inspect the result of an interrupted request.

For each FBX, Workbench asks whether the file is a model or an animation,
and the command answers **as Model**. Workbench writes its default import
settings to `.xob.meta`, builds the `.xob` beside the source, and may write a
`.txo` and materials in `Data`. An existing XOB or TXO prevents
registration. If the import fails, the command closes Workbench's failure
notice, and the path fails with `unresolved`, naming the files found after
the attempt.

`register-resource` and `rebuild-resource` wait 30 seconds for the result, or
the number of seconds `--timeout` gives. A build that takes longer ends
`unresolved`. One call within the default wait registered 320 effects,
prefabs and materials.

The individual editor names also work with `editor-status`. The session-wide
inventory compares the Workbench windows before and after collecting their
document evidence. For `editor-status world`, `registered_resource` appears
when the loaded helper and stock registry independently match the named
window to an absolute `.ent` path in the selected project. Run from a desktop
other than the Workbench's, `editor-status` reports `inconclusive` and the
commands that save refuse.

### Save All and ordinary close

`save-all`, `close`, `close-editor`, `reload-scripts` and `play` use the same
`WorkbenchInspection` save workflow.
They require the bundled helper, Workbench outside Play and a complete
editor inventory. The workflow saves the World or, in prefab edit mode, its
prefabs first, then the String Editor table, then the Script, Audio, Behavior
and Procedural Animation editors' documents, the Resource Manager's documents
and the animation workspace, then Particle.

<a id="auto-save-cleanup"></a>

[LIVE] After a clean Workbench exit, `close` removes empty Particle, Behavior
and World auto-saves from the selected project root, regardless of age.
After closing one of those editors, `close-editor` removes only its
kind. The names below must have ASCII digits in place of the timestamp.
An empty effect matches the Particle Editor default. An empty tree contains
only its default root node. An empty World has an empty `.ent`, and its
layers folder holds nothing but `default.layer`, which is empty or holds
only the World entity a new World starts with. Cleanup skips reparse points,
read-only files and unrecognized or unreadable bundles. It removes the main
file and its companions and lists the main path in `removed_auto_saves`.
The `saved` list contains the saves still on disk. An auto-save with authored
content keeps its name until the author renames it. `save-all` and
`reload-scripts` keep the files.

A dirty unnamed effect saves to `UnsavedEffect_<unix seconds>.ptc` in the
project root, and its editor stays bound to that file. The effect and its
`.ptc.meta` follow the [auto-save cleanup rule](#auto-save-cleanup).
A registered Particle effect with no layer companions saves to its current
path. The client checks destination access
before dispatch and verifies changed effect bytes, unchanged metadata and the
same clean editor. `particle-save-status` reports `unchanged` when the pending
named effect still has its original bytes.

A dirty String Editor table saves to its current path. Dirty scripts, Audio
documents and Procedural Animation documents save together through their
editor's File > Save All. The Behavior Editor has no Save All, so the client
selects and saves each dirty tree in turn. Each file must be inside the
selected project. The client checks write access before dispatch and
verifies changed bytes, unchanged metadata and the same clean editor. A tab
names its file only while selected, so the client selects each dirty tab and
then the original one.

A resource opened in the Resource Manager's own tab, such as a config, shows
unsaved changes as a `*` before the tab's file name. The tab does not say
where the file is, so the client has the Resource Manager locate it in the
Resource Browser, which moves the selection there. It then saves the document
through File > Save and verifies it like the tabs above. A prefab opens there
for viewing and does not block a command.

In prefab edit mode the World Editor's title is `World Editor - Prefab edit
mode`, with a `*` while a prefab has unsaved changes, and names no file. The
client opens the editor's closing prompt, reads the prefab files it lists and
cancels it. It then saves through File > Save Prefabs and verifies each file
like the tabs above. `play` refuses after that save, because the mode has no
World.

An untitled behavior tree saves to `UnsavedTree_<unix seconds>.bt` in the
project root, through the picker that File > Save opens for it. The client
selects the project in that picker, enters the name and verifies that the tab
shows the registered file. As with Particle Save As, selecting the project
can require a desktop other than the active input desktop. The tree and its
`.bt.meta` follow the [auto-save cleanup rule](#auto-save-cleanup).

A dirty animation workspace saves through File > Save Workspace. The editor's
title gives the workspace path without its project, so the client reads that
path in the selected project. The workspace and every template, instance,
graph, graph file, sync table and expression table it names in that project
must be registered, writable files. A packed file, such as a base-game graph,
is left out, because Workbench writes none. A file of another project stops
the workflow before any save. The client verifies that one of the files
changed, that their metadata did not, and that the editor shows nothing
unsaved. Save Workspace also saves the editor's unsaved animations, which
the editor does not name. While it has any, the client captures every `.anm`
and `.txa` file of the project as well.

A dirty named World saves to its current path. The client first opens the
World Editor's own closing prompt, reads from it the world, the layers to
write and the layers to delete, and cancels it. It checks write or removal
access for each of those files before dispatch. Afterward it verifies that
each listed file was written or removed, that no other file of the World
changed, and that the same editor is clean. This shows which files the save
wrote, not the bytes it wrote. Workbench leaves a new layer unsaved when the
same save deletes another, so the client saves again until the editor is
clean.

A dirty unnamed World saves to `UnsavedWorld_<unix seconds>.ent` in the
project root, with its layers in `UnsavedWorld_<unix seconds>_Layers`,
through the picker that File > Save World opens for it. Its editor stays
bound to that file. The World, its `.ent.meta` and its layers folder follow
the [auto-save cleanup rule](#auto-save-cleanup).

[LIVE] `world-save-as` lets the caller choose the name, including for a clean
unnamed World. A named World goes through File > Save World As. Its unsaved
edits go into the copy, and the client verifies that the original files keep
their bytes. The destination folder must exist. The `.ent`, its `.ent.meta`
and its `<stem>_Layers` folder must all be available. The command returns
`saved` with the same World entry as `save-all` after checking the copied layers, the
registered resource name and the clean binding in the original window.

The close command exits with code 0 only after the original Workbench
process exits cleanly and the files still match. An unresolved save keeps the
session open. The command exits with code 1 and includes any verified saves,
the reason, and outstanding records if present.

`close-editor` verifies the selected module closed, the other windows and
files stayed intact, and the same Workbench still serves the selected
project.

[LIVE] After cleanup, Workbench's resource search drops the removed effect,
tree and World. Their GUIDs no longer resolve. A `resource-info` query for a
removed filename returns `unavailable` and logs the missing resource. The
Behavior and World editors reopen without a prompt or a cleanup error in
the Workbench log.

An open Particle Editor on its untouched default effect does not block
`close`, `close-editor` or `reload-scripts`. Nor does a World Editor on its
untouched unnamed world, or an open String, Script, Audio, Behavior,
Procedural Animation or Animation editor with nothing unsaved. Workbench
reloads no scripts while the Animation Editor is open, so `reload-scripts`
closes that editor after the saves and opens it again on its workspace after
the reload.

### Pending save records

A save that ends `pending` or `unresolved` can leave a record. While it
exists, the commands that change that Workbench process refuse to run.
`particle-save-status` and `world-save-status` remove their record and report
`settled` when no client is still running the save and two observations two
seconds apart agree on one outcome:

| `outcome` | Editor | Files |
| --- | --- | --- |
| `saved` | Clean and bound to the destination, or closed | The complete saved bundle |
| `not_saved` | Still showing the unsaved changes, or closed | As they were before the save |

Any other evidence keeps the record, and `reason` says what kept it.

### Prompts

Every command that changes Workbench cancels a Yes/No/Cancel Save Changes
box, a World save-set dialog or a resource picker that is already open,
before its first NET API call. A command that only reads stops and names an
open prompt, because Workbench answers no call until it closes. The two save-status commands do the same before judging a
record that no client is still working on. A save, close, reload or Play
start that does not succeed cancels the same kinds of prompt if they opened
during it, and names each one in `reason`. Cancel leaves the documents and
files as they were.

Any other prompt stays open, because its buttons are not known to keep
unsaved work. A command that finds one already open stops and names it on
stderr. One that opens during a command is named in `reason`.

### Script reload

Use a managed Workbench session with `AutoRebuildScripts=0`. The command
refuses any other session before it saves anything. Reload
validates the selected configuration and reports `compile_failed` with the
engine's diagnostics if compilation fails. After
the native reload, `reloaded` includes the previous and current helper
generations, validation diagnostics and save receipts. The client verifies
the original process, editor bindings and file bundles before returning
success. A reload that outlasts the client's wait for Workbench's reply
still ends in `reloaded` once the new helper generation answers. If Workbench
exits during the reload, the outcome is `unresolved`. An `unresolved` outcome
includes any verified saves and pending
records. Inspect the running session before requesting another reload.

### Play

Workbench starts Play without saving or asking, so `play` runs the save
workflow first. It then starts Play in the World Editor's named World and
reports `playing` with the world file the game loaded and the save receipts.
A dirty unnamed World is saved to its new file and played. `play` reports
`unresolved` when no named World is open and when Workbench is already in
Play. `--full-screen` plays in a separate full-screen window.

`save-all`, `close`, `close-editor` and `reload-scripts` refuse while
Workbench is in Play. `stop-play` returns to edit mode. It reports `stopped`
once Workbench has reloaded the World and every editor window is identified
and enabled, as `save-all` and `close` require, and waits up to two minutes
for that. It saves nothing, and reports `refused` when Workbench is not in
Play.

### World entities

`entity-create` requires a World open for editing, outside Play and outside
prefab edit mode. Inside Workbench the helper checks its own generation, the
World path, the prefab and the layer lock again, and runs the edit as one
undo step. The command reports `created` with the entity as World Editor
reads it back. The World is left unsaved, and `save-all` stores it.

`entity-duplicate` places the subtree on the active layer. A clone keeps its
parent when that parent belongs to the destination layer and sub-scene.
Otherwise the clone becomes a root at the source's world position. An omitted
name leaves the clone unnamed. A lock on the active layer or a layer above it
refuses the edit. A lock on the source's layer does not.

`entity-delete` has the same requirements. It reads the entity first and
reports `refused` with `entity-not-found` for an unknown id. The helper
refuses an entity in a locked layer with `layer-locked` and deletes the
entity as one undo step. The command reports `deleted`, with the entity as it
was before the edit, once World Editor no longer finds the id. The World is
left unsaved.

`entity-rename`, `entity-move`, `entity-rotate` and `entity-reparent` take
the id World Editor gave the entity, which `entity-list` reports. Each
reports `already` when its first read finds the requested state. After an
edit, `renamed`, `moved`, `rotated` and `reparented` carry the entity as
`entity-get` reads it. Its `position` is in world space, `coords` and
`rotation` are the authored local coordinates and angles, and `parent_id` is
empty for an entity without a parent. The World is left unsaved.

A property path starts at the entity and can name a direct component by
class. Dots descend into objects and `name[index]` selects a zero-based
object-array member. Omit the path to use the entity itself. A stale
observation refuses the set even when the requested value already matches.
A set reports `already` for a matching direct value, and a clear reports
`already` when the property already inherits its value or uses its default.

`entity-property-get` returns the current class for an object property,
and no value for a type it cannot read, such as a flag set.
Array edits check the complete ordered sequence of classes, including any
items beyond the first 256. An object class set reports `already` when
the object or indexed item already has the requested class.

### Particle Save As

Run on the Workbench desktop with the bundled helper active. The command
verifies the selected PID, private port and exact project before acting.
`DESTINATION` may be relative to the project or absolute inside it. Its
parent directory must exist. An existing effect, metadata file or matching
layer prevents the save.

The command verifies the active add-on and the project-relative filename
before pressing OK. Workbench can open the picker on a different loaded
add-on. Changing the active add-on can require the private desktop fallback.

A `saved` result requires the original editor to show a clean binding at the
requested path and readable `.ptc` and `.ptc.meta` files with the expected
resource identity. A save that fails before pressing OK cancels its picker.
It reports `cancelled` and keeps no record once the picker is gone, the same
editor still shows its dirty unnamed effect and the destination is free.
A pending result includes the record path under the Windows
user's local application data directory. The record survives caller exit and
blocks another Save As on the same Workbench process by that user.
On the inactive desktop, a confirmed refusal before the menu click is sent
settles the attempt, and so does a click that is seen to open nothing.
If record cleanup fails after a settled outcome, the result contains
`settled_record`. `particle-save-status` exits successfully when it reports
`no_pending`, `settled` or `unresolved`.

See the [design overview](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_tools/crates/enfusion-workbench-client/DESIGN.md)
and the [Workbench reference guides](https://github.com/ShelbyJenkins/milslop/tree/main/enfusion_tools/crates/enfusion-workbench-client/docs).

## License

The [Community Code License](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_tools/license.txt)
requires written permission for commercial use by groups with at least
US$1 million in gross revenue over the past 12 months. Products made by or
for those groups, Bohemia Interactive or its affiliates need permission
to include this code even in free releases.
