# Aircraft automation

MotorPool supplies line-following routes, terrain following, takeoff and landing guidance
through the aircraft's own flight model. It depends on Propeller Flight Core
(PFC). Consumers own crew, recovery, scoring and finish rules.

## Aircraft setup

Add `MP_PropellerFlightAdapterComponent` to a PFC aircraft's shared prefab,
with an optional [pilot lifecycle](../vehicle-automation/README.md) disabled on
spawn. Edit the adapter's **Flight Profile** in Workbench to tune control
response, speed, pitch limits and flare; defaults match the Cessna. The adapter
supports the standard `PFC_FlightController` input path, native engine startup
and multi-engine RPM arrays. Extend it for custom power, flaps or trim, as
Everon's Cessna adapter does. Aircraft that bypass PFC's input poll need an
explicit input hook.

For a pilot-owned dynamic aircraft the server applies the newest PFC motion
sample once before vehicle simulation. Native physics handles taxiing and
contacts between reports. Changing pilots clears the old samples because
each pilot timestamps them on a different clock.

Select the aircraft prefab and a slot box that contains it on the MotorPool pad.
Pads supply engine startup; guidance starts after crew and aircraft are ready.
Control requires authority and physics ownership. It rejects player pilots,
unconscious or unseated crew, and a second active controller. Omitting the
driver selects uncrewed control and requires an empty pilot compartment.

## Routes

Place `Prefabs/Authoring/MotorPool/MP_AircraftRoute.et` in the world and tune
**MotorPool / Aircraft Route** in Workbench. The consumer supplies the line to
fly when it starts each aircraft:

```c
MP_AircraftLine line = new MP_AircraftLine();
line.Build(linePoints);
ref MP_AircraftRoute flightRoute = route.Start(aircraft, departurePad, line, startDistance, pilot, group);
```

The line is world points in flight order, such as a sampled spline. Aircraft
on one course share one built line, each joining at its start distance. Guidance
aims at a point ahead along the line, with the lead based on speed and
**Maximum Bank**, so aircraft begin turning before a bend instead of
overshooting it. An airborne MotorPool departure pad supplies speed and
throttle; otherwise the route's **Speed** and **Throttle** apply.

**Variation** moves that aim point to a random side of the line, by a new
random share of the lead each time the aircraft has flown it, so aircraft
wander along their own paths and may cross. It also gives each aircraft its
own speed, up to that percentage faster or slower than commanded, so aircraft
that start together spread out along the line. Zero flies the line itself at
the commanded speed.

**Maximum Height Above Terrain** defaults to 250 m over ground or water and
also limits authored line heights and landing approaches. Terrain following
reserves headroom for early climbs; terrain drops can briefly leave aircraft
above the limit while descending. Keep departure and recovery pads within the
limit. Human pilots remain unrestricted.

Under **Arrival**, set **Landing Target** to a runway marker to approach after
the line ends. Parent it to a moving platform to follow that surface.
**Touchdown Offset**, **Approach Speed** and **Glide Slope** tune the approach.
An empty target releases controls at route completion.

One component supports multiple aircraft; subscribe to its events before
starting. Null means startup failed. A line shorter than a metre goes straight
to the landing approach. Each handle reports `GetProgress()`, the horizontal
metres flown along its line, checked every quarter second. Progress only moves
forward and looks at most 1 km ahead along the line, so only a stretch within
that kilometre, such as an overlapping hairpin, can pull it forward early.

- `GetOnCompleted()`: handle. Call `TakeFlight()` in this callback to retain
  its `MP_AircraftPilot` for custom guidance. Otherwise the landing approach
  begins, or controls are released if no landing target is set.
- `GetOnFailed()`: handle and reason (`flight_control_lost`, `off_course`
  beyond **Off Course Distance**, `no_progress` for **Progress Timeout**, or
  `landing_marker_missing`). Controls are released before notification.

Call `flightRoute.Stop()` to cancel. Deleting the component stops its flights
without deleting aircraft or crew. To resume, start again with the remaining
line. `IsLanding()` identifies the approach; `IsRunning()` includes it, so the
same handle owns cancellation through landing. A parked landing ends the route
without an event.

The departure pad's `MP_AircraftLegComponent` sets the altitude policy for the
whole line under **MotorPool / Flight Altitude**. With **Follow Terrain** off,
guidance flies the line's authored heights. With it on, **Look Ahead Seconds**
and **Planning Climb Rate** plan early climbs along travel, steering and the
line ahead, and line heights are ignored. Terrain climbs use full throttle and
reduce pitch near the low-speed floor to preserve airspeed. There is no
obstacle or traffic avoidance.

## Landing and takeoff

Create `MP_AircraftLandingTarget`, set `m_Marker`, and call
`flight.Land(target, touchdownOffset, approachSpeed, glideSlopeDegrees)`.
The marker's `+Z` defines the runway heading. A marker on a moving surface
needs a `Hierarchy` component to retain its parent and inherit the surface's
pose and velocity at runtime; nesting a plain entity in the world is not enough.
The offset includes aircraft origin height above the wheels. Consumers expose
their landing settings in Workbench. Approaches may start far abeam of the
runway.

Override `HasWheelContact` to restrict touchdown to a deck area.
[Platform helpers](../vehicle-platforms/README.md) provide contact and relative
motion checks. Guidance handles flaps, approach, flare and braking; rollout
holds the parking brake after exit. Landing remains experimental, without a
go-around planner. Mil Slop owns its deck settling, exit and finish rules.

`MP_AircraftTakeoffComponent` handles uncrewed runway/deck takeoff. Author
**Runway Entity**, **Start Time**, **Stop Time**, **Rotate Speed** and **Climb
Pitch** in Workbench. A named marker sets the heading; otherwise it finds the
surface under the wheels. The tie-down requires two seconds of wheel contact
at no more than 0.3 m/s relative to the surface because the suspension also
stops briefly at peak compression. The controller releases the restraint and
wakes the plane as the takeoff roll begins.
A seated pilot ends automation. Mil Slop's subclass locates the CBM flight deck.

## Other flight systems

Extend `MP_AircraftAdapterComponent`: implement `SupportsControls` and
`StartAircraft`; override `IsPrepared`, `SetLandingConfiguration`,
`GroundSteering` and `ReleaseControls` as needed. Startup runs on the physics
owner; readiness must also be observable on the server for client-owned spawns.

Call `PollControls(timeSlice)` once before the flight model consumes input.
Null selects normal controls. Otherwise map pitch, roll and yaw from -1..1 and
throttle from 0..1. Positive values raise the nose, bank right and yaw right;
the adapter converts ground steering separately. Native wheel braking and
steering run before the wheel solver; override that integration for other gear.

The flight mod retains physics replication. Interface compatibility does not
guarantee suitable flight tuning: adjust the Workbench profile and course for
each aircraft.
