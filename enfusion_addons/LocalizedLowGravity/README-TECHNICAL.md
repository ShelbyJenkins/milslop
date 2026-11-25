# Localized Low Gravity

Placeable sphere and polygon low-gravity zones, with optional current.
The runtime add-on depends only on Arma Reforger.
Add this project's existing GUID `922E53352F3F4A35` as a dependency to reuse
gravity in another project. Mil Slop Core, Everon and RainbowVeil consume this
project; the gravity prefabs do not require them.

`Prefabs/Gravity` contains `LLG_LowGravitySphere.et` and
`LLG_LowGravityPolygon.et`, each with `_Current` and `_Radial` variants.
The polygon defines the liftoff region; Blend Distance extends outward around
its sides, top and bottom without moving that region. Sphere Radius defines
the outer edge, with its blend inward. Across the blend, gravity fades to
Gravity Scale; past the liftoff surface, characters, vehicles and buoyant
bodies rise to their lift height and hover. Upward momentum adds to lift and
can carry them higher. Flow pushes only below its configured horizontal speed
and preserves sideways momentum. Unequal hull-point lift uses the native
physics pose; flow acts through the centre of mass.
A ragdoll floats too: every machine simulates its own copy and lifts that
copy's bones. Flow does not carry a ragdoll; the zone slows it to rest, because
the engine ends a ragdoll only once it is still.
A quiet base-game electrical hum plays locally inside these zones, including
their blend. Its volume follows the strongest blend at the listener;
overlapping fields share one loop, and leaving the field stops it.

The `AA_` prefab names, component names, paths and resource GUIDs are retained
so existing worlds and arena snapshots keep their fields. The shared geometry,
subject roster and lift helpers also retain their `RV_` class names; RainbowVeil
uses them through its dependency. See [placement and tuning](docs/authoring.md).

The sphere prefabs in `Prefabs/GravityAreas` provide a gravity-only field with a
uniform preset and a spatially modulated variant, with selected editor previews
and runtime debug drawing off.

These gravity-only spheres sample each rigid body's centre of mass and change
acceleration as objects move, without hull-point buoyancy, a target altitude,
boat leveling or world-global gravity changes. Native trigger queries discover occupants;
callbacks maintain membership, and the force loop updates registered bodies.
See [physics and wind](docs/physics.md).
An optional body component synchronizes gravity correction to native physics
steps for authored props; ordinary bodies retain the generic field path.

Players, AI and equipment attached beneath them are excluded from these
gravity-only spheres. Research into native character gravity is in
[native-gravity research](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/LocalizedLowGravity/docs/player-gravity-research.md). Start a fresh Play
session after recompiling - an old running session can retain the old
scripts.

The engine ends a dead character's ragdoll after 25 to 30 seconds. The body
hangs at its last position until cleanup.

## Workbench

Add `LocalizedLowGravity.gproj` in Workbench or use the Mil Slop project launcher.
The [diagnostic worlds](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/LocalizedLowGravity/TestContent/README.md),
[rope sandbox](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/LocalizedLowGravity/RopeTest/README.md), and
[validation procedures](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/LocalizedLowGravity/docs/validation.md)
are in Mil Slop.

## Workshop listing

| Workbench field | Draft value |
| --- | --- |
| Project name | Localized Low Gravity |
| Summary | Local gravity and current zones for scenarios, with lift fields and gravity-only spheres. |
| Description | [Workshop description](README.md) |
| Category | Miscellaneous |
| Tags | gravity physics scenario environment workbench |
| Visibility | Public |
| Version | 1.0.0 |
| License | Custom: Community Code License ([license.txt](license.txt)) |
| Change notes | Initial release with sphere and polygon lift zones, current presets, and gravity-only spheres. |

Follow the shared [publishing procedure](https://github.com/ShelbyJenkins/mil-slop/blob/main/docs/development/publishing.md).
