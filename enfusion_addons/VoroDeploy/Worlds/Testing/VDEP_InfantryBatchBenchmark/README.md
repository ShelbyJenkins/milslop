# Infantry batch placement benchmark

This playable fixture measures repeated infantry waves through VoroDeploy's
production scheduler, geometry queries, final validation and real character
creation. It compares equal numbers of infantry across batch settings. Its
instrumented component subclasses are installed only in this world; ordinary
VoroDeploy and Aggressive Loitering worlds do not collect these measurements.

`-LogPositions` records selected and settled body centres outside measured
service work, waiting one second after the final commit. In the narrow fixture
it also performs 128 untimed exact-position checks on a fixed 4 x 32 reference
layout, including the engine's physical checks against all settled bodies.
`VDEP_NARROW_GAPS exactValid` counts additional reference seats still available.
These probes do not spawn actors or feed positions into the generated solver.

Two explicit diagnostic controls are available: `-Placement reference` proves
that exact 128-seat layout through normal validation and materialization;
`-Placement disc` reproduces the pre-strip sampler. Reference mode requires
`-BatchSizes 1 -WaveSize 128 -Spacing 1.5 -Scenarios narrow`. Both controls are
labelled in the logs and rejected by the normal throughput summarizer, so a
reference layout cannot be reported as generated-search success. Use
`tools/Analyze-NarrowPlacement.py` for geometric gap counts and an optional
comparison plot.

Run the diagnostic dedicated server from the Mil Slop repository root for
an unattended benchmark.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File `
  EnfusionMods/tools/VoroDeploy/Invoke-InfantryBatchBenchmark.ps1 `
  -BatchSizes "1 4 8 16 32" -Spacing "1.5" -Scenarios open `
  -Budget 24 -Warmups 2 -Samples 20
```

`Invoke-InfantryBatchBenchmark.ps1`
accepts server/addon paths when installations differ. It uses a fresh temporary
profile, prints trial progress and the console-log path, and stops its own
server on completion or failure. It has a separate overall run deadline;
increase `RunTimeoutSeconds` for a long stress matrix. It does not control an
existing Workbench or server. Its command-line overrides affect only this
benchmark; no world edits are needed to compare budgets. Omit `Scenarios` to
include all three areas. Use the same summary procedure below afterward.

Use `-WaveSize 128 -BatchSizes "4 8"` to measure a full-capacity queue burst.
`-Pacing frame` retains frame-paced scheduling; `-Pacing ordinary` uses the
shared ordinary attempt cadence. Compare both at the same wave sizes and keep
their reports separate. `-FramePacedBatchLimit 1` is the production default:
larger requested batches are released as solo placements. To measure the cost
of explicitly permitting atomic groups, pass e.g. `-FramePacedBatchLimit 8`.
The log's `frameBatchLimit` records this setting. A completed wave can report
`fallback` because its effective cap is below the authored batch size; inspect
`largestBatch` and completion together. These overrides add no spawn-zone
authoring controls.
The fixture submits the entire wave to one team queue, so it measures queue
drain time after eligibility, not 128 connected clients or the delay while
scattered deaths accumulate into a batch. AL's pre-enqueue death timer, its
native human materializer and possession handoff require separate measurement.

## VDEP-OBS-BATCH-BENCHMARK — Comparable live placement workloads

Use the VoroDeploy project with one local observer. The native FFA spawn flow
supplies the observer; a dedicated process can run without one. Keep the same
host, engine build, graphics/headless mode, frame cap, logging options and
client count when comparing results. Keep the observer outside the zones and
leave the characters and obstacles untouched.

1. Open
   `$VoroDeploy:Worlds/Testing/VDEP_InfantryBatchBenchmark/VDEP_InfantryBatchBenchmark.ent`
   in World Editor. In an Mil Slop checkout, `Open-World-VDEP_InfantryBatchBenchmark.cmd`
   opens the same world.
2. Select the game-mode entity. The benchmark component exposes batch sizes,
   neighbor distances, wave size, warm-up and measured wave counts, timeout,
   and settling time. The service component exposes **Batch Planning
   Resolution Budget**. Leave other settings fixed while tuning one variable.
   The default sweep compares batch sizes at one neighbor distance. After that
   baseline, enter `1.25 1.5 3` to include the infantry slider endpoints.
   Legacy `0.5` values remain available in the benchmark to verify runtime
   clamping to the actor-profile floor.
3. Play the world. After readiness, the runner sweeps each condition once per
   round, changing the starting condition each round. The open and obstructed
   zones have the same outline; native roadblocks add physical constraints in
   the latter. The narrow zone exercises rejected rings and smaller prefixes.
4. Observe the real bodies appearing. Each wave uses a fresh session and starts
   with no subjects from the preceding wave. The runner deletes its bodies,
   releases session anchors and cooldowns, and allows the world to settle
   between trials. Ordinary queue timing remains active, including waits when
   a partial batch remains. Warm-up trials run the same workload.
   The runner rejects broken FIFO order, missing bodies and incomplete group
   publication, and verifies deletion before starting the next trial.
5. Wait for `VDEP_BATCH_BENCH event=complete` with `result=complete`. Trial
   outcomes distinguish full-sized batches, smaller-batch fallbacks, terminal
   failures and timeouts. A complete benchmark means the measurement matrix
   finished; it does not mean every placement succeeded. An invalid or absent
   completion cannot be used for comparison. Stop play to cancel a run and
   clean up its subjects; the summary tool rejects interrupted runs.
6. Summarize the engine's console log from the VoroDeploy addon directory. Choose a new output directory
   outside the checkout, and supply labels identifying the build/change and
   the controlled runtime environment:

   ```powershell
   python tools/Summarize-InfantryBatchBenchmark.py `
     C:\Temp\batch-console.log --output-dir C:\Temp\batch-budget24 `
     --label "batch budget 24" --environment "local-workbench-60fps-one-observer"
   ```

The tool reads the latest run in the log. It verifies the complete matrix,
excludes warm-ups, and writes raw trials, a CSV summary, and `summary.json`.
Console output shows the main comparison. The labels are operator-supplied;
record the actual build and environment accurately. Keep generated results
outside Git.

The full matrix can take a while because incompatible conditions consume their
real retry delays up to the trial deadline. For a quick check of the fixture,
use a small subset of batch sizes/distances and fewer measured waves. Use at
least twenty measured waves per condition when interpreting p95. The wave size
must be divisible by every requested batch size, so a deliberately incomplete
last batch cannot lower the full-batch rate. Solo runs use the first spacing
once, since neighbor spacing does not affect a solo formation.

## Read the measurements

Start with **full-wave rate**, **completion rate** and **full-batch member
rate**. A cheap run that timed out or produced smaller batches is a different
outcome from a successful full ring. All measured outcomes stay in the timing
distributions. Timeout latency is the observed deadline, not a successful
completion time.

- **Service time** sums the complete scheduler and deferred solo creation jobs
  during a wave, including unsuccessful attempts. Its per-body value divides
  by the number actually committed. It excludes waiting between jobs and the
  benchmark's setup, reporting and cleanup.
- **Planning**, **final validation**, and **commit** expose the main work
  phases. **Creation** measures native prefab creation inside commit. Center
  and exact-position query timings are also nested within the phase timers;
  do not add these overlapping columns together. Scheduler and queue overhead
  can make total service time exceed the phase totals.
- **Center searches**, **prefix attempts**, **formation attempts**, **rotation
  retries**, and **exact checks** include unsuccessful work. Solver physical
  checks and rejection counts are the geometry API's diagnostics, not a count
  of every engine trace. Solo final validation now calls the exact-position
  API and contributes to those geometry counters. Deferred counts are request
  notifications; several notifications can come from one capacity event.
- **Maximum service time per frame** sums instrumented jobs occurring in the
  same server frame. **Maximum host frame time** measures wall-clock intervals
  between frame callbacks and includes other engine work. Character physics,
  replication and rendering can continue after creation returns; service
  timings alone do not measure their complete cost.
- **Latency** runs from wave submission to its final terminal callback, or to
  the timeout observation. It includes normal queue waits and retries.
- **Admission time** measures ready-peer counting within service time. It
  overlaps the service timer. **Queue scan records** counts every visit made
  by next-request lookups, including the same record visited more than once.
  Player lookups advance through the ordered team queue and stop at the batch
  cap; generic lookups search the unordered global request array. This counter
  does not include other scheduler operations, such as queue-head membership
  checks, and is not a count of players or successful spawns.

Service timing version 2 counts a deferred solo callback and its nested next
selection once. It also excludes synchronous ordinary solo creation from the
planning timer. Reports from earlier timing versions remain readable, with
unavailable scaling counters, but the comparison tool rejects timing deltas
across versions or pacing modes.

Timers have millisecond granularity. A zero-duration section can be shorter
than one timer tick; it is not evidence of zero cost. The report gives median,
nearest-rank p95 and maximum across measured waves. For peak columns, p95 is
the percentile of each wave's peak, not the p95 of every frame or worker job.

## Tune and compare

### Compare rotation strategies

The runner can interleave three experimental strategies within the same run:

- `legacy` retains the service's 16 attempts at 22.5-degree increments.
- `deduplicated` stops before those increments repeat a geometric point set.
  The number of unique sets is `16 / gcd(memberCount, 16)` for a ring.
- `distinct` tries 16 different orientations within one neighbor-to-neighbor
  angular interval. This explores additional geometry and can increase work.

For example, add `-Rotations "legacy deduplicated distinct"` to the dedicated
launcher. **Rotation Strategies** exposes the same setting in this fixture.
These policies are confined to its service subclass. Ordinary VoroDeploy and
AL sessions retain the legacy search.

The summary includes the strategy in every condition and writes
`rotation-comparison.csv` against the legacy conditions in that same run.
**Geometric phases** count the first occurrence of each orientation within a
destination attempt; **seat permutations** count later attempts that reuse
its point set. They describe the analytic ring before ground correction, not
the number of globally unique destinations across a wave. Older logs have no
phase counters and report them as unavailable.

Use repeated open, obstructed and narrow-zone workloads. Keep budget, spacing,
deadlines and total infantry equal. Compare completion, full-sized batch rate,
exact checks, latency and frame peaks together. Whole-circle containment is
independent of rotation; rotating cannot fit an oversized circle into a narrow
polygon. A dropped repeated point set can still remove useful assignments for
members with different participant snapshots or request-specific constraints.
This fixture supplies homogeneous requests, so its results alone cannot justify
changing the general service's policy.

### Compare budgets and batch settings

Use the solo condition as the equal-work baseline. Compare larger caps and
neighbor distances against it within each scenario. Narrow authored distances
still respect the runtime actor-clearance floor. Watch both the service cost
per committed body and the maximum service cost in one frame: creating a large
batch can reduce total search work while concentrating creation in one frame.

After changing the planning budget or implementation, repeat the controlled
run and add `--compare C:\Temp\batch-budget24\summary.json` to the summary
command with a new output directory. `comparison.csv` pairs matching conditions
and shows success-rate and timing deltas together. Budget changes are allowed;
environment, workload, timeout and settling settings must match. Rows flag
whether both runs produced full-sized waves throughout. The tool does not
automatically nominate a safe batch cap from incomplete placements.

Inspect the service peak and retry counts when changing the budget. Raising
the budget gives a pass more exact-position attempts; it is not a millisecond
limit, and the service raises it to at least the ready batch count. Reducing
it can spread retries over time and increase queue latency. Physical obstacles
and the selected polygon can still make a full ring impossible at any budget.

This fixture measures unpossessed infantry on a small test map, with AI motion
disabled. It does not measure AL's complete player/bot adapters, combat threat
load, real-map terrain, human possession or network arrival timing. Verify the
chosen settings in an attended AL match using the
[zone batch check](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/MilSlopCore/docs/AggressiveLoitering/systems/players/endless-respawn/validation.md#al-obs-spawn-batch-zone--zone-settings-govern-real-infantry-batches).
For detailed geometric and facing correctness, use the separate
[infantry batch validation world](../VDEP_InfantryBatchValidation/README.md).
