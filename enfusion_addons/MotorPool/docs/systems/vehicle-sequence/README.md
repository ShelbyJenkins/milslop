# Vehicle sequences

MotorPool owns timed movement, route following and generic vehicle events.
CBM supplies boat handling, compartment and anchor events on the same clock.

## Workbench authoring

For timed controls and events on a native vehicle, parent
`Prefabs/Authoring/MotorPool/MP_VehicleSequence.et` to a vehicle with
`MP_VehicleNavigationComponent`. CBM boats use
`Prefabs/Components/Sequence/CBM_BoatSequence.et` as their authoring location.
Set navigation and boat events on its **CBM Boat Navigation** component.
Boat Navigation supplies each execution with its own driver. Only one movement
controller can hold a vehicle at a time. Native vehicles require conscious, seated AI.
CBM also supports an empty helm. A player taking a CBM helm temporarily owns
movement; leaving it resumes movement on the original sequence clock. CBM plans a
return to the route; Direct resumes waypoint aiming at its authored throttle.
Native vehicle navigation still cancels movement on player takeover.

The navigation prefab is the route, which starts at the ship automatically.
Drag `MP_RouteWaypoint.et` and `MP_RouteEvent.et` directly beneath it for destinations
and position events. One destination is enough. Markers can be moved or deleted
in the world. **Order** determines the waypoint
sequence and **Throttle Percent** sets the outgoing leg's throttle. `-1` inherits
the preceding throttle or **Default Throttle Percent**; `0` coasts and `100` is full ahead.
At zero throttle, pivot-capable CBM boats can turn toward the route when nearly
stopped, then keep zero throttle after aligning.
Waypoint labels show `Match +~123 s` estimates, assuming the sequence spawns at
match start. CBM uses the same control decisions for navigation, the estimated
course and arrival times. The forecast starts from rest and integrates forward,
sideways and turning momentum against the authored propulsion and hull drag.
It includes automatic braking, coasting and pod pivots. Outboard thrust uses RPM
squared, estimating RPM between the engine's authored idle and maximum;
assisted thrust remains proportional to throttle. Planned cruise speeds come from
that thrust balanced against drag. Pending Workbench handling values update the
estimates without reloading scripts.

Movement overrides label estimates `rough`; engine spin-up, waves, damage and
manual override motion are not simulated. If the predicted boat stalls or
leaves the course, later timing becomes unavailable. Estimates past Stop Time
show `est. after cutoff`. The automatic start shows its scheduled departure.
New and duplicated waypoints append to the route; edit Order to insert between
two points. Event markers snap to the
generated route and retain their distance from its start when it is reshaped.
Both kinds of marker can carry actions triggered once on passing that position.
Their action Start Time is a delay after crossing.

**Navigation** selects **CBM** for the existing vessel-aware route follower or
**Direct** to steer toward each waypoint at its literal throttle percentage.
Direct keeps waypoint aiming and literal throttle, with no handling prediction,
recovery, obstacle avoidance, stall pause or automatic braking. With **Stop At End**,
Direct releases its inputs when it reaches the final waypoint and the boat coasts;
CBM brakes before arrival. Sequence timers and helm ownership remain shared.

On CBM Boat Navigation, set **Departure Time**, **Default Throttle Percent** and
**Stop At End** directly. **Navigate** can be disabled for timers or manual
movement overrides. **Events** accepts engine, fire, health, flooding and anchor
actions together. Navigation follows its waypoint children automatically.
**Loop Route** connects the final waypoint to the ship's authored starting
position and repeats continuously. It requires at least three route points;
**Stop At End** does not stop a loop, and timers and consumed events do not reset.

CBM rounds corners using the vessel's radius curve, Boat Navigation's minimum
**Turn Radius**, and the distance covered during **Look Ahead**, whichever is
larger. Boats inherit the curve from their production prefab. Navigation and
preview adjust its turning response for available thrust and assisted handling,
and anticipate the hull's existing yaw momentum. Steering targets remain at
least half a hull length ahead.

Throttle Percent defines the cruise speed through the vessel's authored power
and drag estimate. Navigation corrects power toward that speed and brakes before
lower positive commands, steering with the helm's estimate of how astern thrust
turns the hull. A pod boat needing a tighter turn alternates ahead and differential
thrust while holding the corresponding cruise speed; it can temporarily use
more power than the cruise command. This changes navigation orders without
changing the boat's handling. Zero-power legs retain steering while under way;
near rest, capable pods pivot toward the route before continuing.
Turns that cannot fit remain waypoint targets for steering to attempt; they do
not disable navigation. Workbench draws one estimated course using heading,
throttle, look-ahead, estimated speed and the vessel's turning response.
Its fixed 0.05-second steps carry surge, sway, yaw, engine RPM and propeller
reversal state. The forecast retains the authored model. Live CBM navigation uses
the helm's existing measured drag, damaged top speed, stopping distance and turn
radius, falling back to authored turning estimates until measurements exist.
Cruise targets can decrease with available performance but never exceed their
authored speed. These estimates adjust as the helm observes the ship's response.
This estimates a healthy vessel in calm water. Movement overrides, random
variation, deployed anchors and actions that can alter motion disable the
prediction with a warning. A navigation cutoff ends the prediction at the cutoff.
If that estimate leaves the route by more than its steering look-ahead, the line
ends at a red warning marker and later waypoint timing becomes unavailable.
Moving or rotating the ship preserves marker world positions so its starting position and heading can be adjusted independently.
Runtime navigation captures world positions at initialization, so the moving
ship does not move its targets.

CBM mode returns after a helm handoff or a substantial departure from the route.
It chooses among route points using approach distance, heading and the estimated
turn radius, preferring room for a forward turning arc. Return speed is capped at
half throttle's available cruise speed. This is a best-effort handling estimate,
not proof that the return can be completed. Sixty seconds without improving
approach distance or heading stops the return; engine-off time does
not count. Pausing releases thrust after braking; it does not anchor against drift.
Taking and leaving the helm permits another attempt.
Timers continue during player control, return attempts and pauses. A closed route
is continuous: passing its start does not reset timers or replay consumed events.
The driver's server-side `GetRouteStatus()` reports `INACTIVE`, `FOLLOWING`,
`PLAYER_CONTROL`, `RETURNING`, `STOPPING_NO_PROGRESS` or `PAUSED_NO_PROGRESS`.
`RETURNING` covers off-course recovery; no-progress states do not diagnose its cause.

**Movement overrides / Rules** contains optional movement rules:

- `MP_ControlRule`: Start Time, Stop Time, Engine Running, Throttle and Steering.
  Inputs range from -1 to 1. With the engine off the vehicle coasts.
- `MP_RandomControlRule`: the same timing and engine settings, with independent
  throttle and steering percentage ranges sampled once per sequence instance.
  Equal bounds give fixed input; reversed bounds are accepted.

Times are seconds since the sequence starts. The last matching movement rule
wins an overlap. An interrupted route resumes its progress when selected again.
Gaps and completion release movement controls without changing engine state.
**Start Engine On Spawn** requests an idle start before the first movement rule.

**Events** runs actions at Start Time after sequence activation. **Arrival Events** runs them
at Start Time after reaching the route's endpoint with **Stop At End** enabled.
Time limits, cancellation and human takeover do not trigger arrival. Both lists
accept the same engine, fire, health and add-on actions. A wreck stops moving
and drops its engine events and the events still waiting on movement; its other
timed events run before the sequence ends. A route followed by an
anchor action should have no later movement override that departs again.

Events waiting for initialization retry for up to five seconds, then report why
they were skipped. Due events run in time order, preserving list order for ties;
later events wait behind an action that is retrying. Engine events during movement are consumed without
changing the movement rule's engine state. Fire uses a native flammable default
hit zone and can extinguish a wreck. Health sets that zone's remaining health
and cannot revive a wreck. Use an add-on's compartment event when it owns that
vehicle's health model.

The Workbench line follows the vessel's origin, with segments spaced about two
metres apart. Navigation, returns and preview do not test obstacles, hull or seabed
clearance. Author routes and recovery space accordingly.

CBM's `CBM_Montique_Sequence` example world has four authored boats for arrival,
timed cutoff, player takeover and timers without navigation. The focused code
regressions are described in
[CBM-SEQUENCE](../../../../CatalinaBoatMixer/docs/checks.md).

## Integration

Disable **Auto Start** for an authored sequence that a caller activates.
`Start(vehicle)` returns an independent `MP_VehicleSequence` execution; the
caller updates it and calls `Cancel()` on handoff or teardown. `GetState()`
distinguishes completion, cancellation and failure. Timers start at activation,
with fresh paths and actions for each execution. Detached routes retain their
world-space geometry and join at the target vehicle's nearest route position.
The normal parented prefab starts and updates its execution automatically.

`MP_VehicleSequenceAction` supplies the common action interface; add-on action
types are authored in the same Events list. Sequence subclasses can supply
implicit actions through `CollectActions()` and movement through `PrepareRules()`.
`Apply(vehicle, reason)` returns false to retry initialization, or true to remove
the action from the pending list. Existing vehicle components replicate the
results; sequences run only on the server.

`MP_VehicleNavigationDriver.StartSequence()` acquires the vehicle's controls
and runs the selected rule. `HasArrived()` distinguishes endpoint arrival from
cancellation or an authored stop timer. Standalone navigation uses this same
navigator; a sequence cannot acquire it while it is already running.
