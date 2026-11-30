# Warm-up areas

Mil Slop Core owns both warm-up authoring and its runtime lifecycle.
`MS_WarmupService` configures the selected matchup's teams, runs geographic
selection for areas with markers or automatic assignment for markerless areas,
admits neutral bodies, publishes the countdown, and retires those
bodies before gameplay begins. It calls no concrete game mode. Shared spawn,
loadout and presentation services remain reusable by gameplay modules.

The world root's `Warmup Seconds` sets the default countdown. A matchup may
override it. The shared SaltLine component sets team assignment randomization.

## Personal radios

Every warm-up and every matchup with a single `FFA` pool issues a personal
AN/PRC-68. Other carried radios switch off and drop with their contents.

**CH1** stays on your number. **CH2** starts there and can tune to a friend or
group. The server keeps your dial through respawns, rounds, reconnects, and
scenario reloads. Your client remembers the selected channel between rounds.

The server picks an unused number at random. When all 361 are reserved, it
immediately reassigns the number of the player who has been offline longest.

## World hierarchy

One `WarmUpAreas` group (`MS_WarmUpAreasGroupEntity`) sits directly beneath
the Mil Slop world root, holding every `MS_WarmUpAreaDefEntity`:

```text
MilSlop                            MS world root
`-- WarmUpAreas                       exactly one group per world
    `-- WarmUpArea                    closed polygon, int Warmup Area Id
        |-- Geo markers               MS_WarmUpAreaTeamGeoMarkerEntity, int ids
        `-- props_warmup_<id>          GenericEntity with Hierarchy
            `-- Props and scenery     ordinary authored prefabs
```

- **`MS_WarmUpAreaDefEntity`** is the staging polygon players spawn inside
  before a match, plus a local-space fallback geographic sample. Its
  `Warmup Area Id` must be positive and world-unique; zero is unset and fails
  compilation.
- **`MS_WarmUpAreaTeamGeoMarkerEntity`** is an addressable signal point. Its
  `Warmup Area Team Geo Id` must be positive and unique within its area (ids
  may repeat across areas). Markers may sit anywhere, including outside the
  polygon — they are pure horizontal-distance signals. Zero markers makes a
  markerless area with automatic team assignment; exactly one is rejected,
  because a single point cannot be chosen by comparing distances.

Author a new area by copying an existing one or placing
`MS_WarmUpAreaDefEntity` from the Create tab; an area is never a prefab
instance. Name only the area itself.

## Rebuilding warm-up content

Warm-up areas use the same [content snapshots](systems/arena-content/README.md)
as arenas. Place gameplay prefabs and decorative scenery beneath the area, directly or inside
organizational groups. Enable its `MS_ArenaAutoContentComponent` and choose an
existing output directory in the owning world add-on. Individual props need no
extra component. Configure and enable the area itself after placing its
polygon and markers.

Everon's existing areas use `props_warmup_1` and `props_warmup_2`, matching the
plain `props_*` organizational groups used by arenas. Place props and scenery
inside the area's group, with geo markers alongside it. For a new area, create
a `GenericEntity` with a `Hierarchy` component and a unique `props_warmup_<id>`
name. Start it at local position and rotation zero, scale one, so reparenting
existing props can preserve their local transforms. Group transforms compose
with the area and prop transforms; the snapshot builder still creates each
captured assembly as an independent object owned by that warm-up.

The existing **Refresh Arena Snapshot** command also accepts a selected warm-up
area or one of its props. Use **edit → Refresh Arena Snapshot → save → Play**
after structural or instance-setting edits, following the same procedure as
arena content. The plugin refreshes the complete area; editing does not trigger
automatic exports, and refreshed content needs no Workbench restart. Include
generated resources with the authored world changes. Runtime preserves authored world
transforms, including scale; it does not ground vehicles or props.

Everon validates all managed warm-up areas before retiring any originals,
including areas unused by the playlist and disabled areas with automatic
capture enabled. Both authority and clients remove their original content.
Only the selected area's fresh instances are built for each warm-up. A stale
snapshot in an unused managed area also blocks startup: leaving its originals
in place could obstruct a combat arena that overlaps it.

Warm-up props, bodies and equipment belong to `m_WarmupEntities`, separately
from the combat registry. Compatible props join the Warmup logical layer.
Ownership follows entities that move outside the polygon, dropped inventory
and supported destruction replacements. Polygons, settings and team geo
markers remain available as configuration. Unlike arena capture, warm-up
capture includes decorative prefab assemblies and directly authored scenery.

| Stage | Warm-up content | Combat content |
| --- | --- | --- |
| PREPARING | Build the selected area, then admit players | Not built |
| STARTING: retirement | Close admission, preserve selection samples, release occupants and retire player bodies | Not built |
| STARTING: cleanup | Dispose the warm-up registry and verify authority and connected clients | Not built |
| STARTING: deployment | Absent | Build, then evaluate spawn locations and deploy players and bots |
| LIVE | Absent | Present |
| TEARDOWN | Dispose any interrupted or remaining warm-up content | Stop producers, dispose and verify removal |

The host publishes a generation and revision with the retired replication IDs.
Clients clear local originals and selection effects, check those IDs are absent,
then acknowledge through their player controller. A client joining during
retirement receives the current receipt; disconnected controllers do not keep
the barrier pending. Players without a warm-up position sample receive the
area's configured fallback for geographic team selection; existing final
samples remain unchanged. The host's start deadline includes retirement, peer
verification, construction and deployment. Failure follows normal teardown;
combat waits for cleanup to finish. Surviving entities remain owned and keep
cleanup pending. If teardown reaches its deadline, rotation stops with ownership
retained and the server closes. The deletion receipt includes every owned
replicated entity. See
[survivor validation](systems/match-ownership/validation.md#ms-own-survivor).
Closed registries reject late spawn callbacks. The next cycle always creates a
fresh warm-up scope.
Spawn admission also re-establishes any assignment cleared by SaltLine's
warm-up reset before requesting a player loadout; a cached faction from an
interrupted match is insufficient.

### MS-WARMUP-CONTENT-LIFECYCLE

Use the full Everon world with a dedicated server and one connected client.
Use a combat arena overlapping the selected warm-up area and another unused
warm-up area. Include decorative scenery, a vehicle and inventory. Rotate
through both areas, including consecutive matches using the same area. Move a
vehicle outside its polygon, drop equipment and destroy a supported prop.
Require one copy of selected content during warm-up and no warm-up content from
either area before combat construction or placement. Combat props and unrelated
map objects must survive. On return, require fresh transforms and undamaged
instances; configuration markers must still support deployment and selection.

Keep the previous generation's replicated object IDs until cleanup is observed;
all must disappear on both peers before `MS_ARENA_BUILD event=started` in the
ordinary case (run with `-logLevel debug`; each client and the server have
their own threshold). A surviving entity must block that event and the
following LIVE phase, as exercised by MS-OWN-SURVIVOR.
Leave a player in a vehicle at the end of warm-up and require native compartment
exit before body retirement. Join and disconnect during cleanup; verify that
the host waits for connected clients and can proceed after a disconnect.
Interrupt a partial warm-up build and hold cleanup past the configured start
deadline. Require cancellation and verified cleanup before another match. If
cleanup also exceeds the teardown deadline, require a blocked TEARDOWN and no
subsequent match. Missing or mismatched snapshots, including unused managed
areas, must reject startup before originals are retired. A fresh client joining
during combat must also see no replicated or nonreplicated warm-up originals.

## Validation

`MS_WarmUpAreaCompiler.CompileWorld` compiles every enabled area and fails
closed on structural mistakes: a second group or one outside the world root,
misparented areas or markers, unset or duplicate ids, invalid polygon
geometry, or a single-marker area. A world with
no `WarmUpAreas` group compiles to an empty list, which is valid — not every
world stages warm-ups.

`MS_MatchupCompiler` invokes this compiler for the shared world catalog.
Each matchup names its area. For areas with markers, participating teams must
reference distinct marker IDs. Markerless areas ignore those references and use
SaltLine automatic assignment with the matchup's existing team ratios; they
require no fallback position, position samples, or selection smoke. Invalid authoring fails assembly
compilation before any mode starts.
