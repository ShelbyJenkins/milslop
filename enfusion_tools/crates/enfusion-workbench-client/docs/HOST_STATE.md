# Host-State Surface — registry, files, logs

Everything the library can read or write on the machine without talking to a
socket. Evidence tags: see [README.md](README.md).

Ownership note (2026-08-16): the code acting on §3 and §5 lives in
`enfusion-logistics` — its `log` module implements the signature table,
session enumeration, and crash-artifact preservation, and its `host` and
`process` modules implement everything in §5, as the workspace's single
owner of process, port, and log-signal truth. The observations below
remain this surface's evidence record; this crate implements §1, §2, §4,
and §6, and its doctor report consumes the launcher's triage.

## 1. Registry — the settings store [LIVE]

The Workbench is Qt; options live in the registry, per user:

```
HKCU\SOFTWARE\Bohemia Interactive\Arma Reforger Workbench\
  Workbench\
    NetAPI_Enabled = "1"     (REG_SZ; UI: "Enable net API", port range 3500–9000, default 5775)
    NetAPI_Port    = "…"     (absent = 5775)
    LSP_Enabled    = "1"     (UI: "Language Server Protocol"; default port 5776)
    LSP_Port       = "…"
    AutoRebuildScripts = "1"
  <per-module keys>\…        (Script Editor, World Editor, Resource Manager, …)
```

Verified live: writing `LSP_Enabled` before launch brought the LSP up. This
is the library's zero-click path to guarantee both servers are on, and to assign
**distinct ports per instance** when running more than one Workbench.

Another tool on a host left `NetAPI_Port` as a `REG_DWORD`. The client reads
either type. **[UNVERIFIED]** Whether Workbench honors a `REG_DWORD` port.

`QtVersion = 6.8.3` sits at the key root — a cheap installed-build probe.

The `enfusion://` protocol handler also lives in HKCU — see
[URI_SCHEME.md](URI_SCHEME.md).

## 2. Profile directory [LIVE]

Default (no `-profile` flag):
`%USERPROFILE%\…\Documents\My Games\ArmaReforgerWorkbench\profile\`

Observed contents worth knowing:

| Entry | Use to the library |
|---|---|
| `wbSettingsDump.ini` | **effective settings dump written at startup** (`[Workbench] NetAPI_Enabled=1 …`). Read-only diagnostic: confirm what the running instance actually loaded, without registry parsing |
| `resourceDatabase.rdb` | resource DB cache. Its presence ≈ warm start (fast boot); ~0 bytes is a known bad sign [PRIOR] |
| `.projectList_app…_user….conf` | recent-projects state, per Steam app/user |
| `.save/settings/` | engine-side saved settings |
| addon-named dirs (`AggressiveLoitering/`, …) | per-addon profile state |

## 3. Logs [LIVE]

`…\My Games\ArmaReforgerWorkbench\logs\logs_<YYYY-MM-DD_HH-MM-SS>\console.log`

One directory **per process launch** — including short-lived ones, so "newest
dir" is not "the running instance". Match by launch time or by grepping for
the project name.

Log lines callers can key on (all observed live except where noted):

| Pattern | Meaning |
|---|---|
| `ENGINE : CLI Params: <argv>` | exact args the process saw |
| `gproj: '<…>/addons.revisions/<GUID>/<…>/<GUID>/addon.gproj'` | Workshop copy selected by Duct Tale. Its adjacent `ServerData.json` records the loaded revision. |
| `Entities load '$<addon>:worlds/<…>.ent'` | a world finished loading in the World Editor |
| `NETWORK (E): Failed to call not existing Net API function '<name>'` | your `APIFunc` doesn't exist (pairs with client-side timeout) |
| `NETWORK (E): Net API function '<name>' failed. Error code: <msg>` | handler-level failure, message included |
| `Workbench startup took: <n> ms` | application init complete (project load continues after) |
| `Using autosave directory: <temp>/Projects/<id>/autosaves` | autosave location announcement |
| `ENGINE (E): Addon '<X>' dependency '<GUID>' can't be added` [PRIOR] | addon graph failure — project will silently not load |
| `ENGINE (F): Crashed` | the process faulted |
| `ENGINE (E): Application crashed! Generated memory dump: <path>` | same fault, and it names the minidump to keep |
| `CRASH REPORT : Crash reporter started!` | `CrashReporter.exe` is now running as a child and holds the inherited NET API socket |
| `CRASH REPORT : Sending analytical data.` then `CRASH REPORT : Crash Analytics: OK` | the engine sent its crash analytics on its own, before any answer to the reporter's dialog |
| `CRASH REPORT : User canceled Crash Report!` | the reporter was blocking on its own dialog until this point |

A faulted session leaves its evidence in the **`logs_<timestamp>` directory**,
not beside the profile: `console.log`, `crash.log`, `error.log`, `script.log`,
and `ArmaReforgerWorkbenchSteamDiag_<timestamp>.mdmp`. Verified against three
independent crashes (2026-08-07 and two on 2026-08-12). With an absolute
`-logsDir`, the same files are written directly into that directory.

## 4. Temp mirror — `%LOCALAPPDATA%\Temp\Arma Reforger Workbench\` [LIVE]

Per-project working state, persists across sessions:

```
Projects\<ProjectId>\
  lsp\<engine-relative path>.c   ← pak scripts extracted by LSP go-to-definition
  autosaves\                     ← Workbench autosaves
  thumbnails\                    ← asset thumbnails
```

Uses:

- The `lsp/` tree is a **legitimate read channel for pak-only source**: after
  a `definition` call, the target file exists on disk here.
- Directory names under `Projects\` are a record of which projects have ever
  been loaded on this machine (e.g. `DuctWorkbenchHelper` appears
  from prior sessions).
- `autosaves\` is where crash-recovery copies live — surface it in `doctor`
  tooling.

## 5. Ports & processes [LIVE]

- Process: `ArmaReforgerWorkbenchSteamDiag.exe` (Steam appid 1874910 printed
  at spawn).
- `127.0.0.1:5775` NET API, `127.0.0.1:5776` LSP; both refuse connections
  until their server starts during boot — TCP connect success is the first
  readiness gate.
- Two instances race for the fixed ports; only one wins. Assign per-instance
  ports via registry before spawn if concurrency is needed (untested whether
  the second instance falls back or silently runs portless — assume
  portless).
- A managed launch refuses outright when the configured NET API port is
  already occupied, rather than racing or silently attaching — checked before
  spawn.
- A crash spawns `CrashReporter.exe`, which **inherits the NET API listening
  socket** and keeps the port bound after the Workbench is gone. The listener
  table still names the dead Workbench as the owner, so the owning pid a port
  query returns can be one that cannot be killed because it does not exist.
  Resolving a port to its holder therefore has to check whether the owning pid
  is still live, and if it is not, find the child that inherited the handle.
  `-noThrow` does not suppress the reporter. The faulted Workbench stayed in
  the process table for about six seconds. Connections it had accepted
  stayed open until the reporter ended.
- A successful `bind()` is not proof a port is free. Workbench listens on the
  wildcard address, and Windows lets a specific-address bind (e.g.
  `127.0.0.1:5775`) coexist with an existing wildcard one, so a throwaway bind
  probe can report a port free milliseconds after a crash reporter has in fact
  blocked it for good. Only the listener table answers "is this port held".
- Identity matching by pid + creation time alone is unsafe across an exit: a
  terminated process keeps its kernel object — and therefore its reported
  creation time — for as long as any handle to it stays open, so an
  already-exited process can still pass a creation-time identity check.
  Verify exit status before trusting an image/identity match, not after; a
  first implementation of the crash-reporter sweep got this wrong and
  reported an already-dead reporter as having survived.
- `DebugBreakProcess` does not crash or usefully interrupt the Workbench: the
  engine absorbs the injected breakpoint and keeps running indefinitely. Not
  a viable way to force a crash for recovery testing. The
  `crash_recovery_against_live_workbench` test used one raw, deliberately
  invalid `OverrideMeshObjectMaterial` call as a deterministic fault
  injector; it was removed with `tests/live_workbench.rs`, so this
  approach is retained here only as a note for whatever recovery coverage
  replaces it.

## 6. Project files as data [LIVE]

- `.gproj` is readable text: `WorldFile "{GUID}worlds/….ent"` (base game's
  points at `MainMenuWorld`) — the canonical source of "a valid world to
  open", plus `ID`, `GUID`, `Dependencies`, configurations.
- `.meta` sibling files carry `Name "{GUID}relpath"` — the resource's
  canonical name, needed nowhere for scripts/worlds (bare paths work in
  `OpenResource` [LIVE]) but authoritative when disambiguation matters.
- Scripts in this project tree have **no `.meta` files** — script
  registration is not meta-based [LIVE observation in `MilSlopCore`].

## Managed launch settings correction [LIVE]

> Deprecated for managed launches: the registry-write prescription in the
> registry section and the separate `wbSettingsDump.ini` location in the
> profile section are historical observations for default or manual launch
> shapes. They are not the managed-launch settings path.

Every managed launch supplies a generated `-forcesettings` file containing
the allocated NET API port, `NetAPI_Enabled=1`, and
`AutoRebuildScripts=0`. With automatic rebuilds enabled, Workbench reloaded
the world after a script edit, a Git restore and even a timestamp change or
byte-for-byte rewrite of a loaded dependency's script. Disabling automatic
rebuilds prevented all four reloads. Editing, validating and explicitly
reloading scripts in a separate checkout with the same project GUIDs left
the first editor alone.

Workbench rewrites that exact generated file in place with its effective
settings after startup. It does not create a separate
`profile/wbSettingsDump.ini` for this launch shape. Logistics writes the
isolated configuration and returns after its log-side startup proof; it does
not wait for or report the rewrite as process readiness.

Host status reads the process's own `-forcesettings` claim, the current file,
and the listener table to attribute configured endpoints. The Workbench client
composes that evidence with active LSP/NET API checks while establishing
callability. Neither the file rewrite nor listener ownership replaces the
retained child handle as the running/exited authority.
