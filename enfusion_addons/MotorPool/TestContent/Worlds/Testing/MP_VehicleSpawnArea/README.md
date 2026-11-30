# Vehicle spawn areas

`MP_VehicleSpawnArea` exercises [complete-batch area spawning](https://github.com/ShelbyJenkins/milslop/blob/a411f6e516c8d91df876911c34ff46839e10b490/enfusion_addons/MotorPool/docs/systems/pad-spawning/README.md#spawn-areas).
Select an area under `MP_VehicleSpawnAreaRoot` for vehicle and placement settings;
select its polygon child for the outline, search and capacity settings.

- `obstacles`: a concave runway area with a tree, stones, wall and kerb.
- `beach`: ground placement among rocks and uneven terrain.
- `shore`: water placement for BTR-70s near shallow water.

`Run-MP_VehicleSpawnArea.cmd` starts a listen host and observer client and stops
both after their automatic verdicts, or on a failure or timeout.
The fixed camera overlooks the obstacle area. Disable
the game mode's **MP_RaceCameraComponent** for the normal player camera.

The game mode's **MotorPool / Area Harness** settings control batch size, stage
interval and required players (two by default). Crews stay parked for inspection.
The six stages assert batch sizes, capacity rejection, rollback without orphaned
actors, crew seating, default engines off and explicitly requested startup,
queue deferral/recovery, and cancellation
through one further stage interval. Each stage compares the actual host/client
rosters by replicated identity, prefab, engine/damage state and seated vehicle.
Removed actors must have been observed before deletion; distant fixture actors
stay streamed in.

Both logs must contain `MP_VALIDATION suite=area` with their own `peer=host` or
`peer=client` and `event=complete result=PASS`. Missing reports and mismatches fail.
The deliberate invalid-occupant error is allowed only inside the rollback stage.
The [MP-PAD-AREA check](https://github.com/ShelbyJenkins/milslop/blob/a411f6e516c8d91df876911c34ff46839e10b490/enfusion_addons/MotorPool/docs/systems/pad-spawning/validation.md#mp-pad-area)
also covers the editor previews and visual placement checks, which remain manual.
