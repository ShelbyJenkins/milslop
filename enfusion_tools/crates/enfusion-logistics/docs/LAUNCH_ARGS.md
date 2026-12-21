# Launch Surface — Command Line

How library consumers should spawn, sequence, and supervise a Workbench
process (§1-7), and what is known about launching the game client and the
dedicated server (§8) — evidence for the latter mostly lives outside this
crate; §8 states exactly where each claim comes from.
Evidence tags: see [README.md](README.md).

## 1. Verified working launch recipe [LIVE]

Two launches with these flags reached the NET API on 2026-08-08. This example
uses the crate's fixture add-ons.

```
ArmaReforgerWorkbenchSteamDiag.exe
  -addonsDir "D:/SteamLibrary/steamapps/common/Arma Reforger/addons,C:/…/tests/fixture-addons"
  -gproj "C:/…/tests/fixture-addons/DuctFixtureCore/DuctFixtureCore.gproj"
  -scriptAuthorizeAll
  -noThrow
```

Facts observed:

- `-addonsDir` takes **one comma-separated value** (two roots above worked).
  Forward slashes are fine. Quote the whole value.
- [LIVE] Duct Tale selects Workshop revisions by passing one root per
  selected add-on in `-addonsDir`. Workbench, standalone, listen-server
  and dedicated launches all loaded the revision from that root.
- [SRC] Managed game launches use a private profile. For a direct
  `reforger-launcher` launch, use a separate `--profile` if the default
  profile already exposes another revision of the requested add-on.
- Omitting `-profile` uses the default profile
  (`…\My Games\ArmaReforgerWorkbench\profile`).
- The engine echoes its exact arguments to the log:
  `ENGINE : CLI Params: -addonsDir … -gproj …` — parse this to confirm what a
  wrapper actually passed. [LIVE]
- Boot to NET-API-answering took ~60–90 s with a warm resource database
  (`resourceDatabase.rdb` present in the profile). Qt/application startup
  alone logs `Workbench startup took: 4801 ms`; project + script loading
  continues after that. [LIVE]

### 1a. Built-in base-game World Editor launch [LIVE]

Loading the base game's own content (`ArmaReforger.gproj`, GUID
`58D0FB3206B6F859` — see §8.1) through the **Workbench**, not the game
client: the same `core.gproj` dependency (`5614BBCCBB55ED1C`) applies, and
omitting the parent `…\Arma Reforger\addons` root from `-addonsDir` produces
an engine-level dependency-initialization refusal at boot (Workbench can see
`data` but not resolve `core`), not a silent load failure. With both roots
present, `-wbModule=WorldEditor -run` reaches game creation and opens the
current built-in MP Test Area at
`{96A8AF57260A7392}worlds/MP/MpTest/MpTest.ent` — the `MpTest_Basic.ent`
spelling recorded by an earlier pass is absent from the current corpus.
Confirmed entering Play from there with no modal.

## 2. Readiness sequencing [LIVE]

The correct state machine distinguishes process startup from protocol
callability:

1. Spawn the process and wait for `StartupComplete`.
2. When requested, wait for the world-load milestone.
3. Query the retained child handle and reject startup if it has exited.
4. Attribute the configured endpoint to that retained launch, then call
   `IsWorkbenchRunning` until `{"IsRunning":true,"ScriptsCompiled":true}`.
5. Call `GetLoadedProjects` and require the target project; when the managed
   helper is required, prove its ping after the stock tier is callable.

Ownership follows those questions. `enfusion-logistics` owns steps 1–3 and
returns `RunningRun`; its `state()` remains the running/exited authority.
`enfusion-workbench-client` owns steps 4–5 and therefore answers whether that
retained Workbench is callable. Endpoint attribution guards each remote
dispatch from reaching a different process on the same port; it is not a
general liveness or launch-status signal.

The two probe responses for the fixture project would look like this.

```json
{"IsRunning": true, "ScriptsCompiled": true}
{"Loaded Projects": ["ArmaReforger", "DuctFixtureCore"]}
```

## 3. Flag inventory

Bohemia's official *Arma Reforger: Startup Parameters* page is the source for
every `[WIKI]` entry below. New evidence tag for this section:

- **[WIKI]** — documented on Bohemia's official startup-parameters page.
  Authoritative on intent, but not something this project executed; behavior
  can still differ per build.

The wiki separates flags by scope, which matters: some are **General/game**
flags (documented on `ArmaReforgerSteam.exe`, but accepted by the Workbench
exe too), others are **Workbench-only**. Scope is noted per row.

One more tag, stronger than `[WIKI]` because someone actually ran it:

- **[PRIOR-VERIFIED]** — exercised by recorded automation against a *real* installed
  Workbench (**1.7.0.54, characterized 2026-08-03**) with recorded exit codes
  and behavior. Sources: `reforger-forge-mcp/docs/workbench-check-characterization.md`,
  `src/workbench/launch-plan.ts`, `src/workbench/runner.ts`. This is the
  closest thing to `[LIVE]` for flags this pass never ran.

### Load / module control

| Flag | Evidence | What it does |
|---|---|---|
| `-gproj <path>` | [LIVE] + [WIKI] | Workbench: the addon project to load; skips the addon-selection screen. One per process. |
| `-gprojConfig <name>` | [PRIOR-VERIFIED] + [WIKI] | Workbench: force a project configuration, e.g. `PC`, `HEADLESS`. The recorded run passed it alongside `-validate`/`-builddata` (the config value is repeated as the module job's own argument — see the recipes below). |
| `-wbModule=<name>` | [LIVE] + [WIKI] | Workbench: which module to open. **Requires the `=` sign.** Modules: `worldEditor`, `resourceManager`, `particleEditor`, `prefabEditor`, `animationEditor`, `scriptEditor`, `audioEditor`, `behaviorEditor`, `procAnimEditor`, `localizationEditor`, `navmeshGeneratorMain`. Args after the module name are passed *to that module*. Repeatable; each instance needs its own `-run`. |
| `-run` | [LIVE] + [WIKI] | Workbench: actually open the module named by the preceding `-wbModule`. Without it the module is configured but not shown. |
| `-load <file>` | [WIKI] | Workbench: open a file in the module (absolute / relative / exact / resource-name path), e.g. `-wbModule=WorldEditor -run -load "worlds/myworld.ent"`. (The game exe uses `-world` for this; the Workbench **ignores** `-world`.) |
| `-plugin=<name>` | [WIKI] | Workbench: run a Workbench *plugin* (e.g. `ResavePlugin`, `WorldDataExport`, `TextureImportTool`). Needs a `-wbModule` first; args after are the plugin's. **Only plugins — not "tools" — can be launched this way.** |

### Addons & profile (General scope — apply to game and Workbench)

| Flag | Evidence | What it does |
|---|---|---|
| `-addonsDir <p1,p2,…>` | [LIVE] + [WIKI] | Additional comma-separated roots to search for mods, on top of the always-searched `profile/addons` and `<exeDir>/addons`. Absolute paths recommended. This is what every transitive `.gproj` dependency must be reachable through, or the project silently fails to load (§6-style cascade). |
| `-addons <id[,id]>` | [LIVE] + [WIKI] | Load extra mods by ID at startup, comma-separated. IDs may be a **GUID** (preferred, from `.gproj`), a **project ID**, or a **sub-directory name** (fallback). No `.gproj` dependency edit needed — this is the sanctioned route for loading the scene-CRUD helper. Now confirmed live by the integration test (helper appears in `GetLoadedProjects`). |
| `-profile <dir>` | [LIVE] + [WIKI] | The profile directory, by parent-directory *name* (→ `%userprofile%\Documents\My Games\<name>\profile`) or by full path. Omitting it uses the default profile. |
| `-createDB` | [LIVE] + [WIKI] | Rebuilds the `resourceDatabase.rdb` of each unpacked add-on the launch loads: entries for deleted files go and new files are added. Packed add-ons, add-ons the launch does not load and all other files are untouched, on both the game client and the dedicated server. The game and server never read `.meta` files, so without it a checkout's missing or stale database logs `Wrong GUID/name` and its resources load by path; `GameSession` therefore passes it whenever the plan loads a checkout. |

### Init / dialogs / smoke-testing

| Flag | Evidence | What it does |
|---|---|---|
| `-noSound` | [LIVE] | Disables Workbench audio, including full-screen Play. Pass it before `-wbModule`. |
| `-maxFPS <n>` | [LIVE] | **No effect on the Workbench**, in edit mode or Play. The video setting `MaxFps`, set from `-cfg` or script, caps Play but also slows the world reload after Play from seconds to minutes. |
| `-scriptAuthorizeAll` | [LIVE] + [WIKI] | Disables the security popups for `RunCmd` / `RunProcess` / `KillProcess` and (outside the profile dir) `FileIO`. General scope. |
| `-noThrow` | [LIVE] + [WIKI] | Disables **all** error dialogs — VMEs, asserts, crash popups. General scope. Essential for unattended launches (an assert dialog otherwise blocks forever). Does **not** stop `CrashReporter.exe` from starting on a real crash (live 2026-08-12) — it suppresses dialogs, not the crash handler process. |
| `-disableCrashReporter` | [LIVE] | **No effect on the Workbench.** Accepted and echoed in `CLI Params:` without complaint, but `CrashReporter.exe` still starts on a crash and still holds the inherited NET API port (live 2026-08-12). Documented for `ArmaReforgerServer`, where `reforger-workshop` uses it; do not expect it to work here. |
| `-noGameScriptsOnInit` | [WIKI] | Skip game-script compilation at init for a faster startup; scripts must be recompiled (Script Editor `F7`) before anything script-dependent works. Explains why readiness must gate on `ScriptsCompiled`, not just the port. |
| `-exitAfterInit` | [LIVE] + [WIKI] | Exit once **completely initialised and all startup parameters have executed**. The live "~5 s, exit 0" measurement was a *bare* launch with nothing to do; combined with a `-buildData`/`-validate` job it becomes a real completion signal, not the premature exit it looked like alone. |
| `-rebuild-database-only` | [LIVE] + [WIKI] | Read at Workbench startup, not by a module. Loads the `-gproj` dependency graph, rescans it, saves `resourceDatabase.rdb` beside every loose project it loaded, plus the profile and logs databases, then exits 0 without compiling scripts. Packed add-on databases are only read. |
| `-wbsilent` | [PRIOR-VERIFIED] + [WIKI] | **The real headless smoke test**, and now with caveats from a real run. Wiki: init engine + modules, exit without windows, "to validate engine/game initialisation and script compilation." **Verified on WB 1.7.0.54:** a valid compile ran fully headless and exited 0; a *broken* fixture still **briefly popped one Qt window** titled `Arma Reforger Workbench` despite `-wbsilent -noThrow`. So "no windows" holds for the success path only. **Ordering constraint: `-wbsilent` must come before `-wbModule`** — anything after the module selector is parsed as that module's own argument. |
| `-clearSettings` | [WIKI] | Clears Workbench **user preferences** — window positions, preview settings, last-opened files. (Correction: this is *not* the NetAPI/LSP registry values from `docs/HOST_STATE.md`; those are separate keys. My earlier "resets registry settings" guess was misleading.) v0.9.7+. |
| `-forcesettings <?>` | [WIKI] | Use Workbench settings **from a file** instead of the registry, which is then "entirely ignored" — for both reading and writing. Compatible with the `wbSettingsDump.ini` files attached to crash reports. Confirms the earlier `.ini`-import guess. |
| `-forceUpdate` | [WIKI] | Render/update even when the window is **out of focus** (the old Arma `-noPause`). General scope. Relevant to screenshots: an unfocused Workbench otherwise stops rendering, which is likely why a background capture came out tiny/stale. |
| `-diagMenu <file>` | [WIKI] | Overrides where the diagnostic menu stores its settings. Diag-exe only. |

### Headless data build / pack / publish (ResourceManager module) [WIKI]

A genuine headless surface, all under `-wbModule=ResourceManager`. **The
Workbench exits when a `-buildData` job completes.**

| Flag | What it does |
|---|---|
| `-builddata <PLATFORM> <dir> [addon]` | Build all data of an addon (default: current) to `<dir>`. **The recorded run verified lowercase `-builddata` on WB 1.7.0.54** (the wiki prints `-buildData`; both may work, but lowercase has live evidence). Platforms: `PC`, `PC_WB`, `XBOX_ONE`, `XBOX_SERIES`, `PS4`, `HEADLESS`. Writes `resourceDatabase.rdb`; checkpoints to `LastBuildInfo.binfo` every 60 s and resumes after a crash. **No `-run`** — the build dispatches on its own and the exe exits when done. |
| `-metaFiles` | With `-builddata`: also copy `.meta` files into the built data. **[WIKI only]** — no recorded live exercise. |
| `-loadBuiltData` | With `-builddata`: load the built resource into memory and print errors — a **broken-resource detector**. **[WIKI only]** — never exercised. |
| `-includeTypes "edds,xob,emat"` / `-excludeTypes "nmn,ent,terr"` | With `-builddata`: comma-separated file-type allow/deny lists (combinable). **[WIKI only.]** |
| `-filterPath "<folder-or-file>"` | With `-builddata`: limit the build to one folder or one file (and its dependents). **[WIKI only.]** |
| `-filterTags "<expr>"` | With `-builddata`: include/exclude by the files' "Build Tags" import property; C++-style expression with `&` (AND), `\|` (OR), `!` (NOT). **[WIKI only.]** |
| `-packAddon` / `-packAddonDir <dir>` | [LIVE] ResourceManager packs the project into the named directory and exits. Workbench 1.9.0.42 produced a nonempty PAK and copied the matching `.gproj` and resource database. |
| `-publishAddon` + `-publishAddonDir` / `-publishAddonVersion` / `-publishAddonChangeNote[File]` / `-publishAddonPreviewImage` / `-publishAddonScreenshots` | Publish an addon **update** to the Workshop (not first publish; reuses last-session data). |

### Other module jobs [WIKI]

| Flag | What it does |
|---|---|
| `-validate [config]` (ScriptEditor) | [PRIOR-VERIFIED] + [WIKI] Compile-check game scripts; the headless sibling of NET API `ValidateScripts`. Exit codes confirmed on WB 1.7.0.54 — see the validate recipe below. |
| `-scrDefine <FLAG>` | Set a script preprocessor define (repeatable). Works for game, server, and Workbench exes. |
| `-scrNoInline` | Disable inline optimisation for debugging. Diag exe only. |
| `-build` / `-saveDir <dir>` (LocalizationEditor) | Build runtime string tables from an opened `.st`. |
| `-autogenerate <world> [projects]` (NavmeshGeneratorMain) | Generate a world's navmesh headlessly (`ALL` = every project). |
| `-wbBackendLogin <email> <pass>` | Force a specific backend account for login. |

### 3a. Proven headless recipes [PRIOR-VERIFIED]

Recorded automation ran these against **Workbench 1.7.0.54** and captured exact
behavior. Neither uses `-run`; both spawn a foreground, hidden-window child.

**Headless script validation** (offline sibling of `ValidateScripts`):

```
-addonsDir <roots>
-profile <profile>
-noThrow
[-scriptAuthorizeAll]
-gproj <abs.gproj>
-gprojConfig <CONFIG>
-ductLaunchId=<id>         # launch marker, see §5
-wbsilent
-wbModule=ScriptEditor
-validate <CONFIG>                     # CONFIG repeated as the module's arg
```

Measured outcomes (WB 1.7.0.54):

| Case | Native exit | Windows/Node exit | Evidence |
|---|---:|---:|---|
| Valid `PC` | `0` | `0` | `compiled`, no window |
| Broken `PC` | `-1` | `4294967295` | `PROJECT_COMPILE_FAILED`, module `Game`; diagnostic written to **`script.log`** (e.g. `Scripts/Game/Foo.c(5): Expected ',' or ')', not a '52'`); one Qt window flashed despite `-wbsilent -noThrow` |
| Absent config | not spawned | — | preflight `INVALID_TARGET` |

`4294967295` is just the unsigned 32-bit reading of native `-1`; treat it as
"compile failed", but only when an attributed compiler log confirms it —
other nonzero exits are not automatically compile failures.

**Headless data build:**

```
-addonsDir <roots>
-profile <profile>
-noThrow
[-scriptAuthorizeAll]
-gproj <abs.gproj>
-gprojConfig <PLATFORM>
-ductLaunchId=<token>
-wbModule=ResourceManager
-builddata <PLATFORM> <fresh-output-dir> <AddonName>
```

The exe exits when the build completes. `resourceDatabase.rdb` is written into
the profile on project init even for validation runs (it is a cache, not build
evidence) — a harness that cares about clean state removes it afterward.

## 4. Project switching = relaunch [LIVE]

There is no runtime project switch on any surface:

- `OpenResource` on a `.gproj` returns `{"Opened": false}`. [LIVE]
- The Workbench's own `enfusion://` protocol registration is a **full command
  line** with `-addonsDir` and `-gproj` baked in, ending `-uri="%1"` — i.e.
  the product itself switches projects by starting a new process. [LIVE, read
  from `HKCU\Software\Classes\enfusion\shell\open\command`]

Library consequence: model "switch project" as kill + respawn with a different
`-gproj`, then re-run the readiness sequence.

## 5. Process supervision notes [LIVE]

- Process name to watch/kill: `ArmaReforgerWorkbenchSteamDiag.exe`.
- A second concurrent instance boots fully (own log dir, own project load) and
  does not conflict fatally — but only one instance can own port 5775, so the
  callers must not assume the instance they spawned is the one answering. Managed
  launches now refuse to spawn when the configured endpoint is already open;
  use a distinct `NetAPI_Port` per instance
  ([HOST_STATE.md](../../enfusion-workbench-client/docs/HOST_STATE.md))
  when deliberate concurrency is required.
- Steam relationship: the exe prints Steam init lines even when spawned
  directly; no Steam-side launch wrapper was needed. [LIVE]

This crate performs that endpoint preflight, adds the launch-ID
argument, and proves the managed endpoints before its `run_held` returns.
`enfusion-workbench-client`'s `Readiness::wait` takes the held run and reads
its process
state before every NET API probe, so a crash or clean early exit is reported
directly instead of becoming a readiness timeout. This crate's finite
headless jobs are the path that claims no NET API endpoint.

### Identifying *your* instance via a launch-ID arg [PRIOR-VERIFIED]

Recorded automation solved "which of several Workbench processes is the one I
launched" without relying on PID alone: it passed a **custom, unique**
argument and then matched on it. Two independently useful facts fall out:

1. **The engine echoes its full argv to the log** (`ENGINE : CLI Params: …`,
   confirmed [LIVE] this pass), and it tolerates unknown `-xxx`/`-xxx=value`
   tokens rather than rejecting them.
2. So passing e.g. `-ductLaunchId=<uuid>` and then scanning the
   new run's log-directory `.log` files for that exact string
   deterministically identifies the process you started — surviving PID
   reuse, and working even when several instances share a profile.

The recorded implementation combined this with exact PID + executable path + process
creation-time for a four-factor identity. For this doc set's consumers, the
token-in-log
scan alone is a cheap, robust upgrade over "newest log dir" when more than
one Workbench may be running.

Caution on the creation-time factor: a terminated process's kernel object,
and therefore its reported creation time, persists for as long as any handle
to it stays open, so pid + creation-time alone can still match an
already-exited process. See
[`HOST_STATE.md`](../../enfusion-workbench-client/docs/HOST_STATE.md) §5 — verify
exit status before trusting the match, not after.

## 6. Quarantined prior-session claims [PRIOR — re-verify before relying]

Carried over because they are operationally important, but **not re-verified
in this pass**:

- Missing transitive `-addonsDir` roots (e.g. the Workshop download dir
  `…\My Games\ArmaReforger\addons`) reportedly cause silent cascade failures:
  the process boots healthy while the project never loads, diagnosable via
  `GetLoadedProjects` and `ENGINE (E): Addon '<X>' dependency '<GUID>' can't
  be added` log lines.
- The Workbench creates the `-profile` directory itself if absent.

## 7. A second parameter category: script-consumed params [SRC]

The flags above are parsed by the **engine/Workbench application**. There is a
distinct, larger set of startup parameters read by **Enforce Script** at
runtime via two proto functions (`EnfusionScriptAPI/Core/generated/System/System.c`):

```c
static proto bool GetCLIParam(string param, out string val);  // -param <val>
static proto bool IsCLIParam(string paramName);               // -param present?
```

The engine doesn't interpret these. It exposes the raw command line to
script. **This is also the mechanism behind the wiki's "arguments after
`-plugin`/`-wbModule` are the module's own"**: a plugin reads its custom args
with `GetCLIParam`.

**Discovery method** (exhaustive, on-disk): grep the shipped script sources —

```bash
grep -rhoE '(Get|Is)CLIParam\("[a-zA-Z0-9_-]+"' <unpacked scripts> --include='*.c'
```

Every name so found is a real, script-honored `-param`. Most are game-runtime
(`config`, `world`, `autoreload`, `autoshutdown`, `autodeployFaction`/`tdmf`,
`autodeployLoadout`/`tdml`, `playerLimits`, `logVoting`, `keepSessionSave`,
`enableNightGrain`, `clientVehicles`) — out of scope for Workbench authoring —
but a few are **dev/editor/Workbench-relevant**:

| Param | Read by | Relevance |
|---|---|---|
| `-editorDoNotPauseOnOpen` | `SCR_PauseGameTimeEditorComponent` (dev builds) | keep game time running when the editor opens |
| `-CharacterDebugUI` | `SCR_CharacterControllerComponent` | enable a character debug overlay |
| `-listScenarios` | `game.c` | enumerate scenarios at startup |
| `-logPlayerDamage`, `-logVoting`, `-verbose` | various | extra diagnostic logging |
| `-autotest-output-dir <dir>` | `AutotestGrid`, `Screenshot_Autotest`, `MotionComponent` | **a built-in autotest/screenshot harness** — its own capture path, separate from the observer add-on; worth a look if headless capture matters |

Because these are read from *loaded script*, the exact set depends on the
loaded addons — a project's own scripts can define more. The grep above is the
way to re-enumerate for any given project.

> [!WARNING]
> Deprecated preliminary survey retained for its predecessor evidence. The
> live-qualified game-client and dedicated-server sections that follow are
> authoritative where the two accounts differ.

## 8. Game client and dedicated server launch surface

[LIVE] Duct's script console loads `DuctScriptConsole` from the private
profile with `-addons`. On first use the engine warns about the missing
helper cache and builds it. With `-VMErrorMode log_only`, exceptions appear
in `script.log` and later calls still run. A loopback client missing the
server's helper fails the add-on checksum. With matching add-ons, the client
observed the server's time-of-day change.

Executable roles for both binaries are typed values (`GameBinary`,
`ServerBinary`) resolved by `enfusion_logistics::Installation`; see that
crate's [DESIGN.md](../DESIGN.md). This section
covers only their launch arguments.

### 8a. Game client modes [PRIOR-VERIFIED]

Three different things, not variations of one flag — do not treat them as
interchangeable:

| Flag | What it does |
|---|---|
| `-world <resourceRef>` | Standalone local world, no replication. Emitted for `client` mode below. |
| `-server <resourceRef>` | Listen server: hosts and plays in one process. Emitted for `listenServer` mode below. |
| `-client <ip:port>` | [LIVE] Starts a replication client for the specified server. |

Baseline argv, promoted in the predecessor project from what it calls "the
repository's already accepted CLI mapping"
(`reforger-forge-mcp/src/observer/launch-policy.ts`,
`src/launch/game-runtime-arguments.ts`):

```
-noSplash
-noThrow
-disableCrashReporter
<-server|-world>  <worldResourceRef>
-addonsDir <roots>
-addons <targetAddonGuid>
...extra
```

- No `-scenarioId`. It is a server-config JSON field (Bohemia's *Arma
  Reforger: Server Config* wiki page), not a documented CLI argument.
- Only the target project's own add-on GUID goes on `-addons` at startup;
  transitive dependencies resolve through `-addonsDir` roots, the same
  division of labor as the Workbench (§3, "Addons & profile").
- **Evidence.** `reforger-forge-mcp`'s commit 7, "owned game launch
  composite" — the tool that builds this exact argv and spawns it — is
  recorded as **implementation complete, live validated, 2026-08-05**:
  "Fresh-root listen-server and client cycles proved capture, restoration,
  exact-owned stop, cleanup, and final process vacancy"
  (`docs/plans/2026-08-04-launch-ergonomics/README.md`). That run exercised
  both `-world` and `-server` end to end against a real installed game
  client. Commit 5, which owns the mapping itself, is recorded as
  *non-live validated* on its own — treat the mapping as proven by the
  composite that consumed it live, not by its own commit.
- [LIVE] `-client <IP>:<port>` joined a dedicated server on loopback and a
  listen server on the same PC's LAN address. Existing players appeared
  before `GAME` and the joining player after it.
  A duplicate identity caused `Client event Disconnected` just after `GAME`.
  The dedicated checkout's `-noBackend` logged a possible unauthorized
  client and assigned a zero backend identity. This verifies local replication only.
- [LIVE] A hosted server timed out authenticating `-client`. On the interactive desktop,
  `ArmaReforger_BE.exe` with the local `DuctJoin` menu project authenticated
  through Direct Join. The project consumes `-ductJoin IP:PORT` once.
  The client logged player creation before `GAME` and controller initialization after it.

### 8b. Reserved arguments for a caller-facing composite [PRIOR-VERIFIED]

A tool that accepts caller-supplied extra arguments alongside a derived argv
must not let a caller override what the composite itself owns. The
predecessor's reserved set (`launch-policy.ts`,
`COMPOSITE_RESERVED_ARGUMENTS`), matched case-insensitively in both split
and `-flag=value` form:

```
-profile  -logsDir  -addonsDir  -addons  -addonDownloadDir
-world  -server  -client  -config  -worldSystemsConfig
-forceUpdate  -noFocus  -noSplash  -noThrow  -disableCrashReporter
-window  -screenWidth  -screenHeight
```

Plus every prefix of that project's own owner-token argument
(`-reforgerForgeOwnerToken`, its equivalent of this doc's `-ductLaunchId`
technique, §5) — a duct-tale composite would reserve its own equivalent
token name, not this literal string.

### 8c. Dedicated server flags [LIVE]

Proven in this repo. `enfusion-logistics`'s Workshop acquisition path spawns
the real dedicated-server binary with:

```
-config <path-to-throwaway-server.json>
-profile <scratch-profile-dir>
-addonDownloadDir <download-dir>
-maxFPS 30
-noThrow
-disableCrashReporter
```

— `Command::creation_flags(CREATE_NO_WINDOW)` (`0x0800_0000`) on Windows, no
stdin, captured stdout/stderr, and a `ChildGuard` RAII wrapper that kills and
reaps the child on every exit path including `Drop`
(`src/addons/workshop/acquisition/run.rs`, `Downloader::acquire`).

Live-verified 2026-08-12, 9.2 s, against a Steam-resolved server binary end
to end: process spawned, `data.pak` (17,433,387 bytes) plus
`ServerData.json` arrived, the ownership guard reaped the child, no
`ArmaReforgerServer` process remained afterward
(`docs/SERVER_DOWNLOADER.md`).

**Scope of what this proves.** The recipe is proven for *acquisition only* —
a throwaway single-player config built solely to make the server download
mods, torn down the moment `"Required addons are ready to use."` appears in
its stdout. It does **not** prove a held-open hosting session: a real
`scenarioId`, a real `maxPlayers`, a readiness signal other than the
download marker, or any lifecycle beyond "kill unconditionally when
acquisition ends" are all unproven. It does confirm one structural fact
useful either way: `-config` is never combined with an `-addons` argument —
mods travel entirely inside the JSON `mods` array.

The acquisition feature's live-proven `ServerConfig` uses
`bindAddress`/`bindPort`/`publicAddress`/`publicPort`. Trust that shape,
since it is the one actually exercised.

### 8d. Dedicated server project flags [LIVE]

- `-gproj <dev.gproj> -addons <GUID> -addonsDir <roots> -server
  <world.ent>` loads an unpublished checkout and runs its scripts.
- With `-config`, the server loads the `-gproj` project, then reloads
  with only the config's mod list after `Required addons are ready to
  use.`, dropping the checkout. The config route cannot run unpublished
  content.
- `-noBackend` also turns off the engine's REST API: `Backend Services
  are disabled.`, then `[RestApi] Context Request "…" - Failed!` when a
  script asks for a context.
- With backend services on, the server registers with Bohemia's backend
  (`Server registered with address: …` and a direct-join code). A config
  with `visible: false` keeps it off the public list; whether a `-server`
  launch is listed is untested.

### 8e. What neither source answers

- **Readiness for a held-open game or listen-server process.** The
  acquisition recipe's readiness signal — a log marker meaning "downloads
  satisfied, now exit" — does not generalize to "now hosting and
  render-ready." The Workbench has `IsWorkbenchRunning`/`ScriptsCompiled`
  (§2); nothing equivalent is recorded here for the game engine.
- **Steam re-exec on the game client.** §5 confirms the *Workbench* prints
  Steam init lines and needs no launch wrapper when spawned directly.
  Whether the *game client* behaves the same, or re-execs itself through
  Steam — which would break pid ownership and any stop verb built on it —
  is unverified by either source above and is the highest-risk open
  question for a supervised game launch.
## 8. Game client launch surface [LIVE]

Live pass, 2026-08-12, against the base-game install
(`ArmaReforgerSteamDiag.exe`, Steam app 1874880). Everything below was learned
by running it. **Scope: game client only.** The dedicated server
(`ArmaReforgerServerDiag.exe`, a separate Steam app, 1874900) is a different
exe with its own recipe — treat anything in §8 as unverified for the server
unless stated otherwise, and see **§9** for what has been confirmed on the
server itself.

### 8.1 Verified working launch recipe [LIVE]

```
ArmaReforgerSteamDiag.exe
  (working directory = the install dir, e.g.
   "D:\SteamLibrary\steamapps\common\Arma Reforger")
  -noSplash
  -noThrow
  -disableCrashReporter
  -addons 58D0FB3206B6F859
```

Reached `DEFAULT : Entered main menu.` in ~4.5 s (measured: process start
16:54:41.259, menu line 16:54:45.813).

- **No `-addonsDir` needed.** The engine always searches `./addons` relative
  to the working directory plus the profile's own `addons` dir (confirmed by
  the log's own `Addon dirs:` echo). Setting the working directory to the
  install dir and omitting `-addonsDir` entirely is simpler and avoids the
  quoting hazard below.
- `-addons 58D0FB3206B6F859` is the base game's own content addon GUID
  (`addons/data/ArmaReforger.gproj`); its dependency `core`
  (`5614BBCCBB55ED1C`, `addons/core/core.gproj`) is resolved automatically
  from the same `./addons` root — no separate `-addons` entry needed for it.
- **Two failed attempts got here first**, both instructive:
  - Launching with no addon/world args at all dies in 5–10 s with
    `ENGINE (E): Game addon '<GUID>' not found` — the game client does not
    default to any base-game content on its own; something must be passed.
  - Passing `-addonsDir "D:\SteamLibrary\steamapps\common\Arma Reforger\addons"`
    through PowerShell's `Start-Process -ArgumentList` **silently truncated
    at the space** in "Arma Reforger" — no error, just a mangled path
    (`D:\SteamLibrary\steamapps\common\Arma`) and a confusing
    `Game addon '<GUID>' not found` that looks identical to a genuinely
    missing addon. See §8.8.

### 8.2 Process identity and Steam coupling [LIVE]

Spawned `ArmaReforgerSteamDiag.exe` directly at its real path — not through
Steam's launcher UI, not a `steam://run/` URI:

- The pid returned at spawn time stayed the real game process for 60+ s:
  same image name, window title `Arma Reforger`, clean boot through script
  compilation to `Entered main menu.`. No pid handoff, no wrapper process.
- Steam's only reaction was spawning its own `gameoverlayui64.exe` — the
  standard overlay-injection helper any Steam game gets — as a **sibling**
  process, never owning or wrapping the game pid.
- **Stop verb needs two phases.** `CloseMainWindow()` (`WM_CLOSE`) was
  accepted (returned `true`) but did not exit the process within 12 s from
  the main menu. `TerminateProcess` (`Stop-Process -Force`) killed it
  immediately and cleanly — nothing orphaned, no lingering process, no crash
  reporter. A stop implementation needs a graceful-timeout-then-force shape,
  the same one already used for the Workbench.

### 8.3 Readiness signal and log location [LIVE]

- `DEFAULT : Entered main menu.` fired reliably in `console.log` on every
  successful default-path boot this pass, consistently ~4 s after process
  start. A loaded mission is slower and has its own, stronger signal — see
  §8.5.
- Logs land under the game's own profile dir, one fresh timestamped
  directory per launch (`logs_<yyyy-MM-dd>_<HH-mm-ss>/console.log` +
  `error.log`), **not** the Workbench profile layout §1's readiness sequence
  assumes.
- **OneDrive Known Folder gotcha.** On this dev machine, Documents is
  OneDrive-redirected: the profile resolves to
  `C:\Users\<user>\OneDrive\Documents\My Games\ArmaReforger\`, not
  `%userprofile%\Documents\...`. Any log-directory or profile-path
  resolution needs the actual Known Folder API, not a hardcoded join —
  this is a realistic condition on real user machines, not a quirk of this
  box alone.

### 8.4 Launch-ID / unknown-token tolerance [LIVE]

§5's launch-ID technique was previously `[LIVE]` for the Workbench only. Now
confirmed for the game client too: launched with `-ductLaunchId=<uuid>` and a
deliberately made-up `-ductBogusUnknownFlag123` appended to the §8.1 recipe.
Both were accepted with no parse error and no early exit; boot proceeded
identically through to `Entered main menu.`, and both tokens echoed verbatim
in the `CLI Params:` line — confirming the engine tolerates unknown
`-xxx`/`-xxx=value` tokens here exactly as it does for the Workbench.

One wrinkle: the echo **normalizes `-flag=value` to `-flag value`** (space,
not `=`). `-ductLaunchId=d65a09b7-...` came back as
`-ductLaunchId d65a09b7-...`. Any log-scraping regex for the launch-id must
accept either separator.

### 8.5 `-world` target: accepted shapes and outcome parsing [LIVE]

`-world` is wiki-documented and script-resolved like everything in §7, not
app-layer parsed. Six live launches pinned down its actual behavior.

**Accepted input shapes** — all four loaded without error, so validation
should not gate on GUID-prefix-vs-not or `.conf`-vs-`.ent`:

| Form | Example |
|---|---|
| GUID-prefixed mission `.conf` | `{ECC61978EDCC2B5A}Missions/23_Campaign.conf` |
| bare relative mission `.conf` | `Missions/23_Campaign.conf` — the engine resolves this to the full GUID form itself; confirmed via the `SaveGameManager` log line echoing the GUID form back even though a bare path was passed in |
| GUID-prefixed world `.ent` | `{077CF7C916637442}worlds/MainMenuWorld/MainMenuWorld.ent` |
| bare relative world `.ent` | `worlds/MP/CTI_Campaign_Eden.ent` |

**Dedicated missions [LIVE].** The server config schema requires
`scenarioId` to start with the mission resource's own braced GUID.
A bare path fails schema validation. An unrelated GUID can pass validation
and still fail to load the mission header after add-on preparation.
For a local dedicated start, auto-selection reads the sole mission's
`.conf.meta` and checks that its `Name` identifies that mission.
Clients can auto-select a bare path. Published scenarios require an
explicit reference.

**Recommended accepted-input enum is narrower than what the engine actually
accepts.** A caller-supplied arbitrary `.ent` world path works (both forms
above), but pointing at a gamemode-less world produces the exact same
observable result (`Entered main menu.`) as explicitly requesting the main
menu — pure redundancy for "test a mission/mod," and a footgun (a mistyped
mission path silently "succeeds" at the menu instead of erroring). The
recommended shape:

```rust
enum LaunchTarget {
    /// {GUID}Missions/Name.conf or Missions/Name.conf
    Mission { path: String },
    /// Explicit request to boot to the main menu. Resolves internally to the
    /// known MainMenuWorld resource — never a caller-supplied .ent path.
    Menu,
}
```

**Outcome enum**, parsed from the log after launch — four buckets, every
line below is a real line seen this pass, not a guess:

```rust
enum LaunchOutcome {
    /// [SaveGameManager] Starting new playthrough...for mission '<path>'
    /// -> GetResourceObject @"...GameMode_*.et"
    /// -> SCR_BaseGameMode::OnGameStateChanged = GAME
    /// Expected for LaunchTarget::Mission. Full readiness took ~15 s
    /// (measured: CLI echo at 17:13:43.156, OnGameStateChanged at
    /// 17:13:58.332) — noticeably slower than a menu boot; timeout budgets
    /// need separate defaults per LaunchTarget variant.
    MissionLoaded,
    /// Entities load '<path>'
    /// -> (W): No GameMode present in the world, using fallback logic!
    /// -> Entered main menu.
    /// Expected for LaunchTarget::Menu. An anomaly (not an error) if it
    /// shows up after a Mission target instead — means the mission's own
    /// world file has no gamemode wired, a real content bug worth
    /// surfacing distinctly.
    WorldLoadedNoGameMode,
    /// ENGINE (E): Unable to set world file to '<path>'. File not found!
    /// -> ENGINE (E): Unable to initialize the game
    /// -> ENGINE : Game destroyed.
    /// Process exits. Resource-leak spam follows in the log (harmless,
    /// just UI textures never released) — do not mistake it for a second
    /// finding.
    WorldNotFound,
    /// ENGINE (E): Game addon '<GUID>' not found
    /// -> ENGINE (E): Cannot initialize game project settings!
    /// -> ENGINE (E): Unable to initialize Enfusion
    /// -> ENGINE : Game destroyed.
    /// Process exits. Kept distinct from WorldNotFound because the line
    /// names which input was actually bad (addon/project resolution vs.
    /// the world target) — collapsing them throws that away.
    AddonMissingFatal,
}
```

### 8.6 Recurring baseline noise in `(E)`-tagged lines [LIVE]

Every clean, successful run this pass — menu boot and mission load alike —
logged `(E)`-tagged lines that are **not** symptoms of anything:

- `GUI (E): Unknown class 'SCR_WidgetExportRuleRoot' at offset ...`
- `SCRIPT (E): Can't instantiate class 'SCR_FilterCategory', constructor is not public`
- `ENTITY (E): GenericEntity component Hierarchy cannot be combined with component Hierarchy` (repeats a dozen+ times on a mission load)
- `PATHFINDING(E): Incorrect tile position calculated for idx: <...>` (repeats on a mission load)

A triage engine that matches bare `(E):` as a generic error/crash signal
will false-positive on every single run. Any signature table for this exe
needs to match specific needles (as §8.5's outcome enum does), never the
bare severity tag.

### 8.7 Log-triage signature gaps for a `crash_logs`-style feature [LIVE]

Checked `workbench_client_enfusion::host::triage_log`'s existing signature
table against this pass's real game-client logs:

- `CliParams`, `WorldLoaded` (`Entities load '`), and `ScriptError`
  (`SCRIPT    (E):`) fire correctly, unchanged.
- `AddonDependencyFailure` (needle `can't be added`) does **not** match —
  the game client's actual fatal addon sequence is the three-line
  `AddonMissingFatal` shape in §8.5, none of which contains that needle.
- No signature exists yet for `Entered main menu.` (readiness) or for
  `WorldNotFound` (§8.5) — both are new needles, not present in the current
  table at all.
- **Still open:** distinguishing "crashed" from "we just stopped it" can't
  be read from log shape alone — a clean stop and a force-kill both leave
  the log mid-line with no closing marker.
- [LIVE] A crashed game client starts `CrashReporter.exe` as its child, as
  the Workbench does, and `-disableCrashReporter` does not stop it. An MCP
  join client launched with the flag crashed with `0xC0000005` on
  2026-12-18 and left its reporter running on the hidden station. On
  2026-12-19 a hidden standalone client did the same when the default
  300-second freeze check crashed it (`0xC0000005`).

### 8.8 Implementation hazards observed while testing [LIVE]

- **Argv-as-string is the actual bug, not PowerShell specifically.** Every
  truncation this pass traced back to building a single interpolated
  command-line string and letting something else (PowerShell's
  `-ArgumentList` array-to-string join, in this case) re-split it on
  whitespace — silently, no error, just a wrong path. The install dir being
  literally `Arma Reforger` (a space) makes this a near-certainty, not an
  edge case. Any real implementation should build argv as a proper
  array/vector passed straight to process creation, never as a single
  interpolated string.
- **OneDrive Known Folder redirection** — see §8.3. Applies to profile
  resolution, log-directory discovery, and any future `-profile` handling.

## 9. Dedicated server launch surface [LIVE]

`ArmaReforgerServerDiag.exe`, Steam app 1874900, engine build 190965. Two
independent live passes: **2026-08-10** (Workshop acquisition, recorded in
`docs/SERVER_DOWNLOADER.md`) and **2026-08-12** (this
section's argv/attribution probe).

### 9.1 Dedicated hosting [LIVE]

On Windows Server 2025, `dedicated --server` also accepts the retail
`ArmaReforgerServer.exe` from Steam build 26634883. With published packages,
`--battleye` and `--keep-running`, an unlisted host accepted an authenticated
retail Direct Join. The launcher stopped the retained server by PID.

For a local checkout, use the server executable with
`-server {resourceGUID}Missions/Name.conf -addons <projectGUID>`,
the plan's `-addonsDir`, `-createDB`, `-profile`, `-noBackend` and
`-addr 127.0.0.1:<port>`. The Windows server binds the requested UDP
endpoint. With only `-bindIP` and `-bindPort` it listened on
`0.0.0.0:2001`. A config reload drops unpublished projects even when
the offline config lists them. Online verification rejects their IDs.

Check the launch's `console.log`. Add-on preparation can precede a
mission-header failure. The usual hosting signal is
`SCR_BaseGameMode::OnGameStateChanged = GAME`. Mil Slop Everon validates
its arenas after that transition. Wait for `MS_HOST event=started worldId=everon`.
`MS_HOST event=configuration_failed` closes the server. Windows stdout
omits errors written to stderr.

Workshop configuration:

```
ArmaReforgerServerDiag.exe
  (working directory = the server install dir, e.g.
   "D:\SteamLibrary\steamapps\common\Arma Reforger Server")
  -config <abs.json>
  -profile <ROOT>
  -addonDownloadDir <dir>
  -maxFPS 30
  -noThrow
  -disableCrashReporter
```

- **Working directory is mandatory, same as the game client (§8.1).**
  Independently confirmed on both passes: base projects resolve from
  `./addons`, and an unrelated caller directory fails startup with base
  add-on `58D0FB3206B6F859` missing. This is now verified on two different
  exes, so treat it as an engine-wide rule, not a client quirk.
- **`-config` and `-addons` are mutually exclusive.** Configured sessions
  select mods through `game.mods[]`.
- Config shape that works is in `SERVER_DOWNLOADER.md`; loopback bind with
  `visible: false` keeps a probe run off the public server list.
- Force-terminate is clean: no orphan, no `CrashReporter.exe`. [LIVE both
  passes]

### 9.2 Argv echo and launch-ID attribution [LIVE 2026-08-12]

The §5/§8.4 launch-ID technique works on the server **unchanged**:

- `ENGINE : CLI Params: …` is echoed at engine init, into **both** captured
  stdout and the on-disk `console.log`.
- `-ductLaunchId=<uuid>` is accepted and echoed, and — exactly as for the
  game client (§8.4) — **the echo normalizes `-flag=value` to `-flag value`**.
  Any log-scraping regex must accept either separator.
- Unknown tokens are tolerated: `-ductBogusUnknownFlag123` produced no parse
  error and no early exit, and echoed verbatim.

### 9.3 Log location and profile layout [LIVE 2026-08-12]

`-profile <ROOT>` causes the server to create **both** of:

```
<ROOT>\profile\                      # the profile proper
<ROOT>\logs\logs_<yyyy-MM-dd>_<HH-mm-ss>\
    console.log  error.log  script.log  .backend
```

This is the same parent-sibling relationship as the game client's default
profile (`My Games\ArmaReforger\{profile,logs}`, §8.3), so
`launch::runtime::supervise` resolves it with no change — its existing two-branch probe
(`dir/logs`, then `dir.parent()/logs`) covers being handed either level.

**Consequence:** the client's whole attribution path — enumerate profile
session logs, parse `CLI Params:`, match `-ductLaunchId`, classify the
outcome — generalizes to the dedicated server without a separate
stdout-only code path, and a server process someone else started is still
observable through its `console.log`.

### 9.4 Locating a *foreign* server's log [LIVE 2026-08-12]

The client has a fixed default profile, so a foreign client's log is always
findable. The server's profile root is caller-chosen and mandatory, so a
server this process did not launch can only be traced by recovering its
`-profile` value from the running process's command line.

**The full chain was verified end to end this pass**: foreign pid →
command line → extracted `-profile` root → `<root>/logs/logs_<ts>/console.log`
→ `CLI Params:`. So the approach works; the question is only what it costs.

**Cost, and why it is deferred.** Reading another process's command line has
no cheap Rust route:

- **WMI** (`Win32_Process.CommandLine`) is what the live probe used. From a
  library this means COM, and a WMI crate is a heavier dependency than the
  thing it would buy.
- **Native** means a cross-process PEB walk: `OpenProcess` with
  `PROCESS_QUERY_INFORMATION | PROCESS_VM_READ`, `NtQueryInformationProcess`
  for the PEB address, then chained `ReadProcessMemory` calls through
  `PEB` → `RTL_USER_PROCESS_PARAMETERS` → the command-line `UNICODE_STRING`.
  Confirmed available in `windows-sys` 0.61 (`NtQueryInformationProcess` under
  `Wdk_System_Threading`, `ReadProcessMemory` under
  `Win32_System_Diagnostics_Debug`, both structs under
  `Win32_System_Threading`) — two added features, no new crate.

Neither is warranted yet. `src/launch/runtime/host.rs` currently reads only the process table
and the TCP listener table; adding cross-process memory reads is a real
escalation in invasiveness, it is a shape antivirus heuristics flag, and it
buys visibility into exactly one case — a dedicated server someone else
started. Status enumeration should instead report that case as pid + image
kind with unknown attribution, the same graceful degradation already used
for ambiguous game clients. This section exists so the next reader knows the
route is viable and costed, not unexplored.

### 9.5 Linux server [LIVE]

Steam's Linux depot of app 1874900 installs `ArmaReforgerServer` (release)
and `ArmaReforgerServerDiag`, without an extension, beside `addons`,
`battleye`, and a `CrashReporter` binary. Both builds launch, log, and stop
the same way and are launch-qualified on Linux; hosting runs the release
build. The release build renames its main thread `enfMain`, so a
process-name search misses it; match the command line instead.

- **Working directory and `-profile` layout are §9.1 and §9.3 unchanged.**
  Base projects resolve from `./addons`; `-profile <ROOT>` creates
  `<ROOT>/profile/`, `<ROOT>/logs/logs_<yyyy-MM-dd>_<HH-mm-ss>/console.log`,
  and `<ROOT>/addons/saves`. The §9.2 `CLI Params:` echo lands in
  `console.log`, so launch-id attribution finds the run's log.
- **Captured output is not a readiness source.** Standard output is
  block-buffered in 4 KiB blocks when it is not a terminal, and part of the
  log, script warnings among it, goes to standard error instead.
  `console.log` carries every line as it is logged, `-logStats` lines
  included, so readiness and anything that watches the player count read it.
- **SIGTERM is a clean stop.** The server saves (`[PERSISTENCE] Save
  (SHUTDOWN)`), finishes replication, logs `Game destroyed.`, and exits 0,
  noticeably later while the world is still loading than once it has
  settled.
- **The installation is never written to**, so one read-only install serves
  any number of profiles and containers.
- **The hosting configuration is accepted:** `bindAddress` `0.0.0.0` with a
  fixed port, no `publicAddress` (the backend detects it), `battlEye` true
  (the server loads `battleye/BEServer_x64.so`), and `admins` holding
  identity IDs or 64-bit Steam IDs reach "Required addons are ready to use."
- **An acquired folder as the only `-addonsDir` root**, with every add-on
  listed in `mods` at its installed revision, completes add-on preparation with
  no `Addon Download started` line. A packaged Workshop `.gproj` lists all
  its dependencies on one line.
- **A GUID the Workshop does not know is refused:** `Addon <GUID> - Addon
  was not found on workshop.`, then `1 addons are not downloadable! Cannot
  start until they are removed from server config.`, then `Unable to
  initialize the game`.
- **The backend needs a CA certificate store.** Without one, curl reports
  `Problem with the SSL CA cert`, the server logs `Backend did not finish
  initializing in time.`, and it stays up without ever reaching the ready
  marker.
- **`-logStats <ms>` prints `FPS: …, Player: N, …` at that interval**, once
  the world has loaded; `-maxFPS` caps the reported rate.
- **In a container** with the launcher as entrypoint, `--init`, and
  `--network host`, `docker stop` reaches the server as SIGTERM through
  the launcher and the container exits 0.

## Sources surveyed for this doc

So the next reader knows what's already been surveyed, and what hasn't:

| Source | Yield |
|---|---|
| Live Workbench (this pass) | `[LIVE]` rows: the working recipe, readiness, `-exitAfterInit`, `-uri` |
| Bohemia community wiki, *Arma Reforger: Startup Parameters* | `[WIKI]` rows — authoritative intent for nearly every flag |
| `reforger-forge-mcp` git history (`docs/workbench-check-characterization.md`, `launch-plan.ts`, `runner.ts`) | `[PRIOR-VERIFIED]` — real WB 1.7.0.54 validate/build runs, exit codes, the launch-ID technique |
| Enfusion script sources (`System.GetCLIParam`/`IsCLIParam`) | §7 — the script-consumed parameter category |
| Arma Reforger **Tools** install (`Docs/`, `Readme.txt`) | Nothing new — just redirect URLs to the same community wiki and the `BohemiaInteractive/Arma-Reforger-Samples` GitHub repo |
| `src/addons/workshop/acquisition/run.rs`, `docs/SERVER_DOWNLOADER.md` (this repo) | §8c — the dedicated-server acquisition argv, `[LIVE]` 2026-08-12 against a real Steam-resolved install. |
| `reforger-forge-mcp/docs/plans/2026-08-04-launch-ergonomics/`, `src/observer/launch-policy.ts` (predecessor project, present on disk beside this repo) | §8a-8b — the game client `-world`/`-server` mapping and the composite-reserved argument set, `[PRIOR-VERIFIED]` via a commit recorded live validated 2026-08-05. |
| Live game client (2026-08-12, this pass) | §8 — the working recipe, Steam coupling, readiness, launch-ID tolerance, and the full `-world` accepted-shape/outcome-parsing characterization. |
| Live dedicated server (2026-08-10 acquisition pass; 2026-08-12 argv pass) | §9 — the working invocation, the mandatory working directory, `-config`/`-addons` exclusivity, `CLI Params:` echo, `-ductLaunchId` tolerance, and the `<ROOT>\{profile,logs}` layout. Cross-reference: `docs/SERVER_DOWNLOADER.md`. |

**Key structural takeaway.** The **engine** (game, server, and the module jobs
inside the Workbench) matches the raw command line against whatever string a
`GetCLIParam`/`IsCLIParam` caller passes — an open set, enumerable only from
the callers (§7 grep) or the wiki. The live sections show that this open set
is still characterizable behaviorally by running the executable and reading
what its log echoes back.

**Not yet surveyed** (lower-yield candidates): the `Arma-Reforger-Samples` GitHub
repo (may have launch/build scripts with real flag usage), and the live
`-help`/`-?` output of the exe itself (untested — may open a window).
