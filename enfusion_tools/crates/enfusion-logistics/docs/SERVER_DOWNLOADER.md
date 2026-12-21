# Dedicated-server Workshop acquisition

Evidence level: live-verified on 2026-08-10 with the Steam Arma Reforger
dedicated-server installation on Windows, and on Linux with the
steamcmd-installed Linux server, given explicitly with `--server` and a
`--target` folder.

The server must run with its installation directory as the process working
directory. Its base game projects are resolved from `./addons`; inheriting an
unrelated caller directory causes startup to fail with base add-on
`58D0FB3206B6F859` missing.

The throwaway invocation supplies `-config`, `-profile`,
`-addonDownloadDir`, `-maxFPS`, `-noThrow`, and `-disableCrashReporter`.
`-addonDownloadDir` accepts a parent directory and creates or uses its `addons`
child. Scratch configuration, profile, and output paths are separate from the
download directory.

The minimal server configuration uses loopback bind and public addresses, a
nonzero ephemeral UDP port, the base campaign scenario, one player, hidden
visibility, fast validation, disabled BattlEye, and a mod list. Each mod entry
has its ID, a diagnostic name, and an optional exact version. The acquisition
client resolves an omitted version to the current Workshop version before
writing the configuration, making one run internally consistent if publication
changes during execution.

The server wrote these relevant output events for a request with two
dependencies:

```text
Addon Download started 5CA8F34E77DD532C - KOMRAD-12 Shotgun
Downloading 5CA8F34E77DD532C version 1.2.3
Addon Download started 5ABD0CB57F7E9EB1 - RIS Laser Attachments
Downloading 5ABD0CB57F7E9EB1 version 1.7.0
Addon Download started 5AB301290317994A - Bacon Suppressors
Downloading 5AB301290317994A version 1.2.7
Required addons are ready to use.
```

The ready event occurs before the server proceeds into normal hosting. A
successful acquisition requires that event plus a complete, uncorrupted
manifest for every known requirement — at the exact revision where one is
enforceable (a caller pin, a current-version pin written into the
configuration, a version an installed manifest declares), at any revision
for dependency identities predicted by published metadata, since the server
resolves those on its own behalf (see below). A historical pin relies on the
server event for its transitive closure because the detail page exposes only
the current dependency tree and server manifests omit their downloaded
dependency list.

The spawned process is held by an ownership guard. Completion, timeout,
requirement conflict, output-read failure, early server exit, and unwinding all
attempt to terminate and reap that exact child. Successful runs remove their
scratch directory. Non-success reports retain the configuration and captured
output path for diagnosis.

The live acquisition downloaded `5CA8F34E77DD532C` and exact dependencies
`5AB301290317994A` and `5ABD0CB57F7E9EB1` into an isolated target. Inventory
recognized all three. A current-version rerun completed without starting a
process, while a forced pinned rerun observed the ready event, terminated its
child, and left no dedicated-server process behind.

## The downloader serves revisions the web page does not list

Observed 2026-08-15, and it defeats completion detection.

Acquiring `659A19D7D74A48C0` (I&A - USSR) into an isolated target downloaded
all three add-ons correctly — the root plus `6556458885927F2F` and
`B3F91C6A4E275D08` — and inventory recognized every one as complete and
uncorrupted. The run still never reported completion, and burned its full
timeout.

The cause is a version disagreement between the two contracts:

| Add-on | Detail page `currentVersionNumber` | What the server installed |
|---|---|---|
| `6556458885927F2F` | `0.10.3` | `0.11.3` |
| `B3F91C6A4E275D08` | `0.2.0` | `0.2.1` |

The page's own revision history tops out at the version it calls current, so
this is not a stale `currentVersionNumber` beside a fuller list — the newer
revisions are not on the page at all. Re-fetched with the cache bypassed to
confirm.

The root's own pin held: the configuration named `659A19D7D74A48C0` version
`1.0.0` and that is what arrived. Only dependencies diverge, because the
server resolves those itself rather than reading them from the configuration.

At the time, `RequirementResolution::resolve` required an exact version match
and seeded dependency requirements from the published tree's pins, so
`0.10.3` was demanded, `0.11.3` was found, and the requirement stayed pending
for the full fifteen-minute budget while the add-on it was waiting for sat on
disk and worked. `AcquisitionState::TimedOut` was reported for a successful
download.

This predated the direct-only dependency change: the previous nested walk
seeded its requirements from the same pins with the same exactness, and would
additionally have seeded every deeper entry the same way. The 2026-08-10 pass
above did not hit it because those dependencies' pinned versions happened to
match what the server delivered.

The semantics decision this forced: a published dependency pin is read as an
identity prediction, not a demand, because the crate has no mechanism to make
the server install it — only requested roots are written into the
configuration, and dependencies are the server's own resolution. Exact
versions are demanded only where they are enforceable (a caller's pin, the
current-version pin written into the configuration for each root) or locally
declared (an installed manifest's dependency list, which is what
`RequirementConflict` continues to judge). Completion is the server's ready
event plus a complete, uncorrupted manifest for every predicted identity; the
revision each dependency arrives at is the server's decision, reported in
`installed` rather than judged against the page. Reading the pin as a minimum
("this or newer") was rejected because Workshop versions carry no promised
ordering. A rerun over an already-complete target now also completes without
starting a process, where the pinned reading would have spawned a server it
could never satisfy.

**Confirmed** 2026-08-15, same add-on, fresh isolated target, with the page
still predicting `0.10.3` and `0.2.0`: the identical request completed in
18.5 seconds with all three add-ons installed (`1.0.0`, `0.11.3`, `0.2.1`),
no pending requirements and no inventory issues, and the immediate rerun over
the complete target reported complete in under a second without starting a
process.
