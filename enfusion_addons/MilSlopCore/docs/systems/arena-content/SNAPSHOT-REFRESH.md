# Snapshot refresh

For **Refresh Arena Snapshot**, select an arena, warm-up area or prop and
unlock the active layer and the area's layer. **Refresh All Arena Snapshots**
includes locked layers. Refresh ignores content **Enabled** and matchup
**Activation**.

Wait for `MS_ARENA_SNAPSHOT event=batch_complete` before editing or entering
Play. Save after a refresh-only command. **Refresh and Sweep** saves after all
areas refresh, then removes stale files. Refresh changed inherited areas in
their owning world.

## Local cache and builds

Commit authored changes and saved snapshot references. Keep generated receipts,
placement prefabs and their metadata in the ignored cache under
`$Project:Prefabs/Generated/Project/`.

`Prepare-MS_EveronSnapshots.cmd` and `Prepare-MS_TestSnapshots.cmd` rebuild and
validate the Everon and ShipSpawns caches. A changed reference requires an
explicit Workbench refresh, save and commit. `IfMissing` checks files, metadata
and database GUIDs. Refresh after property edits and before packaging.

Closed arenas also store wall paths and the roof shadow plan in the receipt.
Refresh after changing the boundary, wall settings or shadow offsets. Clients
fit heights to live terrain and recompute geometry that no longer matches.

Linux test runners use the saved snapshot references from the checkout. For
missing generated files, they look in Clyde's prepared `~/reforger/burnin/addons`
cache or the add-on roots in `REFORGER_ADDONS`. Each receipt and placement must
match its saved path and metadata GUID. Refresh the owning world in Workbench
and supply its generated files when the cache lacks a referenced snapshot.

The owning `Open-Build` launchers prepare the cache and check that the native
PC build includes it. Distribute the same generated resources to server and
clients. Put reusable content in authored prefabs.

## Identity and publication

Refresh hashes the native export of each placement after normalizing its root
transform and replication. Unedited copies share an export. Instance values,
children and empty components or containers affect identity. Ordinary props
retain prefab inheritance. Converted scenery saves its inherited settings.

Placement files and receipts are immutable. Refresh checks normalized content
before reusing a placement file. Receipts store sorted placement keys, prefab
references and copy positions. Copy positions use each ancestor's transform at
Workbench's save precision. Native registration reproduces GUIDs from the
project paths. Delete cache prefabs and metadata together.

Workbench edits between world updates and allows 15 seconds of idle editor
time per registration phase. Export runs synchronously per area. If registration
reconstructs an area, a single retry checks the world, area, settings and content
before publication. A failed batch can leave earlier refreshes unsaved.

## Cleanup of stale snapshots

**Remove Unreferenced Arena Snapshot Files** sweeps the selected area's cache.
Saved `.ent`, `.layer`, `.et` and `.conf` files in the owning add-on, current
editor snapshots and prefab instances retain their referenced resources.
Refresh and Sweep verifies saved assignments before deletion. Unreadable
sources or unidentified candidates stop cleanup. After Undo, refresh and save.
Use the owning launchers for file access. `-noThrow` blocks file enumeration.

## Failures and validation

`event=batch_failed` identifies the phase and area. `event=begin` gives the
per-area log path. Keep the registered raw exports in `$logs:ms_arena_snapshots`
with their logs. `event=part_moved` reports inherited parts moved by 1 cm or
turned by 0.5 degrees since the previous snapshot.

`Refresh-ArenaSnapshot.py` calls the same actions through `MS_ArenaSnapshotApi`.

Changes to identity or registration require two independent empty-cache builds
that reproduce saved references. Cover inherited members, repeated copies,
rounded/rotated parents, property edits, cancellation and failed saves. Check
runtime startup and build contents; use server/client runs for replication
changes. Keep probes and run results outside the repository.
