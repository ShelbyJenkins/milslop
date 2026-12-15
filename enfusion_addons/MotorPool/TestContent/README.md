# MotorPool test content

- [Waypoint track](Worlds/Testing/MP_WaypointTrack/MP_WaypointTrack.ent) sends one jeep down the runway at 53 km/h.
  On **MP_TestCar**, **Run** selects Direct to Native, Direct only or Native only. The handoff prepares
  the offset waypoint two seconds ahead and releases Direct at the first cone gate. The second gate changes
  the native target. **Replace Waypoint** issues a fresh Move when changing native targets.
  To reproduce the stop, reset **Min Prediction Distance** and **Max Prediction Distance** on the jeep's
  **AICarMovementComponent** to the inherited 2 and 4 m. Replay the same approach with each driver.
  `MP_WAYPOINT_TRACK` logs requested and applied brake separately at each gate (1 is full). It samples every
  frame until the next gate or 40 m before the finish. Check minimum speed and total time at 99% or more demand.
- [Vehicle pad spawning](Worlds/Testing/MP_PadVehicleSpawn/README.md): crewed
  M998s and an M151A2 with the optional color component, a mission and the shared
  pad harness.
- [Spawn areas](Worlds/Testing/MP_VehicleSpawnArea/README.md): capacity previews
  and complete-batch spawning with host/client assertions inside ground and
  water outlines.
- [Respawning pads](Worlds/Testing/MP_RespawningVehiclePad/README.md): uncrewed
  fixed/random vehicles, vacancy, wrecks, abandonment and host/client assertions.
- **Driven vehicle view**: `Test-MP_DrivenVehicleView.cmd` connects a driver to a dedicated server on
  this PC, where the two never disagree. The server therefore shifts the S105 sideways once a second,
  and the run fails if any of the resulting native corrections stops the drawn car for a frame.
- **Airplane pads**:
  Everon's hosted ground/parked/air review uses this project's request controls
  and shared pad harness, including host, remote pilot and late observer cases.

This project depends on MotorPool and the base game. MotorPool supplies
VoroDeploy and PFC. The launchers live in [tools](tools). Settings are authored in Workbench.
Production projects do not depend on this test project.
