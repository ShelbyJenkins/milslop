# Track Props technical guide

Project ID `TrackProps`, GUID `AB3928825CFD4AC8`. The project depends on
Arma Reforger and [Surface Text](../SurfaceText/README.md).

## Authoring

- `Prefabs/Props/Tires` contains loose tire stacks and plain, striped, and
  arrow barricades. Use **Flip Arrows** on an arrow barricade to reverse its
  direction.
- `Prefabs/Props/Ramps` contains terrain-fitting duckboard ramps and wooden
  car and boat jump ramps.
- Tune tire mass and damping on `MS_Tire_BTR70_Realistic.et` and friction in
  `Materials/Tires/MS_TireRubber.physmat`. Keep the surface reference in
  `MS_TireRubber.emat` so the engine loads the physics material.

## Release checks

In a hosted Mil Slop race, knock a barricade apart. Check the settled
positions on a late-joining client, then check that arena teardown removes all
parts and the next round restores the barricade. Observe the painted variants,
loose tire stacks, and ramps in use with a client connected.

Build the selected revision in Workbench and retain the build and hosted
validation results against that revision. Release after Surface Text is
available, with the matching Core and Everon updates so the moved resources
have one owner.

## Workshop listing

| Field | Draft value |
| --- | --- |
| Project name | Track Props |
| Summary | Build race courses with impact-reactive tire barricades, loose tire stacks, ramps for cars and boats, and checkered finish flags. |
| Description | Use [README.md](README.md) after the author adds the opening. |
| Category | Miscellaneous |
| Tags | props racing tires barricades ramps |
| Visibility | Public |
| License | Custom: Community Code License ([license.txt](license.txt)) |
| Version | 1.0.0 |
| Change notes | Initial release with loose tire stacks, plain and painted physics barricades, ramps for cars and boats, and rectangular and feather finish flags. |
