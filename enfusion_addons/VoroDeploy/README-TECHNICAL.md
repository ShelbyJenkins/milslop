# VoroDeploy technical guide

VoroDeploy is a server-authoritative spawn-placement library for Arma Reforger.
It chooses a tactically useful position inside an authored arena, applies team
regions and exclusions, keeps actors apart, validates the physical world, and
hands the result back to the game mode for materialization.

The addon depends only on Arma Reforger. RainbowVeil is not a dependency.
Projects that already own their boundary through another system can connect it
with a small `VDEP_PlayArea` and `VDEP_SpawnArenaAuthoringSource` adapter.

The [infantry batch validation world](TestContent/Worlds/Testing/VDEP_InfantryBatchValidation/README.md)
spawns real infantry through the service, checks their batch size, spacing and
facing, and retains the bodies for an attended review.

The [infantry batch benchmark](TestContent/Worlds/Testing/VDEP_InfantryBatchBenchmark/README.md)
compares equal infantry workloads across batch sizes, spacing and physical
constraints, with separate timing, retry and full-batch completion reports.

## Behavioral contract

A successful request guarantees that:

- the final horizontal position is inside the current overall area and any
  authoritative team region;
- authored no-spawn areas and exclusive enemy regions are respected;
- the actor cylinder clears all reported participants and committed anchors;
- the point passes the configured terrain, water, surface, slope, body, and
  optional navmesh checks;
- a character's point meets its region's or request's sound-map minimums;
- the materializer returned a live committed entity.

Enemy distance, ally distance, and configured fallback anchors are preferences.
VoroDeploy reports how each preference was resolved; it never disguises a
relaxed result as a preferred one.

Exact airborne and surface-bound pads may share horizontal coordinates when
the requested actor cylinder clears existing participants and committed vehicles
vertically. These checks use their world bounds; physical clearance is still
validated before materialization. Terrain spawns retain horizontal collision
separation.

The scenario supplies participants, team keys and whether a request is
AI-controlled. Humans and bots share team FIFO scheduling and count equally
for collision and ally separation. The AI flag governs zone admission and
keeps humans and bots in separate batches. Batching also requires a scenario
materializer that supports rolling back every body in a failed transaction.

## Addon setup

Add VoroDeploy (`7A3E1C9B24D5F806`) as a project dependency, then place these two
components on the authoritative game-mode entity:

- `VDEP_SpawnGeometryComponent` owns the default overall play area, ground
  validation, threat-distance policy, and bounded candidate budgets.
- `VDEP_SpawnServiceComponent` owns arena sessions, request admission,
  fairness, retry policy, frame pacing, and committed anchors.

The service becomes ready after game-mode startup. Call `IsReady()` before
opening a session.

## Author an arena

Clone `Prefabs/Authoring/VDEP_SpawnArena_Template.et` into the consuming addon.
The template contains:

- one closed root polygon with `VDEP_SpawnArenaConfigurationComponent`;
- disabled named-team and teamless `VDEP_TeamSpawnGroupEntity` examples;
- one `VDEP_TeamSpawnRegionEntity` under each example group; and
- one disabled `VDEP_NoSpawnRegionEntity`;
- disabled all-named, enumerated-team, and teamless pad examples; and
- the default named-team batch policy.

Set the root's stable arena key and edit its polygon with the Vector Tool. With
`m_bUseOwnerPolylineAsOverallArea` enabled, that same polygon is the overall
spawn boundary. There is no second boundary to align.

Choose `NAMED_TEAM` and assign a logical team key, or choose `TEAMLESS` and
leave the key empty. A group may own multiple disconnected regions. Region
priority ranges from 0 through 10; higher values are tried first while full
enemy safety remains possible. Among regions of equal priority, the one with
the fewest allies standing in it is tried first, so a team spreads across its
regions instead of filling one. A region's **Preferred Threat Distance**
replaces the geometry component's for spawns inside it.
Exclusive regions prevent other teams from spawning inside them.
Every region takes bots and players by default. **Allowed Spawns** can keep a
region for players only or for bots only: a request from the other kind is
never routed there, and the region is excluded from its fallback and
overall-random placement, whichever team owns it. A request whose designated
round-start region is closed to it takes the ordinary route.
If a group's only ordinary region is humans-only, bot requests behave as if
the group had no ordinary region (see `ROUND_START_ONLY` below).

A region's **Minimum Forest** and **Minimum City** limit its character spawns
to woods or town, read from the sound map Workbench bakes into the world. At
service start each filtered region must hold a valid spawn that passes them;
otherwise `VDEP_SPAWN event=misconfigured` logs at FATAL and the game closes.
By default every enabled minimum must pass. Enable **Match Any Sound Map Filter**
to accept forest or town instead; zero minimums remain disabled. This choice
applies to both startup coverage and character placement.

Each region draws a green solo-infantry direction arrow at its first authored
polygon point. Select the zone's `Spawn Facing Direction` property
(`m_vSpawnFacingDirection`) and activate that property's scene gizmo. Drag its
vertical-axis rotation ring to aim the arrow at any horizontal heading. This
edits only the direction property; the zone's transform and polygon vertices
stay in place, including for asymmetric zones.

The arrow and rotation pivot follow the first point when vertices are edited
or reordered. The heading follows the zone and its parents' horizontal
orientation; scale and tilt do not distort the direction control. The same
horizontal direction drives the arrow and solo spawn. Direction is
saved on the zone and copied with it, so existing zone instances gain the
control without a separate child object. Inline region bindings supply a
world-space `m_vFacingDirection`.

The zone's `Spawn Settings` group contains `Spawn Facing Direction`,
`Maximum Batch Size`, `Batch Neighbor Distance`, and its other spawn controls.
The batch controls govern infantry placement in that zone, including Aggressive
Loitering's inherited zones. A count of one means solo placement. The count and spacing
define the ring together, so the arena's pairwise spread limit does not cap
zone-authored infantry rings. Arena batching enablement and queue timing still
apply; pads, generic requests, and unbound spawning retain the arena policy.
With several eligible destinations, the queue collects up to the largest
destination's limit and placement releases the largest safe FIFO prefix,
subject to the service's frame-paced transaction cap described below.

Runtime requests supply actor dimensions. Requested spacing below the character
separation floor is increased. The infantry zone and inline-region controls
accept **1.028 to 3 m** in **0.001 m** steps and default to **1.5 m**. Older zones
with saved values down to 0.5 m still load. The stock infantry floor is
`0.5 + 0.5 + 0.25 = 1.25 m` between centres. Polygon containment, terrain, obstacles,
occupants, exclusions, and the active play area are checked for every member
during placement and again before creation. Use the
[infantry batch validation world](TestContent/Worlds/Testing/VDEP_InfantryBatchValidation/README.md)
to inspect actual formations with the authored settings.

Each region and pad has a round-start usage:

- `STANDARD` is an ordinary destination.
- `ROUND_START_AND_STANDARD` designates a round-start destination that remains
  available afterward.
- `ROUND_START_ONLY` designates a destination excluded from standard routes.

At most one zone and one pad may be designated for each named team or teamless
affiliation. Configuration compile fails for duplicates or when both exist and
the pad lies outside the zone. The scenario owns round lifecycle and marks only
its initial requests as round-start requests.
If `ROUND_START_ONLY` is the group's only region, ordinary requests return to
overall-random placement under `USE_WHEN_BOUND`; `REQUIRE_BINDING` instead
fails because no ordinary region remains.

No-spawn regions support two scopes:

- `BLOCK_GENERAL_RANDOM` blocks overall-random routes but permits an explicitly
  routed named-team or teamless zone to use the overlapping space.
- `BLOCK_ALL_SPAWNS` blocks every current route.

The arena config may use `WAIT_FOR_CAPACITY` or
`FALLBACK_TO_OVERALL_RANDOM` when a bound team's regions are physically full.
An incomplete search reports `SEARCH_BUDGET_EXHAUSTED`, not a full region.
After four such primary searches, standard solo requests with the fallback
policy may try the overall route. Its checks use a fresh area and participant
snapshot; no boundary, exclusion, or collision constraint is relaxed.
Designated round-start regions and `WAIT_FOR_CAPACITY` retain their area.

Pads use `VDEP_SpawnPadEntity`. Give each enabled pad a unique key and
choose all named teams, teamless, or an explicit named-team key array. The
layer hierarchy is organizational; access comes only from these fields. Local
`+Z` is the solo facing direction and the initial ring orientation. Both
no-spawn scopes block a pad.

An exact-pad request may set its actor profile's `m_bAirborne` flag. Its
authored altitude is retained and the cylinder is checked against terrain,
water and geometry without requiring ground, slope or navmesh. This flag is
rejected on automatic routes and on profiles requiring navmesh. Area, access,
exclusion and actor separation rules still apply. The materializer remains
responsible for fitting any vehicle volume larger than the actor cylinder.

An exact-pad profile may instead set `m_bWaterborne`. It requires water at
the pad and resolves its height to the current surface, skipping ground,
slope and navmesh checks. Its cylinder
still clears solid geometry. Airborne and waterborne are mutually exclusive;
both retain area, access, exclusion and actor separation checks. The
materializer owns vehicle compatibility, hull clearance and required depth.

An exact-pad profile may set `m_bCovered` for a ground pad under a roof or net.
The ground search then starts at the pad's height plus the actor's, so cover
above the actor is ignored. The pad may rest on an object at its own height,
such as a deck or ramp, even above water; water and slope are tested on that
object. The actor keeps the pad's height unless the ground is higher, and its
cylinder ignores the lowest 0.12 m.

Named-team requests batch by default when their materializer supports rollback.
The arena policy configures default size and spacing, respawn delay, and
eligible queue time. Teamless requests never batch. A frame-paced batch commits
as one transaction before the scheduler advances to later work. The service's
**Maximum Frame Paced Batch Size** defaults to one, limiting round-start
creation spikes even when a zone allows larger groups. Raise it explicitly only
after measuring the server; an eight-member transaction can consume many frames'
worth of CPU at once. Ordinary batches retain their authored limits and atomic
rollback/publication behavior.

Character placement failures, including stale final positions, back off per
request. The first frame-paced retry is immediate on a later frame; repeated
failures reach 500 ms for capacity or 2,000 ms for other placement failures by
default. The team's FIFO head waits until it can fit, is replaced, or is
cancelled. Other teams remain eligible. Human and AI character requests use
the same policy.

### Ship decks

A region follows its vehicle parent or **Spawn Vehicle Name**. CBM deck snapping
sets its plane and name; moving the ship carries linked zones in the same undoable
edit. Keep **Floor Search Above And Below** below the deck spacing and the arena
large enough for the route. Its value is metres on each side of the plane through
the first polygon point: 1 means a floor search from 1 m above to 1 m below.
**Use Polygon Height Range** applies the same band to static floors. The band
limits supporting-floor hits; standing clearance is checked separately, and
exterior ground in the band can still pass. Regions may be stacked, one for
each floor of a building or deck of a ship: a spot goes to the region whose
band holds its height, so keep the bands from overlapping. The
[zone balance validation world](TestContent/Worlds/Testing/VDEP_ZoneBalanceValidation/README.md)
shows stacked floors filling evenly with real infantry.
Select the region to preview the floor-search volume: cyan above, orange below,
joined by vertical edges. Drag the range slider to update the bounds live.

Mil Slop zones stay under their `MS_MatchupTeamEntity` with `AUTHORED_ZONES`, linked
to a named captured ship. Refresh the arena snapshot after editing. Each round
rebinds the zones; queued placements cannot follow a replacement ship. Standalone
consumers can parent zones to ships or use `BindSpawnVehicle`/`ReleaseSpawnVehicle`.

`GetSurfaceAreaAvailability(request)` checks the active request's ship regions
through the normal bounded candidate search, boundary, floor, slope, water and
standing-clearance rules. It ignores temporary occupants and movable cargo;
normal spawn requests still wait for them to clear. `UNKNOWN` means the service
or search was inconclusive and must not trigger a loss. Budget-limited checks
continue with fresh samples on later frames; sampling progress belongs to the
session and never advances a queued spawn request. Floors below the world
water surface remain invalid even inside a visually dry ship interior.

Placement keeps normal collision checks, inherits ship velocity and waits for
CBM deck linking before possession. Terrain-navmesh requirements reject ship
placements. A region open to bots permits normal AI, which can leave moving decks;
deck navigation rebuilds after stopping. See the
[Mil Slop example](../MilSlopEveron/TestContent/Worlds/Testing/MS_ShipSpawns/README.md) and
standalone CBM prefabs ([Boat Runtime](../CatalinaBoatMixer/docs/boat-runtime.md)).

## Integrate the service

The consuming game mode implements three narrow callbacks:

- `VDEP_SpawnParticipantProvider.Collect` returns current enemies, friendlies,
  and unclassified physical occupants for this request.
- `VDEP_SpawnMaterializer.Materialize` creates the actor at the resolved
  position and returns the committed entity. A player-character consumer must
  create a fresh body at the final transform and possess it afterward; it must
  not translate or rotate an existing character. A request whose materializer
  returns `RETRY` for 60 s in a row fails with `materializer_retry_limit`.
- `VDEP_SpawnRequestObserver.OnSpawnRequestStateChanged` optionally receives
  queued, deferred, and terminal state.

Open a session, create a request, and enqueue it:

```enforce
VDEP_ESpawnFailure failure;
if (!service.OpenSession("pils", roundSequence, failure))
    return;

VDEP_SpawnRequest request = VDEP_SpawnRequest.Create(
    "player:42",
    "pils",
    roundSequence,
    "FIA",
    VDEP_SpawnActorProfile.Create(0.5, 2, 0.25, 0.25, false),
    participantProvider,
    materializer,
    observer
);
request.m_ePacing = VDEP_ESpawnPacing.FRAME_PACED;
// This legacy field name covers both human and AI-controlled characters.
request.m_bPlayerSpawnRequest = true;
// True for an AI-controlled character: only regions that allow bot spawns
// are destinations, and bots never batch with humans.
request.m_bAIControlled = false;

int requestHandle;
if (!service.Enqueue(request, requestHandle, failure))
    return;
```

For a free-for-all participant, call `VDEP_SpawnRequest.CreateTeamless(...)`.
Teamless requests have no team key or allies. Teamless character requests share
one FIFO queue and never batch.

Overall-random character placement uses the request's `m_fOverallMinimumForest`
and `m_fOverallMinimumCity`. VoroDeploy cannot check their coverage at start;
the consumer must.

`service.GetSpawnAreaAvailability(request)` checks the active session's pads,
eligible regions and overall boundary buffer without enqueuing. It returns
`UNKNOWN` when the service, session or route data cannot supply a verdict.
`HasSpawnArea(request)` returns true only for `USABLE`.
It does not reserve a position or test terrain, obstacles or temporary occupancy;
those remain the placement worker's responsibility.

For every initial spawn in the round-start wave, set:

```enforce
request.m_eTiming = VDEP_ESpawnTiming.ROUND_START;
```

`STANDARD` is the default. With no special round-start destination, normal
automatic placement is used. A designated pad is preferred; overflow uses the
designated zone when present, otherwise the normal effective team area.

For exact-pad placement, set:

```enforce
request.m_eDestinationPolicy = VDEP_ESpawnDestinationPolicy.EXACT_PAD;
request.m_sRequiredPadKey = "north-pad"; // Required and non-empty.
```

Ordinary requests keep the default `AUTOMATIC` policy and do not carry a pad
key. Results report `AUTHORED_PAD` or `GENERATED` in `m_ePositionSource`.
An exact constraint never falls back to a generated zone. A batch uses one
selected destination as its shared formation centre. To admit a request to a batch, its materializer
must implement `SupportsBatchRollback()` and synchronously undo work in
`Rollback()`; VoroDeploy publishes commits only after every member succeeds.

Close the session when its round or lifecycle ends:

```enforce
service.CloseSession("pils", roundSequence);
```

Closing a session cancels its pending requests and removes its committed-anchor
tracking. `CancelRequest(handle)` cancels one request.

### Identity and replacement

`arenaKey + sessionId + requestKey` is the request identity. Enqueuing the same
identity twice returns `DUPLICATE_REQUEST`. If an already queued request needs a
new subject, callback context, or policy, replace it explicitly:

```enforce
if (!service.ReplacePending(requestHandle, replacement, failure))
    return;
```

The replacement must retain the same identity. It keeps the original handle,
queue order, submission time, and attempt count. Submitted requests detach
arrays and policy/profile objects, so later caller edits cannot mutate queued
work. Callback, context, subject, and entity references retain their identity. If a
frame-paced request already has a staged position, replacement discards that
position and solves the new payload again.

### Participant classification

The provider should return only participants relevant to the scenario's active
session. Put same-team actors in `m_aFriendlies`, hostile actors in
`m_aEnemies`, and physical actors with no reliable team classification in
`m_aOccupants`. Do not distinguish bots from humans.

VoroDeploy safely culls participants whose influence cannot reach the effective
area. Remaining distances are horizontal XZ distances. This keeps the common
cost bounded by candidates times nearby participants instead of candidates
times every entity in the world.

For a teamless request, every other participant is treated as hostile and the
friendly list is empty. Committed teamless actors are likewise never friendly
anchors to one another.

### Ally separation

`VDEP_AllySeparationPolicy.Standard()` uses these ordered tiers:

1. 18 m preferred separation;
2. 10.8 m relaxed separation; and
3. the hard actor-cylinder collision floor.

Enemy safety and authored constraints remain authoritative. Ally spacing never
makes an otherwise legal spawn impossible, and the selected tier is returned in
`VDEP_SpawnResult.m_eAllySeparation`.

A `VDEP_SpawnPlacementProvider` can supply a destination-specific layout, such
as MotorPool's vehicle footprints inside a polygon. It returns candidates in
request order; the service validates every candidate, commits the available
prefix through its existing transaction, and retries queued overflow.
`TrySpawnPlacementBatchNow` uses the same path but requires the entire supplied
batch to fit and cancels all requests on failure. The provider must not create
entities; its materializer must support rollback. Requests batch only when
they share the same placement-provider instance.

### Queue scheduling and batches

Human and bot character requests share one FIFO queue per named team and one
shared teamless queue. Eligible queues take turns round-robin; a delayed head
blocks only its own queue, and removing a terminal head lets its successor
advance. Generic requests use fairness groups and remain FIFO within a group.
There are no request-priority tiers.

Consecutive compatible named-team requests may form a batch; human and
AI-controlled requests are never compatible, because a batch has one
destination and the two may be routed to different regions. The respawn delay
runs before queue eligibility; the first eligible request sets a fixed
collection deadline that later arrivals cannot extend. A full batch may leave
early. A request may override its own maximum eligible queue time; zero skips
waiting for future peers while allowing compatible requests already queued.
Teamless requests always spawn individually.

The configured minimum member spacing cannot weaken the actor-cylinder safety
floor. A maximum below that effective minimum cannot produce a batch. If the
complete batch cannot fit or its wait expires, the largest safe FIFO prefix
may spawn while overflow keeps its original wait time. Every member is
rechecked before materialization. Partial creation must roll back synchronously;
a failed rollback is terminal to prevent duplication of unsafe partial work.

Batches occupy a regular ring around the selected destination, with equal
angular spacing: two members stand opposite each other, three form an
equilateral triangle, and four form a square. For `n >= 2` and effective
minimum spacing `d`, the ring radius is `d / (2 * sin(pi / n))`. With the
default four-member maximum and `d = 1.5 m`, four members occupy a ring about
`2.12 m` across. The arena's maximum spread is a pairwise limit, not the ring
diameter the solver tries to fill; zone-authored infantry rings use their
zone's count and spacing instead.

Every infantry member (`m_bPlayerSpawnRequest`, including bots) in a batch of
two or more faces horizontally toward the shared center, whether the center
came from a zone or a pad. The service calculates facing from each resolved
position and repeats it on the final recheck. A single released request uses
its selected zone or pad heading; an unbound overall-random solo spawn keeps
world +Z. Generic batches retain the destination's shared heading.

The center is selected by the normal placement policy with clearance for the
complete ring in its selected region; member offsets are
deterministic, not independently scattered random points. Up to 16 rotations
are considered within the frame budget. The enclosing ring must fit inside
the effective area with boundary clearance, and every member must pass
exclusion, ground, water, obstacle, and actor-clearance checks. Terrain may
give members different heights. A full circle is therefore feasible on valid
open ground, while constrained sites can force smaller batches or retries.

The server creates a batch in one frame; clients may receive its bodies over
several frames.

### Frame-paced waves

Set `m_ePacing = VDEP_ESpawnPacing.FRAME_PACED` for large placement waves. The
service selects a position, materializes it on a later frame, and only then
admits the next paced request. The newly committed actor is therefore visible to
the next participant snapshot without a reservation system.

Use this during a scenario-owned protected start phase. VoroDeploy does not know
round-state names and does not encode bot-specific behavior. Runtime Enforce
work is scheduled across frames through `ScriptCallQueue`; it is not moved to an
unsafe native worker thread.

Frame pacing preserves queue order and also applies the service's maximum
frame-paced transaction size. Its default is one actor per transaction; an
explicitly higher cap permits an atomic multi-actor creation job in one frame.

After a staged job takes at least 8 ms, the service waits until a later engine
frame before searching for another position. The measured job includes final
validation, materialization, and synchronous completion callbacks. Cheaper jobs
keep selecting the next position immediately. This fixed heuristic works with
performance logging disabled; it cannot shorten an individual native spawn or
guarantee a whole-engine frame budget. The frame-number guard also covers new
submissions and repeated worker callbacks during the yielded frame.

`FRAME_BUDGETED` selects and materializes each actor in the same frame. When
only budgeted requests remain, it starts the next request after the previous
commit and yields once the worker has spent 8 ms in that frame. Teamless
infantry in a single ground region with zero preferred threat distance try
staggered rows at the actor's clearance. They visit each cell before repeating
one and use the ordinary sampler when the grid cannot supply a clear position.

## Results

`VDEP_SpawnResult` separates four concepts that callers commonly need:

- `m_eEnemySafety`: `PREFERRED`, `RELAXED`, or `BEST_AVAILABLE`;
- `m_eAllySeparation`: `PREFERRED`, `RELAXED`, or `COLLISION_ONLY`;
- `m_ePositionSource`: `GENERATED`, `AUTHORED_PAD`, or
  `CONFIGURED_FALLBACK`; and
- `m_eFailure`, plus `m_eFailureDisposition` or `GetFailureDisposition()` for
  retryable, terminal, or cancelled outcomes.

It also records achieved nearest-enemy and nearest-ally distances, arena and
team-route metadata, selected region, pad key, final facing, and snapshot
serials. `m_vFacingDirection` applies to every position source. Materializers
use `result.GetFacingYawPitchRoll()` with `Math3D.AnglesToMatrix`, or
`result.GetFacingRotationXYZ()` with `MS_SpawnLogic.SpawnCharacter`.
The latter takes rotations around X, Y, and Z, so horizontal yaw belongs on Y.
Aggressive Loitering applies facing at creation for both human and bot infantry,
before possession. Facing must not be applied by rotating an already possessed
body.

Detailed counters and timings live under `result.m_Diagnostics`, including
candidate generation, rejection reasons, physical-validation count, placement
time, final validation, materialization time, and selection/materialization
frames. This keeps the stable decision result separate from profiling data.

Pass `-vdepSpawnPerf` to opt into one-second frame, worker, and materialization
telemetry windows, plus individual `worker` and `materialization_job` events.
Each individual event records the engine frame, request ID, and elapsed time;
the job event also records whether the 8 ms cutoff requested a yield. This lets
tests correlate service work within one frame without summing unrelated window
maxima. Without the flag, the service does not register its frame telemetry event
or emit these additional timing events. The telemetry logs at `-logLevel debug`.

## Dynamic play areas and external adapters

Built-in play areas include circle, rotated rectangle, closed polyline,
standalone polygon, follow-entity circle, union, intersection, and inset.

A dynamic `VDEP_PlayArea` must latch one coherent snapshot in `BeginQuery()` and
serve every read from it until the next query. Its monotonic snapshot serial lets
the service detect change. A frame-paced request is checked again against the
current area, exclusions, provider envelopes, committed anchors, and physical
clearance immediately before materialization;
if the selected point became stale, the request is deferred and solved again.

An external boundary addon needs no VoroDeploy dependency in reverse. The
consuming scenario owns the bridge:

1. derive a play-area adapter from `VDEP_PlayArea`;
2. derive an authoring adapter from `VDEP_SpawnArenaAuthoringSource` if the
   external entities also own team/no-spawn children; and
3. install that source with `ConfigureArenaAuthoringSource()` during
   `OnPostInit`, before service initialization.

Aggressive Loitering follows this pattern for RainbowVeil. RainbowVeil remains
AL's single authored overall boundary; the AL bridge exposes its live snapshot
and registered zone roots to VoroDeploy. VoroDeploy itself contains no `RV_`
types, resources, or project dependency.

An adapter with its own compiled hierarchy can populate
`VDEP_SpawnArenaAuthoringRoot.m_aTeamBindingOverrides` with prebuilt
`VDEP_TeamSpawnAreaBinding` records and supply `m_aNoSpawnOverrides`. Set
`m_bIgnoreScannedDescendants` to avoid publishing reused raw shapes twice.
A non-null team-override array selects `USE_WHEN_BOUND`, including an empty
array: teams without bindings deliberately use overall-random placement.
Missing keys, empty regions, duplicate bindings, or mixing overrides with
scanned/inline bindings fail closed. Install the authoring source before the
service is ready; `ConfigureArenaAuthoringSource()` rejects later changes.

## Selection architecture

The high-level service uses a bounded candidate pipeline optimized for spawn
waves:

1. acquire and latch the effective area;
2. collect and safely cull participants outside its influence radius;
3. build a small deterministic low-discrepancy candidate pool plus authored
   seeds and configured fallback anchors;
4. reject containment, exclusion, hard collision, enemy, and ally failures with
   cheap horizontal math;
5. rank the survivors once;
6. apply enemy and ally fallback tiers as linear scans; and
7. physically validate at most the configured number of unique candidates.

When a session opens, each region's spots are tested once against the world as
built, and later searches draw from the spots that passed instead of sampling
holes and walls again: see [tested spots](docs/GEOMETRY.md#tested-spots). The
log warns of a region where no character can stand:
`VDEP_SPAWN event=region_spots ... spots=0`.

A candidate caches its physical pass/fail state for that request, so fallback
tiers never issue the same terrain, water, trace, body, or navmesh query twice.
Default limits retain 16 cheap-valid candidates and physically validate no more
than 6.

There is exactly one placement path: submit a request through
`VDEP_SpawnServiceComponent`. A one-off spawn is not a special case — it is
just a request with no other pending work ahead of it, so it resolves and
materializes on the next available tick. See [Geometry](docs/GEOMETRY.md).

## Project references

- [Geometry and cost model](docs/GEOMETRY.md)
- [Validation](docs/validation.md)
- `Scripts/Game/VDEP_SpawnApi.c`: public request/result contracts
- `Scripts/Game/VDEP_SpawnServiceComponent.c`: queue and lifecycle facade
- `Prefabs/Authoring/VDEP_SpawnArena_Template.et`: standalone arena template

## Non-goals

VoroDeploy does not own faction assignment, player lifecycle, AI creation,
replication, round phases, scoring, or presentation. It does not guarantee line
of sight, cover, path quality, or long-term safety after materialization. Those
remain scenario policy.

## Deferred player spawn

This older opt-in path starts with an engine-created entity, so Aggressive
Loitering's bodyless player transitions do not use it. New player integrations
should resolve first, create the body at the final transform, and then use the
normal possess-respawn handler.

VoroDeploy provides an opt-in spawn-point finalization handler for consumers
that must place an engine-created player before possession. Add
`VDEP_PlayerSpawnFinalizationHandlerComponent` beside the spawn service and
configure one `VDEP_PlayerSpawnRequestProvider` before players can join. The
request-routing hook selects that exact handler only when it is authored on the
active game mode; game modes without it continue to use the stock spawn-point
handler.

The provider supplies placement policy and receives the terminal result; it
must not enqueue or finalize the engine request itself. The handler owns the
request handle, exact-entity materializer checks, cancellation, and finalization
gate. A provider may return `RETRY` until its consumer scope is ready without
creating a second request. See the
[provider contract](addon/Scripts/Game/VDEP_PlayerSpawnFinalizationApi.c).
A placement `COMMITTED` notification precedes possession: the consumer keeps
the pending body's damage protection and restores phase-specific behavior in
`OnPlayerSpawnFinalized`, after native finalization.

The handler keeps the exact replacement unpossessed while the provider builds
policy, VoroDeploy commits it, the authoritative transform settles, and the
destination preload completes when the game mode can advance it. Spawn data
that skips preload and paused game modes that cannot advance it take the
preload-skip path. The inherited spawn-point handler still owns final
possession. Identity, placement, timeout, or cleanup failures never permit
possession at the bootstrap location as a fallback.

`VDEP_PlayerRespawnDelayController` is a separate, optional pacing primitive.
It runs before a consumer permits `DoSpawn_S`, so a gameplay delay does not hold
an unpossessed body, engine request, VoroDeploy request, or anchor. VoroDeploy
owns generation-safe deadlines and cancellation; consumers choose duration,
eligible lifecycle contexts, and presentation. The helper adds no countdown or
other client UI. Duplicate death/entity-loss callbacks reuse one generation;
the consumer must recheck the current connection, phase, generation, and lack
of a controlled body before spawning when it elapses. See the
[delay controller](addon/Scripts/Game/VDEP_PlayerRespawnDelay.c) and
[validation](docs/validation.md).

## Release gate

Build `addon/VoroDeploy.gproj` for the Workshop. The four development worlds
belong to `TestContent/VoroDeployTestContent.gproj`, which depends on the
shipping project.

From the VoroDeploy directory in the private repository, `python tools/run_headless.py`
runs the three validation worlds on a headless dedicated server. The other
[release checks](docs/validation.md#release-gate) cover integration and wave performance.

## Workshop listing

| Workbench field | Draft value |
| --- | --- |
| Project Name | VoroDeploy |
| Preview Image | [vorodeploy-workshop-1920x1080.jpg](docs/art/workshop/vorodeploy-workshop-1920x1080.jpg) |
| Screenshots | None |
| Contributors | None |
| Category | Miscellaneous |
| Tags | spawning library game-mode workbench |
| License | Custom: Community Code License ([license.txt](addon/license.txt)) |
| Version | 1.0.0 |
| Change notes | Initial release. Game modes can place players, AI, and vehicles inside authored regions or on exact pads, and queue teammates to spawn together. |
| Visibility | Unlisted |
| Summary | Place players, AI, and vehicles in authored spawn regions using a server-side library for game modes. |
| Description | [Workshop description](README.md) |
