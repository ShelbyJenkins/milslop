# Mil Slop Core

Core supplies no body profiles or warm-up characters: each world registers its
own OnePointZeroOne catalog.

Mil Slop Core packages the shared framework, scenario assembly, and built-in
Aggressive Loitering, Free for All, [Survivor](docs/Modes/Survivor/README.md), and race modes. Its shared runtime remains mode-agnostic and world-agnostic. It owns match selection, lifecycle, arena/matchup authoring, shared warm-up,
deployment services, and the reusable Mil Slop team/faction catalog. AL's rules
and integration live under `Scripts/Game/Modes/AggressiveLoitering`; shared
services use mode-neutral contracts. World coordinates remain outside Core.
See the [AL overview](docs/AggressiveLoitering/OVERVIEW.md).

For per-match river current, place `Prefabs/Authoring/MS_RiverCurrentOverride.et` directly
beneath an arena or matchup, once per river at each level. **River Entity Name** is
the river ID: use the same unique name as its `NS_RiverCurrentController`.
**Current** selects **Use default**, **Enabled**, or **Disabled**; Enabled uses
this override's **River Speed** (m/s) and
**Reverse Flow** (against spline point order), retaining the controller's elevation
scaling. Matchup overrides take precedence over arena overrides for the same river;
on a matchup, **Use default** inherits the arena's setting. At arena level, or when
the arena has no entry for that river, it uses the controller's default. Unlisted
rivers keep their defaults. Overrides apply through warm-up and the match, restore
the controllers' authored defaults on retirement or failed activation, and also
apply in arena and matchup previews. Missing river/controller references
and duplicate overrides at the same level prevent that matchup from compiling.

The separate [arena lifecycle experiment](Tests/ArenaLifecycleTest/README.md)
lives here for development and is not a Core dependency.

The runtime is data-driven and server-authoritative:

- `Contracts` defines modes, arenas, playlist entries, match context,
  generic results, failures, join-in-progress state, and the match environment
  policy. `MS_GameplayEnvironment` lets world bindings supply gameplay effects
  without making mode modules depend on a specific world.
- `Runtime` implements validated lifecycle transitions, random playlist
  selection without replacement, compatibility filtering, soft cooldowns, arena
  activation/deactivation, a host coordinator, and the authority-only
  game-mode component driven by world time. Its `MS_BaseGameRuntime.et` prefab
  supplies the reusable base-game managers for concrete world assemblies, and
  the runtime applies one optional world-wide garbage policy to Reforger's
  native collector. Host phases remain authoritative. Core presents the shared warm-up
  countdown through `MS_MatchHUD`, the shared clock and result presenter.
  Its `MS_MatchHUDSource` supplies timing and optional result wording without
  team identities or scores. Gameplay modules can attach `MS_MatchHUDContent`;
  the reusable `MS_TeamScoreHUD` supplies the existing six-slot scoreboard
  through a separate `MS_TeamScoreHUDSource`. Warm-up attaches no scoreboard.
  `MS_StandingsLineComponent` replicates individual standings published by FFA
  and race, and draws them below the shared clock in `MS_MatchHUD.layout`.
  Core replicates warm-up retirement receipts and waits for
  connected clients to acknowledge cleanup before combat construction.
  Each cycle deals every matchup its **Weight** in turns: 2 plays twice per
  cycle and 0.5 every other cycle. **Shuffle Playlist** on the world root
  defaults to random draws among the turns left, with cooldowns; disable it to
  follow Rotation Order, then Matchup ID, one turn each, without cooldown
  reordering.
- **Scenario Reload Policy** on the world root under **Mil Slop / Rotation**
  defaults to **After each cycle**. **After N completed matches** instead uses
  **Scenario Reload Matches** (default 10); **Disabled** turns automatic reloads
  off. Reloads occur after result presentation and complete match retirement.
  Connected players load the scenario again without restarting either process.
  Session memory retains selection/cooldown history and match counters, so an
  N-match reload continues the unfinished cycle. Failed starts do not count.
  The new host waits for connected clients to acknowledge their new worlds
  before retiring authored originals. Missing previous connections get three
  minutes to return; a connected client that is still loading keeps the host
  waiting. A rejected restart request logs a warning and continues the rotation.
- **Health Logging Enabled** and **Health Log Interval Seconds**, under the
  world root's **Mil Slop / Server Health**, control one server-only
  `MS_HEALTH` line every 10 seconds by default. `fps` and `frame_ms` (p95/max)
  cover the actual `sample_s` window; `phys_ms` is mean/max wall time across
  the engine physics phase, not solver-only CPU time. `mem_mb` is approximate
  engine-allocated MiB; `active_ent`, `dyn_bodies`, and `ai_active` are engine counters.
  `owned` counts live current-match/warm-up registry entries, not all world
  entities. `match` gives sequence/entry, `phase` gives phase/age in seconds,
  and `reload` gives world epoch/age. Both ages use world time.
  Timing uses millisecond resolution; frame p95 caps at `1000+` ms. Native
  solver/table counts are not exposed by the script API and are omitted.
- `Tests` contains world-free fixtures for lifecycle, selection, recovery,
  arena bindings, teardown, and join-in-progress behavior, the runner component
  that executes them, and the attended `-msValidatePlayerTransitions` join/leave
  aid. The fixtures are regression guards on host behavior already observed
  working in a hosted session; a world-free fixture cannot establish that the
  host works. Nothing in `Tests` is authored on a shipping composition, and the
  transition aid stays inert unless its CLI parameter is passed. See the shared
  [validation rule](../../../docs/development/validation.md).
  `tools/Run-MS_CoreTests.cmd` runs these fixtures on a local headless server
  with an empty world, including reload policies, persistence and stop/resume.
  The optional `MS_DeploymentValidationComponent` exposes respawn and faction
  exercises as Workbench checkboxes on a test game mode. Respawn validation
  schedules its first human kill after 30 seconds; faction validation requires
  multiple participating factions. The component owns probe callbacks and
  cancels them on match retirement, disconnect, and game end.
- `Authoring` compiles arenas and matchups without loading a concrete mode.
  `MS_MatchupEntity` supplies shared fields; mode subclasses add rules and
  validation requirements. `MS_AuthoredModeFactory` exposes runtime configuration
  and effective matchup duration to scenario compilers.
- `Deployment` owns player admission, body placement/retirement, warm-up
  loadouts, geographic team selection, and transition presentation.
  `MS_RosterPreparation` owns connector registration, warm-up position sampling,
  roster locking, and faction application. `MS_BodyRetirement` owns retirement
  barriers and warm-up body cleanup. `MS_SpawnLogic` bridges engine callbacks
  and retains admission, respawn delays, and placement receipts.
  `MS_InitialHumanDeployment` shares combat-scope setup, initial spawn issuance,
  and current-human readiness across AL, FFA, and Survivor. Modes retain their own
  population, vehicle, and countdown gates.
  `MS_VoroSpawnAdapterComponent` continues to own materialization and possession
  through `MS_HumanSpawnTransaction`. Optional `MS_BotSpawnProviderComponent`
  implementations attach only during gameplay.
- Live matches let AI control a departing human's existing body, preserving
  equipment, wounds and vehicle seats. Their connector identity reserves it for
  reclaim on rejoining. Only replacements needed by population targets respawn;
  Survivor also enforces elimination and spawn closure. `MS_DisconnectStandIns`
  shares infantry reservations; race retains its driver, vehicle and checkpoint.
- `Teams` defines reusable team entity prefabs, a faction-manager configurator,
  and Core-owned adapters into Salt Line. Core supplies shared US, USSR, FIA,
  Survivors, hostile FFA, and neutral Mil Slop prefabs plus a blank cloneable template.
  `Prefabs/MP/Managers/Loadouts/MS_LoadoutManager.et` owns the shared
  US/USSR/FIA loadout catalog, independently of gameplay modes. See
  [Teams and factions](docs/TEAMS_AND_FACTIONS.md).

A matchup's **Start message layout** selects an optional story. Inherit
`UI/Layouts/MS_ScreenTextParagraph.layout` or `MS_ScreenTextSentence.layout`
and override its text in Layout Editor. **MS_ScreenTextComponent** sets the
total duration and fade-out. Zero disables playback.
**MS_ScreenTextAnimationComponent** sets each widget's entrance and delay.
Pop requires a ScaleWidget.

The bottom-right card shows the arena centre's coordinates and the in-game
time and date. **Loading Screen Location** adds an optional name. During a
warmup handoff each card holds over the art and starts its authored fade-out
when gameplay starts to appear. Players joining a match in progress see only the
location card. Its duration starts when their loading screen begins revealing gameplay.
[Loading-screen lifecycle](docs/AggressiveLoitering/systems/ui/lifecycle-splash/README.md)

`MS_StandingsResults.layout` provides **MessageRow0** through **MessageRow3**,
each inheriting `MS_StandingsResultRow.layout`. Edit the shared row's sizing,
**MessageScale**, **MessageText** and **MessageLabels** in Layout Editor.
**ResultDetailRow** and **ResultDetail** place optional text above the podium.
**ResultCardSize** sets the centered card's dimensions; **ResultBackdrop**
sets its rounded tint and **ResultBlur** controls the background blur.
The presenter splits caption and labels at `<br/>`, hides unused rows, and
reserves later rows' space before revealing them. Each row's **MessageScale**
has an animation component with its explicit entrance delay. Results remain
until dismissed.

Code uses `MS_ScreenText.ShowLayout(layout, elapsedSeconds)` for authored
announcements. `Show(layout, caption, elapsedSeconds, timed, labels, detail)` binds
dynamic result text. Pass `timed = false` for results that remain until
`Hide()` or `Stop()`.

`GameMode_MilSlop_Session.et` composes these shared services without AL.
The host prepares the roster and verifies warm-up disposal before calling a mode's
`BeginPrepare`, constructs arena content, then calls `BeginStart`.

A match never fails on authored configuration: the server refuses to start
instead. When the world loads, `MS_StartupValidator` checks the game-mode
composition and every effective playlist entry the way its match would resolve
it: boundary overrides, including client roof/probe geometry on dedicated
servers, and a dry run of the RainbowVeil zone and settings override, its wall
motion and soft contact; a straight wall that moves under FFA or
the race, which never start it; teams against the faction configurator and
Salt Line's limits; player loadouts; bot characters, resources and boarding
vehicles, and AL's bot marker against the boundary; mode cameras, race pads and
the AI, pilot, late-join and flight components of their vehicles; arena content
roots; host phase timeouts against warm-up and start waits; fixed dates; the
mission header and the server's player limit against the world's seats; and a
team spawn filter (`MS_RandomSpawnFilter.et`) that leaves its team no valid
spawn. The host then waits up to 60 seconds for VoroDeploy, Salt
Line's faction integration and the OnePointZeroOne adapter, and checks
VoroDeploy's compiled combat and warm-up arenas. Each problem logs one
`MS_STARTUP_VALIDATION error=` line; `MS_HOST event=configuration_failed` gives
the first and closes the session. A start that passes logs
`MS_HOST event=configuration_accepted`. Workbench previews validate before
construction. Disabled matchups are excluded from normal rotation.

Use **Plugins > Mil Slop > Validate Server Startup** in World Editor's Edit
mode for a read-only check of the open world, including unsaved edits. It runs
the same checks, except those that need a loaded server: the RainbowVeil dry
run and the checks that read its boundary, VoroDeploy's arenas and service
readiness, inland water surfaces, the mission header, and the server's player limit. Race starting
spawn areas also run the vehicle placement search against the authored boundary
and loaded world geometry, without spawning vehicles or opening a session.
Errors appear in the dialog and `MS_STARTUP_VALIDATION` log. Compiler failures
stop dependent checks; correct them and rerun. `milslop/enfusion_addons/MilSlopCore/tools/Assert-MilSlopRelease.cmd`
starts every shipping world on a dedicated server before publishing; see the
[release gates](docs/product/TEST_STRATEGY.md).

Agents can call the same action through Workbench's local Net API with
`{"APIFunc":"MS_ValidateStartup"}`, or run
`python milslop/enfusion_addons/MilSlopCore/tools/Validate-MilSlop.py --port 5775` from the repository root.
Enable Workbench's Net API first. The wrapper returns JSON and exits `0` for a
pass, `1` for invalid authoring, or `2` for unavailable editor/API/scripts.
Server profile overrides, spawning, networking and resource allocation still
require a hosted check.

Core contains [Salt Line](docs/systems/salt-line/README.md), the generic team
selection, logical bot-slot and connector identity service.

The project depends on the Arma Reforger base game, RainbowVeil,
VoroDeploy, MotorPool and the other projects declared in its `.gproj`. Core
owns the optional Survivors faction's stock-derived characters and inventory
catalogs. No new models or textures are supplied by these factions.
Survivors also owns a curated combat-preset catalog and shared slate/navy tint
for clothing, headgear and body armor; its native team color is orange.
See [faction content validation](docs/FACTION_CONTENT_VALIDATION.md) for the
current palette review and runtime limits.
Salt Line remains the generic logical roster/assignment service; Core owns
native Mil Slop faction authoring and converts its reusable definitions at startup.
Concrete mode factories are supplied by consuming projects, and world catalogs
are supplied by scenario assemblies.

[Localized Low Gravity](https://github.com/ShelbyJenkins/milslop/blob/9c357a4b7d69d9967b8a9d81fd7f901cb7c64a29/enfusion_addons/LocalizedLowGravity/README-TECHNICAL.md) supplies the placeable
`LLG_LowGravity*` zones through Core's dependency. Their Mil Slop integration
sandbox is `Worlds/Testing/MS_LowGravityTest` in Everon's
[test project](../MilSlopEveron/TestContent/README.md).

`MS_SpectatorComponent`, on the shared faction-team game mode, lets a player
who is not alive follow another player. Spectating starts in third person:
mouse or right-stick look orbits the target independently of their aim, while
following their movement. The normal **Switch camera type** binding toggles
between this orbit and the target's relayed camera position, rotation, and FOV.
Bots use the third-person orbit, and a seated target is watched from its
vehicle's own third-person distance. A player who dies keeps the view of their
own body or wreck for **Death View Seconds** before any spectator view starts.
That delay, orbit distance and rotation speed are editable on the spectator
component in Workbench. Native injury screen effects are
cleared while spectating and resume for the controlled body afterward.
It does not mirror the target's HUD. A mode calls `BeginSpectating` and
`EndSpectating` on the authority, ending the session before respawning its player.
`BeginCameraSpectating` instead selects a uniquely named world camera.
Place `Prefabs/Cameras/MS_SpectatorCamera.et` for a fixed view, or
`MS_VehicleSpectatorCamera.et` for a vehicle-follow view. Set the vehicle's
entity name, local camera offset, look-at offset, and vertical FOV in Workbench.
The position offset uses vehicle-local right/up/forward metres: `0 3 -8`
follows from behind, `8 3 0` from the right, and `0 3 8` from the front.
Follow Distance defaults to zero, preserving that offset; a positive value
rescales it to the requested distance from the vehicle origin. Angle Offset
adds camera-local yaw/pitch/roll after aiming at the look-at point. Leave it
at zero to keep aiming at the vehicle, or adjust it to frame the vehicle off-center.
The camera entities must exist on every peer.
A death whose respawn delay would end after the match clock waits for the next
match. `SpectateBest` keeps a living target or picks a teammate before an
opponent and a player before a bot. Free for All and Aggressive Loitering use it
for those players and for every dead player during the results; Survivor tries
it before its wall camera.

Core includes [OnePointZeroOne](docs/systems/one-point-zero-one/README.md).
The shared faction-team game-mode base supplies the one required
`OPZO_BodyIdentityComponent` and its settings, but no catalog. An
assembly inherits that instance, registering its catalog there, rather than
adding another. A game mode that
does not inherit the shared base must supply its own single ready OPZO
service. Player identity policy and mode-specific adapters remain assembly
concerns.

The host continues selecting at zero connected players for a matchup whose
**Minimum Players** is zero; playlist-entry and arena player ranges govern
every selection made with connected players.

Each Mil Slop world root owns the authoritative server maximum; each mode owns
how its participating teams divide that capacity. Core rejects an invalid
maximum without imposing equal team sizes or divisibility. Arenas and playlist
entries may raise the minimum needed to select a match; they do not author a
separate maximum.

Cooldowns apply to playlist entry IDs. The host retains at least as many
selections as the longest effective entry cooldown, even when its configured
history limit is smaller. The existing fallback when every compatible entry
is cooling down still applies. Entries sharing an arena have separate cooldowns.

Core validates warm-up polygons, their fallback samples, and team geo markers
during compilation. See [warm-up authoring](docs/WARM_UP_AREAS.md).

A host policy carries one world-wide match environment â€” a time of day and a
weather state â€” and each playlist entry may carry its own. The environment axes
inherit separately, so an entry that pins weather still takes the world's
time of day. Core owns only the precedence and the arithmetic: an entry
override wins, an inheriting axis takes the world value, and an axis that no
level configures is left exactly as the match found it. Selection resolves
the environment once, records it on the match context, and fails the match
closed if it cannot. The scenario arena binding applies what the context carries to the engine.

Shared weather variants live in `Configs/Weather`. These are original
combinations of native weather parameters, inspired by Atmospheric Weather,
The Fog, and Hollows Weather. They inherit vanilla weather items and cloud
materials; they add no runtime event scripts or Workshop dependencies.

| Config | Condition |
| --- | --- |
| `MS_VanillaClear.conf` | Unmodified vanilla Clear/Cirrus |
| `MS_VanillaCloudy.conf` | Unmodified vanilla Cloudy/Cumulus |
| `MS_VanillaOvercast.conf` | Unmodified vanilla Overcast/Stratus |
| `MS_VanillaRainy.conf` | Unmodified vanilla Rainy/Stratus |
| `MS_ClearWithLightFog.conf` | Clear sky, low mist, light wind, no rain |
| `MS_SunnyWithMediumFog.conf` | Sunlit tall clouds above substantial low fog, light wind, no rain |
| `MS_OvercastWithDenseFog.conf` | Overcast, dense fog, slight precipitation, nearly calm |
| `MS_LightShowers.conf` | Light rain beneath broken tall clouds |
| `MS_OvercastWithLightRainAndFog.conf` | Overcast drizzle with reduced visibility |
| `MS_Thunderstorm.conf` | Heavy rain, strong wind, native lightning every 25 seconds |
| `MS_DryThunderstorm.conf` | Broken tall clouds and native lightning every 35 seconds, no rain |
| `MS_Gale.conf` | Broken clouds, 12â€“15 m/s wind, no rain |
| `MS_Blizzard.conf` | Dense native snowfall, overcast sky, strong wind and reduced visibility |
| `MS_OvercastSnow.conf` | Medium native snowfall, thick overcast, gentle wind |
| `MS_ClearDayFlurries.conf` | Sparse, slow native snowfall beneath a clear sky |

Lightning cadence is authored through `WeatherLightningPattern`; the native
weather manager supplies the lightning effect and its stock thunder sound.
Rule defaults reference the Mil Slop configs, including the four vanilla weather wrappers.
**Random state** draws one weighted preset per match and holds it through
warm-up and play. Set its candidate list on the world root or matchup. Run **Plugins
> Mil Slop Weather > Refresh Weather Catalog** once and save the world after it
finishes. All shared presets then remain available without refreshing
when changing rules. Refresh again after adding or deleting a custom preset.
Catalog replacement is staged and validated before publication, preserving the
previous file if staging or replacement fails. The Workbench action handles this automatically.
Saved config edits need no script reload; stop and replay to inspect them. The weather authoring world
provides a timeline starting with the rain regression cases. The three snow configs use `MS_SnowWeatherVariant`,
which extends `MS_WeatherVariant` with editable snow density and fall speed. All three
set rain to zero. Mil Slop drives a separate native `SnowEffect` material; vanilla
rain materials are unchanged. The authority blends snow over the rule's real-time
transition and replicates the current values, including to late joiners. A vanilla
or other non-snow target fades snow to zero. Automatic weather selects its snow
effect from the active native state. Match stop cancels an unfinished snow blend
at its current intensity. Snowfall does not add accumulating snow to the ground.
No Workshop snow dependency or custom particle-emission system is required.

Sea conditions use the same independent world-default/playlist-override path,
except that a world with sea states off holds its default in every match.
Core carries wind-driven, static, or elapsed-match transition policies and
validates period structure; an unauthored sea holds State 1. The
scenario environment validates periods against the effective match duration
and applies them through Nobody's Sea.

A mode owns stopping its live match services and producers. People can still
see the match while its results show, so results end only scoring and new
spawns; bots keep running, with Core polling `PollResults`, until teardown.
Core closes match ownership before requesting teardown, waits for the mode and
arena to stop, then disposes that match's registered entities. Logical layers
organize runtime content while the registry retains bodies and inventory
independently of later parenting and deaths. The world-wide native garbage
policy remains separate. See [match ownership](docs/systems/match-ownership/README.md)
for integration boundaries and live validation.

The [arena content builder](docs/systems/arena-content/README.md) turns authored
Content groups and prefab placements into fresh registered objects per match.
The host builds warm-up content before preparing the mode, then retires it on
authority and connected clients before building combat content and starting the
mode. Retirement, construction and deployment share the host's start deadline.

The [MacGuffin](docs/systems/macguffin/README.md) is a carried objective that
players equip, carry unseen and drop through the stock inventory, for
capture-style modes.

[Scenario assembly](docs/Scenarios/README.md) lives in Core and supplies the
reusable host, authoring compiler, and environment integration for terrain
implementations. Built-in modes live under `Scripts/Game/Modes` and use shared
contracts without depending on a terrain.

Core contains reusable scenario prefabs; terrain-specific content belongs to
the owning world project. It does ship
world-agnostic runtime-manager, team, configurator, and game-mode base prefabs,
plus the MatchRoot runtime prefab (`Prefabs/Runtime/MS_MatchRoot.et`) described
above. A concrete assembly inherits `MS_BaseGameRuntime.et` to add its game
mode and any mode-owned managers, subclasses `MS_HostComponent`, supplies its
policy, playlist and arena catalog, places one Core `Teams` configurator in its
teams layer, and authors the host on its one engine-level game-mode composition.

Startup configuration rejection is terminal for the loaded host. Core calls
`OnHostConfigurationFailed` with the original reason when assembly compilation,
garbage policy application, or coordinator configuration fails. A concrete
host retains and replicates the reason through `MS_DeploymentStateComponent`.
A blocked teardown publishes the same terminal state while retaining match
ownership, then closes the server. Admission stops, and
connected clients close the transition splash and receive a native error
dialog. Correct the failure and start a fresh session; ordinary lobby
selection retries and recoverable match failures do not publish this terminal
state. After a failed match the host waits before selecting again, from 1 s
doubling to 30 s while failures repeat.

### Cloudy with Tall Clouds

`MS_CloudyWithTallClouds.conf` adds a separate Cloudy preset using native textures
and its own WeatherItems cloud curves. Its numeric cloud size, coverage, curl,
self-shadow and silver-lining settings are adapted from EO's
[New Volumetric Clouds 1.1.0](https://reforger.armaplatform.com/workshop/64E566A088A001D7-NewVolumetricClouds).
No Workshop textures, material files or dependency are included. The cloud layer
runs from 500 to 4,500 metres, increasing vertical depth from the mod's 1,300 metres
to 4,000 metres. Shared-material-only detail, seed, ambient and drift controls
remain vanilla. Cloudy wind, precipitation and automatic hold times match
`MS_VanillaCloudy.conf`. Light Showers, Sunny with Medium Fog, and Dry Thunderstorm use the same clouds.

### Modest AI Radio

Core requires [Modest AI Radio 1.0.32](https://reforger.armaplatform.com/workshop/61A6B4C21F6FCF22)
by Modest23, under the Arma Public License. `Scripts/Game/ModestRadio` adapts its
startup and multiplayer timing: the server's clock places every track, broadcast
segment and pause, so radios stay in step after streaming in or rejoining. The
broadcast skips the add-on's Joke of the day clips and station jingle. Set a
radio's **Default Genre** to `-2` for the live broadcast, `-1` to start off, or a
genre index to start that station.

`Prefabs/Vehicles/ModestAssets/ModestPartyRadio.et` adapts the car radio to join
the live broadcast at 100% volume. Its sound project,
`Sounds/RadioBroadcast/ModestPartyRadio.acp`, gives the music and DJ events 3 dB
more gain and a 100 m outer range.

## Bot boarding objective

Use `Prefabs/Authoring/MS_BotBoardVehicle.et` beneath a matchup. Each matchup
may have one enabled Bot Convene marker and one enabled Bot Board Vehicle marker.
Bots first reach Bot Convene, then approach Bot Board Vehicle and try to board.
Place Bot Convene on the route bots should take before approaching the vehicle.
With the convene marker disabled, bots approach the boarding marker directly.
Survivor and Aggressive Loitering consume this shared objective.

Place the marker on reachable ground beside the vehicle. In **Board Vehicle**,
select **Vehicle Prefab** (including inherited variants), **Arrival Radius**,
**Vehicle Range**, **Maximum Speed**, and the allowed driver, gunner and passenger
roles. Passengers are enabled by default. Cars, boats and helicopters use native
Get In; the vehicle needs AI usage, usable compartments and reachable AI entry
points. Driver/pilot eligibility remains subject to native AI support. This
objective boards the vehicle; it does not give it a departure or flight route.

Bots retain normal combat behavior while approaching the markers. Arrival Radius
applies to both points. Once in range of the boarding marker,
they request the nearest eligible match-owned vehicle with space in an allowed
role. Native AI chooses and reserves the seat and performs entry, including a
vehicle's authored teleport entry. Full vehicles leave excess bots waiting at
the marker; freeing a seat allows another order. Failed approaches retry after
three seconds. Moving out of range, exceeding the speed limit or destruction
cancels a pending approach. Leaving a seat restores the approach waypoint.

**Navmesh Rebuild Radius** optionally requests a local rebuild after match
content spawns. Zero keeps the existing mesh. Pier geometry needs Navmesh
collision and a connected path to land; a rebuild cannot invent that geometry.

Live check **MS-BOT-BOARD**: in a hosted session with a connected observer,
use this marker in Survivor and AL with more bots than passenger seats. Observe
convene before the boarding approach, boarding, overflow waiting, seat reuse,
death and round cleanup. Repeat with Bot Convene disabled to check direct approach.
Repeat with a wheeled vehicle and a landed helicopter, changing the prefab and
allowed roles in Workbench. Verify disabled roles stay empty. For Montique's
individual native Get In commands, also run CBM-NATIVE-BOARD in
[Catalina Boat Mixer's checks](../CatalinaBoatMixer/docs/checks.md).

## Removal at runtime

Select inherited entities and run **Plugins > Mil Slop > Remove at Runtime**
(Ctrl+Shift+R). The plugin places a [removal marker](addon/Prefabs/Authoring/MS_Removal.et)
at each target in the active layer. Workbench hides editable targets as they load.
Play removes the matching entity and its children. Delete the marker to keep them.

The server or single-player game warns once for a missing rock or vegetation target
after a streaming observer stays within 128 m horizontally for 10 continuous seconds.
Other missing targets warn after 60 seconds in Workbench or on the authority.
The marker keeps looking after a warning.

## Start Play paused

Put [MS_StartPaused](addon/Prefabs/Authoring/MS_StartPaused.et) in a world where the
camera should start, facing the way it should look. Workbench Play then pauses
on its first frame: everything stays where the editor left it, a vehicle in the
air included, and the debug camera opens there. The Pause key resumes and
pauses. Delete it to play normally. Only single-player Play pauses; a server
and its clients run on.

## Release gate

Publish under the Arma Public License to match the adapted New Volumetric Clouds and Modest AI Radio. `milslop/enfusion_addons/MilSlopCore/tools/Assert-MilSlopRelease.cmd` must exit 0.
The other checks are in the
[release gates](docs/product/TEST_STRATEGY.md).
