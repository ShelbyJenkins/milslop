# Jumping Duckmobile

Jumping Duckmobile adapts the UAZ from The Duckmobile MANW_2025 (65DAF0F75569809D)
and uses Lift, Boost, Race (20A292D50A16BAD4) for wheel lift, amphibious boost and jumps.
`Prefabs/Vehicles/Duckmobile/DKM_Duckmobile.et` is that vehicle with fixes;
`DKM_JumpingDuckmobile.et` adds damage, paint, a boost and jumps. The add-on's
only Game Master entry, Jumping Duckmobile (Randomized), places the yellow Jumping
Duckmobile or one of the color prefabs in `Variants` at random; each color prefab
sets only Paint Color and its name.

The shallow buoyancy depth offset steadies the duck at the waterline, and
stronger lift helps it surface after a steep river entry. The offset also
affects water resistance, so tune forward and sideways drag with it.

The shell sits higher and farther back to clear the canopy's interior
lighting. Both axles have 10 cm more droop than the UAZ. Wheel radius,
visual scale, centre differential ratio and brake torque share a multiplier
to preserve road gearing and braking at the tread.
The Duckmobile has more engine torque and rear tyre grip than the UAZ. Its
sound list leaves out the Workshop dampers sound, whose signals and samples no
longer exist; the wheels and suspension sound like the base UAZ. The `Parts`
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

In the Jumping Duckmobile, hold the left mouse button with the engine running
to boost and press Left Ctrl to jump. W/S chooses boost direction, then travel direction, defaulting forward
at rest. With driving assistance set to None, the selected gear chooses direction
instead and neutral prevents boost. Boost supplies missing throttle; the bar at
the bottom right shows the charge. Jump from ground or water, including when
overturned. Press again during ascent to add a second metre to the apex.
Holding through an empty supply waits for a full refill, while releasing and
pressing again spends what has recharged. Tune engine and wheel boost on land
and body thrust in water on the amphibious boost component. The jump component
sets jump speed, height and cooldown.

In a standalone checkout, add `JumpingDuckmobile.gproj` in Workbench and
open `Worlds/Testing/DKM_DuckmobileTest/DKM_DuckmobileTest.ent`.

`Open-World-DKM_DuckmobileTest.cmd` opens the test world, which parks one of each
beside a player spawn; the sea past the pad's edge has no bottom.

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
| Category | Vehicles |
| Tags | vehicles duckmobile amphibious boost jump |
| Visibility | Public |
| Version | 1.0.0 |
| License | Arma Public License (APL) |
| Change notes | Initial release with Duckmobile fixes and a paintable variant with boost, jumps, and vehicle damage. |
