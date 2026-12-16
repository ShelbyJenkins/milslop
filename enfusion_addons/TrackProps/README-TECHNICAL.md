# Track Props technical guide

Project ID `TrackProps`, GUID `AB3928825CFD4AC8`. The project depends on
Arma Reforger and [Surface Text](../SurfaceText/README.md).

## Authoring

- Use `MS_Tire_BTR70_Stand.et` for a stack on a weighted post and
  `MS_Tire_BTR70_pile.et` around an existing post. Both use hollow tires.
  `MS_BarricadeStack.et` is for barricade interiors only.
- Use **Flip Arrows** on an arrow barricade to reverse its direction.
- At spawn the server fits the base to the terrain or a fixed surface and
  checks for nearby obstacles. It preserves heading and can shift the frame
  by up to one base width.
- The base carries the packed tires’ mass and collision and replicates release.
  A direct hit at 8 m/s normal speed and 140 N·s or a 45° tilt frees the top three.
  Frame failure or a 90° tilt frees the rest. Released tires stay loose.
- Keep the lower and top tire boxes in slots 5 and 6 of `MS_BarricadeBase.et`.
  Start both on FireView to avoid contact with the tires during assembly.
- End caps attach rigidly to the base. Each board attaches to the base and
  both caps with damped springs allowing 15 mm of travel in either direction
  across the frame. **Break Impulse** defaults to 1,100 N·s per joint.
  Keep the floor, lips and caps behind the board faces. Tune ground grip in
  `MS_BarricadeGrip.physmat` and board friction in `MS_BarricadeSlide.physmat`.
  Keep the slide material on `MS_BarricadeSteel.emat` so it stays loaded for impacts.
- Sleeping barricades and grouped stacks on fixed ground switch to collision
  only. An impact of at least 50 N·s at 0.5 m/s or faster restores simulation.
- `Prefabs/Props/Ramps` contains terrain-fitting duckboard ramps and wooden
  car and boat jump ramps.
- Tune tire mass and standalone damping on `MS_Tire_BTR70.et`. Released
  tires use higher damping in `ApplyLoad`. Tune friction in
  `Materials/Tires/MS_TireRubber.physmat`. Keep the surface reference in
  `MS_TireRubber.emat` so the engine loads the physics material.

In four loose-stack impacts the driver's speed fell below 2 mph while the
server still measured over 5 mph. Keep vehicle support on released tires.
A tire lying flat supported a car for 1.58 s and an upright one for 3.73 s.

In `TP_TireHill` a driver joined 49 s after impact. The weighted stand and
four tires matched the server within 9 mm and 0.15° on both clients. The new
driver and server recorded contact with the same tire 17 ms apart. The parts
still moved slightly and the ground supported both cars. This leaves support
on a tire after joining unverified.

## Game Master

`Configs/Editor/PlaceableEntities/TrackProps.conf` lists the
`PrefabsEditable/Props` entries, and this add-on's `EditorModeEdit.et`
override registers the list. Each entry adds a replicated root where the
product prefab has none. A Game Master move resets the root's transform on
every machine. Barricades and stacks carry their detached frame pieces and tires.
The server refits duckboard ramps and sends clients the hidden boxes' positions,
orientations and sizes. All six boxes matched after loading and moving the ramp.
The wooden jump fits its entry locally. Keep the entry outside the parent's
replication node so it can be removed independently. The roughly 28 mm
difference in entry geometry had no observed effect on driving.

## AI navigation

For AI traffic, capture the affected bounds and road flag before detaching the
parts. Rebuild the navmesh and roads after placement and removal. The empty
parent provides no rebuild area. Direct race steering follows the course line.

## Release checks

Play `TP_TireHill` in TestContent and require `TP_IMPACT result=PASS`.
The S105 tests cover sliding, breakage, repeated hits and the Mount2Mount bend.
Other checks cover tilt, board loss at rest, the dock piles and a weighted stand.

In a hosted Mil Slop race, knock a barricade apart. Check the settled
positions on a late-joining client, then check that arena teardown removes all
parts and the next round restores the barricade. Observe the painted variants,
both stack types, and ramps with a client connected. Place, move, and
delete each Game Master entry with a client connected.

Build the selected revision in Workbench and retain the build and hosted
validation results against that revision. Release after Surface Text is
available, with the matching Core and Everon updates so the moved resources
have one owner.

## Workshop listing

| Field | Draft value |
| --- | --- |
| Project name | Track Props |
| Summary | Build race courses with impact-reactive tire barricades, loose tire stacks, ramps for cars and boats, and checkered finish flags. |
| Description | [README.md](README.md) |
| Category | Miscellaneous |
| Tags | props racing tires barricades ramps |
| Visibility | Unlisted |
| License | Custom: Community Code License ([license.txt](addon/license.txt)) |
| Version | 1.0.0 |
| Change notes | Adds tire stacks, barricades, ramps and finish flags. |
