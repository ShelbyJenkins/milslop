# Aggressive Loitering Service Setup

AL match rules are authored on each `AL_MatchupEntity`; the Everon
assembly composes its runtime components in `GameMode_MilSlop_EveronModes.et`.
Core configures each matchup's teams and warm-up before AL is activated.
See [server configuration](SERVER_CONFIG.md) for combat policy.

## SaltLine team selection

`SL_TeamSelectionComponent` uses `GEOGRAPHIC` for each heat's batch lock.
Core owns the warm-up boundary: it resets SaltLine at
`PREPARING` entry, configures the world-authored signals, samples staged player
positions, and locks the roster at the `STARTING` boundary. Ordinary initial
and locked late-join assignments still enter through `AssignSingle`.

| Field | Current value | Meaning |
| --- | --- | --- |
| `MaximumTeams` | `6` | Core permits up to six configured definitions; each AL entry selects two through six. |
| `UseProfileConfigOverride` | `0` | SaltLine's standalone profile loader stays off; Core applies each entry's authored team configuration. |
| `RestoreActiveRejoinTeam` | `1` | During the current heat, a reconnect claims the player's previously assigned SaltLine team before normal balancing. |
| `ReserveActiveRejoinSlot` | `1` | During the current heat, a disconnected player's prior team slot remains reserved against other human assignments. |
| `PreferDifferentTeamFromHistory` | `0` | Historical assignments do not bias balancing. |
| `MaximumHistoryEntries` | `16` | Bounds retained assignment history. |
| `RandomizeAutoAssignmentOrder` | `1` | Auto-assignment order is randomized. |

AL accepts two through six distinct configured native faction keys, including
custom factions. US, USSR, and FIA are ordinary default content. A team omitted
from one entry remains available to later entries; participation and order are
fixed for a match. The [team composition contract](../systems/salt-line/TEAM_REGISTRATION.md)
owns the cross-system requirements and validation limits.

The existing bot resources are now authored as `m_aTeamCharacters` entries on
`AL_BotPopulationComponent`, each with `m_sFactionKey` and
`m_rCharacterPrefab`, or an optional `m_rCharacterCatalog` pointing to a native
CHARACTER catalog. A catalog takes precedence and is sampled uniformly for each
spawn/refill; every enabled entry must have the configured affiliation. Invalid,
empty or duplicate pools fail preflight, without a single-prefab fallback.
The default US/USSR/FIA entries retain their prior rifleman prefabs. The optional
SURVIVORS mapping uses Core's 24-preset combat catalog; that mapping does not
activate the team or change any playlist. A selected team only requires an entry if its population
policy includes bots. Human loadouts still come from the native loadout manager;
AL does not add loadout profiles or equipment selection. Preflight checks
native affiliation, including eligible random character variants.

Which of these roster teams a match seats â€” and each team's player ratio,
soft limit, and bot counts â€” is authored per matchup in the world
(see the [arena guide](../../../MilSlopEveron/docs/ADD_ARENA.md)).
The Mil Slop world root is the single authored player maximum and must
match the mission header and dedicated server `game.maxPlayers`. Per-team
human seat limits are apportioned from that maximum over
the entry's authored player ratios by largest remainder; the shipped
`0.34/0.33/0.33` split at maximum `30` derives `10/10/10`. Each match
prepare applies the entry's team set to SaltLine: while the previous roster
is still locked the configuration queues and activates at SaltLine's
warm-up reset, ahead of geographic-signal configuration. Runtime JSON
cannot override any per-team population value (schema `8`).

The first prepare follows this same path. Service initialization does not
enable every catalog team or select the lowest-ID warm-up area. A two-team
entry can use a two-marker area while the world catalog also contains FIA
and unrelated teamless warm-up areas. The VoroDeploy warm-up contract and
geographic readiness are checked against the selected entry on every match.
Preparation retries neither reapply the team set nor repeat SaltLine's reset.

SaltLine owns logical slots only. `AL_BotPopulationComponent` realizes desired
slots as the configured character actors and reports presence through `SetBotActorPresent`.
With `H` assigned players, the desired count is `max(7 - H, 0)`. A lower
target never deletes a living actor: SaltLine reports the difference as
retirement debt, and deaths go unrefilled until that debt reaches zero.

## Shared geographic deployment authoring

`MS_GeoDeploymentComponent` is installed by the reusable AL game-mode prefab
and stages warm-up in one of the world's Core-owned warm-up areas. Warm-up
areas are MilSlopCore world objects: a single `WarmUpAreas` group
(`MS_WarmUpAreasGroupEntity`) directly beneath the Mil Slop world root
holds one or more `MS_WarmUpAreaDefEntity` children. Entity names are editor
labels; an area's identity is its positive integer `Warmup Area Id`, unique
world-wide. The group is scenario-wide and appears once in the Everon world;
adding an Everon arena does not duplicate it.

In Workbench, copy an existing area beneath that `WarmUpAreas` group, or place
`MS_WarmUpAreaDefEntity` there from the Create tab and tick **Is Closed**; an
area is never a prefab instance. Give it a unique positive id, reshape its
closed polygon around the staging site, and position its fallback sample.
Move its geo markers (`MS_WarmUpAreaTeamGeoMarkerEntity`) with the site, add
or remove them as the consuming rulesets require, or remove all of them to
assign teams automatically (exactly one marker is rejected because one point
is not a choice).

Each area is a closed VoroDeploy teamless polygon with a fallback geographic
sample, published to VoroDeploy as its own spawn arena under the
`ms_warmup:<id>` key. The polygon has exactly one job: define that area's
staging zone. It is not a combat-arena boundary and does not assign a player
to any named team. VoroDeploy chooses each point and performs containment,
ground, clearance, spacing, and final placement.

Geo markers (`MS_WarmUpAreaTeamGeoMarkerEntity`) carry no team identity â€”
only a positive `Warmup Area Team Geo Id`, unique within their area (ids may
repeat across areas, since each area's marker set is independent). Which team
stands at which marker is the matchup's decision: every team beneath a
matchup carries a `Warmup Geo Marker Id` naming a marker of the matchup's
area, distinct within the matchup. Markers may be placed anywhere reachable from staging.
SaltLine ranks each player's committed and subsequently sampled position by
horizontal distance to those exact points. Staying in the staging area is
valid input and leaves SaltLine to resolve the balanced capacity fallthrough;
moving nearer a marker raises that team in the player's geographic ranking.

Each match stages in the area its matchup names through the matchup's
`Warmup Area Id`. Compilation fails when that id is unset or names no authored
area. For areas with markers, compilation also rejects participating teams
whose geo assignments are unset, unknown, or shared with another team.
Markerless areas ignore geo assignments and use SaltLine automatic assignment. Authority resolves
the matchup's area and team-to-marker assignments from its own compiled world
during host prepare, replicates the selection so clients present the same
smoke and camera, and fails the match closed if the named area is missing or
its geometry is invalid.

Each team definition owns its resolved display color and optional
`selectionSmokeEffect`. During `PREPARING`, AL spawns that effect at the
matching point marker and removes it outside warm-up. The checked-in US, USSR,
and FIA particle resources deliberately own their color lifecycle in the
particle editor; do not duplicate color-tint logic in AL. Adding another
supported roster team to an entry requires team metadata, a geo assignment,
and a smoke resource.

The authority also orders a TastyWax mortar flare above each active smoke
marker, using SaltLine's resolved team display color before firing. This runs
on dedicated servers as well as local hosts; clients receive the same native
flare through replication. It deploys 100 m above the smoke position after the
native one-second delay, descends and burns for 60 seconds, then the marker
orders another drop. The next drop retains that one-second deployment delay.
There is at most one active flare per marker, with no additional smoke palette
or material. Flares run throughout warm-up, including daytime; the existing
team-marker presentation checkbox controls both smoke and flares.

Changing the warm-up area, retiring a team, changing its display color, or
leaving warm-up removes the old flare and any pending drop. Teamless warm-ups
and disabled teams produce neither marker effect. Ordinary roster/countdown
metadata updates preserve flares already in flight.

Every combat round starts with one mortar flare above each enabled spawn zone
of each team in the matchup, in that team's SaltLine display color. The
authority orders the drops once, when the round enters `STARTING`. Each flare
sits above a ground point inside its zone, deploys 100 m up after the native
one-second delay and burns for 60 seconds; nothing replaces it. A
random-in-arena team has no spawn zones, so it gets no flare. Round teardown
removes any pending drop or flare still in flight. The warm-up team-marker
presentation checkbox does not affect these flares.

During `PREPARING`, RainbowVeil retains the host-selected arena but
replicates its runtime snapshot as `CLEARED`. Rules, markers, curtains, smoke,
and public active-arena VoroDeploy queries therefore remain inactive in
staging; the selected warm-up area's VoroDeploy arena uses its own
scenario-owned polygon override. The geographic roster must lock and validate before an authority-only
retained query exposes the selected active arena to the round-start
coordinator. The [match lifecycle](systems/match/README.md#preparing-and-starting) owns body
retirement, RainbowVeil restoration, and the combat-placement barrier; keep
that ordering there instead of duplicating it in world setup instructions.

## Warm-up loadout

`MS_WarmupLoadoutComponent` is installed by the same reusable game-mode prefab.
Core leaves it disabled, so players stage in their faction loadout. A world
that enables it names the neutral staging character every warm-up body is
spawned from, so the staging area carries no team color while SaltLine is
still sampling geographic intent. The outfit and unarmed NATO kit are authored
on that prefab, not applied at runtime; substitute a child prefab in the
authored field or use the per-player host hook. Mil Slop: Everon enables it,
requires the per-player hook and selects its MEN or WOMEN character from OPZO
gender, with an identity-colored shirt or jacket. The
[warm-up loadout design](systems/players/warmup-loadout/README.md) owns the
profile and its rationale.

## Mil Slop teams and SaltLine faction integration

Aggressive Loitering inherits Mil Slop Core's reusable faction-team
game-mode base. It contains no local team definitions or mappings. Core's
world-level `Teams` configurator supplies the active reusable team prefab
instances and their native faction keys to SaltLine before assignment
starts.

`MS_FactionIntegrationComponent` is enabled on the inherited game mode in Hide mode.
Aggressive Loitering does not expose the optional team-selection screen; SaltLine
uses warm-up position as the team-choice input, then `MS_SpawnLogic` commits
the geographic result to the adapter. `m_bDisablePlayerGroupManagement` is
`1`, so SaltLine also hides
and disables the base-game playable-group menus and rejects player-initiated
group creation, joining, movement, invitations, and group-attribute changes.
Aggressive Loitering's unregistered AI-only bot groups remain available.

| SaltLine team | Engine faction | Display metadata |
| --- | --- | --- |
| `US` | `US` | United States, navy; Core `MS_Team_US.et` |
| `USSR` | `USSR` | Soviet Union, deep red; Core `MS_Team_USSR.et` |
| `FIA` | `FIA` | FIA, forest green; Core `MS_Team_FIA.et` |

The adapter applies the faction identified by the team key to controller and character affiliation,
rejects client-originated vanilla faction changes, and reconciles spawn,
reconnect, observed-change, and periodic lifecycle points. In a test world, add
`MS_DeploymentValidationComponent` to the game mode and enable **Validate faction
integration** in Workbench. It issues an alternate-faction request, verifies the
committed faction remains unchanged, injects a controller mismatch, and verifies
repair. Use a matchup with multiple participating factions.

## Damage scoring, match lifecycle, and HUD

`AL_TeamScoreComponent` owns one coherent authoritative mode snapshot. Its
authorable surface is deliberately small: match timing and the elimination
bonus are not editable on the component, because the resolved AL server
configuration (the selected matchup's rules, or their JSON/CLI override)
replaces them before any match initializes. Author those values on the
matchup.

| Field | Current value | Meaning |
| --- | --- | --- |
| `m_rScoreHUDLayout` | `UI/layouts/MS_MatchHUD.layout` | Compact top-center timer and score display. The presenter fills two to six generic slots in the selected match's replicated team order. |
| `m_rTestLifecycleConfig` | `Configs/Testing/AL_MatchLifecycleTest.conf` | Official lifecycle test preset selected by `-alUseTestLifecycleConfig` or the self-validating `-alValidateMatchLifecycle` run. |

The three integer totals initialize to zero for each explicit heat. Applied
enemy health loss is normalized to 100 points and each accepted event is
rounded up before being added. Scores accumulate until the live deadline; the
HUD leader and final tie decisions use those same totals. The component exposes
read-only state to clients; score and phase mutations remain server-only.

The checked-in test preset is `3 / 60` for starting and live.
The Everon host separately supplies the ten-second result interval. Use
`-alUseTestLifecycleConfig` for accelerated timings alone. Use the single
`-alValidateMatchLifecycle` flag for the official three-cycle live test; it loads
the preset automatically, exercises the lifecycle rules, and emits an
`AL_LIFECYCLE_VALIDATION event=summary` result. Do not rewrite the production
prefab to shorten a run. Authority logs the selected source and the combat
start and live durations through `AL_MATCH event=lifecycle_config` (run with
`-logLevel debug`; each client and the server have their own threshold). The
full command and pass/fail contract are in
[match lifecycle live validation](systems/match/VALIDATION.md).

## Server-level player body identity

AL contains no OnePointZeroOne component,
selection policy, catalog, or adapter call. Player identity is orthogonal to
the mode: the concrete Mil Slop game-mode composition owns one OPZO
component with its distributed default `101 / 100` men/women shares,
profile-settings path and the catalog its world registers. The assembly's
adapter forwards
generation-tagged opaque identities resolved by SaltLine; OPZO does not audit,
kick, or reject spawns.

That component remains alive while Mil Slop tears down and rotates match
modules. A SaltLine-identified player's first assignment therefore remains stable
across every mode on the same running server and is discarded on process
restart. See the [Everon assembly README](../../../MilSlopEveron/README.md#server-level-player-identity)
for the authoritative configuration. AL publishes bot actor lifecycle events;
the assembly adapter may apply default OPZO bot profiles by SaltLine logical
bot key without putting cosmetic policy in AL's gameplay code.

## Aggressive Loitering physical population

`AL_BotPopulationComponent` authors only its resource references (group,
per-faction characters, waypoint). Its six numeric policy values â€” refill
delay, spawn interval, reconcile interval, diagnostic cadence, waypoint
radius, and combat-waypoint spread â€” come exclusively from the Aggressive
Loitering server configuration (the world root's pacing and the matchup's
rules, or their JSON/CLI override) and are applied before population starts.

The character, group, and waypoint resources are vanilla. Capacity is not
duplicated here; SaltLine remains the only roster-capacity source of truth.
Spawn geometry is not duplicated either: both bots and humans submit through the
sibling `VDEP_SpawnServiceComponent`, which resolves with
`VDEP_SpawnGeometryComponent` and synchronously materializes one actor at a time.
Dead actors are released to Reforger's native garbage system. The concrete
world host owns the shared corpse, loose-item, and vehicle lifetimes.

## RainbowVeil visible boundary

| Field | Current value | Meaning |
| --- | --- | --- |
| scenario world / mission | `MS_Everon` in `MilSlopEveron` | The world assembly owns scenario and arena content. |
| `Vanilla.layer` arena | Zone ID `vanilla` | First Everon arena in the initial Mil Slop playlist. |
| arena origins and transforms | authored per arena in the world | Applied to each arena's local polygon anchors and its center-default bot-convene marker. Read them from `MS_Everon_Layers/default.layer`; they move when someone drags an arena. |
| typed `Bot Convene` or `MS_BotBoardVehicle.et` child | One movable marker beneath each matchup | Belongs to the nearest matchup and supplies that matchup's combat center, so two matchups in one arena may centre differently. The [Board Vehicle variant](../../README.md#bot-boarding-objective) approaches the exact marker and boards a configured vehicle; it must lie inside the playable area. The entity name is only a label. Near-edge scatter and accidentally exterior markers are projected back into the playable interior. |
| `IslandedInAStreamOfStars.layer` arena | Zone ID `islanded-in-a-stream-of-stars` | Second Everon arena in the initial Mil Slop playlist. |
| `Pils.layer` arena | Zone ID `pils` | Third production arena and mixed-team-spawn acceptance venue. |
| `RV_PlayZoneComponent` | host-selected arena binding | The single provider activates the arena selected by MilSlopCore. |
| matchups | explicit order `0`, `1`, `2` for Vanilla, islanded in a stream of stars, Pils | Matchups inherit world, mode, and arena IDs. Sibling, entity, and layer order have no runtime meaning. |
| `VDEP_SpawnGeometryComponent.m_PlayArea` | `MS_VoroRainbowVeilPlayArea` | AL-owned adapter over the provider snapshot; contains no geometry of its own. |
| per-matchup spawn authoring | Pils and islanded in a stream of stars teams bind authored zones; FIA is explicit random-in-arena everywhere; overall boundary buffer `3 m` by default | `MS_VoroRainbowVeilArenaAuthoringSource` publishes one VoroDeploy arena per effective playlist entry, keyed `ms_entry:entryId`, from the entry's compiled team bindings and no-spawn shapes; no authored VoroDeploy arena ID or Mil Slop arena record is required. |
| `Curtain / Boundary / Outer Bounds` | `100 m` | Defines the logical 100% point and the distance at which every arena's outer wall is generated. |
| `RV_ZoneConfigurationComponent` on each arena | zone identity | The arena entity is the RV zone; a matchup overrides presentation through its Settings child. See [shared settings authoring](https://github.com/ShelbyJenkins/milslop/blob/fc52dd6c69c6f6db6a43467c4f28d95fd8557705/enfusion_addons/RainbowVeil/docs/SHARED_DEFAULTS.md). |
| `Chromatic Aberration / Enabled` | `true` | Enables client-local chromatic aberration. |
| `Chromatic Aberration / Start / End` | `-14% / 100%` | Begins inside the boundary and reaches full power at Outer Bounds. |
| `Chromatic Aberration / Maximum Power` | `0.012` | Zone power composes with native morphine using `max`. |
| `Vision Darkening / Enabled` | `false` | Progressive blackout is intentionally disabled for this scenario. |
| `Radio Range / Enabled` | `false` | Carried-radio attenuation is intentionally disabled for this scenario. |
| `Bleed / Enabled` | `true` | Enables the server-owned native bleed rule, driven continuously by the unified boundary percentage. |
| `General / Server Player Tick Interval` | `250` | Server distance/bleed evaluation cadence in milliseconds, shared by bleed and radio range. |
| `m_sBleedTorsoHitZone` | `Chest` | The one centralized native bleed source. |

Smoke, glints, and chromatic aberration are client-local presentation.
Chromatic aberration returns to normal immediately on re-entry, death, camera
loss, or teardown. Vision darkening, radio attenuation, and radio static are
intentionally not enabled in Aggressive Loitering.

The separate bleed component tracks connected players, uses an occupied
vehicle's root position when applicable, and changes only its centralized
native Chest bleed. Its zone contribution increases continuously from `0%` at
the boundary to `100%` at Outer Bounds and is added to any pre-existing Chest
bleed. None of these components affects AI, movement, respawn, scoring, or
match termination.

To add another arena, create a layer named after it and add the arena there
as [Add an arena to Everon](../../../MilSlopEveron/docs/ADD_ARENA.md)
describes. Set the Zone ID on the arena's
`RV_ZoneConfigurationComponent`, set its Display Name, reshape the polygon,
and enable the matchup. Matchup activation determines arena usage; there is
no separate RV authoring-enable flag. Do not add an ID to a bot marker,
VoroDeploy record, Mil Slop catalog, entity name, or runtime configuration. The
rules are in
[arena and matchup authoring](../product/AUTHORING.md)
and the Everon procedure in
[Add an arena to Everon](../../../MilSlopEveron/docs/ADD_ARENA.md).

## Required dependencies and validation

`MilSlopCore.gproj` packages AL, OnePointZeroOne, and the shared services,
including SaltLine and their Base Game, RainbowVeil, VoroDeploy, and
Mil Slop Content dependencies.
The Everon project depends on Core and supplies terrain-specific content.

After changing a setting, run the guarded Workbench build and follow the
nonvisual procedure in
[bot population validation](systems/ai/bot-population/VALIDATION.md).
