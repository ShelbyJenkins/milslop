# Automation Targets — Behavior Catalog

Every behavior worth exposing through the library, routed **native-first**: a script
route appears only where no native path exists. "Native" = stock Workbench
with NET API/LSP enabled — no add-on, nothing added to any project.
Evidence tags: see [README.md](README.md).

Blender integrations and interchange formats are not automation targets.
Generic project, resource, and prefab queries remain eligible even when the
stock scripts are co-located under `EnfusionBlenderTools`; classification is
by behavior, not directory name.

## Session and process control

| Behavior | Route | Status |
|---|---|---|
| Launch Workbench on a project | logistics spawn + startup log milestone + retained-child check ([LAUNCH_ARGS.md](../../enfusion-logistics/docs/LAUNCH_ARGS.md)) | [LIVE] |
| Join a running server | Duct Tale [`game.join`](../../duct-mcp-enfusion/README.md#game-sessions) with `retail` for the interactive lobby or `start` for a diagnostic client | [LIVE] |
| Select a Workshop revision on launch | Duct Tale `workbench.open` with `addon_version` or `update_addons` ([Workshop revisions](../../duct-mcp-enfusion/README.md#workshop-revisions)) | [LIVE] |
| Enable NET API / LSP, set ports | logistics emits per-instance `-forcesettings`; the client verifies callability ([HOST_STATE.md](HOST_STATE.md)) | [LIVE] |
| Establish protocol callability | attributed endpoint → `IsWorkbenchRunning.ScriptsCompiled` → `GetLoadedProjects` | [LIVE] |
| Observe retained-process liveness | logistics `RunningRun::state` | [LIVE] |
| Guard a remote dispatch | refresh process/listener attribution immediately around the call | [LIVE] |
| Switch project | kill + respawn with new `-gproj` (no runtime switch exists; `.gproj` refused by `OpenResource`) | [LIVE] |
| Open session at file:line | `-uri "enfusion://…"` at spawn ([URI_SCHEME.md](URI_SCHEME.md)) | [UNVERIFIED] |
| Graceful shutdown | `close` verifies saves, requests File > Exit through `EWC_Quit` and checks the files again after process exit | [LIVE] |
| Discover an unmanaged candidate | process/listener observation; never retained-process authority | [LIVE] |

## Project, resource, and asset pipeline

| Behavior | Route | Status |
|---|---|---|
| List loaded projects/addons | `GetLoadedProjects` | [LIVE] |
| Resolve a filesystem path to its loaded project | `LocateProject { path }` | [LIVE]+[SRC] |
| Inspect a loose project resource | `GetResourceInfo { path, expandResource }` | [LIVE]+[SRC] |
| Register new files + build runtime data | `RegisterResource { path: [] }` (creates `.meta`, rebuilds, fixes texture config) | [LIVE]+[SRC] |
| Register many loose project files in one call | `register-resource PATH...` through `EWC_ResourceRegister`. For each FBX the client answers Workbench's model-or-animation question with **as Model** | [LIVE] |
| Rebuild a registered FBX model | `rebuild-resource` through `EWC_ResourceRebuild` and `ResourceManager.RebuildResourceFile(source, "PC", false)` | [LIVE] |
| Convert a registered absolute path to a resource name | `GetRelativePath { absPath }` | [LIVE]+[SRC] |
| Check whether a resource GUID exists | `CheckGUID { matName }` | [LIVE]+[SRC] |
| Resolve prefab GUIDs to absolute `.et` paths | `GetPathToAssetsFromGuids { guids[] }` | [LIVE]+[SRC] |
| Read a GUID from loose resource metadata | `GetPrefabGUID { prefabPath }` | [LIVE]+[SRC] |
| Import texture | `ExportTextureResource { sourcePath, destinationPath }` | [SRC] |
| Create/edit `.emat` materials | `ExportMaterialResource { create, resourcePath, type, data[] }` | [SRC] |
| Game material catalog | `GetGameMaterials {}` → `data[]` | [SRC] |
| Find the resources a project loads by folder, extension and name | `resources` through `EWC_ResourceSearch` and `ResourceDatabase.SearchResources` | [LIVE] |
| Open resource in its editor | `OpenResource` (bare relative path works) | [LIVE] |
| Read an indexed prefab container node | `GetPrefabChildInfo { resourceName, childIdx[] }` | [LIVE]+[SRC] |
| Asset QA reports | `MaterialValidator`, `TextureValidator` | [SRC] |

## Worlds and World Editor

[LIVE] MCP `camera.capture` returns the active Workbench viewport PNG
through the connector and saves the received image on the host. In edit
mode a nested `look_at` frames one shot and restores the original camera.
Set `capture.hide_visualizers` to hide World Editor visualizers (G) for one shot.
Set `capture.world_grid` to label surface coordinates and the center hit.

| Behavior | Route | Status |
|---|---|---|
| Open World Editor + load world (cold start) | `-wbModule=WorldEditor -run -load <world>` at launch ([LAUNCH_ARGS.md](../../enfusion-logistics/docs/LAUNCH_ARGS.md)) | [WIKI]+[PRIOR-VERIFIED] |
| Open World Editor + load world (running instance) | helper `EWC_WbModOpen` followed by `EWC_ModBind` for `WorldEditor` ([HELPER_HANDLERS.md](HELPER_HANDLERS.md)); `OpenResource` on a `.ent` cannot open a closed module | [HELPER-SRC]+[UNVERIFIED] |
| Discover valid worlds | parse `WorldFile` from `.gproj`s; `.meta` `Name` fields | [LIVE] |
| Read the active camera or place the editor camera | MCP `camera.get` and `camera.look_at` through `EWC_Camera` | [LIVE] |
| Start and stop Play | `play` and `stop-play`, through helper `EWC_PlayMode` ([HELPER_HANDLERS.md](HELPER_HANDLERS.md)) | [LIVE] |
| Run Enforce statements during Play | MCP [`workbench.execute_script`](../../duct-mcp-enfusion/README.md#running-enforce-script) through the private game's `DuctScriptConsole` helper | [LIVE] |
| Create an entity from a prefab | `entity-create`, through helper `EWC_EntityCreate` ([HELPER_HANDLERS.md](HELPER_HANDLERS.md)) | [LIVE] |
| Duplicate an entity with its children | `entity-duplicate` through `EWC_EntityDuplicate` with `EWC_EntityGet` readback | [LIVE] |
| Delete an entity | `entity-delete`, through helper `EWC_EntityDelete` | [LIVE] |
| Read an entity and locate its layer | `entity-get`, through helper `EWC_EntityGet` | [LIVE] |
| List and filter entities | `entity-list`, through helper `EWC_EntityList` | [LIVE] |
| Read or replace the World Editor selection | `selection-get` and `selection-set` with `EWC_SelectionGet` readback | [LIVE] |
| Rename, move, rotate or reparent an entity | `entity-rename`, `entity-move`, `entity-rotate`, `entity-reparent` through their respective World edit handlers, with `EWC_EntityGet` readback | [LIVE] |
| List or read entity properties | `entity-properties` and `entity-property-get` through their respective read handlers | [LIVE] |
| Set or clear an entity property | `entity-property-set` and `entity-property-clear` with `EWC_EntityPropertyGet` readback | [LIVE] |
| Inspect or edit an object array | `entity-array-items`, `entity-array-add` and `entity-array-remove` with `EWC_EntityArrayItems` readback | [LIVE] |
| Change an object's class | `entity-object-class-set` with property or array readback | [LIVE] |
| Read an entity's world transform | `entity-world-transform` through `EWC_EntityWorldTransform` | [LIVE] |
| List, add or remove entity components by class | `component-list`, `component-add` and `component-remove` with `EWC_ComponentList` readback | [LIVE] |
| List layers, inspect a layer or find the active layer | `layer-list`, `layer-info` and `layer-active` through their respective read handlers | [LIVE] |
| Activate a layer and its sub-scene | `layer-activate` through `EWC_LayerActivate` with `EWC_LayerInfo` readback | [LIVE] |
| Set a layer's own lock | `layer-lock` and `layer-unlock` through `EWC_LayerSetLocked` with `EWC_LayerInfo` readback | [LIVE] |
| Read terrain bounds, a surface height or a height grid | `terrain-bounds`, `terrain-height` and `terrain-sample` through their respective read handlers | [LIVE] |
| Find entities in a sphere or trace a shape through the World | `world-query-radius` and `world-query-trace` through their respective read handlers | [LIVE] |
| Everything else (below) | **script route only** | — |

**No native route exists for:** generic entity create/delete/modify/rename/
reparent, selection, component add/remove, scene layers (list/visibility/
lock), clipboard, camera read or runtime move, terrain height *query*, undo/
redo, edit↔play mode switching, explicit world save, and **viewport
screenshots**. The native inventory (exactly 6
built-ins) plus the full stock handler audit closes this: these require
script executing inside the Workbench.

## Script intelligence and validation

| Behavior | Route | Status |
|---|---|---|
| Compile saved project scripts | `validate-scripts` calls native `ValidateScripts` and returns file-specific diagnostics | [LIVE] |
| Check a failing script's Workshop revision | Duct Tale includes the loaded and published revisions and recovery steps when it identifies an update. [Workshop revisions](../../duct-mcp-enfusion/README.md#workshop-revisions) | [LIVE] |
| Go-to-definition / typeDefinition | LSP `textDocument/definition` / `typeDefinition` | [LIVE] |
| Subclass search (class hierarchy) | LSP `textDocument/implementation` | [LIVE] |
| Hover docs (signature + comments) | LSP `hover` (declare `contentFormat`) | [LIVE] |
| Member completion | LSP `completion` | [LIVE] |
| Read pak-only source from disk | LSP definition → temp mirror `…\Projects\<id>\lsp\` | [LIVE] |
| Open file at line in Script Editor | `OpenResource` (file; no line) / `enfusion://ScriptEditor/<path>;<line>` at launch | [LIVE]/[UNVERIFIED] |
| Script reload | Typed native `ReloadScripts`. The standalone route needs verified Save All, script validation, editor admission, and generation and binding checks. | [LIVE] Native call |

## UI control

[LIVE] On a large world, `editor-status all` and the document checks in
`save-all` and `close` can take over 30 seconds. Allow up to two minutes
per inventory and another two minutes for native exit after verified saves.

| Behavior | Route | Status |
|---|---|---|
| Focus a module window | `BringModuleWindowToFront { ModuleName }` — accepts anything silently, no validation feedback | [LIVE] |
| Close a standalone editor | PID/HWND-scoped UI Automation `File` -> `Exit`; works for Animation, Audio, Behavior, Particle, Procedural Animation, Script, String, and World editors | [LIVE] |
| Bind a registered Particle effect in a pristine editor | `particle-open` verifies registration and the same editor's clean binding | [LIVE] |
| Save a dirty unnamed Particle effect to a fresh path | `particle-save-as` verifies the owned picker, active add-on, persisted effect and clean binding | [LIVE] |
| Save a dirty unnamed Particle effect without choosing a path | `save-all` saves it as `UnsavedEffect_<unix seconds>.ptc` in the project root | [LIVE] |
| Remove empty project-root auto-saves | `close-editor particle`, `close-editor behavior` or `close-editor world` for one kind, or `close` for all three. The [close result](../README.md#auto-save-cleanup) lists the removed main paths. | [LIVE] |
| Save the open World to a fresh project path | `world-save-as` answers the World Editor's File > Save World picker for an unnamed World or File > Save World As for a named copy. It verifies the new files, the clean binding and layers, and the original bundle's bytes. | [LIVE] |
| Dismiss a stray Particle Save Changes box, World save-set dialog or resource picker | `save-all` cancels it before its first NET API call and keeps the dirty document | [LIVE] |
| Save a resource edited in the Resource Manager's own tab | `save-all`, through helper `EWC_RmDocuments` ([HELPER_HANDLERS.md](HELPER_HANDLERS.md)) | [LIVE] |
| Save the prefabs edited in the World Editor's prefab edit mode | `save-all`, through File > Save Prefabs ([editor notes](../src/editors/prefab/README.md)) | [LIVE] |

## The script route

Decision (2026-08-08 discussion): a **fixed-handler add-on, loaded via the
`-addons <GUID>` launch flag** — never as a `.gproj` dependency, so no
project is ever modified. Handlers are typed Enforce Script classes compiled
at Workbench boot (loud, log-visible failures), one per operation, with
`BeginEntityAction`/`EndEntityAction` transactions baked in. An `Eval`-style
handler ships **as a gated exploration escape hatch only** — it trades
compile-time checking for flexibility and is not the architecture.

The helper add-on surface itself — handler census and trim plan,
prior-session observations, the eval and screenshot handlers, and the
`WorldEditorAPI` inventory the handlers must cover — is documented in
[HELPER_HANDLERS.md](HELPER_HANDLERS.md).

## Future candidates and research

- Texture and material import through the generic Workbench resource
  pipeline.
- `enfusion://` links for source locations.
- Attributed session-log streaming with known-signature classification.
- Headless compile, data-build, validation, and startup-plugin operations.
  [LAUNCH_ARGS.md](../../enfusion-logistics/docs/LAUNCH_ARGS.md) records the confirmed launch semantics.
- Audio Config Project (`.acp`) Bank automation — read and maintain
  RainbowVeil's Audio Editor graphs without manual GUI wiring. Full research
  and open questions: [AUDIO_ACP.md](AUDIO_ACP.md).
- Per-module Save All, Save As, and Close coverage. Verify the affected
  files and editor binding, including when Workbench prompts for a
  destination or leaves an editor dirty. See the [editor notes](../src/editors/README.md).
