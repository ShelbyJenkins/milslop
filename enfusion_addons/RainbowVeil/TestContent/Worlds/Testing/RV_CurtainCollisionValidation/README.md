# Curtain collision throws

This is a native physics validation, not a performance benchmark. It builds a
2,048 m square curtain, 1,024 m tall and 0.5 m thick with `BuildWallVertices`,
`RV_CurtainWallMeshLayout`, `BuildWallSurfaces` and `AttachWallCollision`. The
collider is the production triangle mesh on each spatial chunk (`tiled_mesh`),
on the collision layers `Static | FireGeometry`.

The sphere fixture inherits the builder without starting the normal zone
consumer. It creates only the wall mesh/colliders and the test sphere; no other
RainbowVeil presentation or rule systems are started. The world also hosts the
rifleman and Humvee check, which builds its own wall and subjects; see
**Rifleman and Humvee blocking**.

## Run

1. Open `TestContent/tools/Open-World-RV_CurtainCollisionValidation.cmd` from RainbowVeil,
   or open `RV_CurtainCollisionValidation.ent` in World Editor.
2. Enter Play mode and filter the log for `RV_COLLISION_TEST`.
3. Wait for `event=complete` before reading the result. The run makes 96 wall
   throws and two controls, roughly a minute or two of simulation time. A
   paused simulation does not advance the run. A world pass also needs the
   `RV_GAMEPLAY_COLLISION` completion record; see **Run with the validation
   runner**.

A successful sphere run ends with:

```text
RV_COLLISION_TEST event=complete status=PASS seed=12345 passed=96 crossed=0 inconclusive=0 controls=2 requested=96
```

`event=start` or a successful script compilation alone is not a validation pass.
`status=FAIL` includes at least one crossing or inconclusive throw.
`status=ERROR` means fixture creation, the probe, or a control failed. Read the
completion record. Record the settings and observed outcome with the review that
requested the run.

## What each throw checks

- A real 1 kg dynamic sphere, 0.2 m in radius, receives one initial velocity
  between 10 and 30 m/s. No script moves it after launch. Gravity and damping
  are disabled to keep the selected height and isolate wall collision.
- Shots alternate directions across all four authored faces. The sample groups
  cycle through random face positions, actual chunk ends, height-band joins,
  and intersections of both joins. Join targets include exact joins and
  offsets of 5 cm to either side. Corners and global top/bottom caps are not
  included in this run.
- The harness observes the partitions passed into the production mesh builder.
  Its crossing planes and normals come from the separately authored square,
  rather than from a collision trace or the triangles under test. The targets
  are thrown at the tiled mesh only.
- The probe records position after every physics step, using the native body
  transform. A throw fails if the entire sphere crosses the far wall face
  plus a 2 cm tolerance, even if a later step takes it back.
- A pass requires physics steps, a contact with one of this fixture's wall
  chunks, arrival at the near face, and a final position on the launch side.
  Other contacts, no motion, no wall contact, or remaining embedded in the
  wall produce `INCONCLUSIVE`, never `PASS_BLOCKED`.
- Before and after the wall throws, a control shot above the top must cross
  the same kind of mathematical plane with no collision. This checks that a
  working simulation and detector can recognize unobstructed passage.
- Only one sphere exists at a time. It is deleted between throws. The wall
  and red failure markers remain until leaving Play mode; all owned resources
  are cleaned up when the validation component is deleted.

Orange wireframe shows the current sphere, a blue cross marks its aim point,
and persistent red crosses mark failed or inconclusive wall shots. These are
small relative to the fixture; use the logged aim coordinates to inspect them.
The log is the authoritative result, regardless of the current camera position.

## Repeat and scale

Select `RV_CurtainCollisionValidation` in edit mode and change its **Collision
validation** properties. The local random seed gives repeatable sample choices
without changing the game's global RNG. To reproduce a failure, keep the same
seed, dimensions, radius, speed range, throw count and CCD setting, then restart
Play. Each `event=throw` logs its index, category, aim, direction and speed;
the matching `event=result` logs the observed native position and contact count.
A run makes one pass of the configured wall throws and two controls against the
tiled mesh.

Increase **Wall Size** and **Wall Height** for longer/taller fixtures, or move
the owner to examine different world coordinates. Owner Y is the wall bottom;
the default 1,000 m elevation keeps terrain and props out of the trajectories.
Keep that clearance when relocating the fixture. Invalid dimensions fail setup.

The fixture's continuous collision detection (CCD) override is disabled by
default in script: it leaves the engine-created body's CCD behavior unchanged.
This world's layer turns it on. In the game client, which is where
`milslop/enfusion_addons/RainbowVeil/tools/Invoke-RVValidation.ps1` runs it, a fast sphere without CCD tunnels
through the 0.5 m wall between 60 Hz physics steps, on every collider this
fixture has built. With CCD on, a crossing points at a gap in the tiled mesh
rather than at discrete-step tunneling. Enabling the override calls
`EnableCCD`; the log records that requested setting, not a readback of the
engine's internal state. Retain the setting with any reported result. A pass
covers the sampled sphere sizes,
speeds, positions and simulation conditions. It does not establish vehicle,
character, projectile, inner Foliage-layer, cap, corner, occluder, or performance
behavior. A crossing is evidence for investigation; this test alone does not
identify whether a mesh gap, collision filtering, or discrete-step tunneling
caused it.

## Rifleman and Humvee blocking

A second entity in this world, `RV_CurtainGameplayValidation`, runs a short
native blocking check with a stock US rifleman and an M998 Humvee. It starts
with Play and runs alongside the sphere throws. The test prefabs in this
world's `Prefabs` folder inherit the game prefabs and add only an observer;
colliders, collision layers, mass and CCD stay as the game authors them.

It builds its own 2,048 m square wall, 1,024 m tall and 0.5 m thick, through
the production mesh and collision builder, and translates an actual chunk join
onto the flat `MpTest_Basic` ground. Each subject approaches a straight face
and that join perpendicular to the wall, from both sides: eight blocking cases.
One render-only control per subject must cross the same wall plane when
collision is absent.

The rifleman walks on continuous forward input through its stock character
controller. Its AI is deactivated so that route planning around the wall
cannot count as blocking. The Humvee settles, has its handbrake released and
receives one 20 m/s launch; it then coasts into the wall under normal vehicle
physics. Read `preContactSpeed` in each `event=result` line for its speed just
before the first wall contact.

The observer samples position after physics steps and every frame, using the
direct physics transform for the vehicle. A case fails when the subject gets
more than 0.75 m past the wall centre plane, even if it comes back. A blocking
pass needs real forward progress, more than ten samples and a final position
on the starting side. The rifleman must come within 0.9 m of the plane; the
Humvee must record native contact with a generated wall chunk. Ground contacts
do not count. Each case lasts five seconds after movement starts unless a
crossing ends it early.

A stalled subject is inconclusive, never a pass. A control that fails to cross
cleanly aborts the run. The completion record is:

```text
RV_GAMEPLAY_COLLISION event=complete status=PASS blocked=8 crossed=0 inconclusive=0 controls=2
```

`status=FAIL` includes any crossing or inconclusive case. `status=ERROR` is a
setup, subject or control failure. This check covers one character collider and
one vehicle model on the local machine. It does not cover AI navigation, a
connected player, multiplayer correction, other vehicles, angled impacts,
corners or elevated horizontal joins.

This wall is built at fixed coordinates, X -1024..1024, Z 128..2176 and
Y -100..924, whatever its owner's position. The sphere fixture's wall starts at
its owner's Y, so keep that owner at 1,000 m or higher or the sphere throws land
inside the gameplay wall. The world's only Play camera,
`RV_CurtainGameplayCamera` at 145 12 95, frames this ground-level check; read
the sphere results from the log.

## Run with the validation runner

From the repository root:

```powershell
./milslop/enfusion_addons/RainbowVeil/tools/Invoke-RVValidation.ps1 -World RV_CurtainCollisionValidation
```

The runner starts a game client on this world. The world passes only when both
completion records report a pass:

```text
RV_COLLISION_TEST event=complete status=PASS ...
RV_GAMEPLAY_COLLISION event=complete status=PASS ...
```
