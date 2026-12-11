# MotorPool test content

- [Waypoint track](Worlds/Testing/MP_WaypointTrack/MP_WaypointTrack.ent) follows one M151A2 on the Everon runway.
  Play the world to retarget its active Move waypoint at two handoffs. On **MP_TestCar**, enable
  **Replace Waypoint** for a second run on the same course with new orders. The `MP_WAYPOINT_TRACK`
  log reports entry speed, minimum speed and peak brake input over four seconds.
  A peak of 1 means full brake. Cones mark both handoffs and the finish, where the driver should stop.
- [Vehicle pad spawning](Worlds/Testing/MP_PadVehicleSpawn/README.md): crewed
  M998s and an M151A2 with the optional color component, a mission and the shared
  pad harness.
- [Spawn areas](Worlds/Testing/MP_VehicleSpawnArea/README.md): capacity previews
  and complete-batch spawning with host/client assertions inside ground and
  water outlines.
- [Respawning pads](Worlds/Testing/MP_RespawningVehiclePad/README.md): uncrewed
  fixed/random vehicles, vacancy, wrecks, abandonment and host/client assertions.
- **Airplane pads**:
  Everon's hosted ground/parked/air review uses this project's request controls
  and shared pad harness, including host, remote pilot and late observer cases.

This project depends on MotorPool and the base game. MotorPool supplies
VoroDeploy and PFC. The launchers live in [tools](tools). Settings are authored in Workbench.
Production projects do not depend on this test project.
