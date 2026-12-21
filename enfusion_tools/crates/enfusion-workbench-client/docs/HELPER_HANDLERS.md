# Helper add-on surface

`DuctWorkbenchHelper` supplies the `EWC_*` `NetApiHandler` classes that
reach the live World Editor document. Workbench loads the add-on with
`-addons 4D74249D90703F46`; it is never added as a project dependency. The
handlers use the stock NET API socket and framing described in
[NET_API.md](NET_API.md).

The checked-in sources under `helper-addon/`,
`src/primitives/enforce/installed/scripts/`, and `src/editors/` are the
handler-shape authority. Dispatch is
`src/primitives/enforce/installed/helper.rs`; each primitive owns its own
request and response shapes, and editor-owned wrappers remain beside their
editors.
The managed installation, ownership, activation, and handshake rules are in
the crate [design](../DESIGN.md#ownership).

Every call requires the add-on to be active. The standalone-editor primitives
establish module and resource bindings separately; callers must observe their
postconditions.
A missing handler is an availability diagnosis, not permission to retry
indefinitely.

## Protocol rules

[LIVE] `EWC_Camera` reads the editor camera in edit mode and the game
world's active camera in Play. Placement requires edit mode. A render
callback and a pose and FOV readback confirm placement and restoration.
The camera token binds a framed screenshot to that view.
The helper remembers a verified restore so Rust can retry a lost reply.
While restoration is pending, only the controller can retry it or read the view.
If a script reload erased the snapshot, the framed capture reports that
restoration could not be verified.

[LIVE] UI Automation reads the live View > Toggle Visualizers (G) check
mark. For `hide_visualizers`, `EWC_Camera` toggles it at placement and
restoration only if it was initially checked.

[LIVE] `EWC_Screenshot` captures the World Editor viewport with
`System.MakeScreenshotRawData`. In edit mode and full-screen Play it uses
`WorldEditorAPI.GetScreenWidth` and `GetScreenHeight` to capture the entire
view. The system render dimensions can describe a smaller surface. The
callback writes a temporary PNG under `$profile:` and uploads it through
the Rust connector. A source read failure after the first chunk wakes the
waiting capture and the editor restores its camera.

[LIVE] `world_grid` projects terrain and water at capture time, using the
active game world in Play and mean ocean level for waves. Colliders
approximate foliage visibility. Integer screen coordinates keep the reply
under Workbench's JSON limit. MCP draws on the PNG because dense debug
lines can crash Workbench.

The ping response must carry the exact helper protocol, the fingerprint of
the client's embedded helper sources, and a nonzero runtime generation.
Installing the files leaves the running handler set in place until activation.

[LIVE] The bundled helper was loaded from the selected add-on root. Its
nonzero generation stayed the same across two managed connections to the
same retained process.

Protocol `5.1` replaces the multiplexed `EWC_EditorControl` route with the
allowlisted module, Workbench, and resource-manager primitives. A `5.0`
runtime must reload scripts or restart before those routes are available.

The entity contract below described the removed scene-CRUD surface and is
the contract a reimplementation inherits, not a description of the current
payload.

Entity operations preferred the stable string form of `IEntitySource.GetID()`.
Authored names and editor indexes were fallback locators only. The handlers
that have returned take the id alone, and `EWC_EntityList` reports it.
Responses that identified an entity carried the stable id. **[LIVE]** Stable ids are opaque
strings and may include trailing decoration; callers round-trip them
verbatim rather than parsing or normalizing them.

Mutation and query rejections carried a machine-readable `code` alongside the
human message. Mutations rejected editor-action collisions and locked-layer
targets before beginning their own editor action.

Create, move, rotate, and delete verified the resulting editor state. Property
writes could include `expectedValue` to reject stale observations. Delete calls
required a confirmed stable id; callers previewed the target with
`EWC_GetEntity` before sending the destructive request.

## Handler surface

| Handler | Responsibility | Host state |
|---|---|---|
| `EWC_Ping` | Helper identity, exact protocol, and runtime generation | Used by managed readiness |
| `EWC_Quit` with `exit-saved-session` | Recheck the helper generation, the World binding, expected untouched unnamed world or expected prefab edit mode, and the Resource Manager's container slot before invoking native File > Exit | [LIVE] The client verifies saved files before dispatch and after the retained Workbench exits |
| `EWC_WorldBinding` | Current editor, API, world, game, and Play-mode binding, with the World's runtime entity count across its sub-scenes and its editor entity count | Wrapped for admission and post-operation observation |
| `EWC_WorldFileLayers` | [LIVE] Reads the layers owned by the open World, also by its registered resource name after Save As. Inherited layers and folder rows are excluded. | [HELPER-SRC] Refuses an unavailable World or a different requested resource. |
| `EWC_WorldLayers` | [LIVE] The layer and folder paths the World Editor holds for the open World, as `Folder/Layer` | The World save uses it to find the file of a layer the closing prompt marks deleted |
| `EWC_SaveAll` | Recheck the generation and World Editor binding, dispatch Resource Manager File > Save All, then save the same named world | [HELPER-SRC] Dispatch evidence. The host must verify each affected document before continuing |
| `EWC_ScriptReload` | [LIVE] Recheck generation, the idle World binding, expected untouched unnamed world or expected prefab edit mode, and Resource Manager before native reload | `reload-scripts` |
| `EWC_ScriptOwners` | [LIVE] Resolve a compiler diagnostic to a loaded add-on GUID. An unqualified packed script must occur in exactly one loaded add-on. | Duct Tale's Workshop update hint |
| `EWC_PlayMode` | [LIVE] `play-saved-session` rechecks the generation, the idle named World binding and Resource Manager, then calls `SwitchToGameMode`. `stop` calls `SwitchToEditMode`. Each switch takes effect after the reply. Leaving Play reloads the World, which holds at most one runtime entity until the others are created together. A full-screen Play window stays open until then, and `close` refuses it as an unidentified window. A 298,000-entity World took about 5 s | `play` and `stop-play` read the resulting mode from `EWC_WorldBinding`. `stop-play` then waits for the World's entities and for the editor inventory `close` requires |
| `EWC_WbModPresence` | Presence of all eight standalone editor modules | One aggregate observation used by editor-state capture |
| `EWC_WbModOpen`, `EWC_WbModClose` | Open or close one allowlisted standalone-editor module through `Workbench` | **[UNVERIFIED]** Private primitives; callers establish admission and verify the resulting module state |
| `EWC_ModBind`, `EWC_ModClose`, `EWC_ModSave`, `EWC_ModExecuteAction` | Bind a resource or invoke one action on an open allowlisted editor instance | **[UNVERIFIED]** Private primitives; native returns are diagnostic and do not replace host-side state verification |
| `EWC_ModGetNumContainers`, `EWC_ModGetCmdLine` | Query one open allowlisted editor instance | **[UNVERIFIED]** Private primitives |
| `EWC_RmRegisterResourceFile` | Register a file with `ResourceManager`, optionally building its runtime resource | **[UNVERIFIED]** Private primitive |
| `EWC_RmContainerInventory` | Report the exposed Resource Manager container count and names for the selected helper generation | [LIVE] A fresh Resource Manager reported one index with no container object or name. The CLI preserves that row. An open prefab fills that index with a container that has no resource name, and an open config leaves it empty |
| `EWC_RmDocuments` | [LIVE] `locate` runs Edit > Locate File in Resource Browser for the document in the selected tab and returns the browser's selection. `save` runs File > Save on that document | The Resource Manager save in `save-all` ([editor notes](../src/editors/resource/README.md)) |
| `EWC_ResourcePath` | [LIVE] Return the file on disk behind each resource name. A packed or missing resource has none | The animation workspace save in `save-all` ([editor notes](../src/editors/anim/README.md)) |
| `EWC_ResourceSearch` | Page through the paths and resource names `ResourceDatabase.SearchResources` finds, sorted by path | [LIVE] Base-game and loose project files, stable pages and case-insensitive file-name terms that must all match. `SearchResources` also returns false when nothing matches, so the handler checks the root's add-on itself and refuses it with `unknown-root`. A loose file without metadata has an empty resource name |
| `EWC_ResourceRegister` | Check the helper generation and exact loaded project, then register each project file in `relativePaths` as the matching `resourcePaths` entry, building the runtime data only for an FBX. Each file has its own entry in `registrations`. An `error` entry means nothing was dispatched for that file. After the native call the entry's status is `ok`, and `code` and `message` describe a registration the Resource Manager did not complete. Images get the stock texture checks, then one `RebuildResourceFiles` call builds them all | [LIVE] One call registered 320 `.ptc`, `.et` and `.emat` files. `RegisterResourceFile` returned false for `.c`, `.txt`, `.jpeg`, `.tiff`, `.eds` and a copied `.edds`. A `.tga` with the stem of a registered `.png` already had that texture's metadata. Images with each suffix tried, including `_bn` and `_ti`, built their `.edds`. Material registration and `target-open` for an open material. For an FBX, Workbench asks during the call whether the file is a model or an animation, with runtime building on or off, and the call returns before the `.xob` exists. A file that is no FBX keeps its new `.xob.meta`, and Workbench opens **Reimport resource** with `Reimport failed!`. [HELPER-SRC] `stale-generation`, `not-edit-mode`, `project-binding-changed`, `module-unavailable` and `invalid-request` for the call, and `unsupported-resource-path`, `resource-binding-changed`, `already-registered`, `registration-conflict`, `target-open`, `metadata-exists`, `output-exists`, `register-rejected` and `registration-unobserved` for a file. |
| `EWC_ResourceRebuild` | Rebuild the bound model source with the PC configuration. | [LIVE] Workbench rewrote the XOB for unchanged geometry and rebuilt an edited box under the same name. A file that is no FBX opened **Reimport resource** with `Reimport failed!`, and the CLI closed it and reported `unresolved`. [HELPER-SRC] `stale-generation`, `not-edit-mode`, `unsupported-resource-path`, `project-binding-changed`, `resource-binding-changed`, `module-unavailable`, `not-registered` and `registration-conflict` inside the handler. |
| `EWC_WorldSave` with `save-bound` | Verify the current generation, named World binding and registered resource before saving that editor | [LIVE] Native Save can report success when a layer write fails. The client verifies the complete `.ent` and layer bundle on disk. |
| `EWC_AnimSave`, `EWC_AudioSave`, `EWC_BehaviorSave`, `EWC_ParticleSave`, `EWC_ProcAnimSave`, `EWC_WorldSave` | Per-editor `Save()` and resource binding boundary | Private primitives used after host-side state and filesystem admission |
| `EWC_WorldChange` | Rechecks the helper generation, Play mode, World binding and idle editor before admission. An error status means nothing changed | [LIVE] Selection replacement. [HELPER-SRC] `stale-generation`, `world-editor-unavailable`, `in-play-mode`, `world-binding-changed` and `editor-busy` inside the guard |
| `EWC_WorldEdit` | Adds one undo step to an admitted World change. `AdmitEntity` resolves the editor id and checks its layer hierarchy | [LIVE] Every entity edit runs through it, and `layer-locked` refused a delete. [HELPER-SRC] `entity-not-found` in admission and `begin-rejected` |
| `EWC_EntityCreate` | Create one entity from a prefab in the current layer. Refuses a prefab that does not load and a locked layer | [LIVE] `entity-create` reads the new entity back through `EWC_EntityGet` |
| `EWC_EntityDuplicate` | Clone the named entity and its children onto the active layer as one undo step. Detach a clone whose parent is outside that layer or sub-scene so World Editor can save it | [LIVE] `EWC_EntityGet` readback, unnamed siblings, saved prefab, overrides and children, and roots at their source world position. `layer-locked` on the destination, a clone out of a locked layer, `entity-not-found` on the first read, and the path's `world-editor-unavailable` and `playing`. [HELPER-SRC] `entity-not-found` if the source disappears during admission. A native `clone-rejected`, `detach-rejected` or `end-rejected` leaves the edit unresolved |
| `EWC_EntityDelete` | Delete one entity by its editor id as one undo step. Refuses an unknown id and an entity in a locked layer | [LIVE] `entity-delete` reads the entity through `EWC_EntityGet` before the edit and confirms afterwards that the id is gone |
| `EWC_EntityGet` | Read one entity by its editor id, including its name, class, prefab, world position, authored local coordinates and angles, parent id, sub-scene and layer id | [LIVE] `entity-get`, layer membership in another sub-scene, `no-world` and `entity-not-found`. [HELPER-SRC] `layer-unavailable` for an entity without a layer address |
| `EWC_SelectionGet` | Page through the selected editor entities in selection order | [LIVE] Populated and empty pages, total count, `api-unavailable` and `in-play-mode`. Play clears the selection, and a source selected during Play had no runtime position. The client refuses offsets outside the editor integer range and limits outside 1 to 200. [HELPER-SRC] `module-unavailable`, `game-unavailable`, `no-world` and `entity-unavailable` for an unreadable row |
| `EWC_SelectionSet` | Resolve all ids before replacing the selection, without an undo step | [LIVE] Ordered replacement through 200 ids, `already`, clear, selection on locked and hidden layers, and an empty save receipt. Unknown ids (`entity-not-found`), repeated ids and oversized requests (`invalid-request`) preserve the selection. The change path refuses `world-editor-unavailable` and `playing`. |
| `EWC_ComponentList` | Read each component class in editor order | [LIVE] Empty, inherited and duplicate classes, `invalid-request`, `entity-not-found`, `api-unavailable` and `in-play-mode`. [HELPER-SRC] `component-unavailable`, `module-unavailable`, `game-unavailable`, `no-world` and `editor-busy` |
| `EWC_ComponentAdd` | Add one instance of the requested class | [LIVE] Saved additions and duplicates. The CLI refuses an empty class or a prefab path with `invalid-request`. An unknown class ends unresolved with `mutation-failed`. [HELPER-SRC] `layer-locked` |
| `EWC_ComponentRemove` | Delete a unique component owned by the entity | [LIVE] Saved removal, `already` for an absent class, `ambiguous-component` for duplicates, and `inherited-component` for a prefab component with or without local overrides. The CLI refuses an empty class with `invalid-request`. [HELPER-SRC] `layer-locked`, `component-unavailable`, and the helper's `component-not-found` and ambiguity checks if matches change after the first read |
| `EWC_LayerList` | Enumerate the layers of each sub-scene by id and path and count their editor entities | [LIVE] Empty and occupied layers, distinct sub-scenes sharing a layer id, folder exclusion, reads during Play and `api-unavailable`. [HELPER-SRC] `module-unavailable`, `no-world`, `entity-unavailable` and `layer-unavailable` for an occupied layer missing from the inventory |
| `EWC_LayerInfo` | Read a layer by id in the specified or current sub-scene | [LIVE] Nested paths, visibility on hidden and visible layers, direct and hierarchy-only locks, active and inactive layers, per-layer counts, reads during Play, `api-unavailable`, `layer-not-found` and `invalid-request` for an out-of-range sub-scene. The client refuses ids above the engine integer range. [HELPER-SRC] `module-unavailable`, `no-world`, `entity-unavailable` and the helper's negative layer id check |
| `EWC_LayerActive` | Read the current sub-scene and its active layer id | [LIVE] Active layer in edit mode and Play, and `api-unavailable`. [HELPER-SRC] `module-unavailable`, `no-world` and `no-active-layer` |
| `EWC_LayerActivate` | Make the addressed layer active with `SetActiveSubsceneLayer` | [LIVE] A parent layer switches the current sub-scene. Locked and hidden layers retain their lock and visibility. Activation leaves the World clean and `save-all` writes nothing. An entity created afterwards saves in the active layer. The first read reports `already`, `layer-not-found` or `invalid-request`. The path refuses `playing` and `world-editor-unavailable`. [HELPER-SRC] Address refusals inside the handler if the layer changes after the read |
| `EWC_LayerSetLocked` | Set the direct lock on the layer addressed by the first read | [LIVE] Lock and unlock on the active layer and a parent sub-scene, `already` with and without an ancestor lock, and no World or layer write from `save-all`. The path refuses `playing` and `world-editor-unavailable`. The first read refuses `invalid-request` and `layer-not-found`. [HELPER-SRC] The same address refusals inside the change handler if the layer disappears after the read |
| `EWC_TerrainBounds` | Read the XYZ bounds, X/Z resolution and native cell size | [LIVE] A 256 m square with 129 by 129 height samples at 2 m spacing, `api-unavailable` and `terrain-unavailable` when Play exposed no bounds. [HELPER-SRC] `module-unavailable`, `no-world` and `terrain-unavailable` for missing cell size or resolution |
| `EWC_TerrainHeight` | Read one terrain height with `TryGetTerrainSurfaceY` | [LIVE] Surface height, `terrain-unavailable` outside the terrain and in Play, `api-unavailable` and a client refusal for nonfinite coordinates. [HELPER-SRC] `module-unavailable` and `no-world` |
| `EWC_TerrainSample` | Read a complete grid as numbers in +Z rows with +X within a row | [LIVE] Every heightmap point and every second one, a 4096-sample grid, `api-unavailable`, `invalid-request` for an out-of-bounds square, an empty or oversized grid, or invalid client input. `terrain-unavailable` at the heightmap's upper edge and when Play exposed no bounds. [HELPER-SRC] `module-unavailable`, `no-world` and `terrain-unavailable` for missing cell size |
| `EWC_WorldQueryRadius` | Count sphere matches and return up to the requested number of editor rows | [LIVE] All, static and dynamic scopes, class substring and visual-object filters, row limit, editor ID readback and refusals `api-unavailable` and `in-play-mode`. `EntityToSource` returned null for a runtime barrel, counted in `without_editor_id` even when the rows were full. The client checks center, radius and limit. [HELPER-SRC] `module-unavailable`, `game-unavailable`, `no-world` and `query-cancelled` if the engine reports an incomplete query |
| `EWC_WorldQueryTrace` | Sweep a line, sphere or box against the selected physics targets | [LIVE] Distinct shapes, entity, terrain and ocean targets, layer-mask filtering, misses, contact geometry, collider, material, editor ID readback and refusals `api-unavailable` and `in-play-mode`. A runtime barrel had a hit entity with no editor source. An ocean hit had no hit entity. Both returned a contact with a null editor ID. The CLI checks endpoints, length, shape bounds and incompatible options. [HELPER-SRC] `module-unavailable`, `game-unavailable`, `no-world` and the library's refusal of an empty target slice |
| `EWC_EntityList` | Page through matching editor entities by name, class, resource, layer and sub-scene. Each row carries the editor id | [LIVE] Filtered pages, total matches, id readback and `api-unavailable` with the World Editor closed. [HELPER-SRC] `module-unavailable` when the module itself is absent |
| `EWC_EntityRename` | Rename the admitted entity | [LIVE] Saved new name, `invalid-request` for an empty name and `layer-locked` with the original name preserved |
| `EWC_EntityMove` | Write the entity's local `coords` | [LIVE] Saved child coordinates. [HELPER-SRC] `runtime-entity-unavailable` and `layer-locked` |
| `EWC_EntityRotate` | Write the three local angles as one `angles` property | [LIVE] Saved three-axis rotation. [HELPER-SRC] `runtime-entity-unavailable` and `layer-locked` |
| `EWC_EntityReparent` | Admit child and parent, then call `ParentEntity` with the local transform preserved | [LIVE] Saved hierarchy, `parent-not-found` for an unknown parent id, and `invalid-request` for an empty parent id, self-parenting or a descendant. [HELPER-SRC] `layer-locked` on either entity and `invalid-request` across sub-scenes |
| `EWC_AcceptanceFixture` | One-shot native-dialog control for disposable live campaigns | No public MCP tool |
| `EWC_EntityProperties` | List the first 256 non-callback properties in container order and mark a truncated list | [LIVE] Entity and component lists, `api-unavailable`, `in-play-mode`, `entity-not-found`, `component-not-found`, `property-not-found` and `invalid-request`. [HELPER-SRC] `module-unavailable`, `game-unavailable`, `no-world` and `editor-busy` |
| `EWC_EntityPropertyGet` | Read one member's type, value and origin. An object's value is its class, and a type outside string, resource, integer, bool, float, vector and object has none | [LIVE] Root, component, nested and object class readback, a flag set without a value, `api-unavailable`, `in-play-mode`, `entity-not-found`, `component-not-found`, `property-not-found` and `invalid-request`. [HELPER-SRC] `module-unavailable`, `game-unavailable`, `no-world` and `editor-busy` |
| `EWC_EntityPropertySet` | Recheck an optional expected value before authoring a direct value | [LIVE] Saved override, string, vector, bool, integer and float values, an empty expected value, an expected value on a nested member, `already`, `stale-observation`, and `unsupported-property-type` for an object and for a flag set. [HELPER-SRC] `layer-locked` and `stale-observation` if the value changes after the first read |
| `EWC_EntityPropertyClear` | Clear the addressed override and verify its origin through the getter | [LIVE] Saved removal, restored value and `already`. [HELPER-SRC] `layer-locked` |
| `EWC_EntityArrayItems` | Read a page of up to 256 indexed object classes and the array count | [LIVE] A 257-item component array, `api-unavailable`, `in-play-mode`, `entity-not-found`, `invalid-request`, `component-not-found`, and `property-not-found` for a path without an object, a missing key and a member that is not an object array. [HELPER-SRC] `module-unavailable`, `game-unavailable`, `no-world` and `editor-busy` |
| `EWC_EntityArrayAdd` | Insert an object at the requested index or append it | [LIVE] Saved insertion and append, and `invalid-request` for an empty class. The CLI's first read refuses a non-array, and the CLI refuses an out-of-bounds index with `invalid-request`. [HELPER-SRC] The helper's type and bounds checks after that read, and `layer-locked` |
| `EWC_EntityArrayRemove` | Bounds-check a root or direct component array and refuse a wholly inherited array before removal | [LIVE] Saved removal, `inherited-array` and `unsupported-path`. The CLI's first read refuses a non-array, and the CLI refuses an out-of-bounds index with `invalid-request`. [HELPER-SRC] The helper's `property-not-found` and `invalid-request` if that state changes, and `layer-locked` |
| `EWC_EntityObjectClassSet` | Change the class of an object property or an array member | [LIVE] Saved object and item classes, `already`, `invalid-request` for an empty class and `property-not-found` for a scalar. The CLI refuses an index beyond the array. [HELPER-SRC] `property-not-found` for a null object, `invalid-request` if the index disappears, and `layer-locked` |
| `EWC_EntityWorldTransform` | Read the world position and angles of the entity's runtime instance | [LIVE] Parented world position and rotation, `api-unavailable`, `in-play-mode`, `invalid-request` and `entity-not-found`. [HELPER-SRC] `runtime-entity-unavailable`, `module-unavailable`, `game-unavailable`, `no-world` and `editor-busy` |
| `EWC_Localization`, `EWC_ScriptEditor` | Localization-table and Script Editor UI access | [LIVE] `save-all` uses `EWC_Localization` `save` and `EWC_ScriptEditor` `getCurrentFile`. Raw calls remain possible |

[LIVE] Each of the four edits reports `already` on a matching first read,
`entity-not-found` for a missing target, `world-editor-unavailable` with the
World Editor closed and `playing` in Play. [HELPER-SRC] An incomplete native
edit reports `mutation-failed` or `end-rejected` after dispatch.

[LIVE] `EWC_Localization` `register-bind` on a table that already had
metadata opened a `Register Resource File(s)` message box and blocked NET API
replies. `insert` with no table bound ended the Workbench process.
`WBModuleDef.GetNumContainers()` returned 0 for the Animation, Audio,
Behavior, Localization, Procedural Animation and Script modules with
documents open, so a module does not list its open documents.
`EWC_ModSave` returned false and left a dirty document dirty in the Script,
Audio, Behavior, Procedural Animation and Animation editors. `save-all` saves
those editors through `EWC_ModExecuteAction` with `File` and `Save All`,
`Save` for the Behavior Editor or `Save Workspace` for the Animation Editor.
`EWC_ModExecuteAction` with `Edit`, `Group` on the Behavior Editor opened a
`Create Group` input dialog and did not answer while it stayed open. Nor did
`File`, `Save Workspace` while the message box of a failed save stayed open.
`File`, `Save` on an untitled behavior tree opened a Save As picker. It
answered once the picker closed, with a true native return whether the picker
saved or was cancelled, and later calls answered normally. `File`,
`Save World` on a dirty unnamed World did the same with its `Save world as`
picker.

[LIVE] `EWC_WbModClose` for the World Editor with a dirty named World opened
the `World editor - closing` save-set dialog. With a dirty unnamed World it
opened a Yes/No/Cancel box of the same title. Each call answered once Cancel
closed the prompt, with a true native return, and the editor stayed open and
dirty.

[LIVE] `EWC_SaveAll` refused a stale generation and an unavailable World
Editor API before dispatch. The latter session had no visible World Editor
window and still reported a native World Editor module. A host save decision
requires both native binding evidence and document inventory.

[LIVE] With a named dirty World and an unnamed dirty Particle effect, the
same handler acknowledged both dispatches and the World title became clean.
The Particle title stayed dirty and Workbench opened no Particle save picker.

**[LIVE]** The `quit-native-modal-remain-running` acceptance mode opens an
`Arma4WorkbenchApp.ScriptDialog`. The workbench client publishes
`UiaEvent::ModalOpened` and emits a structured `Workbench modal opened`
warning for that window; observing the modal does not gate dispatch or mutate
the Workbench session.

## Engine notes

[LIVE] `string.ToFloat` on `NaN` or `inf` records the Diag build's
`!BadFloat(val)` assertion in `crash.log`. The client refuses a non-finite
number with `invalid-request` before it calls a handler.

[LIVE] Packing a reply whose registered object member is unset logs
`JsonApiStruct :: Object name="<member>", not initialized!!!`. A handler
registers an optional object when it sets it.

`EWC_Ping` reports `mode` from
`GetGame().InPlayMode()`, never from editor-API nullness: `GetApi()` stays
reachable through a full Play round trip on build 24548213. `mode: "game"`
therefore says nothing about whether the editor document is reachable — it
usually still is.

The terrain reads omit water classification, water surface heights and
depths. The sampler takes its spacing in whole heightmap cells and refuses a
grid with a missing surface.

The engine has no `features` scope for the radius and trace reads. [LIVE]
`NO_PROXIES` left the same rows and counts with a proxy-flagged child in the
sphere, so `excludeProxies` is omitted. Radius counts cover the full query.
A hit with mixed targets can lack an entity, so a row carries no `kind`
label. Traces expose the runtime class and material the engine supplies.

`EWC_Protocol`, `EWC_HelperBuild`, and `EWC_ModType` are shared support code,
not dispatch routes. `EWC_Protocol` owns the handler-level
`status`, `code`, and `message` response fields used by the reworked handlers.
Its new Ping/Quit inheritance is **[UNVERIFIED]** pending the next manual
Workbench script-validation pass. The other support behavior is observed
through entity calls, admission refusals, and the Ping identity and generation
response.

The reusable standalone-editor primitives require their own runtime
qualification before callers rely on their native return values.

## Shutdown constraints

[LIVE] `exit-saved-session` uses the Resource Manager's native File > Exit
action after the client's verified Save All. The retained process exited with
code `0` with no open editors and after a mixed World and Particle save.
The mixed fixture's files matched its expected bundles after exit.
Calling `Workbench.Exit(0)` directly in an attached cold session on
Workbench 1.9.0.37 produced Windows status `0xC0000005`.

## Qualification state

This document is where a handler's qualification state lives: a behavior is
qualified when its claim here is tagged `[LIVE]`, and owes a live run
otherwise. The managed lifecycle compiles and loads the embedded payload
before handoff, but that package-level proof does not substitute for
operation-specific evidence. `duct-ops-enfusion` may not depend on a helper
action until its handler is tagged here.

**[LIVE]** The `Workbench.GetModule(<Class>) != null` observation used by
`EWC_WbModPresence` was qualified before the standalone signals were
consolidated. Particle presence stayed true both before and after binding a
resource, covering the unbound state that a window title cannot establish.
The broader module sweep matched direct qualification-only probes both for
ambient session-restored modules and after `Workbench.OpenModule(<Class>)`.
The aggregate handler itself has not been rerun since consolidation. Two
results go beyond presence detection itself:

- `DialogueEditor` is the one module in the set this build refused to open
  at all — `OpenModule` returned `false` and `GetModule` stayed null. A
  live confirmation of what its own README already suspected from the
  static evidence (no on-disk dialogue content anywhere in shipped
  Reforger data).
- `Workbench.CloseModule(ResourceManager)` crashed the whole Workbench
  process — confirmed once, deliberately not repeated. See
  the [Resource Manager reference](../src/editors/resource/README.md). `CloseModule`
  returning `true` without deregistering the module was independently
  confirmed harmless for the other six openable modules, generalizing the
  instance-level `WBModuleDef.Close()` finding recorded above for Particle
  Editor to the static, module-level close API too.

Name capture was attempted for all eight and does not generalize: window
titles range from bare labels carrying no document name (`AudioEditor`,
`LocalizationEditor`, `ProcAnimEditor`) to a multi-window cluster
(`AnimEditor`) to no new window at all (`NavmeshGeneratorMain`,
`ResourceManager`). See the [editor references](../src/editors/README.md) for window and document identities.
