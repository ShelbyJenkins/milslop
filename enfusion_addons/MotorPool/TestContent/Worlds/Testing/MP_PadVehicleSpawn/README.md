# Vehicle pad spawning

`MP_PadVehicleSpawn` places a crewed M151A2 and two M998s on Eden, sends them to
a drive destination and requests replacements when their crews die. Its
`MP_PadSpawnTestHarnessComponent` is also used by Everon's Cessna pad fixture.

Select **MotorPool / Pad Spawn Harness** on the game mode in Workbench for
destination, respawn/monitoring timers, optional crew-kill, wreck, AFK and round
exercises, and player/stand-in seating. The harness owns requests and cleanup
after vehicles leave pads. The [validation guide](../../../../docs/systems/pad-spawning/validation.md)
describes checks and log events.

**Vehicle Color** supplies an optional color on every harness request; zero
alpha leaves the prefab appearance. Alpha's `MP_M151A2_Color.et` derives from
the vanilla M151A2 MERDC and adds only
`MP_VehicleColorComponent`. The harness logs `event=vehicle_color` with the
requested and stored values at handover. The M998s have no color component
and ignore the parameter. The M151A2's paint does not change; the
`MS_AirplanePads` world in the private repository shows a repainted Cessna.
