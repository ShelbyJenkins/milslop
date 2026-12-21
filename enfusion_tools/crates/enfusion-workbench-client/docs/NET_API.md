# NET API Surface — TCP 127.0.0.1:5775

The Workbench's RPC server. Enabled via `NetAPI_Enabled` (see
[HOST_STATE.md](HOST_STATE.md)). Evidence tags: see [README.md](README.md).

## 1. Wire protocol [LIVE]

Proven by a working client this pass (Python; port to Rust as-is). One
request per TCP connection; the server holds the socket open after replying,
so **read length-prefixed data and close — never wait for EOF**.

A *pascal string* is `int32 LE byte-length` + UTF-8 bytes.

```
request:  [int32 LE  protocolVersion = 1]
          [pascal    clientId]        // free-form, e.g. "workbench-client-enfusion"
          [pascal    contentType]     // "JsonRPC"
          [pascal    payload]         // JSON object containing "APIFunc"
response: [pascal    status]          // "Ok" observed on success
          [pascal    payload]         // JSON object, shape per function
```

The official protocol description ([SRC] `NetApiDocs.c`, read directly) calls
the response's first field "Error Code" and confirms: protocol version `1`
only, `JsonRPC` the only content type, one connection per transaction.

### Dispatch model [LIVE + SRC]

`APIFunc` resolves to either a **native built-in** (engine code) or an Enforce
Script class extending `NetApiHandler` whose **class name is the function
name**. Handlers deserialize into a `JsonApiStruct` request and return one as
the reply. The same dispatcher also carries the LSP's per-document methods
(log evidence: `Net API function 'textDocument/didOpen' failed…`), but those
answer on port 5776 with LSP framing — whether they are also callable on 5775
was not tested.

### Failure taxonomy

| Situation | Observable behavior | Evidence |
|---|---|---|
| `APIFunc` does not exist | **Immediate reply** with transport status `Undefined API func`. (Earlier research recorded silence-then-timeout; the current build answers immediately — that lore is stale. Timeouts now indicate hung/long handlers.) | [LIVE 2026-08-08, integration test] |
| Function exists, required param missing | Immediate reply, transport status `Parameter <name> required` | [LIVE 2026-08-08, integration test] |
| Handler-level failure | Normal `Ok` transport reply whose payload carries `{"status":"ERROR","message":…}` (the stock-handler convention) | [LIVE] + [SRC] |
| Handler returns `null` | empty payload | [SRC] |

The Rust crate parses the response's first field into `NetApiStatus`.
Known transport values have dedicated variants (`UndefinedApiFunc`,
`MissingParameter { parameter }`, `CompilationFailed`, and
`UnknownConfiguration`), while `Unknown { value }` preserves vocabulary future
builds may add.
Non-success values are returned as
`CallErr::Protocol(ProtocolErr::EnvelopeStatus { .. })`. Handler-level
verdicts are interpreted by the owning typed endpoint family and reported as
`CallErr::Rejected`; an empty handler payload is
`CallErr::Protocol(ProtocolErr::EmptyPayload { .. })`.

### Transport limits [SRC]

The server exposes no universal response-size guard. The Rust transport
rejects every inbound or outbound length-prefixed field above 64 MiB before
allocating or sending it; callers must still choose operation-appropriate
timeout budgets.

## 2. Native built-ins — exactly six on 1.8.0.10 [SRC + LIVE]

`NetApiDocs.c` [SRC] documents seven names. Six answer on the installed
**1.8.0.10** Workbench [LIVE]: `OpenResource`, `BringModuleWindowToFront`,
`IsWorkbenchRunning`, `IsWorldEditorRunning`, `ValidateScripts` and
`ReloadScripts`. `EvaluateScript` is the seventh, and the server refuses it —
see the dedicated subsection below.

### `IsWorkbenchRunning` [LIVE]

```jsonc
→ { "APIFunc": "IsWorkbenchRunning" }
← { "IsRunning": true, "ScriptsCompiled": true }
```

Answers before compilation completes; gate on `ScriptsCompiled`.

### `IsWorldEditorRunning` [LIVE]

Same shape. Reports whether the **World Editor module** is open, not whether
a world document is loaded — observed flipping `false → true` when a handler
opened the module.

### `OpenResource` [LIVE]

```jsonc
→ { "APIFunc": "OpenResource", "ResourceName": "<name>" }
← { "Opened": true }
```

Opens the resource in whichever module owns its type. Accepted forms, all
verified:

- bare engine-relative path: `"Scripts/Game/Runtime/AA_HostComponent.c"` →
  Script Editor; `"worlds/MainMenuWorld/MainMenuWorld.ent"` → World Editor
  (**only when the module is already open — see below**);
- canonical `{GUID}RelativePath` (GUID = the resource's own, from the sibling
  `.meta`'s `Name` field).

Refused: `.gproj` (`Opened: false`) — no runtime project switching.
`Opened: false` is also the blanket answer when the owning project isn't
loaded, so it is a weak signal; diagnose with `GetLoadedProjects`.

**Disproven for the cold case [LIVE 2026-08-11]:** against a freshly booted
Workbench with the World Editor module closed, `OpenResource` on the base
game's `MainMenuWorld.ent` (canonical `{GUID}` form) returned
`Opened: true` but `IsWorldEditorRunning` never left `false` — 48 probes
over 10.1 s. `Opened: true` is therefore **not** proof anything opened;
this handler cannot bring up a closed World Editor module. The live-qualified
route is `-wbModule=WorldEditor -run -load <world>` at launch
([LAUNCH_ARGS.md](../../enfusion-logistics/docs/LAUNCH_ARGS.md)). The helper's
`EWC_WbModOpen` plus `EWC_ModBind` primitive sequence is the running-instance
route, but still requires runtime qualification
([HELPER_HANDLERS.md](HELPER_HANDLERS.md)).

### `BringModuleWindowToFront` [LIVE]

```jsonc
→ { "APIFunc": "BringModuleWindowToFront", "ModuleName": "WorldEditor" }
← { }
```

Fire-and-forget. `ResourceManager`, `ScriptEditor`, `ParticleEditor`, and a
**bogus name** all returned `Ok {}` — the reply confirms nothing.

### `ValidateScripts` [LIVE]

```jsonc
→ { "APIFunc": "ValidateScripts", "Configuration": "PC" }
← { "Success": true, "Errors": [], "Warnings": [ { "error": "...", "file": "Scripts/…​.c", "line": 63 }, … ] }
```

Runs in-process (no second Workbench). Diagnostics carry `error`, `file`,
`line`, plus `fileAbs` and `addon` for unpacked scripts ([SRC] doc). Other
`Configuration` values per project settings (`WORKBENCH`, `PC`,
`PLAYSTATION`, `XBOX`, …); an invalid one hits the `unknown configuration`
path. Use a generous timeout (hundreds of seconds on a large project).

[LIVE] The standalone `validate-scripts PC` command reported valid, broken,
and restored source on the same Workbench process. The syntax error included
the exact relative path, absolute path, add-on and line. The helper generation
stayed the same across the three calls.

**Coverage [LIVE 2026-08-11, retested, two boots]:** `ValidateScripts`
compiles from disk at call time. A deliberately broken `.c` written *after*
launch was reported (`Success: false`, file/line/addon evidence), and so
was a breaking edit to a file present at launch. An earlier `[LIVE]` note
here recorded the opposite — new files invisible until a script reload,
`Success: true` on a broken new file — and that claim drove the
(since-deleted) `wb_validate` compile-baseline guard in
`duct-ops-enfusion`; it did not reproduce on the current build. The
regression probe that covered this
(`compile_provenance_probes_against_live_workbench`) was removed with
`tests/live_workbench.rs`; this note is the only record of the finding
until a replacement live suite covers it again.

**Configuration namespace [LIVE]:** the `Configuration` argument resolves
against the engine's script-config set, not the `.gproj`'s
`Configurations` block. `PC` and `XBOX` were accepted on a fixture
declaring only `PC`/`HEADLESS`; `HEADLESS` and a garbage name were both
refused with transport status `unknown configuration` in ~20 ms.
`HEADLESS` is a data-build platform (`-builddata`), not a script
configuration — and no script text anywhere (base game included) is gated
behind a HEADLESS define, so a `PC` validate covers the full corpus.

### `ReloadScripts` [LIVE]

```jsonc
→ { "APIFunc": "ReloadScripts" }
← { }
```

A clean call returned transport status `Ok` with `{}` in 2.5–2.7 seconds
and replaced the active helper generation. With a controlled syntax error,
the transport status was `Compilation failed` and the payload was `{}`. The
old helper generation remained callable. Restoring the file and calling the
endpoint again returned `Ok {}` and replaced the generation, proving recovery.

Clean calls also succeeded with the World Editor closed, open on an unnamed
world, and open on a bound world. An active edit action did not block native
dispatch: the call returned `Ok {}`, replaced the helper generation, and left
the edit action active. During Play the endpoint returned transport status
`Compilation failed` with `{}` immediately, retained the prior helper
generation, and left Play active. With the Animation Editor open it validated
the scripts and then returned `Compilation failed`, and the log said `Game
Scripts reloading is not implemented in 'Animation Editor' workbench module!`.
A caller that disconnected during the reload did not stop it: Workbench
finished the reload and the helper answered with a new generation.

Undo and redo restoration is synchronous at the NET API boundary, so an
external transaction cannot deliberately overlap its transient restoring
state. The native request carries no admission or expected-state fields.
Its existence therefore does not replace the guarded public reload
transaction, which performs Save All, validation, Play/edit/restoration and
world-binding admission, dispatch serialization, and post-reload generation
and binding checks.

### `EvaluateScript` — documented but not implemented [SRC + LIVE]

`NetApiDocs.c` [SRC] documents a seventh native:

```jsonc
→ { "APIFunc": "EvaluateScript", "Script": "string" } // argument-less entry point expected
← { "ReturnValue": "string" } // entry-point return, or a compile/execution error message
```

It is not real on the current build. **[LIVE 2026-08-13]** a param-less call
against a live instance returned transport status `Undefined API func`
(`NetApiStatus::UndefinedApiFunc` inside
`CallErr::Protocol(ProtocolErr::EnvelopeStatus { .. })`), the same rejection
any nonexistent `APIFunc` gets. This is exactly the case §7's closing warning
exists for — a documented name that is not actually callable — so the client
has no script-evaluation route; no typed wrapper exists for `EvaluateScript`
and none should be added unless a future Tools build starts dispatching it.

## 3. Stock script handlers [SRC unless noted]

The supported general handlers below ship in `WorkbenchGameCommon` (unpacked
from the current install's paks). Some generic project, resource, and prefab
queries are co-located under `EnfusionBlenderTools`; directory provenance is
not a behavioral classification. Callable source is discovery evidence, not
a support commitment.

### Projects & paths

| APIFunc | Request | Response | Behavior |
|---|---|---|---|
| `GetLoadedProjects` [LIVE] | `{}` | `{"Loaded Projects": [ids]}` | IDs of **loaded** addons (maps `GameProject.GetLoadedAddons()` → `GetAddonID`, excludes `core`) |
| `LocateProject` [LIVE]+[SRC] | `{ path }` | `{ status, message, projectName, projectPath }` | Resolves a forward-slash file path inside a loaded project and rejects an outside path. The implementation performs case- and slash-sensitive substring containment against loaded add-on roots; it is a discovery helper, **not** an authorization or containment boundary |

### Resource identity and paths

| APIFunc | Request | Response | Behavior |
|---|---|---|---|
| `GetRelativePath` [LIVE]+[SRC] | `{ absPath }` | `{ relPath, errorString }` | A registered absolute `.et` resolves to `{GUID}relative/path`. Inputs beginning with `{` pass through unchanged [SRC]. A missing or unregistered path is **not** a status rejection: it returns a present empty `relPath` and a diagnostic `errorString` |
| `CheckGUID` [LIVE]+[SRC] | `{ matName }` | `{ exists: 0\|1 }` | `matName` is the stock wire name even for a general resource GUID. A registered prefab GUID returned true and an unknown well-formed GUID returned false. This checks existence only, never resource type |
| `GetPathToAssetsFromGuids` [LIVE]+[SRC] | `{ guids: [bareGuid...] }` | `{ prefabsPaths, invalidGuids }` | Returns absolute paths only for resources the handler classifies as `.et`. A known world GUID and an unknown well-formed GUID both appeared in `invalidGuids` on the current build; source control flow can omit a GUID entirely when absolute-path resolution fails, so callers must not assume every input is classified |

### Resource pipeline (register / configure / rebuild)

These are the most underrated automation targets: they are **import
pipeline** operations, not just queries.

| APIFunc | Request | Behavior |
|---|---|---|
| `GetResourceInfo` [LIVE] | `{ path, expandResource: bool }` | Reads loose resource metadata. Workbench 1.9.0.37 resolved a prefab by project-relative path, `{GUID}path`, and a slash-normalized absolute path. A registered Particle resource resolved to its engine name and returned an unsupported-class result with no `data`. See the path and resource class tables below. |
| `RegisterResource` [LIVE] | `{ path: [absPaths] }` → `{ Output }` | for each file: create `.meta` (`RegisterResourceFile`) if missing, **build runtime data** (`RebuildResourceFile(path, "PC", true)`), auto-fix texture import settings. [SRC] Each file overwrites `Output`, so it reports only the last file. **`.c` files are silently refused** — `Output=0` and no `.meta` written, in every location and slash form (`.emat` registers fine). Script files are not registrable resources at all on this build — supersedes the earlier assumption that a freshly registered `.c` merely stayed out of the compile set |
| `ExportTextureResource` [LIVE] | `{ sourcePath, destinationPath }` | registers, auto-fixes texture type by filename suffix, saves meta, rebuilds. Returns `ExportResult` — see below. **The documented "copies file if paths differ" step was not observed**: with a distinct destination the reply was `status: 0` naming the destination, while only `<stem>.edds.meta` appeared on disk — no destination `.png`, no `.edds`. TODO comments admit it doesn't validate the destination is inside a project |
| `ExportMaterialResource` [LIVE] | `{ create: bool, resourceName, resourcePath, type: "MatPBRBasic"|…, data: [{name, value}] }` | create a new `.emat` of class `type` or edit an existing one; sets arbitrary material parameters (UVTransform values get struct expansion); clears values equal to defaults. **`create: true` reported `status: 0` while writing only `<name>.emat.meta` and no `.emat`** — leaving a registered resource with no loadable body, which is precisely the empty-registered-material state that hangs the NET API on a subsequent *edit*. Never follow a create with an edit |

#### Expanded `data` object encoding, build 24548213 [LIVE]

`ContainerJSONSerializer` dropped the class-name wrapper for nested non-array
`DataVarType.OBJECT` values. Observed 2026-08-13 against a CONF fixture built
to carry both shapes:

```json
{"ClassName":"DTF_FixtureConfig",
 "m_Nested":{"ClassName":"DTF_FixtureNested","Name":"","m_iNestedValue":3,"m_sNestedLabel":"nested-value"},
 "m_aItems":[{"ClassName":"DTF_FixtureItem","Name":"","m_iItemIndex":0,"m_sItemName":"first"},
             {"ClassName":"DTF_FixtureItem","Name":"","m_iItemIndex":1,"m_sItemName":"second"}],
 "m_bEnabled":true,"m_iValue":7,"m_sLabel":"duct-tale-fixture"}
```

A nested member emits `ClassName`, `Name`, and its fields **directly** as the
value — no `{"DTF_FixtureNested": {…}}` wrapper. Array items use the identical
form, so the two have converged. `Name` is present and empty on both. Scalars
keep JSON-native types. Key ordering is **not** observable through this
client: frames land in `serde_json::Value`, whose default map sorts.

**Enum-typed fields are integers** [LIVE]. A hand-authored `MatPBRBasic`
whose source reads `Cull none` and `BlendMode AlphaBlend` comes back as:

```json
"BlendMode":7, "Cull":1, "ShaderClass":"MatPBRBasic"
```

Enum-name conversion is gone. The same payload shows the pattern is general
rather than special-cased to the four fields the issue names —
`BentNormalMode: 0`, `GlobalLayerBlending: 1`, `GlobalLayerMode: 0`, `Sort: 0`,
`TITemperatureCombineOp: 2`.

All four of the issue's fields are integers, across three shader classes. The
dump emits a class's whole member set, so an absent field means "not a member
of this class":

| `ShaderClass` | `BlendMode` | `Cull` | `GlobalMCRMode` | `CamoBlendMode` |
|---|---|---|---|---|
| `MatPBRBasic` | `7` | `1` | absent | absent |
| `MatPBRMulti` | `0` | `0` | `0` | absent |
| `MatPBRCamo` | `0` | `0` | absent | `0` |

Floats report their binary value (`0.04` → `0.03999999910593033`); vectors are
arrays.

#### `ExportResult`, build 24548213 [LIVE]

The generic texture and material exporters returned the `ResourceInfo` shape
before this build and now return `ExportResult`. Observed from a successful
`ExportTextureResource`:

```json
{"status":0,"message":"","resourcePath":"C:/…/Textures/DTF_Fixture_bn.png"}
```

Three keys, and **no** `resourceName`, `absolutePath`, or `data`. The old
typed readers accepted this silently, because every `ResourceInfo` field
has a serde default: `resourcePath` was discarded and callers got three
empty strings. `status` uses the same numeric encoding as `InfoStatus`.

`resourcePath` is **not** a promise the file exists — see the
`ExportTextureResource` row above. Verify on disk.

Failure frames, both safe and both now mapping to `CallErr::Rejected`:

| Call | Message |
|---|---|
| `ExportTextureResource` on a missing source | `Resource could not be registered: <path>` |
| `ExportMaterialResource` `create:false` on an absent resource | `Resource not found: <resourceName>` |

#### `RegisterResource` hazards [LIVE]

One condition makes an otherwise ordinary `RegisterResource` call block the
whole NET API until a human intervenes, so callers must check before
dispatching:

- **A path whose `.meta` already exists.** The engine opens a native modal —
  "The file … is already registered!" — that blocks every NET API call until
  the process is killed. Check for the sibling `.meta` and skip the call.
  the save-as implementation does exactly this before registering a
  destination.

A hand-authored `.meta` is worse than no `.meta`: `GetMetaFile` refuses a
`MetaFileClass` written by hand (no `Configurations` block), so an explicit
save against it fails its guard, even if the resource database indexed its
GUID. Deleting the hand-authored file and letting the engine author its own
resolves it — engine-authored resource GUIDs are
**deterministic per path**, so re-registering the same path in a separate
session yields the same GUID.

Never follow an `ExportMaterialResource` *create* with an edit. A create
reports success while writing only the `.meta`, manufacturing the
empty-registered-`.emat` state that hangs the NET API on the next call —
reachable through an ordinary call that returns `status: 0`.

#### Texture import classification by filename suffix [LIVE]

`TextureImportTool.c` gained `_bn` and `_ti` in this build. Registering a
`.png` authors metadata for the **converted** resource — `<stem>.edds.meta`,
not `<name>.png.meta` — of class `PNGResourceClass`, and the suffix selects
which per-platform preset the entry inherits:

| Source filename | PC preset inherited |
|---|---|
| `DTF_Fixture.png` | `Configs/System/ResourceTypes/PC/TextureUnspecified.conf` |
| `DTF_Fixture_bn.png` | `…/PC/TextureNType.conf` (normal map) |
| `DTF_Fixture_ti.png` | `…/PC/TextureMask.conf` (mask) |

The suffix changes the **preset**, not the resource class. Note also that
only the unsuffixed control had runtime data (`.edds`) built alongside its
meta; the two suffixed files got metadata only.

#### `GetResourceInfo` path forms [LIVE]

Workbench 1.9.0.37 resolved one loose registered prefab and one registered
Particle resource using each of these forms:

| Form | Address |
|---|---|
| Project-relative | `Particles/RainbowVeil/RV_BoundaryGlints.ptc` |
| `ResourceName` | `{F25571FF8F6B2501}Particles/RainbowVeil/RV_BoundaryGlints.ptc` |
| Absolute | `C:/…/DuctFixtureAssets/Particles/RainbowVeil/RV_BoundaryGlints.ptc` |

The prefab reports `status: 0`, resource name, absolute path, and `data`.
The Particle resource reports `status: 1`, the resolved resource name, and
`Unsuported resource type: PTCResourceClass` with an empty absolute path
and no `data`. A stock lookup miss reports `Resource not found` and leaves
both identity fields empty.

`expandResource` recursively expands **resource-reference fields** into nested
`ResourceInfo` objects:

```text
expand=false → "DirtThermalProfile":"{CC547D988287BF7C}system/thermal/thermalProfileDefault.conf"
expand=true  → "DirtThermalProfile":{"absolutePath":"","message":"Resource not found: …","resourceName":"","status":1}
```

It returned byte-identical `data` for the CONF fixture and the prefab in both
`GetResourceInfo` and `GetPrefabChildInfo` — because neither contains a
resource reference, so there was nothing to expand. On a material the payload
grew 3211 → 3527 bytes. Cost scales with how many references a resource
carries, not with the flag alone.

**Important limit on the nested frames.** Because packed content is
unreachable (below), an expanded resource inside a source project reports its
shipped dependencies as `status: 1`, `Resource not found`. That is the
handler's limit, not a broken resource.

**`GetResourceInfo` cannot see packed content.** `GetMetaFileFromString`
resolves through loose `.meta` files, and a `.pak` build ships none. The
control is decisive: `$ArmaReforger:worlds/MainMenuWorld/MainMenuWorld.ent`,
the world the instance currently has open, answers
`Resource not found`. A valid ResourceName read out
of the game's own `Apis.xob` fails too. Treat this as a **source-project
tool**; the base game's 10,312 `.emat`s and 19,448 `.et`s are all out of
reach, whatever the address form.

[LIVE] The CLI can report archive provenance after a stock lookup miss.
On Workbench 1.9.0.37, the thermal profile's virtual path was unavailable
through the stock reader and present in the installed `core/data.pak`.

#### `GetResourceInfo` by resource class, build 24548213 [SRC]

Read from `WorkbenchGameCommon/ResourceInfo.c` in corpus
`396fd237b4f520a849ab28125e585839cf81cb0f`. Live evidence now covers
`CONFResourceClass` and `EntityTemplateResourceClass` (marked below); the
remaining rows are still source-only.

| `Configurations[0]` class | `absolutePath` from | `data` payload |
|---|---|---|
| `EMATResourceClass` **[LIVE]** | loaded resource's path | `MaterialResourceInfo`: `ShaderClass` + vars. Enum-typed vars (`BlendMode`, `Cull`, …) come back as integers, not names — see the enum table above |
| `EntityTemplateResourceClass` **[LIVE]** | loaded resource's path | `GenericResourceInfo`: `ClassName` + vars. Observed: `{"ClassName":"GenericEntity","angles":[0,0,0],"components":[],"coords":[0,1,0],"editor":{},"scale":1.0}` |
| `GameMaterialResourceClass` | loaded resource's path | `GenericResourceInfo`, **`expand` forced off** (recursion guard) |
| `CONFResourceClass` **(new) [LIVE]** | loaded container's path | `GenericResourceInfo`; loaded through `BaseContainerTools.LoadContainer`, not `Resource.Load`. Observed: `{"ClassName":"DTF_FixtureConfig","m_bEnabled":true,"m_iValue":7,"m_sLabel":"duct-tale-fixture"}` — member names verbatim, JSON-native scalar types |
| image classes (`PNG`/`DDS`/`TGA`/`TIFF`/`HDR`/`JPG`) | `meta.GetSourceFilePath()` | `TextureResourceInfo` |
| anything else | — | none; `Unsuported resource type: <class> for resource: <name>` |

[LIVE] A registered `.acp` resolved to `AudioProjectResourceClass`. Both
shallow and expanded `GetResourceInfo` returned `status: 1`. The CLI reported
`unavailable` with the registered identity for all three address forms.

The failure strings changed wholesale in this build [SRC]. The pre-24548213
pair — `Resource with absolute path: … not found.` and `… is not registered
with current runing project.` (sic) — **no longer exists**; do not match on
them. The current set:

| Message | Cause | Evidence |
|---|---|---|
| `Resource not found: <path>` | every resolution attempt failed. Live: this is the answer for an absent file, an existing-but-unregistered file, a registered-but-unsupported class, an absolute path, **and** the empty string — it shadows the narrower messages below. Echoes the caller's input **verbatim** | [LIVE] |
| `Resource could not be loaded: <name>` | registered, but the body is missing or unloadable. Live: reached by an `ExportMaterialResource` create, which writes a `.meta` and no `.emat`. Echoes the resolved `{GUID}relative/path`, **not** the caller's input | [LIVE] |
| `Invalid configuration container for resource: <name>` | `.meta` has no `Configurations[0]` (the hand-authored-`.meta` shape) | [SRC] |
| `Source file not found for resource: <name>` | image whose `GetSourceFilePath` does not resolve | [SRC] |
| `Unsuported resource type: <class> for resource: <name>` (sic) | registered, but this handler has no reader for that class | [SRC] |

`status` is an `InfoStatus` enum field assigned directly in this build (it was
previously stringified through `typename.EnumToString`). **Live-qualified
2026-08-13: it is a JSON number — `0` for `OK`, `1` for `ERROR`** — observed on
every frame in both probe runs, success and failure alike.

This in-band failure hazard is now **repaired**. The old generic-client mapping
read `response.get("status").and_then(Value::as_str)`, so a numeric status
could never match and every resource-handler failure returned as an apparent
success with empty fields. The generic `WbClient` no longer interprets payload
fields at all. The `Helper` and `Stock` facets own their distinct observed
verdict vocabularies and fail closed independently:

| `status` on the wire | Sent by | Mapped to |
|---|---|---|
| string `"error"` (any case) | helper `EWC_*` handlers, with a `code` | `CallErr::Rejected` |
| string `"ok"` | helper handlers | success |
| any other helper value, including absence | not observed | `CallErr::InvalidHandlerResponse` — **fails closed** |
| string `"ERROR"` | stock string-status handlers | `CallErr::Rejected` |
| string `"OK"` | stock string-status handlers | success |
| number `1` | stock `ResourceInfo.c` handlers, no `code` | `CallErr::Rejected` |
| number `0` | stock handlers | success |
| any other present stock value | not observed | `CallErr::InvalidHandlerResponse` — **fails closed** |
| absent on a stock handler | most stock handlers | success |

Unrecognized values fail closed deliberately. An unknown verdict reported as
success is worse than an explicit invalid-response error.

### Prefab reading

| APIFunc | Request | Behavior |
|---|---|---|
| `GetPrefabGUID` [LIVE]+[SRC] | `{ prefabPath }` | Reads the GUID from readable loose metadata. A freshly registered `.et` returned its authored GUID; a missing path was rejected as `CallErr::Rejected`. The handler itself does **not** enforce a `.et` suffix |
| `LocatePrefabsFromPath` [LIVE]+[SRC] | `{ selectedProject, projectPath, selectedFolder }` | Low-level `FileIO.FindFiles(..., ".et")` scan. It trusts caller-supplied `projectPath`, checks `selectedFolder` by substring containment, and refuses replies above about 500,000 path bytes (reported as a 512 kB limit), so it is not a safe public search boundary. The current build rejected a freshly registered one-file fixture directory in absolute, `$Addon:`-rooted, and project-relative forms, as well as empty and outside-project paths. `resources` catalogs through `EWC_ResourceSearch` instead |
| `GetPrefabChildInfo` [LIVE] | `{ resourceName, childIdx: [int...], expandResource }` | walks container children by index path, returns the reached node as JSON — recursive prefab traversal without opening any editor. Replies in the `GetResourceInfo` shape, so `data` is omitted on failure. The **inversion is confirmed live**: on success `resourceName` and `absolutePath` are both empty strings, and only failures echo the requested name — the opposite of `GetResourceInfo`, so never branch on `resourceName` being populated to mean success. An empty `childIdx` returns the prefab root; `data` then carries an extra `Name` key (the project-relative path) that the same resource's `GetResourceInfo` reply does **not** carry. Out-of-range and no-such-child both answer `status: 1` with `Prefab doesn't have child with index: <raw pointer> {N}` — the message **leaks a heap address**, so it is unusable for matching and should not be surfaced verbatim to users. Build 24548213 keeps the loaded `Resource` in a handler member (`mResource`) instead of a local, which reads as a lifetime fix for packing the reply |

### Validation & QA

| APIFunc | Request | Response |
|---|---|---|
| `MaterialValidator` | `{ mat_index: int }` (index into state collected by the Workbench-side validator plugin) | `{ mat_name, reports[], severity[], abs_textures[] }` — severity 1=info 2=warning 3=error |
| `TextureValidator` [LIVE, empty-param probe] | `{ texture_path }` | `{ reports[], severity[] }` — flags non-default import config, invalid suffix |
| `GetGameMaterials` [SRC] | `{}` | `{ data: ["{GUID}Common/Materials/….gamemat", …] }` — the full game-material catalogue with GUIDs |

### Doc stub

`ExampleCall` exists only inside `#ifdef DOXYGEN` in `NetApiDocs.c` [SRC] —
not callable.

## 4. World Editor routes

The typed stock client exposes no Blender-tool route into the live World
Editor. Cold world open belongs to launch arguments; running-instance world
open and editor mutations belong to the fixed helper handlers.

### What has **no** native route

Generic entity create/delete/modify/select, scene layers, clipboard, camera
read, undo control, edit/play-mode switching, explicit save of arbitrary
open documents. See [HELPER_HANDLERS.md](HELPER_HANDLERS.md) for the
script route that covers them.

## 5. Unsupported Blender tooling

Duct does not support Blender, its HTTP bridge, its asset-pipeline handlers,
or its interchange formats. The client defines no typed request or response
types for those handlers, the fixtures contain no such assets, and the live
suite does not run Blender workflow, modal, or hanging probes.

Generic project, resource, and prefab queries retain typed wrappers even when
their stock implementations are co-located in that script directory. They do
not install, launch, or communicate with Blender. Unsupported functionality
still includes `PrefabImporter*`, FBX/TXA export, XOB opening, MLOD baking,
animation or material transfer, Blender REST integration, and modal tool
flows. Separately, the ignored crash-recovery test makes one raw
`OverrideMeshObjectMaterial` call with deliberately invalid input as a
deterministic process fault injector. That isolated host-recovery test exposes
no Blender API and exercises no asset workflow. The generic raw call is
internal to the client. Live test fixtures reach it through the
`test-fixtures` feature.

## 6. The failure that looks like everything else [PRIOR]

Carried from the pre-rebuild session (same quarantine stance as
[LAUNCH_ARGS.md](../../enfusion-logistics/docs/LAUNCH_ARGS.md) §6 — operationally important, not
re-verified this pass; the log signature is in
[HOST_STATE.md](HOST_STATE.md) §3).

**Symptom.** `OpenResource` returns `Opened: false` for every input.
`GetResourceInfo` reports "Resource not found" for files that plainly
exist. `resourceDatabase.rdb` is ~0 bytes. Helper handlers never answer.
Meanwhile `IsWorkbenchRunning` and `IsWorldEditorRunning` both
return `true` — the *process* is healthy; only the content is missing.

**Cause.** One addon dependency could not be resolved, and the failure
cascades through the graph until the project itself never loads.

**Diagnosis.** Two checks:

1. `GetLoadedProjects` — is the project in the list?
2. The log names the broken edge directly:

   ```
   ENGINE (E): Addon 'AggressiveLoitering' dependency 'D0CE60ED04C28ACD' can't be added
   ENGINE (E): Addon 'MilSlopEveron'       dependency '2175A22643B88C4F' can't be added
   ```

   Read bottom-up: the first addon failed, so everything depending on it —
   even transitively, two edges away — failed with it.

**Fix.** `-addonsDir` must cover **every** root that supplies a transitive
dependency, including roots the project never references directly: the
base-game `addons`, the Workshop download dir
(`…\My Games\ArmaReforger\addons` — the one most easily missed), every
local addon root, and the helper add-on's root.

"Available" and "loaded" are different states (`GameProject` exposes
`GetAvailableAddons()` vs `GetLoadedAddons()`, and the log prints both
lists): being discovered under `-addonsDir` does not mean an addon was
loaded.

## 7. Coverage: how this inventory was derived [SRC + LIVE]

The native names come from `NetApiDocs.c`, and live calls settled which six
answer. Supported stock handlers are read from their installed Enforce
sources and classified individually by behavior. The fixed helper handlers
are documented separately in
[HELPER_HANDLERS.md](HELPER_HANDLERS.md).

The source inventory is a discovery input, not a support commitment. A
callable handler is excluded when it belongs to the unsupported Blender
surface, and a documented name is excluded when the server does not dispatch
it. Runtime qualification remains the authority for behavior.

## 8. Rust client implementation notes

- `call.rs` orchestrates request encoding, exchange, envelope parsing, and
  typed payload decoding. It does not assign endpoint meaning to arbitrary
  JSON fields.
- `protocol.rs` requires an object-shaped request, owns `APIFunc`, and parses
  the two-field NET API envelope. `transport.rs` owns TCP, Pascal framing,
  size ceilings, flush phase, and independent connect/exchange timeouts.
- One connection per call. Both stages default to 10 seconds; a per-call
  override replaces both budgets.
- Decode strictly by length prefix; never `read_to_end`.
- Success requires dispatcher status `"Ok"`. Handler-level verdicts are then
  interpreted by the typed family that owns their vocabulary (`Helper` or
  `Stock`), not by the generic client.
- Write-capable handlers are called only through deliberate typed operations,
  never from discovery sweeps. Unsupported Blender and modal-dialog handlers
  have no wrappers or workflow probes; the ignored crash-recovery test's raw
  fault injection is the sole test-only exception.
- Never probe unknown `APIFunc` names against a Workbench holding real work:
  dispatch executes handlers, so a name lookup can mutate or block before a
  useful reply arrives.
