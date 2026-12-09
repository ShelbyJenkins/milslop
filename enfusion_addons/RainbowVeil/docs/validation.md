# RainbowVeil validation

Open straight-wall checks are [RV-WALL-001 through RV-WALL-004](STRAIGHT_WALL.md).

The checks RainbowVeil must pass. Each item states what must be true and how a
reviewer establishes it. See the repository
validation rule (`docs/development/validation.md`) for why a fixture
or build result is a regression guard and never the proof.

Engine-facing mesh, physics, audio, UI, damage, and replication paths need a new
run after a relevant change; static inspection looking reasonable is not a
substitute.

The `RV_CURTAIN`, `RV_CURTAIN_SMOKE` and `RV_VEHICLE_EFFECTS` diagnostics named
below print at `-logLevel debug`. The curtain's and the vehicle effects rule's
detailed lines also need **Debug Logging** on the runtime
`RV_BoundaryCurtainComponent` or `RV_RuleVehicleEffectsComponent`. Failures
print by default.

## RV-BUILD-001 — Standalone project boundary

`RainbowVeil.gproj` depends on Arma Reforger, Tasty Wax, Localized Low
Gravity and TornadoAndEarthquake, has the registered RainbowVeil GUID, contains a
resource database, and introduces no missing metadata, unresolved resources,
or unexpected cross-project dependencies.

Regenerate or refresh the resource database, run static project checks, compile
both declared script configurations, then run the guarded Workbench PC build
(the guarded builder supports PC only). Attribute warnings and errors to
RainbowVeil rather than accepting the process exit code — a Workbench run can
compile cleanly and then exit non-zero on `SteamAPI_Init failed`, which says
nothing about the project.

## RV-SDF-001 — Geometry and query correctness

- Circle, yawed rectangle, and polygon return correct signed membership and
  distance for representative interior, edge, vertex, corner, and exterior
  positions.
- Zero-radius and invalid or self-intersecting polygons fail closed.
- Union, intersection, and subtraction have exact sign and conservative
  magnitude as documented in [Zone geometry](ZONES.md).
- Unbounded, terrain-relative, and absolute vertical wrappers obey their
  documented distance contract.
- Recovery returns a valid interior position with the requested clearance when
  one exists. A polygon tries edge-normal offsets only for the eight edges nearest
  the query and then walks toward its centre, so recovery on a several-hundred-vertex
  rounded outline stays linear in vertex count (the geometry suite times a 300-vertex case).
- A complete curtain layout resolve (the inner wall and an extra wall, a 50 m
  outer wall, nesting validation, annulus pairing and terrain tops) on a
  300-vertex rounded outline resolves with a paired annulus and finishes under
  one second; the suite logs the measurement as
  `RV_TEST event=dense_curtain_layout elapsedMs=<n>` (97 ms on the dedicated
  server when the bound was set).
- Mutable sources produce detached, recursively frozen snapshots.
- Rejected aliased, mutable, empty, and unverified snapshots publish no usable
  query.
- `RV_BoundaryQuery` returns coherent signed metres, exterior metres, `0..1`,
  exterior `0..100`, signed `-100..100`, and provider serial values.

`RV_GeometryTestSuite`, a world-free suite hosted by
`RV_GeometryValidationComponent`, guards these paths along with ordered boundary
loops and the provider/query helpers.

## RV-SDF-002 — Contiguity raster

A frozen snapshot raster reports one component for a connected zone, multiple
components for disjoint islands, failure when no interior is sampled, and
per-component area and deepest-point data. Terrain-relative shapes sample the
midpoint of each local vertical column rather than a fixed world Y.

The suite covers single and disjoint shapes, empty interior, component
measurements, and stable snapshot use. Point-touching components, thin raster
edge cases, and a Workbench report UI are useful extensions.

## RV-AUTH-001 — Authoring produces the intended zone

### Typed polygon, circle, and ownership hierarchy

A requested closed Vector Tool polygon or trigger-radius circle with a unique
Zone ID converts to the expected world-space footprint. Entity and layer names
do not affect identity. Unrequested starters are inert. Duplicate requested
identities, invalid requested geometry, and entity-hierarchy-nested zone roots
reject the request. Spatially overlapping or coincident sibling zones remain
valid.

Run `RV_AuthoringCompilerTestSuite`, then load typed polygon and circle
fixtures. Compare frozen runtime snapshots, exact ground-line or boundary
samples, and transforms. Repeat under a rotated subscene, and select two
coincident sibling IDs independently.

Include/exclude composition and vertical authoring are not world-entity
features; validate them only through the programmatic and inline geometry path.

### Veil modifiers

A line veil binds to its ancestor zone. A Movement Path belongs beneath a
straight wall and can link that wall to a path zone by ID. Placing the Movement
Path beneath the path zone fails with `path_zone_requires_linked_straight_wall`.
Orphans, duplicate modifiers of one kind and wrong entity types reject the
request. Disabled modifiers are inert. The play zone publishes the exact line
cut while its rules boundary stays the uncut polygon.

`RV_AuthoringCompilerTestSuite` and `RV_VeilModifierTestSuite` cover the
world-free parts. `Worlds/Testing/RV_GeometryValidation` proves the loaded
path: `registry_b` carries a line veil; read
`RV_TEST event=zone_registry_complete` from the server log. Matchup overrides
applied through a real host still need a graphical client and a connected
proxy. See [Veil modifiers](VEIL_MODIFIERS.md).

### Stable-ID registry and discrete selection

Unrequested blank starter roots remain inert, requested roots have unique
canonical lowercase IDs, and explicit registry enumeration returns valid IDs in
sorted order. Any other owner sharing a requested ID rejects that request
regardless of discovery order, without invalidating other IDs. A valid selection
atomically moves shape plus configuration host and publishes exactly one
revision. Repeat selection is a no-op; unknown or invalid IDs preserve the
standing snapshot. An authority selection component applies an externally
requested ID without owning order or timing. Reselecting the same healthy ID
publishes no provider revision. Proxies apply the replicated stable ID,
including after late entity availability.

`RV_PlayZoneRegistryValidationComponent` runs in
`Worlds/Testing/RV_GeometryValidation`. Its loaded fixtures hold two unique
polygons plus duplicate-ID and blank starter pieces; the duplicate is excluded
from enumeration and cannot be selected while the two unique IDs stay usable,
and the blank starter is never requested. It selects `registry_a`, reselects it
as a no-op, selects `registry_b`, and exercises old-query snapshot isolation.

The proxy retry and join-in-progress contract needs a real multiplayer client.
The same run must give the two IDs distinct rule configurations and confirm that
camera, vision, radio, bleed, and vehicle effects restore their old owned
effects, reload the new configuration host, and honor enable/disable plus
cadence and resource changes.

## RV-AUTH-003 — Requested zones and playlist participation

Aggressive Loitering derives its used arenas from the effective playlist before
reading arena contents. Disabled entries do not request their arena. Everon supplies the compiled arena scope to
RainbowVeil. Standalone selection requests one stable ID. Unused arena geometry,
settings, overrides, and children cannot block a different requested arena. A
requested ID must still be unambiguous across the loaded world, because
selection replicates by ID. No RV authoring-enable checkbox is required.

Host the Everon scenario and drive four playlist shapes, reading the activated
arenas and the reached phase from the server log:

1. the shipping three-matchup playlist registers three zones and reaches LIVE;
2. with a matchup disabled and a blank unused arena present, two zones
   register and the host still reaches LIVE;
3. with only one matchup enabled, one zone registers and the host reaches LIVE; and
4. with an invalid polygon on a used, enabled matchup, startup rejects
   `arena_geometry_invalid:<arena>` and the host does not reach LIVE.

A connected client is required before this is accepted: a reviewer observes
playlist rotation, boundaries and presentation, and join-in-progress.

## RV-PRES-001 — Grouped smoke, glints, ground line, and fitting

Hosted graphical check for independent regular-smoke spacing: on a long wall,
add several Regular Smoke list entries with the same wall reference and
distinguishable effects. Start with matching 5 m occurrence distances, then
change one entry to 25 m and restart Play. Confirm it becomes sparser while
the other entries retain their fitted positions and counts. Repeat at 1 m and
100 m, then on different wall references. Check `event=group_spacing` and
group child counts. RGB Plasma, RGB Smoke, and Glints must retain their own
spacing. Exercise a small shared Maximum Occurrences budget:
total roots must remain capped, and no enabled valid layout may be starved when
there is capacity for at least one root per layout. Finally, use a settings
override with a populated Regular Smoke list and confirm it replaces the
inherited list as Extra Walls does.

On a rounded polygon, confirm `event=regular_layout` requests
`ceil(boundaryLength / configuredSpacing)` base samples, with a minimum of one
over the complete loop. Compare 1 m and 100 m without changing the shape.
Rounding subdivisions must not impose a minimum emitter count. Account for
separate sharp-corner fillers and the shared root budget when checking final
counts.

- Circles retain evenly spaced bottom-relative smoke and glint transforms on
  distance-derived inner and outer paths; top-relative smoke is unavailable
  where the straight-segment curtain stack has no solid top.
- RGB Plasma and RGB Smoke each use one TastyWax logical emitter per point and
  each receive the cached profile of their own configured master PTC. Plasma
  emits moving puffs; RGB Smoke emits stationary particles.
- Each spatial hue ring fits its configured maximum gap over the complete
  ordered loop, carries travelled distance across polygon corners, starts at
  red, and distributes hue uniformly without a per-edge quota.
- Each Initial Only mode retains its initial hue layout; Live mode coalesces
  provider notifications, skips serial-only changes, and reconciles moved,
  added, removed, or recolored points.
- Regular smoke independently fits whichever resolved inner and outer wall paths
  are selected, carrying distance over the complete perimeter without per-edge
  minimums or endpoint padding.
- Qualifying convex corners receive exactly one inward-bisector smoke filler,
  concave corners receive none, and winding does not reverse the decision.
- The occurrence cap and deferred batch size count neutral roots rather than
  semantic children or particle-internal emitters.
- Every RGB point owns one TastyWax logical emitter, while every regular root
  owns only the enabled entries assigned to its wall/spacing layout. Regular
  entries can be added or removed without fixed named slots. A failure in one
  effect does not suppress the others.
- Smoke local X follows the tangent and local Z points inward.
- Shared rainbow X/Z offsets move along tangent and inward axes; regular
  positive and negative horizontal offsets move inward and outward. All authored
  offsets apply after resolving the base origin on the selected wall path;
  horizontal offsets do not resample the surface and vertical offsets stay signed.
- Both RGB effects expose horizontal and vertical references; every regular entry
  exposes its own Inner Wall/Outer Wall and Bottom of Wall/Top of Wall
  references.
- Bottom origins sit where the selected wall meets terrain or, when submerged,
  nominal ocean level or the local lake/river surface. A zero vertical offset
  means the contact surface itself, including world Y = 0 over sea-level water
  regardless of animated waves. Top offsets use
  that wall's own resolved solid top and never silently fall back to ground.
- The exact ground line follows an ordered loop and fails closed for composition
  sample clouds.

Automated: run `RV_CurtainSmokeIntegrationValidation` as one headless server plus
connected graphical client, `RV_GeometryValidation` in PC and HEADLESS, and TastyWax's
standalone smoke integration world in PC. The
assembled fixture owns RainbowVeil-specific wiring, real entity and effect
materialization, including stationary RGB smoke particles and colors, exact
regular resource routing, batch bounds, live
reconciliation, arena switches, failure isolation, and cleanup. The TastyWax
fixture owns generic recipe, cache, idempotence, transition, and emitter cleanup
behavior.

Hands-on: run `RV_Authoring`. Inspect overall,
approach, edge, convex-corner, concave-corner, and free-camera views. Tune the
plasma and RGB smoke master PTCs and the two shipped regular PTC resources;
exercise both RGB effects' reference dropdowns, update modes, saturation,
value, and offsets, and the add/remove regular smoke list; correlate against
`RV_CURTAIN_SMOKE` and `RV_MARKERS` diagnostics. Read the resolved tier and its distinct-color count from
`event=rainbow_ring_selected`, and confirm the wall shows one brightness
throughout rather than patches of differing lightness.

For bottom origins, use a graphical world with dry slopes, an ocean shoreline,
and inland lake/river water. Inspect the rainbow and each regular group's effect
entity origin with authored offsets set to zero: dry points must equal local
terrain Y, and submerged points must equal nominal ocean level or the local
lake/river surface rather than the bed. Ocean wave animation must not alter origins.
Move the source wall across a shoreline in live mode and verify rebuilt origins.
Then apply horizontal and signed vertical offsets and confirm they are measured
from the original wall contact, without snapping the offset position back to a
surface. PTC-internal offsets and particle bounds do not determine this check.

### Known issue: RGB plasma trail loss

Accepted for now as of 2026-10-01. A plasma puff can abruptly lose both trails
while its core continues moving and emitting. Particle collisions remain enabled;
no verified runtime workaround was found.

The 2026-09-30 / 2026-10-01 investigation established:

- Trail particle counts can drop to zero together without an effect restart or
  emission stop, including before the carrier's first wall contact.
- Disabling trail collisions suppressed the symptom in the comparison runs, but
  retaining particle collisions is required.
- Losses correlated with some camera positions. Runs were intermittent, so camera
  position has not been established as the actual trigger.
- The fixed local model bounds are distinct from the growing world bounds.
  Enlarging the world bounds to over one kilometre did not prevent trail loss.
- Nonzero restitution, explicit visual following, and previous-position overrides
  also failed to prevent losses.

Investigation-only instrumentation and probes have been removed. These findings
are retained to avoid repeating the same unsuccessful fixes.

## RV-PRES-002 — Curtain stack

### Walls and top alignment

The inner reference path honors its signed trim, and the inner wall sits on it.
Outer Wall derives from Outer Bounds. Each extra wall sits at its own
horizontal offset from the inner or outer wall path, and the reference path
remains the smoke and annulus reference. Enabled walls build outermost first
and each must stay strictly inside the previous one, except where two walls
share an offset: coincident walls are legal and exempt from the containment
check, which no loop can pass against a copy of itself.

Every wall remains plumb from buried skirt through its fixed world-Y top. The
pass-through walls (the inner wall and every enabled extra wall) resolve
terrain and water independently and combine their highest datum with Outer
Wall's independently resolved datum. One shared Minimum Clearance Above
Highest Terrain is added to the highest of those datums, producing one
completely flat top for every pass-through wall and Outer Wall regardless of
their elevation difference; lower paths receive taller wall spans, and the top
never follows the ground. With a positive minimum clearance, a path whose
complete extent is underwater must still end above nominal ocean or lake
water. Animated ocean waves are ignored. The terrain maximum is read from the
heightmap at every grid crossing of each edge, so a hill between two corners
raises the top; the `RV_CURTAIN event=terrain_search` line shows the
corner-only maximum beside it.

Each built wall reports `RV_CURTAIN event=wall_top` with its lowest and
highest top vertex beside the resolved plane, whose spread must be zero, and
`event=wall_clearance` with the greater of the two-metre terrain/ocean walk and
the path's resolved terrain/water datum. Clearance from the lowest built top
vertex must not fall below the layout's captured minimum by more than 0.1 m.
`event=height_settings` must report that same captured value, including after
an override change and in a standalone fixture using runtime defaults.

In a diagnostic run, inject a non-flat top and then an insufficient-clearance
top at the geometry/verification seam. Each must emit `event=wall_top_violation`
and `event=build_failed action=cleared_invalid_generation retry=stopped`, with
no subsequent mesh or collision upload for the rejected wall. Begin with a
successful generation and repeat at the same revision to check that its meshes,
collision, occluders and runtime probes are removed too. With a provider,
authority must publish unavailable state to a connected client; fresh veil and
rules-boundary queries must fail and smoke and markers must clear. A local proxy
failure must also withdraw local queries without changing authority's replicated
gate. A stale failure must not withdraw a newer revision. Repair the fault and
explicitly reactivate authority, or advance a proxy's provider revision, then
observe a complete rebuild and readiness before accepting recovery.

The two terrain walks share `GetSurfaceY()` and cannot independently establish
heightmap readiness. Check a distant inland loop before and after approaching
it; compare the returned heights and resolved top, rather than treating agreement
between the walks as evidence that terrain data was loaded.

Visuals, particle containment, object occluders, ordinary outer collision, and
runtime probe volumes share a floor 100 m below the terrain bounding-box
minimum, or Y = -1000 without terrain. No wall-bottom terrain samples are taken.
Wall chunks meet at shared boundary positions without internal caps or shelves.

Every pass-through wall and Outer Wall picks its own `.emat` directly, with no
material presets and no object-occlusion checkboxes. Every visible wall builds
world-occluder volumes whatever its material. Repeat with several material
resources to establish that the choice does not matter. Disabling a wall or the
curtain master removes its volumes. Other walls, material resources, offsets,
particle containment and outer blocking collision must remain unchanged. The
retired Transparency slider and its six White/Black material variants are
absent, and saved worlds contain no references to their fields or resources.

In both polygon fixtures, inspect every edge and corner from both sides, above,
below, face-on, and obliquely. Include a fully underwater path and a shoreline
path where terrain is higher than water. Record terrain and water path maxima,
selected top datums, the minimum clearance, the shared resolved plane, panel counts,
bounds, and fallback diagnostics. Include large elevation differences with
either the inner or outer path higher. Author extra walls at distinct
horizontal offsets including `0.3048 m`, verify positive offsets always move
toward the play area and that gaps between walls stay visible from inside and
outside, and test material choice and particle containment independently per
wall. Confirm the `RV_CURTAIN event=pass_through_wall` lines report the
`label`, `reference`, `horizontalOffset`, `resource`, `particleContainment`,
`backing` and `castShadow` actually authored, and that `event=outer_material`
reports the `resource` and `blockingCollision` actually authored. Outer Wall
never draws its away-facing skin.

### Wall-height resolution

The layout resolver takes no fixed-spacing terrain samples. It shares corner
height reads between adjacent edges, reads the heightmap at every grid crossing
of each edge, includes native lake and river water-geometry bounds, and uses
nominal ocean level. A water candidate requires native lake or river identity as
well as Water-layer geometry — a Water-mask-only query mistakes the previous
wall's own outer collision for water, because that collision belongs to all
layers.

Compare editor and runtime resolution for a submerged lake loop, a dry-bank lake
crossing, a path through two elevated lakes, an inland loop, a very long span,
offshore ocean, and the terrain boundary. Every full layout keeps one shared top
and its authored corner topology, and a long edge keeps its length even when its
terrain query is clipped.

### Continuous wall and corner roundness

Keep the same point handles while sweeping Corner Roundness from zero to one and
restarting Play. Outer Wall follows the zone's Corner Roundness. Zero retains
the original sharp outline; increasing it rounds more of each corner, and each
wall stays continuous across its mesh chunks. Inspect long spans, the closing
join, the top edge, and both wall faces for gaps. Check the ground line, smoke,
and rule boundary against the rounded shape. Repeat with concave polygons,
reversed winding, moved and rotated parents, and narrow offsets that must
reject invalid geometry.

An unauthored curtain builds one inner wall on the reference path, using
Variant 1 by default.

### Annulus coverage

The outer wall is distance-derived at Outer Bounds. The final outer loop
contains the logical boundary, the trimmed inner reference loop, and the inner
wall loop.

Different inner and outer point counts and reversed winding produce one complete
non-crossing annulus. Runtime probe boxes follow paired inner/outer references;
inspect their intentional overlap near concave sections and their coverage at
the chosen interval.

Exercise unequal point counts, reversed winding, and an inner-edge crossing
notch. Inspect every caster and probe sector from above and below. Compare each
changed probe layout's debug boxes with the updated wall paths.

### Occlusion and collision

Client object occluders exist for every visible wall of any material and share
that wall's resolved top and buried depth. Inner visual walls remain passable.
The inner wall and each enabled extra wall with particle containment on create
one client-local static triangle-mesh collision geometry per chunk from that
chunk's render vertices and indices, on the Foliage layer only, so smoke
collides with both faces while characters, AI, and vehicles pass through. Each
wall's particle-containment toggle works with any material, independently of
smoke emission or object occlusion. Collision uses the full slab even when a
wall's backing is off.

When ordinary outer blocking collision is enabled, each closed outer wall chunk
owns one matching triangle mesh at a fixed 0.05 m thickness and each straight
collision section one native oriented box at a fixed 5 m thickness, on
`Static | FireGeometry`. There is no outer particle-containment toggle or
corner-filler geometry. A successful rebuild replaces generated wall collision
with the matching current wall geometry; stale collision must not survive
removal or a changed authoritative revision.

Fill the gap between the inner wall and an extra wall with vanilla M18 or
RainbowVeil smoke and observe containment from both sides along straight spans
and corners. Cross both faces on foot and in several vehicle sizes to verify
particle containment stays passable. Repeat with each wall's particle toggle
and several material resources. Inspect
`RV_CURTAIN event=wall_collision`. Exercise outer blocking
collision with its own enable flag, including collision-only generation, and
ensure it does not mask an inner containment check. Exercise master disable,
outer-visual disable, collision disable, mesh-buffer capacity, transient retry,
provider replacement, `MISCONFIGURED`, and `CLEARED`. Compare short and long
edges with identical corner topology: each generated chunk reports one collision
geometry, and the chunks together reach the visual wall's full buried depth and
top without internal caps or shelves. Repeat after rebuild and removal to detect
stale geometry.

For diagnostic sphere coverage of large outer walls, run
[`RV_CurtainCollisionValidation`](../addon/Worlds/Testing/RV_CurtainCollisionValidation/README.md).
It throws a native sphere at the production tiled mesh, at seeded random face
positions and actual chunk joins from both sides, records contacts and crossing
positions after physics steps, and requires two unobstructed control throws.
Accept only its final `RV_COLLISION_TEST event=complete status=PASS`, with all
requested throws blocked, zero crossings, zero inconclusive results and both
controls passed. This covers the configured sphere, speeds and sampled
positions; it does not establish character, vehicle, particle, occluder or
performance behavior. Report the requested sphere CCD override with the result.

For the focused character and vehicle requirement, the same world's
`RV_CurtainGameplayValidation` entity runs alongside the sphere throws. It
sends a stock rifleman through its character controller and launches a
stock M998 Humvee toward a face and an actual vertical chunk join, from both
sides, without changing their colliders or CCD settings. The world passes only
when both `RV_COLLISION_TEST event=complete status=PASS` and
`RV_GAMEPLAY_COLLISION event=complete status=PASS blocked=8 crossed=0 inconclusive=0 controls=2`
are logged.
The Humvee receives one initial velocity and then coasts under native physics;
report its observed contact speed separately from its launch speed.
This is local NPC and vehicle collision coverage, not connected-player,
multiplayer, navigation or performance validation.

Two traps when checking this natively. A physics body on an empty host is missed
by native entity traces — invisible outer hosts need a camera-masked copy of the
panel mesh before a query finds their containment. And a particle collision
preset must be referenced by its native identifier `"{5DC8DBF6E2ACBAF5}"`, not
by the display-name string in `CollisionPreset`: the display name reads back
correctly from container inspection while the simulation ignores it, so verify
against actual smoke contact rather than the authored value.

### Closed-zone soft contact

With **Soft Contact** on a static closed zone, no outer collision mesh is
generated and the field replaces it. Walk and drive into the wall, on hilltops
and over water, and check that lift, shove, contact damage and the third-person
camera behave as they do on a straight wall. Crossing the built outer loop must
stay lethal. With both shove randomness sliders at zero, the calculated rebound
must remain on the safe side. Check each slider alone at maximum: horizontal
changes heading while retaining elevation; vertical changes elevation while
retaining heading. Both at maximum allow any direction, including toward the
wall, while preserving shove strength.

No stale contact state may survive a rebuild, zone change or clear.

For the unattended force measurement, run
[`RV_ClosedWallVehicleLiftExperiment`](../addon/Worlds/Testing/RV_ClosedWallVehicleLiftExperiment/README.md).
It drives a stock vehicle at a static closed face and logs the gap at contact,
the rebound and the hit zone, against the same settings as its straight
counterpart.

### Environment probes

With probes enabled, runtime cave probes are generated along the outer wall
from the resolved wall layout. Headless servers create none.

## RV-ROOF-CONTAINMENT-001 — Invisible curtain roof

In a graphical `RV_Authoring` session, enable **Settings > Curtain > General >
Roof Enabled** and restart Play. Use rising smoke that queries Foliage and
keep a registered character or vehicle near the reviewed stretch so proximity
gating leaves collision active. Smoke beneath the band must meet a flat roof
at the shared wall top, from the inner curtain position to the outer curtain
position. Smoke inside the play area remains uncapped. Inspect from above and
below with the separate roof shadow caster disabled: the containment roof must
be invisible and add no shadow or object occlusion. Look down through smoke
around its plane: there must be no tinted or reflective cap, and smoke must
not be cut off visually along the roof surface. Cross its plane with a
character, vehicle and projectile; none may be blocked by the roof.

Repeat with a signed inner position trim, changed Outer Bounds and clearance,
rounded and concave polygons, reversed winding, and a translating straight
wall. Check corners, the closing join and chunk joins for leaks. The moving
roof must remain aligned with both walls without leaving collision behind.
Turn individual walls and Environment Enabled off while keeping Curtain and
Roof Enabled on: roof containment must remain. Turn Roof Enabled or Curtain
Enabled off and rebuild: the old roof and its collision must disappear.

Exercise an enabled arena value with an untouched matchup override, an explicit
false override, and a cleared override. Only the roof choice may change;
unrelated curtain properties must inherit normally. Repeat selection and
teardown to check cleanup. A connected client builds its local containment,
while a dedicated server creates no particle roof.

## RV-PRES-003 — Runtime cave probes

Compile PC and HEADLESS scripts. Enable the probe and debug bounds in a preview.
Check `probe_activated mode=runtime_cave`: the count is
one for an open straight wall and one per long, parallel side of a closed
wall, independent of collinear subdivisions. Bends use at most the configured
interval along the longer paired edge. Check an octagon, rounded outline, and
a concave wall with varying gaps. Every outer-wall portion should sit at full
probe strength, including near corners and the top edge. The fixed `BoxLerp`
is 2 m; inspect concave layouts for more than a few metres of spill into the
play area.

Compare lighting inside, across the gap, at the outer wall, and above the top.
Change interval, wall gap, position, rotation, height, and rounded shape through
the normal provider/configuration rebuild path. Verify old volumes disappear,
new boxes match the updated walls, and the fade remains continuous. No export,
import, or matching baked asset should be required. Repeat disable/enable and
match teardown; no probe entities or debug lines should survive. Test a late
joining graphical client separately. A compile or a spawn log alone does not
validate the visual result.

Open issue: inside the ring the ground darkens but building walls do not change
on their shaded sides. The fire station's base prefab includes a `ProbeHouse_Base`
descendant at priority 5, matching the zone probe's priority 5; that interaction
is a candidate, not a confirmed cause. To isolate it, compare identical
probe-free props at several heights inside and outside, then compare the
building with its own probe temporarily disabled, restoring it afterwards.

## RV-RULE-002 — Implemented rule effects

Test every server rule with at least two networked clients where authority or
replication is observable, and every local rule with a real graphical client.
Every rule clears or restores only the state it owns when the query disappears,
the player dies or changes character, the component is deleted, or the effect
region is left.

### 1. Centralized torso bleed

Exterior progress scales exactly one configured torso bleed as
`torso.GetMaxBleedingRate() * progress01`. An existing torso bleed is preserved
as a baseline and the zone rate is added. Re-entry restores the current combat
baseline; wounds on other hit zones are untouched.

Test `0%`, two intermediate percentages, `100%`, beyond Outer Bounds, and
re-entry, with and without a pre-existing Chest bleed. Exercise bandaging,
external DPS changes, death, respawn, disconnect, character replacement, and
teardown.

### 2. Vehicle effects: shared contract

`RV_RuleVehicleEffectsComponent` samples each vehicle once per evaluation and
derives one strength that impairment, damage and feedback all consume. Verify
that changing the evaluation interval, the start/end window or the strength
exponent moves all three together, and that `event=ready` reports the values you
authored on one line.

Verify the master flag suppresses all three while retaining their individual
tuning, and that each effect's own flag works independently of the other two. The
case the merge introduced is **feedback with damage off**: the corona and audio must
run from the shared strength alone. Verify the inverse too - damage with feedback
off must be silent and invisible.

Each effect is validated only when it is enabled, so confirm that an invalid
value in a disabled group does not prevent the other two from starting.

A vehicle with no damage manager, a destroyed manager or a proxy default hit zone
must still be impaired and still show feedback; before the merge any of those
dropped it from the rule entirely.

### 2b. Vehicle effects: damage

Every world-discovered drivable root with positive rule strength gets one
server-owned `TRUE` DOT on its default hit zone, whether occupied or not. Damage
uses the greater of the existing TRUE baseline and the zone fraction; multiple
occupants do not multiply it, cleanup restores the live baseline, and health
already lost is never repaired.

Test an occupied and unoccupied wheeled vehicle, armored vehicle, and helicopter
across the complete percentage window. Include multiple occupants, re-entry,
repair, pre-existing TRUE and FIRE DOTs, destruction, deletion, disconnect, and
dedicated-server replication. Verify the bounds-relative feedback anchor on each
vehicle, the anchor following a vehicle that pitches or rolls, ten presentation
stages, the corona sheet refitted to each vehicle's footprint and moving with
it, late join, graphical client
visibility, a single sustained static bed per vehicle that steps between its
baked volume stages as strength moves, dedicated-server particle and audio
suppression, no audio audit warnings, and cleanup. Preserve the complete stack if the historically reported
entity-not-found exception recurs.

### 2c. Vehicle effects: impairment

Every world-discovered drivable root with positive rule strength is decelerated
against its own motion by `min(coefficient * strength * speed,
maximum * strength)`, applied per frame and capped so it can never reverse the
vehicle. Nothing is written to the vehicle, so leaving the window simply stops
the force; health is never touched.

Verify mass independence directly: a wheeled vehicle, a helicopter and a boat of
substantially different masses must show the same deceleration at the same
strength. Verify both ceilings scale with strength, so half strength never
exceeds half the maximum at any speed. Verify descent is never opposed with
Resist Climb both on and off, and that climb is opposed only when it is on.

Horizontal and vertical are separate budgets, so verify the vertical bite no
longer varies with airspeed: a helicopter climbing at a given rate must lose the
same climb whether hovering or at cruise. The climb axis resists a 1.5 s
filtered signal, so the cases that matter are the ones that separate sustained
climb from oscillation - a boat on waves and a car over crests and jumps must
show no net downward push, while a sustained climb is resisted fully. A boat
being driven under is the specific regression this filter exists to prevent.

Verify directionality against the authored geometry with `event=outward` before
trusting any feel report: travelling outward must keep full strength and
travelling back toward the play area must scale by the inbound value, on both
axes. Include a concave zone outline and cross the medial axis outside a reflex
vertex, where the exterior gradient is genuinely discontinuous and the slew
limit is the only thing preventing a step in force.

Test the complete percentage window occupied and unoccupied, across re-entry,
deletion, destruction, zone swap and a lost boundary query. Confirm the effect
composes with vehicle damage when both are enabled and that each can be disabled
independently.

Dedicated-server replication is the open case: the rule is server-authoritative
while native vehicle movement is owner-predicted, so a driving client must be
checked for correction pops before this ships. See
[Vehicle effects](rules/VEHICLE_EFFECTS.md). The unattended runs that
established the mechanism are in the
[measured record](rules/VEHICLE_EFFECTS_VALIDATION.md), driven from
`Worlds/Testing/RV_VehicleEffectsTest`.

### 3. Chromatic aberration

Signed percentage maps through the independent start and end window to native
chromatic-aberration power. RainbowVeil and morphine compose by `max`; cleanup
clears only RainbowVeil's contribution.

Traverse below Start, at Start, the boundary midpoint, End, and beyond End.
Repeat with morphine active, UI suspend and resume, camera replacement,
controller loss, death, re-entry, and teardown.

### 4. Vision darkening

Signed percentage maps through an independent window and the `0`, `25%`,
`50%`, and `100%` visual-opacity anchors. The overlay is primary; EV changes only
when explicit exclusive ownership is enabled, and is restored only when this
component applied it.

Traverse every positional and opacity anchor, then repeat with EV off and on,
camera replacement, controller loss, death, re-entry, teardown, and camera
effects independently toggled.

### 5. Radio range

The server reduces every carried transceiver's transmission range through its
own percentage window, preserves independent baselines and external changes,
clamps minimum range per radio, and restores on every exit or lifecycle path.

Use two clients and radios with different ranges and transceiver counts. Test
the complete window, inventory removal, death, disconnect, teardown, powered and
unpowered inventory state, and an external range change while active.

### 6. Consequences remain authoritative

A deliberately stale or disagreeing client snapshot may show a wrong local
warning but cannot apply bleed, vehicle effects, or radio-range mutation. Server
state always decides consequences.

## RV-MEMBERSHIP-001 — Shared player and vehicle observation

The shared membership layer delivers one sampling pass to every consumer.

- Player lifecycle: spawn inside and outside, death, respawn, controller
  replacement, disconnect, late join, compartment entry and exit, seat changes.
- Provider lifecycle: stable zone selection, provider unavailable and available,
  snapshot replacement, runtime availability changes, straight-wall movement.
- Vehicle discovery: occupied, parked, abandoned, newly spawned, destroyed,
  deleted, initially far outside the zone, multiple collision children,
  high-speed crossings.
- Authority and topology: listen server, dedicated server, remote client, and
  late join, with local-player and server-player lane independence.
- Parity: camera and vision strength, bleed and radio cleanup and baselines,
  vehicle TRUE-DOT continuity while asleep, and one-second roster refresh
  latency.

`RV_ZoneMembershipHistory` and the
[membership regression fixture](../addon/Worlds/Testing/RV_ZoneMembershipRegression/README.md)
guard scheduling, registration during dispatch, disconnect delivery, provider
recovery, and bleed-state cleanup. Neither drives a connected controlled entity
or a vehicle across the boundary, so neither covers the lanes above.

The production server-vehicle lane refreshes its roster once per second from
the vanilla editable-entity registry, which runs no world query; without the
registry it falls back to a one-second global census.

## RV-INTEGRATION-001 — One provider, multiple consumers

A mode may author many locations but selects one shape per match. RainbowVeil
presentation and rules and VoroDeploy read that provider snapshot rather than
carrying geometry copies.

Confirm that marker, bleed, and VoroDeploy startup all agree on one selected
polygon, and that bot and player replacement lands inside that provider shape.

## RV-SHARED-DEFAULTS-001 — Shared authoring and runtime

Real loaded entities resolve the shared Settings prefab and start the shared
runtime during Play. Establish this against live components and their actual
resource containers, not a world-free model. See
[shared defaults](SHARED_DEFAULTS.md) for the authoring model.

- A selected override host overrides only the properties it sets and restores
  the base value when cleared; repeated selection does not leak values into
  the base.
- Select Settings in Workbench: Boundary is on Curtain and Ground Line is on
  Debug (`RV_DebugSettingsComponent`), so Settings has one each of Rules,
  Curtain, Environment and Debug, and no entity fields. Inspect the feature
  categories and verify that inner and outer curtain controls share Curtain.
  Arena and matchup Settings reuse `RV_DefaultSettings.et`, with the same four
  components. An untouched matchup must retain an arena value even when the
  shared prefab explicitly sets a different value.
- Set one Curtain property on a matchup override, then change a different
  Curtain property on the arena and restart Play. The matchup keeps its own
  property and inherits the changed arena property. Reset the matchup's
  authored property and verify it inherits again.
- Set properties to Off and zero, clear a resource, edit one nested smoke
  field, and replace the Extra Walls list. Resolve each in Play and verify
  untouched fields in the same groups retain their arena values. Restore each
  override and restart to verify inheritance resumes.
- A change to a shared default reaches untouched polygon and circle instances,
  while an instance that authored its own value keeps it.
- After promoting a complete authoring preset, reset the preview's promoted
  overrides and the corresponding existing arena and matchup overrides. Start
  fresh Play sessions in the authoring world and each consuming arena. Verify
  that disabled smoke groups remain absent and enabled groups retain the
  preview's particle resource, wall reference, height, offset and spacing.
  Place an untouched arena from the starter and verify it inherits the same
  presentation without additional instance edits.
- A populated Extra Walls list on an override replaces the inherited list, and
  clearing that property restores the inherited walls. Author inherited walls
  disabled to drop them.
- Each Settings child carries one instance of every inherited group, with no
  duplicate child. In Everon's islanded in a stream of stars layer, the matchup itself has no
  Rules, Curtain or Environment settings components; edit all three on its
  inherited Settings child. Restart Play with that matchup selected and verify
  its curtain and smoke overrides still apply. Reset one of those properties
  on the child and verify it follows the arena again.
- General on Rules and Environment exposes an independent master switch.
  Author Off at the arena level, inherit it in an untouched matchup, then author
  On on another matchup. Reset that override and verify the arena's Off value
  returns. Individual feature enable flags and tuning must remain unchanged.
- With Curtain Off and Environment On, enabled smoke, glints, probes and static
  shadow caster tiles (see RV-SHADOW-CASTER-001 below) still build from the
  same calculated paths and heights. No wall meshes, wall collision or object
  occluders remain.
  Smoke containment by absent walls is intentionally lost. Verify the rule
  boundary and enabled player/vehicle effects still work outside the play area.
- Turn Environment Off while leaving Curtain and Rules On: all environmental
  entities are removed, including pending particle spawns and probe debug
  bounds; physical walls and rules remain active. The exact ground line remains
  governed by its own flag in every combination.
- Turn Rules Off during a selected override: rule consumers stop, radio and
  screen effects restore their previous state, and vehicle feedback is removed.
  Re-enable and verify each individually enabled rule resumes. Repeatedly
  select and clear overrides, including all masters Off, and confirm the match
  presentation readiness check completes without waiting for absent geometry.
- Corner Roundness is on the Settings child's Curtain component under Boundary,
  with existing authored values preserved.
  Select and clear a matchup roundness override; both the published veil and
  rules boundary must change together, and clearing restores the arena outline.
- A feature added to the shared runtime prefab starts in both RainbowVeil and
  the consuming game mode, with no consumer adapter entry.
- A consumer resolves the shared feature owner for its match-root binding and
  teardown, rather than looking for the curtain directly on the game mode —
  looking directly causes repeated preparation and teardown failure.
- The complete consumer scenario reaches PREPARING, STARTING, and LIVE with
  `failure=NONE`, completes a match, passes TEARDOWN, and selects the next
  arena for a second generation.

Native prefab member IDs and Hierarchy components are required for child
overrides to stay attached during Play.

## RV-SHADOW-CASTER-001 - Static shadow caster tiles

The Roof Shadow Caster category in `RV_EnvironmentSettingsComponent` shades the
band between the inner and outer walls with flat, invisible, zero-thickness
tiles at the walls' shared flat top. It sits under the Environment master
switch, independent of Curtain Enabled, and has no collision. Only graphical
clients build tiles; a dedicated or headless host logs `shadowCasterTiles=0`.

The script default is off. `RV_DefaultSettings.et` turns it on with both edge
offsets at +2 m. The Saint-Pierre arena layer and `RV_TornadoTest` turn it off.
Neither edge offset moves a wall.

Wall and roof shadows may fall anywhere, including outward past the outer wall
and into the play area. The +2 m inner offset leaves a thin lit gap at the inner
wall. Lit gaps elsewhere are expected only at reflex corners of the play area
and where neither a wall nor the roof shades the band.

The tiles are a static roof that sits over its footprint at any sun.

Read the graphical client's log. A successful build logs
`RV_CURTAIN event=shadow_caster_tiles spans=<n> rows=<n> tiles=<n> tileSize=50 casterY=<y> material=<emat>`
and `RV_CURTAIN event=build_auxiliary` with `shadowCasterTiles` equal to
`tiles`. `casterY` equals the `topY` of the `event=wall_top` lines. `material`
names the authored material, by default the base-game Mi-8 shadow-caster
`.emat`.

A caster that cannot be built is skipped with
`RV_CURTAIN event=shadow_caster_skipped reason=<reason> snapshot=<serial>`
while the walls and the rest of the generation still build. The reasons are
`shadow_caster_inner_offset_failed`, `shadow_caster_outer_offset_failed`,
`shadow_caster_non_crossing_pairing_unavailable`, `shadow_caster_tile_cap` and
`shadow_caster_generation`. The cap is 4096 tiles of 50 m, both constants in
`RV_BoundaryCurtainComponent`; its skip follows
`RV_CURTAIN event=shadow_caster_tile_cap tiles=<n> cap=4096 tileSize=50`. Any
skip in a shipped arena fails this check.

For a closed loop, run `RV_Authoring`. From inside the band and from inside the
play area, the band is shaded up to the inner wall with a thin lit gap.

For a moving straight wall, run
[`RV_StraightWallTerrainValidation`](../addon/Worlds/Testing/RV_StraightWallTerrainValidation/README.md).
The band side of the wall is shaded. After the wall moves, the shadow has moved with it, and
`RV_TRAVEL_TEST event=complete result=pass` still logs.

The shade is a shadow, not a decal: a binary cutout with no partial opacity.
Like any shadow cast by the roof tiles it is not drawn beyond the renderer's
shadow distance, about 150 m from the camera, so review the band from within
that distance; an unshaded band farther out is not a defect. Walls still shade
past that distance through their far-shadow stand-ins; see the wall-cast check
below.

Compare frame rate in the same view with the caster on and off; there must be
no difference.

Every visible inner and outer wall casts a shadow, whatever its material, and
so does a visible extra wall with Cast Shadow Enabled on. In daylight the
ground beside each wall, on its side away from the sun, is shaded, into the
play area where the shadow reaches. The walls look the same as without their
caster surfaces: the caster surface draws nothing. An extra wall with Cast
Shadow Enabled off logs `castShadow=0`, logs no `event=far_shadow_proxies`, and
casts only through its material's own `CastShadow`.

Wall shadows continue past the realtime shadow distance through the far-shadow
stand-ins. Each casting wall logs `event=far_shadow_proxies` with `failed=0`
and one stand-in per edge. From within about 1.5 km of a wall, in daylight,
the ground on the wall's side away from the sun is shaded beyond 150 m as well,
as one continuous band along the wall with no dots or gaps. Close up the
stand-ins are invisible, add no dark column to the near shadow, and can be
walked and driven through. After the warmup-to-match rebuild there is one band,
not two.

## RV-TORNADO-001 - Spawn location and roaming permission

Use `RV_TornadoTest` to observe the native closed-wall director. For straight
walls, run `$MilSlopTestContent:Worlds/Testing/AL_ArenaGeometryValidation/AL_ArenaGeometryValidation.ent`.
Its loaded-world observer selects both roaming settings and records the initial
native spawn position and subsequent signed distances.

`RV_TornadoTest` authors a 50 percent chance with one spawn attempt per second
and a maximum of one funnel; `AL_ArenaGeometryValidation` authors 100 percent.
Both author a zero player-proximity radius. Deterministic population needs 100
percent chance and zero player-proximity radius.

Every initial spawn must be outside the current inner wall at its
configured clearance in both modes. With entry disabled, subsequent paths stay
outside within the recovery tolerance. With entry enabled, observe a funnel
crossing into the playable side after an exterior spawn. In both modes no funnel
passes the outer wall beyond the recovery tolerance. A closed concave arena additionally needs a hosted observation
of destination paths that could form a chord through the playable area.

On the actual map, spawns must occur near a connected player along the wall and
be skipped with no live players. Verify funnels and their effects on a remote
client; native local observations do not establish replication.

## RV-PERF-001 - Everon performance of the three variants

RainbowVeil has three performance variants: a moving straight wall, a static
straight wall and a static closed wall. There is no moving closed wall
variant. Each is measured in a hosted Everon match with its normal arena
content and rules.

No variant may regress against its pinned baseline, compared over repeated
captures on the same machine, build and settings. A capture counts only when
its correctness gate holds: the match stays live in the scenario's arena with
no script or configuration error, and the moving straight wall moves without
wall or smoke rebuilds. A faster capture that fails its gate is not a result.

Run `milslop/enfusion_addons/MilSlopEveron/TestContent/tools/Invoke-MSEveronWallBenchmark.ps1` from the repository root.
`-Scenario` selects `straight-moving`, `straight-stationary` or
`closed-stationary`, and the default runs all three. The
Everon benchmark runbook (`milslop/enfusion_addons/MilSlopEveron/TestContent/docs/RV_EVERON_BENCHMARK.md`)
owns the arenas, cameras, capture timing, repeat count, baseline promotion and
comparison. Results and baselines stay in the ledger outside the checkout and
are never committed.
