# Server Logging And Diagnostics

## Production and diagnostic runs

Production uses Reforger's default log threshold. Direct engine launches can
select it explicitly with `-logLevel normal`. Startup acceptance, match phases,
server health, warnings and errors remain visible. Validation runners that
consume per-entity or performance traces select `-logLevel debug` on the
process that emits them. Each client has its own threshold.

Use native `LogLevel.DEBUG` for per-actor state, successful internal steps,
and periodic diagnostic samples. With `PrintFormat`, pass severity as
`level: LogLevel.DEBUG` so it reaches the named severity argument. Keep a
recoverable failure visible at warning level when an operator can act on it.
Preserve errors for broken configuration, resources and failed operations.

## Discover the deployed logs

Use the provider's panel or file listing to discover the actual profile and
current log paths. Inspect console/script output, engine errors, and crash
artifacts where present; do not hard-code another machine's directory layout
or infer a process restart solely from a directory name. Track the observed
process/session boundary with deployment activity and treat an unexplained
restart as a diagnostic event.

Retain only bounded material needed by the current operational procedure.
Keep raw logs and generated reports outside the checkout. Report what a log
establishes where it is acted on - the session, the pull request, the person
who asked - not in a validation page.

## Startup configuration

The image uses a persistent profile and requests engine performance statistics
once a minute. On a managed host, verify which startup parameters its panel
passes through and how it rotates the resulting files.

## Existing telemetry and missing operational signals

The product emits telemetry at several ownership boundaries. These examples
are routing hints, not an exhaustive allowlist:

- `MS_HOST` records Core startup, phases, selection identity, and failures;
  `MS_SCENARIO` records assembly activation and environment application.
- `MS_MATCH`, `MS_ROUND_ROSTER`, and `MS_RESPAWN` record shared transitions,
  roster assignment, and body ownership. `AL_MATCH` records AL gameplay;
  `AL_CONFIG` records its resolved configuration.
- `AL_POPULATION` and `AL_ROSTER` expose actor population and replacement work.
  The roster logger runs only while AL population is active, so its absence
  during other phases does not by itself mean the server is stuck.
- Reusable systems report under their own diagnostic families. Preserve
  unknown families for review rather than dropping events outside this list.

Exact fields and severity come from the current emitters, including
[Core host logging](../../../addon/Scripts/Game/Runtime/MS_HostComponent.c)
and [AL population logging](../../../addon/Scripts/Game/Modes/AggressiveLoitering/AL_BotPopulationComponent.c).
Do not assume every rejected or failed event uses error severity. For example,
Core logs `lobby_retry_rejected` as a warning, and its phase record carries
`failure`/`reason` fields at normal severity. A classifier needs the event,
result, phase, and recovery context as well as the log level.

Use the host's `MS_HEALTH` interval and the world's **Health Logging Enabled**
setting when interpreting a gap in samples. It covers warm-up and playerless
phases as well as active matches.

A startup version stamp must identify the source revision and Workshop build
actually loaded. Keep that implementation with its runtime owner, and compare
its observed values with the requested deployment rather than trusting only
control-plane status.

## Classifying Log Lines

Use three categories while retaining enough context to revise a classification:

- **Known noise:** count and suppress narrowly identified benign messages only
  after reviewing them against the actual deployed build. Do not discard all
  diagnostics outside the local add-on; dependencies and engine failures can
  stop the product from loading.
- **Actionable failures:** retain crash, compile, resource-load, and unrecovered
  runtime failures, unexpected restarts, and confirmed heartbeat gaps. Include
  surrounding phase/recovery events. A rejected request may be expected or
  recoverable; classify its outcome before paging.
- **Trends:** aggregate desired versus actual population, spawn/prune and
  death rates, frame time, and memory. Correlate them with match phases and
  load; healthy error counts do not establish healthy gameplay.

## Stage One: Offline Classifier

Build a script in the add-on's `tools/` directory that reads a log file and
reports the three tiers: alert lines in full, trend counters aggregated, and a
single dropped-line count.

Develop it against an externally stored log from the current deployed build
so classification rules come from observed output rather than assumed prefixes.
This stage needs only a log downloaded from the host panel and
produces the classification core that both later stages reuse. It also makes
current operational logs cheaper to review.

Treat the classifier as complete when it processes a full representative log,
reports zero alerts for a run already reviewed as healthy, and reports the
seeded failure when given a log from a known-broken run.

## Stage Two: Incremental Log Retrieval

Use the host's file operations after confirming the deployed service's current
paths, permissions, and bounded-read behavior.

Discover the newest log directory by listing the profile logs path, then read
forward from a persisted byte offset using the bounded seek operation. Retain
the source file identity and offset between polls. Reset the offset when the
source file changes or is truncated. Correlate a session change with deployment
and process status before classifying it as an unexpected restart.

Poll on a fixed interval of roughly thirty seconds. Feed each retrieved chunk
through the stage-one classifier. Apply the same secret-handling rule as the
rest of the deployment automation: the token comes from the CI secret store,
and no response is retained in full.

This stage is host-coupled by necessity. The community-standard consumer,
ReforgerJS, parses the log directory directly from the filesystem and must run
on the same machine as the game server, which a managed host does not provide.
Retrieval has to be solved before any of that ecosystem becomes available.

## Stage Three: Alerting And Trends

Persist classified output and alert on the alert tier. Retain trend counters
long enough to compare a deployment against the one before it.

The deliberate target is to move the game server onto an instance where the log
directory is directly readable. That removes the polling workaround entirely:
a log shipper pointed at `<profile>/logs/**/script.log` feeding a queryable
store gives real trend analysis, and ReforgerJS becomes usable as written.
Stages one and two are built to survive that move — the classifier is
unchanged, and only the retrieval mechanism is discarded.

Until then, the minimum useful outcome is a per-deployment report: alerts
raised, trend counters, and the observed version stamp, attached to the
deployment record alongside the requested and observed Workshop versions.

## Relationship To Deployment Verification

The [deployment checklist](README.md#release-and-deployment-boundary) requires
confirming that the add-on loaded, no script compilation errors occurred, and
the scenario started. Stage one automates that judgement for a downloaded log.
Stage two applies it continuously instead of only at deploy time. Neither
replaces the reachability and join checks, which observe surfaces that never
appear in a log file.

## Open Questions

- Log rotation and append behavior on managed hosts.
- Whether the host exposes startup parameters at all, or only `config.json`.
  If parameters cannot be set, `-logStats` is unavailable and the trend tier
  loses its frame-rate signal.
- The host's log retention and disk quota, which bounds how far back a
  post-mortem can reach.
- Whether the native RCON interface is worth enabling with `monitor`
  permission as a second liveness source. It carries no log output, so it
  supplements the heartbeat rather than replacing it.

## References

- [Server Hosting – Arma Reforger](https://community.bistudio.com/wiki/Arma_Reforger:Server_Hosting)
- [Crash Report – Arma Reforger](https://community.bistudio.com/wiki/Arma_Reforger:Crash_Report)
- [Server startup parameters reference](https://xgamingserver.com/docs/arma-reforger/startup-parameters)
- [Finding and reading server logs](https://xgamingserver.com/docs/arma-reforger/server-logs)
- [RCON setup](https://xgamingserver.com/docs/arma-reforger/rcon)
- [ReforgerJS](https://github.com/ZSU-GG-Reforger/ReforgerJS)
- [Server Admin Tools](https://reforger.armaplatform.com/workshop/5AAAC70D754245DD)
