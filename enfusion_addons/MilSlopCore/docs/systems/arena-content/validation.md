# Arena construction validation

Generated placement prefabs and `<Area>_Content.<hash>.et` receipts are
immutable; [Snapshot refresh](SNAPSHOT-REFRESH.md) defines the contract. Verify
that default component and child changes produce distinct content, unchanged
refreshes reuse all files, cancellation and rejected publication retain the
previous snapshot, and cleanup follows the saved-reference retention and stale
resource deletion rules in
[Snapshot refresh](SNAPSHOT-REFRESH.md#cleanup-of-stale-snapshots) without
touching a similarly named area's resources. Check refresh and Play in the same
editor session.

Follow the shared [validation rule](../../../../../../docs/development/validation.md).

## MS-SNAPSHOT-RUNTIME-SCENERY

Refresh Skau Point and Islanded with their ordinary authored scenery, then
refresh again and require unchanged placement files and receipts. On a real
host and client, damage the seven Skau Point props and both branches inside
Islanded's bunker. Verify damage thresholds, final models, collision and
destruction effects on both peers, including a hit above the component's
default total-destruction threshold. A client joining after destruction must
see the same final state. Retire the content and rebuild it: old bodies must
be absent and replacements intact. Require no unsupported runtime-destruction
warnings; inherited native placeholders must have no rendering or collision.

## MS-SNAPSHOT-MULTIPLE-EDITORS

Keep Everon and separate Montique and CatalinaBoatMixer Core editors open with
the same user profile. Refresh Pils repeatedly, including after a script reload
and after adding or removing a placement. Each refresh must complete, all three
editors must remain responsive, and their logs must contain no missing scratch
metadata or invalid scratch GUID errors. Confirm exports use unique files beneath
the refreshing run's `ms_arena_snapshots` log directory and leave existing scratch
prefabs and metadata intact. Save and enter Play; Pils must load and replicate
its generated mortar barrage on a connected client.

Exercise an unresolved generated-resource identity in a disposable world copy.
Registration must recover or fail with the exact blocked file and metadata or
identity mismatch, retaining the previous snapshot reference.
Queue a refresh through the Net API while the editor rebuilds its world after
leaving Play. It must wait for a completed world update before hashing and then
finish without a native clone-editing crash or a partially captured hierarchy.

## MS-BUILD-AREA-ISOLATION

Run TestContent's `tools/Invoke-MSArenaIsolationValidation.ps1` with an unused
session directory outside the repository. It makes temporary copies of the
production world, solos the Vanilla and Pils team-deathmatch entries, and rotates
Vanilla, Pils, Vanilla in one world. Islanded, Skau Point and the unused warm-up site retain their
authored source props in those copies, so selection must not hide a cleanup
defect. The runner does not edit shipping layers.

On both peers, require zero authored prop survivors in the managed areas
after startup retirement. Straight-arena authoring controls must remain present. Before every completed
warm-up or combat build, require zero roots and registry entities from previous content scopes. Each
generation must dispose successfully on the authority and connected client,
while the unrelated ownership probe survives. The observer walks source IDs
independently of the production placement and deletion lists. Visit inactive
arenas and warm-up sites during combat to inspect scenery as well as gameplay
objects. Initial engine loading precedes retirement and is outside this check.

The runner also runs the receipt-pairing regression suite. It checks ordered and
reordered placements, including copies with different instance overrides that
a save regroups, swapped, replaced and moved copies, copies beneath swapped
parents, replaced and changed structure, added/removed placements, repeated
keys and incomplete receipts. These checks
do not substitute for attended door interaction or appearance checks.

## MS-BUILD-ORIGINAL-DESCENDANTS

Use the production Vanilla arena with Cowbell Pond Fort and both warm-up
areas. Observe a hosted round on the authority and a connected client, then
join a second client during combat. Each coastal battery doorway must contain
one functioning door. Visit both warm-up sites during LIVE: their captured
props, including the furniture composition's children, must be absent. Repeat
the round and require the same counts. Original retirement must report zero
remaining entities across the entire captured source tree, including native
prefab descendants that no longer have a physical parent. Nearby objects
outside the captured trees must remain intact.

## MS-SNAPSHOT-RELOAD-ORDER

Refresh and save Vanilla, then restart Workbench after recompiling scripts
without changing its props. Enter Play without another refresh and observe the same arena and
instance settings. Repeat after saving and reopening the world. Include a
prefab added out of resource order, such as Duckmobile, so Workbench regrouping
changes the discovery order. Identical repeated placements must all appear at
their authored transforms. In a separate authoring case, give unnamed copies
of one prefab different instance overrides and place another prefab between
them. Refresh, save so Workbench regroups them, and enter Play without another
refresh: each copy must keep its own overrides. Then move the first copy to
another parent and back, and enter Play without a refresh: each copy must
still keep its own overrides. Deleting one copy and placing a new one, or
adding, removing or replacing a placement, must still reject an outdated
receipt.

## Hosted construction fixture

Use the production Everon host through unpublished TestContent, one dedicated
server and one connected client. Add `-ArenaContent` to the
[ownership runner](../match-ownership/validation.md)'s invocation. It adds
`-msValidateArenaContent` on both peers and installs a real authored Content
prefab before the ordinary world compiler runs. In this marker-only check,
TestContent omits automatic snapshot placements from the compiled definitions;
props added to the host venue must not alter the thirteen-placement fixture.
The authored-arena checks below exercise automatic snapshots separately.

The opt-in setup repeats the first authored playlist entry. Its content
contains twelve sandbag placements beneath a translated, rotated and scaled
group, one dynamic barrel and a disabled group with an intentionally incomplete
placement. The observer applies velocity to the barrel, observes three normal
matches, then holds the fourth build after a nonempty first batch until the
ownership observer forces shutdown. No shipping world or playlist is edited.
Before compilation, the sample's sandbag markers are individually grounded to
the terrain at their transformed positions. The barrel begins above ground to
exercise native physics. The builder itself preserves authored heights.
The two test prop prefabs disable replication streaming so the client can
observe partial construction before it possesses a player. Shipping prefabs
retain their own streaming settings.

For the late-join, rejection, timeout and attended checks, prepare separate
session directories with the same preparation command, using
`-WarmupSeconds 10 -LiveSeconds 600` and omitting `-ExerciseRespawn`. Run the
acceptance runner from the repository root:

```powershell
& ./milslop/enfusion_addons/MilSlopEveron/TestContent/tools/Invoke-MSArenaContentAcceptance.ps1 -SessionDirectory C:/Temp/ms-content-invalid -InvalidAuthoring -DurationSeconds 120
& ./milslop/enfusion_addons/MilSlopEveron/TestContent/tools/Invoke-MSArenaContentAcceptance.ps1 -SessionDirectory C:/Temp/ms-content-play -ShowClient -DurationSeconds 1200
```

The invalid-authoring session enables the sample's incomplete placement and
requires compilation to reject it before creating a match. The play session
starts its only client after generation one has a partial layout, then resumes
construction after that client observes every partial root. A normal stop
ends generation one. Generation two uses a real prefab without replication as
its final placement; generation three stalls until the host's start
deadline expires. Both must dispose and recover into generation four.

In generation four and subsequent matches, the observer places the human beside
the props and disables damage to that human for the interaction check. Use
normal input to move around and collide with the sandbags, interact with the
barrel, and drop and pick up inventory. Record the reviewer's observations
separately from telemetry. To inspect reconstruction after interaction, create
`server/profile/MSContentValidation/rebuild.txt` in that session directory.
Create `stop.txt` in the same directory to finish through native host teardown.
Closing the client also requests teardown. The runner stops only its own
processes. A bounded session expiring without a completed stop is incomplete.
Use `-PlayOnly` for a separate hands-on session after observing the edge cases;
it goes directly into a playable match. The test placement request executes on
the controlling client, and readiness requires actual arrival on the server.

## MS-BUILD-RECONSTRUCT

Run three complete matches at the same venue. Every match must create all
thirteen placements at the compiled transforms after warm-up cleanup and before combat placement starts.
Move or damage objects while playing and verify the next match creates fresh
objects with the original placement and prefab state. Confirm the authoring
markers remain intact.

## MS-BUILD-TRANSFORMS

Translate, rotate and scale a Content group in Workbench and move the arena.
Run the host and compare the resulting object positions, rotations and scale
with the intended layout. The observer compares all four matrix vectors at
creation and rejects a physical parent on every independent root. Use normal
player movement, collision and the barrel's physics to observe the dynamic
behavior; a matrix check alone is insufficient.

## MS-BUILD-BATCHING

Observe construction over multiple host polls. Each poll must respect the
count limit; once elapsed time is spent, it must yield before starting another
prefab. Combat placement and admission wait until the builder finishes.
One expensive native prefab call can exceed the time budget itself.

## MS-BUILD-REPLICATION

Connect during construction or the match and observe the built content. After
teardown, require no surviving registered objects on the server and no matching
observed objects on the client. Repeat with a late join to a partially built
arena. This fixture's ordinary connection and replicated-ID observer do not
replace the attended late-join check.

## MS-BUILD-CANCEL

Interrupt a nonempty partial build. The fourth-generation fixture exercises
the host's forced shutdown while later placements are still pending. Require
zero survivors, client removal and no further creation when a cancelled
builder is polled. In an attended composition, also exercise stop and timeout
during combat construction; combat placement must not have begun.

## MS-BUILD-FAILURE

Use an enabled placement with a missing prefab and confirm assembly compilation
refuses it with the source label. Then use a valid prefab whose root lacks
replication after an ordinary placement, and confirm arena activation fails,
the partial match is disposed and subsequent selection can recover. Keep these
failure examples in an unpublished composition. A disabled group containing
an incomplete placement must remain inert and must not prevent compilation.

## MS-BUILD-AUTO-AUTHORING

Use Everon's Skau Point and a warm-up area with authored content enabled and
the active layer unlocked. Place, delete and replace props, then edit instance
settings, including a scripted component and nested object/array values. Wait
longer than two seconds and require no snapshot export or generated-file
changes. Select the area or one of its descendants and run **Refresh Arena
Snapshot**. Require one `MS_ARENA_SNAPSHOT event=complete` for that area, with
the complete captured placement set and settings. Save the world and Play.
Observe the authored settings on the rebuilt props.

Run the plugin again without edits and compare the generated directory. Require
`changed=0`, `receiptChanged=0`, stable resource `.meta` identities, stable
component identities and unchanged authored settings. Move, rotate and scale
props or their group and refresh again; require `changed=0` and
`receiptChanged=0`. Place two props with identical settings and require them to
share one generated prefab. Idle editor frames must leave generated files
untouched. Nested group transforms, native prefab
children and additional map-authored inventory children must survive without
duplicates or physical organizational parents. Pure scenery remains outside
arena discovery; warm-up discovery includes it.

For a selected-area refresh, lock the area's layer and check the unlock
message. Repeat with the active layer locked. With both layers locked, run
each all-area command. Verify every area completes and the original layer
locks and active layer are restored. A successful refresh leaves no temporary
entities in the saved world. When the receipt changes, publication updates
the area's reference in one edit action.
Selecting an unrelated entity must explain what selection is required.

Start a host with a saved structural edit that has not been refreshed, or with
a missing snapshot. Require `arena_content_snapshot_stale`, no match creation
and no retirement of originals. Instance settings alone do not change the
structural receipt; until explicitly refreshed, they use the previous snapshot.
Restore through the plugin and save before the next hosted check. Keep failure
edits in an unpublished composition.

## MS-BUILD-AUTO-SAME-SESSION

Use a private copy of the production world and generated output directory.
First refresh into a fresh output directory so the receipt and placements need
initial registration. Require a complete snapshot with no `Wrong GUID/name`
errors, and verify each saved reference matches its resource's `.meta` identity.
Require no surviving temporary entities after successful or failed refreshes.
During initial registration, require `event=preparing` followed by exactly one
completion. Issue a second request before registration finishes and require one
refusal without disturbing the first request. Check native resource-build
output after completion as well as the export call itself; a GUID warning
moved into a later receipt build is still a failure. Require unchanged editor
entity counts between preparation and continuation, and no preparation entity
in a saved private world or undo history.

Cancel preparation, remove its area, switch worlds, and enter Play in separate
private runs. Require no further export from the cancelled request and allow a
subsequent valid request to complete. A registration timeout must release the
pending request without publishing a complete receipt for newly created paths.
Preparation creates prefabs only for content that has no generated file;
existing generated files are never written. A new receipt is created after
registration, and only when no receipt with that content exists. Publication
then changes only the area's snapshot reference.
Keep one Workbench process running for the entire sequence, with no script
reloads or resource reimports. Start a match to load snapshot and placement
resources, then return to edit mode. For both an arena and a warm-up area:

1. Change instance settings, including a scripted component and nested values.
2. Add a child, then remove it on a later cycle. Require the addition to
   create one new generated prefab for the changed prop, leave every
   previously generated file unchanged on disk, and create a new receipt that
   references the new prefab. Require the removal to reuse the earlier prefab
   and receipt with `changed=0` and `receiptChanged=1`, with no native crash.
3. Replace a captured root with a different prefab/class, add and remove props,
   and exercise an empty area followed by adding a prop.
4. Run **Refresh Arena Snapshot**, save the world, then Play after each edit.
5. Finish with repeated unchanged refreshes and another Play cycle.

Require startup to reach live play in the same process after every successful
refresh. Inspect the spawned class, authored settings, children and transforms;
loading a new resource handle alone does not prove the cached source was
updated. Require stable GUIDs for every generated path that stays referenced,
including the receipt. New content, including each new receipt, uses the
native template creator; no generated file is written in place.
Repeated captures must preserve native-child classification and the complete
placement set.

Interrupt a refresh during preparation. Require the previous receipt and its
files to remain intact, and startup to use the previous snapshot while the
structure is unchanged or to report `arena_content_snapshot_stale` once it
changed. Complete the refresh, save and require the next Play cycle to succeed
in the same Workbench process. After saving, run **Remove Unreferenced Arena
Snapshot Files**; require only the area's generated files that no saved or
loaded reference reaches to be deleted, the referenced receipt and every prefab
it reaches kept, and the next Play cycle to succeed. Keep temporary failure
edits outside the final authored composition.

## MS-BUILD-AUTO-SKAU

Prepare a private session as above, then run the acceptance runner with
`-AutoArena -PlayOnly -ShowClient`. This selects Skau Point through the normal
compiler and repeats its playlist entry; it does not install the marker fixture.
Require all captured roots on authority and client, and inspect the props with
normal movement or the diagnostic free camera. Enter and drive the BRDM,
interact with the emplacement's loose ammunition and check native collision.
Record the reviewer's observations separately from telemetry.

Create `server/profile/MSContentValidation/damage.txt` in that session to destroy
the first ship wreck. Require a native ruin on both peers and an ownership
adoption event from the source's registry. `move.txt` can move the first vehicle
for an automated movement exercise; do not use it while a reviewer is driving.
Request `rebuild.txt` while the reviewer occupies the BRDM. Require compartment
exit before body retirement, followed by zero remaining registered entities,
client removal of previously observed roots and ruins, and a new complete
generation at original transforms with restored wreck health. For a repeatable
occupied-seat exercise, `occupy.txt` requests that the test character enter the
BRDM through the native owner RPC; require `event=occupied` before rebuilding.
Check that RainbowVeil's curtains return after the transition. Finish using
`stop.txt`. Repeat with a late join after the initial authored originals were
retired.

This check covers captured gameplay assemblies and native building ruins.
Client-local particles, small debris and terrain objects outside the arena
tree are not part of the assertion.

## MS-BUILD-AUTO-ROTATION-JIP

Prepare a private session with `-WarmupSeconds 10 -LiveSeconds 600`, then run
the acceptance runner with `-RotationLateJoin -ShowClient -DurationSeconds 420`.
This option selects the authored Skau Point and Vanilla entries and pins the
test selector's draws to visit Skau Point, Vanilla, then Skau Point. It implies
`-AutoArena -PlayOnly`; it does not modify the shipping playlist or enable
automatic capture on additional arenas.

The runner requires a nonempty snapshot receipt for each arena. With Skau
Point live, it moves the first vehicle, destroys the first wreck and connects
the client after the ruin appears. The client must find no authored originals
at Skau Point and see the surviving combat roots, replacement ruin, match
root, Arena and Actors layers, and current curtain settings. The Warmup layer
must be gone before combat construction.

After client readiness, the runner advances through normal teardown to
Vanilla and then back to Skau Point. Vanilla's captured props sit in a
scaled group beneath a scaled arena; inspect them on the visible client at
their authored positions and sizes. Require zero survivors in each retired
registry, removal of all observed old content and ownership roots on the
client, and removal of the old ruin. Each arena must present an outer wall.
The returning Skau Point must restore every receipt placement's transform and
initial health value.

Use the visible client to inspect the curtains and returning props. The runner
waits sixty seconds after readiness at each stop when `-ShowClient` is explicitly
set (otherwise ten seconds at the first two and twenty at the final stop).
It then requests normal final teardown
and verifies cleanup on both peers before closing only its own processes.
Closing the client early requests teardown but leaves rotation acceptance
incomplete. Record visual observations separately from the native telemetry;
mesh counts alone do not establish appearance.

## MS-BUILD-AUTO-CLEANUP-SAVED-REFERENCE

Use a private copy of Everon with the full Vanilla authoring and a separate
generated output directory in the same add-on. Refresh and save snapshot A.
Change a captured prop so the next refresh creates snapshot B and an exclusive
replacement prefab, then refresh without saving. Verify the saved layer still
names A, the editor names B, and no loaded editor entity references A or its
exclusive prefab. Search the add-on's saved authoring to confirm the private
layer is A's only root reference.

Run **Remove Unreferenced Arena Snapshot Files**. Require both snapshots and
their dependencies to remain byte-for-byte unchanged. Save B and verify the
saved layer's reference changes. Repeat cleanup and require A's receipt and
exclusive prefab, including their metadata, to be removed while all files
reachable from B remain unchanged. This isolates saved-file retention from
the editor-reference scan.

## MS-BUILD-AUTO-CLEANUP-LOADED-RESOURCES

Keep one Workbench process running throughout this sequence, with no script
reloads or resource reimports. Use the private world and output above. Refresh
and save A, then enter Play and wait for Vanilla's full snapshot content to
be constructed. Verify the receipt and its distinct placement prefabs load
successfully. A temporary probe can retain native Resource handles and record
their file paths to establish that the resources remain loaded through cleanup.

Return to edit mode and wait for the world's entity initialization to finish
before making another edit. An edit-mode flag alone does not establish that
the transition is complete. Change a captured prop, refresh to B and save. Before
cleanup, require the old receipt and exclusive prefab to have loaded handles
and no remaining saved or editor references. Run cleanup, verify their files
and metadata disappear, and inspect subsequent native resource-database output
for failures. Require the retained handles to remain valid after file deletion.
Run cleanup again and require no additional removals. Enter Play using B and
require the complete snapshot to construct in the same process without missing
generated resources or a native crash.

Close the private session and reopen its saved world in a fresh Workbench
process. Require B to load and construct again, with matching registered
identities for its receipt and prefabs. Remove temporary probes and validation
worlds after the run; keep production authoring and generated resources intact.

## MS-BUILD-AUTO-REFRESH-PLAY-CONTROL

In a fresh Workbench process, open the private saved Vanilla composition and
enter Play. Wait for complete construction, stop, and wait for editor entity
initialization to finish. Refresh without changing the authored props, then
enter Play again. Do not run cleanup or retain diagnostic resource handles in
this control. Require unchanged snapshot identity, no temporary editor entities,
and complete construction on the second Play run. Repeat with a changed prop.

Use this control when a Play run after cleanup fails. A crash that also occurs
without cleanup does not establish that file deletion caused it. Conversely,
successful file deletion and valid resource handles do not establish that the
next Play transition is safe.

## MS-BUILD-AUTO-REFRESH-CHILD-NAMES

Include named, map-added children beneath a captured prop in the private world.
Record their authored names and verify that the exported prefab preserves them.
Run Play, stop and wait for editor initialization, refresh again, then Play in
the same process. Require stable snapshot identity on an unchanged refresh,
matching editor entity counts before and after refresh, working name lookups
for the original arena, and complete snapshot construction. Repeat with a new
named child and require only that prop's generated prefab to change.

Temporary clones must retain their unique editor names during transform and
component edits and when deleted. If authored names are applied to their
container metadata for serialization, restore the editor names before any
subsequent edit or deletion, including when template creation fails.
