# duct-ops-enfusion

Start and stop Arma Reforger games and servers, read their logs, manage
add-ons and prepare the game's sources for searching, from Rust or the
command line.

[LIVE] marks behavior observed in real runs. [SRC] marks behavior read from
the source.

## Install on Windows

Install `duct-ops` and check which Reforger programs Steam has installed.

```powershell
cargo install duct-ops-enfusion --locked --features cli
duct-ops status installation
```

The status command reports the game, dedicated server and Workbench in one
JSON object without starting them.

## Rust library

Add the library with `cargo add duct-ops-enfusion`.

The `status` module reports Arma Reforger host and installation status.
The `game` module starts and stops clients, listen servers and dedicated servers
and runs Enforce statements in a live mission.
The `logs` module lists engine log sessions and reads filtered entries.
The `addons` module inspects local projects and installed copies, queries the
Workshop, and publishes, downloads, removes and extracts add-ons. The `search` module
prepares the installed game's sources for searching with file tools. The
`cli` feature exposes the clap parser and runner used by `duct-ops`. Each
invocation runs one operation and exits. [SRC] The binary supplies the `cli`
launch origin. A library caller supplies its launch origin to the runner.

## CLI contract

[LIVE] An operation result writes one JSON object to stdout with a `state`
field and exits with code 0. Observation times use RFC 3339 UTC with three
fractional digits and a trailing `Z`.

[LIVE] An actionable refusal writes
`{"state":"refused","code":"...","message":"..."}` to stdout and exits with
code 1. Codes use kebab-case. The message ends with the cause when logistics
or the operating system supplies one. Usage errors write to stderr and exit
with code 2. [SRC] A failure before a result writes to stderr and exits with code 1.

[LIVE] The CLI resolves relative paths against its working directory. Add-on scans
include the host's add-on roots and the supplied `--addon-dir`. [SRC] Both
`--addon-dir` and `--tag` can be repeated.

[LIVE] All log commands accept `--profile ROLE=DIR` to select the profiles
to read. Repeating a Workbench profile lists its session once. Omitting
the option discovers a running Workbench's private profile. [SRC] Discovery
includes the default client and Workbench profiles and the profiles of
running engines. The accepted roles are `game_client`, `dedicated_server`
and `workbench`.

[SRC] Scan and read include recognized signatures and ordinary entries at
the selected `--levels` (comma-separated `info`, `warning`, `error`, `fatal`,
default `error,fatal`). `--signatures-only` selects signatures alone.
`--pattern` requires a case-insensitive literal match in either mode.
Returned lines and diagnostics redact recognized engine credentials and
launch IDs.

[LIVE] Game start returns a `launch_id` and `profile`. Pass both to stop.
The profile lives under `%LOCALAPPDATA%\duct-tale-enfusion\profiles`.
Games continue writing their console logs after the CLI exits.
[SRC] Stop verifies the launch ID, executable, client mode and profile.
Retail allows 180 seconds for sign-in and server lookup. Stop waits up to
60 seconds for retail to close gracefully. Other launches allow ten
seconds before forcing exit.
An ended run can include a redacted fatal line from its own log.

[LIVE] Project starts use installed Workshop revisions offline by default.
`--update-addons` updates the game client's copies. Use
`--addon-version GUID=VERSION` once per add-on to select revisions for
this launch. The `addon_versions` result records the resolved versions.

[LIVE] `--max-fps N` passes the engine's `-maxFPS` to project starts,
replacing the dedicated server's default of 30. [SRC] Retail join passes
it too.

[LIVE] For standalone or hosted games, omit `--mission` to select the
project's only mission. Dedicated starts use its `.conf.meta` resource
GUID. Multiple missions return `mission-ambiguous` and their names.
[SRC] An empty mission list returns `refused`. The readiness budget is
5000 to 600000 ms, defaulting to 300 seconds for dedicated and 120 for
diagnostic clients.
[LIVE] Checkout launches refresh `resourceDatabase.rdb` with `-createDB`.

| Command and arguments | Result |
| --- | --- |
| `duct-ops game <standalone\|join\|listen-server\|dedicated> stop --launch-id ID --profile DIR` | [LIVE] Returns the shutdown outcome or `already_stopped`. |
| `duct-ops game <standalone\|join\|listen-server\|dedicated> execute-script --launch-id ID --profile DIR --script TEXT` | [SRC] Use the CLI launch ID and profile. Multiplayer requires `--script-console` on the host and all joining clients. Returns [script output](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_tools/crates/duct-mcp-enfusion/README.md#running-enforce-script) and exits 1 on failure. |
| `duct-ops game standalone start --gproj FILE [--mission REF] [--timeout-ms N] [--max-fps N] [--no-sound]` | [LIVE] `started` leaves the client playing the mission and reports the project, mission, PID and readiness wait. `--no-sound` passes the engine's `-noSound`. |
| `duct-ops game join start --gproj FILE --address IP:PORT [--timeout-ms N] [--max-fps N] [--no-sound] [--script-console]` | [LIVE] Reports the server address after player creation in the loaded mission. |
| `duct-ops game join retail --address IPv4:PORT [--max-fps N]` | [LIVE] `joining` means the interactive server browser found the room. Complete any prompts in game. |
| `duct-ops game listen-server start --gproj FILE [--mission REF] [--timeout-ms N] [--max-fps N] [--no-sound] [--script-console]` | [LIVE] `started` leaves a client hosting the mission. `--no-sound` passes the engine's `-noSound`. |
| `duct-ops game dedicated start --gproj FILE [--mission REF] [--timeout-ms N] [--max-fps N] [--script-console]` | [LIVE] `started` leaves the server running on loopback and reports its port. |
| `duct-ops status host` | [LIVE] `observed` identifies a Workbench by PID, parent PID, image, executable target, launch origin, project and profile. Its endpoint report distinguishes a serving NET API port and disabled LSP. Game clients and dedicated servers appear in `game.processes`. [SRC] Unreadable argv leaves origin and profile unavailable. Endpoints can also report `not_serving` with a port or `unknown` with a reason. |
| `duct-ops status installation` | [LIVE] `resolved` reports the game, server and Workbench paths, Steam app IDs, build signals and product versions from logistics. A failed build read leaves the role present with a null build and a reason in `detail_failures`. [SRC] An unresolved role carries its app ID and message. A missing version resource yields null, and a failed version read adds its reason. Nonempty product-path diagnostics appear in `install_diagnostics`. |
| `duct-ops logs list [--max-sessions N]` | [LIVE] `listed` identifies each session's console and error log and reports scanned line counts. [SRC] It keeps the newest sessions and reports omissions and discovery or file gaps. The limit defaults to 20 and ranges from 1 to 100. Host discovery returns `refused` if the process table cannot be read. |
| `duct-ops logs scan [--max-sessions N] [--max-entries N] [--levels LEVELS \| --signatures-only] [--pattern TEXT]` | [LIVE] `scanned` returns matching entries by session and counts matches omitted by the entry limit. [SRC] The session limit is the same as list. The newest matching entries across all selected sessions share one limit (default 200, range 1 to 1000). Sessions matched to a running process take priority. If those alone exceed the session limit, the command returns `refused` with `live-session-limit-exceeded`. |
| `duct-ops logs read --path FILE [--from-line N] [--max-lines N] [--levels LEVELS \| --signatures-only] [--pattern TEXT]` | [LIVE] `retrieved` returns a filtered console log window with its launch ID redacted. The cursor advances by the physical lines examined. A log outside the selection returns `refused` with `artifact-not-discovered`. [SRC] The path may also name a discovered `error.log`. The first line defaults to 1. The physical window defaults to 200 lines and ranges from 1 to 1000. |
| `duct-ops addons installed [--addon-dir DIR]...` | [LIVE] `listed` gives scanned roots, issues and installed add-ons grouped by ID. A single copy reports flat fields. Multiple copies report a `locations` array. |
| `duct-ops addons for-project --gproj FILE [--addon-dir DIR]...` | [LIVE] `resolved` gives the project's declared GUIDs, resolved locations and roots searched. Competing locations appear in `findings` with `blocked: true`. |
| `duct-ops addons search [--text TEXT] [--tag TAG]... [--sort ORDER] [--page N]` | [LIVE] `found` gives a page of Workshop hits and the total match count. Pages start at 1. A blank tag returns `refused` with `workshop-request-failed`. [SRC] Sort orders are `popularity` (default), `newest`, `subscribers` and `version_size`. |
| `duct-ops addons info --mod-id ID [--version VERSION] [--addon-dir DIR]...` | [LIVE] `found` joins published metadata with installed copies. `--version` requests an exact revision. [SRC] `not_found` and `version_not_found` also return the local copies. |
| `duct-ops addons publish --gproj FILE --version X.Y.Z --change-note TEXT [--preview-image FILE] [--screenshots DIR] [--dry-run]` | [LIVE] `--dry-run` checks and packs locally. [SRC] Omit it to request a [Workshop update](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_tools/crates/duct-mcp-enfusion/README.md#workshop-updates). |
| `duct-ops addons download --mod-id ID [--version VERSION] [--target-directory DIR]` | [LIVE] `complete` reports installed and newly arrived copies under `DIR/addons`. The dedicated-server downloader exits before the command returns. [SRC] Omitting the target selects the game client's Workshop directory. Incomplete acquisitions return `server_exited`, `timed_out`, `requirement_conflict` or `supervision_failed`. Their `artifacts` path is under `duct-ops-workshop-acquire` in the system temp directory. |
| `duct-ops addons remove --mod-id ID [--root DIR] [--addon-dir DIR]...` | [LIVE] `removed` reports the deleted copy under the selected root. An empty selection returns `not_installed`. [SRC] Retained copies yield `retained` or `partially_removed`. Dependents appear in `warnings`. Omitting the root selects all scanned roots. |
| `duct-ops addons unpack --mod-id ID --target-directory DIR [--path COPY] [--addon-dir DIR]...` | [LIVE] `extracted` reports the selected copy, new output directory, file count and decompressed size. `--path` selects one of several installations of the same ID. An existing output directory returns `refused` with `destination-exists`. |
| `duct-ops search prepare` | [LIVE] `built` or `reused` gives two Git working trees to search with file tools: Bohemia's script repository and the files extracted from the game's PAK archives. Both are under `%LOCALAPPDATA%\duct-tale-enfusion\source-corpus`. `corpus_identity` is the game version that repository names. `file_count` and `total_bytes` count the extracted files. [SRC] A game whose Steam content cannot be identified returns `refused` with `game-content-unresolved`. Any other failure of preparation returns `corpus-preparation-failed`, including for a corpus folder of another format revision. |

## License

The [Community Code License](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_tools/license.txt)
requires written permission for commercial use by groups with at least
US$1 million in gross revenue over the past 12 months. Products made by or
for those groups, Bohemia Interactive or its affiliates need permission
to include this code even in free releases.
