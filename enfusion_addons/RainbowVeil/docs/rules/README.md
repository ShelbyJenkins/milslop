# Rules module

A RainbowVeil rule turns a boundary sample into an effect. Each resolves
`RV_PlayZoneComponent`, reads its authoritative `RV_ZoneConfigurationComponent`,
and samples the same frozen boundary-query API.

Install `RV_RuntimeComponent` beside the provider on the game mode. Its shared
runtime prefab contains all current rules. Select the zone's **Settings** child
and edit the rule's settings component; a polygon or override entity can
patch individual properties. Adding another rule to the shared runtime prefab
makes its installation available to consumers when they update RV. Its settings
still decide whether it runs. See [Shared defaults](../SHARED_DEFAULTS.md).

## Rule catalog

- [Chromatic aberration](CHROMATIC_ABERRATION.md) -
  `RV_RuleChromaticAberrationComponent`, affected client, enabled by default.
- [Vision darkening](VISION_DARKENING.md) -
  `RV_RuleVisionDarkeningComponent`, affected client, enabled by default.
- [Radio range](RADIO_RANGE.md) - `RV_RuleRadioRangeComponent`, server,
  enabled by default.
- [Bleed](BLEED.md) - `RV_RuleBleedComponent`, server, enabled by default.
- [Vehicle effects](VEHICLE_EFFECTS.md) - `RV_RuleVehicleEffectsComponent`,
  disabled by default. The server owns damage and feedback. The server and
  driver apply impairment each physics step. All three share one window and
  strength curve, with an enable flag per effect under one master flag.
- [Outer-wall death](#outer-wall-death) - `RV_RuleOuterWallDeathComponent`,
  server, active whenever the outer wall is enabled.

The shared Settings prefab contains these groups with the defaults above. A
missing property on an override host inherits the arena value, including properties
in the same component. Explicitly disabling an inherited rule preserves its
other tuning.

Two design documents describe features that have no runtime component yet:

- [Spooky radio stations](RADIO_VOICES.md) — synchronized, discoverable radio
  programming and a hidden receiver.
- [Environmental noises](NOISE_ENV.md) — non-radio ambient playback.

Warning, recovery, AI enforcement, and generic debug rules are not
implemented and do not have current component contracts. The exact ground line
and orientation aids are presentation channels documented in
[Boundary presentation](../PRESENTATION.md).

## Runtime model

The shipped adapters derive from `RV_RuntimeRuleComponent` and live on the
shared local runtime entity. The game-mode bridge calls `OnGameModeStart` once;
each rule still owns its tick, retry, authority, native integration and cleanup.
That bridge is the only way a rule starts, so a rule component placed directly
on a game mode is never activated. The boundary query remains the common data
contract:

```enforce
RV_BoundaryQuery query;
if (!RV_BoundaryRuntime.AcquireBoundaryQuery(owner, query))
    return;

RV_BoundaryPositionSample sample = new RV_BoundaryPositionSample();
if (!query.SamplePositionInto(effectivePosition, sample))
    return;

bool outside = sample.IsOutside();
float outsideMetres = sample.GetOutsideDistance();
float progress01 = sample.GetOuterBoundsProgress01();
float percentage = sample.GetOuterBoundsPercentage();
float signedPercentage = sample.GetSignedOuterBoundsPercentage();
```

Acquire one query per multi-entity pass and reuse one sample object. The query
captures one immutable shape revision and one Outer Bounds value, so a rule
cannot mix geometry revisions halfway through a player or vehicle scan.

Server character and radio rules enumerate connected players; vehicle effects
read every vehicle root registered with the vanilla editable-entity registry,
including unoccupied vehicles.
Local rules use the local controlled character. Character-affecting rules
evaluate vehicle occupants at the occupied vehicle root, falling back to the
character when on foot.

## Boundary percentage

`RV_ZoneConfigurationComponent` owns canonical **Outer Bounds**, `40 m` by
default. Exterior progress is:

```text
outside progress = clamp(max(signed distance, 0) / Outer Bounds, 0, 1)
percentage       = outside progress * 100
```

Exterior progress is zero inside and on the authored line, so `IsOutside()` is
still required when crossing state matters. Chromatic aberration and vision
darkening use the signed percentage instead: negative values are inside, zero is
the authored boundary, and positive values are outside, clamped to `-100..100`.

Each rule owns its own mapping:

- chromatic aberration and vision darkening use signed start/end windows;
- radio range and vehicle effects use exterior start/end windows, and all
  three vehicle effects share one such window;
- bleed consumes exterior `0..1` progress directly; and

Curtain trims and shadow/probe placement never change these values.

## Authority and lifecycle

`RV_RuleBleedComponent`, `RV_RuleVehicleEffectsComponent`, and
`RV_RuleRadioRangeComponent` exit immediately on non-server peers.
`RV_RuleChromaticAberrationComponent` and `RV_RuleVisionDarkeningComponent`
skip console-app/headless processes and affect only the local player.

All adapters defer startup with bounded backoff while the provider,
configuration, boundary query, or local controller is unavailable. Once
running, a lost boundary query clears or restores the component's owned effect.
Death, character replacement, inventory changes, re-entry, disconnect, and
component deletion are handled by each rule according to its native resource.
See the per-rule page for the exact cleanup contract.

Configuration is copied when a rule starts and after every accepted play-zone
provider revision. On a stable-ID zone swap, each adapter first restores or
clears the old rule's owned effects, then resolves the new configuration host
and restarts only when that rule is enabled and valid. This is not arbitrary
live tuning: editing the currently active component without publishing a new
provider revision still requires restarting the preview or game mode.

## Outer-wall death

Leaving the outer wall is lethal, on straight and closed walls alike. Every
50 ms the server samples up to six registered characters and vehicles, in
rotation, against the outer wall. A straight wall keeps the zone boundary plus
Outer Bounds, the threshold every other rule uses; a closed wall is judged
against the mitred outer polygon the curtain builds, which stands beyond Outer
Bounds at convex corners. A subject that was within the outer wall and is now
beyond it is destroyed: a vehicle through its native damage manager with its
occupants explicitly killed first, a character on foot directly. Contact with
the leading face can still push a target away safely; a pinned target dies once
the wall overtakes its origin.

[Soft contact](../PRESENTATION.md#soft-contact) also damages subjects on the safe
side. **Contact Damage Fraction** removes a fraction of maximum health from the
subject and seated occupants before the shove. Repeated hits at a 50 ms target
cadence begin only if the subject reaches and remains against the visible face.
Setting the fraction to zero disables the fixed hits. The authority also
handles damageable buoyant props outside the roster.

Each new vehicle impact feeds its mass and its own speed into the face to the
native crash calculation, including occupant damage. A parked vehicle the wall
catches takes only the fixed contact hit. A new crash requires
separation from the contact band and another impact. Landing damage and
knockdown remain native. Crossing behind the wall is still lethal.

**Outer Curtain - Sound** selects spatial contact and death sounds. Contact
audio repeats and overlaps on each damage hit; the death sound plays for
characters, including seated occupants, killed behind the wall. The server
broadcasts the position to clients. Clear a sound project to disable it.

Subjects come from the vanilla editable-entity registry that every character and
vehicle joins when it spawns, so the rule runs no world query and no membership
lane. A subject that has never been within the outer wall is left alone: a late
joiner waiting in a staging area, a vehicle parked there or anything spawned
outside is not in play until it enters. Subjects whose damage handling is
disabled are ignored, which is how a host marks the players it protects. A
seated character follows its vehicle. Passing over the top of the wall or beyond
the authored anchors of a straight wall is still leaving it: the boundary is the
unbounded half-plane or the closed outer polygon, with no gaps and no height
limit. Death occurs on the subject's next turn in the sweep, within one sweep of
the crossing plus server frame time.

The rule only needs the outer wall to be enabled. It does not depend on the
Rules master switch, on outer collision or on the gradual bleed/vehicle
penalties. Tracking resets when the zone changes, becomes unavailable or is
reconfigured, and when the authored veil is restored after motion stops. Motion
keeps it for closed walls as well as straight ones, so a wall moving over a
stationary subject overtakes a tracked subject. Replacing a wall does not sweep
lethal space between the old and new locations.

## Shared membership layer

The shared runtime prefab now starts `RV_ZoneMembershipComponent` before its
rules. The component is local and non-replicated: `RV_PlayZoneComponent` owns
the immutable geometry snapshot, while membership owns subject resolution,
one-pass sampling, transition history, and demand-driven callbacks.

There are three independent lanes:

- local player: chromatic aberration and vision darkening;
- server players: bleed and radio range; and
- server vehicles: vehicle discovery and the unified vehicle effects rule.

Each consumer registers its lane's interval. The local lane uses **Local Tick
Interval** and the server-player lane uses **Server Player Tick Interval**, both
in the rules component's **General** group. Vehicle effects keep their own
interval as the vehicle lane's only consumer. One interval per lane lets a
lane's consumers share a pass. Consumers that register in the same frame stay on
one pass; one that registers later keeps its own phase until the next provider
revision makes every lane due. A lane wakes at its nearest deadline, acquires
one frozen `RV_BoundaryQuery`, resolves subjects once, and dispatches only
consumers that are due. A dispatched registration advances to `now + interval`,
so a blocked frame cannot create a catch-up burst. A lane has no scheduled wake
when it has no registrations.

Registration from a consumer callback reuses the in-flight observation/pass in
all three lanes. If a provider refresh synchronously restarts a rule while a
pass is still being built, its new registration stays due for that completed
pass instead of building a nested pass.

Observations include the player ID where applicable, character and effective
entity, life/availability status, snapshot serial, position, signed distance,
inside/outside state, normalized exterior progress, signed percentage,
previous-state and enter/exit flags, elapsed outside, deepest excursion, and
last known interior position. Status records are explicit (`READY`,
`NO_CONTROLLER`, `NO_CHARACTER`, `CHARACTER_DEAD`,
`BOUNDARY_UNAVAILABLE`, and `DISCONNECTED`), so rules can restore their own
native state when a subject disappears.

Disconnect records remain in complete player passes until every registration
present at detection receives them or unregisters. Faster consumers can see a
disconnect again while a slower consumer is pending; cleanup is idempotent.
Reconnection supersedes the pending record for that player ID. Bleed also
reconciles its tracked IDs against every complete batch as a cleanup backstop.

A provider revision resets membership history rather than producing a spatial
enter/exit. The exception is a motion step, straight or closed: membership keeps
each subject's history, so a wall crossing a stationary subject reports an exit
or entry and outside duration continues, and rules keep their registrations and
native state. Restoring the authored veil after motion stops is a reset. On a
reset the service invalidates all registered lanes immediately, then rebuilds
from the new snapshot when it becomes ready. Each rule still owns its
configuration lifecycle and provider subscription so zone changes reload the
rule-specific settings; rules unregister before clearing component references.
Active lanes refresh an unavailable provider's public snapshot state so a
repaired mutable source can recover without another query consumer. This
refresh does not expose a snapshot withheld by a retained authority query scope.

Membership is required, not preferred: a rule with no `RV_ZoneMembershipComponent`
defers startup and retries rather than falling back to its own census. Because
the shared runtime prefab installs membership alongside the rules, any correctly
installed zone has it. Production vehicle discovery refreshes its roster once
per second from the vanilla editable-entity registry, including unoccupied
vehicles, with collision child-to-root deduplication and no world query.
Without the registry it logs a warning once and falls back to a global world
census.

## Workbench fixtures

`Worlds/Testing/RV_Authoring/RV_Authoring.ent` contains all six supported
rules through `RV_RuntimeComponent` on `RV_AuthoringGameMode`. Outer-wall death
does not depend on the Rules master and runs whenever the outer wall is enabled.
The other five rules' values live in the feature categories of
`RV_ZoneRulesSettingsComponent` on `RV_AuthoringZone > Settings`;
`RV_DefaultSettings.et` leaves the Rules master off and the saved layer enables
it.

The saved layer carries fixture-specific enable flags and tuning. Select the
Rules component, enable/change one rule at a time, and restart play after editing.

`Worlds/Testing/RV_VehicleEffectsTest/RV_VehicleEffectsTest.ent` drives the
vehicle effects rule with a stock car and helicopter across a straight 100 m
ramp; its
[README](../../TestContent/Worlds/Testing/RV_VehicleEffectsTest/README.md) explains the
layout and the log, and the
[measured record](VEHICLE_EFFECTS_VALIDATION.md) holds every unattended run.

The authoritative validation matrix is in
[RainbowVeil validation](../validation.md#rv-rule-002--implemented-rule-effects).
