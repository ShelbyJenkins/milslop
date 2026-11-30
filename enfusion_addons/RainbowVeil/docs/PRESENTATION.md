# Boundary presentation


Visible demarcation is presentation, not a rule: it communicates where the
boundary is and does not react to membership. The optional outer static
collision is a separate gameplay-affecting safety channel, so it follows a
stricter geometry contract than the visuals. Rule documentation lives in the
[rules module](rules/README.md).

## Channel summary

Presentation values live on the grouped **Curtain**, **Environment** and
**Debug** components of the zone's **Settings** entity, inheriting
`RV_DefaultSettings.et`. The entity has no settings of its own. Boundary
(Corner Roundness, Outer Bounds) is on the Curtain component and the exact
ground line is on the Debug component, `RV_DebugSettingsComponent`. Arena and
override patches replace only authored properties. Use the channel's Enabled
property to disable it. `RV_RuntimeComponent` installs the shared presentation
adapters; a fixture may also carry them directly on a zone entity, in which
case the shared copies take precedence when a runtime hub is present. See
[Shared defaults](SHARED_DEFAULTS.md) for the complete authoring chain.

All curtain paths and other geometry remain world-instance data on the active
arena. A consuming mode or manual selection requests the zone; its ID and
geometry are validated then.

| Channel | Base default | Runtime surface |
| --- | --- | --- |
| Inner wall | enabled | client/listen-server mesh chunks, object occluders and particle-only containment |
| Extra walls | none; the shared `RV_DefaultSettings.et` authors them | client/listen-server mesh chunks, object occluders and particle-only containment per pass-through wall, gated only by Curtain Enabled |
| Outer wall | enabled | client/listen-server mesh chunks and object occluders |
| Outer collision | enabled | static physics on server, headless server, and listen server |
| Environment probes | disabled; the shared `RV_DefaultSettings.et` enables them | client/listen-server native cave-lighting volumes |
| Shadow caster | disabled; the shared `RV_DefaultSettings.et` enables it | client/listen-server invisible light-blocking tiles at the wall top |
| Smoke | enabled | wall-fitted client-local roots with semantic particle children |
| Glints | enabled; the shared `RV_DefaultSettings.et` disables them | client-local particle objects |
| Exact ground line | enabled; the shared `RV_DefaultSettings.et` disables it | client-local debug ribbon |

**Curtain Enabled** controls the physical walls and optional containment roof:
their visible meshes, collision (including particle containment), and object occluders.
**Environment > General > Environment Enabled** controls smoke, glints,
probes and the [roof shadow caster](#shadow-caster) independently.
The exact ground line and zone rules keep their own controls.

Disabling physical curtains leaves their calculated paths, offsets and heights
available to environmental effects. Probes and the roof shadow caster build from
that layout without requiring wall entities; smoke and glints continue to spawn.
Smoke may pass through the absent walls and containment roof. The logical zone and rule boundary
remain valid even when both presentation groups are disabled.

## Polygon curtains and object occlusion

Every visible wall, meaning the inner wall, each extra wall and Outer Wall,
always builds native world-occluder volumes, independently of its material,
particle containment and ordinary collision. Objects fully behind any wall,
including a glass or water one, can therefore be culled. This affects only that
curtain's volumes, not unrelated map occluders or the engine's other culling
systems.

`RV_BoundaryCurtainComponent` derives the **inner reference path** from the
frozen, straight-segment snapshot published by `RV_PlayZoneComponent`. Its path
is the authored polygon plus the signed inner position trim. That reference
path remains the authoritative inner anchor for smoke placement, annulus
pairing, and existing consumers, whether or not a drawn wall sits exactly on
it.

The inner curtain is exactly one wall on the inner reference path. **Inner
Curtain** owns its enabled flag, signed position offset, material, particle
containment and backing. Its thickness is fixed at 0.01 m and is not a setting.

**Extra Walls** is a list of additional pass-through walls on the Curtain
settings. Each entry references Inner Wall or Outer Wall and sits at a
horizontal offset in metres from that wall's path: positive moves inward toward
the play area and negative moves outward, as for the smoke groups' Horizontal
Offset. Each owns its enabled flag, material, particle containment, backing and
cast shadow, and uses the inner wall's 0.01 m thickness.

Extra walls never block characters, vehicles or projectiles. Curtain Enabled
gates them; the inner and outer enable flags do not. They let a particle
collider or another wall sit beside Outer Wall as well as the inner wall.
Runtime sorts the pass-through walls outermost first. Walls that are apart must
stay nested, each inside the one before it and nested with Outer Wall; walls on
the same path are legal but will z-fight.

A populated Extra Walls list on a polygon or playlist override replaces the
inherited list. To drop inherited walls on an override, author them disabled.

**Author the Extra Walls list at exactly one level.** The engine concatenates a
prefab's array entries with an instance's override rather than replacing them,
so a settings prefab holding two extra walls plus a world instance holding two
resolves to four. The shared `RV_DefaultSettings.et` authors the extra walls its
preview uses; an arena or matchup that authors more appends to them.

Every pass-through wall is searched independently, but they and Outer Wall share
one fixed world-Y top: the highest terrain/water datum among the reference
path, every enabled pass-through wall, and Outer Wall, plus **Minimum Clearance
Above Highest Terrain**. The top is completely flat along every wall; the
ground is read only to find that highest point, and the wall is simply taller
wherever the ground is lower. All walls share one floor. Moving non-skybox
straight walls fit it to 3 m below the lowest terrain over their route,
including the seabed; other walls use the map-relative floor.

Closed walls, the inner wall and extra walls derive their render mesh and
physics triangles from the same vertex and index buffers. The connected inner
and outer skins, top cap, bottom cap, and mitered corners are authored once;
there is no separate containment outline, corner filler, overlap, or
collision-thickness setting. Each skin has one winding, not duplicate reversed
triangles. The two physical skins make the wall collidable from either side,
and visible from either side while its backing is on.

The inner wall and every extra wall have a backing checkbox, on by default.
Outer Wall has no backing checkbox and never draws its away-facing skin. A wall
is a slab with a skin facing the zone and a skin facing away from it. With
backing off the render mesh omits the away-facing skin and keeps the top and
bottom caps. Collision always uses the full slab.

The inner wall and every extra wall own **Particle Containment Enabled**, which
is on in script. The shared `RV_DefaultSettings.et` turns it off on the inner
wall and on the first of its extra walls.
It adds one static triangle-mesh geometry to each wall chunk, on **Foliage
only**. The toggle works with any material, independently of
object occlusion and smoke emission. Disabling a wall or the curtain master also
removes its physics. This containment is client-local because the particles
are client-local; characters, vehicles, and projectiles pass through it.
Particles must query Foliage to collide with these walls. The former
extra FireGeometry and VehicleSimple memberships are removed.
The RGB Plasma master and its generated palette select the native
`Terrain & Static & Water & Foliage` collision preset by its identifier:
`CollisionPreset "{5DC8DBF6E2ACBAF5}"`. The display name is not a working PTC
reference: it leaves particles behaving like the default filter, which ignores
Foliage and queries VehicleSimple. This is an effect-level PTC setting and
requires palette regeneration when changed; it is not a runtime-replayed
emitter parameter. The selected preset includes ocean/water and Foliage but
not VehicleSimple. Close-range smoke contact was observed with Foliage-only
walls, including approaches from both sides using the unmodified render-mesh
triangles; see
[the occlusion and collision checks](validation.md#occlusion-and-collision).

Outer Wall has only its ordinary blocking toggle; there is no outer particle
toggle. Each wall chunk's collider uses **Static | FireGeometry** for movement
and projectile blocking. It does not claim Water, Foliage, vehicle, dynamic,
or navigation layers. Particle effects that query Static or FireGeometry can
still hit it. The shared attachment function also supports combining the
blocking and particle roles on one geometry without rebuilding a second shape.

**Settings > Curtain > General > Roof Enabled** adds a completely invisible
particle-containment roof from the inner curtain position to the outer curtain
position. It covers only that band, leaving the play area open, and follows
their shared flat top height, inner position trim and Outer Bounds. It also
covers the strip between open straight walls and moves with them. Restart Play
after changing the toggle in Workbench.

The roof uses the same Foliage-only collision as inner-wall containment, so
effects must query Foliage to hit it. Its mesh supplies collision and spatial
bounds without drawing a surface into colour, depth or shadow passes. It has
no water material, object occlusion or smoke-clipping surface and lets
characters, vehicles and projectiles pass through.
Curtain Enabled gates it; individual wall enable flags, wall materials,
Environment Enabled and the separate roof shadow caster do not. Disabling the
roof or the curtain master removes its mesh and collision on the next rebuild.

Wall and roof collision of every shape, outer blocking and particle containment
alike, take part in physics only within 1 km of a character or vehicle
registered with the vanilla editable-entity registry, on every machine that
builds it. Membership refreshes every 250 ms, a host leaves once no subject is
within 1.1 km, and a newly registered subject brings the hosts around it in at
once. Elsewhere traces, rounds and the wall's own smoke pass through the wall.
Without the registry every host stays live.

Each wall chunk is a local instance of
`Prefabs/Presentation/RV_RuntimeBoundarySurface.et`, positioned at the centre
of its own resolved bounds, including its vertical band. Vertices are in that
entity's local coordinates.
Physics attaches to the same entity as the visual; deleting or replacing the
wall removes every chunk and its physics. When the outer visual is disabled,
the same mesh stays on each entity with camera mask zero and the fully
transparent base-game `Default_Transparent.emat` to supply native trace bounds; there is no
extra bounds entity or second geometry build. A mesh-resource failure rejects
the candidate generation rather than publishing an untraceable blocker.
Hosts spawn beneath the match parent supplied through
`SetMatchSpawnParent`, or at world root when no parent is supplied.

Outer Wall is always derived from that same snapshot at canonical **Outer
Bounds** toward the signed-distance exterior. The script default is 40 metres
and the shared `RV_DefaultSettings.et` sets 100 metres. Outer Wall can own
ordinary static collision. Percentage-based gameplay rules derive from the same
Outer Bounds.

Curtain opacity is authored in the material. There is no curtain Transparency
slider or automatically selected semi-transparent variant. Variant 1
(`RV_BoundaryCurtainVariant1.emat`) uses `MatWaterPool`, with a 160-frame,
256-square normal-map sequence. Two offline interpolation passes add
smooth intermediate frames; halving both texture dimensions keeps compiled
texture data approximately equal to the old 40-frame, 512-square sequence.
Workbench imports the 160 PNG frames using their existing `.edds.meta` files.
Variant 2 (`RV_BoundaryCurtainVariant2.emat`) uses `MatRiver` and Variant 3
(`RV_BoundaryCurtainVariant3.emat`) uses `MatPBRBasic`.

`RV_BoundaryCurtainRainbow.emat` paints a rainbow along any wall. Its mesh UVs
repeat every 100 m in separate chunks with UVs in 0..1. **Tiling U** at 1 repeats
every 100 m; **Offset U** shifts the colours along the wall.
**BCR Map** picks `RV_RainbowWallBands.edds` (12 strips) or
`RV_RainbowWallSmooth.edds`. With **Tiling V** at 0, **Offset V** is half the
saturation: 0 is white and 0.5 full colour. **Color** sets brightness and
**Emissive** makes the colours glow. The material draws both faces, so its wall
needs no backing. It is the default for a path zone's moving wall.
`tools/New-RainbowWallTextures.py` writes both textures.

Every wall picks its material resource directly. The Inner Curtain picker
defaults to Variant 1 and the Outer Curtain picker to Variant 2, which the
shared `RV_DefaultSettings.et` keeps for Outer Wall. Each extra wall has its
own picker.

A blank material draws no visible mesh. The wall still builds whatever
collision it has enabled.

Every visible inner and outer wall casts a shadow, whatever its material; an
extra wall casts only with Cast Shadow Enabled on. See
[Shadow caster](#shadow-caster).

The inner wall has its own enabled flag and a fixed 0.01 m thickness, which
extra walls share. Outer Wall owns its visibility and collision settings. Its
thickness is fixed at 5 m for open straight walls and 0.05 m for closed walls,
centred on the wall path and shared by rendering, occlusion and collision. All
walls share one floor 100 metres below the terrain bounding box's minimum Y;
worlds without a terrain entity use the fixed world-space floor Y = -1000.
One shared **Minimum Clearance Above Highest Terrain** is the distance from the
highest terrain/water point on any curtain path up to the flat wall top; it is
not a wall height. The inner reference path retains its signed trim: positive
moves outward and negative moves inward. The effective outer path is
`inner polygon + Outer Bounds`. There is no additional outer position trim.
All wall centrelines are strictly vertical. `RV_CurtainSurfaceHeightResolver`
reads each loop corner once and reuses its terrain height for both adjacent
edges. Each straight edge is then read from the heightmap at every point where
it crosses a heightmap grid line or a cell diagonal, which is where a
triangulated heightfield peaks along a straight line, so a hill between two
corners raises the top exactly. Nothing depends on collision traces. The
earlier horizontal `TraceFlags.WORLD` ray search gave the same answer within
its 0.1 m bracket on Skau Point (2026-09-12); it was replaced so the top does
not depend on terrain collision being loaded along a loop that can run
kilometres from any player, and so the log can show the corner-only maximum
beside the true one. Only the query is clipped to the actual terrain bounds;
the wall geometry retains its full authored length.

Water does not require point sampling. A native along-edge spatial query finds
`LakeGeneratorEntity` and `RiverPartEntity` water physics, then includes the top
of each intersecting geometry's world bounds. Ordinary all-layer blockers are
not water, so a previous curtain generation cannot inflate the next top.
This covers lakes even when both edge endpoints are dry. Custom scripted
water-body types would need explicit identification too. Bounds can
conservatively overestimate irregular lakes or sloping rivers.
In worlds with an ocean, nominal `GetOceanBaseHeight()` is also a clearance
floor. Animated wave displacement is intentionally ignored. Consequently the
layout's water flag indicates an available clearance datum, not proof that the
path is submerged.

Runtime always aligns the pass-through walls and Outer Wall to one fixed world-Y
plane: the greater of their terrain/water datums plus **Minimum Clearance
Above Highest Terrain**. Lower paths receive taller wall spans so the highest
path retains the full configured clearance; the top never follows the ground.
The terrain maximum is exact for the engine's
triangulated heightmap; this is not an animated-wave clearance guarantee. At
exclusive terrain boundaries, a just-inside read plus a conservative
terrain-grid height allowance avoids unsafe out-of-range height reads.
Visuals and particle containment build directly from the resolved polygon loops.
Their flat floor comes from terrain-bound metadata, except moving straight walls (see above).
Object occluders, ordinary collision, and runtime probe volumes use that same
floor. Terrain hides the buried geometry. A top at or below the floor is invalid.
Corner miters account for the symmetric wall thickness shared by rendering
and physics. The script default
minimum clearance is 6 metres, which standalone fixtures get from
`RV_CurtainSettings.CreateRuntimeDefaults()`; the shared
`RV_DefaultSettings.et` sets it to 100 metres. The curtain
component has no separate clearance default or cache. Each resolved layout
retains the clearance used to calculate its top, and the committed generation
carries that value into `event=height_settings` diagnostics. Curtain success
diagnostics print at `-logLevel debug`; the detailed ones also need **Debug
Logging** on the runtime `RV_BoundaryCurtainComponent`.
The map-relative floor uses the internal
`RV_CurtainLayoutResolver.RV_BELOW_MAP_DEPTH` constant for every material and both
inner and outer walls. It deliberately does not use the live world's aggregate
entity bounds, which would include generated walls on subsequent rebuilds.
Outer-only settings control ordinary collision enablement.
There is no separate collision envelope.
There is no perimeter-length or terrain-query-count cap. The heightmap read
count is about three to four per terrain cell the path crosses. The
`RV_CURTAIN event=terrain_search` line reports that count, the cell size, and
each path's corner-only maximum beside its true maximum, so a log shows how
much a hill between corners raised the top. Water query cost depends on
intersecting entities. Resolution remains synchronous per layout and does not
remove curtain-generation rebuild costs.
One context shares terrain metadata and scratch storage across all wall paths.
Each mesh builder checks its actual vertex, UV, and index requirements against
its native scratch arrays. Walls split into additional chunks before reaching
those limits. There is no shared visual-panel-count limit.
The empty runtime surface prefab used to host generated geometry remains shared.

The shared **Minimum Clearance Above Highest Terrain** resolves one solid top
for every pass-through wall and Outer Wall. Visual geometry, any native
object occluders, and collision all use this same plane. After each wall's
source vertices are built, before subdivision, `RV_CURTAIN event=wall_top`
reports its lowest and highest top vertex beside the plane (their spread must be zero) and
`event=wall_clearance` walks the wall over the heightmap at two-metre steps,
combines that maximum with the path's resolved terrain/water datum, and measures
clearance from the lowest source top vertex. Chunk vertices reuse this plane;
the clearance walk runs once per wall, not per chunk. The resolved datum
preserves lake, river and between-sample peak coverage. Validation uses the clearance stored in
the layout, so it checks the exact setting used to build that wall.

A top that is not flat, or that misses the configured minimum by more than
0.1 m, emits `event=wall_top_violation` and rejects the geometry before mesh or
collision upload. Missing verification-world data also rejects it. The curtain
discards the partial generation, any active generation (even at the same
revision), and runtime probes, then stops automatic rebuild retries. With a
provider, `RejectPresentation` withdraws the failed revision as `CLEARED` from
local queries and consumers; authority also closes the replicated runtime gate.
A stale failure cannot withdraw a newer provider revision. Authority recovery
requires explicit runtime reactivation; a new revision allows a proxy to retry.
Standalone fixtures remain empty until a new shape or explicit rebuild request.

The extra walk cross-checks sampling positions, not terrain streaming readiness:
both searches use `BaseWorld.GetSurfaceY()`. They cannot detect a shared bad
heightmap response. The suspected unloaded-heightmap fallback remains an
[investigation](OUTSTANDING_AND_DEFERRED.md#verify-heightmap-readiness-away-from-players).

Each visible wall creates client-local native
`WorldOccluderEntity` volumes, one
conservative volume per authored straight edge. Each volume
uses the same resolved top and floor as the wall, without its own
terrain queries. Mesh subdivision does not add occluders: their inputs remain
the original resolved outline. These volumes are renderer visibility helpers.
They make no promise of terrain culling or reduced simulation, networking,
physics, audio, or streaming work. The lower opaque wall can depth-reject
ground-level smoke fragments behind it. Native occlusion removes a whole
particle-effect object from consideration only when the effect's complete
bounds are hidden; bounds that cross the wall top or an edge remain eligible
for rendering, although individual hidden fragments can still fail the wall's
depth test.

Each wall is generated at runtime as a continuous shell from the resolved
polygon outline, split into spatially bounded mesh chunks. The original
mitered inner and outer skins are interpolated along each edge, with face
widths and heights of at most 64 m. Both skin lengths constrain subdivision,
so extended corners cannot leave an oversized horizontal face. The values in
`RV_CurtainWallMeshLayout` are engineering defaults, not published engine limits.

Variant 1 water uses an object rotation to turn the water pattern across the
wall. Visible chunks using `RV_BoundaryCurtainVariant1.emat` stop at bends, so
each host follows one straight run. Its local X axis is the
horizontal face normal, Y follows the wall, and Z points down: a 90-degree turn
within the face from an upright Y/Z panel. The mesh vertices are converted into
that rotated frame before both rendering and collision use them, preserving the
world-space outline, thickness, height and triangle winding. The original
perimeter/height UVs remain intact; rotating those alone does not reproduce the
object rotation. Other materials and collision-only hosts keep their normal
chunk grouping and orientation.

Splitting at bends increases mesh hosts, draw submissions and any attached
colliders on rounded outlines, without adding wall triangles. Straight spans
still share a chunk within the existing size limits.

On a rounded outline every quarter-turned host holds one span, a few metres
across on the ground. The engine skips so small an object while its ground
footprint sits inside a narrow band of distance ahead of the camera, about 160
to 166 m at a 62-degree field of view, so single spans seen across the arena
vanished and returned as the viewer moved. The gap shows at night, when the
walls behind glow through the water. Each quarter-turned mesh therefore
carries one zero-area triangle reaching 12 m to either side on the ground. It
draws nothing and widens the host's bounds past that band. The static collider
keeps the mesh's own vertex and index counts.

A visible wall whose material class is `MatRiver` turns its texture coordinates
a quarter turn instead of its object, because river water flows along its UVs
and ignores the object frame. This applies to any river material, including
Variant 2. Those walls keep normal chunk grouping.

Faces are grouped into chunks spanning at most 512 m along the skins and eight
vertical rows (at most 512 m tall). Native vertex, UV, and index capacity can
split a chunk sooner. A small wall that fits these limits keeps a single host
unless its Variant 1 water orientation requires splitting at bends.
Each chunk shares vertices between adjacent faces; a chunk covering the whole
loop also welds its closing edge. Separate chunks use the same precomputed
boundary positions and height levels, with wall-relative UVs. Only the wall's
global top and buried bottom get caps, so seams have no duplicate internal
faces or horizontal shelves. The complete shell remains closed; individual
chunks can be open at shared boundaries.

`event=wall_chunks` reports the total chunks, subdivided spans, vertical rows,
vertices, and triangles for each wall. `event=wall_collision` describes individual
hosts. Generation ownership retains
all chunk meshes until their hosts are deleted, including cleanup after a
partially failed build. Subdivision adds geometry and hosts; it bounds face
dimensions and local coordinates, without claiming an FPS improvement or
reducing the synchronous terrain-resolution cost.

**Corner Roundness**, under **Boundary** on the Settings child's Curtain
component, controls the curved outline before wall offsets are calculated; see
[rounded polygon authoring](ZONES.md#rounded-polygon-authoring).
Every wall, whatever its material, uses this same mesh builder: the inner wall,
the extra walls and the distance-derived outer wall. Terrain search precision
does not create additional rendered wall spans or entities. Inner and
distance-derived outer loops can differ in vertex count where offset corners
collapse. Containment-roof and probe generation combines every normalized
perimeter vertex event and
samples the opposite loop, then validates that every connector forms one
complete, non-crossing annulus. If a highly concave pair cannot be matched
without a crossing, the dependent build fails instead of leaving an uncovered
or inverted sector. The shadow caster pairs its own inner and outer edge loops
with the same non-crossing validation; a caster whose loops cannot be paired is
skipped and the walls still build. See [Shadow caster](#shadow-caster).

Mil Slop startup validation checks wall geometry for each effective matchup.
It pairs the loops when the roof or environment probes are enabled and plans
probe boxes and shadow casters when their respective features are enabled.
A geometry failure in these checks stops the server.

Curtain environment probes use runtime cave probes pinned to the outer wall.
An open straight wall uses one box for its full length. Closed loops use one
box per long, parallel side, joining collinear authored subdivisions even
across the loop's starting vertex. Bends are divided by
**Curtain Environment Probe Interval** (default 10 m, minimum
1 m), measured along the longer of each paired inner and outer edge. A straight
run must span at least twice that interval, and both walls must stay within
1 m of their starting lines. Small closed loops retain at least three boxes.
The 2048-box guard still applies.

Each box reaches 2 m past both ends of its stretch. Its outer face reaches at
least 2 m beyond the farthest outer-wall point after the position offset, so
the whole outer wall is beyond the native 2 m `BoxLerp` fade. The box can start
about 2 m inside the inner wall. At concave bends, its inner face lifts to keep
the spill into the play area short; a stretch that would lose more than 1 m of
band is halved up to twice. These boxes overlap and are not an exact clipped
annulus. Larger intervals give a coarser fit around bends.

**Curtain Environment Probe Position Offset** shifts the whole volume from its
outer-wall anchor along the local inner-wall normal: negative metres move inward,
positive move outward, and zero preserves the fitted position. The slider ranges
from -100 to 100 m. An inward shift extends the outer face enough to preserve
full strength at the outer wall; `BoxLerp` remains 2 m.

The top and base reach 2 m past the resolved wall planes so the visible height
is also beyond the native fade. The cave prefab, priority (5), diffuse EV (-5),
and reflection EV (-8) script defaults remain configurable. Probes are disabled
in script; the shared `RV_DefaultSettings.et` enables them with priority 5
and diffuse and reflection EV -1. Their volumes are generated from the resolved
wall layout at runtime.

Probes are part of the normal transactional curtain generation: changed layouts
build replacement probes, then retire the previous generation. Match stop also
deletes probes and their debug lines. Headless processes skip probe creation.
The generation is limited to 2048 probes; increase the interval if a layout
exceeds it. This is an application guard, not an engine limit.

**Curtain Environment Probe Debug Bounds** draws the actual generated boxes:
cyan top edges, magenta bottom edges, yellow vertical edges, visible through
terrain and objects. Bounds are regenerated with the probes.

Outer collision uses exactly the visible wall's solid top, resolved floor
and thickness. Closed outer walls use the connected triangles, one physics
geometry per wall chunk; open straight outer walls use only native boxes
fitted in the wall's coordinate frame. Before physics is committed, the actual
inner skin must strictly contain the entire playable boundary without crossing it.
This guards the distance-derived and straight outer walls, rejecting a narrow
sector whose wall intrudes into the playable zone.

For a bounded vertical wrapper, the marker, ground-line, and curtain geometry
is the horizontal footprint projected onto terrain. The outer wall remains
outside that footprint, but it does not visualize or enforce the volume's
ceiling or floor; a future full 3D boundary presentation needs distinct cap and
side-surface topology.

All instances derive the same geometry locally. Rendering is skipped when
`System.IsConsoleApp()` identifies a headless process; headless servers still
build the outer static collision. The curtain supports one closed, ordered
straight-segment loop or one open straight wall. Circles and boolean-composed boundary samples
are not accepted as curtain topology. Circles must be authored as polygon
approximations when this presentation is enabled.

Signed offset construction validates winding, non-degenerate edges,
self-intersection, minimum separation from every source edge, and that edge
midpoints remain on the requested side of the legal loop. Zero trim copies the
exact source loop; positive trim must remain outside and negative trim must
remain inside. Parallel joins may use a finite bevel candidate. A rounded arc
tighter than the offset (a concave corner under an outward offset, a convex one
under an inward offset) collapses to the miter of its tangent edges, so the
offset loop may carry fewer corners than the source; a narrow feature whose
offsets cross other edges is rejected.

Every one of those checks, the nesting test between neighbouring pass-through
walls and between each of them and the outer wall, and the annulus pairing run
against a uniform grid index over the loop's edges
(`RV_LoopSegmentIndex`) with perimeter samples answered from cumulative arc
lengths (`RV_LoopArcSampler`), so a resolve stays near-linear in vertex count.
That matters because the resolve is synchronous on the main thread and runs at
every provider revision, which in a match means once at warm-up and once at
round start: as nested full-loop scans it stalled a 267-vertex rounded arena
outline for about five seconds in Workbench and ten on the dedicated server,
felt as a frozen wait before spawning. The curtain logs
`RV_CURTAIN event=layout_resolved snapshot=<n> innerPoints=<n> outerPoints=<n>
pairedPoints=<n> paired=<0|1> resolveMs=<n>` and wall-relative smoke logs
`resolveMs` on its `wall_layout_resolved` line; read those first when a rebuild
coincides with a frame stall. The curtain, its smoke and the ground line share
one resolve per provider revision, so whichever runs first reports its cost.
A server keeps the runtime layout that Mil Slop startup validation resolves for
each closed zone and matchup, so an activation with the same outline and
settings reuses it; clients, straight walls and a moved veil still resolve.
Only the roof and the environment probes use the paired loops, and only a host
that draws builds them, so a dedicated server, or a zone with neither, skips
pairing at runtime and logs `paired=0`. Startup validates required pairings
on dedicated servers too. The
geometry suite times a 300-vertex resolve
(`RV_TEST event=dense_curtain_layout elapsedMs=<n>`) and fails above one
second. Rebuilds are
transactional: a complete candidate generation is staged beside the active
one and required collision must succeed before commit. On a host that draws,
a closed zone's first build, which replaces nothing on screen, spawns one wall,
the roof or the shadow caster per frame and commits after the last; every other
build completes in one frame. A transient failure
while retrying the same provider revision may retain that revision's active
generation. Transient generation failures retry with bounded exponential
backoff; invalid topology or collision configuration stops immediately. Success,
a replacement revision, disablement, or clear cancels and resets any retry.
A failed new revision, an unavailable authoritative revision, or an explicit
`CLEARED` status removes stale collision, keeping the curtain and gameplay rules
on the same boundary. Material lookup can use the fallback wall material, and
collision-only walls use a hidden mesh. If no mesh resource can be created,
the candidate is rejected because its native trace bounds would be missing.
Provider identity is part of generation ownership: rebinding always clears the
old provider's visuals and collision before interpreting the new provider's
locally scoped revision number.

`RV_CurtainSmokeComponent` creates presentation-only curtain smoke locally on
each graphical client. `RV_CurtainSmokeAnchorLayout` samples deterministic
occurrence lists from the selected final inner and/or outer curtain paths:
anchors snap to terrain on their selected path, are capped as roots, and are
processed in deferred root batches. The controller never runs on a
console/headless process and pauses whenever no local player controller exists.

The normal geometry source is `RV_PlayZoneComponent`, resolved locally and then
from the game mode; inline geometry remains only as a standalone fallback.
Presentation subscribes to the provider's generic revision event and rebuilds
from the event's frozen snapshot. Provider-backed settings come only from
`RV_ZoneConfigurationComponent` on the zone object. The component materializes the Settings child, applies
explicit polygon properties, then the selected override host's properties. A missing configuration
has no fallback to a different entity. `SetZoneShape` remains a cache-only
standalone-fixture seam before initialization.

The configuration separates curtain, smoke, and ground-line settings; glints
share **RV_EnvironmentSettingsComponent**, in separate categories, and the
ground line is on the Debug component, `RV_DebugSettingsComponent`. Canonical
**Outer Bounds** lives on the Settings child's Curtain component.
**Environment Enabled** disables every effect in Environment without affecting
the exact-zone ground line, physical curtains or rules. **Curtain Smoke** owns
the shared root cap and batch size. Within it, **RGB Plasma** and **RGB Smoke**
are separate TastyWax effects with their own masters, palettes, spacing, color,
wall-relative placement, and geometry update policy. Plasma additionally owns
puff motion, collision, and light controls. RGB Smoke creates stationary
standard smoke with physics puffs disabled. The **Regular Smoke** list accepts
any number of PTC entries; the shipped defaults retain only the two entries
from the former Sky and Inner fields.

Both RGB effects place one logical TastyWax entity at each fitted point and
select fixed hues by position. Plasma reserves from Maximum Occurrences first,
then RGB Smoke, then regular entries. Regular entries with the same wall and
occurrence distance share a fitted root layout, and each root spawns only its
member entries. Missing regular PTCs fail only their entries; missing RGB
master or palette data fails only the affected RGB effect. A zone with every
effect disabled is a valid bare curtain.

Every occurrence remains upright, aligns local X with its selected wall
tangent, and points local Z toward that loop's interior. The final signed-offset
inner and outer curtain loops are fitted independently. Regular entries each
own an Occurrence Distance (1–100 m, default 5 m). Their base count is
`max(ceil(perimeter / occurrence distance), 1)`. Distance carries across
corners and rounded segments; the shared budget can increase the fitted gap.
Qualifying convex turns receive an inward-bisector filler, while concave turns
do not. Both RGB effects and glints have independent spacing controls.

On closed walls, each RGB effect uses the selected wall's total ordered
boundary length. Fitted points advance smoothly through one TastyWax hue ring,
returning toward red without a duplicated endpoint, unless shared **RGB Colors > RGB Cycle Distance**
repeats the ring or **Match Across** colors by walking distance
(see [`CURTAIN_SMOKE.md`](CURTAIN_SMOKE.md)). Open straight walls use
**RGB Cycle Distance** (default 1,000 m) to repeat the hue cycle along the
authored line. Each RGB effect uses its own master and generated palette, but
both follow the same spatial color distribution.

Provider revisions always refresh regular smoke. Each RGB effect can retain
its initial layout or coalesce revisions at its configured live interval.
Plasma reconciles changed transforms and colors in place; RGB Smoke rebuilds
stationary entities when geometry changes. Serial-only changes are skipped.

All polygon-wall groups call the same `RV_CurtainLayoutResolver` as the visible
curtain generator. It builds the final signed-offset inner/outer loops, queries
their terrain/water maxima, and resolves the shared solid-wall top from the
highest datum plus **Minimum Clearance Above Highest Terrain**. Each smoke group uses its selected
wall path and either that path's terrain/water contact or the shared wall top,
then applies authored offsets from that base origin.
Bottom origins use nominal ocean level, ignoring waves, or the local lake/river surface.
Particle bounds do not affect either reference.
Exact circles retain distance-derived inner/outer paths for bottom-relative
smoke but have no solid top. An unavailable requested reference fails only the
affected group, without a silent fallback.

`RV_BoundaryMarkerComponent` owns glints and the exact ground line. Glints use
their own `m_fGlintSpacing` (25 metres by default) to request marker positions
from the exact zone boundary. Each effect origin samples terrain directly and
adds `m_fGlintTerrainOffset` (0.1 metres by default). Glints spawn as independent
world-space effects aligned with the boundary; wall spans and the wall top
queries do not determine their count, positions, or authored particle volume.
The full smoke mapping, placement contract, migration, and acceptance matrix are in
[`CURTAIN_SMOKE.md`](CURTAIN_SMOKE.md).

The connected ground ribbon requires `HasOrderedBoundaryLoop()`. Primitive and
vertically wrapped primitive shapes provide that capability. Boolean
composition still supports independent marker positions, but its filtered
sample cloud has no island, hole, or run identity, so the ground line fails
closed instead of drawing a plausible bridge across a seam. Ordered shapes that
expose connected `GetStraightBoundarySegments()` use those exact edges, so
rectangle and polygon corners are never replaced by perimeter-sample chords;
ordered curves retain the sampled-loop path.

## Soft contact

Enable **Outer Curtain Collision** and **Soft Contact** to replace the outer
collider with a lift field and one shove per impact. Characters, vehicles and
bodies with a `BuoyancyComponent` receive forces; bullets and other loose
objects pass through. Inner and extra walls stay passable. Their
particle-containment meshes remain independent.

Straight and closed zones share the field, the forces and the damage. A
straight wall is one plane and reads the live line its translation maintains.
A closed zone samples the mitred outer loop the curtain built, which near a
convex corner stands beyond Outer Bounds; that built face is the one a body
meets, and [outer-wall death](rules/README.md#outer-wall-death) tests the same
loop. Each body takes one sample per physics update and its lift points are
measured along that one normal, so a body spanning a corner is treated as
facing the nearer face.

A closed zone is static. A body that walks or drives into its wall supplies
its own closing speed and receives the full behaviour.

Cancelled gravity does not cancel a vehicle's tyre and brake forces. A
driverless car rolled at a static wall brakes itself to a stop inside the
field without reaching liftoff; a driven one does not. The
[closed wall trial](../Worlds/Testing/RV_ClosedWallVehicleLiftExperiment/README.md)
measures this.

Vehicle impairment's climb resistance and inbound drag cancel the lift and
shove, so a soft-contact zone must turn off **Vehicle Impairment** or its
rules. Zone validation rejects the pair: a Mil Slop server refuses to start,
and other hosts reject the wall build.

Under **Outer Curtain - Contact**, distances run inward from the outer
centreline. Bounds, rather than body origins, determine the approach:

- **Gravity Start Distance** begins a linear entry fade of **Gravity Entry
  Fade Distance**. The rest of the approach holds **Approach Gravity Scale**,
  a positive fraction of ordinary downward gravity that preserves traction.
- **Liftoff Distance** begins dynamic lift with zero or upward net acceleration.
- **Lift Height** and **Vehicle Lift Height** set the target clearance of the
  body's bottom at wall contact. They are force-calculation inputs, not height
  clamps.
- **Drift Acceleration** adds horizontal force while lift is active, increasing
  linearly from zero at liftoff to its authored strength at the wall. Positive
  pushes away from the wall and negative pulls toward it. Zero disables drift.
- **Contact Lead Distance** is the maximum gap between the body's nearest
  bound and the visible face at first contact. The default is 0.5 m.
- **Push Max Flight Seconds** sets the predicted flight time limit for
  stationary-wall shoves, loose buoyant bodies and ragdolls.

The field must fit inside Outer Bounds minus Inner Curtain Position Offset.
Liftoff must be ahead of contact and behind field entry; the entry fade must
fit in the approach band. Invalid settings reject the build rather than
silently rescaling the field.

Gravity uses current clearance, vertical velocity, speed relative to the wall,
and previous acceleration at each physics update. Approaching lift can only
increase until the body reaches its target clearance, and net lift never
exceeds ordinary gravity. A body held below its target, as by a mooring line,
therefore stores no launch for its release. A wall that closes fast enough to
need more than gravity reaches free bodies below their target. Retreating lift
can vary but cannot create net downward acceleration inside liftoff. Zero
relative speed retains the existing nonnegative lift.
Outside liftoff the approach strength resumes, fading to ordinary gravity at
the field edge.

Upward lift receives independent random offsets of up to 10% on each direction
axis before normalization, preserving its strength and keeping it upward. Each
body samples a direction on field entry and every impact, holding it between
hits and sharing it across its lift points. Gravity cancellation stays vertical;
the weak downward approach gravity is unchanged.

Terrain, water and fixed platforms supply the reference surface. Moving bodies
do not raise it, so a boat's deck does not create a second field above the boat.
Characters use current stance bounds. Any other body measures its bottom on
entering the field: upward rays find the lowest part that terrain collides
with, so visual-only parts such as a floating dock's anchor chains do not
count. Native bounding-box buoyancy supplies
six weighted lift points, balanced around the centre of mass so uniform lift
adds no torque. Each samples hull-bottom clearance and velocity, including
rotation. Other bodies receive lift at their centre of mass.

Native gravity remains enabled. Characters receive velocity changes and rigid
bodies receive mass-scaled impulses. A grounded character requires a small,
collision-checked release before native falling accepts the velocity; swimmers
can enter falling directly. A guarded main-thread callback releases contact
after physics, preserving pending lift and shove velocity. Clearing the wall
cancels queued releases; the callback rechecks contact, lift and ownership
before moving a living, unseated character. Seated occupants follow their
vehicle. Standing riders remain subject to the field and native deck contact.
Every machine simulates its own copy of an active ragdoll, so each applies the
field's gravity, lift and shove to the bones of its own copy. The varied lift
direction and the shove's rolled direction are left out: chance would part the
copies. Ragdolls remain subject to damage and boundary death.

For characters and vehicles, **Moving Wall Push Fraction** limits the speed
the field can add toward safety. At the default of 0.25, drift and lift can
carry a stationary body at up to one quarter of wall speed before contact.
At contact the face cancels the closing speed and adds a rebound of 25% of
that speed, capped at 25% of wall speed. Normal gravity resumes for the
landing and the lift field rearms when the body clears Liftoff Distance.

For stationary walls, loose buoyant bodies and ragdolls,
the shove uses closing speed relative to the wall and calculates its angle from
the bottom's current clearance. It aims between liftoff and field entry under
an estimate of zero inner gravity and fixed weak outer gravity. Each impact
rolls a direction using **Shove Horizontal Randomness** and **Shove Vertical
Randomness**, preserving impulse strength. Both sliders run from `0` (keep the
calculated angle) to `1` (full range), with a default of `0.1`. Horizontal scales
up to +/-180 degrees. Vertical widens from the calculated elevation toward
straight down (-90 degrees) and straight up (+90 degrees). Each slider changes
only its own angle. Maximum settings can send the shove back toward the wall.
The live field, native drag, buoyancy and collisions
can change the landing. Reduced gravity can also delay native swim recovery;
there is no special swimming override.

The local third-person camera stays in front of the visible face. Damage,
native vehicle crash damage and overlapping contact/death sounds are described
under [outer-wall death](rules/README.md#outer-wall-death). The server owns
damage; each simulation owner applies forces. Spectator proxies retain native
replication. Buoyant wrecks can keep moving while destroyed.

The editable roster discovers characters and vehicles. Periodic short spatial
queries also discover buoyant props and vehicles without editable metadata,
including while the wall is stationary. They cover only the space around
registered bodies near the wall, so the cost does not grow with a straight
wall's length or a closed wall's edge count; a loose body reaching a wall with
none of them nearby passes through. Only nearby bodies receive force
updates. Rebuilding or clearing a wall releases its contact state.

## Workbench preview

Open `Worlds/Testing/RV_Authoring/RV_Authoring.ent`, then select
`RV_AuthoringZone > Settings`, then select its Curtain, Environment,
or Rules component. The rule
tuning instructions are in the [rules module](rules/README.md#workbench-fixtures).

The current fixture is an eight-sided polygon whose Settings child inherits
enabled environment probes and the static shadow caster from
`RV_DefaultSettings.et`. Restart play after
changing startup-owned rule settings. Probe settings use the normal runtime
configuration rebuild path.

## Shadow caster

The shadow caster shades the band between the walls by blocking sunlight from
above. It is a set of flat, invisible, zero-thickness tiles at the wall top
that cast a shadow and draw nothing themselves.

Every visible inner and outer wall casts a shadow too, and so does a visible
extra wall with **Cast Shadow Enabled** on (off by default). Its mesh carries
a second surface in the shadow-caster material over the whole wall, both skins
included, so the wall casts whatever its visible material is. Water and glass
materials never draw into the shadow map, even with `CastShadow` on. The
RainbowVeil wall materials turn `CastShadow` on as well. A collision-only host
casts nothing.
An extra wall with **Cast Shadow Enabled** off builds neither its caster
surface nor its far-shadow stand-ins, so only its material's own `CastShadow`
can cast.

Wall shadows do not depend on **Roof Shadow Caster Enabled**. Their caster
surfaces always use the base-game Mi-8 shadow-caster material, whatever
**Roof Shadow Caster Material** is set to.

A wall's shadow runs away from the sun for the wall's height above the ground
divided by the tangent of the sun's elevation. A tall wall shades the whole
band and reaches far into the play area, and a casting extra wall inside the
play area shades it as well. Shade in the play area is accepted: wall and roof shadows
may fall anywhere.

Beyond the realtime shadow distance, each client shades the ground from a
heightmap it builds around the camera from the terrain and from every static
imported model. Each model is stamped from an occupancy grid its import bakes
in. A script-built wall mesh has no grid, so every edge of a casting wall gets
a far-shadow stand-in: the base-game 1 m cube stretched from the map floor to
the flat wall top, 6 m thick, reaching outward from the wall line.

The heightmap keeps only an object's top, so each stand-in shades as a solid
column up to the wall top. Its thickness spans three of the heightmap's 2 m
cells so the band shows no gaps, and each stand-in is longer than its edge by
its thickness so corners leave none.

A stand-in draws nothing and casts no realtime shadow: it is hidden from every
camera and uses the base-game transparent material. It is static, so the
heightmap collects it, and not traceable, and it has no collision. The 6 m
thickness is a constant in `RV_FarShadowProxies`, not a setting.

Stand-ins are client presentation, built beside each wall's object occluders
and moved with a moving straight wall. One that fails to spawn is skipped, and
the wall still builds. Each wall logs `RV_CURTAIN event=far_shadow_proxies
wall=<label> count=<n> failed=<n> thickness=<m> topY=<y> bottomY=<y>`.

The tiles are a static roof. They sit over the band at the walls' flat top and
never follow the sun, so the caster reads neither the sun nor the ground under
the band. The roof's shadow lands away from the sun by the roof's height above
the ground divided by the tangent of the sun's elevation.

Where the sun shines across the band, a wall on the sun's side shades it.
Where the sun runs along the band, the walls throw little shade on it, and the
roof's shadow, carried along the band, shades it instead.

The **Roof Shadow Caster** category on **RV_EnvironmentSettingsComponent** owns
the settings of the roof and builds the roof only. **Environment Enabled** is
its master switch. Curtain Enabled does not gate it, so it still builds from the
layout when the walls are off.

**Roof Shadow Caster Enabled** is off in script. The shared
`RV_DefaultSettings.et` turns it on; the Saint-Pierre arena layer and
`RV_TornadoTest` turn it off.

**Roof Shadow Caster Material** defaults to the base-game Mi-8 shadow-caster
material, `Assets/Vehicles/Helicopters/Mi8/Data/Mi8_Shadowcaster.emat`. It is
invisible from both sides but blocks sunlight. A blank picker uses the same
material.

**Roof Shadow Caster Inner Edge Offset** is a signed distance in metres from the
authored play-zone boundary, positive outward. It is measured from the
boundary, not from the inner wall, so the inner wall's own position offset does
not move it. **Roof Shadow Caster Outer Edge Offset** is a signed distance in
metres from the outer wall, positive outward. Both shared defaults are +2 m.
Neither offset moves a wall.

The tiles sit at the walls' shared flat top and cover the band from the inner
edge to the outer edge. Every tile is the same unit square mesh, stretched to a
rectangle. Tiles have no collision.

The inner and outer edge loops are paired into spans with the same
non-crossing pairing the probes use. Each span is cut into cells no longer than
50 m along the band and across it. The whole band shares one row count, so
neighbouring spans share their cell corners.

A closed loop and a straight wall are covered the same way; a straight wall is
a single span. A moving straight wall carries every tile on one root entity, so
the tiles translate with it.

The 50 m tile size and the 4096-tile cap are constants in
`RV_BoundaryCurtainComponent`, not settings.

Tiles are client presentation. A console or dedicated host builds none; a
listen server builds them as a client does.

Tiles are placed independently. Each tile sits over its own cell and is the
smallest rectangle, square to its cell's inner edge, that covers that cell.

Wall and roof shadows may fall anywhere, past the outer wall or into the play
area. A tile never reaches inward of its cell's inner edge.

A tile stops at an inner-edge end that is a reflex corner of the play area,
where the edge's own line runs into the play area. What the stop cuts off is
left as a gap.

The caster is a shadow, not a decal. Its cutout is binary, with no partial
opacity. Like any shadow it is not drawn beyond the renderer's shadow distance,
observed at about 150 m from the camera.

A caster that cannot be built is skipped. The walls and the rest of the
generation still build, and the build logs `RV_CURTAIN
event=shadow_caster_skipped reason=<reason> snapshot=<serial>` with one of
these reasons:

- `shadow_caster_inner_offset_failed`: the inner edge loop fails offset
  validation.
- `shadow_caster_outer_offset_failed`: the outer edge loop fails offset
  validation.
- `shadow_caster_non_crossing_pairing_unavailable`: the edge loops cannot be
  paired without a crossing.
- `shadow_caster_tile_cap`: the band needs more than 4096 tiles. `RV_CURTAIN
  event=shadow_caster_tile_cap tiles=<n> cap=4096 tileSize=50` precedes it.
- `shadow_caster_generation`: the tile root or a tile fails to spawn, or the
  shared tile mesh cannot be created.

An edge-loop corner whose offset miter has no intersection or exceeds the
miter limit falls back to a bevel midpoint and logs `RV_CURTAIN
event=offset_corner_fallback` with `wall=shadow_caster` or
`wall=shadow_caster_outer`, as the walls do.

A built caster logs `RV_CURTAIN event=shadow_caster_tiles spans=<n> rows=<n>
tiles=<n> tileSize=50 casterY=<y> material=<emat>`.
`RV_CURTAIN event=build_auxiliary shadowCasterTiles=<n>
probeVolumes=<n>` reports the committed tile count beside the probe count.
Measured builds are in [validation](validation.md).

### RGB ground line

Environment > RGB Colors shares RGB Cycle Distance, Match Across, Saturation
and Value between plasma, RGB smoke and the RGB ground line. Update Mode and
Update Interval apply to the two particle effects only. Emitter spacing and
palettes remain specific to each particle effect.

Environment > RGB Ground Line enables a terrain/water-following strip using
RGB smoke's palette when RGB smoke is enabled, otherwise plasma's. Wall Reference
selects the inner or outer curtain independently; the shared defaults enable it on Inner Wall.
Transparency ranges from 0 (full near-camera opacity) to 1 (invisible).
Fade Range controls the material's screen-space fade. Viewing angle, width,
resolution and texture settings affect where the line fades out. Nearest LOD
chooses the mesh geometry at construction. LOD0 includes every face, LOD1
removes the underside, and LOD2 keeps the top. The shared default is LOD1.
Restart Play after editing.
`Materials/RainbowVeil/RV_RGBGroundLine.emat` owns the matte surface and faint
night glow. Adjust Emissive LV in the Material Editor; glow is not configured
in script. Emission uses the surface's albedo so both retain the same RGB hues.
Native material instance references preserve each strip's RGB Value and Transparency.
Cycles shorter than the anchor spacing retain sampled endpoint colours, omitting
intervening turns to keep geometry bounded.
Enfusion handles visibility for the generated mesh chunks. The material fade
can make a chunk transparent while the engine still draws it. Width is across
the ground; thickness is vertical height.
Vertical Offset raises the strip above the surface;
positive Horizontal Offset moves inward from the selected wall. The debug line
remains independent. The RGB strip has no collision.

The strip is fitted once per zone and never rebuilt during a match: rebuilding
it every step of a moving wall held a client at 9 fps on a 23.9 km wall. An
enabled strip on a straight wall that moves on a path is invalid authoring:
`RV_ZoneConfigurationComponent.ValidateCurtainForOverride` rejects the zone
with `rgb_ground_line_requires_static_veil`, which fails Mil Slop's server
start and its Validate Server Startup action. A host that never validates
draws no strip and logs `RV_MARKERS event=rgb_line_skipped` as an error. A
boundary that changes under a built strip by any other route leaves the strip
where it was and logs `RV_MARKERS event=rgb_line_stale` as an error.

Validate the strip with smoke and plasma separately and together, including a
closed Match Across zone, a static straight wall, water, and effect teardown.
