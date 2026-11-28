# Pils

Pils is the third arena in the initial Mil Slop Everon playlist and the
authored acceptance arena for mixed team-spawn policies.

It is the arena entity in `Pils.layer`, which owns the canonical RV Zone ID
`pils`. The border, team-region, and no-spawn
vertices in the world are the authoritative Workbench-authored geometry; this
document does not duplicate their coordinates. The matchup's Walk Aboard
objective sends bots onto Adelaide's deck while the ship is stopped. Its
Player Helm setting is disabled, blocking player entry and AI piloting.

## Known issue

In Dock KOTH, US bots deploying on Adelaide sometimes stop at the
ship-facing gangway before reaching the shore objective.

## Authoring hierarchy

The arena holds its `Settings` child and the enabled `pils-ttdm` matchup,
which owns its Walk Aboard marker, the `MS_NoSpawnZoneEntity` shapes, and the
per-team `MS_TeamSpawnZoneEntity` polygons.

Types and ancestry are the source of truth, and the editor labels above may be
renamed without changing ownership or runtime identity. Read the current shape
from `Worlds/MS_Everon_Layers/Pils.layer` rather than from a diagram here;
one drawn by hand drifts as soon as someone moves an entity.

Pils is the mixed-binding case. US (`1`) and USSR (`2`) each bind two closed
authored polygons and wait for capacity; FIA (`3`) binds nothing and takes
random placement in the current overall polygon. That combination is content,
not scenario logic: any arena may bind any subset of teams. Region
priorities, exclusivity, capacity fallback, and the no-spawn scopes drawn here
are VoroDeploy behavior and are owned by the
[VoroDeploy README](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_addons/VoroDeploy/README.md).

Team and no-spawn polygons may cross the RainbowVeil inner border to make edge
coverage easy to draw without gaps.

Old `VD_` or `VDEP_` entity names may survive as editor labels; they are not
keys. Placement and spawn-policy logic must not branch on the literal ID
`pils`, because those outcomes derive from the compiled arena binding.

## Validation

The world-free VoroDeploy suite protects mixed bindings, multiple regions,
priorities, exclusivity, both no-spawn modes, cross-border authoring, boundary
buffering, and per-team capacity behavior. It does not establish that the
authored Pils arena works in game. A live Pils run with a connected client
is still required.

In a focused host run (run with `-logLevel debug`; each client and the server
have their own threshold), correlate every committed `MS_RESPAWN event=placed`
position with its SaltLine team and structured result:

- team `1` reports `teamSpawnAreaApplied=1` and remains in a US region;
- team `2` reports `teamSpawnAreaApplied=1` and remains in a USSR region;
- team `3` reports `teamSpawnAreaApplied=0` and remains in buffered Pils;
- random routes never enter either no-spawn polygon;
- bound US/USSR routes may enter the `BLOCK_GENERAL_RANDOM` exclusion but never
  the `BLOCK_ALL_SPAWNS` exclusion; and
- ordinary capacity waiting never reports overall fallback.

These need a live run with a connected client; none has happened yet.
