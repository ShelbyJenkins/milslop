# Vehicle effects: measured record

[Vehicle effects](VEHICLE_EFFECTS.md) is the rule. This page is the record of
how its impairment mechanism was chosen and what each unattended run measured.
The fixture is
[RV_VehicleEffectsTest](../../TestContent/Worlds/Testing/RV_VehicleEffectsTest/README.md).

The runs below were made on the Vehicle Drag Test concept addon, whose world
became that fixture on 2026-09-23 when the addon was removed. The `VDT_*`
entity names, the `VDT_Drag*` wrapper prefabs and the
`VDT_VehicleDragComponent`, `VDT_LinearFactorComponent`, `VDT_KickComponent`,
`VDT_StrengthSweepComponent` and `VDT_DragTelemetryComponent` scripts they
mention were deleted with it, so these runs cannot be repeated.
The water measurements come from the original boat lane. The current fixture
contains the car and helicopter.

## Mechanism selection

### Why these two mechanisms and not the obvious ones

The five vehicle simulation classes all derive from `VehicleBaseSimulation`,
whose shared surface is read-only apart from `ApplyForces`. Every performance
setter lives on a subclass, so every one of them is locked to a vehicle
category by construction:

- `EngineSetPeakTorqueState` / `EngineSetPeakPowerState` / `GearboxSetEfficiencyState`
  exist on `VehicleWheeledSimulation`, `VehicleWheeledSimulation_SA_B` and
  `VehicleTrackedSimulation`, and are absent from `VehicleHelicopterSimulation`.
  Vanilla proves the gap behaviourally: `SCR_VehicleDamageManagerComponent.c:760`
  casts to `VehicleWheeledSimulation` first, so on a helicopter the whole
  engine-efficiency path silently no-ops.
- `RotorSetForceScaleState` / `RotorSetTorqueScaleState` are helicopter-only,
  with no getter, so they cannot even be read back to restore.
- Every per-wheel setter is wheeled-only in reach, and inert on a boat, whose
  axles are dummy wheels with no ground contact on water.
- `VehicleFixedWingSimulation` is headed "Experimental code for testing",
  exposes no performance setter at all, and nothing in the game instantiates it.

That leaves the root rigid body. `Physics` is not a vehicle class and branches on
nothing. Every vehicle root inherits the same authored body from
`Vehicle_Base.et:30`, `RigidBody "{51DAA09FECF52BBF}"` — the wheeled, tracked and
helicopter bases declare none of their own. The test boat has the same rigid
body and uses `SCR_VehicleBuoyancyComponent` for flotation and propulsion.

### Why not mass

Mass is on the right layer and is the intuitive knob, and it fails three ways.
Collision damage reads live mass on every contact
(`SCR_VehicleDamageManagerComponent.c:1544`, `:1603`) while the mass-derived
thresholds that would compensate are first-call-wins memos on the shared
prefab-data object, so an inflated vehicle hits harder against an unchanged
threshold, and a collision taken while impaired bakes those thresholds in for
every instance of that prefab for the rest of the session with no invalidation
path. `RigidBody` is not script-exposed, so the authored mass cannot be read
back for an exact restore. And one multiplier cannot be calibrated across a
fleet whose thrust-to-weight varies fourfold between the two helicopters:
enough mass to be felt on the Mi8 puts the UH1H below hover authority.

### The two candidates

`VDT_VehicleDragComponent` — a velocity-opposing impulse at the centre of mass,
`-k * strength * mass * velocity * dt`, capped at a configurable deceleration.
It stores nothing on the body, so there is no pristine value to cache, no
compounding, and no restore step. Vanilla precedent is `SCR_PushVehicleAction`,
which also supplies the sane bounds: a `mass * 1` ceiling, about 1 m/s², and a
5 Hz application rate rather than per frame.

`VDT_LinearFactorComponent` — `Physics.SetLinearFactor`, a per-axis scale whose
identity the header documents as `<1,1,1>`, making restore exact without a
getter. It is entirely unexercised: no value strictly between 0 and 1 is written
to it anywhere in the shipped game, on any body. It is here to be characterised,
not because it is known to work.

`VDT_DragTelemetryComponent` is the observer. It applies no force and is
deliberately not authority-gated, because the signal that matters is the
difference between peers.

All three categories are in one scene. `MpTest`'s terrain is a 256 m square
with an ocean around it (`MpTest.ent` declares `OceanMaterial` and
`OceanSimulation`), so the car and helicopter run on the island and the boats
sit in open water off the southern shore.

### Authority

Both force components gate on `LLG_PhysicsAuthority.CanSimulate`, reused from
the low-gravity work rather than reimplemented. For anything carrying
`VehicleBaseSimulation` that means authority **or** owner proxy, because native
vehicle movement keeps a server simulation while the owning client predicts it,
and an owner-only force is reconciled away by `NwkCarMovement`. That was
observed live. See the [physics guide](../../../LocalizedLowGravity/docs/physics.md) and
[LLG-11](../../../LocalizedLowGravity/docs/validation.md#llg-11-authored-body-physics-step). The same rule appears independently in
`SCR_PushVehicleAction.c:107-108`.

## Runs

Every case below was written to be falsifiable before it was attempted, so a
result could not be reinterpreted after the fact.

## Results, 2026-09-22 (vertical, non-linear and directional upgrades)

Three changes after the first drive: give upward motion its own force budget,
curve the ramp so it arrives earlier, and make the horizontal effect weaker when
travelling back toward the play area. An adversarial review ran before any of it
was written and changed the design in four material ways; the review is the
reason the first two entries below are not bugs in the shipped rule.

**What the review caught, with the arithmetic that settled it**

| Proposed | Problem | Resolution |
| --- | --- | --- |
| Resist instantaneous climb | A ratchet, not a damper: descent is never opposed, so every upward half-cycle of an oscillating vertical signal is deleted and every downward half survives. Mean vertical velocity goes strictly negative - **boats sink, cars are driven onto their suspension** | Resist a 1.5 s low-pass filtered climb. Sustained climb is DC and passes; waves, bumps, crests and jump arcs are several Hz and attenuate to nothing. No vehicle-category downcast needed |
| Climb multiplier of 2 | `min(4*2*5, 8*2)` = 16 m/s^2 = 1.63 g, against a helicopter's ~2 m/s^2 of authority above hover. Climbing becomes impossible, not slow, and the aircraft descends. 12x today's 1.32 m/s^2, and 24x a quarter of the way out once compounded with the 0.5 exponent | Replaced the multiplier with a dedicated ceiling in m/s^2, default `2.5`. The two quantities have unrelated natural scales |
| `Math.Exp` for a dt-invariant step | Does not exist in Enforce. `Math` has Log/Log2/Log10/Pow/Sqrt and no `E` | Dropped. Above 2 m/s the ceiling regime is already dt-invariant in velocity; the load-bearing part was the `timeSlice` clamp, which is kept at 50 ms |
| Cache the outward normal on the evaluation interval | That interval is authorable to 5000 ms, where the normal would be 150 m stale at road speed - and its own tooltip promises it paces sampling only | The normal has its own fixed 250 ms cadence, independent of the authored interval |

Two further findings were latent crashes rather than feel problems.
`vector.Normalized()` on a zero horizontal vector during a pure vertical climb
would have produced a NaN impulse - and `0 * NaN = NaN`, so a zero coefficient
does not rescue it - which permanently poisons a rigid body; the code now scales
by the reciprocal length inside a guarded branch and never calls `Normalized()`.
And an unclamped direction blend can go negative, which flips the impulse into
**thrust that accelerates a fleeing vehicle**; it is clamped at zero.

**Verified live.** Compile gate clean, then a dedicated-server run with all
three vehicles parked 50 m outside:

```text
RV_VEHICLE_IMPAIRMENT event=ready tickMs=250 window=0..100 dragCoefficient=4
  maximumDeceleration=8 exponent=0.5 inboundScale=0.5
RV_VEHICLE_IMPAIRMENT event=ready_climb resistClimb=1 maximumClimbDeceleration=2.5
  filterSeconds=1.5 directionTracking=1
RV_VEHICLE_IMPAIRMENT event=strength strength=0.707107 outsideMetres=50
RV_VEHICLE_IMPAIRMENT event=outward outward=<1,0,0>
```

- **Non-linearity is live and exact.** 50 m of a 100 m ramp is linear 0.5, and
  the reported strength is `0.707107` = sqrt(0.5) to six places.
- **The direction sign is confirmed empirically, not just algebraically.** All
  three vehicles sit east of a boundary at `x = 120` and all three resolve
  `outward = <1,0,0>`, including the boat in open water. Outward is +X, which is
  what full strength is measured against.
- Zero script errors.

### What this run did NOT test

Force was not exercised: the vehicles were parked, so `lastDeceleration=0` and
`directionScale` stayed at its initial 1 (with no velocity there is no alignment
to measure). Driving, climbing and turning around are all still user-side.

### Known feel consequence, deliberate

The exponent and the ceiling compound. A car making ~3 m/s^2 stalls where
`8 * strength = 3`, i.e. strength 0.375 - which a linear ramp puts 37 m out but
the 0.5 exponent puts about **14 m** out. Everything past that is uniformly
immobile, so the graded ramp survives only in the first seventh of the window.
That is "the effect should start earlier" taken at face value; raising the
exponent toward 1 or lowering Maximum Deceleration trades it back.

## Results, 2026-09-22 (vehicle effects merge)

Impairment, damage and feedback were merged into one rule,
`RV_RuleVehicleEffectsComponent`, sharing one evaluation interval, one
percentage window and one strength curve. The `RV_VEHICLE_IMPAIRMENT` and
`RV_VEHICLE_DAMAGE` log prefixes were replaced by `RV_VEHICLE_EFFECTS`; the
verbatim log blocks in the earlier sections below are preserved as the record of
those runs and use the old prefixes.

`RV_GeometryTestSuite` passed 388/0 after the merge, which includes new coverage
for the impairment mappings that previously had none: `ShapeStrength`,
`ResolveDirectionScale` and `ResolveAxisDeceleration`.

**Verified live** on an unattended dedicated-server run with the three stock
vehicles parked 50 m outside, against the world's own authored tuning:

```text
RV_VEHICLE_EFFECTS event=ready lane=shared tickMs=250 window=5..100 exponent=1
  impairment=1 damage=0 feedback=1
RV_VEHICLE_EFFECTS event=ready_impairment dragCoefficient=3 maximumDeceleration=7
  resistClimb=1 maximumClimbDeceleration=3 inboundScale=0.333
  filterSeconds=1.5 directionTracking=1
RV_VEHICLE_EFFECTS event=feedback_spawned vehicleName=VDT_Car strength=0.5
RV_VEHICLE_EFFECTS event=strength vehicleName=VDT_Boat strength=0.473684
  outsideMetres=50 percentage=50 appliedDps=-1
RV_VEHICLE_EFFECTS event=outward outward=<1,0,0>
```

- **The shared window is genuinely shared, and the arithmetic proves it.** The
  world authors `5..100`, so 50% position must map to `(50-5)/95 = 0.473684`.
  The boat sits at exactly 50 m and reports `0.473684`.
- **Feedback no longer needs damage.** `damage=0` on the ready line, yet all
  three vehicles spawn feedback anchors. Under the pre-merge code, disabling
  damage silently disabled the visual and audio cue as well; that coupling is
  what the separate toggle removes.
- **`appliedDps=-1`** is the damage-off sentinel on the per-vehicle line, so one
  log line now covers all three effects without ambiguity.
- One census, one pass, three vehicles, zero script errors.

The `lane=shared` field above was dropped immediately afterwards when the
non-membership fallback was removed; membership is now the only lane, so there
is nothing left to distinguish.

Still open, unchanged by the merge: how it feels to drive, the air case with the
helicopter actually flying, and peer agreement with a real connected client.

## Results, 2026-09-22 (rule integration, unattended dedicated-server run)

The mechanism moved out of this addon and into RainbowVeil as
`RV_RuleVehicleImpairmentComponent`. This world was rebuilt around the real zone
configurator, and the per-vehicle test components were removed entirely: the
three vehicles are now **stock prefabs** with nothing added to them.

Compile gate passed clean, and the gate was re-verified as non-vacuous by
injecting an undefined-function call into the new rule and confirming it was
reported (`RV_RuleVehicleImpairmentComponent.c,564: Undefined function`) before
reverting.

**The zone compiles and the rule starts with its authored values.**

```text
RV_PLAY_ZONE event=ready shape=RV_ZonePolygon(vertices=4) snapshot=1
RV_VEHICLE_IMPAIRMENT event=ready tickMs=250 startPercentage=0 endPercentage=100
  dragCoefficient=4 maximumDeceleration=8 resistClimb=1
```

**The ramp is exactly 100 m and the mapping is exact.** With one vehicle parked
50 m past the boundary:

```text
RV_VEHICLE_IMPAIRMENT event=strength strength=0.500013 outsideMetres=50.0013
```

**Discovery reaches all three categories with zero per-prefab authoring.** With
the car, helicopter and boat each parked 50 m outside, all three were discovered
and reported strength in the same pass, on three distinct entity IDs:

| Vehicle | Reported strength | Metres outside |
| --- | --- | --- |
| stock M151A2 | `0.5` | `50` |
| stock UH1H | `0.499949` | `49.9949` |
| test boat | `0.500012` | `50.0012` |

This is the direct answer to whether the effect needs components on every
vehicle: it does not. None of these three prefabs was modified.

`lastDeceleration=0` on every line, correctly — the vehicles were parked, and
the rule applies nothing below its minimum speed.

Zero script errors across the run.

### What this run did NOT test

Identical to the 2026-09-21 list below: **driving feel**, **air** and **peer
agreement** all still need a human. Nothing moved in this run, so it measured
discovery and the strength mapping, not force.

One new caveat of its own: the strength-scaled ceiling changed the force curve
relative to the 2026-09-21 numbers. Previously the maximum deceleration was not
scaled by strength, so at coefficient 4 the effect saturated at the ceiling
almost immediately and the percentage window barely read as a ramp. The measured
1:1.97 strength ratio below was taken at coefficient 0.033, where the ceiling did
not bind; it does not carry over to the shipped defaults and needs re-measuring
if the exact curve matters.

### Environment note

Another session held UDP 2001 with its own dedicated server for the whole
session. The recorded runs used a copy of the server config on port 2101 rather
than killing it. Two dead ends worth not repeating: `-bindPort` is ignored on the
command line in build 1.8.0.13 (it is a config field only), and the dedicated
server could not resolve the new mission conf by GUID because it keeps its own
resource database — passing the world by path with `-server` alongside `-config`
works and is what these runs did.

## Results, 2026-09-21 (unattended dedicated-server run)

Run on `ArmaReforgerServerDiag.exe`, world `VDT_VehicleDragTest`, six kicks of
20 m/s delta-v per vehicle, drag sampled at 4 Hz. Compile gate passed clean
first — and the gate itself was verified by injecting a syntax error and
confirming it was caught, because the MCP validator reports "clean" on broken
code when the project's dependency closure is not mounted.

**The drag works, and strength scales it.** Coast-down after the first kick,
speed in m/s:

| T+ (s) | control | strength 0.5 | strength 1.0 |
| --- | --- | --- | --- |
| 0.25 | 17.96 | 17.91 | 17.85 |
| 1.00 | 12.45 | 12.25 | 12.05 |
| 2.00 | 5.42 | 5.09 | 4.77 |

Deficit against the control at T+2.00 is 0.33 m/s at strength 0.5 and 0.65 m/s
at strength 1.0 — a ratio of 1:1.97 against an intended 1:2.

**Water works.** The boats settle from the y=2 spawn and bob around y = -0.3,
so they are floating, not beached. The dragged boat carried 0.39 m/s less
residual speed than the control at every one of five re-kicks (21.07 against
21.46), and reached 7.30 m/s against the control's 8.87 at T+2.00. One rigid-body
call path does reach a hull driven by native buoyancy thrust.

**`SetLinearFactor` is a no-op on a vehicle root body.** Driven
to an extreme `<0.1, 1, 0.1>`, a 20 m/s kick still produced exactly 20.00 m/s,
and the coast-down was identical to the control at every sample to two decimal
places (17.97/16.12/14.26/12.45/10.66/8.89/7.15/5.42 against
17.96/16.12/14.26/12.45/10.66/8.89/7.15/5.42). Neither applied impulses nor
integration are scaled. The second candidate is dead; the impulse is the only
surviving mechanism.

Also confirmed: the world and all eight vehicles load with zero VDT-owned script
errors, and the per-instance layer overrides bind — `car-linearfactor` reported
its authored factor while every other vehicle held `<1,1,1>`, which is the
direct proof that reusing the prefab's component GUID was the correct fix.

### What this run did NOT test

**Air.** The helicopter never flew. It scraped along the ground and stopped in
about 1.25 s, so drag in the air is untested — the numbers it produced measure ground
friction, not airspeed.

**Peer agreement.** Single peer, so this is untested. The residual metric
also needs the kicks disabled before it can be read: an instantaneous 20 m/s
delta-v is a genuine velocity step, and the trapezoidal predictor correctly
reports it as a residual. This run peaked at 0.331 with six samples over the
0.25 threshold on the server alone, which is the harness, not a correction pop.

**Driving feel.** No driver. The drag was measured against rolling resistance on
a coasting vehicle, not against engine power on a driven one, so the
qualitative question — does it read as an engine bogging down — is still open.
That one needs a person in the seat.
