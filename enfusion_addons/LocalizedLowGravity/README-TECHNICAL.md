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
Each machine simulates its own copy of a ragdoll and applies the same lift
to every bone. The zone slows the ragdoll to rest even in a current so
the engine can end the ragdoll once it is still.
A quiet base-game electrical hum plays locally inside these zones, including
their blend. Its volume follows the strongest blend at the listener;
overlapping fields share one loop, and leaving the field stops it.

RainbowVeil uses the shared `RV_` geometry, subject roster and lift helpers
through its dependency. See [placement and tuning](docs/authoring.md).

The sphere prefabs in `Prefabs/GravityAreas` provide a gravity-only field with a
uniform preset and a spatially modulated variant, with selected editor previews
and runtime debug drawing off.

These gravity-only spheres sample each rigid body's centre of mass and change
acceleration as objects move, without hull-point buoyancy, a target altitude,
boat leveling or world-global gravity changes. Native triggers track occupants.
The field applies gravity and wind to registered bodies each physics step.
See [physics and wind](docs/physics.md).

Players, AI and equipment attached beneath them are excluded from these
gravity-only spheres. See [native character gravity](docs/player-gravity-research.md).
Start a fresh Play session after recompiling so it loads the current scripts.

The engine ends a dead character's ragdoll after 25 to 30 seconds. The body
hangs at its last position until cleanup.

## Workbench

Add `addon/LocalizedLowGravity.gproj` in Workbench or use the Mil Slop project launcher.
The [diagnostic worlds](TestContent/README.md) and [rope sandbox](RopeTest/README.md)
live in separate projects. See [gravity field validation](docs/validation.md).

## Workshop listing

| Workbench field | Draft value |
| --- | --- |
| Project name | Localized Low Gravity |
| Preview Image | [localized-low-gravity-cover.jpg](docs/art/workshop/localized-low-gravity-cover.jpg) |
| Screenshots | None |
| Contributors | None |
| Summary | Local gravity and current zones for scenarios, with lift fields and gravity-only spheres. |
| Description | [Workshop description](README.md) |
| Category | Miscellaneous |
| Tags | gravity physics scenario environment workbench |
| Visibility | Unlisted |
| Version | 1.0.1 |
| License | Custom: Community Code License ([license.txt](addon/license.txt)) |
| Change notes | Restored vehicle lift after network corrections. Gravity and wind now follow physics steps, and lift acts evenly across ragdolls. |
