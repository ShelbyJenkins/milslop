# Montique lift trial

Open `Open-World-MS_MontiqueLiftExperiment.cmd` to observe a native Montique
in deep water on the isolated test map. Everon supplies its boat dependencies.
This uses RainbowVeil's [vehicle observer](https://github.com/ShelbyJenkins/milslop/blob/fc52dd6c69c6f6db6a43467c4f28d95fd8557705/enfusion_addons/RainbowVeil/addon/Worlds/Testing/RV_StraightWallVehicleLiftExperiment/README.md)
and production forces; the [world manifest](../../../../../tools/world-addons/MilSlopTestContent.json)
loads RainbowVeil's test project for it. Keep **Water Test** enabled. Edit the field on the zone's
Settings child and movement on its destination. Restart Play to reset the boat.

## MS-MONTIQUE-LIFT-01 — Hull clearance and water re-entry

Let the boat settle, then observe its ends entering the field separately.
Compare pitch, roll, lowest-bound clearance and native `inWater` at impact;
submerged hulls retain drag. Observe the single shove and return to water.
The field continues acting while the boat is inside it. Waves, buoyancy and
rotation may change the landing.

Repeat with seated occupants. For a standing rider, walk along the aft deck
through lift, shove and re-entry. Compare feet height relative to the boat and
check weapon retention. Both use the water reference: the moving deck must not
create a second lift field, and the rider must not be pinned to it.
