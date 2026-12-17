# Track Props technical guide

Project ID `TrackProps`, GUID `AB3928825CFD4AC8`. The project depends on
Arma Reforger and [Surface Text](../SurfaceText/README.md).

## Authoring

- Use `MS_Tire_BTR70_Stand.et` for a stack on a weighted post and
  `MS_Tire_BTR70_pile.et` around an existing post.
- Align each barricade and stack to its support in Workbench. The frame and
  lower tires share one native rigid body. The top tire of each stack has its
  own native body and a hollow collider that fits around a post.
- Use **Flip Arrows** on an arrow barricade to reverse its direction.
- In World Editor, a red **Bad placement** marker appears above a barricade or
  stack if its colliders overlap a fixed object. The marker updates as you move it.
- In Mil Slop Everon, **Validate Server Startup** rejects a barricade or stack
  whose authored colliders penetrate a fixed object by more than 2 cm. Server
  startup runs the same check. The error identifies the placement and the
  obstruction. Clear the overlap and refresh the area's snapshot after moving
  an authored prop.
- `Prefabs/Props/Ramps` contains terrain-fitting duckboard ramps and wooden
  car and boat jump ramps.

## Game Master

`Configs/Editor/PlaceableEntities/TrackProps.conf` lists the
`PrefabsEditable/Props` entries, and this add-on's `EditorModeEdit.et`
override registers the list.
The server refits duckboard ramps and sends clients the hidden boxes' positions,
orientations and sizes.
The wooden jump's entry fits locally and stays outside the parent's replication
node so it can be removed independently.

## AI navigation

In worlds with native vehicle navigation enabled, dedicated model colliders
define the navmesh footprints of barricade boxes and weighted stack poles.
Tires use ordinary prop collision layers. A nearby navmesh rebuild can pick
them up the same way it picks up stock props.
The authority refreshes each obstacle's footprint when it spawns, settles
in a new position for half a second, or is removed. Nearby changes merge,
and the queue submits at most one area every 50 ms.

Native drivers can still follow a mapped road through a tire prop. Rebuilding
the loaded road network can crash the server when a driver starts a route.
Direct race steering follows the course line.

## Release checks

Play `TP_TireHill` in TestContent and use the S105 to check contact with the
barriers on the slope.

In a hosted Mil Slop race, move a barricade and a stack with a car. Check their
settled positions on a late-joining client. Check that arena teardown removes
the props and the next round restores their authored placements. Observe the
painted variants and ramps with a client connected. Place, move, and delete
each Game Master entry with a client connected.

Build the selected revision in Workbench and retain the build and hosted
validation results against that revision. Release after Surface Text is
available, with the matching Core and Everon updates so the moved resources
have one owner.

## Workshop listing

| Field | Draft value |
| --- | --- |
| Project name | Track Props |
| Summary | Build race courses with movable tire barricades and stacks, ramps for cars and boats, and checkered finish flags. |
| Description | [README.md](README.md) |
| Category | Miscellaneous |
| Tags | props racing tires barricades ramps |
| Visibility | Unlisted |
| License | Custom: Community Code License ([license.txt](addon/license.txt)) |
| Version | 1.0.1 |
