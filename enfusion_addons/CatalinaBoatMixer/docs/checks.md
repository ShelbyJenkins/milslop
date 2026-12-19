# Checks

The [Development project](../Trials/README.md)
owns shared automated engine checks for CBM boats.
Flight-deck acceptance lives in `Trials/Scripts/Game/Checks/ShipAcceptance`;
physics experiments and benchmarks live in `Checks/LibraryDiagnostics`. See
[ship integration](flight-deck.md) for authoring a boat's test fixtures.
Other automated assertions remain under `Trials/Scripts/Game/Checks`; settings live in
the boat config or the test components authored in Workbench. A completed script does not replace
hosted observation of rendering, interactions or ownership.

## Run a check

Install the dedicated server and required Workshop add-ons. Generate each
loaded project's resource catalog through its normal Workbench validation.
Run from the CatalinaBoatMixer add-on directory:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File ./tools/Run-CBM_Checks.ps1 -Boat HMAS_Adelaide -Check beach
```

The runner loads the shared development addon alongside the world owner,
prints a temporary session directory,
records cases and terminal results, and stops its own processes. Use
`-SessionDirectory` to choose another output location. Keep run captures outside
the repository. The script's parameter help owns the check list and options.

`flooding`, `flood-override`, `overtopping`, `held-wreck` and `engine-flood`
run the server and observer assertions together by default. Both
peers must report completion for the selected check and pass; a missing observer
fails the run. Summaries identify each peer's results. Use a fresh session directory.
`-Observer:$false` retains an authority-only diagnostic, labelled in the summary;
it does not complete the combined test. Heavy flooding retains its separate
server-only scenario. Captain and late-join variants retain their additional checks.

Argument-free launchers in `tools/` select these existing fixtures:

| Launcher | Boat / world |
| --- | --- |
| `Check-CBM-FloodOverride.cmd` | Montique flooding |
| `Check-CBM-Overtopping.cmd` | Montique flooding |
| `Check-CBM-EngineFlood.cmd` | Montique flooding |
| `Check-CBM-HeldWreck.cmd` | Adelaide flooding |
| `Check-CBM-Flooding.cmd` | Adelaide free drive |

Useful hosted variants:

```powershell
./tools/Run-CBM_Checks.ps1 -Boat HMAS_Adelaide -Check deck -Underway -Game -Waves
./tools/Run-CBM_Checks.ps1 -Boat Montique -Check movement -Player helm
./tools/Run-CBM_Checks.ps1 -Boat HMAS_Adelaide -Check spawnpoint -Respawn
./tools/Run-CBM_Checks.ps1 -Boat HMAS_Adelaide -Check fuel -Observer -Captain
```

For `movement`, `-Markers` isolates named bots and `-Player` assigns a marker to
a real client; `-Game` uses the local player. A crowded bot failure should be
repeated with one marker and a player before changing boat behavior.
`spawnpoint -Respawn` checks multiple ship areas and VoroDeploy deployment at rest,
with a retained corpse, underway and during port and starboard turns. Both peers
observe survival, linking and the committed
deck-relative position before the next spawn; turning cases begin once the boat
is moving and turning. Without `-Respawn`, bots use the same placement service.
For `reverse-key`, use `-LocalPilot` so actual native input reaches the helm.
The `reverse-key` check temporarily selects original throttle
controls on its test boat. The sea-trial throttle-release probe does the same
while measuring coasting in gear. Cleanup restores the boat's previous setting;
other tests and worlds retain their authored throttle mode.
`shots` runs in Workbench Play and captures configured viewpoints.

During the fuel check, inspect the seated HUD as finite fuel exhausts and
Infinite Fuel is toggled. The fuel gauge and fuel-damage indicator must follow
the mode while other gauges keep their layout. Tank destruction, mechanical
engine failure and drowning must retain their intended effects. See
[infinite fuel](boat-runtime.md#infinite-fuel) for behavior.

## CBM-HELM-THROTTLE — Direct and Helm Hold controls

Open Montique's `CBM_Montique_HelmIntegration` world with its owning launcher,
which loads the Trials addon, and run local Play. Spawn a local player within
60 seconds and leave the controls alone. The boat's enabled
`CBM_ThrottleRegressionComponent` seats that player and starts the engine.
The test world authors Helm Hold and the default 20/60/2 throttle and 50/100/5
rudder rates. **Enabled** and **Auto Seat** are editable in Workbench. To test
another boat, add the component with the same rates and no active vehicle sequence;
with Auto Seat off, enter its helm and start at neutral and centre yourself.

The sequence injects the W/S, A/D, Shift, Ctrl and Space input actions, including
the native turbo and handbrake actions that share Shift and Space. Cases cover
both axes' rates and limits, modifier precedence, opposing controls, release to
hold, both zero-crossing stops, locked controls, mode changes with controls held
or released, holding Space, repeated taps, capture ahead and astern, engine-off
switching, shutdown/restart, seat exit/re-entry and empty-seat script takeover.
Each case declares expected results independently of the production adjustment
helper. Rate checks use the duration actually passed to the production frame.
Held positions are checked every frame during capture and hold cases. Physics
checks run immediately after `ContributeMotion` and verify throttle, rudder,
gear and brake; Direct cases also require the native controller to respond.
Every case requires at least two physics samples, and a watchdog fails a stalled
run instead of reporting success without observations.

Rejection regressions lock the controls at request delivery, after the Space input
has predicted a mode switch. They require the server to reject that switch and
the correction to restore the authoritative mode and both held positions. Both
switch directions are covered, along with release-to-resume after unlocking and
an old correction arriving after a newer successful switch. These use the local
request/correction handlers with deterministic delivery ordering; remote RPC
transport remains part of the multiplayer check.

The log emits `CBM_HELM_INTEGRATION event=case result=PASS` for each completed case
and a final `CBM_HELM_INTEGRATION result=PASS` or `FAIL`, including the failing
case and observed values. Inputs are released, pilot locking and the persistent
handbrake state restored, and the engine stopped on completion or failure.
Stop Play after the result.

Action injection exercises the production input/frame/simulation path, including
while unfocused; it does not synthesize operating-system keyboard events. Physical
bindings, simultaneous A/D resolution, menu context routing, HUD rendering and
multiplayer replication still require the manual checks below.

Host a boat in open water with two connected players and no active vehicle sequence.
Repeat on Catalina 79 and Adelaide, including a remote client as captain.

- With Helm Hold enabled, start the engine. W increases the displayed position,
  S decreases it, and releasing either key leaves the displayed value and propulsion
  set. Confirm the default normal/Shift/Ctrl rates of 20/60/2 percentage points per
  second. Both modifiers together use Ctrl's rate; both direction keys hold position.
- From ahead, hold S through neutral. It must stop at exactly zero until S is released
  and pressed again. Repeat from astern with W, at all three adjustment rates.
  Confirm both endpoints clamp at 100% and steering still works while adjusting.
- A/D adjust and hold rudder, with positive readouts labelled starboard and negative
  readouts port. Verify normal/Shift/Ctrl rates of 50/100/5 percentage points per
  second, both endpoints, opposing-key cancellation, and the release-to-cross-centre
  stop in both directions. Check that steering and throttle adjust independently.
- Switch Direct to Helm Hold while accelerating, reversing and turning. The current
  settings must be captured, and held direction keys must require release before
  adjusting them. Switch back with no keys held: throttle must clear and rudder
  centre, while the boat coasts. Repeat with W, S, A or D held: Direct must follow
  that input immediately. Hold Space, tap rapidly, and double-tap: each press must
  switch once, without a handbrake effect. Repeat with the engine stopped.
- Set precise throttle and rudder values, release the keys, leave the pilot seat,
  then return. The mode and both values must persist. Repeat in Direct and by switching to a passenger seat, by the other
  player taking the helm, and by the captain disconnecting. Check ownership transfer
  from a remote client to the server. A passenger or former captain must not change them remotely.
- Stop the engine with nonzero throttle and rudder, restart, and verify both are
  zero with the selected mode retained. Repeat with fuel exhaustion and engine
  damage. No delayed input may restore the old positions.
- Verify the mode, switch binding and percentage/direction HUD in third person at 1920x1080, including with
  deployed and broken anchors. It must not overlap adjacent gauges and must hide in
  first person, in menus, and when leaving the pilot seat. Opening a menu or entering
  the seat with W/S/A/D held must not adjust either axis until released. Space must
  not switch modes in a menu or while pilot controls are locked. Returning from a
  menu with Space held must require release and a new press.
- With a remote captain, lock controls on the server while a mode switch is in
  flight. Rejection must restore the captain's HUD mode and held positions to the
  server's values. Unlocking must not reapply the rejected switch or adjust held
  controls until released. An older correction must not undo a newer accepted
  switch, a shutdown reset, or a later visit to the helm.
- In first and third person, verify the entry/switch hint explains the current mode
  and shows the Space binding. In Direct the persistent HUD shows the mode and switch
  hint, with the held-position readouts hidden.
- Disable Helm Hold on a second boat in Workbench. Confirm Direct press/release
  throttle, reverse, steering and Shift behavior, then switch to Helm Hold and back.
  Check native AI driving and scripted empty-helm orders in both configurations.

## CBM-HELM-MP — Helm Hold on a remote captain and a late client

Core's `tools/Run-MultiplayerValidation.cmd` runs it on Montique. A client captain sets Helm Hold
through the driving actions, reports, steps out of the seat and leaves the game, then a second
client joins; both must report the server's mode and held positions. The captain leaves first
because local clients share one identity and the server drops a second connected one.

## CBM-BOAT-CLIENT-MOTION — powered Catalina on a connected client

Host Catalina's FreeDrive world on a dedicated server and have a connected client
take the pilot seat. Use calm water and zero wind. In Workbench, disable **Wind Drives
Current** on the sea controller; compare **Independent Current X/Z** at zero and
0.8 m/s along the initial heading. If using NS_OceanTest, disable its wave measurement
HUD while checking frame continuity.

Keep the full turning circle clear of docks and other obstacles, and leave occupant
damage enabled so unintended collision damage remains visible during the check.

Accelerate to a held 60% throttle, cruise for at least a minute, turn both ways, and
return to neutral to coast. Repeat with current against the initial heading. Check
first- and third-person views: the hull and camera must move continuously without
periodic pitch snaps, pauses or catch-up jumps. Confirm throttle and steering reach
the server and that steering remains responsive. Leave and re-enter
the helm to check the ownership handover. A smooth server alone does not pass this check.

Repeat sustained full-throttle turns with the current controller's **Push Period** at
4 and 16. The vehicle must receive current every physics step at either setting, with
no periodic sideways velocity kicks; loose props retain the selected push period.

## CBM-SEQUENCE — Sequence logic

`Check-Montique-Sequence.cmd` runs server-side code regressions using the
existing Montique sequence scene: retry ordering and expiry, movement's priority
over engine actions, crossing the route start, starting at the ship with one destination,
and ordered waypoint actions on rounded or revisited sections. Prediction checks
cover propeller reversal, independence from live drag history, convergence when
halving the simulation step, and an unchanged approach when extending a route.
Navigation checks cover literal Direct inputs, measured response affecting CBM
speed, braking and steering, return-point selection, and no-progress status with
engine outages excluded from the timeout. These use controlled response inputs;
they do not establish recovery success for every damaged ship or sea condition.
These checks supply
their own inputs and finish
without waiting for the boats to travel their authored routes or run their timers.

`Check-CBM-RoutePreview.cmd` runs the model regressions on Adelaide and Montique
in their existing free-drive worlds. Pod cases start across the
route so the finer step must sustain a pivot. These are numerical regressions;
physical accuracy still requires comparing the Workbench line with a live run.

## The boat's config

The config's `checks` section supplies terrain, fixtures and acceptance limits.
Use the existing boat configs as authoring examples. Set deep-water positions
for sinking checks, clear approach paths for beaching, level terrain for runway
checks and reachable deck points for characters. Extend observation windows to
cover the hull's fill, drain and settling times. An invalid setup is a failed
setup, not passing coverage.

### Montique and Catalina 79 flooding checks

Use Montique's flooding world for its Hull and Engine regions:

```powershell
./tools/Run-CBM_Checks.ps1 -Boat Montique -Check flood-override
./tools/Run-CBM_Checks.ps1 -Boat Montique -Check overtopping
./tools/Run-CBM_Checks.ps1 -Boat Montique -Check engine-flood
./tools/Run-CBM_Checks.ps1 -Boat Montique -Check hull-flood -TimeoutSeconds 360
```

Its Bow and Stern regions are both Hull regions; `hull-flood` damages every Hull
region to half its capacity. Inside the private repository, the Catalina's flooding
world serves the same four checks with `-Boat Catalina_79`.

Observe damage, progressive filling, draft change, native repair and drainage.
Verify the authored repair contexts and at-sea ceiling through real held wrench
interactions while moving. Adelaide's asymmetric `flooding` and `held-wreck`
cases require port and starboard hull regions and do not fit these layouts.

For Adelaide, select the desired sequence:

```powershell
./tools/Run-CBM_Checks.ps1 -Boat HMAS_Adelaide -Check flood-override
./tools/Run-CBM_Checks.ps1 -Boat HMAS_Adelaide -Check held-wreck
./tools/Run-CBM_Checks.ps1 -Boat HMAS_Adelaide -Check overtopping
./tools/Run-CBM_Checks.ps1 -Boat HMAS_Adelaide -Check flooding -Captain
./tools/Run-CBM_Checks.ps1 -Boat HMAS_Adelaide -Check flooding -Controls -Captain -LateJoin
./tools/Run-CBM_Checks.ps1 -Boat HMAS_Adelaide -Check flooding -Heavy -Waves
```

Diagnostic override, held-water and overtopping checks use test components in
the manual flooding world. Observe their replicated inputs without treating
them as native damage coverage. `held-wreck` requires a freely simulated hull:
15 seconds after full flooding the wreck must still be descending or touch the
seabed fore and aft of its centre of mass. `overtopping` temporarily controls
pose to isolate ingress rules.
See [overtopping](compartments.md#overtopping-damaged-compartments) and
[engine compartments](compartments.md#engine-compartments) for setup and manual checks.

`-Controls` exercises registered test actions before flooding; verify actual
menu selection and client dispatch separately. `-LateJoin` connects after port
damage, while `-Captain` requires native seat entry and pilot ownership.
`-Heavy` exercises severe asymmetry without an observer; it cannot be combined
with `-Observer`, `-Captain` or `-LateJoin`.

### CBM-OBS-FLOODING — Damage changes support and visible attitude

Host Adelaide with a connected client in calm deep water. Run `flooding` with
`-Captain` and watch the external view: port damage must develop list
progressively, matching starboard damage must reduce it, repair must drain and
recover attitude, and destruction must sink the hull without a teleport or
violent spin. Inspect both machines' state alongside the visible motion.

Each client capture requires five seconds after Adelaide settles. Increasing
the hold from 45 s to 55 s gave the port capture 14.3 s (up from 4.3 s)
and the paired capture 11.4 s (up from 2.8 s).

### CBM-OBS-FLOODING-REPLICATION — Joining and piloting an already damaged ship

Damage a quarter, connect another client after list develops, and compare
damage, water and attitude. Take, leave and retake the helm while damaged;
support must remain continuous without doubled list. Repeat mirrored and aft
damage on fresh ships. `-LateJoin -Captain` covers arrival and initial seat entry,
but these repeated transfers and alternate regions need manual observation.

## CBM-OBS-CAPITAL-SHIP-CRASH — Vehicles bump Adelaide without mass-amplified damage

In a hosted world with a connected client, enable **Collision Damage > Surface
Relative Crash Damage** on the ship's helm. Compare a vehicle striking a stopped
ship with the moving ship striking a stopped vehicle at the same closing speed
and contact orientation. Include a 12 m/s Catalina impact against Adelaide's side
in both directions: neither may become harmless because the impulse is divided
among contact points. Also check a fast tangential pass with a gentle normal bump.
Exercise the outer hull and attached parts with the Catalina and a second boat.
Check the deck walls with a wheeled vehicle.
An ordinary bump must not destroy the vehicle; a hard impact must retain native
vehicle and occupant damage. Destruction depends on the target's own collision
thresholds and hit zones, rather than a boat type or forced destruction rule.

Enter the wet dock at low relative speed while Adelaide moves, bump its walls,
and repeat a hard interior impact. Use the same damage expectations inside and
outside. Observe parked vehicles on a loaded deck in waves: shared ship motion
must not cause crash damage. Compare contact counts, processed collision counts
and script cost with the helm option disabled; continued resting contacts must
keep the stock filtering and suppression.

Disable the option and verify stock damage returns. Enable it on another CBM
boat to check reuse, and confirm that a separate vehicle carried on the ship
does not inherit the option. Inspect the connected client's damage state,
character contacts and gunfire as well as the server's collision records.

## Projectile and grenade damage

```powershell
./tools/Run-CBM_Checks.ps1 -Boat Montique -Check damage
```

The check uses native projectiles and grenades against fresh boats. Configure
interior shot paths and grenade positions in `checks.damage`. Observe actual
impacts, crew cover and repair interaction in a client session.

## Hull penetration

```powershell
./tools/Run-CBM_Checks.ps1 -Boat Montique -Check penetration
```

The check measures how often rounds fired at the hull hurt someone inside. A
free flight of each round first gives its speed at each range. For every round,
range, impact angle and hull spot, a round then starts just outside the hull at
that speed, on a level line to a character standing inside. A control round
with the same speed, direction and aim height hits a character on the open
deck. Each case logs whether the round reached the occupant, the speeds it hit
with and its damage as a share of the control's. Window panes have cases of
their own outside the hull shares. `checks.penetration` sets the rounds and
their classes, the ranges, angles, spots, panes and control position, and the
band each class's share of hurt occupants must lie in.

Each fire-geometry face a round crosses takes `Thickness × Density × Kinetic
Penetration Resistance / (cos(angle) × Penetration Depth × Penetration Density /
Penetration Speed)` off its speed, even under a Value thickness override; the
base-game rifle rounds leave Penetration Density unset, and their losses match
7.86. A round that keeps any speed goes on, and its damage scales with that
speed. A round meets the hull
a few percent below its range speed, the drag of one simulation step. Tune a
hull through the thickness in its game materials; that needs no recompile.

## The movement test layout

Place a Trials layout prefab under the boat at its model origin in the
free-drive world. It replicates to the connected player. Use:

- `CBM_TestSpot.et` above a walkable surface.
- `CBM_TestRoute.et` with a point at every turn and stair endpoint.
- `CBM_TestSeat.et` beside the intended compartment door.

The marker's Label identifies cases and the `-Player` role. Edit routes in the
layout prefab: points on a placed copy append to inherited points. Keep routes
clear of spots, doors and other routes to avoid character crowding. Repeat
suspect exits with one marker and a real player. Inspect standing, walking,
seating and exits through acceleration, turns and stopping.

## Adding a check

Derive from `CBMC_Check` under Trials, register it in the factory and runner,
and report setup failures, individual cases and one terminal result.
Client checks must participate in the runner's machine completion tracking.
Rendering checks need a graphical session. New game-class hooks must remain
inactive unless their check is requested.

## CBM-OBS-TOOLBOX — Adelaide supply boxes

Host Adelaide with two clients. Visit every supply box while stationary and
underway: storage and interaction positions must follow the ship. Remove part
and all of a box's stock, return items before refill, and leave a full box
through successive ticks. Only missing stock may be replaced; deposits must
survive, full storage must not eject items, and other boxes must be unaffected.
Two clients taking one item must yield one recipient. Repeat after late join
and without a supply manager, then delete the ship and inspect callback cleanup.

## CBM-FIRE-LARGE-SHIP - Native fire smoke is visible from Adelaide's bridge

Trigger native hull burning in a hosted session. Inspect smoke from the bridge
and exterior at close and distant ranges, underway and after late join.
Extinguishing must stop emission while existing particles fade. Inspect source
placement above water and submerged, since extinguishing uses the same point.
Mechanical engine damage alone must not ignite the hull.

## Adelaide armor, compartment HP and occupant cover

Use the production boat with a connected observer. Read health, allocations and
materials from the prefab and config instead of duplicating them here.

- Destroy and repair the native engine; only its allocated Hull share may change.
- Apply repeated spatial hits to an exhausted region. The loss must pass to the
  nearest region with health, never to a more distant one first.
- Compare native explosive and kinetic inputs, then actual rifle, AP and sabot
  impacts at different ranges and angles. Inspect penetration and ricochet.
- Compare an occupied solid wall with an exposed control character, openings and
  interior explosions. Include native close-range grenade exceptions.
- Repair and late join; all peers must agree on failure, compartment state and
  progressive flooding.

### Adelaide shared hull repair points

Check each authored context, its held cycle and disabled inherited repair
actions. Damage a remote Hull region and repair from every Hull point; engine
health must remain unchanged. Repeat engine-only repair, a partially filled
last cycle, cancellation and successive cycles. Test an ordinary wrench with
and without a nearby station: repair ceiling, cost and timing must follow the
boat's authored rules. Repeat remotely and after late join. Sealing damage must
not instantly remove retained water.

### Demo deck: cargo and helicopters

The shared standalone ocean deck has a container, an M151, seven UH-1Hs and
three Mi-8s. Its normal cruise is 3 m/s. Select checks by the behavior changed;
physical sliding in rough water is allowed, while discontinuities and loss of
player support are failures. Use the paired client checks for interaction changes.

| Coverage | Existing check |
| --- | --- |
| Vehicle boarding, engine controls, driving/flight, exit and cargo recovery | [CBM-DECK-MP](#cbm-deck-mp---a-players-vehicle-on-the-moving-deck), with two clients to include the observer |
| Walking/stairs and turning death/respawn | `movement -Player <marker> -Markers <marker>` and `spawnpoint -Respawn`, with `-PlayClients 2` |
| Drawn poses, camera, captain transfer, turns, stalls and late join | [CBM-DECK-VIEW](#cbm-deck-view---what-a-client-draws-of-the-deck) and its maneuver scenarios |
| Loaded wreck impact, grounding and rest | [CBM-SINK-DEPTHS](#cbm-sink-depths---destruction-grounding-and-wreck-rest) |
| Hold strength, creep and performance | `deck-lock`, `deck-world` and `deck-bench` |

Use the [Adelaide check launchers](../../Adelaide/tools) for the ship's deck cases.
`Run-CBM_DeckMultiplayer.ps1` runs the concurrent jeep/helicopter regression before its 1/2/4-client
scale matrix. `-Interactions` selects the existing paired interaction checks.
Automated runs use `-noSound`; native skid inputs and impact callbacks remain checked.
See [accepted limitations](handling-outstanding-issues.md#accepted-deck-limitations)
before interpreting failures. Keep thresholds intact even for accepted defects.

The load-measurement experiment is separate from production carry. Its
[design](deck-velocity-matching.md) owns the mechanism and limitations; the
cargo, spring-scale and frame checks below isolate its physics.

#### CBM-DECK-CARGO - Cargo load and carry

Use `Run-CBM_HMASAdelaide_DeckCargo.cmd` for the visible cargo sequence. Observe
natural settling onto the measurement surface, support load versus normal
weight, carrier movement and actual displacement relative to the surface.
Review numeric drift even if the acceptance limit passes. Cargo must remain
unparented and unjointed; initial collision damage needs inspection.

Read `spring-fleet-forces.csv`, `deck-velocity-match.csv` and
`deck-velocity-match-timing.csv` from the server profile. Verify step pairing,
perpendicular velocity preservation, no slip reversal and unsupported release.

## CBM-DECK-LOAD-AREA - Automatic discovery for passive load measurements

Run the passive fleet sequence:

```powershell
./tools/Run-CBM_Checks.ps1 -Boat HMAS_Adelaide -Check spring-scale -SpringScenario flight -SpringSupport rigid -SpringFleet -LocalPilot
```

Verify unique discovery of existing, spawned and unregistered vehicles;
independent load readings; takeoff/landing support changes; shared consumers;
and exit, reentry and deletion. A raised platform in the same area must not be
attributed to the bound deck. Membership is not proof of supporting contact.

### CBM-DECK-VELOCITY-MATCH - Proportional carry and unsupported release

Add `-DeckVelocityMatch 0.6` to the fleet sequence; zero runs the comparison
disturbances without correction. Verify the tangential budget, no reversal,
unchanged perpendicular velocity and immediate unsupported release through
takeoff, hover and landing. Inspect damage and actual drift after the
pre-physics correction.

Compare `-DeckVelocityMatchHook entity` and `world` using timing records.
`-DeckVelocityMatchTarget surface` and `-DeckHolding` investigate residual creep.
Holding must share the budget and clear on lost support or sample continuity.
Passing the budget check does not establish zero drift.

### CBM-DECK-LOAD-TIMING - Passive native force and contact recorder

Run `-Boat HMAS_Adelaide -Check heli-load`. Inspect `heli-load.csv`,
`heli-load-timing.csv`, `heli-load-contacts.csv` and
`heli-load-contact-owners.csv`. Compare forces, acceleration, velocity and ground
contact across callbacks. Contact records must identify their actual owner and
geometry; quiet support may persist without new callbacks.

### CBM-DECK-WHEEL-FRAME - Velocity shift around the native wheel solver

Use `-Check wheel-frame` for a handbraked M151 on Everon's runway, with the
position, heading and speed in `checks.wheel_frame`. The unshifted control must
skid to rest. With the deck-speed shift around the native solver, the car must
coast with no tyre slip; releasing the brake must leave the wheels unspun.
Removing the shift must restore braking. The driverless throttle phase is
informational because its engine may refuse to run.

Compare `-WheelFrameHook system` (Trials world systems around native vehicle
simulation) with `entity` (entity callbacks). Inspect `wheel-frame.csv` for true
and solver-relative velocity, wheel rpm/slip, contacts and forces.

### CBM-DECK-FRAME - Velocity shift on the moving deck

Use `-Check deck-frame` with `checks.deck_frame`. A handbraked M151 settles on
the stopped ship, then rides its full-throttle acceleration and cruise with a
velocity shift around native simulation. Require less than 0.5 m displacement,
cruise for `hold_seconds`, and resting tyres. Removing the shift at cruise is
the negative control: more than 1 m of sliding or departure within ten seconds.

Inspect `deck-frame.csv` for ship speed, true and relative vehicle velocity,
position, rpm/slip, contacts and forces. The normal-velocity sample includes
the step's gravity increment; that alone is not physical drift.

### CBM-DECK-DRIVE - Driving a carried vehicle on the moving deck

Use `-Check deck-drive` with the boat's authored Drive scenario. This server-side diagnostic
isolates native wheel behavior and production carry; use `deck-mp` for a real
client's interactions and ownership. The [flight-deck guide](flight-deck.md) owns the carry mechanism.

The configured seated car must remain within 0.5 m through acceleration, then within 0.25 m
through a 15-second cruise hold with resting tyres. Drive forward for six seconds:
require over 5 m travel, rolling wheels and lane retention. Brake, then require
less than 0.25 m drift for eight seconds and continued deck support. The pilot
then holds the car at 0.09 m/s along the deck for 20 s with throttle and brake: it
must cover 90% of that distance without the deck locking it again. Disabling
carry at cruise must cause over 1 m of sliding or departure within ten seconds.
Inspect `deck-drive.csv` for motion, contacts, engine, throttle and gear.

### CBM-DECK-LOCK - Holding cargo on the moving deck

Use `-Check deck-lock` with the boat's authored Hold scenario. Select **Hold Body**,
**Hold Point**, **Hold Speed**, **Hold Roll**, **Hold Yaw** and **Hold Waves** on
Deck Test in Workbench. This isolates production hold strength and release; the
[flight-deck guide](flight-deck.md) owns the joint and contact behavior.

Require settling and joint holding without hierarchy parenting. Cargo hold must
match friction times weight; wheeled holds must match tyre grip across the body
and rolling hold along it. Exercise the complete sequence:

- Run up to cruise, hold, and stop astern without unintended release. Position
  change through run-up must stay below 5 cm.
- Stop and start abruptly: release within 0.5 s, slide over 0.5 m in the expected
  direction, and settle into a new hold within eight seconds.
- Hold 10 degrees of roll, then ramp toward **Hold Roll**. Cargo must release
  within 0.05 g of its gravity/hold threshold. Wheeled bodies stay held in this
  diagnostic because native low-speed suspension forces remain upright.
- Lift at 3 m/s: release within one second, return to deck within 0.3 m of the
  prior position, and relock. Apply a 2 m/s forward impulse and require release
  and recovery again.
- Ramp a forward push at 0.1 g/s, with vehicle brakes released. Break within
  0.05 g of the longitudinal hold, then relock within eight seconds after braking.
- Disable locks and repeat run-up on native contacts, retaining vehicle carry:
  require less than 0.25 m drift and continued support.

`CBMC_DrawWatch` compares rendered and physics-relative positions. Frame-to-frame
changes in their difference must stay below 1 mm RMS and 3 mm maximum; physical
sliding is reported separately. Frames must outnumber physics steps by at least
1.25 or the measurement fails. The runner defaults to 240 FPS for this check.
**Disable Holds** is the negative control. Inspect `deck-lock.csv` for position,
release reasons, hold/push strengths, collision state and rendered error.

### CBM-DECK-PLACEMENT - Authoring and GM placement on moving decks

Use Adelaide's Demo Deck for Workbench checks, then a hosted session with a GM
and a connected player. Check the flight deck, hangar and vehicle deck:

- Place an M151 and a character slightly above and slightly below the floor,
  within **Snap Distance**. Workbench dragging must select that floor, preserve
  heading, and support Undo/Redo.
- Start Play with the ship underway. Nearby vehicles must begin in carry without
  a horizontal launch or a drop through the floor; characters must acquire deck
  contact. Objects beyond Snap Distance must retain their authored placement.
- Preview and spawn a vehicle and player as GM. Both must remain visible and
  placeable over clear deck, with blocked placements rejected at walls and wells.
  Move the connected player between levels and repeat while the ship turns.
  Start the drag with the player already on another deck: the preview must stay
  on the cursor's floor without adding the player's previous altitude. Repeat
  using GM's teleport-player action and verify it also acquires deck contact.
  Exercise both new placement and moving an existing entity: the terrain-free
  ocean must pass native GM bounds validation without a VM exception, while
  positions outside its authored world bounds remain rejected.
- With network latency, confirm placement remains at the previewed ship-relative
  point, including both network hops of GM's teleport-player action. Verify the
  player can walk and the jeep can drive after placement.
  Explicit vertical placement and ordinary placement ashore must still work.

### CBM-DECK-ARRIVALS - Characters put onto the moving deck

`Run-CBM_HMASAdelaide_DeckArrivals.cmd` runs a dedicated server and one client in
`CBM_HMASAdelaide_DeckPreview`, the free-play world, with its **CBM_DeckArrivals**
scenario. The ship runs at full throttle, first straight and then in a turn. Set
**Arrival Point** on Deck Test to clear deck with 10 m free to either side, and
**Helicopter Spot** to the parked helicopter.

The client's player is moved by Game Master's teleport-player action itself: onto
clear deck, out of the sea after four seconds of swimming, beside the helicopter and
with the cursor resting on the helicopter, and by the debug camera's teleport. The
turn repeats the first, third and fourth. The server spawns bots at deck height
and beside the helicopter, drops one from two metres above the deck 9 m ahead of the
helicopter, and commits one through Game Master's entity transform. Both machines
judge the player's arrivals; the server judges the bots.

Every character must arrive without damage or ragdoll and, six seconds on, stand
linked to the deck within 1.5 m of its place and 0.3 m of its height. A cursor on the
helicopter asks for clear deck within 6 m of it. The bot dropped from above the deck
is asked to arrive unhurt and aboard within 12 m: nothing carries a character a script
drops there, so it comes down astern and the ship carries the parked helicopter into
it. Contacts, falls and collision damage of every arriving character are in both logs.

### CBM-DECK-HELICOPTERS - Concurrent vehicle acceptance

`Run-CBM_HMASAdelaide_Helicopters.cmd` runs one dedicated server and two player clients
in `CBM_HMASAdelaide_DeckTests`. The world's **CBM_Helicopters** scenario runs five
check groups concurrently on separate ships:

- **CBM_HelicopterPlayer**: native boarding, engine controls, takeoff, hover, landing,
  shutdown and exit; pilot ownership, airborne release, relocking, rendered motion
  and native airspeed continuity. Physics velocity is checked independently on the
  server and owning client. The first client pilots this helicopter.
- **CBM_HelicopterBots**: the original parked truck driver, parked bot pilot and scripted takeoff/hover,
  with the same 1 cm frame-jump and 1-unit speedometer-jump limits as `deck-bots`,
  plus the server's independent physics velocity check.
- **CBM_DeckLoaded**: the loaded deck of CBM-DECK-WORLD below, a container, an M151 and
  ten UH-1H and Mi-8 fixtures including both models lifting and landing, with its hold,
  creep and recovery assertions across three ship speeds.
- **CBM_JeepDrive**: a jeep alone at the center of a cleared Adelaide, facing forward
  10 degrees to port along solid deck. The bot drives first, then the second client enters and drives it through
  native player controls. Its speed, drawn motion, tyre slip and ownership checks retain
  their thresholds; both drives pass to port of the forward elevator opening.
- **CBM_DeckCar**: the car case of CBM-DECK-MP below. The second client drives it after
  its jeep drive; the server runs the car's ship from the start, so that client finds
  it at a steady turn.

Separate ships preserve the turning flight checks and the loaded deck's changing
speeds. They stand about 600 m apart: a ship coasts on once its group ends and
must stay out of the others' turns. A struck ship rolls and throws the people on its
deck, which reads as a deck fault; the server's recording marks the impact with a `J`
row for `@ship`. They start in the same session and advance every frame; no game is restarted
between groups. A group's failure does not stop the others. The shared runner emits
one combined result per peer, includes each group's cases in `summary.txt`, and fails
if any group fails on the server or either client. Tests remain muted.

Physics checks allow steady ship motion and smooth acceleration: a failure requires
both an actual 3D velocity change over 1 km/h and an error over 1 km/h against the
preceding two-sample trend. Failures report
horizontal and vertical errors, time, ownership and the actual before/after velocity.
They also sample native vehicle acceleration immediately after the vehicle solver,
before deck restoration or presentation can overwrite the body. This fails when both
its per-step velocity change and departure from the preceding acceleration exceed 1 km/h.
Failures include the native acceleration vector, step duration, phase and time.
Unowned client proxies are checked through rendered motion, not inactive physics.

The scenario's **Concurrent Scenarios** references and each group's existing Deck Test
settings are authored in Workbench. The distinct ship prefabs identify each group on
both peers; their common `CBM_HelicopterTestShip` prefab owns the ship settings. The
original four vehicle cases are included across these ships; general cargo hold diagnostics remain available.

### CBM-DECK-WORLD - The loaded deck under way

Use `-Check deck-world` with the boat's authored Loaded scenario. **Bodies** and
**Flown Bodies** on Deck Test name its fleet; the world supplies its sea.
This is the server-side long-window creep check. It holds still for 40 seconds,
cruises, slows to 1.5 m/s, then returns to cruise. Each speed needs a steady
window of at least 30 seconds; require all three windows.

Every body must remain held from its first lock, with fitted creep below
0.2 cm/minute. Acceleration may stretch a hold, but successive steady positions
must agree within 5 mm and overall displacement must stay below 1 cm.

The configured Flown Bodies (UH-1H 03 and Mi-8 02 on Adelaide) also climb 1.5 m and return using test rotor-force control.
They must release in flight and lock again after landing. Use `deck-mp` for
native client flight controls. **Disable Holds** must expose free-body creep
as a failing control. Inspect `deck-world.csv` for motion, steady-window selection,
holds and flight stages.

### CBM-DECK-MP - A player's vehicle on the moving deck

Use `-Boat HMAS_Adelaide -Check deck-mp`; it runs a dedicated server and
one client in the authored Car scenario, or an actor and observer
with `-PlayClients 2` in the CarPeers scenario. The helicopter variant runs as the
**CBM_HelicopterPlayer** group of the concurrent scenario above. Both retain the authored sea. Configure **Multiplayer Check Speed**,
**Multiplayer Check Rudder** and **Multiplayer Cargo Kick** on the ship's
`CBM_DeckHierarchyBoatDriveComponent` in Workbench. The default 20 m/s cruise order keeps full
throttle; actual speed depends on the turn. Run the car case with rudder -1 and 1 to cover both
directions. Runtime ownership and playback behavior is described in the
[flight-deck guide](flight-deck.md).

The car case enters the M151 once the ship is turning and has held its speed within 0.05 m/s
for 5 s. The server judges that plateau on its own ship and clients read its answer, because
the speed of a client's copy wobbles with every frame hitch. On a plateau,
both peers then measure a 30 s seated window: server position spread stays within the runtime's
4 cm spring travel, client spread below 15 cm and frame-to-frame jumps below 10 cm. The deck's track must place the idle
vehicle in at least 99% of client samples; the cargo container must also keep its place within 15 cm.

The player uses the native cockpit engine action, leaves the controls alone for 4 s, drives for 2 s, holds the
native handbrake for 1 s, leaves them alone again and uses the vehicle's get-out action. Assertions cover
uninterrupted startup, the car staying with its driver from seat to exit on both machines, more than 1 m driven,
a running engine after exit, and a living character linked to the deck without ragdoll. Corrections in the
drive's first half second and through the rest of it must stay below 10 cm (`drives_without_jumps_on_client`).
Server and client independently require the ship to keep moving and turning through the sequence.

The server then applies an impulse to the held container. It must release, move more than 25 cm and settle
into a new hold. Both peers require recovery within 5 cm of the new position, less than 10 cm
backtracking or per-frame correction, and continued ship motion and turning. This detects a
container sliding visibly and then returning to its former hold. The correction predictor accounts
for the commanded forward velocity change once, including when interpolation spreads it across frames.

The car calls its entry action directly. The helicopter aims at the pilot interaction,
selects it through the native menu and drives the F-action down/up callbacks. The UH-1H
actions have zero duration; this checks selection and completion, not a timed hold bar.

The helicopter variant uses a UH-1H during a sustained turn. After engine startup and a 40 s spin-up,
native flight controls raise it 1.5 m, hover for 5 s and land. Checks require release in flight
and no held frames from 30 cm clearance until ground contact below 15 cm. The hold must release
by rising or by a physical break, such as tilt, never by the pilot's reports; the triggering
measurements are diagnostic. Landing
relock requires ground contact. The client's full sequence from the end of the parked window
through the watch after shutdown uses the same corner correction and speedometer measurements as
`deck-bots`, with limits of 1 cm and 1 signal unit; failures include their time and flight stage.
Other checks require
continuous pilot ownership from engine startup through 3 s after powered touchdown, native engine shutdown, and the
helicopter staying with its pilot through 10 s parked. No client jump may exceed 10 cm from one second after the engine stops.
The pilot then exits, re-enters and exits through the native menu. Each exit requires
30 seconds alive on deck, a measured walk away and a return against the helicopter
that is blocked without damage or ragdoll. The server checks the final player state as well.
Inspect `deck-mp.csv` in each profile for ship speed, ownership, hold state, deck-relative positions and
interaction stages.
The observer compares seated characters inside their identified vehicle frame and
walking characters in the ship frame. The vehicle itself must match the server's
pose at the displayed ship time within 1 cm, including driven motion and flight. The concurrent
helicopter run independently checks the acting client's recorded vehicle against the server too.

### CBM-DECK-BOTS - Bot-occupied vehicles seen from a client

The bot vehicles run in the concurrent scenario above.
The `deck-bots` diagnostic selects only **CBM_JeepDrive** in the same world, with one client.
The server seats bots directly, without
the boarding interactions deck-mp covers, while the ship runs at the multiplayer check's speed and
turn: a parked truck's driver (**Parked Car Spot**), a parked UH-1H's pilot (**Parked Helicopter
Spot**), the jeep driven at 1 m/s for 15 s (**Car Spot**) and a UH-1H flown to a 1.5 m hover
(**Helicopter Spot**). A client watches a 40 s window and judges each vehicle as it draws it: no
corner more than 1 cm off the motion predicted by its two preceding rendered frames, no speedometer reading
(`speed`, or `airspeed` for helicopters) more than 1 off the line through its two preceding
readings, and no car tyre slip over 0.05, where the native skid sound starts. Helicopter skids have
no slide sound signal. Measurements use native frame time independently of the ship's playback
target and clock, so a pulsing playback target cannot validate itself.
The bot engages the clutch gradually and uses the handbrake only after stopping.
After the bot window, the client enters the jeep, pauses for two seconds, then repeats
eight seconds of gentle driving, four of coasting, four of stopping and five of idle twice.
It then applies the parking brake for six seconds. After one second for braking, both peers
must retain the brake and hold position within the existing 4 cm spring travel allowance.
The motion, speed and tyre-slip assertions remain active throughout. The jeep must stay
with its driver from the first throttle to the parking brake.
After the entry pause, the first-person camera must also stay within 1 cm of its predicted
motion relative to the jeep, outside the 1.5 s after each use of the handbrake, when the
driver leans to the lever. Failure messages identify the phase; ownership changes and the
first skid-level sample log their timing and pedal inputs. Recordings include the occupied
jeep's tyre signals and ownership even when the main recorder follows another ship.
The server requires the client-driven sequence to finish at least 4 m forward, no skid-level slip and no loss
of native wheel contact with the ship lasting 0.25 s. Contact follows the deck's slope;
the logged height change alone does not classify a fall. Both peers check actual 3D
body velocity and native solver continuity independently of the gauge. Smooth acceleration
or exceeding the driver's target speed alone does not fail these checks.
The server must complete the bot drive without skid-level slip and maintain the hover
above 1.2 m, within 1 m of its deck position after settling; a failed driver or hover
cannot count as a passing server fixture.
After the helicopter rises above half the target hover height for five seconds,
both peers require deck playback membership to have ended within three seconds.
This checks departure while the helicopter remains near the ship; proximity alone
must not keep a flying vehicle in deck playback.

### CBM-DECK-VIEW - What a client draws of the deck

`Run-CBM_HMASAdelaide_DeckClient.cmd` runs the standalone Demo Deck ocean world
on a dedicated server and joins it with a game client. It uses `-Play -PlayUntilMeasured`: the
launcher closes its client and server as soon as the client has flushed the required observation
window, then runs `tools/Check-CBM_DeckView.py`. It prints the verdict, saves `summary.txt` in the
session, and exits 1 on a failure. A missing player, missing deck body, stopped ship or early process
exit cannot produce a pass; the runner times out instead of counting loading as observation.
The automatic mode allows 90 s for startup/readiness by default; use a larger TimeoutSeconds when
authoring a longer observation window.

Each scenario entity in `CBM_HMASAdelaide_DeckTests` exposes its ship and fixture settings
on **Deck Test**; `CBM_DeckHierarchy` is this measured Play's scenario. Adelaide's inherited prefab supplies its dimensions and names.
The **Deck View Recorder** component exposes timing; Adelaide uses:
**Settle Seconds** 5, **Observe Seconds** 20, **Standing Seconds** 10, **Expected Bodies** 13 and
**Minimum Speed** 2.5 m/s. Recording begins only when all bodies have arrived, the ship reaches that
speed, and the client has its controlled player and camera. Both machines record every frame's drawn
ship, deck-body and player transforms to
`<machine profile>/profile/CBM_DeckView/<machine>_<time>.csv`. The first `T` row records these timing
requirements and the body count. The `K` row records **Measure Min/Max**; both
peers must agree on this envelope. The offline gate measures its corners instead
of assuming Adelaide dimensions.
The **Record** box switches recording off. Increase Observe and Standing for a soak run.

For an interactive session, run the PowerShell runner with `-Boat HMAS_Adelaide -Play` without
`-PlayUntilMeasured`; close the game when finished. `-PlaySeconds <s>` remains a fixed wall-clock cap
for scripted sessions, and can fail for insufficient recorded time. `-PlayClientDelay 20` exercises
joining after the ship is under way. Run both immediate and delayed joins when changing replication.
The short window checks steady replication and visible jitter; it does not establish recovery from
a rare client freeze, prolonged packet loss, ownership hand-over, or long-session clock drift.
Those need their own deliberate disturbance or longer run.

`Run-CBM_HMASAdelaide_DeckClientFreeze.cmd` runs the dedicated client-freeze case.
It uses the sharp-turn maneuver with a 20-second baseline and enables **Freeze Client** on its
recorder. **Freeze After Seconds** is 25, but the stall also waits until the ship is turning.
**Freeze Milliseconds** is 1100 and **Observe Seconds** is 80. Edit these settings in Workbench.
The client blocks its game thread once while the server keeps running. The recorder captures
the exact stall duration and every recovery frame, retaining at least ten seconds after the freeze.

The runner requires evidence of exactly one client freeze, none on the server, and ten seconds of
recovery. Only the marked frame gap is allowed; other gaps over 0.25 s fail. If simulation time
clips a frame, the gate uses recorded playback ticks to restore elapsed wall time before comparing
the ship's travel. The existing 1 cm ship, deck-body and player checks still cover recovery without a
grace period or discarded recovery frames. The scripted player is also judged in every recovery
window, without the normal standing-still filter. `player_freeze_jump` also compares the first
recovery frame with the last pre-freeze deck-relative position, catching a jump hidden entirely
inside a freeze longer than the one-second windows. This case covers one local client frame stall; it does
not model sustained packet loss, ownership changes or long-session clock drift.

#### CBM-NATIVE-BOARD - AI obeys standard Get In orders

In a hosted session with a connected observer, place Montique as a root vehicle
alongside a pier with its port aft AI entry point on the infantry navmesh.
Give four bots a native **Get In** waypoint targeting the boat, with cargo
allowed and driver/gunner disabled. They must walk along the pier, occupy the
three couch seats and bunk, complete the order and remain aboard. Repeat with
all roles allowed and seven bots to include the helm and both searchlights.
Do not enable Survivor's automatic boarding during this check.

Observe seat entry from the client and confirm unique occupants on the server.
Also check an occupied seat, cancellation before entry, a boat moving away,
and player entry/exit from the unchanged cabin and roof contexts. This check
covers boarding beside a pier, not AI piloting or walking on a moving deck.

#### CBM-DECK-CAPTAIN - Client takes and leaves the captain's seat

`Run-CBM_HMASAdelaide_DeckCaptain.cmd` runs a dedicated server and a real game client.
After the moving fleet settles and a baseline is recorded, the client's controlled player
is placed at the captain's door and uses native `GetInVehicle`. The check requires the
pilot slot to contain that player and the client to own the ship. Native throttle input
maintains cruise and a turn while seated; the native exit action returns the player to the deck.
The check requires ownership to return to the server, followed by a recovery window.
The captain enters during a steady turn, releases the entry interlock, then advances
Helm Hold throttle through normal fast-throttle input. The seated observation starts at
full throttle; server samples must confirm throttle and rudder. Boarding frames remain
included in the deck-motion checks.
Precise server-pose playback continues through entry, piloting and exit. The check never
assigns replication ownership directly.

#### CBM-DECK-SHARP-TURN - Full speed followed by full rudder

The client-freeze, rough-sea and multiplayer scenarios run this maneuver with a connected observer.
After the baseline, the server suspends the demo's cruise driver, holds full throttle with
centered rudder, and waits for speed to plateau. It then orders full starboard rudder
without reducing throttle, measures a 90-degree heading change, centers the rudder and
records recovery. It uses the boat's propulsion and steering without setting its pose or
velocity. Failure to attain full speed or complete the turn fails the scenario.

Keep the observer standing on the deck through the turn. `camera_bob` measures the rotation
and translation actually added by head-bob, separately from mouse look or hull movement.
After three seconds with deck-relative speed at most 0.05 m/s, added bob must stay below
0.05 degrees and 1 cm. Camera keyframe samples are retained on intervening rendered frames;
samples older than 100 ms are unavailable. At least the recorder's Standing Seconds and
99% of turning frames must have standing camera measurements. Also walk, stop, change stance
and look around in the client: walking should retain its usual bob and stopping should settle
the camera while the ship continues moving.

The maneuver scenarios expose `CBM_DeckManeuverComponent` beside the recorder in Workbench.
Defaults are a 5-second baseline after settling, 10 seconds seated, 10 seconds of recovery,
and a 180-second scenario timeout. Full speed requires at least 9 m/s and a speed spread
no greater than 0.1 m/s for 5 seconds at full throttle; the minimum excludes a stalled boat.
The runner's `-PlayManeuver captain` selects the `CBM_DeckCaptain` scenario. The maneuver launchers
wait for both machines to finish and require the selected scenario's evidence.

#### CBM-DECK-ROUGH-SEA - Sliding and recovery during a hard turn

`Run-CBM_HMASAdelaide_DeckRoughSea.cmd` runs the 13-body fleet, whose truck slides first. After
reaching full speed in calm water, it transitions to Nobody's Sea state 8 over 20 s,
runs straight for a total sea stage of 120 s, then performs the same 90-degree turn and
records 30 s of recovery. The scenario timeout is 300 s. Edit **Sea State**, **Sea Seconds**,
**Sea Transition Seconds** and recovery timing on the maneuver component in Workbench.
The runner selects its `CBM_DeckRoughSea` scenario in `CBM_HMASAdelaide_DeckTests` with `-PlayManeuver rough-sea`.

Recording includes startup and the transition, but motion, impact and frame-continuity
gates begin only after that machine has rebuilt its ocean at the target sea state and
the recorder's **Settle Seconds** have elapsed. The target code alone is insufficient:
it is announced before the final flash and rebuild. Scenario progression, full speed,
turn controls and completion remain required. Older recordings without the rebuilt
state cannot establish this measurement window.

`Run-CBM_HMASAdelaide_DeckRoughSeaServer.cmd` uses `-PlayClients 0` to run and judge the
same scenario on a dedicated server alone. It covers server body motion and impacts;
replication, player motion and camera checks still require clients.

Both calm and rough-sea turns permit physical sliding and tipping. They report displacement
as information and fail on unexplained discontinuities, replication errors, player instability
or repeated impact bursts. In rough seas, locally simulated deck collisions with normal closing
speed and velocity change of at least 0.8 m/s justify their native sounds within 0.5 s. Only motion
prediction windows crossing those verified contacts are excluded; every measured frame still has to agree
between server and client. Aircraft remain free to move and make genuine collision sounds.
Keep the observer standing still; driving and cargo impulses have their own
`deck-mp` checks. These scenarios establish behavior under the authored conditions, not a
universal grip limit or long-session multiplayer capacity.

#### Local multiplayer scale

`Run-CBM_HMASAdelaide_DeckMultiplayer.cmd` runs one, two, then four diagnostic clients,
stopping at the first failed run. Each has its own profile, player ID, recording and
verdict against the same server. Automated behavior checks use `CBM_TestGraphics.conf`:
full screen with 50% resolution scale, low textures, geometry and shadows, and reduced
post-processing. Headless servers run at Below Normal priority so other applications
get CPU time first; render clients keep normal priority to avoid background starvation.
Motion checks default to 120 FPS on dedicated servers and 60 FPS on clients.
The same defaults cover the bot, helicopter and player interaction checks. Manual Play,
screenshots and throughput benchmarks keep their normal rendering settings.
`ClientSettings` can supply an engine config saved through Video Settings; the runner
copies the selected config into each client's profile without changing personal settings.

The `CBM_DeckMultiplayer` scenario uses the same fleet,
with a 60-second baseline for client loading and a 150-degree hard turn to leave observation
time after a late client's loading and settling windows. Its default sea state is zero; edit
**Sea State** on the recorder's maneuver component in Workbench for rough-sea runs.
The shared test deck spaces observers apart at spawn. `JoinStagger` can delay successive
clients by up to ten seconds to exercise joining a moving ship before the turn.

Each run saves per-client `summary.txt` entries, `traffic.csv`, `cpu.csv` and
`traffic-summary.json`. Traffic is counted through separate loopback UDP relays;
packet contents are never saved. Summary rates are payload kB/s over the common
recording interval, excluding initial loading; server upload is the sum of client
downloads. CPU is expressed as average cores used, with peak working-set memory.
These are shared-machine measurements, not dedicated-server capacity estimates.
Add `-Interactions` to run the paired cases instead: jeep start/drive/exit and cargo
release/recovery, helicopter takeoff/landing, both stair routes, turning respawns,
captain entry/exit, one client stall, and a second client joining during the hard turn.
These reuse the existing sequences with the ship moving and turning. The stall
waits for a measured turn; late joining is judged after the client's loading window.
The interaction world waits for two deployed players. **Actor Player ID** and
**Required Players** are on its recorder in Workbench; only the actor drives checks.
Both clients record both characters, including their replicated identities across
respawns. During scripted interactions the observer faces the actor, avoiding off-screen
animation throttling. The observer gate compares scenes at the recorded ship playback moment,
allowing up to 50 cm of native character/vehicle disagreement with one fixed replication delay
fitted from each character's moving frames; cargo retains the 1 cm deck-space gate against
the two transmitted samples bracketing playback. Native parent changes and instant exits must converge within
half a second, as must replicated attachment and compartment states. The original actor/server interaction gates also remain
required. The audio gate distinguishes short contact clusters from repeated or
sustained banging, including during vehicle interactions and rough seas.
The stall case also requires temporary suppression of the stale character-push layer,
preservation of every other layer, and restoration after updates resume. It records layer
changes at the physics hooks because suppression can end before the rendered frame is sampled.
A run that exhausts host memory does not qualify multiplayer capacity.

#### Recording and acceptance

The `CBM_HMASAdelaide_DeckTests` world holds the ships of all its scenarios on
`Worlds/Shared/CBM_TestOcean`, with ocean, lighting and essential managers;
it loads no Everon terrain, scenery or navmesh. The loaded ship carries twelve deck bodies
and a truck. A run keeps the ships of its selected scenario and removes the others with
everything standing on them; players spawn on the selected scenario's ship. The game gives
no player a body outside the world's bounds, and a spawn there repeats without end. The
test ocean's bounds are authored wide; Workbench refits them to the open world's content
when the shared ocean is saved, and a resource test then names the authored values. Its `CBM_DeckSea`
Nobody's Sea controller starts at sea state 0. A ship starts after 3 s and raises its ordered
speed by 0.2 m/s each second to its 3 m/s cruise. Both values are editable on the
`CBM_DeckHierarchyBoatDriveComponent` of the ships' common `CBM_HelicopterTestShip` prefab. The drive brakes against the standalone world's bounds;
worlds with terrain retain terrain-edge braking. The deck strength checks in this world order a
full-throttle start for themselves.

The recordings include scenario stages, seat and ownership state, controls, server timestamps,
playback clocks and native player-link transforms. Turning runs align client and server by the
logged playback time, allowing the timestamps' 1 ms precision; other runs infer timing from
the ship's track. Measurements use body bounds and deck corners, excluding the authored settling
interval. One-second motion windows begin every 0.25 s.

| Check | Acceptance |
| --- | --- |
| `still_on_deck`, `maneuver_place` | Steady cruise retains the 1 cm position limit. Captain turns allow the runtime's 4 cm cargo spring travel. |
| `deck_motion`, `maneuver_motion` | Full-speed turns report physical displacement without a grip limit. |
| `body_correction` | Each body's departure from motion predicted by its preceding two frames stays within 1 cm during captain turns, or 10 cm during full-speed turns, on both peers. |
| `on_deck`, `ship_drawn` | Client body and ship poses agree with the server within 1 cm at the matched time. |
| `ship_twitch`, `ship_clock` | Ship motion error stays within 1 cm per one-second window; turning clock error is converted to distance at peak ship speed. |
| `player`, `player_correction` | During turns, horizontal drift in the native physical link and visible frame corrections stay within 1 cm. Other cases report a standing player's deck-relative movement without failing: it drifts up to about 2 cm within a second at cruise. |
| `player_freeze_jump` | Physical position and visible recovery stay within 1 cm of the pre-stall position in the character's upright physical parent. |
| `impact_audio` | At most two impact bursts per body in any 5 s window after settling; gaps of at most 0.5 s join callbacks into one burst. Continuous contact noise lasting over 2 s fails. |

Enfusion's player link stays upright as the deck rolls, so turning checks allow its vertical
motion. They require a stationary, linked observer in 99% of frames and the authored Standing
Seconds. Camera bob is checked separately. Impact capture records native sound callbacks on
both peers, including on a dedicated server without audio output.

Both recordings must contain exactly Expected Bodies, paired by prefab and nearest place, with
each body present in 99% of frames. The client needs Observe Seconds after settling and matched
server timing for at least 90% of frames. Missing stages, incomplete recovery, recorder errors
and unmarked gaps over 0.25 s fail. Observe the visible deck as well as the measurements.

The gates' unit tests cover pose rounding, clock jumps, cargo snap-backs, native player linking,
capped frames, repeated impact bursts and observer identity/state matching:

```powershell
python -m unittest discover -s tools/tests -p "test_check_deck_*.py" -v
```

### CBM-DECK-BENCH - Cost of the loaded deck

Use `-Check deck-bench`. The Demo Deck fleet gains vehicle/container pairs at
eight clear deck points. After ten seconds at cruise, measure eight-second
windows for three rounds. `-DeckBenchModes` selects comparisons:

| Mode | Behavior |
| --- | --- |
| `deck` | Production carry and holds |
| `carry` | Carry with joints disabled |
| `hierarchy` | Deck disabled; parented bodies kept at rest before each physics step |
| `parented` | Deck disabled; bodies parented and put at rest once on mode entry |
| `static` | Deck disabled and bodies parented at rest before the ship moves; run alone |

Each window must confirm its mode and remain free of body damage. Compare
`deck_bench_window` and `deck_bench_cost` frame, simulation, render and GPU times,
plus process CPU. The default is uncapped at 1000 FPS; also compare matching
60 FPS runs and equal loads. Shared-machine load and frame-cap waits prevent
interpreting FPS alone as server cost.

`-BenchClient` supports `deck,parented` or `static`. Both peers measure the same
mode after client readiness. With server mode `deck`, `-BenchClientModes` compares
client `deck`, `cargo_parented` and `deck_off` without changing the server scene.
`-BenchEmpty` measures the bare ship; `-BenchWind` changes the ocean wind.

Inspect `deck_bench_timing` for script cost and sample counts, `deck_bench_bob`,
`deck_bench_jitter` and `deck_bench_jumps` for motion, and `deck_bench_damage` for
invalid windows. Client tilt must have fewer than 0.1 jumps/s at a point 90 m
from the origin; disabling **Exact** is the negative control. This cost diagnostic
does not replace the precise [deck-view gates](#cbm-deck-view---what-a-client-draws-of-the-deck)
or the multiplayer runner's bandwidth and per-client measurements.

### CBM-PHYSICS-BLOCK - Native exclusion lifetime after engine updates

Use `Check-CBM-PhysicsBlock.cmd` to check native `PhysicsBlock` handle lifetimes
on an engine build. It uses the existing diagnostic runner and
Adelaide's free-drive world, takes about four minutes, and closes its test server
to exercise world cleanup. Keep the session's engine-version log and summary
outside the repository. The development addon owns this check; production
projects do not load it.

Moving boxes must produce real impacts before exclusion and after removal.
A handle retained across frames must remain effective while other exclusions
are allocated and removed, including 1,024 simultaneous pairs. Check duplicate
creation, simulation removal/reinsertion, and reconstruction of either physics
body. Refreshing the exclusion must restore protection. Deleting either or both
entities must leave the saved handle removable without disturbing a new pair.
Repeat deletion/replacement 100 times, then remove a live handle during world
shutdown. Missing collision controls, failed cases, missing shutdown completion,
script exceptions, or a crash fail the run.

The check retains `PhysicsBlock` pointers deliberately and can emit the engine's
local-variable warning. Passing qualifies the observed behavior of that engine
build; it does not establish validity after its world has been destroyed.

### CBM-DECK-SCALE - Spring calibration and rigid body-contact comparison

Use `-Check spring-scale` with weight, impact, inverted or flight scenarios;
flight requires `-LocalPilot`. Compare `-SpringSupport spring` and `rigid`.
Check unloaded reference, known ballast, supported load, airborne release,
impact transients and settling. Inspect `spring-scale.csv`,
`spring-contacts.csv` and `spring-vehicle-forces.csv`; preserve signed readings.
Body-contact residuals require excluding native wheel/gear support.

### CBM-SINK-DEPTHS - Destruction, grounding and wreck rest

Open `CBM_HMASAdelaide_Sinking` and play with a connected rendering client. Its
four controllers spawn production Adelaides over deep, mid-depth, shallow and
submerged-deck Eden seabed, with a jeep, truck and cargo container aboard. Edit destruction
delay, observation duration, removal delay, deck load, anchor deployment, grounding, impact
and optional captures on each controller in Workbench. The camera cycles between cases.
**Record Motion** writes bounded, buffered `CBM_SinkMotion_<case>.csv` captures to
each profile: physics serial/phase, native controls, poses, velocities, damping,
contacts and playback placements. `trim_removed` marks
deck rounding removal; the existing load-order probes distinguish native vehicle
and buoyancy phases when their diagnostic world-systems configuration is loaded.

Read `CBM_SINK`, `CBM_SINK_FORCES` and `CBM_SINK_ANCHORS` in both profiles.
Hull destruction must break all lowered anchors, stop propulsion and reserve
lift, fill the compartments, and hand the flood load over to native buoyancy
loss. After seabed contact and settling, server and client poses must stay still,
with no stored mooring kick. Check native linear/angular velocity only while the
body is simulated; collision-only bodies can retain velocity without moving.
Require at least 20 seconds of rest. Deck cargo must release and
exact ship playback must stop when the wreck settles.

The mid-depth case first rests on a removable seabed shelf. Its intact anchors
must stay attached with zero impulse while grounded. Removing the shelf must
restore floating behavior; the lateral probe must produce anchor tension again
without a reconnection kick. After the shallow case sinks, a light contact must leave
it asleep; a heavy collision must wake it and let it settle again. `CBM_SINK_REST`
retains every frame's largest step and drift, including the client's initial native
pose handoff. Stationary drift is measured after that single one-second handoff;
it must remain within 5 cm, with no frame step over 10 cm. A client joining an
already sleeping wreck can finish after 20 seconds of stationary observation.
Real seabed supports every final wreck.
Inspect the final result for every case on server and client; missing boats,
incomplete settling and unobserved grounding/refloat/impact transitions fail.
Repeat occupied boats separately to exercise client ownership and prediction.

The submerged case rests on 37 m of seabed with its deck about 12 m under water and the
jeep and truck still on it. Its **Removal Seconds** shortens the wreck's garbage lifetime;
the flight deck's [removal rule](flight-deck.md#what-core-does-and-why) must delete it,
logged as `event=removal removed=1`.

**Deck Load** places a jeep, truck and cargo container aboard. Check motion through
impact and sinking, release when the wreck settles, and continued deck support.
Loads may slide or fall, without position resets, deck penetration or repeated jolts.
The `D` capture rows record each load's local/world position, velocity and
carry/lock/release/response state. Non-networked props simulate independently after
release; exact final placement need not match between peers. **Test Impact** reuses
the light-tap and heavy-strike checks after rest. Both options are editable on each
controller in Workbench.

### CBM-HUD-ANCHORS - Deployed anchor count in third person

Host a boat with a connected pilot and vehicle information enabled. Check
partial, full and zero deployment through the native third-person HUD.
Retrieval retains the lowered count until completion. A broken line must add
the red warning before retrieval and keep it until the fitting is reset,
including when every anchor is stowed.

Repeat with a multi-point assembly, a slotted assembly and another dynamic boat
carried aboard. Counts include only assemblies belonging to the piloted boat.
Check first-person switching, pause, information visibility, seat exit/reentry,
late join and hidden-display break/reset. Inspect spacing at the player's
resolution and UI scale.

### CBM-ANCHOR-MODEL - Shared anchor models and water entry

Host each boat with a connected rendering client. Inspect stowed clearance,
eye-to-cable joins and model scale at every outlet. Lower and weigh while the
boat moves and turns: the hold stays silent, the timed winch animates
continuously, and cable joins remain connected. Inspect splash placement in
calm water and waves; idle, retrieval and late join must not replay entry.

Check Start Lowered, streamed presentation, destroyed fittings, reset and boat
deletion. Cosmetic motion must leave physical holding and breaking unchanged.
Use Physics Moorings' [anchor validation](../../PhysicsMoorings/docs/validation.md)
and [calibration](../../PhysicsMoorings/docs/anchor-calibration.md) for shared
restraint behavior.

### CBM-CATALINA-ANCHOR - Bow anchor and dash status switch

From the normal captain's view, select Bow anchor independently of the light
switches. Repeat on foot and with another nearby player; a distant player
cannot complete it. Cancelling the hold must preserve the stowed, silent state.

Observe the bow outlet, cable and model through deployment, tension, turning
and waves. Inspect the enclosure's clearance and the cable's slack curve.
The dash cap reports lowered state independently of the pole light and engine.
Verify winch audibility at the helm and silence after completion.

Run the shared stationary hold, moving catch, drag and terminal-break checks
from the PM calibration guide. Repeat with connected and hosted pilots,
confirming actual rigid-body ownership and owner prediction without observer
forces. Transfer the helm and check force recovery.

A broken lowered anchor keeps its lowered indication until weighing, and its
HUD warning until reset. Retrieval clears cable and cap on completion.
Late join must recover cap, cable and HUD without replaying the winch.
Repair/reset, operate again, and remove the boat to check local cleanup.
