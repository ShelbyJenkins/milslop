# URI Surface — the `enfusion://` protocol

Deep links into Workbench modules. A **launch-time** surface only.
Evidence tags: see [README.md](README.md).

## 1. Registration [LIVE]

The Workbench registers itself as a per-user Windows URL-protocol handler. On
this machine:

```
HKCU\SOFTWARE\Classes\enfusion\shell\open\command =
  "D:\…\ArmaReforgerWorkbenchSteamDiag.exe"
  -addonsDir "D:/…/Arma Reforger/addons"
  -gproj "D:/…/addons/data/ArmaReforger.gproj"
  -uri="%1"
```

Note what this implies: the OS-level handler is **hard-wired to one addon
set and one project**. Clicking an `enfusion://` link always boots the
base-game project unless the registry value is rewritten. A caller that wants
link-driven workflows should rewrite this command to point at its own
launcher.

## 2. Known route [UNVERIFIED]

`enfusion://ScriptEditor/<relpath>.c;<line>` opens a script at a line. The
Script Editor's "Copy File Path" context menu item copies such a link.

## 3. No single-instance forwarding [LIVE]

Tested directly: with a Workbench already running, launching a second process
with `-uri "enfusion://ScriptEditor/…;42"` did a **full second boot** — own
log directory, own project load, still alive minutes later. Nothing was
handed to the running instance.

Consequences for library consumers:

- `enfusion://` is a *cold-start* surface: use it to open a session at a
  file/line.
- For an already-running instance, the equivalents are NET API calls
  (`OpenResource` for files; the helper's `EWC_WbModOpen` then `EWC_ModBind`
  for worlds, because `OpenResource` cannot open a closed World Editor
  module; the helper's `EWC_Camera` for the camera).
- Never fire a URI as "focus this in the running editor" — you will spawn a
  second 4-GB process that fights over port 5775.
