# Add an arena to Everon

This is the Everon walkthrough of the product-wide
[arena and matchup rules](../../MilSlopCore/docs/product/AUTHORING.md).
Read that page for what the entities mean and what the compiler rejects; this
page is only the procedure.

## Prerequisites

- Open the world with `tools/Open-World-MS_Everon.cmd`.
- Know which warm-up area the new arena's matches stage in. The shipping
  world authors areas `1`, `2`, and `3` under `MilSlop/WarmUpAreas` in the default
  layer; copy one of them there if the venue needs its own.

## Procedure

1. In the Layers panel create a layer named after the arena, for example
   `Chotain`, and make it the active layer. Everything the arena owns goes in
   that layer and nothing else does.
2. Place `MS_ArenaEntityClosed` from the Create tab, tick **Is Closed**, and add
   `RV_ZoneConfigurationComponent` and `MS_ArenaAutoContentComponent` with
   **Add Component**. Drag `$RainbowVeil:Prefabs/Authoring/RV_DefaultSettings.et`
   and `$MilSlopCore:Prefabs/Authoring/AL_Matchup_TimedTeamDeathmatch.et`
   beneath it: RainbowVeil defaults and one disabled Timed Team Deathmatch
   matchup with its own enabled bot convene marker and no teams yet. Copying an
   existing arena works too; delete what the new venue does not reuse. Never
   place an arena from a prefab (see
   [world layout](../../MilSlopCore/docs/product/AUTHORING.md#world-layout)).
   Name the entity after the layer. Leave every child unnamed.
3. On the arena's `RV_ZoneConfigurationComponent` set **Zone ID** (for
   example `chotain`). On the arena itself set **Display Name** and, if the
   venue needs it, **Minimum Players**.
4. Move the arena to the venue with the Move tool, then select it, press `V`,
   and draw the polygon on the terrain with the Vector Tool. Add, drag, delete
   and reorder points freely. Keep it closed and free of self-intersections.
   Spawn and no-spawn zone prefabs ship no points either, so their instances
   own every point they draw. (Prefab-owned points would resolve first and
   return after deletion on every load outside the open Workbench session,
   while play mode hides it; the world-free suites therefore assert the outline
   prefabs are empty, and the host refuses a zone whose prefab chain carries
   points with `spawn_zone_inherits_prefab_points:<zoneId>:<team>` or
   `no_spawn_inherits_prefab_points:<zoneId>:<matchup>`, logging
   `MS_AUTHORING event=shape_prefab_ships_points` with the prefab to fix.)
5. Expand the matchup child and drag its bot convene marker to where this
   matchup's fighting should centre, well inside the boundary. Each matchup
   has its own marker, so a second matchup in the same arena can centre
   elsewhere.
6. Add the teams. With the matchup child selected, drag
   `$MilSlopCore:Prefabs/Authoring/MS_MatchupTeam.et` beneath it once
   per faction (two to six). On each team pick **Team Prefab**
   (`Prefabs/Teams/MS_Team_US.et`, `MS_Team_USSR.et`, `MS_Team_FIA.et`, or
   `MS_Team_Survivors.et`),
   give it a distinct **Warmup Geo Marker Id** from the warm-up area, and set
   **Player Ratio** so the matchup's ratios sum to one (three teams: `0.34`,
   `0.33`, `0.33`; four teams: `0.25` each). Warm-up area `1` supplies marker
   IDs `1` through `3`, area `2` supplies `1` and `2`, and area `3` supplies
   IDs `1` through `4` for four-team matchups. Extra unassigned
   markers are inert. Teams are deliberately not part of the matchup prefab, so
   an arena that wants fewer factions simply adds fewer teams.
7. Select the matchup child. Its Matchup ID derives from the zone and mode
   (`chotain-timed-team-deathmatch`) unless you set one. Set **Rotation
   Order** if the arena should not simply sort by ID among equal orders and
   confirm **Warmup Area Id** names the area you chose. Then set
   **Activation** to `Enabled`.
8. Optional per-arena work:
   - Resettable props: tick **Enabled** on the arena's
     `MS_ArenaAutoContentComponent`. Add an `MS_ArenaPropsEntity` from the
     Create tab beneath the arena and keep ordinary vehicles, destructibles,
     items and replicated props beneath it,
     including inside organizational groups. No per-object component
     or marker is needed. With the layer unlocked, run **Refresh Arena Snapshot**
     after placing or editing props, then save the world and Play. The plugin
     refreshes structure and instance settings together; no automatic export
     or Workbench restart is required. Include the generated prefabs and
     metadata in the same change. See
     [arena content construction](../../MilSlopCore/docs/systems/arena-content/README.md).
   - Presentation: select the `Settings` child and edit the RainbowVeil
     component you want; unedited properties inherit `RV_DefaultSettings.et`.
     Edit shared appearance in that RV prefab. Existing arena or matchup
     overrides must be reset for those properties to follow shared changes.
   - Per-matchup presentation: expand the matchup and select its existing
     `Settings` child. Edit only what differs from the arena; reset a property
     to inherit again. Keep RainbowVeil settings on this child so each value
     has one place to edit.
   - Team spawns: set a team's **Spawn Mode** to `Authored Zones`, drag
     `MS_TeamSpawnZone.et` beneath that team, and fit it with the Vector Tool.
     Random-in-arena teams must own no spawn zones. Set a zone's
     **Allowed Spawns** to keep it for players only or bots only; a team
     needs at least one ordinary zone open to players, and one open to bots
     if it fields them.
     Set a zone's **Minimum Forest** or **Minimum City** to spawn only in woods
     or town; for a random-in-arena team, drag `MS_RandomSpawnFilter.et`
     beneath it. Edit mode lacks the sound map, so server start checks coverage.
     In the zone's **Spawn Settings**, select **Spawn Facing Direction** and
     aim its green arrow with the vertical-axis rotation gizmo at the first
     polygon point. This sets the solo infantry heading without moving the
     polygon or its vertices. Set **Maximum Batch Size** and **Batch Neighbor
     Distance** in that same group; batches face inward around their shared
     centre, while solo overflow uses the arrow heading. See the
     [VoroDeploy authoring guide](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_addons/VoroDeploy/README-TECHNICAL.md#author-an-arena)
     for policy precedence and placement validation.
   - Exclusions: drag `MS_NoSpawnZone.et` beneath the matchup and fit it.
   - Sky: set the matchup's **Time** and **Weather** overrides, or leave them
     at `Inherit` for the world default. See
     [match environment](../README.md#match-environment).
   - A second matchup for the same arena: drag
     `AL_Matchup_TimedTeamDeathmatch.et` beneath the arena, give it its own
     Matchup ID, add its teams, and configure it the same way.
9. Save the world. Reload it in Workbench before editing the layer files by
   hand, and re-check the `Teams` block is still first in `default.layer`
   after any Workbench save.

The shipping arenas are `Vanilla.layer` (`vanilla-ttdm`, order `0`),
`IslandedInAStreamOfStars.layer` (`islanded-in-a-stream-of-stars-survivor`, Survivor, order `1`), `Pils.layer`
(`pils-ttdm`, order `2`) and `SkauPoint.layer` (derived ID
`skaupoint-timed-team-deathmatch`, order `0`). All four enable automatic
gameplay-content capture on their arena roots.

`SaintPierre.layer` is an enabled four-faction matchup.
Its roster, native player loadouts, bot mappings, equal team ratios, and
warm-up area `3` marker assignments are connected. Its arena polygon,
convene marker, and per-team spawn zones are authored.
See [Saint-Pierre](arenas/SaintPierre/README.md) for its placement and activation
procedure.

## Snapshot directories

Set **Output Directory** on the arena's `MS_ArenaAutoContentComponent`, for
example `$MilSlopEveron:Prefabs/Generated/MilSlopEveron/Arenas/Chotain`.
Refresh creates the directory. Generated prefabs and metadata are ignored;
commit the authored world and its refreshed snapshot reference.

RainbowVeil settings are read from the arena and matchup authoring when Play
starts. Stop and restart Play after editing those settings; changing only
RainbowVeil settings does not require refreshing the content snapshot.

## Straight arena variant

A world-spanning straight wall uses `MS_ArenaEntityStraight` with
`RV_StraightWallConfigurationComponent` added as well: draw exactly two points
and leave **Is Closed** off. A closed arena uses `MS_ArenaEntityClosed` with
**Is Closed** on.
RainbowVeil rejects any used arena whose closure does not match its type.

Add one direct `MS_SpawnAreaStraight.et` child and draw a closed polygon for
spawn searches when any team can spawn arena-wide at random, including capacity
fallback. It is optional when every team stays within explicit spawn zones.
This bounds randomized spawns; team zones and exclusions still apply within it.
The current moving wall further clips the playable side.

Optionally add a `RV_StraightWallPath.et` child and rotate it to aim travel.
Move its points along the line and set speed and outgoing transition on each
point component. Add `RV_StraightWallPoint.et` children for more stages. The
farthest point is the finish; labels appear when the path is selected. Everon
triggers movement when the match goes live; the path's start delay begins there. See the
[straight-wall guide](https://github.com/ShelbyJenkins/milslop/blob/fc52dd6c69c6f6db6a43467c4f28d95fd8557705/enfusion_addons/RainbowVeil/docs/STRAIGHT_WALL.md).

## Path arena variant

An arena along a route uses `MS_ArenaEntityPath` with
`RV_PathZoneConfigurationComponent` added as well: leave **Is Closed** off and
draw an open line along the route. Its walls stand **Half Width** either side,
with flat ends at the first and last points and an arc around the outside of
each bend. A tight bend's inside wall cuts the corner.

The path sets its own **Outer Wall Offset**, which replaces Outer Bounds.
Where two stretches of the line come close, a hairpin's legs included, their
outer walls stop short of the middle and stand 0.1 m apart, each closer to
its wall than the offset. Once they stand at **Minimum Outer Wall Offset**
the walls pull in as well. The arena refuses to load where a stretch would
be left narrower than **Minimum Half Width**, and the log names the line
points either side of both stretches and the place
(`path_stretches_too_close:points_3_4_and_9_10:world=<x,y,z>`). The shared
extra walls, 30 m either side of the walls, do not fit a narrow route and
need disabling as in the other race arenas.

For more ground beside the route, such as a place to spawn, drag
`$RainbowVeil:Prefabs/Authoring/RV_PathBay.et` beneath the arena and move it
there. The arena grows a strip from the nearest point of the line to the
bay, the bay's **Half Width** either side and that far past it. A bay
anywhere but directly beneath a path arena stops the world from loading
(`path_bay_not_beneath_a_path_zone:world=<x,y,z>`).

## Verify

Build `MilSlopEveron` for both `PC` and `HEADLESS`, then host
`$MilSlopEveron:Worlds/MS_Everon.ent` with a live client before calling the
arena complete. Compilation proves only that the world loads; the
[validation rule](../../../../docs/development/validation.md) owns what counts as
proven.

Host `MS_EveronRuntimeValidation` in `MilSlopTestContent`, which inherits
Everon, to check that the loaded world compiles, that every compiled arena
owns its zone, spawn routing, matchups, runtime arena, and any bot marker its
mode requires, that the
compiled listing is sorted by order and ID, and that every matchup resolves a match
environment the world publishes. For the full enabled playlist, add
`-alValidateMatchLifecycle`, which loads the accelerated test configuration
and requires three complete host cycles. Run the
[runtime log gate](RUNTIME_VALIDATION.md) against the same session.

In the attended host run, verify:

- the host activates exactly the requested Zone ID and RainbowVeil publishes
  only that zone;
- the boundary, curtain walls, bot marker, spawn routing, rules, and
  presentation all follow the same match generation;
- every enabled matchup prepares, starts, completes, and tears down;
- rotation chooses a random first matchup and covers every compatible matchup
  before repeating, independent of entity or layer order;
- switching leaves no effects, actors, tasks, callbacks, reservations, or UI
  behind from the match that just ended; and
- join-in-progress receives the current world, mode, arena, ruleset, phase,
  and score state.

## Troubleshooting

For visual iteration without playing a match, use
[Workbench Preview](WORKBENCH_PREVIEW.md). It exposes Game Master and a debug
camera while applying the selected arena's environment and RainbowVeil effects.

- Use `Prefabs/Vehicles/Duckmobile/MS_Duckmobile.et` for the Duckmobile.
  It inherits the [Jumping Duckmobile](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_addons/JumpingDuckmobile/README.md)
  add-on's Duckmobile, which gives the workshop vehicle's slotted flowerpot
  multiphase destruction and runtime replication. The original flowerpot inserts into
  load-time replication when the vehicle spawns during world loading, which makes the server and client's
  initial item tables disagree. Vanilla, Pils, islanded in a stream of stars and Saint Pierre use this
  derived prefab.
  Keep the vehicle's resulting world scale at 1. Oversizing its replicated
  physics root can produce invalid client movement interpolation transforms.
  That add-on also supplies the audio, decoration, and material fixes.
  The Workshop NATO and USSR variants inherit the same vehicle; they do not
  resolve its material or suspension-audio errors. Avoid the author's
  `_BACKUP` and `BACKUP2` prefabs when placing new vehicles.
- A server-start failure names the rule: `enabled_arena_id_empty` means the
  Zone ID is blank on a used arena; `orphan_matchup` means a matchup landed
  outside any arena; `matchup_warmup_area_unknown` means the warm-up area ID
  does not exist; `random_team_has_authored_zones` means a spawn zone sits
  under a team whose spawn mode is still random;
  `authored_zones_team_has_no_bot_zone` means every ordinary zone of a team
  that fields bots is players only, and `authored_zones_team_has_no_player_zone`
  means every ordinary zone of a team is bots only.
- `Duplicate entity` in the Workbench log means a name repeats somewhere in
  the world. Blank the child's name or make it unique; the runtime ignores
  names.
- An arena that never rotates usually has its matchup still `Disabled` or has
  player limits that exclude the connected players.

Record acceptance evidence against the Mil Slop host path.
