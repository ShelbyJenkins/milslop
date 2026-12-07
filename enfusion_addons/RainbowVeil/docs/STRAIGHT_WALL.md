# Straight walls

`RV_StraightWall.et` authors an open half-plane. `RV_MovingStraightWallZone.et`
adds a straight movement path with editable point entities. Both use the same Settings child and runtime as a
closed arena. The two heading anchors set position and orientation; the wall
extends across the world, so players cannot go around their endpoints.

## Authoring

1. Place either prefab, assign a unique Zone ID, and draw two distinct points
   with the Vector Tool. Leave **Is Closed** unchecked.
2. Choose **Inside Side** looking from the first anchor toward the second.
   Rules and environmental effects use this half-plane throughout movement.
3. Set **RGB Cycle Distance** for the distance over which the rainbow repeats.
   If `rainbow_cycle_undersampled` appears, reduce emitter spacing, increase
   the occurrence limit, or increase cycle distance.
4. Enable **Extend To Skybox** for a wall reaching the sky envelope. Otherwise
   the shared height settings determine its top. The sky is not a physical
   collision surface.
5. For movement, use `RV_MovingStraightWallZone.et`, or add a
   `RV_StraightWallPath.et` child to the wall. The path starts at the midpoint
   of the wall's two anchors. Rotate the path to aim the cyan travel line.
   The wall keeps its own heading throughout travel. Disable the path's
   modifier link for a stationary wall.
6. Select the path to show point distance and speed labels. Its **Start** point
   stays at the origin; move **Finish** along the line to set travel distance.
   Add `RV_StraightWallPoint.et` children for intermediate behavior changes.
   These are ordinary prefab entities with a `RV_StraightWallPointComponent`.
   Dragging or typing coordinates keeps each point on local positive Z, with
   X and Y fixed at zero. The farthest point always ends movement.
7. On each point's component, set **Speed Metres Per Second** and **Transition** toward the
   next point: **Hold Speed**, **Linear Ramp**, or **Ease In Ramp**. The last
   point supplies the preceding ramp's target speed; its transition is unused.
   Set **Start Delay Seconds**, **Visual Cadence** and **Effects Cadence** on
   the path.
8. Edit Rules, Curtain, Environment and Debug on the zone's Settings child.
   **Outer Bounds** places the outer wall.
9. Install `RV_PlayZoneComponent`, `RV_VeilMotionComponent` and
   `RV_RuntimeComponent` on the game mode and select the Zone ID. The authority
   calls `TriggerStraightWallMovement()` once. RV owns the start delay and
   traversal; repeated triggers do not restart it.

For a constant-speed approach followed by acceleration, set Start to Hold
Speed, add a point where acceleration begins with Linear Ramp or Ease In Ramp,
and set the next point's target speed. Further points can hold, accelerate or
slow down. Points are ordered by distance, independently of hierarchy order.
Overlapping points, a missing start, and invalid speeds reject startup.
Only Start may use zero speed, with an outgoing ramp; later points must have
positive speed so every segment remains reachable.

Linear Ramp changes speed linearly in time. Ease In Ramp changes it
quadratically in time, beginning gently and steepening toward the next point.
Distance is integrated from the speed curve. A linear ramp takes twice its
distance divided by the sum of its end speeds in m/s. An ease-in ramp takes
three times its distance divided by twice its starting speed plus its ending
speed. Equal speeds produce constant motion. Segment durations add to the full
traversal time; there is no separate duration control.

Selecting the path shows `Match +720 s`-style offsets on each point, rounded to the nearest second.
Times include Start Delay Seconds and use the authored speed curves, measured
from the movement trigger (match start in Mil Slop). Start shows when movement
begins. Point speeds and the path's start delay define the timing; matchups
cannot override either. Paths whose
schedule cannot be calculated show `timing unavailable` instead of an arrival time.
Labels turn red when movement validation fails, including the native blocking
wall's speed limit. Native weather/daylight time scaling does not affect these
elapsed match seconds or wall movement.

Unavailability restores the authored wall, and a later activation waits for
another trigger.

Speeds may reach 50 m/s with collider-free movement. Points default
to 2.75 m/s. Native blocking walls have the lower limit below.

## Moving wall in a path zone

To place the wall independently, add `RV_MovingStraightWallZone.et` beside
the path zone. On its Movement Path, set **Path Zone Id** to the arena's
**Zone Id**. Move or rotate the wall prefab to place it. Its two anchors and
**Inside Side** set the wall's heading and safe side. Rotate its Movement
Path to aim travel. The arena triggers the wall and supplies its effects.

A `RV_StraightWallPath.et` child of a path zone moves a second wall through the
zone; the zone's own walls stay put. The path starts at the first point of the
zone's line. The wall stands across the path's aim and is wide enough to span
the zone wherever it travels. Points, speeds, start delay and the trigger work
as above. The wall never turns, so aim the path so that the route always
advances along it: a stretch that doubles back is swept early.

The wall has no collider at any speed. With **Outer Curtain Collision** on it
pushes with the soft-contact field, using the Outer Curtain - Contact values,
whatever **Soft Contact** selects for the zone's own walls. Behind it is lethal
for anything within the zone's outer wall. Settings > Curtain > **Path Moving
Wall** picks its material. **Regular Smoke** entries can select **Moving Wall**
as their wall reference. The ground line, inner and extra walls, shadows,
probes and occluders stay on the zone's own walls.

## Movement and presentation cost

Collider-free peers evaluate the same replicated start time on the server
clock every frame. **Visual Cadence** controls wall-surface movement and
**Effects Cadence** independently controls smoke, plasma, shadow roof,
occluders, probes and particle containment. Either can update every frame,
every second frame or every fourth frame. The contact plane follows every
publication; forces run on fixed physics updates. Damage has its own cadence.
The final publication brings both presentation channels to the destination.

Reducing presentation updates makes visible steps larger. At 10 m/s and 30 FPS,
those cadences move approximately 0.33, 0.67 and 1.33 metres per update. They
reduce translation work, not particle simulation or rendering frequency.
Already-emitted physics puffs retain their own world-space movement.

Moving walls resolve their vertical coverage over the authored route once,
then translate existing resources. The top clears the highest terrain or water
in the swept corridor; the floor extends below its lowest terrain. Large
sweeps fall back to global terrain bounds. Skybox walls retain their fixed top
and map-relative floor. Ground effects still refit to terrain. Changed settings,
routes and zone selections rebuild normally. Rule membership histories survive
movement publications. See [Presentation](PRESENTATION.md) for shared resource
limits and the native collision proximity gate.

## Soft contact

Soft contact replaces the outer collider with a lift field and one shove per
impact. It is shared with closed zones and documented under
[soft contact](PRESENTATION.md#soft-contact). On a straight wall the field
also reads the wall's own travel speed, so an advancing wall lifts and
rebounds a stationary body; it is what lets a wall exceed the native
collider speed limit below.

## Native collision

With Soft Contact disabled, straight outer walls use oriented Static boxes
with FireGeometry. The outer wall is fixed at 5 m thick, with its faces 2.5 m
either side of the outer centreline. Keep Outer Bounds above the half-thickness.
Closed outer walls use their own thin mesh collision instead.

Native walls move by entity transforms rather than a sweep or target velocity.
They retain a 50 ms timer, a 0.3 m displacement limit, and a 4.5 m/s speed
limit. At 30 FPS the timer fires about every 66.7 ms. Delays extend traversal;
peers follow replicated bounded progress instead of catching up in one jump.
Presentation cadence settings do not skip native collision updates.

Collision coverage includes the world-intersecting portion of the entire route.
Nearby sections wake gameplay bodies before moving. Destroyed vehicles receive
pair exclusions against those wall sections, leaving other world collisions
intact. Exclusions survive translation and rebuilds and are removed before host
deletion. Closed walls do not use these wreck exclusions.

## Validation

### RV-WALL-001 — Shared authoring and presentation

Host a scenario and edit materials, backing, Extra Walls, Outer Bounds, smoke,
glints, ground lines, shadows and probes through Settings. Inspect both faces
and distant endpoints with a live client. There must be no closing seams or
return walls. Switch between straight and closed zones and apply/remove a
matchup override; both must retain their intended appearance and flags.

### RV-WALL-002 — Movement and lifecycle

In Workbench, add point prefabs beneath the path, drag them off-axis, type
coordinates, rotate the path and edit the wall's anchors. Points must remain
on the line and Start must remain at its origin. Check undo and save/reload.
Labels must appear only while the path itself is selected.

Exercise hold, linear and ease-in segments, including a start from rest,
a constant-speed approach, equal speeds, multiple ramps and deceleration.
Invalid speeds, overlapping points, a missing start and unreachable segments
must reject startup.

Check trigger delay, repeated triggers, the finish and zone changes during
travel. Collider-free walls must follow the shared clock after
a stall; native walls must retain their displacement cap and report remaining
time from actual progress. Toggle availability and rebuild settings; no stale
wall or contact state may remain.

Vary Visual Cadence and Effects Cadence independently with effects enabled.
Only those presentation channels should skip frames. Check accumulated movement
and their final positions, with unchanged force, damage and match timing.

### RV-WALL-003 — Populated rules and multiplayer

Host with two clients and a late joiner. Put players and occupied vehicles on
both sides, then let the wall cross stationary subjects. Enabled rules and
tornado containment must follow the boundary. Check restoration on re-entry,
death, respawn and zone changes. Movement must not reset membership histories.
All clients must agree on heading, current position and safe side.

### RV-WALL-004 — Contact and terrain

Use the [native collision trial](../Worlds/Testing/RV_StraightWallPhysicsExperiment/README.md)
for collider movement, occupants, crossing death and wreck cleanup. Use the
[ball trial](../Worlds/Testing/RV_StraightWallLiftExperiment/README.md),
[player trial](../Worlds/Testing/RV_StraightWallPlayerLiftExperiment/README.md),
[water trial](../Worlds/Testing/RV_StraightWallWaterLiftExperiment/README.md) and
[vehicle trial](../Worlds/Testing/RV_StraightWallVehicleLiftExperiment/README.md)
for the shared force model and native responses.

Repeat on shipping terrain, including hilltops, water, diagonal headings and
both Inside Side choices. Inspect wall coverage, third-person camera clipping,
lift, shove, damage and recovery. Hold a character and occupied vehicle against
an obstacle: fixed contact damage must repeat, and crossing behind the outer
centreline must remain lethal. Check subjects above the visual top and beyond
the heading anchors. Protected subjects and those staged outside that never
entered must remain exempt from boundary death.

Rebuild during contact, spawn another subject and clear the zone. Check stationary
walls, respawns and disabled collision. Native collision sections must suspend
when unoccupied and rejoin at the moved position when a subject approaches.
Loose props without buoyancy must receive no targeted forces or death calls.
