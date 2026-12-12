# MotorPool test content

- [Waypoint track](Worlds/Testing/MP_WaypointTrack/MP_WaypointTrack.ent) moves the jeep's active waypoint at two cone gates.
  Enable **Replace Waypoint** on **MP_TestCar** to compare fresh orders. `MP_WAYPOINT_TRACK` reports entry
  speed, minimum speed and peak brake (1 is full), sampled every 250 ms until the next handoff or 40 m from the finish.
  A moving jeep that drops below 1 km/h while reusing its waypoint logs a warning. A host capped at 10 FPS
  reproduced this at the second gate. The jeep brakes intentionally at the finish.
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
