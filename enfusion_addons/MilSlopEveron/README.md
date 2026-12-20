# Mil Slop: Everon

The [matchup index](docs/MATCHUP_INDEX.md) records the authored rotation,
loading screens, rosters and remaining release checks.

The separate [test-content project](TestContent/README.md) owns integration
worlds and runners and is not a shipping dependency.

Everon and its test project load Mil Slop Content and CBM: '79 Catalina from
the Workshop. Inside the private repository they resolve from `ArmaAssets`
instead.

Everon owns the [custom weapons crate](docs/custom-weapons-crate/README.md).
During warm-up, Tasty Wax applies the player's saved color to the men's
turtleneck or the women's bomber jacket.

On a fresh worktree, `Prepare-MS_EveronSnapshots.cmd` rebuilds and validates
the generated arena cache. Refresh after authoring changes and before Play or
packaging; see [snapshot refresh](../MilSlopCore/docs/systems/arena-content/SNAPSHOT-REFRESH.md).
`Open-Build-MS_Everon.cmd` prepares the cache, builds PC data into a new temporary
directory and checks that every generated resource is present. TestContent has
the corresponding `Open-Build-MS_TestContent.cmd`.

Mil Slop: Everon owns the Everon terrain setup, authored arenas, and test
worlds. It uses Core's shared scenario framework and built-in AL, FFA, Survivor, and race
modes. Modes and reusable systems never depend back on this project.
The [Cessna race demonstration](addon/Worlds/Testing/MS_CessnaRace/README.md)
uses the small base test terrain for armed bot flight, altitude changes, a hairpin
and a moving Adelaide stop-and-exit finish.
The [Cessna deck exercise](addon/Worlds/Testing/MS_CessnaDeck/README.md) has a player
take off from and land on a moving Adelaide.
MotorPool supplies reusable vehicle automation. The S105, sports coupe,
Duckmobile and Cessna come from [Lift, Boost, Race](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_addons/LiftBoostRace/README.md),
[Kozan GT 3000 Touge](../KozanGT3000Touge/README.md),
[Jumping Duckmobile](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_addons/JumpingDuckmobile/README.md) and
[Armed Cessna](https://github.com/ShelbyJenkins/milslop/blob/c83c57ddef056526a64cf773a7b1f185f83a4a75/enfusion_addons/ArmedCessna/README.md) add-ons. Everon owns their race and
arena variants, the MotorPool adapters, the shootin' seats, the Cessna's race,
deck and pad demonstrations, its deck takeoff and CBM deck integration.
Track tire stacks, barricades, and ramps come from
[Track Props](https://github.com/ShelbyJenkins/milslop/blob/33472ab86a43d6c36464fd18cf71c6c4855879ee/enfusion_addons/TrackProps/README.md).
Future worlds receive their own sibling projects so terrain dependencies,
scenario identities, authored layouts, and release lifecycles remain isolated.

The Party Boat's boost supplies missing throttle without moving CBM's retained
levers. Direction follows the Helm Hold throttle lever or Direct W/S input,
then travel direction, defaulting forward at rest. In Direct with driving
assistance set to None, the selected gear takes precedence and neutral prevents
boost.

The race Catalina's `MS_BoatBoostComponent` uses the previous physics step's
helm push share. It keeps boost input immediate because the server boat can
already be ahead of the driver's position. In two local runs with five 3 s
presses at 30× torque, that lead reached 1.2–1.5 m before the first press.
Immediate presses and releases ran 0–3 steps early on the server (49.8 mph
peak, 1.70 m maximum separation). Waiting for the driver's physics position
left them 1–4 steps early (49.0 mph, 1.84 m). Neither run showed a lurch
in the driver's frame-by-frame travel.

Everon owns the Mil Slop cast: the OnePointZeroOne catalog
`Configs/OPZO_BodyIdentityCatalog.conf`, the warm-up characters and their
identity garments, and the equipped racing characters in
`Prefabs/Characters/MilSlop/`. Its game modes register the catalog, enable warm-up
staging and name the men's and women's warm-up characters. Each individual
race's team selects its racing characters. **32 Miles an Hour** uses the
gun-free pair. The other individual races use the gold Desert Eagle pair. Both
loadouts carry two M67 frag grenades and the same utility gear.

The assembly uses Mil Slop Core's OnePointZeroOne identity adapter and
SaltLine for connector identity authority, and Mil Slop Content for the
catalog's characters. It inherits the single engine-level OPZO service from
Mil Slop Core's shared game-mode base; Aggressive Loitering authors no OPZO
integration or player-cosmetic policy of its own.

The Catalina radio mount and the Planet Arma Watchtower surface material are
described in [Workshop compatibility](docs/DEPENDENCY_COMPATIBILITY.md).

The assembly overrides Everon's `oceanSimIsland.emat` and `ocean.emat` with
Nobody's Sea State 1 simulation and surface settings for the Workbench preview.
The simulation uses State 1's 256x256 grid and patch size 1111;
runtime sea rules select each state's authored values and grid.

The world's root-level `Teams` object uses
`Prefabs/Authoring/Teams/MS_ScenarioTeams.et`. It registers Core's US, USSR, FIA,
and Survivors team prefabs, plus the FFA affiliation pool; each matchup selects
its participating subset.
The reusable Core prefabs link to their native faction configs for identity,
catalogs, color, icon, and other faction behavior. Core's shared native
`MS_ScenarioLoadoutManager.et` inherits Core's US/USSR/FIA loadouts and adds the 24
Survivors combat presets also used by AL's bot catalog.

`GameMode_MilSlop_EveronModes.et` inherits Core's Survivor game mode
and explicitly adds FFA, standings line and AL components. Concrete runtime prefabs inherit the shared
`MS_EveronEnvironmentRuntime.et`, then supply their selected game modes.
Core owns shared host and environment services plus the modes Everon's matchups play.
Everon's base prefabs supply terrain defaults. `MS_ScenarioGameplayEnvironment` supplies their sea, weather, and boundary
lifecycle through Core's environment contract. Neither race nor warm-up calls AL.
Mode adapters own their authoring discovery and runtime configuration. AL's
adapter applies its profile overrides; shared assembly setup receives no AL
configuration types. Each adapter resolves its matchups' effective time limits
before sea and weather schedules are validated, so another mode never inherits
AL's duration.

The assembly owns the `MS_Everon` world and mission and adapts the
shared arena and matchup authoring in the world into Mil Slop runtime contracts. Each
AL arena is one arena entity in its own layer, and these are the
stable arena IDs:

- `vanilla`
- `pils`
- `skaupoint`

The [islanded in a stream of stars arena](docs/arenas/IslandedInAStreamOfStars/README.md) uses a shared straight-wall
arena with a Survivor matchup. Its US, USSR, and FIA teams can all win by keeping
at least one member alive outside the wall's dangerous inner area at round end.

The [Saint-Pierre arena](docs/arenas/SaintPierre/README.md) adds the
`saintpierre` arena and `saintpierre-ttdm` matchup with all four factions.
It uses warm-up area `3`, an authored boundary and per-team spawn zones,
and participates in normal rotation.

`Argent.layer` adds **Argent Artifact Assault** (`argent-ttdm`): Survivors deploy in the cave, the
castle's barracks tent and the house and church ruins, with **Capacity
Behavior** allowing random arena fallback. US players deploy on Adelaide's vehicle,
hangar, top and stern decks with equal priority. US bots deploy on the stern.
All RainbowVeil effects and curtains are disabled.
The ship stocks an Mi-8MT HE rocket gunship every 120 seconds, an armed UH-1H and
black/green Catalinas every 60 seconds, and a random armed Cessna 172 every 30 seconds.
MotorPool's **Empty Seconds** requires each pad to clear before restocking;
every pad starts stocked. Edit the pads and route on the ship's world instance,
then refresh Argent's snapshot.
Keep the route 40 metres outside the 10-metre depth line, since the keel sits
7.8 metres down, and its bends on a radius of at least 290 metres: the
navigator steers about 300 metres ahead at full speed and cuts a tighter bend.
The ship's **Handling** of 1.3, with the assisted thrust and drag zeroed, adds
only the turning those bends need. The route closes on the ship's start
point, so keep the first and last waypoints in line with the ship.
Each single-team pad routes its own replacement requests. The ship's faction is
authored as US on its Mil Slop vehicle-affiliation component, including for AI
perception while empty; CBM remains independent of Mil Slop.
Every Mil Slop Adelaide carries three CIWS turrets (`MS_HMASAdelaide_CIWS.et`,
AutoTurretCore's US Phalanx). They prioritize visible rockets and missiles headed
into the ship's bounds, regardless of the shooter's faction. **Weapons Enabled**
on the TTDM ship also lets the turrets engage its faction's enemies, including aircraft.
Each mount drops targets that leave its **Search Radius**. The turret prefab sets a 500 m radius and a maximum elevation
of +85 degrees. The base Mil Slop Adelaide's **Turret Arcs** sets each mount's horizontal
arc and **Min Elevation**. The bow covers ahead and to starboard, the bridge covers all
round except behind the masts, and the stern covers astern. Minimum elevations use the
barrel heights above the calm waterline and allow for mount tilt, projectile drop and
spread at 500 m. Range and **Base Health** are edited on the turret prefab.
The US team's ship-spawn-loss modifier awards Survivors the round when VoroDeploy
finds no usable position across the ship's spawn zones, including destruction, submersion,
excessive tilt or insufficient headroom. Temporary occupants only delay spawning;
an inconclusive search does not end the round. `Run-MS_TTDM.cmd` selects this matchup
for a hosted session.
The Survivors defend a [MacGuffin](../MilSlopCore/docs/systems/macguffin/README.md)
that spawns at `Argent_MacGuffin` in the castle tower. US wins the round by
carrying it into `TTDM_MacGuffinCapture`, the capture box amidships on Adelaide,
or by destroying it. Survivors cannot pick it up. Refresh Argent's snapshot after
editing the box.

`SineQuaNon.layer` adds **sine qua non** (`sine-qua-non` / `sine-qua-non-survival`) at
the military base south of the airfield, enabled in the rotation. Its
individual Survivor matchup uses markerless warm-up area `4`, up to 12 replacement bots,
a 15-minute limit and three-second respawns wherever VoroDeploy permits.
**Finish With Wall** is off and **Last Contenders** is `0`; all living safe
participants win at timeout, or the round ends without winners when nobody
remains alive or eligible to respawn. The straight wall keeps its right side
safe and uses soft contact, so its rules turn vehicle impairment off. It
starts at about 0.748 m/s with an ease-in segment, reaches 5.5 m/s at the
lighthouse movement point, then accelerates linearly to about 29.085 m/s at
Finish. The arena's two anchors set the wall's heading; its straight path
and three point components set the route and speed changes.
The FFA child's eight spawn tiers follow the authored corridor from the
military base toward the coast,
with priorities descending from 10 to 3. There is no `MS_SpawnAreaStraight` child;
each tier is clipped only by the current safe side and spawn exclusions.
Higher priorities are tried first while enemy-safe. The first tier's
**Preferred Threat Distance** is lower than the others' so the whole round
start fits beside the wall. The first two bands are
roughly 150 metres deep; six further bands divide the remaining corridor.
Every tier after the first requires a sound-map forest or city value of at
least 0.5, using **Match Any Sound Map Filter** under its **Spawn Settings**.
Open fields fail both filters; the same restrictions apply to humans and bots.
`NoSpawnCenter` excludes a 70-metre square from every
spawn route. Reshape these polygons with the Vector Tool.
Survivor's automatic fallback camera follows the wall at 45 degrees downward.
The start announcement uses **sine qua non**.
Place ordinary props beneath `props_sine_qua_non`. Arena content capture is
enabled; run **Refresh Arena Snapshot** and save after editing props.

`Adelaide_SineQuaNon` is parked offshore from the lighthouse. Its child
`SineQuaNon_BoatNavigation` owns Route and its two waypoint entities;
the finish lies 100 metres beyond the wall's destination in its travel direction.
It navigates at full throttle, uncrewed, and carries on past that point.
**Departure Time** holds it for 596.4 seconds after it spawns, about a
second before the live match, so it passes that point as the wall stops.
Retime it after changing the ship's handling, the route or the wall's timing.
The ship is captured with this arena's props and removed during rotation.

The same props group includes six parked player vehicles with limited starting fuel:

| Entity | Starting fuel endurance |
| --- | --- |
| `Mozzie_SineQuaNon_4min` (armed) | 4 minutes |
| `Cessna_SineQuaNon_4min` (twin NSV) | 4 minutes |
| `Montique_SineQuaNon_10min_1` and `_2` | 10 minutes each |
| `Catalina_SineQuaNon_5min_1` and `_2` | 5 minutes each |

The aircraft start near the military base and the boats offshore from the
peninsula. Their native **Fuel Manager > Fuel Nodes > Initial Fuel Tank State**
values provide these approximate budgets at the authored fuel-consumption
scale. Boat endurance assumes sustained full power; lower throttle lasts
longer. Stopped engines preserve fuel. Move the vehicles in Workbench, then
refresh this arena's snapshot and save.

Bots are not expected to complete the Mount2Mount course (`Mount2Mount.layer`).

**32 Miles an Hour** (`ThirtyTwoMilesAnHour.layer`) follows 3.04 km of the main
road south from Montignac. Each driver gets the
[Lift, Boost, Race](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_addons/LiftBoostRace/README.md) M151A2 kart in their racer
color, with a local MotorPool navigation adapter. On level road its top
gear's rev limiter holds it at 31 mph. Each racer gets one life and wins by
surviving to the time limit. The HUD shows time and living racers.
Move or rotate `ThirtyTwoMilesAnHour_Wall` in the arena layer to place the
rainbow wall independently of the course. Rotate its Movement Path to aim
travel and drag Finish to set the distance. Tune the wall on its own Settings
child.
One T-Rex per 18 players spawns at `ThirtyTwoMilesAnHour_Pursuer` when the grid opens.
Move the marker to set the head start. Its 25 m Look Ahead limits shortcuts on village bends.
On the approach to the grid it can divert to a closer beach guest in spawn.
Once on the course it follows the bends to the racer and can divert to closer
guests within Direct Chase Distance on the same stretch.
It ignores anyone under a building roof, and anyone on
foot whose chest is more than Bite Radius above its jaw, such as on a two-storey roof.
Set the kart on the start area and survival settings on the matchup and its
Pursuer child.
**Last Contenders** stays zero. `Run-MS_LastSurvivor.cmd` selects this arena;
[Race](../MilSlopCore/docs/Modes/Race/README.md) describes the shared rules.

`DownDuck.layer` adds **Duck Down** (`duck-down`) to the regular rotation.
Racers drive `MS_DuckmobileRace` through four required checkpoints to a water
finish. The race uses warm-up area 4 and has a 13-minute, 20-second time limit.
Bots use Direct navigation for the course and all five spawn connectors.

The start and checkpoint respawn areas use MotorPool's amphibious area type.
Reshape each child polygon over land, water or both. Their **Water Depth** is
0.25 m for the shallow river.
See [Jumping Duckmobile](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_addons/JumpingDuckmobile/README.md) for the
duck's paint and damage.
The harbor beside the finish has a 10.4-times floating decorative duck.
Arena-level river overrides give Green Valley's upper and lower rivers a
3 m/s downstream current during Duck Down. Both rivers default to disabled current.

`FavoriteMovie.layer` adds **it's like i'm living in my favorite movie!**
(`favorite-movie`). Its Cessna matchup participates in normal rotation.
It uses warm-up area 4.
Bots respawn after 30 seconds; human respawns retain the three-second delay.

- The fourteen-minute course has 17 required checkpoints and 6 hidden recovery
  checkpoint splines. Recovery unlocks after the finish is 3 km ahead.
- `FavoriteMovie_StartLine` provides 128 shared slots with 40 m horizontal
  and vertical spacing. Humans and bots release together. Edit its
  **MotorPool / Airplane / Formation** settings to resize it.
- Bots fly `FavoriteMovie_Track` itself under `FavoriteMovie_FlightRoute`,
  following terrain with a 250 m maximum height and the race pads' 120 seconds
  of lookahead and 1 m/s planning climb rate. After the last required checkpoint
  they approach `FavoriteMovie_AdelaideLanding` at 55 m/s; bots do not board the
  captain's seat.
- The matchup runs a 3x clock so two weather blends fit the time limit: tall
  clouds through warm-up, a thunderstorm reached at 4:00 and held to 8:00, then
  tall clouds again from 12:00. Each blend needs at least 601.2 / clock speed
  real seconds, 602 at 1x.

Select the track or matchup for the length and time estimate. Recovery pads sit
200 m above terrain or water; checkpoint 15 sits 250 m up for the ridge. See
[race authoring](../MilSlopCore/docs/Modes/Race/README.md) for
checkpoint, finish and recovery rules.

Entering Adelaide's captain seat after all required checkpoints wins. Timeout
uses checkpoint completion, then living racers' distance to that entry point.
The winner inherits throttle and rudder in CBM's adjustable Helm Hold during the
20-second finish wait. The ship uses Handling 1 and MotorPool navigation with
**Full Throttle** on, **Stop At End** off and an 8.5 km path. Its child
`FavoriteMovie_BoatNavigation` owns the Route waypoints and 40 km/h **Cruise Speed**
planning reference. Edit it under `props_favorite_movie` and refresh the arena
snapshot; each round creates and retires its own ship.

The arena Settings child enables 200 m RV walls and spread, vehicle feedback and
physics impairment. Roof, environment, ground line, player effects and vehicle
damage-over-time are off; outer-wall collision and lethal exit still apply.
The shared race pad prefab sets **MotorPool / Cleanup / Vehicle Lifetime
Seconds** to 30 for its spawned aircraft. Corpses use the normal world policy;
the collector retains its occupancy and proximity safeguards.

The race's CIWS turrets (`MS_CIWS_Phalanx_FFA.et`) are AutoTurretCore's Phalanx on
the self-hostile FFA faction, so they fire at every racer. A gun round passes
through the radome and the mount's side plates after one hit but stops in the
base and gun cradle, so a base hit does about five times a radome hit's damage.

The Everon compiler publishes only arenas used by effective matchups; unused
arenas are skipped before their contents are validated. Combat arenas
enable `aggressive-loitering` / `timed-team-deathmatch` matchups; Skau
Point's matchup carries no explicit ID, so its playlist identity derives from
the zone ID and the mode's rules name. Combat arenas enable automatic gameplay-content
capture on its root. There
is no second assembly arena entity or hard-coded catalog.

An arena may also contain Core [Content groups and prefab placements](../MilSlopCore/docs/systems/arena-content/README.md).
The assembly compiles their world transforms and rebuilds those objects when
the arena is selected. The selected warm-up builds before mode preparation;
combat content builds after warm-up cleanup is verified on authority and
connected clients. Separate registries own completed and partially built content
in each scope. See [warm-up lifecycle](../MilSlopCore/docs/WARM_UP_AREAS.md).

## Workbench authoring hierarchy

The runtime managers are encapsulated by the single `MS_Runtime` prefab
instance. Its
`MS_EveronRuntime.et` prefab inherits Core's `MS_BaseGameRuntime.et` and adds
Everon's concrete game mode and loadout composition plus Core's shared AI world. The engine faction manager is also the typed `Teams`
configurator, so it is placed directly at the world root, ahead of `MS_Runtime`.
Keep it out of organizational wrapper entities: Workbench must serialize the
faction manager before the runtime's preload manager can request item catalogs.

```text
default.layer
  Teams                          native faction manager, first in the file
  |-- US
  |-- USSR
  |-- FIA
  `-- Survivors
  MS_Runtime                     MS_EveronRuntime prefab
  MilSlop                     concrete Everon world root
  `-- WarmUpAreas                shared Core staging areas
      |-- WarmUpArea_1
      |-- WarmUpArea_2
      `-- WarmUpArea_3           four-team staging for Saint-Pierre
Vanilla.layer                    one MS_ArenaEntityClosed instance per arena layer
Pils.layer
IslandedInAStreamOfStars.layer
SaintPierre.layer               four-faction matchup using warm-up area 3
SkauPoint.layer
```

### Server settings

Edit **MilSlop** in `MS_Everon.ent` for **Maximum Players** (30),
**Warmup Seconds** (60) and **Matches Between Reloads** (10).
Each matchup owns **Activation**, **Minimum Players**, **Weight** and
**Bot Share Percent**.

On Linux, edit `/etc/milslop/MilSlop.json`, then run `milslop-run`.
Each deployment keeps its settings for restarts and rollback. Use a nonblank
`serverName` of up to 100 characters on one line. It defaults to
`Mil Slop: 24/7 mix-tape`. Other settings default to Workbench values.
Use [matchup IDs](docs/MATCHUP_INDEX.md) as keys.

```json
{
  "serverName": "Mil Slop | Dallas | 24/7 Mix-Tape",
  "maxPlayers": 24,
  "warmupSeconds": 30,
  "matchesBetweenReloads": 8,
  "matchups": {
    "vanilla-ttdm": { "enabled": true, "minimumPlayers": 0, "weight": 2, "botShare": 75 },
    "vanilla-fort-koth": { "enabled": false }
  }
}
```

For manual hosting, set `game.name` and `game.maxPlayers` in Reforger's server
config. Omit `serverName` from `$profile:MilSlop.json`. Omit `maxPlayers` there
or match the native limit. The mission header's player count is menu metadata.
Check `MS_CONFIG` at startup.

Capacity is 1–128 with at least one seat per team. Warmup is 0–300 seconds.
Reload after 1–10,000 completed matches. Minimum players counts humans at
selection only. Weight is 0.01–100 turns per shuffled cycle. Bot share is
0–100% of each team's seats, rounded half up. Humans replace bots.
`seaStates` overrides the world's **Sea States** checkbox, which is off.
Turn it on only on Windows hosts: Linux servers make different waves from
Windows clients.

### Arena authoring

The base's `MS_EveronAuthoringRoot.et` inherits Core's `MS_WorldRoot.et`.
Each arena's Settings child is an `RV_DefaultSettings.et` instance; arenas and
matchups author only their differences.
Teams are added beneath each matchup. Names are editor labels; typed
entities and ancestry establish ownership, as
[arena and matchup authoring](../MilSlopCore/docs/product/AUTHORING.md)
describes. Each arena's Zone ID is its identity. Matchups beneath an arena
inherit world, mode, and arena IDs and author their own policy fields. Layer
and entity order are non-semantic; runtime arena resolution is by stable ID,
and only enabled matchups define the rotation.

A matchup's type is its mode; the host creates that mode's module for the selected matchup.
Core prepares the roster and completes warm-up retirement before preparing gameplay.
`MS_EnvironmentModeModule` delegates world effects to the injected environment.
All modes consume neutral arena authoring. At least one enabled mode must
contribute or compilation fails with `no_enabled_game_modes`.
Everon's runtime enables the stock Everon vehicle navmesh for the race drivers.
`Run-MS_IndependentModes.cmd` hosts that test world's FFA/race rotation with a
connected client. The race's editable starting area intentionally fits only
part of its field, exercising queued overflow as the first vehicles leave.

## Workbench preview

Choose **Plugins > Mil Slop > Play > Base World Only** to explore the map
without arena props, warm-up content or matches for one session. For ordinary
Play and hosted sessions, enable **Mil Slop / World / Base World Only** on
`MilSlop`. Plugin launches override that setting for their session.

The same menu offers **Play Matchup**, **Preview Arena** and **Preview Matchup**.
**Mil Slop Play Settings** controls warm-up and test capacity for Play Matchup.
Select a matchup to set its bot share. **Start In Game Master** applies to
previews, including Base World Only. Play Matchup returns to World Editor
after results and cleanup. Previews stay open until Stop.

See [Launch matches and previews](docs/WORKBENCH_PREVIEW.md) for selection,
camera controls, environment experiments and the live validation procedure.

## Match environment

Everon's global default is **Random state**: one equally weighted draw from the
fifteen Mil Slop presets per inheriting match, held through warm-up and play. Repeats
are possible. Matchups with fixed weather or transitions keep their overrides.

Mil Slop preset configs expose **Automatic Transitions** in Resource Manager for route
weights and blend durations. The global **Allowed Automatic Presets** list decides
which destinations can be selected. Refresh the catalog and save after editing
the list or route settings. Fixed states and match timelines ignore automatic
routes. Snow effects follow automatic conditions on the authority and replicate.

**Preview Weather** requests an immediate native state switch and holds that
condition while its rain simulation continues. **Preview Weather Transition** establishes its starting state
and requests a timed native blend; zero duration uses the immediate preview path.
The readout reports Holding only after the native state blend ends. Rain appearance
must be checked in Play; Edit mode is not evidence that precipitation renders.
If Restore cannot reload the original catalog, it retains recovery files and blocks
replacement previews. Retry **Restore Weather Preview** after correcting the error.

Set global clock, date, speed, and weather defaults on the `MilSlop` world root
under **Mil Slop / Time / Global Default** and **Mil Slop / Weather / Global Default**.
Each matchup can override them independently under **Time** and **Weather**.

Choose a fixed live start, draw one time per match from an inclusive window, or
continue the current clock. Random windows can cross midnight. For fixed and
random starts, a 30-second warm-up at 6× begins at 05:57 for a 06:00 match.
Live play starts at the selected time even if deployment takes longer.

`Global Time Scale` ranges from `0` (frozen) to `12` times real time. To set a
matchup-specific rate, enable `Override Time Scale` and set `Time Scale`.
The rate takes effect at warm-up. Gameplay countdowns use real seconds.

Under **Time**, `Global Date Behavior` on the world root selects `Continue
current date` or `Fixed date`. Fixed date uses `Global Month` and `Global Day`.
On a matchup, `Date Override` selects inheritance, continuation, or a fixed
`Time Month` and `Time Day`. Month numbering starts at January = 1. Date changes
preserve the world's year and are applied before the clock time, so the engine
uses that date for sun and moon calculations. The world year still matters
for the moon phase. Impossible month/day pairs fail authoring validation;
February 29 additionally requires a leap year in the running world. Continue
leaves the previous date in place; inheriting a fixed global date reapplies it
on every match.

**Allowed Automatic Presets** on the global configurator controls the automatic
rotation. The default list includes all shared Mil Slop presets. Add or
remove preset resources, run **Plugins > Mil Slop Weather > Refresh Weather Catalog**,
then save. Automatic weather connects every allowed preset to every other one,
without immediate self-repeats. A single allowed preset stays on that condition.
Preset Automatic Selection Weight multiplies each incoming route weight.
Preset Automatic Transitions supply optional route weights and blend durations;
unlisted routes use weight 1 and a 2 to 4 game-hour blend. Preset Automatic Hold
Minimum/Maximum Hours control randomized holds, with common conditions holding 6 to 10 game hours and severe conditions 0.5 to
1.5 game hours (blizzards 0.5 to 1). Clear and Cloudy with Tall Clouds have
automatic selection weight 1.5, and vanilla Overcast has weight 0.35.
Unlisted presets remain available for Fixed state and authored match transitions.
Startup and preview validate preset settings; startup also checks catalog routes.
Refresh and save after changing automatic settings.

With the global default set to Automatic weather, the cycle pauses when a matchup
applies its own condition or timeline.
Returning to Inherit restores the saved condition with its remaining hold time;
an interrupted blend resumes directly at its destination with the chosen hold.
Consecutive inheriting matchups keep the automatic cycle running through warm-up.

Global weather offers Automatic weather, Fixed state, or Random state. **Default Fixed** selects
the preset for Fixed state. Weather wind direction can be overridden on matchups
only, with `-1` using the preset direction and `0` a valid north bearing; it holds for the
whole round and until the next round applies its own. On a matchup, **Inherit**
uses the global weather and **Fixed state** holds its **Fixed Weather Config**.
**Random state** draws from **Weather Candidates** on a matchup or **Global
Weather Candidates** on the world. A preset with weight 2 is twice as likely as one with weight 1.
Everon's global pool gives Clear and Cloudy with Tall Clouds weight 3 and
each other preset weight 1.
Empty pools, weights outside 1–1000, and unregistered presets reject startup.
Fixed conditions and transition periods select native `WeatherVariant`
`.conf` files with a resource picker. Each level's
weather choice inherits independently from its clock and sea choices.

Under **Weather Transitions**, configure one schedule for **Transitions**.
For **Random Transitions**, the host draws one schedule per match using each
schedule's **Weight** (1 to 1000, default 1). Its **Starting Weather Config**
holds from warm-up until its first period starts.
List periods by increasing **Start Seconds**, measured from the start of live
play. Each period reaches its **Config** over **Transition Seconds**
of real time, then holds it until the next start or match end. A duration of
zero changes the weather immediately. The scheduler cancels future periods on
completion or teardown. A blend already in progress can finish after an early abort.

The engine clamps smooth blends to at least `0.167` in-game hours. Mil Slop
rejects shorter positive durations instead of silently stretching the rule:
the real minimum is `ceil(0.167 Ã— Day Duration / 24)` seconds (602 at real-time
clock speed, 51 at 12Ã—). Zero still changes immediately. A frozen clock keeps
the weather manager's authored Day Duration; the authoring world uses 1200
seconds, permitting its 10-second demonstration blends without moving the sun.

If execution is delayed, the scheduler skips expired periods and catches up to
the current one. It blends directly from the native weather currently on screen;
ordinary period boundaries do not force the previous preset again. Startup checks
every candidate schedule for blends that overlap the next period or extend beyond match end. The
round's starting preset is pinned as a looping native state that blends into
itself every 0.33 in-game hours; a period boundary that lands in that blend
settles it first, so the period still blends from the preset as authored.
If the remaining blend time is below the native minimum, it switches immediately;
this keeps the match schedule intact without accepting invalid authored durations.
Startup checks this minimum for every enabled matchup before starting the
rotation, using each matchup's effective inherited or overridden time scale.
One invalid schedule rejects the whole session's Mil Slop startup, including
when the invalid matchup would occur later. The error names the matchup,
period, authored duration, and required minimum. Frozen/unchanged clocks are
checked against the authored day duration and all day durations the rotation
can retain from preceding matches. Zero-second changes remain valid.

Weather tools have their own **Plugins > Mil Slop Weather** menu. Run **Refresh
Weather Catalog** once for a new world, wait for its completion message, and save.
The shipped Everon world already includes its catalog.
Mil Slop presets expose **Display Name** and **Icon** in Resource Manager for Game
Master and weather forecasts. Refresh the catalog and save after editing either.
The catalog includes all shared Mil Slop presets and retains previously
registered custom presets that are still valid. Changing between them, editing
rule timings or wind bearings, or saving preset values does not require another catalog refresh or
script reload. Stop and replay to apply saved changes in Play; for Edit-mode
inspection, save the config and run Preview Weather again.

Refresh again after adding or deleting a custom config. Deleted or invalid presets
are removed only when no rule references them; an invalid selected preset still
blocks refresh with an error. The tool writes the catalog beside the world's `.ent`, waits for resource
registration, and assigns it to the native weather manager. It also recovers a
catalog left unassigned by an interrupted refresh. Commit the generated config,
its metadata, and the world change together so authority and clients load the
same native state indices. Custom files use native weather items and wind,
rain, fog and lightning patterns.

Everon overrides the inherited weather-manager prefab to reference its shared
`Configs/Weather/MS_ScenarioWeatherStates.conf`. This keeps its catalog available across
Play sessions and world reloads. Editing only the inherited terrain entity does
not persist that assignment in the Mil Slop world.

The [weather authoring world](TestContent/Worlds/Testing/MS_WeatherAuthoring/README.md)
provides a small walk-around scene and a repeating preset sequence.


The resolved environment is applied when warm-up begins.
Transition rules keep the initial sky during warm-up and
begin their timeline at live match start. Selecting
the next match resolves these values again, so a random time window redraws each
rotation. Select `Inherit` with global `Automatic weather` to release a weather pin
and let the world's weather progress.

Authored clock, calendar, time-scale values, and weather behaviors are
validated when the world compiles. Weather configs and their registration in
the loaded catalog are checked before host configuration succeeds. Missing
configs or invalid schedules reject startup with the matchup identified. The authority
logs the applied result as `MS_SCENARIO event=match_environment` (run with
`-logLevel debug`; each client and the server have their own threshold) with the
level that produced each value (`timeSource`/`timeOfDay`, `dateSource`/`date`,
`timeScaleSource`/`timeScale`,
`weatherSource`/`weather`) next to what the world reports at that moment
(`actualTime` as HH:MM:SS,
`actualDate` including the retained year, `actualTimeScale`, `actualWeather`, `nextWeather`);
a refused engine call is logged as an error and does not abort the heat.
The moment the host goes LIVE the mode adapter logs the same payload
again as `MS_SCENARIO event=match_started_environment`, so the log shows both the
configuration and the clock and weather state the match actually began in.

The four `Configs/Weather/MS_Vanilla*.conf` resources inherit vanilla values
and can be selected and catalogued like the seven additional conditions.

### Sea conditions

Nobody's Sea supplies the ocean controller inside `MS_Runtime`. On `MilSlop`,
expand **Mil Slop / Weather / Sea**; on a matchup, expand **Weather / Sea**.
Sea inherits independently of the sky. **Sea States** starts off with **Initial State**
at 1, holding that state through warm-up and matches. Enable it to use global and
matchup sea rules. The global **Global Behavior** offers only
**Weather / wind driven** or **Authored static condition**. Global
sea direction always follows weather wind; global settings have no period list.
Matchups offer **Inherit**, **Authored static condition**, and **Authored transitions**.
Inherit takes the global mode and state. Nobody's Sea follows weather wind in
the global weather-driven mode and replicates its ocean values.

Clearing the global **Sea States** turns sea states off: from host start through
every match the sea holds **Initial State** in that state's own wave direction,
since following the wind would flash and rebuild the ocean at every turn.
**Global Behavior** and every matchup's sea stay authored but unused.

**Authored static condition** holds **Initial State** (0â€“8) throughout warm-up
and the match. **Authored transitions** holds that initial state during warm-up,
then runs **Periods** from elapsed live-match seconds, independently of world
clock speed. Each period starts a transition toward its **Sea State**, reaches it
after **Transition Seconds**, and holds it for the rest of the period. Zero
transition seconds changes it in one flash. Authored sea does not change sky or wind.

Nobody's Sea changes the sea only under a white flash, once per **Flash Height Step** of
its templates' **Wave Height**; each period's **Transition Seconds** sets how far apart its
flashes fall.

The first **Start Seconds** must be zero. Each following start must equal the
previous **End Seconds**; the final end must be zero, meaning match end. For
example, start 0/end 60/state 3/transition 30 followed by start 60/end 0/state
6/transition 30 spends the first minute reaching and holding state 3, then
reaches state 6 by second 90 and holds it until the match ends.

Startup validates every effective matchup against its resolved live duration,
including profile overrides. Missing periods, gaps, overlaps, invalid states,
unreachable periods, transitions that exceed their period, and unavailable sea
templates reject host configuration before admission or match preparation.
The error names the matchup and period; correct it and restart the session.
`MS_SEA` logs initial application and period starts (run with `-logLevel debug`;
each client and the server have their own threshold). Completion and teardown
stop the schedule; the next match applies its own resolved sea policy.

Validate in a hosted session with a connected client: observe wind following,
a static state, a transition across a period boundary, joining during a
transition, and rotation back to wind following. Check that warm-up does not
advance periods and that each invalid rule above prevents the host starting.
Workbench Preview starts sea periods when its view becomes ready; it has no
match-end deadline, so use a hosted match to verify duration rejection.

## Green Valley river

The `GreenValley` layer folder lays a navigable river along Buhrstone Creek, from the harbour
mouth at St-Pierre up Green Valley past Vernon and Durras to the head of the valley: 2.9 km,
rising from sea level to 133 m, laid out for two Catalinas, 3.2 m wide each, to race side by side.
Everon's six bridges over it, and the stone walls under three of them, are taken out
once the world is running by the [removals](../MilSlopCore/README.md#removal-at-runtime)
in the folder's `Removals` layer, which hide them in the editor too. Each stretch of water has a
layer of its own in the folder, holding its water and the masks for Everon's water under it, and
the rocks have one, `Rocks`.

It is two rivers, parted at Durras by the mill pond and the road embankment that dams it: the upper
river's guide (38 points) runs into the pond and the lower one's (72 points) ends below the
embankment, with no water between the two. `DurrasPond` draws the pond itself, masks Everon's
(`Lake_DurrasVillage`) and stands it at 95.1 m; somewhere between 95.0 and 95.5 m the pond spills
over the embankment.

Each river's `RiverEntity` sits on a water shape that the [bank
fit](https://github.com/ShelbyJenkins/milslop/blob/90265095f677c5eed941810cb00330b9775f9126/enfusion_addons/NobodysSea/README-TECHNICAL.md#river-bank-fit) laid out along a guide spline nested
in it, a point every 4 m between the shores. Both fits ask for a 2 m **Target Depth**, the upper
river's with an 8 m **Min Width** and the lower river's with 6 m. The upper river's has **Fit
Heights** on, which carries that depth over the bed, raises the water wherever less than 8 m of it
runs unbroken and brings it down to the pond's level; its head has no water to start in, so it comes
up out of the ground there. The lower river's has it off, which leaves the water at the heights its
guide stands at.

Both rivers carry a [river current](https://github.com/ShelbyJenkins/milslop/blob/90265095f677c5eed941810cb00330b9775f9126/enfusion_addons/NobodysSea/docs/river-current.md) controller in
their layer, switched off, at its default 0.6 m/s with **Reverse Flow** on: both were laid out from
the mouth upward, so reversing point order makes the current run downstream.

A creek of its own, laid out along a guide of 20 points, 0.3 m over its bed, runs Everon's dry
stone bed from below the forest road down to the upper river at the wooden pier, and meets the
river at the river's surface.

Two of Everon's own streams that join the river carry water of ours the same way: the brook that
comes down its stone bed from the east to the lower river below Durras, along a guide of 14 points,
and the side arm that leaves the creek above the upper river's head and rejoins the river past the
watermill's piers, along a guide of 9. A sill by the piers stands higher than the bed above it, so
the side arm's bank fit has a 2 m **Min Width**, which raises the water over it.

Granite rocks of the valley's own kinds stand along the banks where the river's edge stood in open
air before it was laid out; none stands on a road or trail or in a stream's bed.

Everon's own creeks, its two streams and its mill pond lie under this water and each draws its
surface through ours, so an `NS_RiverMask` for each removes it once the world is running. The
bank fit reads the bridges and walls the removals take out as gone. Standing, they would back the
water up behind each crossing, by up to 2.9 m, as the fit reads a railing as ground and Min Width
lifts the water over a wall that pinches the channel.

## Party boat

`Prefabs/Vehicles/Boats/Catalina_79/MS_PartyBoat.et` inherits Catalina's Random
prefab, with two women and a man in the bow seats, a man in the
port chair, a woman sunbathing across the flat stern pad, and a woman and man
loitering in the rear cockpit. The helm is empty so players can take the boat.
Each guest gets a random body from the identity catalog and an individual
swimwear color. Men wear cowboy hats and swim briefs. Women wear one-piece swimsuits.
The Catalina's radio joins the shared live broadcast. Move the named guest
children in Workbench to place the standing pair; each guest's **Seat** selects
a native compartment.

`Prefabs/Compositions/MS_BeachParty.et` provides the same seven random guests
ashore: four sitting in recreation chairs, two standing and loitering, and one
lying prone on a beach blanket. It includes a lit firepit, a broadcast radio
and vanilla beer and soda bottles on a recreation table, three beach blankets,
and a beach ball. Move or ground-snap the named children in Workbench; chairs
carry their guests, the red blanket carries the lying guest, and the table
carries its radio and drinks. Selecting the root moves the whole party.
The furniture, radio, bottles and firepit detach on startup. The server
simulates them with native destruction and physics replication so impacts
can scatter and break them. Client copies cannot yield to a moving car.
They retain character collision and let locally driven vehicles pass through.
The towels stay fixed.
**RigidBody** and **Destruction** hold the physical settings.

## Floating decorative duck

Place `Prefabs/Props/Decorations/MS_FloatingDuck.et` on water and set the
prefab instance's uniform **Scale** in World Editor. Its duck shell keeps
that size in multiplayer and floats with native buoyancy. It has no seats,
driving controls, inventory, damage system, or action prompts. It uses the
existing Duckmobile dependency's mesh and materials.

The native movement body stays at unit scale; only the decorative shell is
scaled. The shell is not a walkable platform or a collision hull matching its
visible size. `MS_FloatingDuckComponent` adjusts the shell around its
waterline and replicates its size, including to joining clients. Adjust
**Waterline** to change how deeply the shell sits. Author the root's scale
before Play; keep the single shell child and the buoyancy settings supplied
by this prefab.

For live validation, host Everon and connect a client. Place ducks at several
uniform sizes, including a giant instance, and observe their waterline and
bobbing on both peers. Reconnect and confirm that their sizes and positions
persist. Confirm that no interaction actions or vehicle controls appear.

## T-Rex

Place `Prefabs/Characters/MS_TRex.et` anywhere in the world. It is the
Dinosaurs mod's T-Rex at life size, about 12 m long, running Bacon Zombies'
AI, which starts with Play. It attacks every team; it does not bite warm-up
characters, which belong to the neutral Mil Slop faction.

Its size is built into `Assets/Characters/TRex/MS_TRex.xob`, because shots
miss the hit shapes of a character scaled up in the world. Its own
`Prefabs/Characters/MS_TRex.ragdoll` replaces the stock one, which crashes a
dedicated server without a human's hit shapes. Bacon Zombies kills it instead
of knocking it out once Resilience falls below a third, so Resilience must
stay above one and a half times the largest single hit.

It runs at 32 mph on any slope, because slope locomotion is off. Its
behavior tree, `Prefabs/Characters/MS_TRex.bt`, runs it straight at its group's
waypoint without Bacon Zombies' pauses at each point, and runs Bacon Zombies'
tree when it has no waypoint. Bacon Zombies' licence forbids adapting its
files, so the tree only references them. Its paths avoid water the navmesh
marks, so it stops at the shore instead of swimming.

T-Rex impacts on vehicles are low priority. Do not add or run tests for
vehicle knockback or stomp damage.

## Native garbage cleanup

The world-level `MS_ScenarioWorldRootEntity` owns one shared garbage policy
under **Mil Slop / Garbage**. It passes the three values through the host
policy to Mil Slop Core once at startup; individual game modes do not retain
corpses or schedule item deletion. The shipping world sets `111` seconds for
dead characters and ordinary loose inventory items, and `333` seconds for
garbage-eligible vehicles.

Core substitutes those lifetimes only after Reforger's native rules accept an
entity. Reforger still owns collection eligibility, proximity resets, and the
actual deletion. Its higher-priority handling for deployed inventory remains
unchanged, as do explicit native exclusions. The policy is shared by every
mode in the loaded Everon rotation and is cleared when that host ends.
Core's [match registry](../MilSlopCore/docs/systems/match-ownership/README.md)
also removes surviving match-owned bodies and equipment at teardown without
flushing that world-wide collector. Fuel cans are never collected, and a dead
character or vehicle still holding one when its lifetime ends is kept for that
teardown.

## Server-level player identity

`GameMode_MilSlop_Scenario.et` inherits the scenario's one
`OPZO_BodyIdentityComponent` from Core's faction-team base, with its shares and
profile-override path. Everon's game modes register the Mil Slop catalog on
it. There are no mode- or
faction-specific selection policies. The colocated
`MS_OPZOIdentityAdapterComponent` subscribes to SaltLine connector events.
SaltLine resolves and scopes identity; the adapter forwards only the opaque
identity plus its connection generation and revision. OPZO never calls the BI
identity utility, interprets audit results, or rejects a spawn.

The world-level `MS_ScenarioWorldRootEntity` exposes one **Server Identity /
OPZO Women Percentage** setting directly on the Mil Slop world root. It is
a literal percentage from `0` to `100`; MEN automatically receives the
remainder. The adapter applies that server policy before it subscribes to
SaltLine or reconciles bots, replacing both the prefab defaults and any
`body-identity-settings.json` shares for identities first seen afterward.
Profiles already retained by the running server are deliberately unchanged.

On the first supplied identity, OPZO assigns from its default policy and keeps
that mapping in the authoritative component's static in-memory store. Because
this engine-level game mode remains alive while Mil Slop rotates match
modulesâ€”and the store survives component replacement inside the same server
processâ€”the same identity keeps the same gender and full body profile across
every game mode for the lifetime of the running server process. A server
restart creates a new empty store. Modes, including Aggressive Loitering,
neither select nor reset this identity.

Identity and spawn entity arrival are order-independent. If identity is ready
first, OPZO applies it during spawn preparation. If the entity is ready first,
spawn is permitted and appearance application remains pending until SaltLine
emits identity. A local `00bbbddd-*` identity may later upgrade to a backend
Game Identity; SaltLine authorizes the transition and OPZO rekeys the existing
profile without rerolling. A disconnect generation invalidates late events
before a numeric `playerId` can be reused.

Runtime acceptance requires that one SaltLine-bound player keeps the same
gender and profile across respawns and mode transitions, that reconnecting the
same backend identity to a still-running process restores the mapping, and that
a fresh server process starts with no retained mapping. That acceptance is not
yet established; verify it across unlike modes in the playlist.

The same assembly adapter optionally consumes AL's neutral bot lifecycle
events. A ready actor receives the default OPZO bot profile keyed by its
SaltLine logical slot. Actor release retains that mapping until the slot is
retired. This is assembly behavior, not an Aggressive Loitering
dependency or team-specific OPZO policy.

The adapter also owns one process-lifetime TastyWax identity-color generator.
OPZO retains the resulting opaque packed color with the selected profile; a
reconnect restores it, while immediate and queued-next-respawn profile changes
consume a fresh color through OPZO's profile-selection event. Replaced colors
remain burned. In every mode, the match lifecycle takes one batch of colors
from the same generator for all of the round's SaltLine bot slots when warm-up
closes, and returns the whole batch once the match is disposed;
`TryGetBotColor` reads a bot's color by bot key. During warm-up, the assembly
maps the retained OPZO gender to separate MEN and WOMEN staging characters.
Their replicated presentation garments are the neutral turtleneck and the
neutral tactical dress
respectively, and the adapter applies the same retained color to either
material. Late identity resolution and reconnect reconcile the staged garment;
the selected gender prefab is required before AL submits a warm-up placement,
so the assembly creates the correct body once rather than replacing a fallback.
AL only announces that its outfit is ready and has no dependency on OPZO, ZEL,
or TastyWax. The checked-in integration fixture at
`Worlds/Testing/MS_IdentityColorValidation/MS_IdentityColorValidation.ent`
runs the production SaltLine, OPZO, and adapter components together and covers
assignment, reconnects, numeric player-ID reuse, disconnects, and both reset
commit sites. The separate graphical fixture at
`Worlds/Testing/MS_WarmupPresentationValidation/MS_WarmupPresentationValidation.ent`
uses synthetic connectors to display every sealed profile exactly once
with real OPZO-applied profiles and retained
TastyWax colors. It is the rapid fit, hidden-region, and
garment-material review surface; player possession and remote replication
remain live-client acceptance concerns.

## Assembly

`GameMode_MilSlop_EveronModes.et` composes AL with the selected individual modes and
shared scenario services. `MS_ScenarioAssemblyCompiler` validates shared arena
and matchup authoring and creates arena bindings. The host uses
[weighted rotation](../MilSlopCore/docs/product/AUTHORING.md#activation-and-rotation).
`MS_ScenarioHostComponent` supplies
the compiled RV zones to the provider.

[Core's AL integration](../MilSlopCore/docs/AggressiveLoitering/INTEGRATION.md) supplies
`MS_AggressiveLoiteringModeFactory`, its lifecycle adapter, and AL's Workbench
preview integration; the integration has no dependency on this world.

There is no legacy AL-owned scenario, schema-1 translation, duplicate selector,
or compatibility path. Static consistency, PC compilation, and target-bound
Workbench loading are structural gates that catch breakage; the assembly is
established by hosting it and connecting a client.

See [Add an Everon arena](docs/ADD_ARENA.md) and the
[Everon assembly notes](docs/arenas/Everon/README.md).

Snow presets use the native `SnowEffect` renderer through the weather controller.
Its owner requires an `RplComponent` (provided by `MS_EveronRuntime`). The server
replicates snow density and fall speed during blends; clients create the native
postprocess effect locally. Fixed/random initial snow applies during warm-up,
periods blend on the live timeline, and late joiners receive the current values.
Snow presets need rain intensity at 0.2 to activate native shelter masking beneath decks and roofs; this also enables normal rain effects, including wetness.
