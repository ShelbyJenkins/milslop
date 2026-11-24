# Zone Geometry

Everything RainbowVeil knows about *where* the arena is. Footprints and boolean
composition are pure maths over a position, with no world or membership state.
Terrain-relative vertical bounds receive surface height through an injectable
reader. That separation keeps the complete geometry contract testable without
launching a world.

## The one method

```enforce
float SignedDistance(vector position);   // < 0 inside, > 0 outside, metres
```

Every shape implements it. `Contains(p)` is `SignedDistance(p) <= 0`.
`DistanceToEdge(p)` for a point known to be inside is `-SignedDistance(p)`.

## Inner and outer bounds

The user-authored shape is the logical inner bound at signed distance `0`.
**Outer Bounds** is one canonical distance in metres, authored under
**Settings > Curtain > Boundary**; `RV_ZoneConfigurationComponent` only
resolves it. The shared default is `100`, set in `RV_DefaultSettings.et`; `40`
applies only to a zone that does not inherit that prefab. Rules always measure
it outward from that same shape. It is not duplicated or replaced by
presentation consumers. The curtain's two reference paths are:

```text
inner reference path   = inner curtain trim
distance-derived outer = inner shape + Outer Bounds
```

The inner reference path is the authoritative inner presentation path used by
smoke and annulus consumers. The inner wall sits on it, and each extra wall is
a pass-through wall offset from the inner or outer wall path, positive toward
the play area. None of them redefine the logical play-zone boundary.

The outer wall redefines neither logical bound. Rules use the same logical
Outer Bounds value as their normalization distance, then apply their own
percentage windows or tier thresholds.

Rules consume that logical extent through a pass-scoped boundary query:

```enforce
RV_BoundaryQuery query;
if (!RV_BoundaryRuntime.AcquireBoundaryQuery(owner, query))
    return;

RV_BoundaryPositionSample sample = new RV_BoundaryPositionSample();
if (!query.SamplePositionInto(playerPosition, sample))
    return;

float progress01 = sample.GetOuterBoundsProgress01(); // 0..1
float percentage = sample.GetOuterBoundsPercentage(); // 0..100
float signedPercentage = sample.GetSignedOuterBoundsPercentage(); // -100..100
```

The exterior-only progress and percentage values are `0` in the playable
interior and on the authored boundary, linear through the logical exterior
distance, and clamped to `1` / `100` at or beyond Outer Bounds. `IsOutside()`
remains the membership gate, especially for a rule whose first local threshold
begins at zero percent. A query captures one frozen shape revision and one Outer Bounds
value, so bulk rules acquire it once per evaluation pass and reuse a scratch
sample for every player or effective entity. Rules retain signed and outside
metres on the same sample for re-entry hysteresis, recovery, and diagnostics.

`GetSignedOuterBoundsPercentage()` uses the same denominator but preserves the
side of the boundary: negative is inside, zero is the authored boundary, and
positive is outside. It clamps to `-100..100`. This is intended for presentation
thresholds that may begin before the player crosses; gameplay damage rules
should normally keep using the exterior-only percentage and `IsOutside()`.

This is logical signed-distance progress, not interpolation against generated
curtain mesh geometry. Curtain trims never change it. A convex polygon miter
can lie beyond the configured perpendicular offset, so progress may reach
`100%` before the visible wall. This keeps rule behavior composable across
circles, polygons, and composed shapes instead of making gameplay depend on
presentation topology.
For a vertically bounded zone, the same signed-distance contract includes
vertical escape distance, matching existing zone membership and rule queries.

Supporting methods exist for cost and diagnostics rather than for the boundary
itself: `GetCentre`, `GetBoundingRadius` (a circle around the centre that
encloses the shape, used to size world queries), `GetBoundarySamples(n)` (evenly
spaced points along the boundary, used for debug drawing and by anything that
needs to walk the edge), `IsValid`, and `GetDebugName`. `CreateSnapshot`
deep-copies the complete shape graph and freezes every shipped concrete node.
A third-party shape must return a different object from its mutable source,
mark the snapshot read-only, recursively freeze every child, and explicitly
prove `GetPlayableInteriorStatus() == PRESENT`. A null, aliased, mutable,
`NONE`, or default-`UNKNOWN` result fails closed at the authoritative provider.
`HasOrderedBoundaryLoop` is a separate capability: primitives expose one closed
loop, while composition samples deliberately do not pretend to preserve island
and hole topology.

## Shapes

**Circle.** `length(p - c) - r`. Exact everywhere. The cheapest shape and the
right default for an arena built around one landmark.

**Rectangle with yaw.** Rotate the offset into the rectangle's local frame, then
the standard box distance: with `d = abs(pLocal) - halfExtents`,
`min(max(d.x, d.z), 0) + length(max(d, 0))`. Exact everywhere. For a valley, a
street grid, a stretch of coastline.

**Polygon.** Magnitude is the minimum distance to any edge segment; sign comes
from a crossing test. Exact everywhere. Configuration compiles structural
validity, centre, bounds, perimeter, and edge lengths once, so a distance query
is linear in edge count rather than repeating the polygon's quadratic
self-intersection validation. This is the shape a designer draws, and it is the
one that makes hand-authored arenas practical.

Polygon vertices come from the authoring entity in world space.
`RV_PolygonFootprint` implements the proven Roadblock Runners conversion: it
transforms a `PolylineShapeEntity`'s local anchors through its live parent
transform, ignores a duplicated synthetic closing anchor, and produces the same
coordinate space as `IEntity.GetOrigin()`.

### Rounded polygon authoring

Place and move the existing Vector Tool points, then set **Corner Roundness**
under **Settings > Curtain > Boundary**. Zero preserves sharp corners.
Increasing the slider replaces more of each corner with a tangent curve; at
one, a corner can use up to half the shorter adjoining edge on either side.
The points remain editable controls. With rounding enabled, the outline bends
around a point instead of passing through its sharp tip.

The runtime builds this outline from the authored geometry when the zone is
compiled. Restart Play after changing the points or slider, as with the existing
static polygon authoring. No prebuilt wall model or editor plugin is required.
Distance queries, ground line, smoke, wall offsets and particle containment use
the same sampled outline. A changed play-zone roundness therefore changes the
legal boundary as well as its appearance.

Self-intersecting control polygons, invalid rounded outlines, crossing
offsets and curves exceeding the geometry budget are rejected. A concave
rounded corner whose arc is tighter than **Outer Bounds** is fine: the outer
wall takes a sharp miter there instead of following the arc. Adjust the points
when a narrow feature cannot support the requested shape.

Environment probes use the same resolved rounded inner and outer outlines.
Changing **Corner Roundness** rebuilds their runtime cave volumes through the
normal presentation generation, alongside the wall meshes.

## Composition

Signed distance makes the boolean algebra almost free:

- union: `min(a, b)`
- intersection: `max(a, b)`
- subtraction: `max(a, -b)`

That buys three things that would each otherwise be a feature: an arena made of
overlapping lobes, an exclusion hole punched out of the middle (a building, a
minefield, a spawn island players may not fight over), and an arena defined as
"this region, clipped to that one".

### The caveat, stated plainly

Composition is **exact in sign and conservative in magnitude**. A point is
reported inside if and only if it really is inside. The `min`/`max` field can,
however, understate distance to the final boundary near seams and corners. A
union of overlapping circles understates interior depth in the lens. An
intersection can understate exterior distance when a point violates two
orthogonal operands at once; subtraction has the same limitation around its
combined outer and cut-out boundaries.

The error is a lower bound on distance magnitude. That is pessimistic for
reported interior clearance, but lenient for distance-scaled outside severity:
membership changes at the correct boundary, while a deeper band may begin later
than the true Euclidean distance suggests. Only primitive shapes are exact
everywhere. Union is additionally exact outside its region; do not assume that
guarantee for intersection or subtraction. A consumer that requires exact
composed magnitude or hard distance thresholds needs explicit boundary topology
rather than only this boolean SDF algebra.

## The vertical dimension

Most play zones are horizontal — a footprint, unbounded above and below — and
that is the default. Three modes exist:

**Unbounded.** Altitude ignored entirely. Correct for infantry arenas and the
cheapest thing to evaluate.

**Terrain relative.** A band from `terrainY - depthBelow` to
`terrainY + heightAbove`, following the ground. This is the mode that is right
for a play zone that spans a hillside, and it is what Roadblock Runners' capture
areas and objective bounds already use. Note that it is the only mode that
breaks the "no world access" rule, because `GetSurfaceY` is a world query. Keep
it behind an interface the tests can stub so the horizontal maths stays pure.
Its sign is exact for the terrain column sampled at the query X/Z. On sloped
terrain, its magnitude is a local-column approximation rather than the shortest
three-dimensional distance to the complete sloped surface. Custom
`RV_SurfaceHeightSource` implementations follow the same isolation rule as
shapes: `CreateSnapshot()` must return a distinct reader marked read-only. The
base implementation returns null so an unsafe mutable height source fails closed.

**Absolute band.** A fixed `minY`/`maxY`. The mode for a ceiling that aircraft
must not climb through, where a terrain-relative ceiling would be meaningless.

A vertical extent composes as an intersection with the horizontal shape, so
membership and distance consumers need no special case — a player 200 m above
the footprint is simply outside, with a signed distance that says how far.
Combining horizontal and vertical distance as
`sqrt(horizontal² + vertical²)` is exact for an absolute extrusion when the
horizontal operand is exact, and matches what `RR_MacGuffinBoundsEntity`
already does for its outside distance.

Current markers, ground lines, and curtains project the horizontal footprint;
they do not render bounded vertical caps. The terrain curtain is therefore a
ground barrier outside the legal footprint, not a complete 3D volume shell.

## Contiguity

A play zone should be one region. The composition algebra cannot guarantee that
and should not try — refusing to compose disjoint shapes would also refuse
legitimate authoring in progress.

Instead, check it offline:

The checker first latches and freezes one detached shape snapshot, so a dynamic
source cannot change identity or terrain-reader state halfway through a raster.

1. Rasterise the signed distance field over the shape's bounding box at a
   configurable cell size (2 m is a reasonable default; the cost is
   `area / cell²` evaluations and the evaluations are arithmetic).
2. Mark every cell whose centre has `SignedDistance <= 0`.
3. Flood-fill the marked cells into connected components.
4. Report the component count, the area of each, and the deepest interior point
   of each.

A structurally valid composition that rasterises no interior is a failed check,
not a successful report with zero components. The tri-state
`GetPlayableInteriorStatus` can additionally prove common empty cases without
pretending a finite witness search proves every thin composition empty. The
authoritative provider publishes only a verified `PRESENT` snapshot; `UNKNOWN`
remains distinguishable from `NONE` for tooling but is `MISCONFIGURED` at the
gameplay boundary, where accepting a possibly empty zone would punish everyone.

Raster samples are supplied through `TryGetContiguitySample(x, z)`. Horizontal
and absolute-band shapes use a stable representative height; terrain-relative
wrappers use the midpoint of each local terrain column, so a hillside is not
mistaken for a fragmented horizontal slice. Custom shapes whose vertical
interior varies with X/Z should override the same tooling seam. The supported
construction is one vertical wrapper around a horizontal/composed footprint;
boolean compositions of independently varying vertical intervals need a richer
projection contract and remain a tooling limitation.

Two useful reports fall out. **More than one component** means the zone is not
contiguous, and the orphan's area says whether it is a deliberate second island
or a sliver from a bad polygon. **A component whose deepest point is shallower
than a threshold** means that entire rasterized component lacks a sufficiently
deep fighting area. The deepest point is one component-wide maximum, so it does
not detect a narrow neck between two deep lobes; neck detection needs a
local-clearance or medial-axis pass.

The checker exists as a world-free API and is exercised by fixtures; a dedicated
Workbench authoring command and report UI do not yet exist. When that tooling is
added, run it offline rather than in a gameplay tick. Its result is a property
of authored content.

Two limits, both real and both out of scope. A geometrically contiguous zone can
still be untraversable — split by a river, a cliff, or a wall — and detecting
that needs the navmesh, not the SDF. And a *dynamic* zone must be contiguous at
every point in its schedule, not just at its keyframes; the checker should be
run per phase, and an SDF-morph transition (see
[DYNAMICS.md](DYNAMICS.md)) can pass at both ends and fail in the middle.

## Authoring entities

The static authoring path exposes two gameplay shapes.

**`RV_ZonePolygonEntity`** is a `PolylineShapeEntity`. Select it and press `V`
to edit its anchors with Workbench's Vector Tool. `W` moves the whole polygon.
Keep at least three distinct points, `Is Closed` enabled, and edges
non-self-intersecting.

**`RV_ZoneCircleEntity`** is a `BaseGameTriggerEntity`. `W` moves the whole
circle and its sphere radius is the runtime zone radius.

Each zone object carries `RV_ZoneConfigurationComponent` for its Zone ID,
sibling settings components, and optional child override entities. Consumers supply the zone objects they
use through `CompileZones` and `ConfigureAuthoredZones`; standalone selection
requests a zone by ID. Unrequested zones remain inert. A requested zone requires
a non-empty unique ID and valid circle or polygon geometry. IDs begin with a
lowercase ASCII letter or digit and thereafter contain only lowercase letters,
digits, dashes, or underscores. Any other zone sharing a requested ID rejects
that request, so identity never depends on discovery order.

`RV_PlayZoneComponent.m_sAuthoredZoneId` manually selects through the compiled
registry. There is no entity-name selector or single-zone discovery fallback.
Inline `m_ZoneShape` authoring remains available only as a programmatic
compatibility path when stable-ID world selection is not configured.

A runtime owner may instead leave all provider selectors empty and attach a
sibling `RV_PlayZoneSelectionComponent`. The provider then waits for an
external stable-ID request. RainbowVeil applies that request transactionally
and replicates the committed ID, but it does not own a list, cursor, playlist,
or match-boundary policy.

Runtime owners can call `SelectZoneById`. Selection builds and validates a
detached snapshot before changing the active entity, configuration host, or
published provider state. Unknown, duplicated, invalid, or temporarily
unavailable IDs therefore fail without clearing the standing zone. Selecting
the already-active healthy ID publishes no revision. `GetRegisteredZoneIds`
explicitly validates the candidate zones and returns their valid unique IDs in
sorted order. With a host-supplied scope, it only considers that scope.
`GetActiveZoneId` reports the committed identity.

The provider never publishes that mutable authoring object. It calls
`BeginQuery`, observes the source serial, deep-copies and freezes the entire
shape graph, then atomically publishes `READY`, `MISCONFIGURED`, or `CLEARED`
with its own revision token. `AcquireQuery` returns a handle bound to that
one revision. Generic consumers subscribe to `GetOnSnapshotChanged`; no shape
provider depends on marker, curtain, rule, or spawn component types.

Presentation can withdraw a failed revision through `RejectPresentation`.
Fresh public queries and shape access then become unavailable and observers
receive `CLEARED`. Authority also closes the replicated runtime gate; a proxy
can reject locally without changing that gate. Reports for an older revision
are ignored. Authority must explicitly reactivate the runtime before rebuilding;
a new provider revision releases a proxy's local rejection. See the
[curtain height contract](PRESENTATION.md) for the failure and recovery path.

## Zone settings and per-match overrides

Use one configured circle or polygon per zone. Its configuration component owns
the canonical ID. The zone's **Settings** child has no controls of its own; its
grouped components are **Rules**, **Curtain**, **Environment** and **Debug**.
Boundary is on Curtain and Ground Line is on Debug.

Matchups reuse `RV_DefaultSettings.et` as a Settings child, with the same four
grouped components as an arena. Only edits below the shared prefab override the
arena. Direct grouped components on an override host remain supported for older
content; such a host sets Boundary on **Curtain** and Ground Line on **Debug**.
The consumer that selects a zone passes the override entity and a stable key to
`RV_PlayZoneComponent.SelectOverride`; absent components and unauthored
properties inherit the zone, and an effect's Enabled switch set to false
disables it for that match only. Corner Roundness can change the sampled
outline; selecting or clearing that override validates and republishes both
the wall outline and rules boundary. Vector Tool points remain arena geometry.
The zone's own Settings child and the zone itself are never accepted as overrides,
and an entity carrying two components of one type is rejected without changing
the standing selection. Changing zones clears the override. The configuration
host stays the zone object throughout. `RV_PlayZoneSelectionComponent`
replicates the zone ID and the override key; proxies resolve the key back to
the entity through `RV_OverrideHostRegistry`, and settings changes publish a
provider revision for consumers.

MilSlopEveron's arenas are `MS_ArenaEntity` polygons, a subclass of
`RV_ZonePolygonEntity`, and each matchup beneath an arena is the override host
for its own matches. See
[arena and matchup authoring](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/MilSlopCore/docs/product/AUTHORING.md).

For other consumers, start from `RV_PlayZonePolygon.et` (circle zones are
`RV_ZoneCircleEntity` placed from the Create tab; no starter prefab ships).
Set Zone ID and settings on the same object, then request it through the
provider.

Include/exclude composition, phase tags, rectangle entities, and vertical
authoring parameters remain future editor extensions. All of those shapes are
available through the inline/programmatic geometry API. The direct shape API
remains available, while the revision-bound query and generic change event are
the preferred seams for runtime owners. Discrete stable-ID replacement is
implemented; continuous motion still requires the schedule and presentation
work described in [DYNAMICS.md](DYNAMICS.md).

## Debug drawing

The implemented **Ground Line** authoring aid draws the current ordered boundary
as a client-local terrain-following ribbon. It is described in
[PRESENTATION.md](PRESENTATION.md).
There is no general server/client depth label, component-state overlay, next
phase boundary, or dedicated authoring validation command yet. Boolean
composition also cannot draw a connected line because its sample cloud lacks
island, hole, and run topology.

## Test coverage

`RV_GeometryTestSuite.RunAll()` contains world-free checks for primitive and
composed distance behavior, snapshot isolation, vertical extent, recovery,
contiguity, ordered loops, marker positions, smoke fitting, curtain offsets and
annulus pairing, boundary percentages, and pure rule mappings. The
suite also invokes `RV_AuthoringCompilerTestSuite.RunAll()`, which exercises
disabled starters, duplicate IDs, hierarchy nesting, invalid geometry, and
overlapping or coincident sibling zones. Run it through
`Worlds/Testing/RV_GeometryValidation`.

That validation world also runs `RV_PlayZoneRegistryValidationComponent`
against unique, duplicate, and empty authored IDs. Its separate
`zone_registry_complete` result covers sorted discovery, the first external
selection publishing the active ID, atomic selection, configuration-host
movement, old-query isolation, repeat no-op, and standing-zone preservation
after failed selection.
