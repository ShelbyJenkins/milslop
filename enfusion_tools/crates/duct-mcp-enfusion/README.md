# Duct Tale MCP server

Duct Tale lets an MCP client control Arma Reforger Workbench, run missions,
inspect logs and manage Workshop add-ons on Windows.

[LIVE] marks behavior observed in real runs. [SRC] marks behavior read from
the source. [UNVERIFIED] marks behavior nobody has confirmed.

[LIVE] Each agent starts `duct-tale-enfusion-mcp-proxy` on stdio. Its
session shares `duct-tale-enfusion-host` with other proxies. Closing stdin
ends that proxy. The host exits after the last session, private Workbench
and pending game cleanup have finished.

[SRC] The default Windows named pipe belongs to the user. If it is absent,
one proxy asks WMI to start the host executable beside the proxy by absolute
path. The bootstrap starts the serving host on a private desktop of
`WinSta0`. Each host pipe has its own desktop. [LIVE] Private Workbench windows stay
off the input desktop, and the host survives the starter's process tree.
[SRC] The proxy reads its window station and desktop names from Windows and
includes them in the initialization metadata it sends and replays to the host.

[LIVE] The host advertises only the MCP revisions that have the `initialize`
handshake, which registers the session and carries the proxy's desktop. A
request at a later revision returns `Unsupported protocol version` with the
supported list. Claude Code then initializes and can open a Workbench.
A successful `initialize` response includes `instructions` for verifying
tooling fixes through MCP and drafting GitHub issues for user review.

[LIVE] A surviving proxy reconnects and replays initialization. Each call
whose reply was lost gets an error saying its outcome is unknown. If the
host executable is missing, calls report the startup error and later calls
recover when the executable returns. [UNVERIFIED] Security software can
refuse process creation through WMI. [SRC] The proxy reports the broker's
reason on each call while the refusal persists.

## Installation and registration

Follow the [installation and registration guide](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_tools/README.md#duct-tale)
for Claude Code and Codex.

[SRC] Register `duct-tale-enfusion-mcp-proxy.exe` as the stdio server.
Keep `duct-tale-enfusion-host.exe` from the same build beside it. Both
executables come from the `duct-mcp-enfusion` package. The pair includes
the Workbench and script console helpers and runs without Rust or a
checkout. The workspace installer builds both with the C runtime linked
statically. A standalone Cargo build can require the Visual C++ runtime.

[LIVE] `Install-DuctMcp.cmd` builds both into
`%USERPROFILE%\.duct-tale-enfusion\mcp`. It refuses to replace them while a
proxy or host from that folder is running. [LIVE] The folder is outside
AppData: a new Local AppData folder made from a Claude app session is visible
only to that app.

[LIVE] Codex starts MCP servers in the background, so a new thread's first
turn can start before a cold host connects and find no Duct tools. With
`required = true` in the server's entry, the thread waits for the server
and doesn't start if the server fails to initialize.

[UNVERIFIED] The Claude Desktop chat app takes the `.mcp.json` entry, with
the proxy's full path, in `%APPDATA%\Claude\claude_desktop_config.json`. Open
that file from Settings, Developer, Edit Config, then quit and restart the app.

## Tools

[LIVE] The host lists seven tools. `status`, `game`, `addons`, `logs` and
`search` use the [Duct Ops commands](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_tools/crates/duct-ops-enfusion/README.md#cli-contract).
Name exactly one command at each level. Dashes become underscores. For
example, send `{"scan":{"max_sessions":5,"pattern":"error"}}` to `logs`
or `{"dedicated":{"start":{"gproj":"C:\\Projects\\Assets.gproj"}}}` to `game`.

[LIVE] Call `camera` with the absolute `gproj` path and one operation.
`get: {}` returns position, forward, up and vertical FOV in degrees.
`look_at` aims the World Editor camera at a world-space `target` and
leaves it there. Supply `position` to move the camera and
`vertical_fov_deg` to change its lens. Coordinates are [x, y, z] in meters
with Y up.

`capture: {}` captures the current view in edit mode or full-screen Play.
In edit mode, nest `look_at` in `capture` to take one shot and restore
the previous view. For example, call `camera` with
`{"gproj":"C:\\Projects\\Assets.gproj","capture":{"look_at":{"position":[120,8,240],"target":[135,2,255]}}}`.
The result includes the PNG, saved path, dimensions, byte count and camera
state at the capture request. The optional `capture.megapixels` budget
defaults to 2.0736 (1920 by 1080 at 16:9). Smaller viewports keep their
native resolution. The connector transfers and deletes the temporary
Workbench PNG before MCP saves the image in its `screenshots` directory.
For PNGs over 11 MiB, the response includes an inline preview up to 1024
pixels on its longest side. The saved path and top-level dimensions always
describe the full image. `preview` gives the inline dimensions, or
`preview_error` explains why only the saved image is available.

[LIVE] `capture.hide_visualizers` hides World Editor visualizers (G) for
one shot and restores their previous state. It requires control and has
no effect in Play. `capture.world_grid` independently adds a compass and
an X/Z grid in edit mode and full-screen Play. Both default to false.

Match each number to `world_grid.intersections[].id` in that capture.
`position` is the terrain or water surface in meters. Add clearance to Y
before placing the camera. Heading runs clockwise from +Z. CAM shows
height above terrain. AIM and `world_grid.center` report the center ray's
first collision and range, or `null` for a miss.

[LIVE] Command keys and argument names match clap, including integer
arguments and their integer defaults. Diagnostic client starts advertise
`no_sound: true`. Invalid command selection and clap usage errors return
MCP error `-32602`. A log outside the selected profiles returns
`artifact-not-discovered` with `isError` set. The CLI object appears in
`structuredContent` and one text block. [SRC] A failure without a JSON
report returns `ops-command-failed` with the cause.

[LIVE] The `addons` operations `installed` and `for_project` and the
`logs` operation `list` return the corresponding CLI reports. The `search`
operation `prepare` reuses an existing source corpus. [SRC] It builds one
when required. Add-on searches, metadata, downloads, removals and unpacking
use the CLI defaults, as do log scans and reads. Omitting a download target
selects the game's Workshop folder. Omitting a removal root selects every
scanned root.

[LIVE] The `search` operation `resources` takes `gproj` and runs the
Workbench command `resources` in that project's open Workbench. The
`workbench` tool does not list it.

### Workshop updates

[LIVE] `addons.publish` takes a source `gproj`, a newer `major.minor.patch`
`version` and a nonblank `change_note`. **Omitting `dry_run` requests an upload.**
With `dry_run: true`, it returns the versions, local package size and SHA-256.
Folders containing `ServerData.json` are Workshop installations and are refused.

[LIVE] `preview_image` replaces the listing's cover. The pictures in the
`screenshots` folder replace all its screenshots. Omit either to keep what is there.

[SRC] Both modes check the stable listing and non-game dependencies, then pack
afresh. The host checks for cancellation before starting the upload.
Close editors using the release files and complete your
release checks. Use Workbench for first publication and account setup.

[UNVERIFIED] Upload uses Workbench's saved settings. Dry runs cannot verify
publishing rights. [SRC] `published` requires a successful exit and Workshop
confirmation of the version and notes. On `unresolved` or a lost reply, check
`addons.info` and Workbench logs before retrying.

### Workshop revisions

[LIVE] `workbench.open` and each `game` role's `start` use the installed
Workshop revision by default, without contacting the Workshop. The game
client's installation takes precedence over an older Duct Tale copy.
Pass `"update_addons": true` to check the project's Workshop dependencies
and update the client installation for subsequent launches.

[LIVE] Use `addon_version` to select exact revisions for one launch. Supply
one `"GUID=VERSION"` per add-on. A missing revision is acquired into Duct
Tale's private store. Each result's `addon_versions` object maps Workshop
GUIDs to the selected revisions.

```json
{"gproj":"C:\\Projects\\Assets.gproj","open":{"addon_version":["62E0BA06F6046CC7=1.0.1"]}}
```

[LIVE] An update and exact pins are mutually exclusive. Close an open
Workbench before updating it or changing a loaded revision. [SRC] A
`workbench.show` handoff preserves the open editor's revisions by default
and accepts the same selection options.

[LIVE] When script validation or reload fails in a Workshop dependency, Duct
Tale compares the loaded revision with the published one. It also checks
startup failures when the engine names a Workshop dependency in that run's
log. The error keeps the original diagnostic and adds recovery instructions
when the revisions differ. The `retry` array contains the tool calls for an
ordinary update or a one-run revision change that preserves other pins. A
copy supplied directly by the project must be updated at the reported path.

### Game sessions

[LIVE] A dedicated start returns the PID, launch ID, profile and loopback
port at `GAME`. Mil Slop Everon waits for `MS_HOST event=started` because
arena validation runs later. Initialization failure or an occupied profile
returns `start-failed`. Local projects load checkout dependencies with the
backend disabled. Omit `mission` to use the sole mission's `.conf.meta`.
Another session can stop a game with its role, launch ID and profile.
A repeated stop returns `already_stopped`.

[LIVE] For a local dedicated server, use `join.start` with the same project
and the returned `bind_port`. [SRC] Remote diagnostic joins require matching
projects and revisions.

```json
{"join":{"start":{"gproj":"C:\\Projects\\Assets.gproj","address":"127.0.0.1:2001"}}}
```

[LIVE] `join.retail` opens Direct Join on the interactive desktop with
an IPv4 address and game port. Keep Steam running and signed in.
Close any running Reforger client.

```json
{"join":{"retail":{"address":"203.0.113.10:2001"}}}
```

[LIVE] Retail returns `joining` when the browser finds the room. Reforger
downloads missing Workshop packages. Confirm any ping warning and enter
the server password in game when prompted. Retail has no script console.
Retail stays open when the MCP session ends. Quit in game or use
`join.stop` from any session with the original `launch_id` and `profile`.

[LIVE] Diagnostic clients default to muted on a non-interactive station.
`join.start` waits for the mission and player to load.
[SRC] For local add-ons on the player's desktop, set `interactive: true`
in `join.start`. Set `no_sound: false` for audio. The client stays open
after disconnect. Keep the server's MCP session connected during play.

[LIVE] The host stops standalone clients 30 seconds after the owning
session disconnects. [SRC] This also applies to private joins, listen
servers and dedicated servers. A pending start gets the full grace
period from its return. A failed automatic stop is logged once and
releases the host's record.

[LIVE] When a standalone client crashes, the host ends the client's
`CrashReporter.exe`, whose dialog nobody can answer off the player's
desktop. [SRC] The same applies to private joins, listen servers,
dedicated servers and private Workbench editors, and to an engine that
crashes before it is ready. Interactive and retail clients keep their
reporter.

### Running Enforce Script

[LIVE] `standalone` enables `execute_script` automatically. For multiplayer,
set `script_console: true` on the host and in every `join.start`. Reforger
requires the same `DuctScriptConsole` add-on in the same order on all peers.
A peer launched without it returns `script-console-disabled`.

Only the starting session can execute scripts. Reuse its role, launch ID
and profile in `game`.

```json
{"dedicated":{"execute_script":{"launch_id":"<id>","profile":"<profile>","script":"Print(GetGame().GetWorldFile());"}}}
```

[LIVE] `workbench` requires control and Play. Edit mode returns `not-in-play`.

```json
{"gproj":"C:\\Projects\\Assets.gproj","execute_script":{"script":"Print(GetGame().GetWorldFile());"}}
```

[LIVE] Statements run synchronously in a void function on the selected
peer's game thread. Use `Print` or `PrintFormat` for `output`. The result is
`executed`, `compile_error` or `runtime_error`. Errors set `isError` and
include diagnostics. Earlier changes can persist after an exception.

[SRC] Source and output each have a 64 KiB limit. After ten seconds without
a completion marker, the host returns `unresolved`. This cannot interrupt
a running script. Check the game's state before retrying.

### Workbench

[LIVE] Call `workbench` with an absolute `gproj` and exactly one operation.

```json
{"gproj":"C:\\Projects\\Assets.gproj","world_query_radius":{"center":"-2 0 1","radius":5,"require_object":true}}
```

[LIVE] Each Workbench CLI command supplies one operation. Dashes in the
command name become underscores. [SRC] At runtime the CLI's clap tree
supplies each description, argument name, required argument, default and
choice. Options use their long names and positionals use their argument IDs,
with dashes written as underscores. Flags take booleans, repeated arguments
take arrays and numeric arguments accept JSON numbers. Give each coordinate
triple as one `"X Y Z"` string. The host supplies the process ID, port and
project ID. See the [client command table](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_tools/crates/enfusion-workbench-client/README.md#cli-api).

[LIVE] `register_resource` registers every file in its `path` array in one
Workbench call. A `path` string returns MCP error `-32602`.

[LIVE] A missing, multiple or unknown operation returns MCP error `-32602`.
A rejected command argument returns the same error with clap's diagnostic.
Commands return the CLI's JSON object in `structuredContent` and in one text
block. A failing exit sets `isError`. When the binary has only stderr, the
host returns `state: refused`, `code: workbench-command-failed` and the binary's
stderr in `message`. [SRC] Every command uses the client's own parser and
runner, including its crash report and its own execution timeout. The MCP
suite compares representative calls with the binary on the same editor.

[LIVE] Each admitted CLI command runs in a child on the host's private desktop.
An unresponsive window in another process does not block `register_resource`
or save-first `close`. A UI Automation startup timeout permits a retry.
A lost child report or stalled post-dispatch prompt check
returns `unresolved`. [SRC] Stop Play allows two minutes for UI Automation
startup and each pre-dispatch window scan.

[LIVE] The host's `open` operation returns `opened` after managed-helper
readiness, or `already_open` for the same project. Both include `project.gproj`,
`project.guid`, `pid`, `port`, `waited_ms`, `access` and `holder`. Supply
`open.world` to load a World in World Editor on startup. Reuse ignores that
argument. The World path is relative to the opened project, such as
`Worlds/File.ent`. [SRC] A path that starts with `$` and an add-on ID, such
as `$Assets:Worlds/File.ent`, passes through unchanged. A failed load or a
different editor binding fails the start.

[LIVE] `open` resolves local `.gproj` dependencies across the checkout.
The host uses `git` to identify initialized submodules and their enclosing
checkout. `show` uses the same search roots when preparing a handoff.

[LIVE] `open` follows dependencies declared in an installed Workshop
project's `.gproj` even when its `ServerData.json` omits them.

[LIVE] A new private Workbench starts muted, including full-screen Play.
Set `open.no_sound` to `false` for audio. Reusing an editor keeps its
launch setting. [SRC] `show.no_sound` has the same default and override.

[LIVE] `show` opens a maximized Workbench on the calling proxy's desktop.
When the caller controls a private editor for the project, the host saves
and closes it first. The reply contains `state: shown`, `project`, `pid` and
`waited_ms`, plus the close result in `closed` when a private editor closed.
[SRC] If the close leaves the private editor running, the caller keeps
control and receives the close result. A new editor starts only after exit.

[LIVE] The shown editor uses the default Workbench profile and the user's
registry settings. With a project-relative World, the reply follows the
World load. [SRC] Omitting `show.world` uses
ordinary startup readiness. An add-on-qualified World passes through as
with `open.world`. Failed starts use the same launch cleanup as `open`.
[LIVE] If the default profile is occupied, `show` returns `start-failed`
with the occupant's PID after the private editor exits.

[LIVE] Calling `show` on another session's private editor returns
`workbench-controlled`. An external editor on the project returns
`external-workbench` with its PID. [SRC] The host checks the project before
closing the caller's editor and ignores dependency-folder holds for `show`.

[LIVE] The shown editor belongs to the user and survives the proxies and
host. Subsequent `open` and `show` calls report it as external. A generated
operation returns `workbench-not-open` with its PID. [SRC] The host retains
no process handle, fleet record or hold after handoff.

[LIVE] The opener has `control`. Other sessions can read. A change by
another session returns `workbench-controlled` naming the holder, as in
`claude-code local_… (session 8280-3)`: the client's name, the agent's
session when known and the host's session ID. [SRC] The CLI classifies
every command, including save-status commands that may remove a settled
record. The host checks for process exit after every command. A surviving
editor retains its holds.

[LIVE] In the Claude desktop app the proxy inherits
`CLAUDE_CODE_HOST_SESSION_ID`, the app's `local_` session ID, which the
app's session lookup resolves to the session's title and link. [SRC]
Without it the proxy sends `CLAUDE_CODE_SESSION_ID`. [LIVE] Otherwise
`open` takes the agent's session from a `threadId` in the call's `_meta`,
which Codex sends with each tool call, or from `open.agent`, the agent's own
description. A session its client reported ignores `open.agent`.

[LIVE] An open for a project running outside this host returns
`external-workbench` with its PID. A failed start returns `start-failed`.
A status without a retained editor returns `workbench-not-open`.
[SRC] The same refusal applies to every CLI operation. An unidentified
Workbench stops a launch with `workbench-project-unknown` and its PID.
When the OS cannot confirm failed private-launch cleanup, the host keeps the claims
and reports `launch-cleanup-unverified`.

[LIVE] A session can open several projects on separate Net API ports and
share a checkout folder across its Workbenches. A competing launch returns
`workbench-folder-held` before spawning and names the folder, holding project
and holder. The hold lasts until the last Workbench using that folder exits.

[SRC] Each private launch reserves its project's folder and the add-on folders
resolved as `ProjectRoot` or `ExtraRoot`. Workshop and base-game dependencies
are excluded. Fleet compares canonical folders for equality, so a parent
and child folder are distinct. It reserves all folders and the exclusive
port together, including for concurrent launches. The host checks the TCP
listener table, excludes port 5775 and uses a separate profile per project.

[LIVE] Closing the holder's pipe leaves its Workbenches running and their
folders held. A different session's close reports that the holder has left.
An open on one of those projects takes over the whole group. The result
has the fields of `already_open`, with `state` set to `taken_over` and the
other project files in `other_projects`. [SRC] Only an open transfers control.
Competing opens for that group wait in arrival order. A takeover waits for
running calls and includes pending launches.

[LIVE] After 30 seconds without a live holder, the host calls the ordinary
save-first close and releases the folders on observed process exit.
[SRC] For an editor still starting at disconnect, the grace period begins
at readiness. If the process survives the attempt, the Workbench stays
unclaimed with its folders held until takeover or exit. The host makes one
attempt per abandonment and follows the [client's prompt rules](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_tools/crates/enfusion-workbench-client/README.md#prompts).

[SRC] Only the host writes a log. It appends JSON lines to a daily file at
`%LOCALAPPDATA%\duct-tale-enfusion\logs\host.YYYY-MM-DD.log` and keeps
at most seven files per endpoint. An explicit `--pipe NAME` uses the prefix
`pipe-NAME`. [LIVE] The log records host start
and exit, session open and close with the host's session ID and the client's
name and version, the agent's session at open when the client reported it,
each later session description, and tool and operation names, duration and
result state. Workbench calls include the caller's session ID and any PID
or refusal code in the report. Workbench open, close and exit
events include the project path and PID. A takeover records both
sessions. An automatic close records its result.
[LIVE] A successful show records the project path, shown PID and calling session.
[LIVE] Game starts record the role, PID, session and project when present.
Client starts include the window station. Tool calls record both command
keys, such as `dedicated.start`. Automatic stops record the role, session
and result state.

## License

The [Community Code License](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_tools/license.txt)
requires written permission for commercial use by groups with at least
US$1 million in gross revenue over the past 12 months. Products made by or
for those groups, Bohemia Interactive or its affiliates need permission
to include this code even in free releases.
