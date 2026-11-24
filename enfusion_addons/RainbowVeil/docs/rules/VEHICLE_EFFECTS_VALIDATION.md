# Vehicle effects: measured record

[Vehicle effects](VEHICLE_EFFECTS.md) is the rule. This page is the record of
how its impairment mechanism was chosen and what each unattended run measured.
The fixture is
[RV_VehicleEffectsTest](../../Worlds/Testing/RV_VehicleEffectsTest/README.md).

The runs below were made on the Vehicle Drag Test concept addon, whose world
became that fixture on 2026-09-23 when the addon was removed. The `VDT_*`
entity names, the `VDT_Drag*` wrapper prefabs and the
`VDT_VehicleDragComponent`, `VDT_LinearFactorComponent`, `VDT_KickComponent`,
`VDT_StrengthSweepComponent` and `VDT_DragTelemetryComponent` scripts they
mention were deleted with it; Git history up to that commit still holds them.
The text is kept as written, so it reads as the record of those runs rather
than as a description of the current world. The boat lane went with the
addon: RainbowVeil does not depend on the Motorboat workshop mod that supplied
the hull, so the fixture carries the car and the helicopter, and the water
results below stand as measured.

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
helicopter bases declare none of their own, and the Motorboat mod's hull carries
the identical component GUID. The boat turns out to be a wheeled car floated and
pushed by `SCR_VehicleBuoyancyComponent`; the helicopter is the odd one out.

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
observed live. See the [physics guide](https://github.com/ShelbyJenkins/milslop/blob/9c357a4b7d69d9967b8a9d81fd7f901cb7c64a29/enfusion_addons/LocalizedLowGravity/docs/physics.md) and
[LLG-11](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/LocalizedLowGravity/docs/validation.md#llg-11-authored-body-physics-step). The same rule appears independently in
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
| stock Motorboat | `0.500012` | `50.0012` |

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
at strength 1.0 — a ratio of 1:1.97 against an intended 1:2. VDT-02 passes.

**Water works.** The boats settle from the y=2 spawn and bob around y = -0.3,
so they are floating, not beached. The dragged boat carried 0.39 m/s less
residual speed than the control at every one of five re-kicks (21.07 against
21.46), and reached 7.30 m/s against the control's 8.87 at T+2.00. One rigid-body
call path does reach a hull driven by native buoyancy thrust.

**`SetLinearFactor` is a no-op on a vehicle root body — VDT-06 fails.** Driven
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
about 1.25 s, so VDT-05 is untouched — the numbers it produced measure ground
friction, not airspeed.

**Peer agreement.** Single peer, so VDT-03 is untouched. The residual metric
also needs the kicks disabled before it can be read: an instantaneous 20 m/s
delta-v is a genuine velocity step, and the trapezoidal predictor correctly
reports it as a residual. This run peaked at 0.331 with six samples over the
0.25 threshold on the server alone, which is the harness, not a correction pop.

**Driving feel.** No driver. The drag was measured against rolling resistance on
a coasting vehicle, not against engine power on a driven one, so VDT-01's
qualitative question — does it read as an engine bogging down — is still open.
That one needs a person in the seat.

## The scene

`Worlds/Testing/VDT_VehicleDragTest` is a `SubScene` of `MpTest_Basic`, matching
the low-gravity harness. Flat and featureless is the point: no terrain gradient,
no water, nothing that could be mistaken for the effect under test.

The terrain is a 256 m square and the world carries an ocean —
`MpTest.ent` declares `OceanMaterial` and `OceanSimulation` — so the island is
surrounded by open water. That is why the rope harness had to build a static
runout from x=250 out to x=1050: past the terrain edge there is sea, not ground.

`VDT_DriveRunout` is the same trick, copied from that harness. Without it a
12-second drive leaves the terrain and the resulting free-fall produces a large
centre-of-mass residual on every peer, reading exactly like the correction-pop
signature VDT-03 exists to detect.

The water is what makes the third vehicle category testable in the same scene.

The scene now holds one vehicle of each type — `VDT_Car`, `VDT_Heli` and
`VDT_Boat` — each configured by hand in the World Editor. The control/half/full
variants below existed for the unattended measurement run recorded above and
have been removed.

The car is the M151A2 the rope harness used, so residual numbers are directly
comparable with the low-gravity runs. The helicopter is deliberately the UH1H
rather than the Mi8: at 2365 kg it has the thinner thrust margin, so if a given
coefficient is going to be dangerous in the air it will show there first.

## VDT-01: does drag read as power loss

Drive `VDT_Car_DragFull` and `VDT_Car_Control` over the same stretch. The
question is qualitative and it is the one that decides the mechanism: does the
drag read as an engine bogging down, or does it read as sticky and wrong?

Pass: reduced top speed and lazier acceleration, with steering, braking and
contact behaviour unchanged. Fail: the car feels like it is being pulled, fights
the wheel, or the effect is imperceptible at `k = 0.033` and a 1 m/s² cap.

`k` is set so the cap is a ceiling rather than the operating point. Deceleration
is `k * strength * speed`, so the cap binds above `cap / (k * strength)` — at
`k = 0.033` that is about 30 m/s at full strength, i.e. only at the top of the
speed range. The earlier value of 0.35 put that crossover at 2.86 m/s, which
would have made every speed above walking pace decelerate identically and turned
the mechanism into a constant-force handbrake.

`[VDT-DRAG]` reports applications, last applied acceleration and speed once per
second on each peer. Note the ceiling is invisible at rest and only bites with
speed, which suits a boundary mechanic but means a stationary driver feels
nothing.

## VDT-02: strength linearity

Compare `VDT_Car_DragHalf` against `VDT_Car_DragFull` at the same throttle over
the same distance. Terminal speed should differ in a way that tracks strength
monotonically. This is what makes the mechanism drivable from the RainbowVeil
0..1 rather than a switch.

Watch for the cap masking the difference: if both vehicles are clamped at the
deceleration ceiling, strength stops mattering and the two read identically.
That is an artefact of the parameter pair, not a property of the mechanism — at
`k = 0.033` the half-strength car should not reach the cap at all. If the two
read identically anyway, lower the coefficient before concluding strength does
not scale.

## VDT-03: peer agreement

The reason the mechanism could fail for reasons unrelated to feel. Run a host
and a real connected client, drive from the client, and compare `[VDT-RESIDUAL]`
on both peers.

The residual is the low-gravity harness's metric, reused unchanged: measured
centre-of-mass movement against a trapezoidal velocity prediction over elapsed
world time, with samples 0.25 s or further apart discarded. It is an estimate,
not an engine reconciliation notification, and a small residual does not prove
visual smoothness.

Pass: client and server peak residuals stay in the same range. Fail: the client
peaks near 1 m while the server stays near 0.1 m, which is the correction-pop
signature the rope harness recorded under load.

The rope case failed here, but under a load that does not resemble this one: an
off-centre tether saturating at 9,432 N on the same jeep, with extensions of
19–22 m against a 13 m rest length. This drag is centred, velocity-opposing and
capped near 1 m/s², roughly an eighth of that. The empty-vehicle probe with
centre impulses did not reproduce the snap at all. So the expectation is that
this passes where the rope failed — and if it does not, that is the finding.

## VDT-04: application phase

`VDT_VehicleDragComponent` exposes SIMULATE, FIXEDFRAME and FRAME because the
low-gravity force-timing probe found the phase mattered. Run the same case in
each and compare residuals and felt smoothness. The control run records 720
native simulation callbacks per 12-second drive, so SIMULATE is 60 Hz.

Cancelling several physics steps with one larger impulse can produce an
alternating velocity even when the average acceleration is correct. That points
at the LOW application rate, not the per-frame phase: the per-application
velocity step is cap * interval, so the 5 Hz default gives a 0.2 m/s jump five
times a second at a 1 m/s^2 cap, against 0.017 m/s at 60 Hz. `m_iApplicationsPerSecond`
is clamped to 1..60 independently of frame rate, so 5 Hz is always the coarsest
step and the strongest snap candidate. Run `m_iApplicationsPerSecond` 5 against
60 at a fixed phase, then vary the phase separately.

## VDT-05: air

Drive `VDT_Heli_DragFull` and compare with `VDT_Heli_Control`. Two things are
being checked at once: whether the drag is felt in the air at all, and whether
horizontal-only opposition is the right default.

`m_bHorizontalOnly` is on by default because linear opposition to full velocity
also opposes vertical motion, which slows a helicopter's descent rather than
only its airspeed — an impairment that makes the aircraft safer is the wrong
outcome. Turn it off deliberately to confirm that reasoning rather than assuming
it.

Helicopters were explicitly unaccepted in the low-gravity work, so there is no
prior result to lean on here.

## VDT-06: linear factor characterisation

`VDT_Car_LinearFactor` writes `Vector(0.6, 1, 0.6)` at full strength. Three
questions, none answerable from the corpus:

1. Is the factor world space or body space? The header does not say and the one
   shipped call passes `vector.Zero`, which is frame-agnostic. `X == Z` keeps
   the response heading-independent either way, which is why it is written that
   way.
2. Does a driven vehicle's motion route through the root body's scaled
   integrator at all? The vehicle simulation runs in native systems whose
   exposed API never touches `Physics`, so it may simply have no effect.
3. It scales contact and friction impulses too. Drive into a kerb and watch
   contact behaviour, not only top speed — penetration resolution and grip may
   degrade as jitter or sinking into geometry alongside the intended effect.

Y stays at 1. Y is vertical in Enfusion and the factor scales gravity with
everything else, so anything below 1 there changes effective weight.

## VDT-07: water

`VDT_Boat_Control` and `VDT_Boat_DragFull` sit off the southern shore at z=-20,
clear of the runout plane's footprint. The boat is the Motorboat mod's
`Motorboat_Base` (`{05AFCA5557AA844F}`).

This is the case that decides whether "one code path for every vehicle" is
actually true. The boat is a wheeled simulation with a hull floated and pushed
by `SCR_VehicleBuoyancyComponent`, so its thrust comes from a native component
whose attributes have no script accessors at all. The drag acts on the root
rigid body, downstream of whatever produces that thrust, so it should apply —
but "should" is the reason the case exists.

Pass: the boat decelerates like the car did, and `[VDT-DRAG]` shows applications
accumulating. Fail: applications accumulate but speed is unaffected, which would
mean buoyancy thrust is re-establishing velocity faster than the capped impulse
removes it, and the 1 m/s² ceiling is simply too low for a hull.

The y=2 spawn height is deliberate — a buoyant hull settles down onto the
surface, and the exact sea level is the one number here not read from a file.
Confirm both boats are floating, not sunk or beached, before reading anything
else.

## Not covered

Occupied-vehicle behaviour beyond VDT-01 and VDT-03, latency, join-in-progress,
ownership handoff mid-effect, and interaction with a vehicle that is already
damaged are all open.

## Before any of this runs

The addon has never been opened in Workbench. Prefab, world and component GUIDs
were authored by hand, so the first Workbench pass has to register the resources
and confirm nothing collides. Compile the scripts before the first Play session;
a hand-authored component GUID that Workbench rejects will present as a missing
component rather than as a file error.
