# Aggressive Loitering Mode Configuration

Aggressive Loitering loads combat policy on authority when the assembly
supplies its configuration. It applies that policy only when AL gameplay is
activated after shared warm-up. Core owns participating teams, warm-up timing,
geographic selection, transition presentation and host configuration failures.
AL configuration failures stop AL preparation with their original reason.

Concrete worlds author the same policy in Workbench: match rules on each AL
matchup, and server pacing on the world root under **Mil Slop / Team
Matches**. Those fields are authoritative while the world root's `Allow Profile
Override` is disabled, the default for Mil Slop: Everon.

Configuration precedence is:

1. an explicit `-alRuntimeConfig <alias-path>` process argument;
2. the server-profile JSON when the world allows profile override;
3. the world root's server pacing with the selected matchup's rules;
4. the built-in defaults.

## Configuration file

The default path is:

```text
$profile:AggressiveLoitering/runtime-config.json
```

Use `-alRuntimeConfig <alias-path>` to select another file for the process.
When profile loading is enabled and the default file is absent, AL can write
the compiled world policy to that path. Everon's default disallows profile
override, so it does not load or create the profile file unless an explicit
path is requested. A file named by `-alRuntimeConfig` must exist. An empty
`-alRuntimeConfig`, a malformed or invalid file, or an invalid world-authored
policy stops the server at startup; `MS_HOST event=configuration_failed` gives
the reason.

Schema version `8` contains AL combat and bot settings only. The Mil Slop world
root sets warm-up duration. The shared SaltLine component sets assignment
randomization. The version check rejects older schemas.

The [example](../../../../../EnfusionMods/tools/MilSlop/runtime-config.example.json) shows the built-in defaults and
schema, not the values authored in Everon. Inspect the matchups and the world
root in Workbench for the world's settings.

Which teams a match seats, their player ratios, and their bot counts are
authored on the playlist entry in the world; each entry's ratios must sum to
one and every team's ratio must yield at least one seat at the Mil Slop
maximum.

## Accepted ranges

| Field | Range |
| --- | ---: |
| `startDelaySeconds` | `0..60` |
| `timeLimitSeconds` | `1..7200` |
| `eliminationBonus` | `0..1000` |
| `respawnDelaySeconds` | `0..300` |
| `respawnBatchWindowMs` | `0..30000` |
| `refillDelayMs` | `0..60000` |
| `spawnIntervalMs` | `10..2000` |
| `reconcileIntervalMs` | `100..5000` |
| `diagnosticIntervalMs` | `1000..120000` |
| `waypointRadius` | `5..100` |
| `combatWaypointSpread` | `0..50` |

AL owns its combat start delay and live duration. The host owns warm-up,
transition presentation and the result interval. A matchup's `Time Limit
Seconds` overrides the AL default; `Warmup Seconds` overrides the world
countdown. Each uses `-1` to inherit.

Aggressive Loitering does not retain or schedule deletion for dead bots. The
loaded world's native garbage policy owns character corpses, loose inventory,
and vehicles in exactly the same way for every hosted mode.

`respawnDelaySeconds` applies only to an ordinary death during the live match.
It defaults to `0`. Initial joins, reconnect recovery, warm-up recovery, and
round-start body replacement bypass it. The player remains in the native death
or spectator presentation; the mode does not add a countdown overlay. A death
whose delay would end after the match clock does not respawn; the player
spectates until the next match.

`respawnBatchWindowMs` is the maximum additional time an ordinary live-match
respawn waits to be batched into one formation with compatible respawns that
arrive after it. It runs after `respawnDelaySeconds` and defaults to `3000`.
The window closes early when the batch fills or an incompatible request queues
behind it. `0` still batches compatible respawns already queued but never waits
for future ones. Warm-up and round-start placement always use a zero window.

VoroDeploy arena routing and geometry remain published world-assembly content.
The mode profile cannot select an arena or inject spawn geometry.

## Validation flags

`-alUseTestLifecycleConfig` replaces AL's start and live durations
with the published accelerated mode preset, including matchup duration
overrides. `-alValidateMatchLifecycle` also
ignores the profile and uses built-in AL policy. Arena order and the COMPLETE
interval continue to come from the Mil Slop host.

The consuming Everon assembly additionally accepts `-msMaxPlayersOverride
<n>`, a validation-only override of the world-authored player maximum that AL
capacity is derived from; see the
[performance rotation runbook](../product/operations/PERF_ROTATION.md).
Production servers must never set it.
