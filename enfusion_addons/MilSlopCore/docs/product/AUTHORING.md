# Arena and matchup authoring

This page owns the rules for authoring Mil Slop arenas in Workbench: what
an arena is made of, which prefabs exist, where they go, and what the compiler
rejects. Every world assembly follows these rules; the
[Everon procedure](../../../MilSlopEveron/docs/ADD_ARENA.md)
is the concrete walkthrough for the shipping world.
Use the [finalization checklist](FINALIZE_MATCHUP.md) before signing off a matchup.

The design goal is that a map maker who has never read the source can drag two
prefabs into a world and have a playable arena, and that nothing in the tree
is named, numbered, or typed twice.

## Vocabulary

- An **arena** is a bounded venue: one polygon with an ID, its RainbowVeil
  presentation settings, and its matchups. Its outer wall is always
  distance-derived at Outer Bounds. Arenas are shared by modes; each matchup's type is its mode.
- A **matchup** is one thing the host can rotate to: an arena plus a mode,
  the teams that play it, their spawn policy, the warm-up area it stages in,
  its environment, and any RainbowVeil overrides. Several matchups may share an
  arena. The old name for this was "playlist entry"; the compiled form the
  host consumes is still called a playlist entry in Core.
- The **playlist** contains the world's enabled matchups for random rotation.
- A **warm-up area** is a Core staging polygon with an integer ID, shared by
  every matchup that names it.
- A **zone** is RainbowVeil's word for the arena boundary. The arena's ID is
  its Zone ID.

## World layout

- `default.layer` holds the world-level entities: the `Teams` faction
  configurator (first in the file), `MS_Runtime`, the Mil Slop world root
  with its `WarmUpAreas` group, and any scenery.
- Every arena lives in its own layer file named after the arena, as a single
  top-level entity. Nothing about an arena is parented to anything in another
  layer. Hide, lock, and diff an arena by its layer.
- The compiler discovers arenas, matchups, and warm-up areas by
  entity type and by ancestry inside the arena. There is no `Arenas` group,
  no catalog, and no registration step.
- Arenas and warm-up areas are plain entities, never prefab instances: when
  Workbench reloads a file a prefab instance uses, it unlinks the prefab parts
  of every prefab placed below that instance. Start a new one from a copy of an
  existing one or from its class in the Create tab (see
  [Add an arena to Everon](../../../MilSlopEveron/docs/ADD_ARENA.md)). One
  placed as a prefab instance logs `MS_AUTHORING event=area_is_prefab_instance`
  when it loads and fails compilation.

## Names are labels

Entity names have no meaning to the runtime. Workbench reports any repeated
name anywhere in the world (across layers too) as `Duplicate entity`; the
message is harmless here because nothing looks entities up by name, but the
clean rule is simple:

- Prefab children ship with blank names, so dropping a prefab twice never
  creates a duplicate.
- The only named entity in an arena layer is the arena root, and its name is
  the arena's editor label. Name it what the layer is named.
- Name a matchup or any other child only when you want a label, and pick one
  that is unique in the world.

## Prefabs

Mil Slop Core (`milslop/enfusion_addons/MilSlopCore/Prefabs/Authoring`):

- `MS_SpawnAreaStraight.et` bounds a straight arena's random spawn searches.
- `MS_MatchupTeam.et` selects one faction and its population, warm-up marker
  and spawn policy. Add teams explicitly to each matchup. Its **Loadout**
  characters replace the faction kit for that team; see
  [team loadouts](../TEAMS_AND_FACTIONS.md#team-loadouts).
- `MS_TeamSpawnZone.et` supplies a team's authored polygon; **Allowed Spawns**
  keeps a zone for players only or bots only. **Minimum Forest** and
  **Minimum City** limit its spawns to woods or town. `MS_NoSpawnZone.et`
  excludes spawn positions for the enclosing matchup.
- `MS_RandomSpawnFilter.et` gives a Random In Arena team, Free for All
  included, the same two minimums. At most one per team.

These shape prefabs have no inherited outline points. Draw points on the world
instance. RainbowVeil rejects closed/open shapes that disagree with their type.

Aggressive Loitering supplies `AL_Matchup_TimedTeamDeathmatch.et`: an
`AL_MatchupEntity` subclass of `MS_MatchupEntity` with its match rules, warm-up
area `1`, and a bot convene marker. It ships Disabled with no teams.

RainbowVeil (`milslop/enfusion_addons/RainbowVeil/Prefabs/Authoring`):

- `RV_PlayZonePolygon.et` is the bare zone for worlds that use RainbowVeil
  without Mil Slop. `RV_StraightWall.et` is the standalone straight zone;
  `RV_MovingStraightWallZone.et` adds its movement path and point entities.
  The same `RV_StraightWallPath.et` beneath a path arena moves a wall through
  it. See [straight-wall authoring](https://github.com/ShelbyJenkins/milslop/blob/fc52dd6c69c6f6db6a43467c4f28d95fd8557705/enfusion_addons/RainbowVeil/docs/STRAIGHT_WALL.md).
- `RV_DefaultSettings.et` is the shared settings prefab every `Settings`
  child inherits. Edit it to change every arena at once.
- `RV_PathBay.et` adds ground beside a path zone's line: drag it beneath the
  zone and move it to where the space is wanted.
- `RV_LineVeil.et` is the veil modifier: drag it beneath the arena for a
  straight-line veil. The arena polygon stays the rules boundary. See
  `milslop/enfusion_addons/RainbowVeil/docs/VEIL_MODIFIERS.md`.

Mil Slop Core (`milslop/enfusion_addons/MilSlopCore/Prefabs/Authoring`):

- `MS_WorldRoot.et` is the world root a concrete assembly derives from.
- `Teams/MS_DefaultTeams.et` and `Teams/MS_FactionConfigurator.et` are the
  roster configurators.
- `MS_ArenaContent.et` groups runtime prefab placements beneath an arena.
  Add `MS_ArenaPrefab.et` children, select their gameplay prefabs, and position
  the markers. These objects are rebuilt for each match; see
  [arena content construction](../systems/arena-content/README.md).

An arena carries `MS_ArenaAutoContentComponent`. Enable it to capture the
ordinary props in its props group for per-match reconstruction. Run the
**Refresh Arena Snapshot** plugin after adding, removing, replacing, renaming or
reparenting a prop, or editing its settings, then save the world and include
the generated prefabs and metadata. Props need no individual component or
marker. The
[arena content guide](../systems/arena-content/README.md)
defines discovery, native assemblies and cleanup boundaries.

## The arena tree

```text
Arena                       MS_ArenaEntity: the polygon, Zone ID, Display Name, Minimum Players
|-- Settings                RV_ZoneSettingsEntity: one component per RainbowVeil feature
|-- Props                   MS_ArenaPropsEntity: ordinary prefabs and groups, captured when automatic content is enabled
|-- Content                 MS_ArenaContentEntity, optional runtime content groups
|   `-- Prefab placement    MS_ArenaPrefabEntity: gameplay prefab and authored transform
|-- Line veil               RV_LineVeilEntity, optional, cuts the veil along a line
`-- Matchup                 MS_MatchupEntity, one per rotation item
    |-- Bot convene         MS_BotConveneMarkerEntity, optional: without one bots stay where they spawn
    |-- Team                MS_MatchupTeamEntity, two to six per matchup, always dragged in per arena
    |   |-- Spawn zone      MS_TeamSpawnZoneEntity, only with Spawn Mode = Authored Zones
    |   `-- Spawn filter    MS_RandomSpawnFilterEntity, optional, only with Spawn Mode = Random In Arena
    `-- No-spawn zone       MS_NoSpawnZoneEntity, optional
```

Ownership is ancestry: a matchup belongs to the nearest arena above it, a
team to the nearest matchup, a spawn zone or filter to the nearest team, a
no-spawn zone and a bot convene marker to the nearest matchup. The marker is per matchup so
two rulesets in one arena can fight around different points. Plain entities used
as folders are transparent, so an author may group children freely. Type
decides what an entity is; position decides what it belongs to.

Transforms compose down the tree. The arena's coordinates, rotation, and scale
place its polygon points, every matchup's bot convene marker, and every
spawn polygon.
Drag the arena to move the whole venue.

## Identity

- The arena's identity is the **Zone ID** on its `RV_ZoneConfigurationComponent`:
  lowercase ASCII letters, digits, dashes, or underscores, starting with a
  letter or digit, unique across the world. It appears in logs, server
  selection, and replication. Display Name is a label for players.
- A matchup's identity is its **Matchup ID**. Leave it blank to use
  `<zone id>-<mode rules name>`; set it only when one arena runs the same mode
  twice. IDs use the same characters as Zone IDs and are unique world-wide.
- A team's identity is the faction key of the reusable Core team prefab it
  references. Nothing types a team key.
- Warm-up areas and their geo markers use positive integers. A matchup names
  its area by ID and each team names its marker by ID.
- RainbowVeil overrides for one matchup use its **Settings** child, included in
  `AL_Matchup_TimedTeamDeathmatch.et`. It reuses `RV_DefaultSettings.et`, just
  like the arena: the entity has no settings of its own; every setting is on
  its Rules, Curtain, Environment or Debug component, with Boundary on Curtain
  and Ground Line on Debug. Edit individual values and reset them to inherit
  again. The matchup remains the override host and supplies its existing ID;
  its Settings child needs no separate ID setting. Direct override components
  on older matchup entities remain supported.

## Activation and rotation

- A matchup's `Activation` is `Disabled` or `Enabled`. Disabled matchups and
  everything beneath them are inert in normal rotation. **Plugins > Mil Slop >
  Play > Play Matchup** launches the selection once without changing activation.
- An arena is used when at least one of its matchups is effective. An arena
  without effective matchups is inert and is not validated.
- Each cycle deals every matchup its `Weight` in turns: 2 plays twice and 0.5
  every other cycle. Rotation randomly draws among the turns left to
  compatible matchups, including the first match after startup.
  A new cycle starts when no compatible matchup has a turn left. With
  `Shuffle Playlist` off, every matchup gets one turn.
- `Rotation Order` sorts the compiled listing, then Matchup ID; it does not
  determine play order. `Cooldown Matches` applies per matchup across cycles
  and is relaxed only when every remaining choice is cooling down.
- The starters ship disabled so a freshly dropped arena cannot enter rotation
  before it has an ID and a fitted polygon.

Matchups also expose **Timing**, **Time**, and **Weather** settings. Use Timing
to override warm-up and live-match lengths independently, or leave either at
`-1` to inherit [AL's global mode policy](../AggressiveLoitering/SERVER_CONFIG.md).
Time and Weather control clock time and progression, month/day, and the Game Master weather
presets, with independent global inheritance. See the
[match environment guide](../../../MilSlopEveron/README.md#match-environment)
for date and time-scale behavior, preset choices, and weighted random weather.

## Compile contract

The world compiles when the server starts and when a validator asks. It
rejects, with a reason naming the offending entity where it can:

- an arena nested beneath another arena;
- a used arena with a blank, invalid, or duplicate Zone ID, an invalid or
  self-intersecting polygon, or a blank Display Name;
- an effective matchup with no arena above it, nested beneath another matchup,
  with an invalid or duplicate Matchup ID, an unknown or
  unset warm-up area, fewer than two or more than six teams, a duplicate team
  prefab, or team ratios that do not sum to one;
- a team with no matchup above it, an unresolved team prefab, an invalid
  population value, a geo marker that its warm-up area does not author or that
  another team of the same matchup uses, a random-in-arena team that owns
  spawn zones, an authored-zones team without an enabled ordinary-respawn
  zone, or an authored-zones team that fields bots without an enabled
  ordinary-respawn zone that allows bot spawns;
- an enabled spawn zone with no team above it, or an active no-spawn zone with
  no matchup above it, or invalid polygon geometry on either;
- a matchup with two enabled bot convene markers, or an enabled marker with
  no matchup above it (one left directly under the arena is an error, not a
  fallback);
- an arena entity that carries two RainbowVeil settings components of the same
  type (an arena's Settings child is not checked), or a matchup whose selected
  override carries two;
- an out-of-range duration, invalid clock or calendar value, or a blank pinned weather state on the world
  default or on a matchup override;
- an effective arena with automatic content enabled whose saved snapshot is
  stale, missing or references invalid generated resources. Originals remain
  intact when compilation refuses the configuration.

Warm-up areas keep their own Core contract: one `WarmUpAreas` group directly
under the world root, positive unique IDs, valid polygons, zero or two-plus
geo markers per enabled area. See
[warm-up areas](../WARM_UP_AREAS.md).

Every failure code is logged at server start and by the Everon runtime
validator, and the world-free contract suites in RainbowVeil, Aggressive
Loitering, and Core prove each rule without a world. None of that establishes
that an arena plays well; the [validation rule](../../../../../docs/development/validation.md)
still applies.
