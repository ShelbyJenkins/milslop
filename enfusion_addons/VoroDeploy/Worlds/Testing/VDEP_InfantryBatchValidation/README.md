# Infantry batch spawn validation

This playable world submits infantry through the real VoroDeploy service and
leaves the spawned bodies standing for inspection. It uses the ordinary queue,
world-authored zones, ground and collision queries, frame pacing, and commit
callbacks. The test materializer creates base-game riflemen at the returned
transform and disables AI movement; it never corrects their position or facing
after creation.

For repeated performance measurements and tuning, use the separate
[infantry batch benchmark](../VDEP_InfantryBatchBenchmark/README.md).

## VDEP-OBS-INFANTRY-BATCH — Real bodies form inward-facing batches

One local observer, the VoroDeploy project, and the included `MpTest_Basic`
world are sufficient for this check. The native FFA spawn flow supplies the
observer. This is an isolated placement test, with no Aggressive Loitering match
or bot-population controller running.

This fixture explicitly sets the service's **Maximum Frame Paced Batch Size**
to 32 so the authored transaction cases can run. Ordinary worlds default to
one; that production limit is covered by the geometry validation suite.

1. Open
   `$VoroDeploy:Worlds/Testing/VDEP_InfantryBatchValidation/VDEP_InfantryBatchValidation.ent`
   in World Editor. In an Mil Slop checkout, `Open-World-VDEP_InfantryBatchValidation.cmd`
   opens the same world.
2. Use **Play inside viewport** or **Play in fullscreen**. Wait for the observer
   to spawn. The test starts automatically after the service and observer are
   ready, with a short pause before submitting the requests.
3. Inspect the labeled areas ahead of the observer. They exercise solo, pair,
   four-member, and eight-member spawns, including the minimum and maximum
   authored neighbor spacing. Each receives one extra request: the full batch
   faces inward and the overflow spawns individually facing its zone's arrow.
   The solo case produces two independent spawns. Both ordinary and round-start
   request timing are exercised.
4. Wait for every label to turn **PASS** and the console to contain
   `VDEP_INFANTRY_BATCH_TEST event=complete result=pass`. A case failure prints
   its team, check, and member; readiness or spawn timeouts produce a failed
   completion. An absent completion is not a pass.
5. Walk around the retained bodies. Check that their displayed forward arrows
   agree with their actual body orientation and that each batch forms a ring
   around an empty center. Leave the bodies alone until the automated checks
   finish. Stop play to remove the subjects and close the test session; play
   again to repeat the run.

The labels show requested and effective neighbor spacing, ring diameter, and
committed requests. The narrow-spacing case must use the infantry clearance
floor rather than overlap the bodies. Eight-member cases must exceed the
arena's default batch cap. The runner checks request identity and FIFO order,
full-batch existence in one server frame before publication, actual creation
transforms, retained transforms after one second, ring geometry, clearance, and
the separate overflow spawn. It does not call the formation helper to create
its own expected positions.

## Change a case

Select a child `VDEP_TeamSpawnRegionEntity` beneath `VDEP_InfantryBatchArena`.
Change its **Maximum Batch Size**, **Batch Neighbor Distance**, or **Spawn
Facing Direction** before playing. The runner reads those authored settings
and submits that count plus one. Its actor profile remains standard infantry.

For the upper batch-size limit, change an eight-member zone to 32 with 1.5 m
spacing. The included zone has room for that ring and its overflow. Play and
inspect the actual ring. A run explicitly requires the requested full batch:
a smaller safe prefix is a test failure even though it is a valid capacity fallback during
normal gameplay.

To check that the test detects an incompatible area, shrink one zone until its
full clearance circle cannot fit. That case must fail through a smaller-prefix
check or bounded timeout, and the overall result must fail. Restore the zone
before the next positive run.

## Scope

The automated verdict measures server-side creation and placement of real,
unpossessed infantry. A dedicated process can run the same measurements without
waiting for a local observer, but the labels and debug arrows are drawn only
on a graphical host. Remote clients can inspect the replicated bodies.

Human possession, initial camera facing and human/bot batch separation still
require an attended Aggressive Loitering session. Use [AL's zone batch check](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/MilSlopCore/docs/AggressiveLoitering/systems/players/endless-respawn/validation.md#al-obs-spawn-batch-zone--zone-settings-govern-real-infantry-batches)
for those paths. Passing this isolated world does not substitute for that check.
