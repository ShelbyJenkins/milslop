# VoroDeploy geometry and cost model

VoroDeploy resolves every placement through one path: the queued
`VDEP_SpawnServiceComponent` and its bounded candidate pipeline. It
deliberately does not run a full small-population Voronoi construction for
every spawned actor — that construction finds excellent empty-space maxima,
but repeating it for a large wave does more work than spawn placement needs.

## Coordinate model

All tactical and separation distances are horizontal XZ distances. Altitude is
resolved later by the ground validator. An actor's hard separation from another
actor is:

```text
request radius + other radius + max(request tolerance, other tolerance)
```

This floor is never relaxed. Enemy and ally preferences are applied outside it.

## Structured service path

One request follows this sequence.

### 1. Latch the effective area

The router begins one coherent query on the overall area, optional team
regions, insets, and exclusions. It computes the route metadata once and uses
that snapshot for every subsequent read.

An explicit round-start request filters its affiliation binding to the single
designated round-start region. A reusable designation remains eligible for
standard requests; a round-start-only region becomes an exclusion for standard
routes. Round-start capacity never falls back to the overall area.

Binding-wide named interior seeds and fallback anchors are filtered with the
same timing. A position that belongs only to an inactive sibling region is
ignored for that request. Missing entities, positions outside every configured
region, and invalid positions in an active region still fail closed.

An arena's effective area can be the overall area or a union/intersection built
from its bound team regions. A configured overall-boundary buffer and the actor
profile's boundary clearance are hard constraints.

A team region is routed only while its intersection with the latched overall
snapshot holds a point with the actor's boundary clearance. The router looks
for that point among the region's own seeds, its clearance-inset boundary
samples, and the overall area's point nearest the region's centre, which
catches an overall area left wholly inside the region. Boundary samples are
2 m apart up to 256 of them, and a remainder narrower than that spacing counts
as covered. A covered region is dropped for that request only. Every request
tests again, so an overall area that moves off a region routes it again on the
next request.

When every eligible region is covered and the overall area resolves at
runtime, the request waits and retries instead of failing. A team that routes
only through its regions therefore waits out a moving wall rather than
spawning outside it. A static provider-backed area also resolves at runtime,
so a region authored wholly outside it makes its team wait rather than fail;
the region's one `region_unavailable` warning names it.

### 2. Cull irrelevant participants

Let `c` be the effective area's centre, `R` the radius of a circle that fully
contains it, and `I` a participant's maximum influence distance. A participant
is irrelevant when:

```text
distanceXZ(participant, c) > R + I
```

No point inside the effective area can then be within `I` of that participant,
so removing it is exact, not heuristic.

`I` is the maximum of the hard collision floor and:

- preferred enemy distance for enemies;
- preferred ally distance for friendlies; or
- zero for unclassified occupants.

Committed anchors are culled by the same rule. The subject entity is excluded
from its own checks.

### 3. Build a bounded candidate pool

Candidates come from:

- configured fallback anchors;
- interior witnesses supplied by the effective area;
- overall and region centres; and
- a deterministic two-dimensional low-discrepancy sequence over each area.

The sequence uses radical inverses `u` and `v` in bases 2 and 3. A polygon,
including one clipped by the overall area, keeps samples inside its outline:
`u` picks an ear-clipped triangle by area, and the rest of `u` with `v` places
the point in it. Other areas use radius `sqrt(u)` and angle `v`, area-uniform
in the enclosing disc. The request ID, session ID, and attempt number select a
stable layer across the eligible regions.

Regions are sampled in the order of the allies standing in them, fewest first.
An ally stands in a region when its outline holds them and, for a region with a
floor band, the band holds their height. Regions with equal counts keep their
authored sequence from a random start, so none of them always leads. The
guaranteed first sample goes to the first region in that order, and each
budget-limited retry starts one region later. When time remains for more
samples, the rest come from a retry-specific block so a full candidate build
does not spend its physical-validation budget on the previous attempt's
highest-ranked points. Round-start overflow that spreads from a designated pad
counts no allies.

When a request's regions have more than one priority, generated samples follow
the order selection accepts them: the highest-priority regions take them until
they hold one candidate fewer than the request may physically validate, so the
next priority keeps a check, or until half of the attempts or of the remaining
time budget is spent. The lower regions then share the rest in the same
rotation. Within each priority the emptier regions still come first.

For a single region with an enclosing rectangle at least four times as long as
it is wide, solo placement first samples an aligned lattice. Rectangles supply
their authored axes; polygons cache bounds aligned to their longest edge when
the polygon changes. The bounds are proposals only: clipping, concavity, inset,
exclusion, actor and physical checks remain authoritative. The lattice keeps
the actor's boundary clearance and uses `2 * (radius + separation tolerance)`
spacing or greater (1.5 m for stock infantry), so early arbitrary placements do
not fragment a densely occupied strip. Its virtual cells cost constant storage.
The request advances a cursor by cells actually examined, so a soft time-budget
cutoff cannot skip the tail of every retry block. New submissions start fresh;
replacement of an existing queued request retains progress. Every fourth retry
uses ordinary continuous sampling to recover positions between blocked lattice
seats. Formations, disconnected-region routing and preferred-pad overflow keep
their existing sampling. Explicit fallback anchors are retained; ordinary
centre/interior seeds and projection recovery are omitted during lattice passes.

Generated points outside the effective area are rejected. Defaults cap
generation at 64 attempts, retain at most 16 cheap-valid candidates, and stop
candidate construction at a soft 4 ms main-thread budget. Fixed points may use
at most half the candidate slots, with at most that many fixed-point attempts,
and half the soft budget: a region's seed can be blocked for good, while a
fresh sample cannot. Region seeds and centres follow the sampling order above.
Their starting index rotates, and alternate retries omit fixed points entirely
so high-ranked but physically blocked witnesses cannot monopolize validation.
Every build attempts at least one fresh generated point, even when fixed work
spent the soft budget. This guarantee does not grow with the number of regions.

The budget gates the sampling loop and expensive projection recovery. Once the
budget has been reached, an empty pool retries from the next sample layer on a
later frame instead of projecting against a dense outline. It also reports an
inconclusive `SEARCH_BUDGET_EXHAUSTED`, never `CAPACITY_EXHAUSTED`.
Physical-check exhaustion has the same explicit retryable outcome. When a
standard request allows `FALLBACK_TO_OVERALL_RANDOM`, four inconclusive primary
searches permit an attempt through that configured route. If no physical checks
remain, the fallback receives the next attempt's budget before pads or team
sampling. After a failed fallback, primary searches resume. This policy never
claims the primary region is full, caches no failed positions, and retains every
collision and exclusion check. `WAIT_FOR_CAPACITY` and designated round-start
regions continue waiting inside their authorized area.
The fixed steps around the loop must stay cheap on their own: an intersection
tests its smaller child first so a miss costs the few-vertex team region rather
than the arena outline, and a polygon's nearest-interior recovery tries
edge-normal offsets only for the eight edges nearest the query point (then
walks toward the centre). A candidate build that still exceeds eight times the
budget logs `VDEP_SPAWN event=slow_candidate_build` naming the area, so a
regression shows up in the host log rather than as a frame-rate complaint.

#### Tested spots

When a session opens, the service tests each team region's spots once: 80
samples of the same sequence, each checked for everything a session cannot
change. That is clearance from the region's own outline, the region's sound-map
filter, a floor, slope, and standing room for the stock character (0.5 m
radius, 2 m tall). A region with a floor band or on a vehicle is tested against
its own structure, ignoring characters, loose bodies and other vehicles. The
spots that pass are kept in the region's frame, so a region on a ship carries
them along. The pass takes 4 ms of each frame beside the spawn worker and
prints one `VDEP_SPAWN event=region_spots` line per region, at warning level
when no spot passed.

A search for a lone character no larger than the stock one draws its generated
candidates for such a region from the kept spots, and tests only what moves:
exclusions and other actors. The area checks a tested spot skips while
the pool is built still run on whichever candidate is chosen (step 6), so a
moved play area rejects a spot it no longer holds. The region contributes no
seed or centre.

A region not yet tested or left without a spot, a batch, a strip lattice,
round-start overflow from a pad and a deck availability check all sample as
described above. So does every other retry, so a team that has filled its
spots still finds room between them. A prop destroyed during the session can
free a spot the pass rejected; the next session finds it.

### 4. Run cheap hard checks first

Before any terrain, water, trace, body-clearance, or navmesh query, each point
must pass:

1. effective-area containment and boundary clearance;
2. no-spawn exclusions;
3. membership in an applicable team region;
4. for characters, the region's or request's sound-map minimums;
5. the actor-cylinder floor against relevant enemies, allies, occupants, and
   committed anchors.

Regions may be stacked, one for each floor of a building or deck of a ship, and
then share an outline. A point belongs to a region whose floor band holds its
height before one whose floor it misses, then to the higher priority, the
nearer floor, and the earlier authored region. A point in a floor region also
keeps its boundary clearance from that region's own outline, because the final
check before materialization pins it to that region.

Candidate positions are deduplicated before physical validation, in three
dimensions: the same spot on two stacked floors is two candidates. Horizontal
enemy and ally distances are computed while checking the hard floors and stored
on the candidate.

### 5. Rank once, scan fallback tiers

Candidates are ordered once. Enemy safety is the dominant score; ally spacing
breaks meaningful ties, then a small random tie breaker prevents identical
patterns.

Ranked team regions first preserve descending authored priority while the full
enemy preference can be met. If that is impossible, the service relaxes within
the safest region before considering all eligible regions.

Within an enemy tier, regions holding fewer allies are taken first. Every
candidate in the emptiest regions is tried through all three ally tiers below
before any candidate in a fuller region, so an empty region at the collision
floor beats an occupied one at 18 m. Each fuller count still waiting keeps one
physical check, so a region with no usable spot cannot stall the request.

For each enemy tier and ally count, ally separation is tested in this order:

```text
18 m preferred -> 10.8 m relaxed -> hard collision floor
```

Enemy distance follows the configured preferred distance and relaxation steps,
then `BEST_AVAILABLE`. A team region's own preferred distance replaces the
configured one for candidates inside it. These nested passes are linear scans
over the same small pool; they do not rebuild geometry or repeat participant
collection.

### 6. Physically validate only survivors

The ground validator may perform terrain height, water, surface, slope, world
trace, body-clearance, and optional navmesh calls. These engine queries dominate
the cost of a failed placement, so the default request budget is six unique
physical validations.

Automatic pads, generated placement, and overall fallback share one mutable
attempt budget and one diagnostics accumulator. Request configuration stays
unchanged. With a one-check budget, pad and generated attempts alternate;
larger budgets reserve checks for generated placement. Pad scans rotate from
the last visited pad and have a bounded number of cheap attempts. Failed pad
work remains in the totals even when a generated position wins. The mandatory
final validation is a separate check, outside this selection budget.

Each candidate stores `UNTESTED`, `PASSED`, or `FAILED`. A later enemy, ally, or
region fallback pass reuses that state and never physically validates the same
candidate twice. Because terrain resolution can move a point horizontally or
vertically, containment, exclusion, region, collision, enemy, and ally checks
are repeated against the resolved point using cheap math.

Success is impossible without a physically validated point. A configured
fallback anchor uses the same validation path.

## Work limits and large waves

With:

- `P` relevant participants and anchors;
- `G` generation attempts, including rejected points and bounded fixed work;
- `C` retained candidates (default at most 16);
- `S` the cost of containment, region membership, and exclusion geometry; and
- `V` physical validations (default at most 6),

candidate construction is bounded by approximately `O(G * (P + S))`, plus
`O(C * C)` sorting of the small retained pool. Each fallback tier scans `C`
candidates. Physical engine work is capped at `V`, with hard checks repeated
after ground resolution. Participant collection and area construction have
their own costs; they are not covered by the sampling-loop time budget.

Repeated placement failures use capped exponential backoff, including human
and AI character requests and positions invalidated before commit. Character
state belongs to the queued request: another team can continue, but followers
in the same FIFO wait until their head succeeds, is replaced, or is cancelled.
Selection alone does not reset the streak. Frame-paced retries start at 1 ms
and reach the configured capacity or no-position cap (defaults 500 / 2,000 ms).

The service defaults `Maximum Frame Paced Batch Size` to one. Larger authored
batch limits still apply to ordinary requests; explicitly increasing this
service limit allows larger atomic frame-paced transactions. Count budgets and
soft sampling limits are not hard frame-time guarantees: one native character
creation or geometry call can still overrun the frame. Measure on the target
host before increasing the cap. Each next-frame solo selection observes the
actor just committed by the previous request.

## Dynamic areas

A dynamic `VDEP_PlayArea` must implement a snapshot contract:

1. `BeginQuery()` captures the provider's current shape and transform.
2. `Contains`, `DistanceToEdge`, `GetCentre`, `GetBoundingRadius`, boundary
   samples, and interior recovery read only that captured state.
3. `GetSnapshotSerial()` advances when the provider state changes.
4. `GetQuerySnapshotSerial()` identifies the state captured by the current
   query.

This works for moving, rotating, or shrinking areas because the service never
mixes two snapshots within one solve. For frame-paced work it reacquires the
area, participants, and anchors and runs exact-position hard validation
immediately before materialization. Pads and generated positions share this
gate, including provider-only collision envelopes and separation tolerances. A
selection made through the configured overall-area capacity fallback
reacquires that same effective route for this final check. A changed area does
not invalidate the algorithm; it can only make that retained position stale,
in which case the request retries.

## Physical limitations

The service promises none of cover, line of sight, path quality, future
safety, or a reachable objective. The ground validator proves only its
configured physical spawn contract at the moment of validation. Scenario AI
and tactical systems remain responsible for everything after materialization.
