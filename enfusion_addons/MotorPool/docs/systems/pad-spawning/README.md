# Pad spawning

MotorPool serves fixed VoroDeploy pads and searches outlined areas for fresh
vehicle placements, using base-game vehicle slot sizes. Remaining v1 work is
in the [project](../../PROJECT.md).

## Behavior

For modes that rotate between pad arenas, leave **Pad Root Entity Name** empty
on the game mode's spawner. After VoroDeploy is ready, call `SelectPadRoot`
with the entity carrying that round's `VDEP_SpawnArenaConfigurationComponent`.
It reads the arena key, validates the pads and opens their session. Switching
roots cancels the old requests and clears vehicles still held on the old pads;
departed vehicles remain owned by the consuming mode. Call `StartRound` before
requesting the round's vehicles, including when reusing the same root.

The spawner serves a list of equal pad groups. `AddPadRoot` adds a root's pads
and areas in its own arena and session; `RemovePadRoot` removes them as
switching roots does, and the other groups keep serving. `SelectPadRoot`
removes every group before adding its root, and `StopPads` removes them all.
Keys are unique across groups, so a prefab with pads can stand in a world once.

A request names one pad and the team the vehicle is for, or takes the
spawner's faction key as its team. VoroDeploy admits it, checks the pad's
access, arena containment, no-spawn areas, ground, water and slope, and then
calls MotorPool to check clearance, spawn the vehicle and seat its occupants.
Fixed ground pads keep their heading and align the vehicle and clearance box
to the surface under the pad centre. If the centre spans a gap between ramp
tracks, set pitch and roll on the pad.

Enable **MotorPool / Pad / Spawn In Third Person** on a pad or area to switch
its seated players to third person once boarding completes, including respawns.
It defaults off and leaves players free to change their view afterwards.

- Every vehicle a pad creates is passed to the game mode through
  `GetOnPadVehicleSpawned` before its engine starts, with the characters the
  pad created for it, so the mode can take ownership of them. A mode that
  deletes the vehicle instead leaves that request with nothing created.
- Ordinary pads create a vehicle when the mode requests one. A new round removes
  the vehicles the pads still hold and cancels requests still queued; vehicles
  that have left belong to the game mode and stay.
- A vehicle that wholly leaves its clearance box belongs to the consuming
  mode and stays in play. Empty vehicles and wrecks still on their own pads
  are removed after the inactivity timeout, without waiting for a request.
- A blocked pad keeps its request without holding up the other pads. It
  looks at its box again after half a second, then twice as long each time
  the box is still blocked, up to every four seconds.
- **Inactivity Seconds**, editable on the spawner in Workbench, defaults to
  30. Movement resets the timer only with a running engine and a living,
  conscious seated driver. **Activity Movement Meters**, also in Workbench,
  defaults to 0.5; smaller position changes accumulate from the last activity
  position. Engine idle alone and passenger input do not reset the timer.
  A collision can count as movement while the engine runs and the driver is
  seated. The server observes vehicle state every half second; no player input
  reports are needed. Crew changes start a full grace period, including for
  dead or empty vehicles. Zero allows immediate reclamation.
  On water pads, movement counts only horizontally and while throttle or
  reverse-thrust brake input exceeds five percent, including while waves lift
  the vehicle clear of the surface. Waves and passive drift do not reset the timer.
- After that timeout, another request can reclaim an occupied AFK vehicle
  that never left its pad, with everyone still seated in it. Living crew on
  foot remain with the consuming mode.
- A requested pad applies the same timeout to vehicles blocking its box,
  including ones that returned or came from another pad. Their timer starts
  when MotorPool observes them blocking a request. Water pads also reclaim
  map-authored vehicles under this rule.
- Anything else in the box, such as a character on foot or an active vehicle,
  keeps the pad waiting. Clearing those is
  [pad enforcement](../pad-enforcement/README.md), which is deferred.
- A request from a team the pad's access does not admit is refused with
  `event=request_refused`, and the pad stays in service for other teams.
- A request that fails for a terminal reason, such as a pad outside the arena,
  takes its pad out of service until the authoring is fixed.

## Vehicle activity and abandonment

`MP_VehicleActivity` owns the shared rule: a vehicle is abandoned after it has
continuously had no living occupants for the caller's timeout. The last living
occupant leaving or dying starts a full grace period; boarding protects it and
restarts the grace period on exit. Living players, AI, unconscious characters,
attached shooting-seat passengers and crew in carried vehicles all count.
Dead occupants, waves and passive drift do not reset that clock.

`IsAbandoned` enforces that occupancy rule. `IsInactive` also covers occupied
AFK vehicles using the movement rule above; only requested-pad reclamation
uses it to remove an occupied vehicle. Respawning pads reserve untouched stock
until first boarding or departure. Each caller keeps its existing timeout:
**Inactivity Seconds** for ordinary pads, **Abandoned Seconds** for respawning
pads, and **Minimum Cleanup Seconds** for overflow. Reservations, cleanup caps
and protected objectives decide whether to remove an eligible vehicle.

## Respawning pads

Use `MP_RespawningVehiclePad_Ground.et` or `MP_RespawningVehiclePad_Water.et`
beneath the same arena root as ordinary pads. Enable it, set a unique **Pad Key**,
set its team access, and choose a suitable slot. A single-team pad requests its
automatic stock for that team; shared pads use the spawner's faction. The game
mode still needs the enabled MotorPool spawner and VoroDeploy service.

Set the pad's **Vehicle Prefab** for fixed stock and leave the component's
**Vehicle Prefabs** list empty. On **MP_RespawningVehicleComponent**, that list
overrides the pad's single **Vehicle Prefab** when populated. Each new request chooses
one list entry with equal probability; repeats are allowed, and retries keep
the same choice. Every entry is validated at startup for the pad's surface.
The slot must contain the largest choice, including wings or rotors. Aircraft
use ordinary ground startup; airborne/parked-airplane startup, spawn areas and
round-start-only pads are rejected.

The first vehicle appears at startup without crew and with its engine off,
regardless of the spawner's crew size. **Empty Seconds** defaults to 30: the entire slot must remain clear
continuously before the next request. A returning vehicle or another blocker
restarts that timer, including while a replacement is queued. Authored vehicles
also block ground restocking. A replacement never overlaps a blocker, and an
active vehicle that left stays in play, including across round or arena resets.

**Wreck Seconds** defaults to 30. A wreck without living occupants is removed
after that delay, including unrelated or map-authored wrecks blocking the slot.
The **Empty Seconds** countdown then starts once the whole slot is clear.
Healthy blockers and characters on foot are never removed by respawning pads.
**Abandoned Seconds** defaults to 60 and applies the shared abandonment rule
after first boarding or departure. First departure starts a fresh grace period
even when untouched stock has waited longer than the timeout. Abandonment
removes the tracked vehicle even away from the pad.
After a vacancy replacement, the departed vehicle follows ordinary cleanup.
Restocking after removal or external deletion also waits **Empty Seconds**.
All timers are editable in Workbench and are observed every half second.

## Cleanup after departure

Set **MotorPool / Cleanup / Vehicle Lifetime Seconds** on a pad to override
the native cleanup lifetime of vehicles it spawns, including after they leave
the pad or the spawner selects another root. Zero inherits the world's policy.
The value is copied onto each spawned vehicle; other vehicles and crew keep
their normal policy. Native eligibility, occupancy, player-proximity resets
and supply-based extensions still apply, so this is not a timer from spawn.
Pad inactivity cleanup and the consuming mode's teardown remain independent.

The spawner's **MotorPool / Cleanup** settings also bound accumulation after
departure. **Max Abandoned Vehicles** defaults to 20, counting wrecks and
vehicles without living occupants together. **Minimum Cleanup Seconds** defaults
to 60. Above the cap, MotorPool removes eligible vehicles farthest from their
nearest human player first; equal distances, or no humans, favor the oldest.
Nearby traffic cannot postpone this cleanup. Below the cap, native cleanup
continues normally.

The queue uses the shared abandonment rule and removes occupied vehicles from
its count. The minimum age applies only to overflow cleanup, so native expiry
and pad reclamation can still act sooner. Protected objectives and vehicles
younger than the minimum can temporarily leave the count above the cap.
Only MotorPool spawns are tracked, across pad departure and arena changes;
native deletion and match teardown automatically remove their queue entries.

## Seating

A request carries the characters to seat, such as player bodies, in order, and
can name prefabs of characters for the pad to create in the seats after them,
such as a player's next body. Following Roadblock Runners, the first takes the
pilot seat and the rest fill weapon stations before passenger seats. A request
the vehicle cannot seat is refused before anyone is created or moved. Each
character is moved in with `MoveInVehicle`, which seats it on the machine that
owns it, so a seat counts only once the seat and the character agree; the
requested engine startup waits until every occupant is seated. A character the pad creates
appears where the vehicle stands and is in its seat a few frames later, as the
base game's compartment spawn seats a crew member; `GetPadOccupants` returns
it with the others. A request without either gets the spawner's AI crew.
`RequestPadVehicle` can supply a crew character prefab for that request;
otherwise it uses the Workbench-configured crew character. `SeatDriver`
accepts the same optional override for a replacement driver.

`SeatDriver` seats the spawner's crew character as the driver of a vehicle
that has left its pad, with a group of its own, then releases the parking
brake and starts the engine, for a mode whose bot takes over a vehicle on the
course. It seats nobody while the driver's seat is taken.

Engines stay off unless the calling script passes `startEngine: true` to
`RequestPadVehicle` or `TryRequestPadVehicle`, or sets `m_bStartEngine = true`
on an `MP_AreaVehicleRequest`. The request retains that choice through retries.
`IsPadReady` verifies seating; requested startup also waits for the engine and
helicopter rotors. Races request startup for both initial vehicles and respawns.

## Vehicle color

`RequestPadVehicle` and `TryRequestPadVehicle` accept an optional
`int packedColor = 0`. Zero keeps the prefab's original appearance; other
values are opaque ARGB, so opaque black is a valid color. The consuming mode
resolves player or faction colors before requesting a vehicle:

```c
spawner.RequestPadVehicle(padKey, packedColor: playerColor);
```

The value stays with the queued request through retries. Before
`GetOnPadVehicleSpawned`, MotorPool passes it to an optional
`MP_VehicleColorComponent` on the vehicle. Vehicles without the component
spawn normally. The component requires the vehicle's `RplComponent`, accepts
`SetColor` only on the replication authority and exposes `GetColor` on each
peer. Its replicated property supplies the current value to late joiners and
vehicles streaming in; `SetColor(0)` clears an assignment.

The base component stores color without changing materials. A vehicle's add-on
can derive from it and override `ApplyColor(int packedColor)` to apply its
own material bindings locally, restoring the original appearance at zero, as
Everon's Cessna does. MotorPool pads need no vehicle-specific rules.

## Clearance box

Each pad names the vehicle it serves and one of the base game's vehicle slot
prefabs, `EntitySpawnerSlot_Vehicle_Small`, `_Medium` or `_Large`. `MP_AirplaneSlot`
uses the large slot category with a 12 m wide, 10 m long clearance box for
the Cessna's wings; derive a slot with suitable bounds for larger aircraft. The slot's
box is the pad's clearance box, the volume the vehicle appears in, and World
Editor draws it on every `MP_VehiclePadEntity`.

The pad's vehicle prefab and slot prefab are the source of truth; no entity
catalog entry is required. Editor and server startup validation require a
loadable `Vehicle` prefab and a vehicle slot with positive box dimensions.
Choose bounds that contain the whole vehicle, including wings or rotors;
validation does not measure the vehicle's geometry against the box. Invalid
resources log `event=pad_invalid` and prevent the spawner from starting.

Immediately before creating a vehicle, MotorPool traces the box with the base
game's vehicle-slot filter: live vehicles, characters and other dynamic objects
block it, while map-loaded entities, inert bodies, dropped gear, proxies and
corpses do not. A wreck blocks until the pad deletes it. Place pads clear of
map objects; the ground under the vehicle is VoroDeploy's ground check. Objects
created during play block the pad too, fixed ones included, unless the
consuming mode exempts them: Mil Slop exempts the fixed scenery an arena
rebuilds. A ground pad may sit under a roof or net that clears the vehicle, or
on an object at its own height, such as a deck or ramp.

Editor and server startup validation also run VoroDeploy's ground check on
each ground or parked-airplane pad off a ship: terrain, water or a static
object that fails it is an error, a character or vehicle is not. Starting a
round's pads skips it, so a pad that play blocks, such as with a ruin, just
stays empty.

## Spawn areas

Place `MP_VehicleSpawnArea_Ground.et`, `MP_VehicleSpawnArea_Water.et`, or
`MP_VehicleSpawnArea_Amphibious.et` beneath an arena root. Enable it, give it a
unique **Pad Key**, and choose the vehicle
and a slot box that contains it. Edit the closed child polyline to outline
usable space; concave outlines work. Rotate the parent to set vehicle heading.
The starter outline is created locally when an area is placed. Its vertices
belong to the world, so adding or deleting them persists across reloads.
Select that polygon to edit **MotorPool / Polygon**: capacity preview, vehicle
gap, search limits and, for ground polygons, ground tolerance. The parent keeps
the shared vehicle, slot, access and placement settings.

Set **MotorPool / Area / Placement** to **Fixed Pad** to use the entity's exact
position and heading instead. It uses the existing fixed-pad queue and clearance
checks; no polygon is required, and any remaining outline is ignored. **Polygon**
keeps the area search. Race course connectors work with either choice.

Each request searches afresh for whole vehicle boxes inside the outline,
preferring **Vehicle Gap** (10 m by default for ground, water and amphibious
areas). If the requested count does not fit, the search reduces that gap within
the same sample and time limits. Vehicle boxes must still fit without overlap.
Scenery, vehicles, characters, steep or uneven ground and unsuitable water
block placement. A ground area's **Ground Tolerance** limits humps and dips;
a water area's **Water Depth** sets minimum
depth. Areas use ordinary startup.

Amphibious areas accept ground and water within the same outline and require a
water-compatible vehicle. Each slot uses its surface's checks and startup;
slots straddling the shoreline are rejected.

Select the area or its outline in Workbench to see estimated capacity, boxes
and headings. Deselecting hides these and stops the search. **Preview Target**
turns the label red below the desired count; **Maximum Vehicles** caps the
preview. **Search Samples** bounds all searches. **Search Budget Ms** also
bounds live placement and preview. Startup validation must find one slot within
256 placement checks for each required team, timing and controller.
Estimates can undercount and do not guarantee vacancy during play.

On the server, pass 1 to 128 `MP_AreaVehicleRequest` objects to
`TrySpawnAreaBatch(areaKey, requests, results, failureReason)`. Each supplies
team, timing, controller kind, occupants or occupant prefabs, crew character
and color; the area supplies the vehicle and slot. Empty team uses the
spawner's faction; empty occupant lists use its AI crew settings.

VoroDeploy validates and reserves the complete batch before MotorPool creates
anything. Insufficient space returns false with empty results. Creation or
seating setup failure rolls back every vehicle and crew member created by
that attempt; borrowed occupants move only after the entire batch commits.
Same-frame requests account for earlier vehicles. Results contain the vehicle
and a temporary `m_sSpawnKey` for readiness, crew access and release calls.
Seating and requested engine startup finish asynchronously; wait for `IsPadReady`.
Handles cannot be requested again and do not appear in the fixed-pad list.

For partial progress, use `QueueAreaVehicle(areaKey, request, spawnKey)`.
VoroDeploy commits what fits. If a search runs out of time without a fit, it
continues at the next queue interval with fresh samples. A full sample allotment
at minimum clearance without a fit triggers the area queue's capacity cooldown.
Successful requests invoke `GetOnPadVehicleSpawned`;
strict batches return results directly. `IsWaitingForAreaCapacity` reports
capacity waits, and `ReleasePadSet` cancels pending requests or clears spawned
vehicles. Existing inactivity and round cleanup apply while MotorPool owns them.

## Vehicle domains

Wheeled vehicles and aircraft share pad requests and slot clearance. Ground
pads use ground validation; airplane air pads retain their authored altitude.
Vehicles are ready once their occupants are seated. When startup is requested,
readiness also requires a running engine and helicopter rotors at speed;
airplane adapters initialize their flight state.
Water pads use the water placement described below.

### Water placement

Place `MP_WaterPad.et` over still water; it uses ordinary startup. An ordinary
pad in water, or a water pad on land, rejects startup. A water pad requires the vehicle's native `TRAIT_AMPHIBIOUS` label or a native
vehicle buoyancy component with positive buoyancy and zero `BuoyancyLoss`.
This also admits mod boats that omit the editor label. Adelaide and its
derived prefabs are unsupported.

Water is measured at still water: sea level, or an inland water body's
surface, never the waves. Still water decides whether a pad is over water and
how deep its water is, so waves never hold a request.

Each spawn measures the vehicle's lower bounds and samples the current water
height across its footprint, including ocean waves. It places the bottom
5 cm above the highest sample, and never below still water, before physics
advances; native buoyancy then settles the vehicle. The pad's authored altitude does not set the drop height.
**Water Depth** (default 2 m) requires clear water beneath
the slot; increase it for deeper hulls. The slot's corners must remain over
water, and its volume, extended down through that depth, must clear terrain,
static geometry and dynamic objects. A blocked location retries normally.

Seating, engine startup and ownership use the existing pad lifecycle. Water
departure checks use the vehicle's horizontal bounds, so bobbing and rolling
do not release a vehicle that still overlaps its pad. No vehicle variant or
MotorPool compatibility catalog is required.

**Tie Off Slot** names a slot holding a Physics Moorings point on the ship or
object above the pad. Each boat starts tied to it by its nearest free mooring
point, as Physics Moorings' Start Tied does. A slot that cannot be found, or a
boat with no free point within tie range, logs `event=tie_off_failed`.

### Helicopter startup

Roadblock Runners solved aircraft startup; its vehicle spawner can be recovered
from Git history. Its aircraft prefabs set the helicopter engine's
`StartUpTime` to 0. The
occupants are seated first; when startup is requested, the vehicle's own controller then
starts the engine, and the spawn completes once every rotor has a positive
target RPM and has reached 95 percent of it, which the spawner allows 30
seconds for. Nothing injects velocity or rotor force or turns on auto-hover.

### Airplane pads

The `Prefabs/Authoring/MotorPool` folder contains three airplane templates.
Choose the vehicle on the pad and check that the slot box contains its wings.
Requested ground startup follows seating and uses the airplane adapter when
present, otherwise the native vehicle controller. Parked and airborne
modes require an `MP_AirplaneSpawnComponent` subclass on the airplane that
initializes its own engine, throttle and RPM. MotorPool supplies
`MP_PropellerFlightAdapterComponent` for standard PFC aircraft; Everon's
Cessna adapter extends it for the Cessna's power system. These also
connect [aircraft automation](../aircraft-automation/README.md) to the flight
model. Other flight mods can provide their own adapter.

| Template | Spawn behavior |
| --- | --- |
| `MP_AirplanePad_Ground` | Ordinary MotorPool ground spawn; engine startup is requested by script. |
| `MP_AirplanePad_Parked` | Native persistent parking brake and full wheel brake applied, with a breakable ground restraint. Requested startup runs the engine at idle. |
| `MP_AirplanePad_Air` | Preserves the pad's world position, pitch, bank and heading. Releases with the configured forward velocity; requested startup applies the configured throttle and corresponding RPM. |

On a parked airplane, the joint locks horizontal movement and heading while
leaving suspension, pitch and roll free. **Parking Hold** is the hold force
as a fraction of aircraft weight; the default is 0.5. Like CBM's flight deck,
the joint's break impulse is that force multiplied by the physics time step.
An impact or thrust exceeding the hold can break it. The native brakes stay
on after breakaway; releasing and reapplying the native persistent parking
brake permits a new joint once the aircraft is grounded and nearly still.
Releasing the parking brake removes the joint immediately. Destroying or
deleting the aircraft also removes it. This restraint anchors to the world;
moving ship decks continue to use CBM's deck system.

An air pad uses VoroDeploy's exact-pad airborne profile. It retains altitude
and skips ground, slope and navmesh checks while preserving arena, exclusion,
access and occupancy checks. MotorPool checks the rotated aircraft slot against
terrain, water, static geometry and dynamic objects immediately before creation.
The plane spawns with its parking brake off on every peer. It is temporarily
held while its occupants are seated, its engine is initialized and any
player's possession of its pilot completes, then released.
That initial brake release does not override later pilot brake input.
A failed startup removes that spawn.
**Air Throttle** defaults to 0.75 and **Air Speed** to 50 m/s along local `+Z`.
These are initial conditions, not an autopilot. Set a speed appropriate for
the selected aircraft and enough altitude for the pilot to take control.

**MotorPool / Airplane / Formation** generates multiple slots from one pad.
**Air Spawn Count** defaults to one. With **Air Spawn Width** zero, **Air Spawn
Spacing** gives local right, up and forward metres along a centred line. Positive
width fills columns, then rows upward, constrained by spacing and the vehicle's
clearance box. Each row is centred, even a partial row, with no forward stagger.
Slots share rotation, vehicle and startup settings. Multiple slots use keys
`PadKey:1`, `PadKey:2`, etc., with independent occupancy and clearance checks.
The viewport shows each slot; hiding the pad or layer hides its preview.
Keep the lowest slot above terrain and the clearance boxes separate.

Modes can call `SetVehiclesHeld(true)` after `StartRound` to stage a field.
Each vehicle delivered while held stays where it spawned, and its crew can
neither drive nor leave it. `IsPadReady` confirms seating and engine
readiness; `SetVehiclesHeld(false)` releases the field together.

Set **Crew Size** to zero for empty vehicles when a request has no occupants.
Requests containing player bodies still seat those players normally. Above
zero, the spawner does not start unless the world's faction manager has its
**Faction Key**.

## Authoring

Ordinary ground and water pads also work beneath CBM boats. Their points,
clearance checks and departure tracking follow the ship; CBM supplies deck
support and motion handover. See [ship motorpool points](../../../../CatalinaBoatMixer/docs/flight-deck.md)
for solid-deck and wet-dock authoring.

The test project's [MP_PadVehicleSpawn](../../../TestContent/Worlds/Testing/MP_PadVehicleSpawn/README.md)
is the reference world.

1. Set up a VoroDeploy arena as its [README](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_addons/VoroDeploy/README.md)
   describes.
2. Place `MP_MotorPoolPad.et`, `MP_WaterPad.et` or a ground or water [spawn area](#spawn-areas)
   beneath the arena root. Enable it, give it a key unique in the arena and
   set its team access. Local `+Z` is the vehicle's nose.
3. Under `MotorPool/Pad`, pick its vehicle and a slot whose box contains it.
4. Add `MP_PadVehicleSpawnComponent` to the game mode, enable it, and set the
   arena key and the name of an entity above the pads. In a world without that
   entity the spawner stays off. A mode with rounds
   calls `StartRound` at each round start. Use the [area API](#spawn-areas) for areas.
   For fixed pads, call `RequestPadVehicle` with the occupants or their prefabs
   and team, and take ownership through `GetOnPadVehicleSpawned`.
   `TryRequestPadVehicle` reports `ACCEPTED`, `BUSY`,
   or `UNAVAILABLE`; retry a busy request or try another eligible pad. Callers
   request pads directly so MotorPool can reclaim eligible occupants.
