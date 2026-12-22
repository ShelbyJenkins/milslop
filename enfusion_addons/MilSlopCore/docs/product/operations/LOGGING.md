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

On a managed host, verify which startup parameters its panel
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

## References

- [Server Hosting – Arma Reforger](https://community.bistudio.com/wiki/Arma_Reforger:Server_Hosting)
- [Crash Report – Arma Reforger](https://community.bistudio.com/wiki/Arma_Reforger:Crash_Report)
- [Server startup parameters reference](https://xgamingserver.com/docs/arma-reforger/startup-parameters)
- [Finding and reading server logs](https://xgamingserver.com/docs/arma-reforger/server-logs)
- [Server Admin Tools](https://reforger.armaplatform.com/workshop/5AAAC70D754245DD)
