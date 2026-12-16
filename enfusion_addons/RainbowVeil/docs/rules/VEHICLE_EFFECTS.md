# Vehicle effects

[Rules module](README.md)

- **Class:** `RV_RuleVehicleEffectsComponent`
- **Authority:** server, with impairment also predicted by the driver

Vehicle effects share one percentage window and strength curve. Each has
its own switch under the vehicle effects master switch.

| Effect | What it does | Destroys the vehicle? |
| --- | --- | --- |
| **Impairment** | Mass-independent motion resistance | No |
| **Damage** | TRUE damage-over-time on the default hit zone | Yes |
| **Feedback** | A replicated blue/teal corona and a positional static bed | No |

## Shared percentage window and its shape

```text
linear   = clamp((percentage - start) / (end - start), 0, 1)
strength = linear ^ exponent
```

An exponent of `1` produces a linear ramp. Smaller positive values bring
all three effects in earlier. At `0.5`, a quarter of the way through the
window gives half strength. Higher exponents delay the effects.

## Impairment

Zone validation rejects impairment alongside [soft contact](../PRESENTATION.md#soft-contact)
because drag and climb resistance would oppose the wall's shove and lift.
Root-body impulses work across vehicle types and apply with the engine off.

### Deceleration

```text
horizontal    = (vx, 0, vz)
climb         = vy

aHorizontal   = min(coefficient * strength * direction * |horizontal|,
                    maximum * strength * direction,
                    |horizontal| / dt)

aClimb        = min(coefficient * strength * direction * filteredClimb,
                    maximumClimb * strength * direction,
                    filteredClimb / dt,
                    climb / dt)

impulse       = mass * dt * ( -horizontal/|horizontal| * aHorizontal
                              + (0,-1,0) * aClimb )
```

Separate limits keep airspeed from reducing climb resistance. Both limits
scale with strength. The speed clamps prevent the impulse from reversing
horizontal motion or pushing a climbing vehicle into descent.

The climb filter has a 1.5 s time constant. It reduces the response to
suspension travel and waves while retaining sustained climb. Only positive
vertical velocity can trigger that force. Changing drivers resets the filter
and the directional scale.

### Directional strength

```text
alignment = dot(normalize(horizontal velocity), outwardNormal)   // -1 .. +1
direction = inboundScale + (1 - inboundScale) * (alignment/2 + 0.5)
```

Outward travel receives full resistance. Inward travel receives the authored
inbound scale, and tangential travel falls halfway between them. The scale
applies to both axes and changes by at most two units per second to smooth
abrupt normal changes near concave corners.

Each physics step samples the outward normal at the same position as the
strength. An undefined normal gives full resistance. An inbound scale of
`1` skips the four extra distance evaluations.

## Damage

This is the vehicle analogue of [bleed](BLEED.md), but it uses the native
hit-zone damage-over-time path rather than `SCR_BleedingDamageEffect`. Vehicle
damage managers derive from `SCR_DamageManagerComponent`, not the
character-only extended damage manager that owns damage effects.

Resolve `SCR_DamageManagerComponent` directly from the drivable root and use
`GetDefaultHitZone()` as the authored global vehicle health collector. Do not
hard-code `Engine`, `Gearbox`, wheel, or rotor names, and do not distribute the
effect across physical hit zones — applying it to every physical hit zone can
crash the engine.

Set one `EDamageType.TRUE` DOT on the default hit zone. `TRUE` ignores
per-vehicle damage multipliers, reductions, and thresholds, giving the effect a
consistent authored fractional rate across vehicle types.

```enforce
float zoneDPS = vehicleHealth.GetMaxHealth()
	* maximumDamageFractionPerSecond
	* strength;
float appliedDPS = Math.Max(zoneDPS, baselineTrueDPS);

vehicleHealth.SetDamageOverTime(EDamageType.TRUE, appliedDPS);
```

At full strength, a fresh vehicle's nominal time to destruction is
`1 / maximumDamageFractionPerSecond` seconds. For example, `0.05` means about
20 seconds. At half strength it means about 40 seconds. Do not use `SetHealth()`
for the periodic effect: it bypasses the normal damage flow and has no
instigator.

### The baseline contract

The effect snapshots the default hit zone's existing `TRUE` DPS, preserves it as
a floor, observes external changes while active, and restores the latest
baseline on cleanup. `HitZone.SetDamageOverTime()` owns one rate per damage type
on a hit zone; blindly setting zero would also clear another system's `TRUE`
DOT. Existing `FIRE` DOT is a different damage type and remains untouched.

The baseline and zone rates are not added. Because the native API exposes one
shared `TRUE` DPS value rather than separate effect instances, the larger rate
wins:

```text
appliedDPS = max(baselineTrueDPS, zoneDPS)
```

A missing or destroyed damage manager or proxy hit zone only disables damage.
When a vehicle changes damage contracts, the rule restores the previous hit
zone's baseline before using the new one.

Cleanup stops the zone DOT but never repairs health already lost.

### Attribution limitation

`SetDamageOverTime()` accepts a damage type and DPS but no `Instigator`, so this
path cannot explicitly credit the zone for eventual destruction. If exact
scoring attribution is required, use a separate
`SCR_DamageContext`/`HandleDamage()` design and accept ordinary damage callbacks
every tick.

## Feedback

Feedback works for every vehicle the rule accepts without modifying individual
vehicle prefabs, and **no longer requires the damage effect**. The server spawns
one `RV_VehicleDamageFeedbackAnchor` prefab as a vehicle child when the vehicle
first gains positive strength. Its `RplComponent` carries entity existence,
parenting and the presentation state to clients and late joiners: the current
normalized strength, the selected effects, the corona sheet's footprint and
its offset below the anchor, the anchor's position on the vehicle and the
random birth-rate ceiling. Everything a peer needs to present the effect
arrives in that one transaction, so no peer reads the vehicle itself.

`RV_VehicleDamageFeedbackComponent` creates a local corona and positional audio
on graphical peers. `System.IsConsoleApp()` prevents dedicated servers from
creating either output, and `SCR_SoundManagerModule` is not present in
console-app runtimes. The effect is spawned with an identity local transform
beneath the vehicle-parented anchor and uses the parent as its velocity source,
so it remains attached while the vehicle moves.

### Why the corona is particles and not an emissive vehicle

The effect is St Elmo's fire: the whole vehicle glows blue/teal. It is *not*
implemented by making the vehicle's own surface emissive, because Enfusion
offers no way to do that for one entity. `MaterialParamsComponent`, the engine's
instance-parameter component, exposes no script methods at all, and
`Material.SetParam` mutates the shared material asset - lighting up one jeep
would light up every jeep on the map. `MaterialOverride` and
`OverrideMeshObjectMaterialRequest` are Workbench Net API structs, not gameplay.

What works instead is additive sprites born beneath the vehicle, plus the
particle effect's own dynamic light. That survives any vehicle because
`ShapeType` is authored-only while `EmitterParam.SHAPE_SIZE` is runtime-settable:
the rule measures the vehicle's bounds once, replicates the footprint with the
strength, and each graphical peer rewrites every sheet emitter's box to it.
`EMITOFFSET` is not a lever. It accepts and stores a value without moving the
emission volume, so position is never written into the emitters. The sheet's
effect entity is spawned on the anchor at the replicated offset down to the
tyre line.

### Why the corona is a sheet under the vehicle and not a shell

Emission is one flat sheet on the underside, not a shell around the body.
Enfusion offers no surface, silhouette or mesh-bound emission: the shape enum
is Box, Point, Sphere and Ellipse, all solid regions, and none of the protos on
`Particles` accepts a mesh, collider, vertex list or point set. A shell composed
from six face slabs follows the bounding box rather than the hull, so its flanks
stand off anything that is not a brick, and half its births land on faces
nobody looks at. One sheet at the tyre line, with collisions on, lets the
sprites rise and break against the real undercarriage.

The sheet is a near-degenerate Box, a shipped idiom rather than an invention:
`Particles/Blasts/Blast_big_default.ptc` authors `ShapeSize 3 0 3`, and 238 Box
emitters ship that way. Its authored thickness is kept; only its X and Z are
refitted, to the vehicle's footprint. `SHAPE_SIZE` reads and writes half-extents
while the `.ptc` authors full extents, which is why the fit halves. An emitter
that authors no footprint at all is the light and is left alone.

Particle **colour is not runtime addressable**, so the teal is baked into the
effect rather than tinted from script. Sprite size is runtime-settable but
deliberately not driven: it is authored in the `.ptc` and tuned in the Particle
Editor, and nothing else changes it. What rides strength is density and the
light's brightness. Density has two terms. The steady birth rate scales from its
authored value, from the prefab's minimum-density fraction at minimum positive
strength to the authored value at full strength. The random birth-rate term is
driven in absolute particles per second, from `1` at minimum positive strength
up to the configurator's **Maximum Random Birth Rate** at full strength, and
only on emitters that author a random term at all: an emitter authored without
one is the light or a steady sheet, and giving it random births would make it
spit sprites it was never meant to have. The authored effect carries its density
in the random term, which is why the ceiling, not the steady rate, is the
control that visibly thickens the sheet. Every write is an absolute `SetParam`
derived from the authored value or the replicated ceiling, never a `MultParam`:
the effect is long-lived and re-parameterized on every strength change, so a
compounding multiplier would run away.

The rule quantizes normalized strength into ten presentation stages and updates
the anchor when that stage changes. At minimum positive strength the corona runs
at `35%` of its authored steady birth rate, a random term of `1` and `25%` of
its authored light brightness; at full strength the steady rate and the light
play as authored and the random term sits at the ceiling.

One effect ships. **Corona Particle**,
`{6A1F3C4D5E7B8911}Particles/RainbowVeil/RV_VehicleCorona.ptc`, is the sheet at
the tyre line: a dense layer of small short-lived sprites on the underside, plus
the light. A different look is a different `.ptc` selected in the zone
configurator. A second slot, **Engine Particle**, plays an optional effect on
the anchor itself, the vehicle's Engine sound point, at its authored size; it is
empty by default, and only the sheet is ever refitted.

They share `Particles/_Materials/RV_CoronaGlow.emat`, an additive
(`Additive_AlphaModulate`) emissive sprite over the base game's `Glow_01_BCA`
texture, so overlapping particles build brightness instead of flattening.

The dynamic light is carried by the `.ptc` itself, not a separate `LightEntity`:
an emitter with `EnableLight 1` and `BirthRate 0` is the base game's own idiom
(see `Particles/Enviroment/electrical_short_small.ptc`). Its `LightIntensityMast`
curve runs over a short `EmittingTime` and loops, which is where the flicker
comes from - each variant flickers differently.

Audio is a **sustained shortwave-static bed**, not a repeated impact cue. The
anchor prefab carries a `SoundComponent` pointing at
`Sounds/VehicleEffects/RV_VehicleStatic.acp`, a hand-authored looping project
over a NASA Stardust/Tempel 1 dust-impact recording with its silences cut out,
crossfaded at its loop seam so it sustains without a gap or a click.

Its loudness is **baked into eleven stage events**, `RV_VEHICLE_STATIC_1`
through `RV_VEHICLE_STATIC_11`, which differ only in `volume_dB` from `-21` to
`+9`. The component picks the stage matching the current strength, starts it,
and fades the outgoing stage out underneath it.

That shape is forced by the engine, not chosen for convenience. Loudness lives
in the `.acp`: `SCR_AudioSourceConfiguration` has no volume field,
`SCR_AudioSource` exposes only `SetSignalValue`, and a signal binds only if the
target project declares an input of that exact name. `SndBaseModule.SetVolume`
exists and compiles, but was **tested in-engine across all three
handle-ownership lanes and does nothing** — under both a linear and a decibel
reading of its argument. The remaining live route, a `.sig` signal feeding the
shader's `con:1` amplitude port, carries a `compiled` block that only the
Workbench signal editor can generate. Baked stages are what is left.

The previous cue was the base-game car-crash `SOUND_VEHICLE_IMPACT_TOP` with
`CollisionDM` swept from `10000` to `25000`. That is worth recording as a
cautionary measurement: the project's `Vehicles_Crashes_MomentumToVolume.sig`
maps that range onto roughly **0.97 dB**, and the same signal divides its input
by a live amplitude reading of the impact bus, so retriggering at 4 Hz pushed it
further down. The cue never audibly scaled. The replacement delivers 30 dB.

**Sound Volume** now caps how far up the ladder the bed may climb rather than
attenuating a voice: `1` allows the loudest authored stage, `0.5` tops out
halfway, `0` never sounds. Because `BaseSoundComponent` cannot be repointed at a
different project at runtime, the project is a property of the feedback prefab.
Swapping beds means authoring a variant prefab and selecting it with the
configurator's feedback-prefab field; the configurator carries only the **event
name prefix**, which must match the project's `<prefix>N` events.

Audio and particles loop locally. The server replicates changes in strength,
effect, footprint, anchor position and random birth-rate ceiling at the
vehicle effects interval.

### Universal attachment position

The anchor is placed automatically for every vehicle, then the configured local
offset is added. It sits on the vehicle's authored **Engine sound point**. Every
base-game vehicle family declares one on its vehicle sound component, and it is
where the game plays the vehicle's own engine audio from, so the static bed
comes from the same place the engine noise does. Script has no
getter for it, so it is read from the prefab data: the vehicle sound component's
sound-point list, entry named Engine, its Offset. A vehicle that authors none
falls back to the tyre line described next, which is where every vehicle was
anchored before the engine point.

The corona sheet does not sit on the anchor. It hangs below it at the tyre line:
horizontally the centre of the vehicle's model bounds, vertically the bottom of
the vehicle's collision geometry, the tyres on a car and the skids on a
helicopter. Reforger vehicle origins sit on the ground-contact plane, so on an
upright vehicle this point is within a few centimetres of the origin; the
colliders are read rather than the bounds because they reach the tyres while the
chassis bounds stop a little above them. The vector from the anchor down to that
point is replicated with the presentation state, and each peer moves the sheet's
effect entity to it.

The collider bottom is read from the world-space collider boxes and expressed
as a height below the vehicle's origin, because the engine exposes collider
bounds in world space or in internal physics space, never in entity space. That
reading is exact only while the vehicle is level: pitched or rolled, the lowest
world corner sits below the underside, so the figure comes out low, and a
vehicle on its side reads its half-width.
Rather than gate on attitude, the rule re-resolves the tyre line on every
effects tick and moves the sheet when it has changed, so a tilted vehicle
carries its sheet a little below the tyre line while tilted and recovers when it
levels. A vehicle whose physics was not ready when it entered the zone gets the
sheet at `85%` of its bounds height for that one tick and drops it onto the
colliders on the next. The engine point is authored data and is read once.

The offset's X/Y/Z axes are the vehicle's local axes, so it rotates and moves
with the vehicle and applies consistently to the entire supported vehicle set.
If bounds are unavailable or degenerate, the tyre line falls back to the vehicle
origin plus the same offset. This provides zero-authoring support for cars,
trucks, armor, boats, helicopters, and aircraft.

The anchor position and the sheet offset are replicated with the presentation
state and applied on every peer, the dedicated server included, rather than
trusting the engine to carry a child's transform change. The static bed plays
from the anchor, the sheet is parented to it at the offset, and an optional
engine effect is parented to it with no offset, so one replicated anchor
positions everything.

The corona's two minimum-strength scales, the stage count and the crossfade
length remain authored on the feedback prefab, alongside the `SoundComponent`
that names the audio project. The two selected particles, the random birth-rate
ceiling, the event-name prefix and the volume cap are copied from the zone
configurator and replicated to each anchor.

On re-entry, zero strength, destruction, deletion, or component teardown, stop
emission, fade out the anchor-owned static bed, and delete the feedback anchor. Do not use `SCR_FlammableHitZone.SetFireState()` merely for
feedback: native vehicle fire can add smoke, occupant damage, fuel consumption,
secondary fire damage, and destruction behavior beyond this rule's authored
`TRUE` DPS.

## Discovery and cleanup

The server uses `RV_ZoneMembershipComponent` to find drivable roots once per
second. At the authored interval (minimum `100 ms`) it updates damage and
feedback and selects vehicles for impairment. This includes parked vehicles.
Newly spawned vehicles can wait one census interval for discovery.

The server and driver evaluate impairment every physics step from the
current physics pose and velocity. A client applies drag only while it
owns the vehicle, including the interval between leaving the seat and
transferring ownership.

At 30 mph in `RV_VehicleEffectsTest` with drag alone, both peers applied
drag for 445 physics steps. The largest position correction on the driver's
machine fell from 1.67 m to 0.32 m with prediction.

Leaving the effect window ends drag on the next physics step. The server's
next evaluation restores baseline damage and removes the feedback anchor.
Deleting the vehicle or changing zones also clears tracking.

## Configuration

`RV_ZoneRulesSettingsComponent`, categories **Vehicle Effects** and its three
sub-groups. Everything in the shared group applies to all three effects.

| Property | Default | Group | Notes |
| --- | --- | --- | --- |
| Enabled | off | Vehicle Effects | Master switch for all three effects |
| Evaluation interval | `250 ms` | Vehicle Effects | Server membership, damage and feedback, clamped to `100 ms` |
| Start / End percentage | `0` / `100` | Vehicle Effects | Exterior Outer Bounds window |
| Strength exponent | `0.5` | Vehicle Effects | Below 1 arrives earlier; 1 is linear |
| Enabled | on | Impairment | Non-damaging motion resistance |
| Drag coefficient | `4` | Impairment | Speed-proportional gain, both axes |
| Maximum deceleration | `8 m/s^2` | Impairment | Horizontal ceiling at full strength |
| Resist climb | on | Impairment | Descent is never opposed either way |
| Maximum climb deceleration | `2.5 m/s^2` | Impairment | Vertical ceiling at full strength |
| Inbound scale | `0.5` | Impairment | Strength while travelling back toward the play area |
| Enabled | off | Damage | Destroys vehicles; impairment does not |
| Maximum fraction per second | `0.05` | Damage | Of default hit-zone health, at full strength |
| Enabled | on | Feedback | Driven by shared strength, not by damage |
| Automatic bounds anchor | on | Feedback | Anchor on the Engine sound point; sheet at the collider bottom, re-resolved every tick |
| Feedback local offset | `0 0 0` | Feedback | Vehicle-local, applied after the anchor |
| Corona particle | `RV_VehicleCorona.ptc` | Feedback | The sheet at the tyre line; clear to disable it only |
| Engine particle | empty | Feedback | Optional effect on the anchor itself, as authored |
| Maximum random birth rate | `55` | Feedback | Random birth term at full strength; `1` at minimum |
| Sound event prefix | `RV_VEHICLE_STATIC_` | Feedback | Must match the `<prefix>N` events in the prefab's audio project |
| Sound volume | `1` | Feedback | Caps the stage ladder; zero never sounds |
| Feedback prefab | `RV_VehicleDamageFeedbackAnchor.et` | Feedback | Replicated presentation anchor |

The **Default** column is the script default, what a zone with no authored
value gets. `Prefabs/Authoring/RV_DefaultSettings.et`, which every zone and
matchup Settings child inherits, authors the tuning that was driven in on
`RV_VehicleEffectsTest` and differs from the script defaults in eight places:
the master switch is on, the window starts at `5%`, the exponent is `1`, the
drag coefficient is `3`, the maximum deceleration is `7 m/s^2`, the maximum
climb deceleration is `3 m/s^2`, the inbound scale is `0.333` and the sound
volume is `0.5`. Damage stays off. The Rules master on that prefab is off, so
none of it runs until a zone or matchup enables Rules.

The rule does not start when the master flag is off, when all three effect flags
are off, or when configuration is invalid. **Each effect is validated only when
it is switched on**, so a stale value in a disabled group cannot take down the
other two. It logs `event=invalid_configuration` when the end percentage is not
above the start, when the exponent is not positive, when impairment is enabled
with a zero coefficient or horizontal maximum — either of which would make it a
no-op that silently looks enabled — when damage is enabled with a fraction
outside `0..1`, or when feedback is enabled with a volume outside `0..1`.

Configuration is copied when the rule starts and after every accepted play-zone
provider revision. Editing the active component without publishing a new
provider revision still requires restarting the preview or game mode.

## Log markers

Run with `-logLevel debug` and enable **Debug Logging** on the runtime
`RV_RuleVehicleEffectsComponent` for detailed event markers. `event=ready` and
`event=startup_deferred` need only the log level; errors print by default.

All markers share the `RV_VEHICLE_EFFECTS` prefix.

- `event=ready` — startup, with the tick, window, exponent and which of the
  three effects are on. If a setting you changed is not reflected here, it did
  not take.
- `event=ready_impairment` / `event=ready_damage` — the resolved tuning for
  whichever effects are enabled.
- `event=strength` — per vehicle on each tenth of strength, with metres outside,
  percentage, last applied deceleration, direction scale, filtered climb rate,
  applied DPS (`-1` when damage is off) and snapshot serial.
- `event=outward` — once per vehicle when its outward normal first resolves, so
  authored geometry can be sanity-checked against the direction the rule
  believes is out.
- `event=feedback_spawned` / `event=feedback_spawn_failed` /
  `event=feedback_resource_unavailable`.
- `event=true_dot_write_begin` / `event=true_dot_write_complete` — bracketing
  each effective `SetDamageOverTime()` call.
- `event=cleared` — a tracked vehicle dropped, with the reason.
- `event=startup_deferred` — waiting on the provider, configuration or
  membership service.

## A reported runtime exception

A test drive into the boundary once produced a Virtual Machine Exception
described as an entity-not-found failure, with no matching stack recoverable
afterwards. The hardening below was written against that report rather than
against a located line, so preserve the complete exception, stack trace, and
adjacent `RV_VEHICLE_EFFECTS` lines if it recurs.

The rule does **not** remove a vehicle damage pool. It resolves the existing
`SCR_DamageManagerComponent`, asks it for `GetDefaultHitZone()`, and declines to
attach a damage contract if either is absent. The only native mutation is
setting and later restoring the default hit zone's `EDamageType.TRUE` DOT value.
A missing default hit zone therefore produces no boundary damage rather than
removing anything.

The previously higher-risk lifecycle window was destruction or deletion between
a server pass's validity checks and its later logging/cleanup. Runtime state
still holds native vehicle, damage-manager, and hit-zone references, but the
implemented hardening now:

1. captures the vehicle's `EntityID` when state is created and uses that cached
   ID for diagnostics rather than dereferencing the vehicle after damage;
2. emits `true_dot_write_begin` and `true_dot_write_complete` immediately around
   each effective `SetDamageOverTime()` call for focused reproduction;
3. discards the damage contract without hit-zone hierarchy traversal or DOT
   restoration when the damage manager is already destroyed or the vehicle is
   deleted; and
4. restores the baseline only for a live, unchanged manager whose current
   default hit zone is the captured authoritative hit zone.

## Validation requirements

**Shared.** The window and exponent affect all three effects. The evaluation
interval controls discovery passes, damage and feedback. Verify the master
and individual switches independently, including feedback with damage off.

**Impairment.** Confirm mass independence across a car, a helicopter and a boat;
that both ceilings scale with strength so the window reads as a ramp; that the
vertical bite no longer varies with airspeed; that a sustained climb is resisted
while bumps and wave motion are not — a boat being driven under is the specific
regression the filter exists to prevent; and that descent is never opposed.
Check direction against `event=outward`, including a concave outline where the
medial axis is crossed.

**Damage.** Test below Start, exactly at Start, at the midpoint, exactly at End,
and beyond Outer Bounds with a wheeled car, armored vehicle, and helicopter.
Verify health and damage-state replication, native smoke/audio/wreck
transitions, occupied and unoccupied vehicle behavior, multi-occupant
deduplication, re-entry cleanup, repair interaction, preservation of a
pre-existing `TRUE` DOT, and destruction attribution. Verify that a vehicle
with no damage manager is still impaired rather than dropped.

**Feedback.** Verify the anchor lands on each vehicle's Engine sound point and
the sheet on its collider bottom, that the sheet follows a vehicle that pitches
or rolls, that it is refitted to each vehicle's footprint, ten-stage intensity
scaling including the random birth-rate term, movement with the vehicle,
client/late-join visibility,
strength-selected static stages, dedicated-server particle/audio suppression,
no audio audit warnings, and complete anchor cleanup. The debug-level
`RV_VEHICLE_FEEDBACK event=particle_started` line reports the replicated
footprint and the shape read back from the effect after the fit, which catches
a half-extent convention change but not an inert write: the readback proves
storage only, so the fit is confirmed by eye, with a helicopter's sheet visibly
longer than a car's.

Logs report strength changes in ten-percentage-point increments rather than
every server pass.

The pure mappings — `ResolveStrength`, `ShapeStrength`, `ResolveDirectionScale`,
`ResolveAxisDeceleration`, `ResolveZoneDPS`, `ResolveAppliedDPS`,
`ResolveFeedbackPresentationStrength` and `ResolveFeedbackLocalAnchor` — are
covered by `RV_GeometryTestSuite`.

Research references: [Damage System][damage-system], [Car Modding's global
vehicle hit zone][car-modding], [`HitZone.SetDamageOverTime`][hit-zone-api],
[`SCR_VehicleHitZone` destruction behavior][vehicle-hit-zone-api], and
[`SCR_VehicleDamageManagerComponent`][vehicle-damage-manager-api].

[damage-system]: https://community.bistudio.com/wiki/Arma_Reforger%3ADamage_System
[car-modding]: https://community.bistudio.com/wiki/Arma_Reforger%3ACar_Modding
[hit-zone-api]: https://community.bistudio.com/wikidata/external-data/arma-reforger/ArmaReforgerScriptAPIPublic/interfaceHitZone.html
[vehicle-hit-zone-api]: https://community.bistudio.com/wikidata/external-data/arma-reforger/ArmaReforgerScriptAPIPublic/interfaceSCR__VehicleHitZone.html
[vehicle-damage-manager-api]: https://community.bistudio.com/wikidata/external-data/arma-reforger/ArmaReforgerScriptAPIPublic/interfaceSCR__VehicleDamageManagerComponent.html
