# Track Props technical guide

Project ID `TrackProps`, GUID `AB3928825CFD4AC8`. The project depends on
Arma Reforger and [Surface Text](../SurfaceText/README.md).

## Authoring

- `Prefabs/Props/Tires` contains loose tire stacks and plain, striped, and
  arrow barricades. Use **Flip Arrows** on an arrow barricade to reverse its
  direction.
- The boards release when any stack loses its last in-place tire or a board
  breaks. **Settle Timeout** gives the parts time to settle before the server
  helps a supported barricade sleep.
- `Prefabs/Props/Ramps` contains terrain-fitting duckboard ramps and wooden
  car and boat jump ramps.
- Tune tire mass and damping on `MS_Tire_BTR70_Realistic.et` and friction in
  `Materials/Tires/MS_TireRubber.physmat`. Keep the surface reference in
  `MS_TireRubber.emat` so the engine loads the physics material.

## Game Master

`Configs/Editor/PlaceableEntities/TrackProps.conf` lists the
`PrefabsEditable/Props` entries, and this add-on's `EditorModeEdit.et`
override registers the list. Each entry adds a replicated root where the
product prefab has none. A Game Master move resets the root's transform on
every machine: barricades and stacks carry their detached boards and tires,
and ramps refit their hidden wedges.

## Tire barricades and AI navigation

In Arma Reforger 1.9.0.42, an M998 following a native move waypoint hit
`MS_Tire_BTR70_Barricade.et` on both an Everon airfield and a mapped road.
After a local navmesh and road-network rebuild, the M998 reached the same
waypoint without contact at each site. Its centre passed 17.7 m to one side
of the barricade centre on the airfield and 3.6 m on the road. A driver
already en route also detoured after a rebuild. Direct race steering follows
the authored course line.

All 12 tires and both boards already supplied navigation geometry. At spawn,
`SCR_AIWorld.GetNavmeshRebuildAreas` returned one area with `redoRoads` set.
After the parts detached, the parent returned zero areas. Removing all parts
left the crossing blocked until `RequestNavmeshRebuildAreas` refreshed the
saved area.

For a future race integration, capture the bounds and road flag on the server
before detachment. Group adjacent barricades and refresh each affected area
after placement and final removal, before native drivers need it. A broken
barricade can still leave tires in the lane. The frame-time cost of rebuilding
a row remains unmeasured.

## Release checks

In a hosted Mil Slop race, knock a barricade apart. Check the settled
positions on a late-joining client, then check that arena teardown removes all
parts and the next round restores the barricade. Observe the painted variants,
loose tire stacks, and ramps in use with a client connected. Place, move, and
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
| Change notes | Initial release with loose tire stacks, plain and painted physics barricades, ramps for cars and boats, and rectangular and feather finish flags, all placeable in Game Master. |
