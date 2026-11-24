# Authoring gravity areas

Add LocalizedLowGravity (`922E53352F3F4A35`) as a project dependency.

## Lift zones and current

Place `LLG_LowGravitySphere.et` or `LLG_LowGravityPolygon.et` from
`Prefabs/Gravity`. The `_Current` variants add a heading and speed; `_Radial`
variants flow away from or toward the entity's origin. Tune the zone and flow
components in Object Properties.

For polygons, draw a closed liftoff outline with the Vector Tool (V). Height
extends the liftoff prism above its highest point and below its lowest point.
Blend Distance grows the transition outside its sides, top and bottom without
moving the liftoff region. For spheres, Radius is the outer edge and the blend
lies inside it. Selection shows liftoff in amber, the outer edge in blue and
flow in green. Lift Height and Vehicle Lift Height set hover clearance above
ground, water or fixed objects; incoming upward momentum can carry bodies higher.

## Gravity-only spheres

The prefabs in `Prefabs/GravityAreas` adjust gravity without hover or current.
The uniform sphere is the simple starting point; the modulated variant retains
the spatial up/down field. They share the existing field component, have no visible runtime mesh,
and do not add a physical obstacle. Characters and their held equipment are
excluded while player-gravity research is paused.

Existing `LLG_LowGravityVolume.et` instances remain compatible. They keep their
saved settings, including runtime debug drawing; there is no required migration.
The internal `LLG_GravityTrigger.et` is not a placement prefab.

## Place and tune a sphere

1. Stop Play and recompile scripts or reopen the LocalizedLowGravity project.
   In another project, add LocalizedLowGravity as a dependency first.
2. Drag `LLG_GravityArea_Sphere.et` from the Resource Browser into an editable
   world layer. Give each instance a descriptive name in the hierarchy.
3. Move the entity to the sphere's centre. Its Y position matters: a sphere
   centred on the ground extends halfway below it. Rotation has no effect.
4. Select `LLG_LowGravityVolumeComponent` in Object Properties. At
   entity-instance scope, set `01 Volume / m_fRadius` in metres. Leave entity
   scale at one; the field uses a world-space radius, not mesh scaling.
5. Set `m_fGravityMultiplier`: one means normal gravity, 0.2 means one fifth,
   and zero cancels downward acceleration without stopping existing motion.
   Set `m_fEdgeBlendDistance` for the transition back to normal gravity at the
   outside boundary. This shell lies inside the authored radius.
6. While the entity is selected and visible, the editor preview outlines the
   outer boundary in blue and the full-effect interior in amber. The space
   between them is the transition shell. Disabled areas appear grey. Set
   `07 Authoring / m_bDrawEditorPreview` off to hide the preview.
7. Save, start Play, and move or drop a dynamic prop through the area. The
   placement presets have runtime debug drawing and activity logging off;
   opt into either under `06 Debug` when inspecting behavior.

An ordinary static scenery object will not become dynamic just because it is
inside a field. Use a prefab with an enabled dynamic rigid body; ordinary
dynamic props and vehicles need no special gravity handler attached to them.
The centre of mass determines the effective boundary, so a long hull can stick
outside the sphere while its single rigid body remains affected.

For an authored body that needs smoother correction, such as a tethered hull,
add `LLG_GravityBodyComponent` to that body's prefab. It uses the body's actual
simulation step instead of the area's fallback force timer. Do not add it to
characters. See [physics-step behavior](physics.md#optional-native-physics-step-updates)
for shared exclusions and the limits of this new path.

For the spatial field, place `LLG_GravityArea_Sphere_Modulated.et` or edit
`03 Spatial Field` on a uniform sphere. Variation is measured in percentage
points of normal gravity: base zero with variation 0.05 has both upward and
downward patches. Wavelength sets their spatial size. This is gravity
modulation as objects move, not buoyancy, a wave animation or a height target.
The pattern is aligned to world X/Z and offset by the area centre. Both
placement presets leave wind coupling off, so they add no horizontal drag.

## Larger and irregular areas

Spheres are the lowest-work shape: one point and one radius, with no outline,
height range or rotation to manage. Duplicate and overlap uniform spheres with
matching settings for a rough larger footprint. Effects do not add together:
the existing selector uses the greatest interior blend, with the first
registered zone winning exact ties. Avoid relying on tied zones with different
settings for authored priority. Modulated spheres have separate pattern origins,
so switching winners can change the sampled patch; this is not seamless field
stitching. Each sphere also has its own native discovery query.

These gravity-only fields are spherical. Use the polygon lift prefabs above
when an area needs a closed outline and independent height.

## Check the result

Use the [authoring comparison world](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/LocalizedLowGravity/TestContent/tools/Open-World-LLG_GravityAreaAuthoringTest.cmd)
for the two placement presets beside an outside control. Its crate-only motion
probes give each body an initial velocity and report motion; no player input
driver is installed. Stop/restart Play to reset the fixtures. Drag additional
prefab instances into this world to try placement, radius edits and overlap.
The fixtures use modest drop heights; they are not a high-speed collision or
continuous-collision-detection test.

Check preview updates, duplication, save/reload, entry/exit and disabled areas
in Workbench. Review [LLG-10](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/LocalizedLowGravity/docs/validation.md#llg-10-sphere-prefab-authoring) for
the current acceptance limits. Trigger discovery is periodic, not query-free;
very fast complete crossings can be missed. Hosted multiplayer and streamed
or runtime-spawned area lifecycle remain unaccepted. See
[field behavior](physics.md#zone-discovery) for those shared constraints.
