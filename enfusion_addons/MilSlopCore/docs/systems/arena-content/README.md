# Arena content construction

Enable `MS_ArenaAutoContentComponent` on an arena to rebuild its authored
props, including decorative scenery, for each match. Keep placing and editing ordinary prefabs in
the arena's props group, directly or in organizational groups (see
[the arena tree](../../product/AUTHORING.md#the-arena-tree)). Workbench captures their
instance settings into generated spawn prefabs; each match creates fresh,
independent objects at the authored world transforms. Individual props need
no added component or replacement marker. Server startup and Workbench's
**Validate Server Startup** require enabled Arena Content on every arena with
authored props, including arenas outside the rotation.

Refresh converts enabled native `Tree` and `SCR_DestructibleEntity` scenery
to component-based destruction in the snapshot, including inherited composition
members. Keep placing the normal prefabs; no manually maintained variant is needed.
Refresh also switches on the multiphase destruction, and its replication, that
base-game props inherit switched off, for every fixed prop and composition
member. A free-moving prop keeps what it has, since it would break on contact,
as does a prop whose placement sets **Enabled** on its destruction component.

A MotorPool pad ignores an arena's fixed scenery in its clearance box, as it
ignores map-loaded scenery, so a pad can sit under a net or beside a tent.
Free-moving props still block it. Server startup and **Validate Server
Startup** check pads placed among the props.

The same component, exporter, and builder also serve [warm-up areas](../../WARM_UP_AREAS.md).
Their props join the Warmup logical layer and a separate warm-up registry. The
world assembly builds the selected warm-up before player preparation. Combat
construction waits until warm-up players and content have been retired and
clients have acknowledged cleanup.

The scanner includes vehicles, replicated roots, inventory items, damageable
objects, destructible buildings and multiphase destruction components. It also
captures native assemblies with gameplay children, such as a building with
doors. Native prefab children retain their assembly; gameplay children added in
the map become separate roots only if they move on their own, as characters and
dynamic bodies do, so a crate or anchor on a ship stays with it. Matchups, settings,
nested arenas, warm-up definitions, team geo markers, and
explicit Content markers are excluded from discovery.
Both arenas and warm-up areas capture decorative assemblies and directly
authored scenery. Decorative children stay inside their captured assembly;
added gameplay children that move on their own become separate placements. Discovery follows ancestry,
so nearby terrain objects outside the arena tree are not captured.

## Refreshing authored snapshots

Refresh and save the snapshot after editing an area. See
[snapshot refresh](SNAPSHOT-REFRESH.md) for the Workbench commands and build steps.

At startup the assembly discovers the same props, requires a saved snapshot
whose placement identities match them one for one and whose generated prefabs
load under their saved identities, and only then removes originals. Missing or
stale snapshots refuse startup with a reason identifying the problem. After
the whole assembly is accepted, the authority retires originals for every
managed arena and warm-up area, including disabled arenas and those excluded
by Solo. Clients retire their local authored copies too. Unused areas do not
need valid snapshots to retire their originals. The runtime builder creates
only the selected warm-up or combat content, using the same generated prefabs
on server and clients, including their authored component overrides.

Arena and matchup previews retire every managed area's originals and build only
the selected arena. **Base World Only** removes arena and warm-up props even
where snapshot capture is disabled and builds no replacements.
This isolation begins after startup capture and retirement: Enfusion still
instantiates the authored world first. It does not eliminate initial loading
of inactive props. Terrain objects outside managed area trees are unchanged.

Generated roots have runtime replication and no organizational physical
parent. The builder preserves authored positions, rotations and scale; it
does not ground props automatically. Native building destruction's spawned
ruins inherit the source object's match registry, so they leave with that
match. Client-local particles, small debris, terrain vegetation and arbitrary
prefab scripts that spawn later objects are outside this integration.

## Explicit placements

An arena can also own a Content group containing prefab-placement markers. The
markers describe what to create and where to place it; each selected match
builds fresh gameplay objects from those definitions. Arena and group
transforms compose in authoring. Runtime objects are spawned independently at
the resulting world transforms.

Drag Core's `MS_ArenaContent.et` beneath the arena, then add
`MS_ArenaPrefab.et` children and select each child's gameplay prefab. Use
nested Content groups to move or rotate a set of placements together. A group
or placement's own enable checkbox controls whether it participates. Save a
populated Content group as a prefab to reuse that layout in other arenas.

The markers are editor boxes, not live copies of their gameplay prefabs.
Inspect the actual objects in a hosted session when fitting the layout.
Use derived gameplay prefabs for inventory, damage, materials and other
settings; the marker owns only inclusion, the prefab reference and placement.

Keep Content groups beneath the arena, outside its matchups. Everon's compiler
discovers them in the arena tree and ignores matchup subtrees, so every
matchup at that arena receives the same content. A placement needs a Content
group above it; within Content groups, children must be further Content groups
or prefab placements. Disabled groups are skipped before their children are
validated.

Each placement is one independent object or an ordinary native object
assembly. Keep independent characters, vehicles and physics props in separate
placements. Native internal parts and inventory keep the hierarchy their
prefab requires. Do not place an existing physical wrapper around multiple
dynamic objects and expect the builder to flatten that prefab.

## Construction and ownership

Compilation captures each enabled placement's full world transform and
resolves its prefab resource. A new builder reads those immutable definitions
for each match. The host polls warm-up construction during PREPARING and combat
construction during STARTING after verified warm-up disposal. Both use a bounded
number of spawns and elapsed time per poll. Mode preparation follows the warm-up
build; combat placement follows the combat build. One expensive native prefab creation cannot be
interrupted midway, so the elapsed-time limit prevents starting further work
after that call returns.

Every object enters the [match registry](../match-ownership/README.md) before
being exposed to other gameplay. The root must have working replication and
remain physically unparented. Save gameplay prefabs in Workbench so their
entity IDs are serialized consistently for server and client. Compatible
editable prefabs join the Arena
logical layer. Native objects whose editable component does not allow that
membership still belong to the registry. To require visible logical grouping,
use a shared prefab whose editable flags and native interaction permit it;
do not change physical-hierarchy flags on the server alone.

A failed spawn or replication check fails the corresponding construction step. Closing the match
prevents further builder work; deactivation cancels the builder before the
registry disposes partial or completed content. Nothing queues an independent
builder callback past that lifetime. Objects moved, damaged or already deleted
during play do not alter the next match's captured definition.

This reconstructs the captured arena content. Terrain, buildings outside the
arena's captured tree, navmesh baking, arbitrary destruction debris and objects
spawned by a prefab's own later callbacks need their respective systems or
explicit registry integration.

See [live validation](validation.md) for reconstruction, transforms,
replication and cancellation.
