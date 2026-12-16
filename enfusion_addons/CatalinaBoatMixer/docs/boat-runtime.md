# Boat runtime and integration

Use [authoring](authoring.md) for model import and initial setup and
[trials](trials.md) for handling calibration. Configure behavior in Workbench.
Boat prefabs own tuning; boat JSON files own reference bands and tool settings.

## What ships

Boats inherit `Core/Prefabs/Vehicles/Boats/CBM_Boat_Base.et`. Native components provide
vehicle simulation, buoyancy, seats, damage and network movement. Core adds helm control,
motor forces, water-motion correction and local presentation. Boat projects supply models,
collision, part slots and tuning.

Keep collision separate from the visual hull. Convex colliders provide terrain
contact; triangle meshes alone do not support dynamic hulls on terrain. Bounds anchors
preserve the dimensions native buoyancy uses. Keep the collision model as the wreck model
so destroyed boats retain seabed contact. Water-erasing geometry hides the rendered sea
inside a hull; physical water and water effects remain.

Core depends on Physics Moorings. Boat projects inherit its anchor presets and provide
placement and tuning. Follow [anchor authoring](authoring.md) and
[Physics Moorings](../../PhysicsMoorings/docs/anchors.md) for deployment and restraint rules.
The third-person pilot HUD counts lowered assemblies and separately warns about broken
lines or destroyed/resetting fittings. Weighing removes the lowered count; the broken
warning remains until reset. Anchors on another dynamic boat carried aboard are excluded.

## Interior lighting

Inherit Core's `Prefabs/Props/Lights/CBM_InteriorLights.et` for one lighting
assembly directly under the hull. Add the boat's light positions and emissive
fixtures to its inherited light manager. Slots on the day and night circuits switch
on the time manager's day and night start events, together with the base game's
street lamps. Wrecking switches directly from normal to emergency lights. Core also
holds the wall-light fixture for any boat to use:
its model, prefabs and `Configs/Lights/CBM_IndustrialWallLight.conf` with its
emergency variant. Source **Cast Shadow** is off on
`CBM_IndustrialWallLight_Source.et`: every shadowed lamp in view is a further render
of the hull each frame, and walls do not hide lamps from the engine. The emergency
variant and a boat's own source prefabs, such as Adelaide's bay and ramp lights,
inherit it and remain editable in Workbench.

For a moving boat, put each native vehicle probe under a collision-free mesh
entity that is a child of the boat in its prefab. Bake its coverage as named
`BOXVOL_` volumes in that entity's model: the renderer applies the mesh's full
transform to them. Separate meshes keep each probe's coverage independent
without changing the hull model or its buoyancy bounds. Author them in the
boat prefab, not in slots or nested part prefabs, so the probes can be edited
in a world that places the boat. Child `ProbeVolume` entities retain their
spawn-time orientation while following the probe's position, so they cannot
follow a turning or rolling hull.

Inherit `Prefabs/Vehicles/Core/Vehicle_Probe_base.et` for the probe. Its default
**Refresh** is **On demand** and **Capture Lights** is disabled. Edit the probe's
lighting in Workbench; enable **Capture Lights** for lamp bounce. Model-volume
**Lerp** and **EV** are under the model's import settings in **Visual > Volume
Params**. Reshape coverage in the source FBX and reimport, then restart Play.

**DX12 descriptor assert:** A hard camera cut onto Adelaide's deck can exhaust
Workbench Diag's dynamic SRV descriptor space and hang at
`m_iHighestSrvGpuDescUsed > BINDLESS_SRV_COUNT` in `enf_gpudescriptors.cpp:54`.
The ship's many sub-meshes multiply draw submissions across rendering passes.
`CBM_HMASAdelaide_Fence.et` batches compatible parts within ten rail sections
with independent LODs. The netting remains one draw; collision is unchanged.
The complete closest LOD uses 15 parts instead of the Workshop model's 126.
See [Fence sections and LODs](../../Adelaide/README-TECHNICAL.md#fence-sections-and-lods)
for section placement and culling.

## Propulsion

The captain presses **Space** to switch between **Direct** car-style controls and
**Helm Hold**, which retains both throttle and rudder when the controls are released.
The boat starts in Helm Hold by default; change **Helm Hold** under
`CBM_HelmComponent` > **Helm Controls** in Workbench to start in Direct instead.
Both starting configurations allow switching in game. A hint appears on entering
the helm and switching modes, in either camera view. The third-person pilot HUD
shows the current mode, switch binding and, in Helm Hold, both positions to 0.1%.

In Helm Hold, W/S adjust throttle from full astern through neutral to full ahead;
A/D adjust rudder from port through centre to starboard. These follow the native
thrust, brake and steering bindings. Throttle rates are 20 percentage points per
second normally, 60 with Shift and 2 with Ctrl. Rudder rates are 50, 100 and 5.
All six rates are editable in Workbench; Ctrl takes precedence over Shift.
Either axis stops at zero until its direction control is released and pressed
again. Opposing direction keys cancel adjustment.

Switching to Helm Hold captures the current throttle and rudder settings. Direction
controls already held must be released before adjustment starts. Switching to
Direct clears retained orders and immediately follows current controls; with no
controls held, propulsion goes to neutral and the rudder centres while the hull
coasts. Holding Space switches only once. Menus and locked pilot controls prevent
switching or adjustment.

With **Allow Player Takeover** enabled on a MotorPool navigation pilot, the
captain's normal get-in action can replace that internally spawned pilot.
Authority checks the entry point, character, seat reservation and vehicle lock
before releasing the AI crew. The route stops issuing orders, while its current
throttle and rudder transfer to Helm Hold. The engine stays running and the
captain can adjust both settings after releasing any held keys.
This interaction does not replace borrowed crew or another player.

Leaving or changing seats retains the mode and held positions on the boat, including
when another player takes the helm. Engine shutdown resets both positions to zero;
the mode remains selected. Entering the helm or returning from menus with direction
controls held requires releasing them before adjustment. AI uses native controls;
scripted empty-seat orders retain priority over held positions.

In Helm Hold the server uses the remote captain's native driving inputs and
resumes the retained levers when the seat empties. Applying the stored levers
while the captain was seated overwrote 327 of 485 moves in a Montique reverse
manoeuvre. The native inputs preserved all 271 control changes in order.

Every phantom axle requires a tyre and differential. Missing tyres can prevent simulation
and engine startup. Phantom wheels provide drivetrain load and water contact without ground
raycasts, friction or brake torque. In the original control mode, the brake/reverse
key orders astern thrust.

Push every boat through CBM motor slots and author no native `ThrustPoints`. Native thrust
follows the engine's own law: nothing up to 4% throttle, then a quarter of full thrust.

- Put `CBM_Outboard.et` in a boat slot at the propeller. Match visible motor steering to
  the outboard's lock angle. The helm's Coasting Rudder steers a boat whose throttle is
  closed and eases off as the push rises.
- Use `CBM_Pod.et` for azimuth pods. Pods add rudder force underway and opposed thrust for
  a pivot with the engine running and no throttle order. Tune rudder force, pivot share
  and yaw damping together. `CBM_Inboard.et` is a pod that does not pivot.

Motor forces run where the body is simulated. Moving a motor aft increases yaw leverage;
lowering it changes running trim. Recheck straight travel and turns after moving a slot.
Any throttle above zero pushes an outboard or pod: its propeller turns at the engine's revs
as a share of the revs the engine settles at under full throttle, and pushes by the square
of that share, so idle revs give a slow troll and the whole throttle range adds thrust.
Native engine damage also reduces CBM propulsion. An opposite thrust order waits for
modeled propeller spin to reach zero before thrust reverses, including on dedicated servers.
[Propeller spin](propeller_spin.md) owns visual setup and timing.

## Buoyancy and waves

The shared boat base uses native buoyancy without scripted reserve lift or water-motion
correction. Boat prefabs can opt into those aids. The reserve component's **Enabled**
checkbox switches both off without erasing their configured values.

Native buoyancy derives six lift points from root model bounds. Its lift, drag and thrust
scale with body mass, so changing mass chiefly changes collision and response to added
loads. Check grounding and wreck settling whenever mass or keel collision changes.

Core's `CBM_ShipMotionComponent` collects helm, reserve buoyancy, water-motion and
flooding contributions from one snapshot in `SIMULATE`, after native vehicle forces
and before integration. It then applies the combined velocity changes and impulses
at their force points. Force contributions require active, dynamic, non-kinematic
physics in `SIMULATION`; kinematic observers retain replication/playback. Deck carrying
remains separate.

Edit lift, sampling geometry and drag on the native buoyancy component in Workbench,
and center of mass on the rigid-body component. Depth Offset
boosts submerged-point response; it neither lifts dry points nor defines a height-to-lift
curve. Negative offsets can make lift decrease with immersion. Tune lift, point geometry
and offset together, then check recovery underway as well as static reserve. Native
vertical drag opposes surfacing more strongly while traveling forward.

`CBM_ReserveBuoyancyComponent` adds lift from measured hull sections above the calm
waterline. Author stations per boat: inherited object arrays add entries. Refit station
geometry with `fit_reserve_stations.py` after changing the hull. Displacement sets the
volume reference; Gain scales lift, Damping controls entry response, and Station Cap
bounds each section's force. Dry sections add no force, rising sections never pull down,
and flooding reduces reserve lift to zero.

The server replicates **Gain** so the captain predicts reserve lift with the
value authored on the placed boat, including any override of the prefab.

When enabled, the same component can correct native vertical damping to follow water motion.
Water Motion controls its share. Water Plane averages sampled water across the hull and requires Water
Motion above zero. This reduces response to waves shorter than the hull and rejects invalid
flat-patch ocean readings. Destroyed or fully flooded boats use native damping so surface
motion cannot carry a submerged wreck.

While inverted, water-motion correction also restores horizontal resistance lost when a low
centre of mass rises above the water. It uses the existing drag settings and upright
centre-of-mass offset, without changing vertical buoyancy.

A calm-water period match does not establish good behavior in waves. Check end immersion,
airtime, entry impacts, roll and pitch at rest and underway. Native lift-point geometry
couples natural periods; one tune may not match every real motion target.

Adelaide uses a native-only profile. Catalina retains its reserve/water-motion assistance
while its experimental native recipe is compared against that starting point.
[Trials](trials.md) owns native search requirements
and validation; do not apply a different native profile without configuring that boat's
recipe and checking the resulting behavior.

## Large boats

Small boats use `CBM_ShipMotionComponent` with its **Enabled** option off. Adelaide turns
it on, and with [pose playback](flight-deck.md) that is what a ship needs beyond a boat:

- **Momentum class.** The hull stays in the game's Huge momentum response class at any
  speed. The game re-picks a vehicle's class twice a second from mass times speed, on a
  scale set for cars, and a body in a momentum class gets no collision from
  destructible-class props its size or smaller. A ship crosses every threshold below
  3 cm/s, so a prop it had slid into turned solid as it came to rest and threw it out.
- **Vehicle parts.** A part on a static or kinematic body, such as a door, rocket pod or
  turret, is infinitely heavy and never pushes its vehicle: a Montique's cabin door stopped
  Adelaide from 25 mph. Every vehicle's Normal-class parts take the Huge destructible class,
  which any Huge-momentum body passes through, so a ship meets only the vehicle's own body.
- **Damping.** The component's native linear and angular damping replace the RigidBody's.
- **Sleep aground.** Alive, the ship sleeps where it lies still on the terrain or on
  something solid lying on it. Other flooding boats sleep only as wrecks.
- **Thin keel pieces.** The engine carries a hull on terrain reliably only through thin
  colliders: build its keel lines with an `arc`, as [authoring](authoring.md) describes.

One rule puts a hull to sleep, set on the component: it lies on the ground, its centre of
mass stays within **Sleep Movement Percent** of the waterline length of one saved point
for **Sleep Seconds** (0.5% and 5 by default), and its propeller gives no push. Rotation
does not count: a fraction of a degree moves a long hull's ends further than the
allowance. The window only has to tell rest from a passing stop, so a large hull shortens
it with a proportionally smaller allowance and the same speed limit: Adelaide sleeps after
1 second within 0.1%. Exceeding the allowance restarts the window, so slow travel
accumulates. A hull lying still reports its ground contact in bursts, so a report holds
until the centre has travelled as far as that speed limit covers in a quarter second.
Boats need positive waterline dimensions on their hull-effects component, including on
dedicated servers.

A hull lies on the ground when ground touches it, within 5 cm: the terrain, or an object
the hull does not break through. The engine also reports ground a few metres below a hull,
which does not count: a hull afloat can keep as still as one aground. Alive, the terrain
must also be in that reach, as it is under a hull lying on stones or paving: nothing wakes
a sleeping hull whose support is taken away, and the terrain cannot be.

A sleeping hull keeps its mass and collider, collision-only, with ordinary collision
response so that it supports released destructible cargo; a settled wreck keeps that
response through a blow's wake. It neither creeps nor twitches, and costs about a quarter
of an awake grounded hull's physics. Four things wake it: its propeller's push (an
engine running with its throttle open, or with its helm over on a boat whose pods pivot
it, by key, lever or script), a blow whose incoming momentum could move it through its
allowance in Sleep Seconds, whose impulse the waking body receives, water filling or
draining a live hull, and being moved by anything else. Awake it returns to its momentum class and sleeps again once the ground
has reported anew and it lies still. Destroyed asleep, it stays asleep. Sleep replicates
to other machines and late joiners.

## Crew and deck behavior

Use real teleporting compartment doors for seats inside hollow collision. Fake doors and
native destruction exits can leave occupants at the seat instead of on deck. CBM routes
destruction exits through authored doors and supports teleport exits underway. Ordinary
get-out speed restrictions still apply.

Place door points on clear walkable deck with room for a standing character. CBM can move
blocked exits to nearby clear deck, but crowded decks still need a hosted check. Include
all walkable surfaces in character linking. Vehicle roots can receive contacts reported
for slotted parts; part-prefab entries alone do not cover these root contacts.

Native linking covers the shared boat base, including custom ships that do not
inherit a named boat prefab. It carries standing crew. CBM's deck
configuration lifts the speed and acceleration limits of the game's truck-bed linking,
which release crew above 80 km/h and when a boat changes owner; the tilt limit still
applies. Standing characters are protected from collision damage by their own boat, and
so is a character on their feet over the deck without the boat's link, as just after a
spawn or a Game Master move. Vehicles and cargo on the deck hurt them by the game's rule
judged by their own motion against the deck. A ragdoll that lies on a
[flight deck](flight-deck.md#what-core-does-and-why) is linked to it: its own boat does
not hurt it, and its fall is judged by its hips against the deck. Other ragdolls and
other vehicles keep native damage behavior. A landing on the boat hurts by the speed of
the fall onto its deck; the game's own rule counts the boat's speed over the world as
well.

Ship spawning uses VoroDeploy and CBM's deck-link handover. The implementing scenario
or Mil Slop matchup owns its spawn zones; production ship prefabs contain none.
`Prefabs/Spawning/CBM_SpawnGameMode.et` and `CBM_SpawnArea.et` are optional presets
for standalone scenarios. A game mode of your own must keep **Use Spawn Preload** on, as
the preset does and the game's plain game mode does not: without it a joining player
[falls through the ship](flight-deck.md#people). Place the area beneath the ship and edit its child polygon
over clear deck; the parent supplies the moving frame. Adelaide's variant has a
larger polygon for several players. The supplied
group is teamless; edit it for faction access and keep the game-mode boundary large
enough for the route. The game mode owns the `cbm` arena; areas on any number of
ships contribute zones to it. Groups for the same faction share their zones and
must use the same capacity behavior. See
[VoroDeploy](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_addons/VoroDeploy/README-TECHNICAL.md#ship-decks) for editor snapping
and Mil Slop's per-round ship binding.

Enable **Collision Damage > Surface Relative Crash Damage** on `CBM_HelmComponent` for a
large ship. It is off in the shared boat prefab and on for Adelaide. Vehicle impacts against
the ship or its attached parts use the contacting vehicle's mass and its closing speed
along the surface normal, calculated from the engine's cached collision velocities. This
treats the ship as a moving wall without multiplying damage by its mass or losing impact
severity when the solver spreads an impulse across contact points. Either vehicle can be
moving; decks, wet docks and the outer hull use the same rule. Motion along the surface
and separating motion do not add damage. Native vehicle and occupant damage thresholds,
hit zones and destruction still apply. Disabling the option restores stock collision damage.

The correction runs on the server after native impulse filtering, contact aggregation and
continued-contact suppression, without another contact callback or per-frame scan. A
separate vehicle carried on the ship does not inherit its setting. The setting changes
damage received by the contacting vehicle and its occupants; the ship's own damage uses
the other object's setting, and projectiles and character contacts keep their existing rules.

Cargo and vehicles use Adelaide's
[deck carry component](../../Adelaide/README-TECHNICAL.md#cargo-and-vehicles-on-the-decks).
The separate [deck velocity-matching experiment](deck-velocity-matching.md)
measures load transfer in Trials.

## Water effects

Author waterline points and beam on `CBM_HullWaterEffectsComponent` with `measure_hull.py`.
Keep phantom wheels submerged at rest for native liquid contact. Source placement and local
water contact gate emission, but particles do not provide complete hull collision. Inspect
turns and waves for intrusion.

The Hull effects category holds the mist and waves' switch, start speed and bow and stern
points, then the mist, the waves and the foam mat, each with its switch, file and dials. Files
play as authored: the script places each source and switches its births, and changes only the
mist's Velocity and Size, which come in from Start Speed to Full Speed along
`1 - (1 - s)^weight` (Mist Velocity Weight, Mist Size Weight). Mist Spray Angle and Elevation
aim the mist at every point; a point's Spray Direction sets only its side and stand-off. The
mist plays Mist Height above the water; a point's height only decides when it plays. Waves
play only files a boat sets. The foam mat plays at the stern point in both directions above
Foam Start Speed, at the height of the lowest water along the hull or below the lowest height any
optional Interior Point reached over Interior Memory (60 s), in a frame with z straight up, so flat sprites lie on the water with
`Angles 0 0 0`. A file's own BirthRateVel grows births with speed. Stopped sources let their
particles play out. VelAffect passes on a source's travel but never its rise.

The Thrust effect category plays every thruster's prop effects from the hull. The V
(`m_sThrustEffect`) plays behind a prop turning ahead and, turned about, ahead of one turning
astern, at the still waterline. The swirl (`m_sSwirlEffect`) plays at `m_iSwirlBlades` points
round the shaft at the blade tips. Both come in with prop spin along Birth Weight from their
birth floors; the V's size follows Thrust Size Weight. The hull's tilt can turn the V's line and
the swirl's jet down but never raises them above their level-water angle, and the V's VelAffect
takes the boat's velocity without its rise. Each motor's `CBM_PropWashComponent`
keeps only its diameter and outlet. The defaults keep the swirl off and play no V without a
file; the Catalina plays both, and the Adelaide carries its V switched off.

The effects worlds hold their boat at speed and cycle showcase cameras with the boat's effects
as it ships; tune on the prefab so the worlds play its settings.

Use [hull-effects validation](hull-effects-validation.md) and
[foam validation](foam-validation.md). Use one helm-driving validation entity at a time;
disable inspection/validation modes before manual driving.

## Lights and props

`CBM_ExclusiveLightUserAction` provides mutually exclusive switch positions. Give each its
own light type: the native manager shares state by type, not side. Emissive surface
multipliers must be integers. Dashboard state needs a real light slot as well as surfaces.

Core's key float is a visual slot attachment with a pendulum and light. Position it through
slot Offset/Angles and configure the swing half-space for the cockpit. Change both body
Color and Emissive when recoloring it. Material glow and the attached light have separate
brightness controls. The pole-light prefab uses the vehicle-light workflow.

[Sound](sound.md) owns audio setup. [Compartments](compartments.md) owns flooding, engine
damage and repairs.

## Scripting a boat

`CBM_HelmComponent.Find(entity)` resolves the boat's helm. Server calls to `StartEngine`,
`SetThrottle` and `SetRudder` take scripted control; `ReleaseHelm` releases it. Throttle
and rudder use -1 to 1. A seated pilot takes precedence. Client calls do not command the
boat. Startup can fail if vehicle simulation did not initialize.

A player taking the helm inherits the current scripted throttle and rudder in
Helm Hold and can adjust them. Leaving the seat retains those held positions.
A script can take control again after they leave.
Releasing scripted control resets the held positions to zero instead of restoring
the former pilot's setting.

The helm also measures the boat's response every physics step where the boat is
simulated, which is the server for a scripted boat:

- `GetDrag` is the drag along the hull per metre: the thrust the helm applied, less
  the acceleration the hull got, fitted against the speed squared.
- `GetTopSpeed` is where the full thrust ahead, with the engine's damage, meets
  that drag.
- `GetStoppingDistance(speed)` is the run to rest at full astern, including the
  coast while the propeller runs down to turn astern.
- `GetTurnRadius` is the radius of the track at full rudder, fitted from the yaw
  rate over the speed through the water while the boat makes headway with no push
  astern. It is 0 until the boat has turned.
- `GetTurnRadiusAt(push)` is that radius at a share of the full thrust ahead. The
  fit takes the radius as a line in the push, so it tells whether more push turns
  the boat tighter, as with an outboard or pods. It is 0 until the boat has turned
  at pushes spread widely enough to tell.
- `CanPivot` is whether pods either side of the centre line, with a Pivot Share,
  turn the boat in place while the engine runs with no power ordered.

Each fit forgets over 20 seconds of what it measures, so engine damage and
flooding show in these values as they happen. The drag stays near the tune's
value until the boat has run fast enough to show its own. The radius is measured
from 1 m/s; a pivot turns the boat below that.

```c
CBM_HelmComponent helm = CBM_HelmComponent.Find(boat);
if (helm && helm.StartEngine())
{
    helm.SetThrottle(1);
    helm.SetRudder(0.5);
}
```

Disable **Player Helm** for a prop or script-only boat. This blocks player helm boarding
and AI piloting. Script orders use the same propulsion and handling as player input.

### Boat sequences

Parent `Core/Prefabs/Components/Sequence/CBM_BoatSequence.et` to the boat.
Its **CBM Boat Navigation** component owns navigation, timers and all actions.
The prefab is the route; Boat Navigation owns its internal driver. Drag waypoint and
event-marker prefabs directly beneath it. Set departure and default throttle here; disable **Navigate**
to use timers independently. The ship keeps its handling components and needs
no navigation component.
See [vehicle sequences](https://github.com/ShelbyJenkins/milslop/blob/a411f6e516c8d91df876911c34ff46839e10b490/enfusion_addons/MotorPool/docs/systems/vehicle-sequence/README.md)
for rule timing, player takeover and waypoint authoring.

Add these action types to **Events**, **Arrival Events**, or a route marker:

- **CBM_HealthRule** sets hull compartments, engine compartments or both to a
  remaining health percentage. Native Hull HP is derived from these compartments.
  Wrecks cannot be revived, and retained water drains normally after repair.
- **CBM_FloodingRule** sets compartment water once, after which normal fill/drain
  resumes. Engine water can stop propulsion. **CBM_RandomFloodingRule** samples
  each selected compartment independently between its percentage bounds.
- **CBM_LowerAnchorRule** operates the selected anchors using normal winch timing
  and speed/damage checks. Empty Anchor Ids selects every anchor on this boat,
  excluding carried boats. Missing or uninitialized anchors retry for five seconds.

Flooding events select compartment Slot numbers, starting at zero; an empty list
selects all hull and engine compartments. Invalid slots skip the whole event.
Anchor Ids come from each assembly's `PM_BoatAnchorComponent`: Catalina uses
`bow`; Adelaide uses `bow_port`, `bow_starboard`, `stern_port`, `stern_starboard`.

**Start Anchors Deployed** deploys the selected **Spawn Anchor Ids** at spawn
without winch delay; normal settling and speed/damage checks still apply.
An anchor in **Arrival Events** with Start Time zero lowers anchors when the
route arrives and stops.

CBM's navigation adapter steers from the ship's actual position, heading and yaw,
including while it orders astern. Endpoint braking scales the authored astern
thrust by the share the engine's damage leaves. Arrival requires horizontal
speed below 0.2 m/s and a stop within half a hull length of the endpoint, with a
minimum tolerance of 3 m. A stop outside that tolerance logs a warning and does
not trigger arrival events.

## Infinite fuel

Enable **Fuel > Infinite Fuel** on the helm to suppress consumption, leaks and fuel transfer
and hide the pilot's fuel gauge/warning. CBM retains native fuel for startup. Damage and
drowning still stop propulsion.

Server scripts can use `SetInfiniteFuelEnabled`; `IsInfiniteFuelEnabled` reads the
replicated setting. Disabling it restores saved fuel quantity and transfer permissions.

## Handling

Handling blends native behavior at 1 with assisted handling at 3. Each authored Assisted value
replaces its native one: acceleration ahead and astern, drag along the hull and added steering.
A value left at 0 keeps the native one, or follows a target: Assisted Seconds To Speed scales the
native thrust and drag by the factor that reaches 90% of top speed in that time, so the top
speed stays native, and Assisted Turn Scale holds the yaw ahead to the native turning radius
divided by the scale, easing it in over a second. The targets need the hull's
[Measured values](trials.md#assisted-handling). The built-in drag estimate fits the
HMAS Adelaide only. A boat above setting 1 with nothing to apply keeps native handling and logs
a warning. Player and script input use the same blend.

Astern Drag limits reverse speed independently of thrust. Astern Yaw Relief reduces yaw
damping during sternway.

Rest Yaw Relief and Drift Resistance let a slow hull answer its helm. The native yaw damping
and the native drag across the hull do not grow with speed, so a slow boat turns only as
fast as its push overcomes full damping, and a turning hull slides wide of its heading. Rest
Yaw Relief eases the yaw damping below the native top speed: the hull keeps the share of it
that its speed through the water, counting the speed its ends turn at, is of that top speed,
and at rest the share the relief leaves. Drift Resistance pushes back across a hull moving
at a drift angle, in proportion to its speed along the hull, so the hull carves its turn.
Set them together: without drift resistance, a hull eased of its yaw damping slides round
in place under full push.

Tune all four for the hull and motor arrangement; small-boat values are unsuitable for a
capital ship. Check acceleration, crash stops, sternway turns, slow turns and pivots
together in [trials](trials.md).
