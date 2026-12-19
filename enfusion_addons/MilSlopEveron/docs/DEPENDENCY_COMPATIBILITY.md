# Workshop compatibility

These resources belong to the Everon assembly. They adapt retained Workshop
content without editing installed Workshop packages.

## Suburban powertrain

The local `Prefabs/Vehicles/Wheeled/Suburban1989/Suburban1989.et` connects
`Diff_C` to `Gearbox` and both axle differentials to `Diff_C`, as required by
Reforger 1.9. It preserves the Workshop resource and component IDs, so the
manual variant inherits the repair. All other vehicle data remains upstream in
[Suburban1989 by timedkiller1123](https://reforger.armaplatform.com/workshop/6171F9D3344EE68D),
published under the Arma Public License No Derivatives (APL-ND).

## Cessna

`Prefabs/Vehicles/Cessna172/MS_Cessna172.et`, `MS_Cessna172Armed.et`,
`MS_Cessna172ArmedKPVT.et`, `MS_Cessna172ArmedRocketsHE.et` and
`MS_Cessna172ArmedRocketsHEDP.et` are Everon's variants of the
[Armed Cessna](https://github.com/ShelbyJenkins/milslop/blob/c83c57ddef056526a64cf773a7b1f185f83a4a75/enfusion_addons/ArmedCessna/README.md) add-on's unarmed and armed
airplanes, which own the airplane itself: its sound, handling, damage, livery,
guns and smoke. `MS_CessnaColorComponent` passes the
MotorPool vehicle color to the add-on's paint; zero restores the livery. On the
armed variants, `MP_VehicleGunfireComponent` fires the guns for a bot pilot, and
`MS_CessnaBotSmokeComponent` turns a bot pilot's smoke on when another armed
Cessna fires a round that passes within 13 m of its airplane, the distance at
which the base game's AI notices a passing round, or that damages it. The
smoke then runs until the supply is empty. `MS_Cessna172DeckTakeoff.et`
inherits the unarmed variant.

Everon's Cessna prefabs register as aircraft targets for the race's Phalanx turrets.

The Everon NSV, KPVT and HE prefabs clear the ground-driving agent template
(`ChimeraAIVehicleControlComponent.Agenttemplate`) inherited from the wheeled
base. MotorPool flies them through the seated pilot and flight adapter.

## Cessna MotorPool pads

`Prefabs/Authoring/MotorPool/MS_CessnaPad_Ground.et`,
`MS_CessnaPad_Parked.et` and `MS_CessnaPad_Air.et` select the armed Mil Slop Cessna
and MotorPool's three airplane spawn modes. Choose the quiet Mil Slop Cessna in the
pad's **Vehicle Prefab** field for an unarmed airplane. The pads select
MotorPool's aircraft clearance slot, sized to contain the Cessna's wings.

Both Mil Slop Cessna prefabs carry their own `MS_CessnaAircraftAdapterComponent`, which
extends MotorPool's PFC adapter. Its **Flight Profile** in both inherits
`Prefabs/Vehicles/Cessna172/MS_CessnaFlightProfile.conf`; tune the bots there.
The bots' aileron limit is 1, so their full aileron reaches the stall angle as a full key press does.
Their sideslip gain is 0: they measure slip over the ground, so a crosswind would skid them off their line.
Startup is idle unless requested by a pad or takeoff component.
Ordinary ground startup runs on the physics-owning peer after seating. The adapter starts the Cessna
battery/engine, sets PropFlightCore throttle, and seeds the engine RPM array
to the model's target for that throttle. The default air start is 75% throttle,
2,300 RPM and 112 mph. Incoming client pilots read throttle and engine RPM
signals before publishing controls. The server keeps the throttle and RPM
it tracked during remote flight.
See [aircraft automation](https://github.com/ShelbyJenkins/milslop/blob/a411f6e516c8d91df876911c34ff46839e10b490/enfusion_addons/MotorPool/docs/systems/aircraft-automation/README.md)
for shared guidance, adapter integration and Workbench tuning.

The standalone [airplane pad fixture](../addon/Worlds/Testing/MS_AirplanePads/README.md)
places one of each pad.

The parked variant uses the plane's existing persistent parking-brake control.
Its additional joint releases with that brake and breaks under a sufficiently
large impact. After breakaway, cycle the parking brake off/on to permit a new
hold when nearly stationary. **Parking Hold** on parked pads, and **Air Throttle** and
**Air Speed** on air pads, are under **MotorPool / Airplane**. The air pad's full
transform sets the launch position and orientation; it provides initial flight
conditions only, so an unmanned airplane is not held in level flight.

## Modest AI Radio

Drivers can reach the Catalina radio on the port console and the Montique radio
on the wheelhouse dash. Both start silent at 100% volume and use the Party Boat's
mix. The Party Boat tunes to the live broadcast on spawn.

For multiplayer validation, reconnect during a Survivor round with a nearby radio
off, playing a genre, and on the live broadcast. Check body ownership, connection,
radio volume, selected track, and playback position after each join.

## 4x4 Pickup Truck

`MS_Pickup_*.et` adapts the eight 1.0.7
[4x4 Pickup Truck](https://reforger.armaplatform.com/workshop/6A34F66293DB1483)
prefabs by ONYX56 under the [Arma Public License](https://portal.bohemia.net/community/licenses/arma-public-license).
The copies retain the original base prefab and active tuning and omit the
obsolete solver update rate, Pacejka block and clutch RPM field. Everon's
placements and catalog entries use the copies so Enfusion skips the original
prefabs when loading these vehicles.

## Duckmobile

`Prefabs/Vehicles/Duckmobile/MS_Duckmobile.et` and `MS_DuckmobileRace.et` are
Everon's variants of the [Jumping Duckmobile](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_addons/JumpingDuckmobile/README.md)
add-on's Duckmobile and Jumping Duckmobile, which own the vehicles, their parts,
paint, damage, boost and jumps. `MS_DuckmobileRace.et` is the race variant. Its
MotorPool pads select their clearance-slot prefab directly. Its
`MP_VehicleNavigationComponent`, with **Full Throttle** on, drives race bots
into and through water, which native AI waypoints cannot. Its
`MS_DuckmobileColorComponent` passes the MotorPool vehicle color to the add-on's
paint; zero restores the yellow.

## Watchtower

Planet Arma Watchtower's compiled `Assets/watchtower.xob` requests
`{E682C77119633B71}watchtower.gamemat`, which its package omits. The local
`watchtower.gamemat` intentionally supplies that exact path and GUID and
inherits vanilla `Common/Materials/Game/wood.gamemat`.

This is a wood-surface fallback, not a reconstruction of the author's missing
material. It supplies the engine's wood friction, impact effects, sounds, and
ballistic properties. The tower's render materials, collision geometry, and
placements are unchanged. If the publisher restores the missing resource,
review and remove this fallback in favour of the author's material.

The local override of `E_WatchTower_S_US_01.et` gives the tower 65,000 base
health and a kinetic multiplier of 0.8, so it falls to about eight PG-7VM hits
on the cabin or a leg. Nearly all of a rocket's damage is kinetic, from the
warhead's penetrator. Health alone cannot reach eight hits: the engine caps hit
zone health at 65,535.

## HMAS Adelaide

The ships in `MS_Everon` are `Prefabs/Vehicles/Boats/HMAS_Adelaide/MS_HMASAdelaide.et`
or a match variant of it, such as `MS_HMASAdelaide_Cargo.et` with its deck cargo.
Keep the deferred release in `MS_AdelaideLoadoutComponent` so the arena can
adopt the ship first. In `MS_ShipSpawns` all 36 loadout members detached on
both peers with or without the client release step.

`MS_HMASAdelaide.et` inherits `CBM_HMASAdelaide.et` from the repository project CBM: HMAS Adelaide,
GUID `ADE1A1DE00000002`, one of the
[Catalina Boat Mixer](../../CatalinaBoatMixer/README-TECHNICAL.md) projects.
Everon depends on that project, which depends on Catalina Boat Mixer core and on the
Workshop HMAS Adelaide for its models and part prefabs, so core loads through it.
Everon does not load HMAS Adelaide but swimming. The HMAS Adelaide project overrides
the vanilla character prefab to register the ship for character linking, and the
vanilla Game Master edit mode to list it. Catalina Boat Mixer core overrides the
vanilla vehicle base prefab to give the vehicles that inherit it a native `Hierarchy`
component, and extends `SCR_DestructibleHitzone` so that a destroyed boat's crew
leaves through the helm door; an add-on that overrides
`SCR_DestructibleHitzone.StartDestruction` without calling the base stops that.

The Workshop hull collides only through two triangle-mesh colliders, and a
moving triangle mesh never meets the terrain: as a vehicle, that floating ship
sits with its bow inside the sloping seabed and its wreck falls through the
world. Catalina Boat Mixer gives the vehicle its own physics model that carries
the hull's colliders plus three keel colliders shaped like its bottom, so the
body meets the terrain from the moment it is created, afloat or wrecked. The
visible hull is the Workshop model attached as a visual-only child, levelled
from the mod's slight bow-up trim.

Measured on the dedicated server at the Saint-Pierre placement, the ship
settles from its authored height with its keel on the shelving seabed, 0.3 m
higher than it floats in open water, bow up 2.8 degrees, and does not move.
Destroyed, its wreck settles 2.5 m lower, bow up 4.8 degrees and heeled 2
degrees, moves less than 4 m, and stays there until the garbage system
removes it. In 70 m of open
water its wreck sinks until its keel meets the seabed and rests there. A
hull of 15,000 t or more falls through the seabed instead, which is why the
ship weighs 5,000 t rather than the real ship's 27,500 t.

Live check: host a session with a connected client, board the ship from the
flight deck beside the island, walk the deck while it moves, then destroy it
and watch the wreck stay on the seabed on both peers. The ship's helm
component can close the captain's seat for the arena; it is open as placed.

## Remaining package and model issues

Workbench 1.9.0.37 logs `resource not registered` with `Setting null GUID`
for Suburban 1989's two armor test worlds, an HMAS Adelaide fittings material
and three Physics Rope resources. These warnings require corrections in the
owning Workshop packages.
The twelve repository-owned warnings cleared when launcher, authoring and
benchmark inputs moved outside the add-on roots.

## Live checks

After dependency or arena-content edits, refresh the affected arena snapshots
with the World Editor plugin and save the world before Play. A cleared snapshot
receipt deliberately refuses startup until that refresh completes.

In a hosted session, check the boat's play/stop control, station menu, horn, and
audio with seated players and a connected client. Confirm the obsolete radio
resource and missing horn sample no longer produce load errors.

With `MS_DuckmobileRace` and a connected client, assign a vehicle color and
confirm both peers see it on the duck, dashboard ducks, hood and roof frame, and
that color 0 restores the yellow.

On the watchtower, check movement, footsteps, bullet impacts, and penetration,
and confirm its missing-material error is gone. These checks require the actual
game; file inspection cannot establish them.
