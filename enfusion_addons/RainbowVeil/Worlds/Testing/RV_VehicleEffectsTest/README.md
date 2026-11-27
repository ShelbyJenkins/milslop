# Vehicle effects test

Drive a stock car and helicopter east across a straight boundary and feel the
[vehicle effects rule](../../../docs/rules/VEHICLE_EFFECTS.md) ramp up over
100 m. Nothing is authored on the vehicles: both are unmodified game prefabs,
and the effect comes from `RV_RuleVehicleEffectsComponent` running on
the zone, which finds every drivable vehicle in the world on its own census. If
the effect needed per-vehicle authoring it would not be usable in production, so
the world is built to prove it does not.

The world was the Vehicle Drag Test concept addon until the rule moved into
RainbowVeil. The record of how the impairment mechanism was chosen, including
the refuted alternative and every unattended run, is the
[measured record](../../../docs/rules/VEHICLE_EFFECTS_VALIDATION.md).

## Open it

```
enfusion_addons\RainbowVeil\tools\Open-World-RV_VehicleEffectsTest.cmd
```

The launcher builds the quoted `-addonsDir` closure RainbowVeil needs.

## Layout

The zone is a rectangle from `x = 20` to `x = 120`, spanning `z = -60` to
`z = 180`. Everything starts inside it, west of the boundary, and drives
**east**:

```text
x=40          x=120                      x=220
 |              |                          |
 start          zone edge                  full strength
 strength 0     strength 0                 strength 1
 <-- inside --> <------ 100 m ramp ------->
```

Outer Bounds is `100 m`, so strength goes 0 to 1 across the 100 m after you
cross the line, offset by the authored Start Percentage: at `5` there is a 5 m
grace band past the line where nothing happens yet. Nothing happens while you
are inside, either. The purple ground line is drawn at the exact boundary, so
you can see where the ramp begins.

The zone runs well north and south so both lanes share the same east-facing
edge and therefore the same ramp:

| Entity | Prefab | Lane |
| --- | --- | --- |
| `RV_VehicleEffectsCar` | M151A2 | land, with run-up before the boundary |
| `RV_VehicleEffectsHeli` | UH1H | land, north of the car |

The saved layer keeps each vehicle where the last test left it, so read the
positions from the layer rather than from a table. Spawn is at `32 1 100`,
facing east. `RV_VehicleEffectsDriveRunout` bridges past the terrain edge so
an overrun is not a plunge into the sea. The game mode's time-and-weather
handler starts the clock at midnight so the corona reads against a dark scene.

Full strength lands at `x = 220`, still on the 256 m terrain.

## Configuring

Everything is on the zone. Select `RV_VehicleEffectsZone` and open
`RV_ZoneRulesSettingsComponent`. It is the real RainbowVeil zone configurator,
carried directly on the polygon rather than on a Settings child, so the
fixture's tuning is explicit in its own layer. The shared defaults in
`Prefabs/Authoring/RV_DefaultSettings.et` author the same tuning for every zone
that inherits them. Try a value here first; promoting it to the prefab is a
hand edit, because a component carried directly on the polygon has no prefab
to apply to.

The vehicle settings are split across four adjacent categories. **Vehicle
Effects** holds everything the three effects share; the other three hold one
enable flag and that effect's own tuning.

Category **Vehicle Effects**, shared by impairment, damage and feedback:

- **Enabled** - on. Master switch. Turning this off suppresses all three
  effects while keeping their individual values.
- **Evaluation Interval** - `250 ms`. Boundary sampling only; impairment force
  is applied every frame, so this does not affect smoothness. The directional
  normal is refreshed on its own fixed 250 ms cadence and ignores this value.
- **Start / End Percentage** - `5` / `100`. Where in the 100 m ramp the effects
  begin and reach full. The `5` leaves a short grace band past the line.
- **Strength Exponent** - `1`, a straight line. Below 1 the effect arrives
  earlier and then flattens: at 0.5, a quarter of the way out already gives
  half strength and half way out gives 0.707. This shapes **all three**
  effects.

Category **Vehicle Effects - Impairment**:

- **Enabled** - saved off while the corona and static bed were being tuned.
  Turn it on to feel the drag.
- **Drag Coefficient** - `3`. Speed-proportional gain on both axes. At 3 the
  ceiling binds above about 2.3 m/s, so the effect reads as a steady loss of
  power at any driving speed. Lower it to keep the effect proportional to
  speed across the whole range instead.
- **Maximum Deceleration** - `7` m/s^2, about 0.7 g, **at full strength**. The
  horizontal ceiling. It is scaled by strength, so half way out you can never
  exceed half of it.
- **Resist Climb** - on. Gives upward motion its own force budget instead of a
  share of the horizontal one. **Descent is never opposed** regardless of this
  setting, so an impaired aircraft still falls at its normal rate.
- **Maximum Climb Deceleration** - `3` m/s^2 at full strength. A helicopter
  has roughly 2 m/s^2 above hover, so this makes climbing clearly harder while
  still possible. Push it much higher and climbing becomes impossible rather
  than slow, and the aircraft sinks.
- **Inbound Scale** - `0.333`. Strength while travelling back toward the play
  area, against full strength while travelling away from it. Pushing deeper is
  the hard direction, turning around is the easy one. Set to 1 to switch
  directionality off entirely, which also skips the cost of tracking it.

Category **Vehicle Effects - Damage**:

- **Enabled** - **off**. This is the destructive effect; impairment alone never
  touches health. Turn it on to test damage and impairment composing.
- **Maximum Vehicle Damage Fraction Per Second** - `0.001` in the saved layer,
  so damage is negligible even when switched on. The shared default is `0.05`,
  about 20 seconds to destroy a fresh vehicle at full strength.

Category **Vehicle Effects - Feedback**:

- **Enabled** - on. A blue-white corona at the tyre line and a sustained static
  bed on the engine, driven by the **shared strength**. It is independent of
  Damage, so it fires here even though damage is off. Turn it off if the corona
  distracts from reading the drag.
- **Automatic bounds anchor** - on. The anchor sits on the vehicle's Engine
  sound point, where its own engine audio plays from; the corona sheet hangs
  below it on the collider bottom, the tyre line, re-resolved every tick so it
  follows a vehicle that pitches or rolls. **Feedback local offset** stays
  `0 0 0`.
- **Corona particle** - `RV_VehicleCorona.ptc`. **Engine particle** is empty:
  an optional effect played on the anchor itself, alongside the static bed.
- **Maximum random birth rate** - `55`, the script default, since the saved
  layer predates the field. Ceiling of the corona's random birth term at full
  strength; it runs from 1 at minimum positive strength.
- **Sound event prefix** - `RV_VEHICLE_STATIC_`, the eleven staged events in
  the feedback prefab's audio project. **Sound volume** - `0.5`. The sound
  project itself sits on the feedback prefab, because the engine cannot repoint
  a `SoundComponent` at runtime.

Category **Boundary** on the zone's `RV_CurtainSettingsComponent` holds **Outer
Bounds** (`100`), the length of the ramp.

Changing a value needs a restart of play. The rule copies configuration when
it starts, not continuously.

## Feeling it

Get up to speed inside the zone first. The effect is speed-proportional below
about 2.3 m/s and capped above it, so a standing start just outside the line
feels nearly normal; it is holding the throttle down across the ramp that
shows it.

**Know where the car will stall.** A jeep makes roughly 3 m/s^2, and the
horizontal ceiling reaches that at `strength = 3 / 7 = 0.43`. On this world's
straight ramp (exponent `1`) that lands about 43 m past the start of the ramp,
and everything beyond it is uniformly immobile. Lowering the exponent pulls
that point sharply forward; at `0.5` the same stall arrives at about 18 m, so
the exponent trades a longer graded ramp for an earlier onset. Both knobs are
on the configurator.

For the helicopter, the interesting tests are climbing across the boundary and
then descending across it (the climb should fight you and the descent should
not) and turning around deep in the veil, where the horizontal resistance
drops to a third as you come back inward.

The corona and audio run in this world even though damage is off, because
feedback is driven by the shared strength rather than by health loss.

## Reading the log

Run with `-logLevel debug` and enable **Debug Logging** on the runtime
`RV_RuleVehicleEffectsComponent` for detailed event markers. The `ready` and
`particle_started` lines need only the log level; errors print by default.

Workbench Play writes to the Workbench logs root; a server run writes under its
`-profile` directory.

- `RV_VEHICLE_EFFECTS event=ready`: the rule started, with the tick, window,
  exponent and which of the three effects are on. If a setting you changed is
  not in this line, it did not take.
- `RV_VEHICLE_EFFECTS event=ready_impairment` / `event=ready_damage`: the
  resolved tuning for whichever effects are enabled.
- `RV_VEHICLE_EFFECTS event=strength`: per vehicle on each tenth of strength,
  with metres outside, percentage, the last applied deceleration, the current
  direction scale, the filtered climb rate and the applied DPS (`-1` when
  damage is off). This is the line that tells you where the ramp actually is.
- `RV_VEHICLE_EFFECTS event=outward`: once per vehicle when its outward normal
  resolves. For a vehicle east of this world's boundary it should read
  `<1,0,0>`; anything else means the zone geometry is not what you think.
- `RV_VEHICLE_EFFECTS event=feedback_spawned`: the corona/audio anchor
  attached, with the resolved anchor, engine point and sheet offset. Expect
  one per vehicle here even with damage off, and `enginePoint=1` on both.
- `RV_VEHICLE_FEEDBACK event=particle_started`: the effect entity on a peer,
  with the replicated footprint and the shape read back after the fit.
- `RV_VEHICLE_EFFECTS event=cleared`: a vehicle stopped being tracked, with the
  reason.
- `RV_PLAY_ZONE event=ready shape=RV_ZonePolygon(vertices=4)`: the zone
  compiled. If you edit the polygon and lose this, the shape was rejected.

## Running it headless

The world has no mission header; the dedicated server selects it by path:

```text
ArmaReforgerServerDiag.exe -gproj <repo>\enfusion_addons\RainbowVeil\RainbowVeil.gproj
  -server "$RainbowVeil:Worlds/Testing/RV_VehicleEffectsTest/RV_VehicleEffectsTest.ent"
  -addonsDir "<server addons>,<repo>\enfusion_addons"
  -profile <scratch> -logsDir <name> -maxFPS 30 -noBackend -noThrow -disableCrashReporter
```

Every entry in `-addonsDir` is a directory whose direct children are addon
folders. Vehicles parked
outside the boundary report strength without a driver, which is enough to
check the window, the direction and the feedback spawn; force, climb and feel
still need a person in the seat.

If another session already holds UDP 2001, pass `-config <file>` with a
different `bindPort`, `publicPort` and `a2s.port` rather than killing the other
server; this machine is shared. `-bindPort` on the command line is ignored.

## Not covered

Water. The concept addon had a boat lane on the Motorboat workshop mod's hull,
and it was dropped rather than make RainbowVeil depend on that mod. The water
results in the measured record stand as measured there; nothing in this world
floats.

Peer agreement with a real connected client is the open case: the rule is
server-authoritative while native vehicle movement is owner-predicted, so a
driving client must be checked for correction pops before impairment ships to
a dedicated server. The air case with the helicopter actually flying, and how
the drag feels to drive, are judged by eye and by hand in this world.
