# Reforger installations, executables, and versions

Evidence level: live-verified on 2026-08-12 against a Windows machine with the
game client, dedicated server, and Tools all installed from Steam.

What Steam actually installs, which executable each app ships, and how a
version is read from it. Companion docs: [ON_DISK.md](ON_DISK.md) for Workshop
add-ons below an installation, [METADATA_API.md](METADATA_API.md) for the
Workshop service, [SERVER_DOWNLOADER.md](SERVER_DOWNLOADER.md) for acquisition
through the dedicated server.

Several entries below are refutations — places this crate's model of the
install layout was wrong and the code was built on it. They are kept because
the wrong model is the reachable guess, not because the run that found it
matters.

Static tests in this crate are the regression net over what is recorded
here. They do not substitute for it.

## 2026-08-12 — executable roles

Machine: Windows 11, Steam library on `D:\SteamLibrary`, game client,
dedicated server, and Tools all installed.

### Refuted: the dedicated server is not part of the game app

**Expected** the dedicated server to be an executable inside the game
app, `1874880`. Both the previous `duct-ops-enfusion` install module and
this crate's `download` module declared it that way from their first
commit.

**Observed** it is a separate Steam app with its own installation
directory:

```
common/Arma Reforger/steam_appid.txt          -> 1874880
common/Arma Reforger Server/steam_appid.txt   -> 1874900
common/Arma Reforger/ArmaReforgerServer*.exe  -> does not exist
common/Arma Reforger Server/ArmaReforgerServerDiag.exe -> exists
```

Three distinct manifests are present: `appmanifest_1874880.acf`,
`appmanifest_1874900.acf`, `appmanifest_1874910.acf`. Corroborated by
Bohemia's server-hosting documentation, which installs the server with
`app_update 1874900` anonymously, with no game ownership required.

**Consequence** the Steam-resolved server path could never succeed. The
crate's acquisition entry point that takes an explicit executable was
unaffected and is what the 2026-08-10 acquisition run in
[SERVER_DOWNLOADER.md](SERVER_DOWNLOADER.md) exercised, which is why the
defect survived a working live acquisition.

### Confirmed: all three roles resolve, with distinct Steam builds

Driven through the three-role binaries report — `examples/binaries.rs`
at the time, `reforger-quartermaster binaries` since the examples were
folded into the command line — and then end to end through
`duct-tale-enfusion doctor`, which reaches the roles through the MCP
singleton:

| Role | App | Steam build | Product version |
|---|---|---|---|
| Game client | 1874880 | 23758462 | 1.7.0.54 |
| Dedicated server | 1874900 | 23728491 | 1.7.0.54 |
| Workbench | 1874910 | 23728520 | 1.7.0.54 |

### Refuted: Steam build IDs are not comparable across roles

**Expected** a build-ID difference between the game and the Workbench to
indicate version skew.

**Observed** build IDs are per-app counters. The three roles above carry
three unrelated build IDs while all three are product version
`1.7.0.54`, and their executables were written on three different dates
as Steam shipped each app separately. Comparing them across roles is
meaningless. The product version is the comparable identifier.

## 2026-08-12 — product versions

### Confirmed: the version is only in the executables

Swept all three installation trees for the string `1.7.0` across every
`.txt`, `.json`, `.cfg`, `.conf`, `.vdf`, `.ini`, and `.xml`. No match.
Checked individually and found nothing: the Steam app manifest, which
carries `buildid`, installed-depot manifest IDs, and `LastUpdated`;
`addons/data/ArmaReforger.gproj` and `addons/core/core.gproj`;
`Readme.txt`; `installscript.vdf`; the `Bohemia Interactive` registry
tree, which holds Workbench UI settings and a Qt version; and the PAK
header, which is `FORM`/`PAC1`/`HEAD`.

It is in the executables' `VS_VERSIONINFO` resource, which is a Windows
convention rather than anything Enfusion-specific. Reading it is a file
read; nothing is executed, verified with no Reforger process running
before or after.

**Corroborated** against the engine's own startup banner, which reports
the same value in both the game and Workbench logs:

```
INIT : Creating game instance(ArmaReforgerScripted), version 1.7.0.54 built 2026-06-14 12:57:43 UTC.
```

So the statically read value is what the engine reports at runtime.

### Refuted: the structured version record is not usable here

**Expected** `VS_FIXEDFILEINFO`, the four-integer record, to be the
version to read, since it is structured and needs no parsing.

**Observed** Bohemia leaves it zeroed on every Reforger executable while
publishing real strings, so reading it returns `0.0.0.0` for exactly the
binaries this workspace cares about. Other vendors populate it, and it
can disagree with the string: `kernel32.dll` reports `10.0.26100.8972`
as a string and `10.0.26100.9168` in the fixed record.

**Consequence** both records are reported, a zeroed fixed record is
reported as absent rather than as `0.0.0.0`, and neither is parsed.
Parsing would fail on real binaries regardless — BattlEye writes
`1, 0, 0, 1` and Valve writes `01.00.00.02`.

### Confirmed: the resource is optional

`battleye/BEService_x64.exe` carries no version resource at all. Reading
it reports absence rather than failing.

## 2026-08-12 — `wb_doctor` through the singleton

Driven with `duct-tale-enfusion doctor` against a host built from this
branch, after confirming no other host held the machine-wide singleton.

```json
"selected_server": {
  "build": {
    "scheme": "steam-app-manifest-v1",
    "value": "appid=1874900;buildid=23728491;depots=1874901:1137834693087579481,1874903:5558725977293484930"
  },
  "executable": "D:\\SteamLibrary\\steamapps\\common\\Arma Reforger Server\\ArmaReforgerServerDiag.exe",
  "install_dir": "D:\\SteamLibrary\\steamapps\\common\\Arma Reforger Server",
  "version": {
    "company_name": "Bohemia Interactive Studio",
    "file_version": "1.7.0.54",
    "product_name": "Arma Reforger",
    "product_version": "1.7.0.54"
  }
}
```

The `selected_server` block could not previously exist, and
`selected_game` previously reported `"server_executable": null` on this
machine despite the server being installed.

### Method note: the machine-wide singleton falsifies results

The first attempt returned the old output shape. The cause was another
worktree's host holding the singleton, which the CLI attached to
silently:

```
PID 14012  ...\worktrees\github-issue-8-implications-d4efea\target\debug\duct-tale-enfusion-host.exe
```

Any live pass driven through a frontend must first confirm which binary
owns the singleton. This is the failure described in issue #4, observed
in ordinary development rather than theorized.

## 2026-08-12 — acquisition through a Steam-resolved server

The path the app-ID refutation above made reachable for the first time.
Run with no `--server` argument, so the dedicated server was located
through `Installation::server()` rather than supplied by the caller —
the exact resolution that had never succeeded.

```
reforger-quartermaster acquire 5AB301290317994A --target <scratch>
```

**Confirmed** in 9.2 seconds against an empty target directory:

- `"process_started": true`, so the download was genuinely driven by a
  spawned dedicated server rather than short-circuited by an existing
  copy.
- `data.pak` arrived at 17,433,387 bytes with `ServerData.json`,
  `addon.gproj`, and both per-file version manifests; the directory
  matches the size of the separately installed copy.
- `arrived` and `installed` both report the add-on at version `1.2.7`;
  `pending` and `inventory_issues` are empty.
- No `ArmaReforgerServer` process remained afterwards, so the ownership
  guard reaped its child.
- The game client's real add-on root was untouched, confirming
  acquisition wrote only below the caller's target.

`game_version` comes back empty in the server-written manifest, which
matches the behavior already recorded in [ON_DISK.md](ON_DISK.md): a
dedicated-server download leaves that field and the dependency list
empty, so neither can be used as a completion signal.

## Remaining

- `wb_connect` against the typed `WorkbenchBinary` launch API and the
  cache-then-refresh path, which needs a real Workbench launch.
