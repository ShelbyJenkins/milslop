# Pad spawning validation

Follow the shared [validation rule](https://github.com/ShelbyJenkins/mil-slop/blob/main/docs/development/validation.md).
Open the test project's [MP_PadVehicleSpawn](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/MotorPool/TestContent/Worlds/Testing/MP_PadVehicleSpawn/README.md)
with its launcher and play it as a server.
Its `MP_PadSpawnTestHarnessComponent` asks for every pad when a round starts,
sends each AI crew to the drive destination and, when `Auto Kill Delay Ms` is
set, kills the crew and asks for its pad again. The harness lives in MotorPool
TestContent alongside the world and mission. It explicitly requests engine
startup; ordinary pad requests and automatic restocking leave engines off.

## MP-PAD-RESPAWN

Run the hosted [respawning-pad exercise](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/MotorPool/TestContent/Worlds/Testing/MP_RespawningVehiclePad/README.md#mp-pad-respawn)
for continuous vacancy, return, wrecks, abandonment, living occupants, random
choices, a second pad group and ground/water peer assertions. The launcher requires passing completion
records from both the host and observer; visual placement remains a manual check.

## MP-PAD-START

Every enabled pad receives one vehicle facing along its arrow, with its crew
seated and its engine running, and the crews drive to the destination. The
server log has one `MOTORPOOL_PADSPAWN event=spawned` with
`source=AUTHORED_PAD` and one `event=engine_running` for each pad, then
`event=pad_released` once that vehicle has wholly left the clearance box.

## MP-PAD-AREA

Open `MP_VehicleSpawnArea` with its launcher. Preview labels and boxes must
appear only while an area or its child outline is selected. Edit the outline,
obstructions, slot size or gap: reselecting must refresh the estimate. Preview
Target above capacity turns the label red without blocking startup. Open or
self-intersecting outlines must be reported as invalid.

Place a ground and a water area: each gets one local closed outline. Delete
and add vertices, save, reload scripts, then reopen the world: the edited
point counts and positions must persist. Duplicating an area must preserve
its outline; undo/redo must not add another starter outline.

The area launcher runs six stages with a listen host and connected client and
requires passing completion records from both. Host assertions cover the batch,
rollback, readiness and queue outcomes below; peer checkpoints compare actual
replicated actors and their states. The harness requests successive batches in
the same frame. Manually check that vehicles on both peers
avoid each other, the concave notch, scenery and unsuitable terrain. The first
batch keeps engines off; later batches explicitly request startup.
Park a vehicle or stand inside the outline before another
request: the search must use other space.

The oversized batch must report `committed=0` with a fit shortfall and create
nothing. The forced occupant failure must report `batch_materialization_failed`,
remove all staged vehicles and crew, and leave the borrowed character on foot
where it was.

After releasing an earlier vehicle, new requests must find fresh positions.
The beach batch must avoid rough ground and rocks; water BTRs must float in
sufficient depth. The runner rejects fixture assertion and readiness failures.
Individual-pad worlds must retain their behavior.

For an amphibious area, span land and water with one outline and request
vehicles on both surfaces. Include a shallow sloping river: water slots must
clear its bed, float or rest on their wheels, and seat living drivers with
running engines. Ground slots retain the ground support checks.

The final stages enqueue 32 obstacle-area requests and assert a partial commit
and capacity deferrals, then release the parked vehicles. Pending requests
must resume automatically, with no second submission. Inspect their placement
for overlap. The harness cancels remaining pending requests and observes one
further authored stage interval for unexpected commits before reporting completion.

## MP-PAD-DEPARTED-CLEANUP

Host with a connected client and pads whose **Vehicle Lifetime Seconds** are
30 and zero. Let their vehicles leave the pads, then kill and remove their
crew away from living players. Native collection must use 30 seconds for the
configured pad's eligible vehicles and the normal world policy for the other
pad and a vehicle placed directly in the world. Check the configured lifetime
survives changing pad roots. Repeat with Mil Slop's world policy enabled to
verify the pad override takes precedence. Dead crew retain the normal corpse
policy. Occupancy, nearby players and supply-based extensions must retain
their native protection. Confirm deletion on both peers without stale vehicle
or compartment errors.

## MP-PAD-WATER

Hosted session with a connected client, sea state 4 and current disabled.
Place water pads in deep water for native amphibious vehicles and a boat
with zero native `BuoyancyLoss`, with slot boxes that contain them. Each receives
one vehicle, seats its crew and starts its engine. Observe both peers as the
vehicles settle and follow the waves; bobbing alone must not release a pad.
At creation, the lower bounds sit 5 cm above the highest of the nine water
samples across the vehicle's footprint, and never below sea level. Move a pad
vertically and repeat:
the current water surface still determines the drop height.
Retain an ordinary ground pad to check that its spawning remains unchanged.

Block one water slot with another vehicle and clear it during the request:
that pad waits and then serves, while other pads continue. Set another pad's
Water Depth greater than the available depth and verify it stays blocked.
Set a third pad's Water Depth just under its depth at sea level: its requests
serve through wave troughs without waiting.
An idle crewed vehicle must become reclaimable after Inactivity Seconds
despite wave motion, including temporary loss of water contact. Reverse
propulsion with horizontal movement must reset inactivity just as forward
throttle does. Repeat obstruction cleanup with a map-authored boat or wreck:
after Inactivity Seconds it is removed and the requested pad serves.
An empty vehicle clears after the same timeout. Turn a vehicle clear of a pad
corner and request another after the timeout: the departed vehicle and its
crew survive, and the pad serves a replacement. While part of the hull still
overlaps a corner or edge, heave, pitch and roll alone must not release the pad.
Then exercise a round reset.
An ordinary car or Adelaide on a water pad rejects startup with
`reason=vehicle_not_water_compatible`. An ordinary pad over water rejects with
`reason=pad_over_water_needs_water_pad`, and a water pad on land with
`reason=water_pad_not_over_water`.
Workbench Edit cannot validate inland-water surfaces; run Play for that check.

## MP-PAD-SEATING

Set the harness's `Stand In Prefab` to a character. A stand-in appears on foot
beside each pad that holds a vehicle, and a new vehicle replaces the old one
with the stand-in in its driver's seat. The server log shows
`MOTORPOOL_HARNESS event=seat_stand_in`, then `event=spawned` and
`event=engine_running`, both with `occupants=1`; the engine starts only after
the stand-in is seated. A new round removes the stand-ins with their vehicles
and seats new ones.

`Seat Players` does the same for the players in a Workbench session, one pad
each and again after each respawn, with each player's faction as the `team`.

## MP-PAD-RESPAWN

Set `Auto Kill Delay Ms` long enough for the crews to drive off. Each pad
serves a replacement after its crew dies, while the first vehicle stays where
it was left.

## MP-PAD-ROUND

Set `Round Length Ms`, and an `Auto Kill Delay Ms` that leaves replacements
still on their pads when a round ends. Each round logs `event=round_started`;
the vehicles still on the pads disappear, the harness removes the sets it was
handed that had left, and every pad receives a new running vehicle.

## MP-PAD-BLOCKED

Stand in a pad's clearance box, or park another occupied vehicle in it, while
the pad is requested. The pad logs `event=request_deferred` and creates nothing, the other
pads keep serving, and it serves once the box is clear.

## MP-PAD-SLOT

Clear a pad's slot, select a prefab without `SCR_EntitySpawnerSlotComponent`,
or use a slot with a non-vehicle type or a zero/reversed box dimension. The
server log has `event=pad_invalid reason=slot_invalid` for that pad, then
`event=start_failed reason=invalid_pads`, and no pad receives a vehicle.
An unloadable vehicle gives `vehicle_missing`; a loadable non-vehicle prefab
gives `not_a_vehicle_prefab`. Restore the valid resources and verify spawning.

## MP-PAD-PREFAB

In `MS_Everon`, Solo Favorite Movie and run **Plugins >
Mil Slop > Validate Server Startup** in Edit mode. Valid pads pass without
Play initializing native catalogs. Unsaved vehicle and slot edits must be
reflected, including the invalid cases in MP-PAD-SLOT. Repeat with a valid
vehicle prefab absent from all entity catalogs, using a box that contains it.
On a host with a connected client, verify that vehicle spawns, seats its crew
and starts its engine. Catalogue membership must not affect either check.

## MP-PAD-TEAM

Clear a pad's `Allow All Named Teams` and allow only a team other than the
spawner's faction key. That pad logs `event=request_refused` with
`reason=team_not_admitted` and receives no vehicle, while the other pads keep
serving.

## MP-PAD-AFK

Set `Afk Request Delay Ms` below the spawner's **Inactivity Seconds**. Each occupied
vehicle stays parked while requests report busy during the grace period.
After it expires, the pad logs `event=pad_reclaimed`, the parked vehicle
disappears with its seated crew, and one new vehicle appears on the pad.

With a connected human client seated on a pad, request that pad repeatedly.
Keep its engine running and move it at least **Activity Movement Meters**
periodically without leaving the pad: requests stay busy. Stop moving for the
timeout with the engine still running: the next request reclaims it. Looking,
firing, reloading and held driving controls without movement do not protect it.
Repeat with the engine off, then with only a passenger seated: moving the
vehicle must not extend the timer in either case. With a living driver and a
running engine, a ram that moves the vehicle far enough does extend the timer.
Repeat with a shorter Workbench timeout and with small successive movements
that together reach **Activity Movement Meters**.

## MP-PAD-WRECK

Set `Wreck On Pad Delay Ms`. Each vehicle is destroyed with its crew on its
pad. After **Inactivity Seconds**, the pad logs `event=pad_released` with
`reason=inactive`. The wreck disappears before another request is needed. A
replacement appears on the cleared pad, never inside a wreck.

## MP-PAD-EMPTY

Get every living occupant out of a pad's vehicle. The empty vehicle is removed
after **Inactivity Seconds** from the last occupant leaving, and the occupants
on foot stay alive. Repeat by killing the driver while leaving the jeep intact:
the same grace period starts at death. Repeat by parking an empty vehicle from
elsewhere in a requested pad's box: after the timeout it logs
`event=obstruction_removed` and serves the replacement. A newly created driver
still being seated must remain protected from empty-vehicle cleanup.

## MP-VEHICLE-OVERFLOW

Host with a connected observer. In Workbench, set the spawner's **Max Abandoned
Vehicles** to two and **Minimum Cleanup Seconds** to five. Leave three spawned
vehicles outside their pads, including a wreck, at different distances from
the humans. Nothing is removed by overflow before five seconds; afterward
the farthest eligible vehicle disappears on both peers, leaving two. Passing
humans within 35 m must not block overflow. A younger vehicle remains even when
it is farthest away. Living AI, players and unconscious occupants remain
protected; the last occupant leaving or dying starts a fresh grace period.
Include an attached shooting-seat passenger and crew in a carried vehicle.
When deleting an empty carrier also removes a queued child vehicle, cleanup
must stop at the cap without removing another vehicle unnecessarily.
Repeat with no humans to check oldest-first ordering. In Mil Slop, a marked
special item in a trunk, seated corpse or carried vehicle protects its vehicle;
an ordinary fuel can does not. Repeat with the world's garbage policy disabled:
marked items still remain protected. Native expiry, pad reclamation and match
teardown still work.

## MP-PAD-AIRPLANE-GROUND

Open Everon's [MS_AirplanePads world](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/MilSlopEveron/Worlds/Testing/MS_AirplanePads/README.md).
Its hosted launcher covers ground, air and network cases in one attended
session. Both the host and connected pilot use the controls beside the spawn
point to request each start; record each case separately on both peers.
The ground and parked pads both spawn running Cessnas.
The parked airplane has its native persistent parking brake
and full wheel braking applied and stays in place at idle. Check that suspension
settling and pitch/roll on uneven ground do not falsely break the restraint.
Release the native parking brake and verify the restraint releases and the plane taxis under
throttle without the idle wheel brake being reapplied. Reapply it when nearly still
and verify the hold returns. Collide another vehicle with it: a sufficiently
large impact must release the joint while leaving the native brake set, with
no immediate re-lock. Cycle the parking brake off/on to re-arm the hold.

## MP-PAD-AIRPLANE-AIR

Use **Pilot airborne start** at the same world's review controls. The
requesting player must be in the pilot seat before
release. The plane starts at the authored altitude, pitch, bank and heading,
with 50 m/s forward velocity, 75% throttle and the Cessna's corresponding
2,225 RPM. Its persistent parking brake must be off on the connected pilot's
machine as well as the host. Toggle it after release and verify the pad no
longer overrides it. Alter the pad's transform, speed and throttle in Workbench and
repeat. Verify that controls take over normally and the initial velocity is
not reapplied later. Place an obstacle in the aircraft slot and verify the
request waits until the volume clears; place it through terrain or water and
verify no aircraft is created there.

## MP-PAD-AIRPLANE-NETWORK

Continue the same hosted session. Exercise all three airplane requests
with the connected client as pilot, then change pilots. Use the launcher's
late-observer prompt after changing an aircraft's state. The current
throttle, RPM and parking-breakaway state must survive ownership changes;
joining or entering later must not repeat the original launch velocity.
Destroy or remove a restrained plane, request replacements, and start another
round. No abandoned joint or permanently held air spawn may remain.
