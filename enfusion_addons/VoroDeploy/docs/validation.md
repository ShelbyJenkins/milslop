# VoroDeploy validation

The release gate. Pure math tests are necessary but not sufficient: project
dependencies, resource compilation, world queries, materialization, dynamic
areas, and frame pacing each need their own layer. A placement rule is
established by watching a real player spawn where it says they will, not by a
solver test agreeing with the solver.

VoroDeploy's player-facing presentation checks belong to the consuming mode.
Aggressive Loitering's initial spawn facing and no-bootstrap-frame presentation
are covered by
[AL's endless-respawn validation](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/MilSlopCore/docs/AggressiveLoitering/systems/players/endless-respawn/validation.md).
That page also owns the shared
[zone batch authoring check](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/MilSlopCore/docs/AggressiveLoitering/systems/players/endless-respawn/validation.md#al-obs-spawn-batch-editor--zone-size-and-spacing-controls)
and
[zone batch placement check](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/MilSlopCore/docs/AggressiveLoitering/systems/players/endless-respawn/validation.md#al-obs-spawn-batch-zone--zone-settings-govern-real-infantry-batches),
including their standalone VoroDeploy cases.

For a focused playable check of actual infantry bodies, use the
[infantry batch validation world](../Worlds/Testing/VDEP_InfantryBatchValidation/README.md).
It measures full batches and solo overflow through the normal scheduler,
retains the bodies for inspection, and reports a bounded pass/fail result.

Use the [infantry batch benchmark](../Worlds/Testing/VDEP_InfantryBatchBenchmark/README.md)
to compare placement and creation cost across equal live workloads, including
failed attempts, smaller-prefix fallbacks and timeouts.

The [zone balance validation world](../Worlds/Testing/VDEP_ZoneBalanceValidation/README.md)
spawns real infantry into zones stacked on the floors of two ruins and into an
open yard, and passes when every zone holds its share on its own floor.

## Release gate

### 1. Standalone boundary

- `VoroDeploy.gproj` depends only on Arma Reforger.
- Core scripts, prefabs, and layers contain no `RV_` or RainbowVeil type or
  resource reference.
- A core-only Workbench compile loads the Game module without script or resource
  errors.
- `VDEP_SpawnArena_Template.et` compiles and can author an overall polygon,
  team-region children, no-spawn children, exact pads, and batch policy without
  another addon.

### 2. Public API contracts

`VDEP_CoreContractTestSuite.RunAll()` covers:

- request-factory validity;
- explicit named-team and teamless affiliation validity;
- independent teamless fairness identities and hostile classification;
- service-owned state reset on submission copy;
- default fairness key;
- automatic-versus-exact destination-policy validation;
- pacing copied independently from queue order;
- deep copies of actor and ally policy data;
- independent failure disposition; and
- diagnostics separated from stable result fields.

The public API must expose only the `VDEP_` prefix. Duplicate enqueue and
identity-preserving replacement are additionally exercised through the service
integration path.

Cancellation must survive reentrancy. In a temporary TestContent loaded-world
probe, enqueue two real requests and have the second request's terminal
observer cancel the first synchronously. Both public session closure and
full-service cancellation must deliver exactly two terminal callbacks in
reverse submission order and leave zero pending requests, with no array-index
or VM exception.

### 3. World-free geometry

`VDEP_CoreContractTestSuite.RunAll()` validates:

- circle, rotated rectangle, and standalone polygon contracts; and
- snapshot serials and per-query area latching, including re-latching after
  the tracked provider moves;
- batch compatibility (including that human and AI-controlled requests never
  share a batch), teamless bypass, and actor-profile matching;
- fixed deadline and early-full admission rules; and
- effective spacing floors, regular-ring formation, pairwise distance, and
  concave-area member containment.

Pass signature:

```text
VDEP_TEST event=geometry_complete passed=<n> failed=0
```

### 4. World-free arena routing

`VDEP_TeamSpawnAreaTestSuite.RunAll()` validates:

- disabled, optional, and required team binding policy;
- bound and unbound teams in the same arena;
- multiple disconnected and ranked regions;
- optional round-start routing, reusable and round-start-only usage, one zone
  and one pad per affiliation, pad-in-zone containment, and blocked designated
  zone fallback;
- overall-boundary buffering and cross-border authoring;
- exclusive regions and both no-spawn modes;
- humans-only regions: bot requests skip and exclude them, keep them out of
  capacity fallback, and take the ordinary route past a humans-only
  designated round-start region; a bots-only region mirrors this for players;
- named-team and teamless binding isolation;
- automatic pad eligibility, exact-pad access, terminal required-pad failure,
  exclusion scope, and invalid/duplicate pad authoring;
- wait-versus-overall capacity behavior;
- arena-specific overall-area overrides;
- fail-closed intersections and invalid configurations; and
- provider-only overall areas rejected as nested team geometry.

Pass signature:

```text
VDEP_TEAM_SPAWN_AREA_TEST event=complete passed=<n> failed=0
```

### 5. Loaded-world geometry

`Worlds/Testing/VDEP_GeometryValidation/VDEP_GeometryValidation.ent` hosts
`VDEP_StructuredSpawnWorldTestSuite.RunAll()`. It covers seams that require a
real world:

- 18 m, 10.8 m, and collision-only ally tiers;
- fresh deterministic candidate blocks after retry;
- sequential population convergence;
- general-random exclusion routing;
- a region's own preferred threat distance replacing the component's;
- the top-priority region sampled first among eight, surviving three failed
  physical checks, and leaving the next priority a check when all five of its
  spots fail;
- the region holding the fewest allies taken first, ahead of a fuller one that
  offers better ally spacing, and sampled first by a search cut off after one
  try;
- stacked regions keeping their own floors, with an empty one whose spots all
  fail leaving the fuller one a check;
- a region's spot pass stopping at its deadline and resuming, a search drawing
  the tested spots and taking the one no ally stands on, a spawn still placed
  once every tested spot is taken, and a region no character fits in keeping
  none;
- a named, transformed polyline overall-area override; and
- pending replacement preserving its request handle and queue position;
- generic fairness/FIFO, plus round-robin named-team and shared teamless
  character queues with per-queue FIFO and identical human/bot treatment;
- explicit round-start timing using normal automatic placement when no special
  destination is authored; and
- frame-paced revalidation when the play area changes between selection and
  materialization;
- world-authored teamless automatic pads, designated round-start pads, and
  round-start-zone overflow;
- equal-tier pad preference, safer-zone precedence, automatic blocked-pad
  fallback, exact-pad selection, terminal denied access, blocked retry, and a
  blocker appearing before materialization;
- automatic and exact-pad batches, same-team FIFO prefixes across interleaved
  submissions, retry isolation, terminal-head advancement, dynamic whole-plan
  revalidation, rollback success/failure, deadline breakup, and teamless bypass.

Pass signature:

```text
VDEP_STRUCTURED_WORLD_TEST event=complete passed=<n> failed=0
VDEP_HARDENING_TEST event=complete passed=<n> failed=0
```

The same world installs test-only geometry/service subclasses for adversarial
regressions: sixteen blocked fixed seeds, an already-spent build budget in both
empty and occupied areas, bounded access to configured overall fallback,
character retry isolation, repeated stale provider envelopes, final provider
cancellation, and shared pad/generated physical budgets and metrics. These
drive the production selection and queue methods. The fixture explicitly
allows larger frame-paced batches for its existing transaction tests; the
hardening suite separately checks the production default of one and an opt-in
higher cap.

The hardening suite also drives the production staged job with controlled
validation, materializer, and completion-callback costs while performance
logging is disabled. It verifies that a 7 ms job preserves same-frame selection,
8 ms and 25 ms jobs yield, repeated callbacks and new submissions cannot bypass
that yield, cancellation preserves the remaining queue, and selection resumes
on the next frame. If cancellation removes the remaining paced requests,
ordinary requests must retain their normal minimum attempt interval. Session
close must leave no staged or scheduled work.

`VDEP_NarrowPlacementTestSuite` adds translated and rotated 128-seat strips,
polygon and rectangle bounds, moving polygon cache invalidation, clipped-strip
sampling, physically blocked lattice seats with off-grid recovery, and a
deterministic partial-scan cutoff with only one remaining seat. The next query
must resume at unvisited cells. It also checks rejection at 1.24 m, acceptance
at the 1.25 m stock-infantry floor, and legacy spacing clamping. Stand-in forest
and town circles check the sound-map filters and start coverage.

Run this headless in fresh processes; the batching, automatic-destination,
round-start-pad, and exact-pad cases are the ones that exposed the batch
planning-budget starvation defect. The loaded-world transaction test proves
server-side all-or-nothing publication only.

### 6. Scenario adapter

Aggressive Loitering is the integration fixture for an external boundary
provider. Its gate requires:

- Mil Slop Core compiles with both VoroDeploy and RainbowVeil;
- the AL-owned bridge installs before VoroDeploy initialization;
- RainbowVeil remains the single combat-boundary definition;
- all three registered location keys map to their VoroDeploy arena configs;
- the separate warm-up polygon remains aligned with geographic deployment;
- human and bot providers classify same-team actors identically;
- a committed request returns the exact live controlled/spawned entity; and
- session close cancels pending work and removes anchor state.

RainbowVeil's own suite must be rerun because the bridge consumes its registry
and snapshot API, even though RainbowVeil itself is not modified by the core
dependency split.

### 7. Wave performance

Run with `-vdepSpawnPerf`. The Pils 126-bot case is the primary worst-case
fixture because it combines the largest wave with authored team regions and
exclusions.

Required telemetry per request or window includes:

- nearest ally distance and selected ally tier;
- enemy tier and position source;
- candidate and physical-validation counts;
- placement, final-validation, and materialization time;
- selection and materialization frame;
- FPS, average and maximum frame time;
- frames above 16.667, 33.333, 50, and 100 ms; and
- worker/materialization job totals and maxima.

Opt-in `worker` and `materialization_job` events provide individual durations
and actual frame numbers. For every job of at least 8 ms, verify that no worker
event follows it in the same frame. Check cheaper jobs separately: they may
continue selection immediately when queued work is eligible. Compare complete
wave times as well as frame costs because yielding trades throughput for less
work in busy frames.

For an AL benchmark run directory, use
`python tools/Summarize-VDEPFramePacing.py <run-directory> --expect-yield` from
the VoroDeploy addon directory. It writes `frame-pacing-validation.json`, rejects
same-frame work after an expensive job, checks the fixed cutoff and one-job-per-frame
invariant, and reports the observed wave times. Omit `--expect-yield` when measuring
an instrumented baseline that predates the guard. These timings cover service work,
not the whole engine frame; lifecycle and client acceptance remain separate checks.

Acceptance behavior:

- initial placement occurs during the scenario's start phase;
- paced materialization commits at most one actor per frame;
- the next request observes the actor just committed;
- no candidate is physically validated twice in one request;
- transient misses advance to a new bounded candidate block;
- an impossible layout backs off instead of hot-looping; and
- every success still satisfies hard boundary, exclusion, collision, and world
  validation.

The full scenario regression is two rotations of Vanilla, islanded in a stream of stars, and
Pils with 126 bots and normal 1 s warm-up, 3 s start, 60 s play, and 10 s setup
timings.

## Failure triage

Classify a failed gate before changing the solver:

- compile/resource errors indicate a dependency, rename, or prefab problem;
- containment or serial failures indicate the play-area adapter;
- wrong team route indicates authoring or arena configuration;
- excessive participant count indicates scenario filtering or safe culling;
- physical-validation spikes indicate candidate ordering or world-query cost;
- materialization contract failures indicate the scenario callback; and
- frame spikes with low VoroDeploy timings point to actor creation or another
  game-mode system, not spawn-selection math.
