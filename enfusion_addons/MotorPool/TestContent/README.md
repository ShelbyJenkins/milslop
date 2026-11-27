# MotorPool test content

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
VoroDeploy and PFC. The private repository provides the launchers under
`EnfusionMods/MotorPool/TestContent/tools`. Settings are authored in Workbench.
Production projects do not depend on this test project.
