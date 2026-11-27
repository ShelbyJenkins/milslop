# Catalina Boat Mixer development

Inherit `Prefabs/Vehicles/Boats/CBM_Boat_Base.et` for a new hull. Configure buoyancy, flooding and effects on the boat prefab. Add an inboard, outboard or pod from `Prefabs/Vehicles/Boats/Core/` and tune it in Workbench.

Use `Prefabs/Components/Mooring/` for anchors, `Prefabs/Components/Helm/` for the depth sounder, and `Prefabs/Components/Sequence/` for timed ship movement. `Worlds/Shared/CBM_TestOcean/CBM_TestOcean.ent` supplies a shared test ocean.

The separate [Development project](Trials/README.md) owns the shared check
harness and the Montique and Adelaide regression worlds.

See the [asset credits](PROVENANCE.md) for the anchor recordings.

## Workshop listing

- **Name** Catalina Boat Mixer
- **Summary** The shared runtime for driveable boats: a helm that holds its settings, outboard and pod motors, compartment flooding and sinking, water effects, anchors, and decks that carry crew and vehicles. For boat makers. Requires Nobody's Sea, Physics Moorings and Motor Pool.
- **Description** [Workshop draft](README.md)
- **Tags** boat boats ship vehicle water naval flooding anchor framework modding
