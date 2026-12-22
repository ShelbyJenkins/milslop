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
- World Editor marks barricades and stacks that penetrate a fixed object by
  more than 2 cm. Moving the prop updates the marker. Moving only the obstacle
  can leave the marker stale.
- In Mil Slop Everon, refresh the area's snapshot after edits. **Validate
  Server Startup** and server startup check saved placements independently
  of the markers and report the obstruction.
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

## Tire physics

Each peer checks nearby characters and vehicles every 250 ms and on spawn.
Barricades and loose top tires switch independently to full simulation before
contact. After three seconds clear, sleeping bodies return to collision only.

## AI navigation

The authority updates navmesh footprints for barricade boxes, stack poles and
cargo containers on spawn, removal and after 500 ms asleep if either bounds
corner moved at least 20 cm. Nearby requests merge and run at most once per
50 ms.
Loose tires use ordinary prop collision.

Everon requests one road rebuild per world load before retiring arena originals.
Active vehicle AI or seated drivers skip the rebuild. The host keeps temporary
footprints for 60 seconds before match selection because the engine has no
completion event. Match setup and teardown update only the navmesh.

## Release checks

Run `TestContent/tools/Open-World-TP_TireHill.cmd`, press Play and use the S105
to check contact with the barriers on the slope.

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
