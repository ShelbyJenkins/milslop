# Vehicle navigation

`MP_VehicleNavigationComponent` follows a spline/polyline with a seated AI
pilot, using native ground waypoints and scripted shoreline/water control.
It requires the native car controller and wheeled simulation; buoyancy is
optional. For wholly native routes, use
[vehicle automation](../vehicle-automation/README.md) directly.

## Workbench setup

Add the navigator to the vehicle and create its **Path** as `MP_VehiclePath`.
Name the world spline/polyline in **Path**. **Speed** is scripted km/h;
native AI selects ground speed. **Start Time** delays route driving after Start.
Starting navigation does not apply a brake or zero-throttle command.
**Stop Time** zero disables the timer.
Enable **Full Throttle** to hold full power during scripted navigation until
endpoint braking. **Speed** then remains the steering and travel-time estimate;
the vehicle's handling determines its actual speed.
Disable **Stop At End** to continue along an open path's final heading without
braking. Progress keeps increasing beyond the authored endpoint. An explicit
**Stop Time** still stops navigation.

- **Last Ground Point** is the final dry native waypoint before water.
  **Handover Distance** sets where scripted control takes over. Scripted
  control also takes over when native AI's move fails within Handover Distance
  and one **Waypoint Lead** of that waypoint, such as a shore below a steep
  bank. Use -1 for a scripted start, including a boat already afloat.
- Native AI brakes to a stop at each waypoint it reaches, and for each new
  one. It gets one waypoint, **Waypoint Lead** ahead along the course, which
  moves on each time the vehicle covers **Waypoint Spacing**. At a turn sharper
  than 20 degrees the waypoint waits until the vehicle is 20 m away, so native
  AI does not cut the corner.
- **Return Ground Point** is a dry point on connected vehicle navmesh.
  Native driving resumes after reaching it and confirming dry wheel contact,
  then drives past the end and stops at its last waypoint. Use -1 to end afloat.
- Scripted control drives like a player with an automatic gearbox: throttle,
  brake and steering, with drive or reverse selected when the direction
  changes. The vehicle shifts its own gears. A paused AI driver's controls
  never reach the vehicle's controller, so these go to the vehicle's
  simulation with the clutch held engaged.
- **Turn Radius** and **Look Ahead** tune scripted steering. Wheel contact and
  buoyancy blend land/water handling, with one-second surface confirmation.
  A vehicle knocked off the course steers back as hard as it would toward a
  point at the look-ahead distance.
- **Variation** gives each start its own random throttle and steering scale
  within plus or minus that percentage, so automated vehicles do not all drive
  alike. Endpoint braking is not scaled. A course supplied with `StartCourse`
  also has each point moved sideways by a random share of the leg before it,
  within the same percentage.

Add `MP_VehicleNavigationPilotComponent` for boarding and lifecycle monitoring.
Enable its inherited **Start On Spawn**, or call `Start(driver, group)` with
existing crew. It starts navigation when ready and reports progress, allowing
the departure delay. With **Stop At End** enabled, an open course holds its brakes at the endpoint while
crew monitoring continues; holding there does not trigger the progress timeout.
An authored Stop Time reports `completed`; unexpected stops report
`navigation_stopped`. Consumers choose recovery.

Alternatively, call the navigator's `Start(pilot, group)` on authority with
conscious, seated AI; ground legs require a group. CBM boats start through the
Boat Navigation prefab's **Departure Time**, with an empty helm or seated AI.
Uncrewed navigation stops when anyone takes the pilot seat. `Stop()` releases controls
and owned waypoints. `GetPath()` exposes progress/completion;
`CopyConfigurationTo()` copies authoring to a replacement with fresh progress.
`StartCourse(pilot, group, points)` follows world points the caller supplies,
instead of **Path**. It runs on
along the last leg by **Overrun**, so the vehicle passes the last point at
speed, and stops there unless given a new course. The course is sampled every
2 m for water: native AI drives the land, scripted control takes over
**Handover Distance** before the first water, and native AI resumes at the
shore after the last water when more course follows. A dry course is native
throughout. Calling it again for the same crew replaces the course without
stopping.
`StartDirectCourse(pilot, group, points, stopAtEnd, speedKmh, throttle)` follows
an open polyline of world points under scripted control, without lateral variation
or overrun. It bypasses route timers, native waypoints and automatic shore/failure
handovers.
The caller stops it or issues another move; it stops itself only when its
recovery, below, gives up. Consecutive direct moves
for the same crew redirect without releasing controls; `stopAtEnd=false` carries
on through the destination. `throttle=-1` holds `speedKmh`; values from 0 to 1
hold that exact throttle, with zero coasting. Speed also supplies the steering
look-ahead estimate in fixed-throttle mode. These per-order controls override
the vehicle's Path Speed, Full Throttle and throttle variation without changing
its configuration; endpoint braking still applies. Steering keeps the vehicle settings.
Scripted control has no obstacle avoidance or overtaking.
Direct driving recalculates its controls at 10 Hz and reapplies them each physics
step. A new order recalculates on the next step; stopping releases controls immediately.
A direct move that advances less than 2 m along its path in 15 s brakes for
5 s, drives for 10 s, brakes for 5 s, reverses straight for 5 s and drives on.
Passing its furthest point by 2 m ends the recovery. If it again advances less
than 2 m in 15 s, navigation stops and the AI driver gets out; its group stops
using the vehicle, and the caller gives the foot orders.

CBM's Boat Navigation component owns an internal driver, which adapts this to its parent ship's helm, measured turning
radius, stopping distance and vessel physics step. Speed-controlled routes look
ahead at least two hull lengths; full-throttle routes use one hull length to
reduce corner cutting. The [vehicle sequence](../vehicle-sequence/README.md) uses the same navigator
and supplies waypoint entities, position actions and timers in one authoring location. Native vehicles need no CBM dependency.
Keep **Player Helm** enabled on CBM boats so the navigation pilot can board;
uncrewed navigation needs no pilot.
