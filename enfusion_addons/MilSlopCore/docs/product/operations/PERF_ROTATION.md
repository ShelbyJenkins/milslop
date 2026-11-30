# Performance Rotation

The harness runs the Everon playlist on a local diagnostic server and
summarizes lifecycle and spawn telemetry. It is a regression aid for
[Test Strategy Layer 5](../TEST_STRATEGY.md); a headless run does not replace
the hosted client observations required by that gate.

## Configure the load

`-Bots` is the harness's historical name for the connection-capacity override.
It does not author bot counts. The shipping playlist caps bot backfill at seven
per team, so `-Bots 120` alone does not produce 120 actors.

For a maximum-population run, first author a validation composition using the
[arena guide](../../../../MilSlopEveron/docs/ADD_ARENA.md).
Each participating team's replacement-bot count must cover its derived hard
limit, and its backfill limit must permit that fill. Ratios determine the
per-team split. Keep the shipping population policy in the production world;
use a separate checkout for an attended performance fixture and record its
source and authoring changes.

For the exploratory spawn-timing case with one human and 119 replacement
bots, the [full-population timing check](../../AggressiveLoitering/systems/players/endless-respawn/validation.md#al-obs-spawn-full-population--human-handoffs-with-120-combatants)
can generate a temporary population composition in both local profiles.
It supports preparation without launching and reports simultaneous living
actor counts alongside server and client timings. It does not qualify as
this page's release comparison baseline.

The harness passes:

- `-msMaxPlayersOverride` to select the total human capacity;
- `-alRuntimeConfig` to load the checked-in
  [performance timings](../../../../../../EnfusionMods/tools/MilSlop/aggressive-loitering-perf-rotation-120.json)
  from the run profile; and
- `-vdepSpawnPerf` for frame, queue, and materialization telemetry.

The profile follows the current [AL schema](../../AggressiveLoitering/SERVER_CONFIG.md).
It cannot override playlist teams. The capacity override is for validation;
production servers use their authored capacity.

## Run and review

From the repository root, run:

```powershell
.\milslop\enfusion_addons\MilSlopEveron\tools\Invoke-PerfRotation.ps1 -Bots 120 -Rotations 2 -NoLedger
```

Use `-CommandOnly` to prepare a profile and inspect the launch command.
The default executable is `ArmaReforgerServerDiag.exe` from the dedicated
server installation. `ArmaReforgerSteamDiag.exe -server` starts a local host
with a player and rendering; it is not a dedicated-server measurement.
Use `-SummarizeLog <path\to\console.log>` to review an existing run.
`-NoLedger` skips appending exploratory runs to the local performance record;
it can still compare them with a qualifying local baseline.

The summary reports rotation and arena coverage, frame buckets, and a
population-target verdict. That target passes only when every required
round-start marker contains explicit human counts and desired bots plus
humans equals the requested capacity. Inspect actual roster and materialization
markers as well: a desired target is not evidence that every actor spawned.
Slow initial waves may finish during LIVE.

Attendance comes from the explicit `humans` field. It proves a human slot was
occupied, not that a reviewer was present. Older logs without that field cannot
establish attendance or a matching population target automatically.
`-Attended` records an operator assertion;
it cannot override a missing or mismatched population target.

For client review, join during the first warm-up and stay through the full
rotation. The headless launch includes `-noBackend`; a signed-in remote-client
case requires its own suitable launch configuration.

Check observed behavior against the owning validation page. Performance
targets and required population cases belong to the test strategy.

## Local results and comparison

The harness keeps `perf-runs.jsonl` and its generated Markdown view under
`%LOCALAPPDATA%\MilSlop\perf-rotation` by default. `-LedgerDir` selects another
directory outside this repository. Raw summaries remain beside the supplied
console log; the default run logs use the system temporary directory. Do not
commit routine logs or generated results.

A comparison requires clean sources, capacity 120, explicit attendance,
matching population targets at every required round start, a completed
rotation, arena coverage, and frame samples. Both the new run and its baseline
must qualify; a requested capacity does not prove that many actors were present.

The baseline must also match engine version, machine, configuration ID, FPS
cap, requested rotations, and observed/required completion counts. Logs missing
an engine version cannot select a baseline. Older schema-1 records inferred
attendance from bot demand and are ineligible; establish a new qualifying
baseline instead of treating historical telemetry as one. Dirty or incomplete
experiments remain context only. Comparison thresholds live in the script.
