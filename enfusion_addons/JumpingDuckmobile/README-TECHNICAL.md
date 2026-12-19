# Jumping Duckmobile

Jumping Duckmobile adapts the UAZ from The Duckmobile MANW_2025 (65DAF0F75569809D)
and uses Lift, Boost, Race (20A292D50A16BAD4) for wheel lift, amphibious boost and jumps.
`Prefabs/Vehicles/Duckmobile/DKM_Duckmobile.et` is that vehicle with fixes;
`DKM_JumpingDuckmobile.et` adds damage, paint, a boost and jumps. Game Master
lists `DKM_Duckmobile.et` as Duckmobile (Repaired), apart from the Workshop
add-on's own two Duckmobile entries. Jumping Duckmobile (Randomized) places
the yellow Jumping Duckmobile or one of the color prefabs in `Variants` at
random; each color prefab sets only Paint Color and its name.

The shallow buoyancy depth offset steadies the duck at the waterline, and
stronger lift helps it surface after a steep river entry. The offset also
affects water resistance, so tune forward and sideways drag with it.

The shell sits higher and farther back to clear the canopy's interior
lighting. Both axles have 10 cm more droop than the UAZ. Wheel radius,
visual scale and centre differential ratio share a multiplier to preserve road
gearing. Brake torque scales with wheel radius and chassis mass, retaining
the UAZ's front-to-rear brake balance. The Duckmobile has more engine torque
and more tyre grip on both axles than the UAZ. Its
sound list leaves out the Workshop dampers sound, whose signals and samples no
longer exist; the wheels and suspension sound like the base UAZ. Its horn is a
copy of the base UAZ horn playing the Workshop quack, because the Workshop horn
was built on older signal versions. The `Parts`
prefabs are the Workshop decorations with the Hierarchy component an attached
part needs. The bread and the rear right door drop Workshop material
assignments their meshes do not use, and the flowerpot is a base-game multiphase
prop with destruction and replication on, so it can break and replicate.

The duck mesh asks for four collision materials its add-on does not ship. The
`bodymat`, `eyemat`, `irisesmat` and `mouthmat` game materials at this add-on's
root supply those paths and GUIDs. The body and bill use low-friction rubber.

The Duckmobile cannot be damaged and its shell stops bullets. The Jumping
Duckmobile's damage manager makes it take damage like a UAZ: bullets pass the
shell to reach the occupants, engine and wheels, an RPG sets it alight, and soon
after it is destroyed it disappears with its attachments, leaving the ejected
occupants. Crashes harm neither the duck nor its occupants, because the
Workshop's collision damage thresholds are out of reach. Paint Color on its paint component
colors the duck, the dashboard ducks, the body and the roof frame; the door window
frames keep the Workshop yellow.

Hold left mouse with the engine running to boost. On land, boost increases
engine torque and power. Water thrust acts through the centre of mass.
Left Ctrl jumps from ground or water, including
when overturned. Press again during ascent for a second jump. Each jump
recharges on its own. See
[Lift, Boost, Race](../LiftBoostRace/README-TECHNICAL.md#boost) for boost controls and tuning.

The driver predicts wheel and water launches. The server waits up to 100 ms
for the matching vehicle position, checks support and tracks both cooldowns.
At 26.5 mph on land, both peers launched on the same move, eliminating a
six-move lead and a 33 cm correction. Near 40 mph, forced corrections
sometimes erased part or most of the driver's jump while the server completed it.
In paired water launches near 9 mph, the upward correction was 14 cm
against 48 cm previously. Another launch corrected 58 cm horizontally and
49 cm upward. The driver reached the server's apex in all three.

With boost pressed at 17.3 mph, the driver lost 2.5–2.6 mph just before
splashdown in three of four local runs. Timing boost to buffered movement
avoided that loss in three repeats, with entry at 22.2–22.3 mph. Pressing
at immersion instead produced a 45 cm correction when `IsInWater()` differed
for three steps. Held boost resumes the server's curve after recharge.
The driver got 99.8% initial thrust on three restarts. A partial re-press
gave 22.7%, the level previously seen even after a full recharge.
Peak driver corrections in open water fell from 2.96–3.03 m to 1.98–2.04 m
in two 30 s runs per setup.

In a standalone checkout, add `JumpingDuckmobile.gproj` in Workbench and
open `Worlds/Testing/DKM_DuckmobileTest/DKM_DuckmobileTest.ent`.

`Open-World-DKM_DuckmobileTest.cmd` opens a test pad with bottomless water
beyond its edge. In the Hierarchy, select `DKM_BoostAndJumpTuning`, the blue
duck straight ahead of spawn.
Its `LBR_AmphibiousBoostComponent` and `LBR_JumpComponent` are editable in Entity
Properties. Edit `DKM_JumpingDuckmobile.et` to apply a tune to all jumping variants.

## Asset credits

The vehicles, parts and `DKM_DuckmobilePaint.emat` adapt [The Duckmobile MANW_2025](https://reforger.armaplatform.com/workshop/65DAF0F75569809D) by
CypherStalker under the Arma Public License, reusing its meshes and prefabs with
the changes above; the paint material starts from its yellow and the game
materials reproduce paths its duck mesh embeds. This add-on is therefore published
under the Arma Public License.

## Release checks

Build the production project and open the two-vehicle demo. In a hosted
Game Master session, place the randomized entry and drive the jumping
variant with a client connected. Verify boost, the second jump, paint,
and damage on both peers.

## Workshop listing

| Workbench field | Draft value |
| --- | --- |
| Project name | Jumping Duckmobile |
| Summary | Drive a repaired Duckmobile or use rechargeable boost and two jumps in the jumping variant. |
| Description | [Workshop description](README.md) |
| Preview Image | [jumping-duckmobile-cover.jpg](docs/art/workshop/jumping-duckmobile-cover.jpg) |
| Screenshots | [docs/art/workshop/screenshots/](docs/art/workshop/screenshots/) |
| Category | Vehicles |
| Tags | vehicles duckmobile amphibious boost jump |
| Visibility | Unlisted |
| Version | 1.0.0 |
| License | Arma Public License (APL) |
| Change notes | Initial release with Duckmobile fixes and a paintable variant with boost, jumps, and vehicle damage. |
