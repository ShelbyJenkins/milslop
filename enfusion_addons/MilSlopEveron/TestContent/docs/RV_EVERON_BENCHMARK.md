# RainbowVeil Everon benchmark

This is how RainbowVeil's RV-PERF-001 check is measured.
`milslop/enfusion_addons/MilSlopEveron/TestContent/tools/Invoke-MSEveronWallBenchmark.ps1` loads the actual `MS_Everon.ent`
through TestContent, with the normal host, authored arena content, teams,
spawns, rules and bot population, and times RainbowVeil's three variants in
it.

## Scenarios

RainbowVeil has three performance variants: a moving straight wall, a static
straight wall and a static closed wall. There is no moving closed wall. Each
variant is one scenario, measured in a live match so the wall competes with
everything a real match runs.

`closed-stationary` is Pils as authored: a closed arena on the untouched
default settings.

`straight-stationary` is IslandedInAStreamOfStars with its straight-wall destination
marker parked. The run's world copy disables the marker's modifier link, so
the same wall stands where it is authored and never moves.

`straight-moving` is IslandedInAStreamOfStars as authored. The benchmark withholds the
normal straight-wall trigger, records the wall held, then releases the trigger
and records it moving.

Each run copies the world into its own profile, disables the other matchups
and enables the scenario arena's single matchup. The parked
marker's block carries the destination prefab's own component ID, so it
patches the prefab's link rather than replacing it. The authored layers are
never edited.

## Running

Run `milslop/enfusion_addons/MilSlopEveron/TestContent/tools/Invoke-MSEveronWallBenchmark.ps1` from the repository root. With no
arguments it runs every scenario three times, interleaved round-robin so a
change in machine state spreads across all of them. `-Scenario` selects one or
more scenarios, `-Repeats` sets the runs per scenario, `-LedgerDir` moves the
ledger and `-PromoteBaseline` promotes this invocation's results.
`-Executable` points at another diagnostic client; the retail addons are read
from that install's `addons` folder and Workshop addons from
`Documents\My Games\ArmaReforger\addons`.

It is a client benchmark: `ArmaReforgerSteamDiag.exe` under
`MilSlopTestContent.gproj`. The dedicated server suppresses the camera,
rendering and smoke, so a server run would time a different workload.

Every run starts from a fresh temporary profile in full screen, with
`milslop/enfusion_addons/RainbowVeil/tools/RVStraightWallBenchmark.conf` graphics (1920x1080, native detail, vsync
off) and a 240 FPS cap. A diagnostic local identity lets the offline player
spawn through the normal path; this is not an authentication or multiplayer
test.

A run that has not finished within eight minutes is stopped. The runner stops
only the process it started.

## Camera

The straight scenarios use a fixed view of the IslandedInAStreamOfStars wall and town,
from 4310 100 10720 looking at 4450 25 10610. Pils uses the Workbench
preview's camera for the zone: 100 m above the ground at its centre, facing
north, 30 degrees down. Both use a 65 degree field of view.

The game prints the camera it applied, and that camera is part of the
scenario definition a baseline is keyed on.

## Windows

After the host reaches LIVE, the benchmark waits for the loading screen to
close and for the population gate, then settles for 20 seconds and records a
30 second sample.

The population gate needs 20 desired bots, at least 17 living and the local
player spawned. Population is recorded at the start and end of every sample.

`straight-moving` records its 30 second held sample, releases the trigger,
starts the moving sample at the first wall publication past 1 m of travel and
records 30 seconds more.

## Measurements

Frame time comes from the engine's frame time slice: mean, 50th, 95th and 99th
percentile, maximum, and frames over 16.7, 33.3 and 50 ms. Simulation and
render time are the per-frame averages of the engine's profile data.

`straight-moving` also times every wall step that publishes a position,
including the synchronous work it triggers, and reports the step count, mean
and maximum step time and the longest step in metres. The moving sample's
simulation time minus the held sample's, from the same process, is the paired
motion cost.

Membership work counters are reset at the start of each sample and reported at
its end.

## Gates

A run is valid only when its correctness gates hold. The match stays LIVE in
the scenario's arena throughout, the camera stays set and the population gate
is met.

Stationary and held samples have no curtain generation build, no smoke build
and no wall translation, and the wall never starts moving.
`straight-stationary` must have no usable destination and `straight-moving`
must have one.

The moving sample has no curtain generation or smoke build, translates the
curtain at least 100 times, travels at least 30 m and never steps more than
RainbowVeil's straight-wall step limit plus 0.1 mm. The travel floor only
proves the wall moved; it is not a speed check. The wall steps on frame
boundaries and a late step is clipped to the step limit, so at a low frame
rate the real speed falls below the authored speed.

A failed gate ends the run with `MS_WALL_BENCH event=failed reason=<reason>`;
a valid run ends with `MS_WALL_BENCH event=complete result=pass`. A script or
configuration error also fails the run.

## Verdicts

Each scenario is judged on the median of its valid runs and prints one
`RV_EVERON_BENCH scenario=<id> verdict=<verdict>` line.

A scenario with any failed run is INVALID. One with fewer valid runs than
`-Repeats`, or whose runs disagree on the baseline key, is INCONCLUSIVE. When
the mean frame time of its runs spreads by more than 6% of the median it is
NOISY and gets no verdict.

Otherwise it is compared with the baseline recorded for the same machine, GPU
and driver, engine version, executable version, graphics configuration,
scenario definition and desired bot count. Without such a baseline it is
NO_BASELINE and is only recorded.

Mean frame time, simulation time, render time and 95th percentile frame time
are gated for every scenario; the paired motion cost and mean step time are
gated for `straight-moving`. A gated metric regresses only when it is worse by
both a relative and an absolute margin, so a small absolute change on a fast
scenario is not a regression. The margins are defined at the top of the
runner. Any regressed metric makes the scenario REGRESSION.

The 99th percentile, maximum frame time and frames over 33.3 ms only warn,
because a 30 second window holds too few tail frames to gate on.

An improvement mirrors the regression margins and reports IMPROVEMENT. It never
replaces the baseline on its own.

The runner exits nonzero when any scenario is INVALID, INCONCLUSIVE or
REGRESSION, or when `-PromoteBaseline` is refused.

## Ledger and baseline

The ledger lives in `%LOCALAPPDATA%\MilSlop\rv-everon-benchmark` unless
`-LedgerDir` names another directory. The runner refuses a directory inside
the repository. Results and baselines are never committed.

`runs.jsonl` gets one line per run: scenario, metrics, gate outcome, source
revision and dirty flag, the baseline key fields, the applied camera and any
other Reforger process seen. `LEDGER.md` is regenerated from it after every
run. Each run's profile also keeps its `console.log`, a `result.json` and a
screenshot per sample until the temporary directory is cleaned.

`baseline.json` holds the promoted medians per scenario with their key.
`-PromoteBaseline` writes it from this invocation only when every scenario ran
all its repeats valid, none was NOISY, the working tree was clean and
unchanged, and no Workbench or other Reforger process ran during the
invocation. Otherwise it refuses and names the reason.

A Workbench start or another Reforger process in the background competes with
the game for the same machine, so it invalidates a baseline. Close them before
a run meant for promotion.
