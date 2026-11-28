# Mil Slop Release Gates

This page owns release-check ordering, requirements that cross add-on
boundaries, and performance targets. Individual case definitions belong to the
linked add-on validation pages. Run these gates against one candidate revision.
The shared [validation rule](../../../../../docs/development/validation.md) owns how features
are established during development; this checklist does not replace that work.

## Layer 0: Static preflight

- Verify the [architecture](ARCHITECTURE.md) dependency directions against each
  project's `.gproj` and exclude unpublished TestContent from production
  dependencies.
- Run `milslop/enfusion_addons/MilSlopCore/tools/Assert-MilSlopRelease.cmd` before a production build or
  publication. It rejects test projects in a shipping world's dependency closure.
  The data a shipping world loads, its
  layers and every prefab or config they or its scripts reference, must not
  place a class declared under a `Tests` or `Testing` script folder or in a
  fixture-named file such as `*ValidationComponent.c`, and must not enable the
  Survivor test evacuation. It validates scripts, then starts every
  shipping world on the dedicated server, which passes only when the host logs
  `MS_HOST event=configuration_accepted`. Finally it boots
  [`MS_StartupValidation`](../../../MilSlopEveron/TestContent/Worlds/Testing/MS_StartupValidation/README.md)
  and requires each of its broken entries to be rejected.
- Compile scripts/resources for PC and HEADLESS for the affected Core, Everon,
  and reusable-system projects, including their required TestContent
  projects. A full release includes every shipped project and must rebuild
  resource databases without references into removed projects.
- Verify Everon's engine game-mode composition has one host, external
  RainbowVeil selector, server-level OPZO component, and identity adapter. The
  AL service prefab must not contain a second host/selector/OPZO owner; spawn
  arenas come from the typed world rather than hard-coded component records.
- Check runtime profiles and performance fixtures against the current
  [AL configuration schema](../AggressiveLoitering/SERVER_CONFIG.md).

## Layer 1: World-free regression suites

Run the maintained deterministic suites from their owners:

- [Core](../../README.md) host lifecycle,
  selection, recovery, and arena binding;
- [Everon](../../../MilSlopEveron/TestContent/MilSlopTestContent.gproj)
  assembly and environment compilation;
- [VoroDeploy](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_addons/VoroDeploy/docs/validation.md) geometry,
  routing, and placement contracts;
- [OPZO](../systems/one-point-zero-one/validation.md) selection
  and startup rejection; and
- [SaltLine](../systems/salt-line/VALIDATION.md) assignment,
  geographic selection, and bot population.

RainbowVeil runs its four world-free suites (geometry, authoring compiler, veil
modifier and zone membership) inside its `RV_GeometryValidation` world, so the
Layer 2 RainbowVeil runner covers them. The
[RainbowVeil test worlds](https://github.com/ShelbyJenkins/milslop/blob/fc52dd6c69c6f6db6a43467c4f28d95fd8557705/enfusion_addons/RainbowVeil/README-TECHNICAL.md#test-worlds)
list owns their pass lines.

Source and test output own suite names, counts, and pass signatures. This page
keeps no duplicate result ledger.

## Layer 2: Loaded-world regression suites

Run the owners' loaded-world VoroDeploy structured placement and player-spawn
suites and OPZO runtime/binding/reconnect fixtures.
Require every expected completion and no fixture failure or VM exception. A
nondeterministic failure blocks progression until attributed and resolved.

Run `Run-Validation.cmd` for RainbowVeil's seven regular worlds and
`Run-CurtainSmokeValidation.cmd` for the Tasty Wax curtain smoke integration. The
[RainbowVeil test worlds](https://github.com/ShelbyJenkins/milslop/blob/fc52dd6c69c6f6db6a43467c4f28d95fd8557705/enfusion_addons/RainbowVeil/README-TECHNICAL.md#test-worlds)
list owns each world's executable and pass line. Some fixtures deliberately
log `SCRIPT (E)` lines through production code: `RV_ZoneMembershipRegression`
logs two `RV_PLAY_ZONE event=snapshot_rejected reason=source_invalid` lines
while it repairs an invalid source, and `RV_GeometryValidation` and the client
run of `RV_CurtainSmokeIntegrationValidation` log the error lines their
READMEs list. They are expected and are neither a
fixture failure nor a VM exception. The runner's verdict reads only each
world's verdict and failure lines; other diagnostics stay in `console.log` for
review.

Run AggressiveLoitering's `AL_ArenaGeometryValidation` with
`./milslop/enfusion_addons/MilSlopEveron/TestContent/tools/Invoke-ALArenaGeometryObservation.ps1`. Its
[README](../../../MilSlopEveron/TestContent/Worlds/Testing/AL_ArenaGeometryValidation/README.md)
owns the pass line.

## Layer 3: Hosted integration

Host `MS_EveronRuntimeValidation` (TestContent), which is Everon plus its
loaded-world checks, with connected clients. Use
`-alValidateMatchLifecycle` for the canonical accelerated functional rotation.
The [AL match lifecycle page](../AggressiveLoitering/systems/match/VALIDATION.md)
owns the three-cycle sequence, wraparound, and every Core-phase join/leave row.
Require the [Everon runtime regression gate](../../../MilSlopEveron/docs/RUNTIME_VALIDATION.md)
on that same authority log: run `./milslop/enfusion_addons/MilSlopEveron/tools/Assert-EveronRuntime.ps1` with
`-RequiredLiveMatches 4 -RequiredArenas 3` as minimum coverage; review the
current playlist separately for complete rotation coverage. A world load,
shared RV startup, or absent completion marker is not a passing host
integration result.
Use the owning AL pages for team assignment, geographic staging, bot population,
[scoring/HUD](../AggressiveLoitering/systems/scoring/validation.md),
and [respawn](../AggressiveLoitering/systems/players/endless-respawn/validation.md).

The cross-product cases below have no narrower owner and are checked on the
release candidate.

### Host recovery and configuration

- Force a first `Start` rejection with players connected. Observe
  `MS_HOST event=start_failed`, then a successful lobby retry once the
  rejection clears. No new connection event should be needed to resume.
- Force a teardown failure/pending response. Require bounded retries, timeout
  escalation where applicable, one cleanup, and recovery to a valid entry or
  lobby without ending the world.
- Force a round-start retirement barrier failure. Its own reason must reach
  `MS_HOST event=phase` (`failure=MODE_START_FAILED`) immediately, followed by
  cleanup and the next selection; the host must not wait out the generic start
  timeout.
- On a cold start, the assembly compiles before AL loads/applies its world
  configuration. A waiting host configuration resolves on handoff; team limits
  follow the authored population ratios and inherited world maximum. Repeat
  with `-alRuntimeConfig` to establish profile precedence from the configuration
  guide. These checks do not revive the former equal-three-team calculation.

### Server-lifetime identity

Exercise the [Everon identity integration](../../../MilSlopEveron/README.md#server-level-player-identity)
using the ordering, stale-connection, upgrade, and reconnect cases from
[OPZO validation](../systems/one-point-zero-one/validation.md)
and [SaltLine validation](../systems/salt-line/VALIDATION.md):

- Identity-first and entity-first arrival both apply the retained profile;
  missing identity never rejects a spawn. Local-to-backend upgrade restores a
  pre-existing backend profile, or rekeys the first local roll unchanged.
  Duplicate valid events are idempotent; stale generations/revisions and
  disconnected or reused numeric player IDs cannot affect the new connection.
- A clean process at WOMEN percentage `100` selects WOMEN for new player/bot
  identities; `0` selects MEN. Changing the percentage affects new keys only,
  preserving existing mappings.
- The same backend identity keeps its profile through death/respawn, an
  unlike-mode rotation, and same-process reconnect. A fresh process clears
  in-memory mappings. Local session identity is not backend-authenticated
  reconnect evidence.
- A bot's logical slot retains its profile across actor replacement and loses
  it on permanent retirement. Inject a cosmetic application failure: a
  transient failure recovers within the adapter's three attempts at 500 ms
  spacing; terminal failure leaves the live bot in combat with default
  appearance. Deleted/rebound actors must not receive a queued retry.

### Match environment

The
[Everon environment contract](../../../MilSlopEveron/README.md#match-environment)
owns time and weather authoring and policy. Exercise it with connected
clients:

- Run the shipping rotation. World-default time and per-entry overrides must
  be visible from warm-up activation with matching client skies, shadows, and
  lighting. A change is immediate, without the previous sky persisting or a
  visible time-lapse sweep.
- Pin a fixed weather state through a heat and rotation. It must cut into
  place without drifting. After a pinned rainy heat, `Continue current weather`
  preserves it and `Automatic weather` releases the pin to native progression.
- Run a weighted random set over repeated rotations; draw once per match,
  preserve the selection within the heat, and compare observed frequency with
  authored shares.
- Check loaded-world state identifiers. A state missing from the loaded
  catalog, invalid authored hours or a blank fixed state stops the server at
  startup. A date, time or state the engine refuses when a match applies it
  is logged as an error, naming the published states for a state, and the match
  continues.
- Correlate one `MS_SCENARIO event=match_environment` per match (run with
  `-logLevel debug`; each client and the server have their own threshold) with
  both source levels and applied values. Check rain/fog against RainbowVeil,
  team smoke, camera effects, AI perception, and player visibility in the arena.

## Layer 4: Soak and residue

- Complete two full rotations in one process, plus the 15-minute
  no-hard-end soak. Automatic completion must not reload/end the base-game
  scenario or restart the process.
- After each teardown, require no retained AI groups, armed callbacks, spawn
  anchors, or match-scoped SaltLine reservations. Native corpses, loose items,
  and eligible vehicles expire under the Everon policy. Fresh processes start
  without retained OPZO mappings.

## Layer 5: Performance

### Required population cases

- **Maximum load: 126 bots plus one human observer**, including Pils with its
  authored team regions and exclusions. A higher supported load must be
  measured before raising this target. Player-connection capacity and AI
  population are separate limits.
- **Single-player baseline:** one human at the shipping 30-player capacity,
  with normal authored bot backfill and production timings.

The [performance runbook](operations/PERF_ROTATION.md) owns load authoring,
launching, local results, and comparison eligibility. A capacity override alone
is not proof of actor population; require actual roster/materialization
coverage before comparing measurements. The short diagnostic rotation is a
regression aid between the full gates below.

### Acceptance

Run both cases with `-vdepSpawnPerf` and `-logLevel debug` over two complete
rotations at production timings:

- Meet [VoroDeploy's spawn-wave contract](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_addons/VoroDeploy/docs/validation.md#7-wave-performance):
  paced commits, bounded retries, no double physical validation or hot loop,
  and hard-boundary/collision validation for every success.
- No frame above 100 ms may be attributable to spawn work. Frames above
  33.333 ms must be confined to round transitions. Record counts above
  16.667, 33.333, 50, and 100 ms.
- Sample sustained LIVE play as well as spawn windows: FPS floor, average and
  maximum frame time, process CPU share, and memory drift. Compare only
  equivalent engine, machine, configuration, population, and run duration.
- The single-player baseline must have no frame above 50 ms attributable to
  mode systems across the full rotation.
- Attribute a regression to selection, actor creation, presentation, or another
  owner before tuning.
  [VoroDeploy's wave performance gate](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_addons/VoroDeploy/docs/validation.md#7-wave-performance)
  owns the measurement; this page does not duplicate it.

### RainbowVeil wall variants

Run `./milslop/enfusion_addons/MilSlopEveron/TestContent/tools/Invoke-MSEveronWallBenchmark.ps1` for RainbowVeil's three wall
variants on Everon: moving straight, static straight and static closed. Each
must pass its correctness gate and show no regression against its pinned
baseline. RV-PERF-001 in
[RainbowVeil validation](https://github.com/ShelbyJenkins/milslop/blob/fc52dd6c69c6f6db6a43467c4f28d95fd8557705/enfusion_addons/RainbowVeil/docs/validation.md)
owns the check, and the
[Everon benchmark runbook](../../../MilSlopEveron/TestContent/docs/RV_EVERON_BENCHMARK.md)
owns running it, baselines and comparison.

## Layer 6: Attended presentation

A reviewer watches each of these; the owning page defines it:

1. [AL-B-002 replacement presentation](../AggressiveLoitering/systems/players/endless-respawn/validation.md#4-rendered-replacement-presentation),
   including native delay and no intermediate bootstrap frame.
2. Round-transition camera/input, warm-up return, and silent retirement from
   the same respawn page.
3. [HUD/clock/result presentation](../AggressiveLoitering/systems/scoring/validation.md#hud-and-replication).
4. OPZO's rendered identity cases on the current baseline.
5. SaltLine selector/roster presentation and the current Everon arenas.

## Exit criteria

Every in-scope feature has been watched working. Layers 0 through 5 pass on the
same candidate revision, and every Layer 6 case has either been reviewed or
explicitly deferred for the release. Route a failure to its owning module.
Routine logs, captures, and generated summaries stay outside the checkout, and
so do the outcomes: report them in the release, not in these pages.
