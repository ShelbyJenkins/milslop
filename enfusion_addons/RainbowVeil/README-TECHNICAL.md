# RainbowVeil

RainbowVeil is a standalone Arma Reforger add-on that owns the play-area
boundary and a set of optional effects for crossing it. A consuming world may
author many zones, including overlapping siblings; RainbowVeil selects and
publishes one immutable runtime snapshot at a time for every consumer.

The add-on depends on Arma Reforger, TastyWax, [Localized Low Gravity](../LocalizedLowGravity/README-TECHNICAL.md)
for shared geometry, subject discovery and lift helpers, and the
`TornadoAndEarthquake` Workshop add-on (`69E70AC1B8CCA0CB`). Its project GUID is
`62E1FACFF5F0914C`.

## Current capabilities

RainbowVeil provides zone geometry, typed world authoring, stable-ID
selection, and revision-bound queries. Optional presentation includes smoke,
glints, ground lines, polygon curtains, collision, shadows, and lighting probes.
The implemented boundary rules cover chromatic aberration, vision darkening,
radio range, torso bleed, and occupied-vehicle damage. A zone can also populate
itself with roaming tornadoes that stay inside its outer wall; see
[Tornadoes](docs/TORNADOES.md). It can also drop
[RGB flares](docs/FLARES.md) along a wall near players.

[Open straight walls](docs/STRAIGHT_WALL.md) use the same Settings configurator
and can travel one triggered line at a fixed heading. Either shape can replace
its outer collider with [soft contact](docs/PRESENTATION.md#soft-contact):
collider-free lift, one shove per impact and contact damage. A closed zone must
be static for it. Leaving any outer wall, straight or closed, kills players and
destroys vehicles with their occupants.

[Validation](docs/validation.md) owns the checks it has to pass. Straight-line
veils and scheduled veil motion are drag-in modifiers beneath a zone polygon,
described in [Veil modifiers](docs/VEIL_MODIFIERS.md); the older circle-motion
analysis in [Dynamic circle zones](docs/DYNAMICS.md) records what the
presentation still rebuilds wholesale.

## Architecture

RainbowVeil keeps three concerns separate:

- A **shape** answers where the arena is with signed distance in metres:
  negative inside, zero on the boundary, and positive outside. See
  [Zone geometry](docs/ZONES.md).
- A **provider** freezes a mutable source shape, assigns a revision, and gives
  each consumer a coherent query handle. It does not track players or own a
  match clock.
- A **consumer** decides what the boundary means. Presentation components draw
  it; rule components apply effects; external systems such as VoroDeploy use it
  for their own work. See [Boundary presentation](docs/PRESENTATION.md) and the
  [rules module](docs/rules/README.md).

`RV_ZoneMembershipComponent` is the shared membership layer: it delivers one
sampling pass per tick to every registered consumer and reports `entered` and
`exited` transitions. Membership-based rule components register with it rather
than sampling positions themselves. Hysteresis, grace periods, and
seconds-outside state are not implemented.

## Setup

1. Add RainbowVeil as a dependency of the consuming project.
2. Drag `RV_PlayZonePolygon.et` into the world. Set
   one unique **Zone ID** on its `RV_ZoneConfigurationComponent` and reshape
   it. A consumer requests the zone when it needs it; there is no separate
   authoring-enable checkbox. IDs begin with a lowercase ASCII letter or digit
   and then use only lowercase letters, digits, dashes, or underscores.
3. For a straight-line veil, parent `RV_LineVeil.et` beneath the zone and fit
   it with the Vector Tool. The zone polygon stays the rules boundary; the
   modifier changes only the veil. See [Veil modifiers](docs/VEIL_MODIFIERS.md).
4. Add `RV_PlayZoneComponent` to the game mode, with `RV_VeilMotionComponent`
   beside it when any zone carries a Movement Path. Set **Authored Zone ID**
   only for a manual startup selection, or leave it blank when a host drives
   the sibling `RV_PlayZoneSelectionComponent`.
5. Add `RV_RuntimeComponent` beside the provider. Its shared
   `RV_DefaultRuntime.et` installs curtain, marker and TastyWax-backed smoke
   presentation, and all six current rule adapters.
6. Select the zone's **Settings** child, an `RV_ZoneSettingsEntity` inherited
   from `RV_DefaultSettings.et`. The entity has no settings of its own; edit
   the controls in its Rules, Curtain, Environment or Debug component.
   Boundary (Corner Roundness, Outer Bounds) is on Curtain and Ground Line is
   on Debug (`RV_DebugSettingsComponent`). Use each feature's enable flag to
   choose effects. Restore a property to inherit future defaults.
   Geometry, IDs and geometry-specific probe assets remain arena-owned.
7. Use `RV_Authoring` to review changes and promote selected properties to the
   shared defaults. Add new runtime features once to the shared runtime prefab.
   See [Shared defaults and feature authoring](docs/SHARED_DEFAULTS.md).
8. Inspect the exact ground line and exercise the relevant real-client and
   dedicated-server cases before shipping.

For a polygon, select the entity and press `V` to edit anchors with Workbench's
Vector Tool. Keep it closed, non-self-intersecting, and at least three vertices.
Use **Settings > Curtain > Boundary > Corner Roundness** to round its corners:
`0` keeps the original sharp polygon and `1` gives the broadest rounding. The
runtime calculates the outline from the same anchors and uses it for the wall
and boundary queries. See [rounded polygon authoring](docs/ZONES.md#rounded-polygon-authoring).
For a circle, move the trigger normally and use its sphere-radius handle.

Entity and layer names are editor labels and never participate in registration
or selection. Requested IDs, geometry and typed ancestry form the
world-authoring contract. Hosts call
`RV_ZoneAuthoringCompiler.CompileZones` with the arena owners they use, then
pass the results to `RV_PlayZoneComponent.ConfigureAuthoredZones`. An empty
request compiles no zones. Standalone manual selection and replicated
selection compile only the requested ID. Unrequested zones do not participate
in validation.

Inline `m_ZoneShape` authoring remains a programmatic compatibility path. When
no stable-ID world selection is configured, the game-mode owner becomes the
configuration host and
must carry `RV_ZoneConfigurationComponent` if a boundary query or bundled
consumer needs Outer Bounds or other settings.

## Querying the boundary

Use `RV_BoundaryRuntime` for rule and integration code:

```enforce
RV_BoundaryQuery query;
if (!RV_BoundaryRuntime.AcquireBoundaryQuery(gameMode, query))
    return;

RV_BoundaryPositionSample sample = new RV_BoundaryPositionSample();
if (!query.SamplePositionInto(position, sample))
    return;

float signedMetres = sample.GetSignedDistance();
float outsideMetres = sample.GetOutsideDistance();
float outside01 = sample.GetOuterBoundsProgress01();
float outsidePercent = sample.GetOuterBoundsPercentage();
float signedPercent = sample.GetSignedOuterBoundsPercentage();

RV_ZoneShape shape = query.GetShape();
vector recovery;
shape.FindNearestInterior(position, 12.0, recovery);
```

Acquire one `RV_BoundaryQuery` per evaluation pass and reuse one
`RV_BoundaryPositionSample` scratch object. Every sample in that pass then uses
one frozen geometry revision and one captured Outer Bounds value without
per-entity allocation. Use `RV_BoundaryRuntime.QueryBoundaryPosition` for a
single one-off sample.

`GetOuterBoundsProgress01()` and `GetOuterBoundsPercentage()` are zero both
inside and exactly on the boundary. Exterior rules must still check
`IsOutside()`, especially when a local rule window starts at `0%`.
`GetSignedOuterBoundsPercentage()` preserves the side of the boundary and is
used by chromatic aberration and vision darkening, which may begin inside the
legal area.

Consumers with cached derived state should subscribe to
`RV_PlayZoneComponent.GetOnSnapshotChanged()`. The callback supplies the
provider, frozen snapshot, provider revision, and `RV_EPlayZoneStatus`. Do not
poll or depend on a concrete marker, curtain, or rule component.

Custom `RV_ZoneShape` implementations fail closed unless `CreateSnapshot()`
returns a distinct, recursively read-only shape graph and
`GetPlayableInteriorStatus()` explicitly returns `PRESENT`. A null, aliased,
mutable, empty, or unverified snapshot publishes `MISCONFIGURED` rather than
classifying the whole world as outside.

## Configuration

Every circle or polygon carries one `RV_ZoneConfigurationComponent` for its
**Zone ID**. The starter's **Settings** child inherits
`Prefabs/Authoring/RV_DefaultSettings.et`. The entity has no settings of its
own. Its four components are `RV_ZoneRulesSettingsComponent`,
`RV_CurtainSettingsComponent`, `RV_EnvironmentSettingsComponent` and
`RV_DebugSettingsComponent`. Their categories collect the individual
features: Curtain includes Boundary (Corner Roundness, Outer Bounds) and both
inner and outer walls, Debug includes Ground Line, and Environment includes
the static Shadow Caster. Native prefab overrides
retain each arena's tuning while unedited properties follow RV defaults.

Disable a feature with its own Enabled property, or use its component's General
master: Rules Enabled, Curtain Enabled or Environment Enabled. Each master
preserves the individual feature controls and inherits per property. Curtain
Enabled removes physical walls, collision and occluders while rules and
environmental effects continue using the logical boundary and calculated layout.
The ground line remains independent. The environment probe, Shadow Caster and
vehicle damage are off by script default; `RV_DefaultSettings.et` turns all
three on, so an arena that inherits it builds probe volumes and shadow tiles
unless it turns them off.

A per-match override uses the same grouped components, adding only the groups
it needs. Boundary overrides are on Curtain and Ground Line overrides on
Debug. The host that selects a zone hands
`RV_PlayZoneSelectionComponent.SelectOverride` that entity together with a
stable key of its own choosing; only the properties authored on the entity
override the zone. Unedited properties inherit the arena, including other
properties in the same component. Explicit Off, zero and empty resource values
remain overrides. Restore a property to resume inheritance. Selection and
clearing publish a provider revision; changing zones clears the override.
Proxies receive the key and resolve the entity through a resolver the
consuming mode registers with `RV_OverrideHostRegistry`, so RainbowVeil never
scans the world for overrides and never learns what the key means. A polygon
may also carry settings components directly as patches over its Settings
child. Overrides carry no geometry or runtime adapters.

Mil Slop uses each matchup entity as its own override host; see
[arena and matchup authoring](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/MilSlopCore/docs/product/AUTHORING.md).

See [Shared defaults](docs/SHARED_DEFAULTS.md) for the authoring/promotion
workflow, native array behavior and consumer migration.

Runtime consumers retain the existing `RV_ZoneConfigurationComponent` getters.
Typed getters such as `GetGlints()` now return the resolved settings object.

**Outer Bounds** defaults to `100 m` in `RV_DefaultSettings.et`; `40 m` is the
script default, used by settings that do not inherit that prefab. It is the
canonical logical distance used to normalize exterior rule strength.
Presentation trims do not alter it. Presentation and collision always place the
outer wall at Outer Bounds.

The presentation settings are:

- **General** — zone identity, the Curtain and Environment master switches, and
  the shared minimum clearance above the highest terrain.
- **Boundary** — Corner Roundness and Outer Bounds, under
  **Settings > Curtain > Boundary**.
- **Inner Curtain** and **Outer Curtain** — the inner curtain is one fixed
  0.01 m pass-through wall with a signed position offset from the authored
  boundary, its own material, a backing checkbox and a particle-containment
  toggle, using that wall's mesh on Foliage only; it remains passable to
  players. Outer Wall is offset from the zone's rounded outline by Outer
  Bounds, with its own material and ordinary collision settings. It never
  draws its away-facing skin. Outer thickness is fixed, not a setting: 5 m
  native boxes on straight walls, 0.05 m meshes on closed walls. Every visible
  inner wall and Outer Wall always builds object occluders.
- **Extra Walls** - additional pass-through walls, each referencing Inner Wall
  or Outer Wall at a horizontal offset (positive inward), with its own enabled
  flag, material, particle containment, backing and cast shadow. They never
  block characters, vehicles or projectiles, and only Curtain Enabled gates
  them.
- **RV_EnvironmentProbeSettings** ? runtime cave-lighting volumes with perimeter
  spacing, position offset, priority, diffuse/reflection EV, wall-derived height,
  and a debug-bounds checkbox.
- **Curtain Smoke** and **RV_GlintsSettings** — independent presentation
  effects under the Environment component, whose Environment Enabled master
  gates both. Curtain Smoke Enabled gates stationary **RGB Smoke** and an
  add/remove **Regular Smoke** list; moving **RGB Plasma** has its own Enabled
  switch. Each RGB effect has its own TastyWax master,
  palette, spacing, color and geometry-update controls. Plasma also has puff
  motion and light controls. The shipped regular list retains the two entries
  formerly labeled Sky and Inner;
  authors can add other PTCs as needed. See
  [curtain plasma and smoke](docs/CURTAIN_SMOKE.md).
- **Ground Line** — an independent exact-boundary ribbon.
- **Shadow Caster** (editor category **Roof Shadow Caster**) - flat, invisible
  tiles at the wall top that cast a shadow over the band between the walls, on
  a closed loop or a straight wall. It builds the roof only; wall shadows have
  no setting. It has its own enable flag, material and signed inner and outer
  edge offsets; neither offset moves a wall. The shared defaults turn it on
  with both edges 2 m outward. See
  [Boundary presentation](docs/PRESENTATION.md).

The Curtain master controls walls and collision. Environment controls the
Shadow Caster and probe volumes independently. Exact circles
support markers and the ground line; the curtain stack requires one ordered loop
of straight segments, so use a polygon approximation when those channels are
required.

`RV_RuntimeComponent` starts the shared rule installation. Each rule reads its
resolved settings and retains its own startup, authority, tick and cleanup.
`RV_DefaultSettings.et` turns Rules Enabled off, so none of the five rules it
gates runs until an arena enables it. Behind that master, the shared defaults
enable radio range and the vehicle effects (impairment, damage and feedback),
and leave bleed, vision darkening and chromatic aberration off. Outer-wall death
does not depend on the master. Review the settings for each arena. Details and
runtime gates live in the [rule catalog](docs/rules/README.md#rule-catalog).

Gameplay consequences run on the server. Chromatic aberration and vision
darkening are client-local presentation. A client's local boundary answer never
authorizes damage.

## Test worlds

The default development world is
[RV_Authoring](Worlds/Testing/RV_Authoring/README.md). Open it with
`tools/Open-World-RV_Authoring.cmd`. Use it for authoring and reviewing RV
settings, rules, and presentation features.

Selectable TastyWax M18 and RDG-2 grenade controls are documented in
[TastyWax](../TastyWax/README-TECHNICAL.md#selectable-smoke-grenades). RainbowVeil's
camera-only fixtures do not require player spawning or loadout grants.

- `RV_GeometryValidation` runs the world-free fixture suite once.
- `RV_CurtainSmokeIntegrationValidation` runs the assembled curtain-smoke
  lifecycle in a PC client and a presentation-suppression gate in HEADLESS.
- `RV_Authoring` uses a rounded eight-anchor polygon and the shared runtime
  installation, which installs six rules. Select `RV_AuthoringZone > Settings`
  to edit its settings components. The Settings child inherits
  `RV_DefaultSettings.et`, so the world has the 100 m minimum clearance, an
  outer wall drawing `RV_BoundaryCurtainVariant2.emat`, RGB plasma and smoke,
  the environment probe and the Shadow Caster, which shades the band between
  its walls. Its overrides include Rules Enabled (on), inner-wall particle
  containment (on), the glass Extra Walls (10 m offsets) and tornadoes (off).
  Outer-wall death does not depend on the Rules master and runs whenever the
  outer wall is on.
- `RV_VehicleEffectsTest` drives a stock car and helicopter east across a
  straight 100 m boundary ramp under the vehicle effects rule, with nothing
  authored on the vehicles. See its
  [README](Worlds/Testing/RV_VehicleEffectsTest/README.md).

Select the zone's Settings child, then its Rules, Curtain, Environment or Debug
component. Select an override entity to edit only the properties it changes.

The straight-wall [ball](Worlds/Testing/RV_StraightWallLiftExperiment/README.md),
[player](Worlds/Testing/RV_StraightWallPlayerLiftExperiment/README.md),
[water](Worlds/Testing/RV_StraightWallWaterLiftExperiment/README.md) and
[vehicle](Worlds/Testing/RV_StraightWallVehicleLiftExperiment/README.md) trials
provide hands-on force and control checks. The repository's
[`EnfusionMods/RainbowVeil/tools/Invoke-RVValidation.ps1`](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/RainbowVeil/tools/Invoke-RVValidation.ps1) runs
the eight pass/fail worlds unattended. With no arguments it runs all eight in
sequence, and `-World` selects one or more by name. It prints one
`RV_VALIDATION` line per run, two for `RV_CurtainSmokeIntegrationValidation`,
and exits nonzero unless every run passed.
It fails a run on any `SCRIPT (E)` line except those the fixture provokes on
purpose, which its world table lists. The game client is
`ArmaReforgerSteamDiag.exe` and the dedicated server is
`ArmaReforgerServerDiag.exe`.

- `RV_Authoring`, hands-on: the default world for editing and reviewing
  settings, rules and presentation, including particle appearance, which no
  pass/fail world asserts.
- `RV_VehicleEffectsTest`, hands-on: drives a stock car and helicopter across
  a straight boundary ramp to review the vehicle effects rule.
- `RV_GeometryValidation`, pass/fail, dedicated server, run by
  `EnfusionMods/RainbowVeil/tools/Invoke-RVValidation.ps1`. It passes when five lines each report
  `failed=0`: `RV_TEST event=geometry_complete`,
  `RV_AUTHORING_TEST event=complete`, `RV_VEIL_TEST event=complete`,
  `RV_MEMBERSHIP_TEST event=complete` and
  `RV_TEST event=zone_registry_complete`. Its `SCRIPT (E)` lines reporting
  `RV_PLAY_ZONE event=zone_registry_rejected reason=authoring_compile
  detail=duplicate_zone_id:registry_duplicate` and
  `event=zone_select_failed` for `missing` or `registry_duplicate` are
  expected.
- `RV_ZoneMembershipRegression`, pass/fail, dedicated server, run by
  `EnfusionMods/RainbowVeil/tools/Invoke-RVValidation.ps1`. It always runs all ten cases and passes on
  `RV_MEMBERSHIP_REGRESSION event=complete` with `failed=0`. Its two
  `SCRIPT (E)` lines reporting
  `RV_PLAY_ZONE event=snapshot_rejected reason=source_invalid` are expected.
- `RV_CurtainSmokeIntegrationValidation`, pass/fail, run twice by
  `EnfusionMods/RainbowVeil/tools/Invoke-RVValidation.ps1`: in the game client for the
  `assembled_runtime` scope, which needs a player controller, and on the
  dedicated server for the `headless_suppression` scope. Each run passes on
  `RV_CURTAIN_SMOKE_IT event=complete result=pass`. It does not assert
  particle birth. The client run's `SCRIPT (E)` lines reporting
  `snapshot_rejected reason=source_invalid`, `group_unavailable` with
  `reason=missing_particle_effect` and `rainbow_master_unavailable` are
  expected.
- `RV_CurtainCollisionValidation`, pass/fail, game client, run by
  `EnfusionMods/RainbowVeil/tools/Invoke-RVValidation.ps1`. It passes only when both
  `RV_COLLISION_TEST event=complete status=PASS`, for sphere throws at the
  production tiled mesh, and `RV_GAMEPLAY_COLLISION event=complete status=PASS`,
  for a stock rifleman and M998 Humvee, are logged.
- `RV_StraightWallPhysicsExperiment`, pass/fail, game client, run by
  `EnfusionMods/RainbowVeil/tools/Invoke-RVValidation.ps1`; without `-Seat` the fixture also runs on a
  dedicated server. It passes on `RV_WALL_PHYSICS event=complete`. The runner
  passes `-Seat driver|passenger` and `-WreckLifecycle` through.
- `RV_StraightWallRainbowValidation`, pass/fail, game client, run by
  `EnfusionMods/RainbowVeil/tools/Invoke-RVValidation.ps1`. It passes on
  `RV_WALL_RGB event=complete result=pass`.
- `RV_StraightWallTerrainValidation`, pass/fail, game client, run by
  `EnfusionMods/RainbowVeil/tools/Invoke-RVValidation.ps1`. It passes on
  `RV_TRAVEL_TEST event=complete result=pass`. The runner passes `-Quick`
  through.
- `RV_TornadoTest`, pass/fail, dedicated server, run by
  `EnfusionMods/RainbowVeil/tools/Invoke-RVValidation.ps1` with an observe window of about 200 s. It
  passes on `RV_TORNADO_TEST event=complete status=PASS`.

Everon performance of the moving straight, static straight and static closed
walls is RV-PERF-001 in [RainbowVeil validation](docs/validation.md); the
[Everon benchmark runbook](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/MilSlopEveron/TestContent/docs/RV_EVERON_BENCHMARK.md)
runs it.

## Repository layout

```text
RainbowVeil/
  README.md
  docs/
    ZONES.md
    DYNAMICS.md
    PRESENTATION.md
    SHARED_DEFAULTS.md
    VEIL_MODIFIERS.md
    rules/
    validation.md
  Materials/RainbowVeil/
  Particles/RainbowVeil/
  Prefabs/Authoring/
  Prefabs/Presentation/
  Prefabs/Runtime/
  Scripts/Game/
    Authoring/
    Geometry/
    Presentation/
    Rules/
    Tests/
  Sounds/VehicleEffects/    vehicle static bed: looping WAV + staged .acp
  UI/Layouts/
  Worlds/Testing/
```

## Existing integrations

Aggressive Loitering is the first real consumer. Its typed arena roots are
RainbowVeil zones; its game mode owns the provider, shared RV runtime entry
point, and a scenario-local VoroDeploy bridge. `MS_VoroRainbowVeilPlayArea` reads a
detached provider query for containment, edge distance, boundary samples,
per-query latching, and snapshot serials;
`MS_VoroRainbowVeilArenaAuthoringSource` exposes the same registered zone roots.
Neither adapter contains a second arena boundary, and VoroDeploy does not depend
on RainbowVeil.

Roadblock Runners remains useful prior art for polygon coordinate conversion
and recovery search, but its capture, objective, spawn, and bot-drive regions
are mode-owned gameplay geometry rather than RainbowVeil play zones.

## Remaining work

For the current bounded implementation ledger, including deliberately deferred
work, see the [RainbowVeil follow-up ledger](docs/OUTSTANDING_AND_DEFERRED.md).

- Run the circle-handle, rotated-subscene, marker, curtain, collision, shadow,
  probe, and rule checks against a live client, and the spatial-rainbow
  standalone, listen-server, and dedicated lifecycle matrix from
  [the smoke specification](docs/CURTAIN_SMOKE.md).
- Extend the shared membership layer with hysteresis, grace periods, and
  seconds-outside state if a mode needs them.
- Implement warning, recovery, kill, environmental-noise, or synchronized radio
  station behavior only when a consumer actually requires it. None of those is
  currently shipped code.

## Non-goals

- Objective, capture, and trigger volumes remain owned by their game mode.
- Spawn placement remains owned by a service such as VoroDeploy; RainbowVeil
  only answers geometry queries.
- Contiguity does not prove navmesh traversability.
- RainbowVeil does not currently make AI respect the boundary.

## Release gate

Run `Run-Validation.cmd` from [Mil Slop's RainbowVeil tools](https://github.com/ShelbyJenkins/mil-slop/tree/main/EnfusionMods/RainbowVeil/tools).
Every run prints `result=pass` on success. See [validation](docs/validation.md)
for the other checks and [asset credits](NOTICE.md) for the bundled audio.

# Chromatic palette ownership

Rainbow Veil owns two TastyWax masters, each with a separate generated palette:

| Editor section | Master | Generated PTCs | Authoring source prefab |
| --- | --- | --- | --- |
| **RGB Plasma** | `Particles/RainbowVeil/RV_TWSmokeProfile_Master.ptc` | `Particles/RainbowVeil/Generated/RV_TWSmokeProfile_C####.ptc` | `Prefabs/Presentation/RV_CurtainSmokePaletteSource.et` |
| **RGB Smoke** | `Particles/RainbowVeil/RV_TWRGBSmoke_Master.ptc` | `Particles/RainbowVeil/Generated/RV_TWRGBSmoke_C####.ptc` | `Prefabs/Presentation/RV_RGBSmokePaletteSource.et` |

Select a master under **Settings > RV_EnvironmentSettingsComponent > RGB
Plasma / RGB Smoke > Master Particle Effect**. Runtime-replayed edits take
effect on the next play session; baked settings require a palette refresh.
See [smoke authoring](docs/CURTAIN_SMOKE.md#authoring-the-rainbow-smoke-type).
The source prefabs are disabled generator registrations, not runtime entities.
TastyWax discovers prefab references, so a different master also needs a
consumer or palette-source prefab before generating its palette. Generated
PTCs and metadata are tracked. Follow
[TastyWax generated resource ownership](../TastyWax/docs/STATIC_SMOKE_COLOR_SPEC.md#generated-files-are-tracked)
when regenerating them.

## Workshop listing

| Workbench field | Draft value |
| --- | --- |
| Project name | Rainbow Veil |
| Summary | A play-area boundary for scenario makers. Draw a zone and it stands up as a rainbow curtain wall, with optional smoke, roaming tornadoes and penalties that grow the farther a player strays outside. Straight walls can sweep across the map. It does nothing until a scenario places a zone. Requires Tasty Wax, Localized Low Gravity and TornadoAndEarthquake. |
| Description | [Workshop description](README.md) |
| Category | Miscellaneous |
| Tags | boundary zone playzone wall scenario gamemode framework modding smoke |
| Visibility | Public |
| Version | 1.0.0 |
| License | Custom: Community Code License ([license.txt](license.txt)) |
| Change notes | Initial release with play-area curtains, boundary effects and moving straight walls. |

Follow the shared [publishing procedure](https://github.com/ShelbyJenkins/mil-slop/blob/main/docs/development/publishing.md).
