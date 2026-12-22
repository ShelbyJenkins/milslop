# Dynamic circle zones

**Status: continuous circle motion is plausible at the geometry and rule layer,
but is not implemented end to end. Discrete authored-zone replacement is
implemented.** The current snapshot provider was deliberately built with a
dynamic seam, and an exact `RV_ZoneCircle` can already be moved or resized while
the game is running. Rainbow smoke now has a bounded, opt-in reconciliation path
for geometry revisions. What still does not exist in production is a game-mode-owned
driver for continuous motion, multiplayer schedule/clock replication, or
equivalent incremental update paths for the rest of the physical presentation.

This page records what the current implementation can actually do, the blockers
that remain, and two deliberately narrow implemented-design variants: a moving
circle and a shrinking circle.

## Feasibility verdict

| Area | Current implementation | Consequence |
| --- | --- | --- |
| Circle geometry | `RV_ZoneCircle.Configure(centre, radius)` changes both parameters and increments the source serial. | Moving and shrinking are already expressible. |
| Snapshot publication | `RV_PlayZoneComponent.SetZoneShape` refreshes immediately, creates a detached read-only snapshot, increments the provider revision, and invokes `GetOnSnapshotChanged`. | Existing consumers can observe a new circle without learning about a dynamic-zone type. |
| Rule queries | Each rule pass acquires one `RV_BoundaryQuery`, backed by one frozen `RV_ZoneQuery`. | All entities sampled by that pass see one coherent circle. |
| Authored entities | `RV_ZoneCircleEntity.BuildShape` is called when the game mode resolves the authored zone. The result is a separate pure shape. | Moving or resizing the trigger entity after startup does **not** move the runtime zone. A runtime owner must publish updates. |
| Scheduling | The provider has no tick, timeline, `SetScheduleTime`, `AdvanceSchedule`, or `JumpToPhase` implementation. | A game-mode-owned driver still has to be written. Those methods, if desired, belong on that driver rather than being assumed to exist on `RV_PlayZoneComponent`. |
| Multiplayer | `RV_PlayZoneSelectionComponent` can apply and replicate an externally requested stable authored zone ID for rare hard cuts. RainbowVeil still has no replicated continuous phase, clock, centre, or radius state. Some consequences run on the server, while camera, vision, markers, and curtains evaluate locally. | Discrete selection is synchronized while playlist policy remains external. A server-only continuously changing circle would still give authoritative damage while leaving clients on stale presentation; schedule replication remains the main continuous-motion blocker. |
| Markers | Circles support ordered boundary samples and marker placement. A provider revision causes all existing particle entities and debug lines to be deleted and rebuilt in batches. | Correct for occasional changes, unsuitable for per-frame motion. |
| Curtain and collision | The curtain accepts only a closed loop of straight segment pairs. `RV_ZoneCircle` intentionally exposes no straight segments. Every accepted provider revision requests a complete wall, static shadow caster tile, probe, occluder, and static-collision generation for the enabled channels. | An exact circle cannot currently build a curtain, and a polygon approximation cannot be rebuilt continuously at acceptable risk or cost without measurement and new update policy. |

### Limited live support for rainbow smoke

`RV_CurtainRainbowSmokeConfiguration` exposes two update policies:

- `INITIAL_ONLY` calculates the spatial rainbow when the smoke presentation is
  first built and leaves it fixed across later geometry revisions.
- `LIVE_WHEN_GEOMETRY_CHANGES` coalesces provider notifications by the authored
  update interval, rebuilds the ordered rainbow anchors, and compares their
  effective positions and boundary axes with the applied anchors. A serial-only
  notification is ignored. A real difference updates surviving emitters in
  place, removes surplus emitters, or adds missing emitters.

This is deliberately a presentation consumer, not a dynamic-zone scheduler.
It does not poll geometry, replicate a clock or shape, or make the wall,
collision, marker, probe, and regular-smoke systems inexpensive to rebuild. It
only provides the requested reusable `did move` gate and a narrow live path for
the procedural rainbow once some authoritative owner publishes revisions.

The practical conclusion is:

- Rare between-match replacement among authored zones is implemented. It
  publishes one detached revision per real swap and can afford the existing
  wholesale presentation rebuild. The same revision makes installed rule
  adapters restore their old owned effects and reload the newly selected
  configuration host.
- A single-process, geometry-only prototype is possible with the code as it
  stands.
- Server-authoritative rule motion is possible once a small driver is added.
- A shippable multiplayer zone with synchronized client effects and continuously
  moving physical presentation needs replication and presentation work first.

## The existing runtime seam

A future driver should own a mutable source circle and publish it through the
provider:

```c
// Conceptual code; RV_DynamicCircleComponent does not exist yet.
if (ParametersChanged(nextCentre, nextRadius))
{
	// m_RuntimeCircle is owned by the driver, not obtained from GetZoneShape().
	m_RuntimeCircle.Configure(nextCentre, nextRadius);
	m_PlayZone.SetZoneShape(m_RuntimeCircle);
}
```

`SetZoneShape` is the preferred publication seam. It calls `RefreshSnapshot`,
and a changed source serial causes one new detached snapshot and one generic
provider revision event. Subsequent rule queries reuse that provider snapshot
until the source changes again.

There are three important constraints:

1. `RV_PlayZoneComponent.GetZoneShape()` returns the current **read-only
   snapshot**. Calling `Configure` on that object does nothing. The driver must
   retain its own mutable `RV_ZoneCircle`, build one from the authored circle at
   startup, or create a replacement circle for each publication.
2. `RV_ZoneCircle.Configure` increments its serial even when the supplied values
   are unchanged. The driver must compare against its last published centre and
   radius, preferably with small epsilons, before calling it.
3. Publication must happen once at a defined schedule step. Merely subscribing
   to `GetOnSnapshotChanged` does not poll a mutable source, and independently
   timed rule callqueues do not establish a global start-of-tick latch.

Reusing one mutable source avoids one source allocation per update, although the
provider correctly still creates a new frozen snapshot for every accepted
revision. Publishing a fresh `RV_ZoneCircle` is also correct, just more
allocation-heavy.

## Shared dynamic-circle owner

Both variants should be implemented by a small game-mode component, referred to
here as `RV_DynamicCircleComponent`. It should orchestrate the existing provider
rather than putting a clock inside the geometry classes.

The component should:

- resolve `RV_PlayZoneComponent` and its authored circle at game-mode start;
- retain a mutable `RV_ZoneCircle` source and the last published parameters;
- accept elapsed **match** time from the consuming mode, so warmup, pause, round
  reset, and sudden death control the schedule;
- evaluate the current centre and radius from a compact transition descriptor;
- clamp and validate the result, then publish only meaningful changes through
  `SetZoneShape` at a fixed cadence;
- run authoritatively on the server and reconstruct presentation state on
  clients from replicated schedule state; and
- expose an explicit hard-cut/reset operation for round transitions and test
  fixtures.

A useful first descriptor is deliberately smaller than a general timeline:

```text
variant
start centre, target centre
start radius, target radius
phase start server time, duration
easing
running/complete state
phase or transition serial
```

For authored keyframes, replicate this descriptor rather than circle geometry
every update. A late joiner can evaluate the current circle immediately from
the phase serial, endpoints, synchronized server time, and duration. The server
remains authoritative for damage, bleed, radio range, spawning, and every other
consequence; the client-derived provider snapshot is presentation and local
warning state only.

For non-deterministic motion, such as following a player-driven vehicle, the
server must instead replicate sampled centre state at a capped rate (optionally
with timestamp and velocity for interpolation). Do not assume every peer will
resolve or simulate a tracked entity at the same transform.

## Variant A: moving circle

The moving-circle variant keeps a positive radius and changes only its X/Z
centre during a transition:

```text
u = Ease(Clamp((matchTime - phaseStart) / duration, 0, 1))
centre = startCentre + (targetCentre - startCentre) * u
radius = authoredRadius
```

Only X/Z affect containment. The Y component may remain at the authored centre
because marker and curtain generation project their boundary to terrain.

Two inputs are useful:

### Authored endpoint movement

Author a start and target centre, or two named endpoint entities, and replicate
the transition descriptor. This is the simplest and preferred implementation:
server and clients can derive the same motion without streaming centre updates.
A zero-duration transition is a hard cut.

### Following an entity

Resolve a named target and sample its origin at the driver's fixed update. The
failure policy should copy the proven `VDEP_PlayAreaFollowEntity` behavior:

- once a valid centre has been seen, a transient missing target holds the last
  valid centre; and
- if no valid target has ever been seen, do not silently publish world origin as
  a valid arena.

This case is not a deterministic authored schedule. The server's sampled centre
is authoritative and must reach clients through replicated state.

### Moving-circle limitations

- Current rules are discrete samplers, not swept-volume tests. Their default
  evaluation intervals range from roughly 50 ms for local effects to 250 ms for
  several server rules. Fast motion can therefore move the boundary across an
  entity between evaluations; semantics are “where is the entity now,” not
  “did the boundary cross it.” Add a speed limit, hysteresis/grace, or a
  swept-boundary test if crossing events matter.
- Each rule pass is coherent, but separate rule callqueues can observe adjacent
  revisions if the driver publishes between them. Update at one stable schedule
  point when cross-rule same-tick ordering is required.
- Moving the Workbench `RV_ZoneCircleEntity` itself is not a runtime driver; its
  origin and sphere radius are copied only when `BuildShape` runs.
- A constant-radius visual ring could eventually keep pooled markers and move
  them, but the current particles are deleted and respawned. The curtain is
  terrain-conforming and its collision is created with `Physics.CreateStaticEx`,
  so translating its current generated entities is not an established safe
  shortcut.

## Variant B: shrinking circle

The shrinking-circle variant holds the centre and interpolates radius:

```text
u = Ease(Clamp((matchTime - phaseStart) / duration, 0, 1))
centre = authoredCentre
radius = startRadius + (targetRadius - startRadius) * u
radius = Max(radius, minimumRadius)
```

The server should replicate the start radius, target radius, phase start time,
duration, easing, and phase serial. Clients derive the same radius from server
time. This produces smooth local warnings without replicating a radius every
frame.

### Minimum radius and terminal behavior

Shrinking to zero is not a valid way to mean “the zone has closed” in the
current implementation:

- `RV_ZoneCircle.IsValid()` requires a radius greater than zero.
- Provider publication also asks for a proven playable interior with the
  default 0.01 m clearance. A smaller circle is rejected as `MISCONFIGURED`.
- When a boundary query becomes unavailable, current rules generally restore or
  clear their effects. An invalid final circle therefore does **not** reliably
  mean that everyone is outside or should die.

Keep `minimumRadius` above the provider's 0.01 m proof threshold and above any
gameplay recovery clearance that consumers require. In practice it should be an
authored gameplay-sized value, not an epsilon. The marker component also warns
below a 3 m circle because its fixed smoke tiles heavily overlap.

If the intended terminal state is “no playable interior,” model that as an
explicit game-mode terminal action with defined consequences. Do not achieve it
by publishing invalid geometry.

### Shrinking-circle limitations

- Marker count changes with circumference. A smooth implementation needs a pool
  that repositions and enables/disables existing emitters; the current rebuild
  path repeatedly destroys and spawns them.
- The curtain cannot consume an exact `RV_ZoneCircle`. Using a regular polygon
  makes the current curtain eligible but also makes rule distance polygonal if
  that polygon is published as the authoritative shape. Prefer keeping the
  exact circle for rules and adding a curtain-only tessellation adapter.
- Rebuilding terrain samples, wall/shadow meshes, probes, occluders,
  and static collision at rule-update frequency is not justified by the current
  code and has not been performance-tested. Environment probes also depend on
  startup-time native volume collection, so they have no valid dynamic rebuild
  path today.

## Blockers to resolve before shipping

### 1. Replicated authority and clock — hard blocker

There is no replicated dynamic state in RainbowVeil. A new component needs
server-owned phase state, late-join state, synchronized-time evaluation, reset
semantics, and validation that clients never drive authoritative consequences.
Running identical local wall clocks is not sufficient.

### 2. Dynamic presentation policy — hard blocker when presentation is enabled

Every provider revision currently requests wholesale presentation replacement.
Markers delete and respawn particle entities; curtains stage new terrain-fitted
wall meshes, the static shadow caster tiles, environment probes, object
occluders, and static physics before deleting the old generation. This is
appropriate for rare static replacement, not continuous animation. Native
environment probes are an additional blocker because their volume hierarchy is
collected during entity initialization.

Add a presentation update policy that stores the latest provider snapshot and
coalesces visual work at a measured, capped cadence. Prefer pooled marker
transforms. The exact-circle curtain needs presentation-only tessellation.

### 3. Physical outer curtain — hard blocker when collision is required

Closed outer curtain collision is one static triangle mesh built from the same
vertices and indices as the rendered wall. Open straight walls translate native
boxes instead; see [straight-wall motion](STRAIGHT_WALL.md). A throttled visual rebuild would
leave that collision mesh on an older revision than the rules, while a per-frame
rebuild would still churn static physics. Until an incremental or otherwise
validated collision approach exists, dynamic modes must disable outer curtain
collision. Silently retaining stale collision is not acceptable.

### 4. Runtime owner and authoring contract

`RV_VeilMotionComponent` advances only straight walls, on a replicated schedule
start; see [Straight walls](STRAIGHT_WALL.md). No production component advances
circle motion or converts multiple authored circle endpoints into a schedule. Define
where endpoints and minimum radius are authored, how the match clock is
supplied, what happens on pause/reset, and how a missing tracked entity
behaves.

### 5. Sampling semantics

The [shared membership layer](rules/README.md#shared-membership-layer) samples
each subject once per pass but keeps no history between passes. There is no
swept-boundary crossing test, hysteresis, or grace period. That is enough for a
slow first prototype, but game design must explicitly accept its cadence before
faster motion.

### 6. Dynamic validation

No replication, late-join, moving-presentation, or dynamic-collision test
exists. At minimum add
tests for:

- exact endpoints and deterministic evaluation at arbitrary schedule times;
- no provider revision when parameters are unchanged;
- an acquired query remaining unchanged after the source publishes again;
- moving and shrinking transitions across rule evaluation boundaries;
- minimum-radius clamping and explicit terminal behavior;
- pause, resume, reset, phase hard cut, and late join;
- server/client agreement within an authored tolerance; and
- marker, curtain, and collision cost and stale-revision behavior under a
  representative update rate.

## Recommended implementation order

1. Build the shared driver and world-free moving/shrinking evaluator. Publish an
   exact circle through `SetZoneShape`, with markers, curtain, and outer collision
   disabled for the first geometry-only validation.
2. Add server-owned replicated transition state and late-join reconstruction.
   Verify server rules and client-local effects against the same scheduled
   circle.
3. Add a pooled, rate-limited marker path and circle-specific boundary
   tessellation for visual presentation.
4. Decide whether dynamic physical collision is a requirement. If it is, build
   and profile a revision-coherent solution before enabling it; otherwise keep
   it disabled for dynamic modes.
5. Add the validation matrix above, then tune update cadence, change epsilons,
   speed limits, and minimum radius from measured multiplayer behavior.

This sequence preserves the current provider contract: dynamic ownership,
replication, and presentation policy are added around the snapshot provider,
while every rule continues to consume the same revision-bound query API it uses
for a static zone.
