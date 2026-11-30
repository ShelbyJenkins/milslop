# Match Lifecycle Validation

[Design](README.md) | [Validation rule](../../../../../../../docs/development/validation.md)

## AL-OBS-MATCH-LIFECYCLE

Read the Mil Slop Everon authority diagnostics alongside a connected client
(run with `-logLevel debug`; each client and the server have their own
threshold).

1. **One arena activates per generation.** The host activates exactly one
   catalog arena per generation and deactivates it before selecting the next.
   Require matching arena-activated and arena-deactivated diagnostics, with one
   sequence and generation increment per transition, and inspect the active
   arena in the client as well as in the diagnostics.

2. **Match phases remain ordered.** PREPARING, STARTING, LIVE, COMPLETE, and
   teardown occur in the declared order, without duplicate round starts or
   skipped population gates. Require the lifecycle, population-ready, and
   teardown markers in one continuous authority session. At each completed-game
   teardown, confirm that living players retire without a kill-feed entry,
   the `match_retire_barrier` succeeds, and no
   replacement is submitted before the next PREPARING placement and that the
   frozen result does not change.

3. **Rotation wraps without a scenario restart.** The configured arena list
   rotates through its declared entries and returns to the first with a new
   generation. Require the full activation sequence and wraparound in authority
   diagnostics, with no client disconnected by the wrap.

4. **Nonvisual runtime configuration is applied.** The selected runtime
   configuration is accepted by the active host and reflected in its authority
   markers. Correlate the source configuration with the active lifecycle
   configuration diagnostic.

## AL-OBS-MATCHUP-TIMING

Host Everon with a connected client and at least three consecutive matchups
(run with `-logLevel debug`; each client and the server have their own
threshold). Use ordinary mode configuration, without either accelerated
lifecycle flag, because those flags intentionally replace matchup durations.
Give the first matchup distinct warm-up and live durations, leave both fields
at `-1` on the second, and set zero warm-up with a different positive live
duration on the third. Observe the HUD and phase changes through a wrap to the
first matchup.

Require each `AL_MATCH event=playlist_configured` diagnostic to name the
expected effective durations, the PREPARING deadline to span its selected
warm-up, and the LIVE deadline to span its selected live duration. The
inheriting matchup must use the resolved global mode policy, including a
deliberately different explicit profile configuration. Zero warm-up must still
complete spawn readiness before LIVE. Join a client during a custom-duration
match and confirm its HUD receives the existing authoritative countdown.

## AL-OBS-LIFECYCLE-READINESS

Run a dedicated server and one client with `-alValidateMatchLifecycle`, without
a player-transition phase hold. Let normal match initialization proceed while
the client loads. The validator waits for acknowledged team display metadata
and a living, authoritative controlled character, then begins measurement at
the next PREPARING entry for that same connection. Setup heats do not contribute
checkpoints or completed cycles. Losing that connection before measurement
requires readiness again, within the original deadline.

Require `setup_ready`, followed by `measurement_started` in a later sequence.
The first measured checkpoint must be `gameplay_entry` in that later sequence.
Require a passing summary for three consecutive complete heats, including the
ordinary replacement, warm-up protection, STARTING damage, scoring, phase,
population, and teardown checks. Measured timings remain 3 seconds STARTING,
60 seconds LIVE, and 10 seconds COMPLETE. This check does not
establish full playlist coverage; use `AL-OBS-MATCH-LIFECYCLE` for that.

Also run without a client. Within 180 seconds of arming, require one failed
summary with `status=incomplete`, `reason=client_readiness_timeout`, and zero
measured cycles. A ready client that never reaches a later PREPARING boundary
has the same deadline and reports `next_preparing_timeout`. Neither timeout
may emit a passing summary or rearm on a later heat. This readiness stage only
controls opt-in diagnostics; it does not hold phases or change production
match timing, admission retries, or player assignment.

## AL-OBS-PLAYLIST-PREPARATION

Each generation configures its entry once and prepares warm-up once.

- A cold match derives human limits from capacity and the entry's team ratios,
  selects the entry's warm-up area, and configures one geographic signal per
  participating team.
- Every generation logs one `AL_MATCH event=playlist_configured` and one
  `MS_WARMUP event=prepared` with `resetCount=1` (run with `-logLevel debug`;
  each client and the server have their own threshold).
- Population disables an unused team in a two-team match and restores it in a
  three-team one.
- Every warm-up and combat possession completion retains its chosen transform.
- An entry whose team ratio yields zero seats fails immediately with
  `MODE_PREPARE_FAILED` and `team ratio yields zero seats`, rather than waiting
  for a preparation timeout. Reach this by overriding capacity low enough that
  a three-team entry cannot seat every team.
- Delaying startup configuration, so SaltLine metadata readiness has to be
  polled after its reset, still resolves to one apply and one reset.

## AL-OBS-PLAYLIST-CONFIGURATION

Two entries may name the same arena and ruleset and must stay independent.
Author a day and a night entry on one arena with different team counts, ratios,
warm-up areas, times of day, RainbowVeil settings, and spawn policies, then
check both the compiler and the running rotation.

Assembly compilation rejects each of these:

- duplicate matchup IDs, with `duplicate_matchup_id`;
- an invalid authored matchup ID, with `matchup_id_invalid`;
- a ratio producing a zero-seat team, with `matchup_capacity_invalid`;
- an enabled matchup nested under another matchup, with `nested_matchup`;
- an authored team zone that is round-start-only, with
  `authored_zones_team_has_no_respawn_zone`; and
- a bow-tie or collinear warm-up polygon with `ms_warmup_geometry_invalid`, or
  an outside fallback sample with `ms_warmup_fallback_outside`. AL preserves
  these Core diagnostics beneath its own `core_warmup_compile_failed` prefix.

A disabled parent entry keeps its children out of the effective playlist.

In the running rotation, each entry configures itself once per generation,
derives its own human limits and geographic signal count, routes combat under
its own `ms_entry:<id>` key, and applies its own time of day and RainbowVeil
variant. A returning entry restores its own settings. An entry's cooldown holds
it out for the configured number of selections even when the history minimum is
lower.

## AL-OBS-HOST-CONFIGURATION-FAILURE

Use the Everon dedicated-server composition. Keep any
fault-injection script in a temporary diagnostic add-on outside the shipping
source. Cover all three Core startup rejection points: assembly compilation,
garbage policy application, and coordinator configuration.

1. Reject assembly compilation before AL receives configuration. Set the world
   maximum below the number of participating teams in Workbench so a team
   receives zero seats. Require `MS_HOST event=configuration_failed` with the
   complete `matchup_capacity_invalid` reason, followed by session shutdown.
   No `MS_HOST event=started`, match selection or player body may follow.
2. Return an invalid garbage policy after assembly compilation succeeds, then
   repeat with invalid coordinator input after valid garbage configuration.
   Each rejection must retain its original reason and close the session.
3. Repeat a rejection through Workbench Play. Play must stop and return to the
   editor, with the failure reason retained in its log.
4. Start a fresh session with valid content and no fault injection. Require
   configuration to apply, the connected player to spawn, and the host to
   reach `LIVE`. Failure state must not survive into this new game mode.

## MS-OBS-EDITOR-STARTUP

In Workbench Edit mode, run **Plugins > Mil Slop > Validate Server Startup**
and `milslop/enfusion_addons/MilSlopCore/tools/Validate-MilSlop.py`. Require matching verdicts without entering
Play, saving or changing the world. CLI exits: `0` pass, `1` invalid authoring,
`2` unavailable editor/API/scripts.

Inject each fault without saving, require its rejection, then undo and require
a pass without reloading:

- Active boundary override puts the inner wall beyond the outer wall; identify
  the arena, matchup and geometry failure.
- Invalid world maximum, AL bot timing, snapshot reference or sea-state material.
- Missing standings component with racing disabled and FFA enabled.

Combine independent faults and require both errors. A compiler rejection must
fail the report. Disable a bad matchup and require the same
effective-playlist filtering as server startup.

## MS-OBS-BOUNDARY-STARTUP

In a temporary Everon world copy, enable two matchups. Give
the later matchup an invalid Curtain override, such as an inner wall outside
Outer Bounds. Require `invalid_arena_boundary:<arena>:<matchup>:<reason>` and
dedicated-server shutdown before the valid first match starts. Restore it and
require a connected client to build the walls and clear the transition splash.

Repeat with invalid arena defaults, then with the invalid matchup disabled;
only effective settings should reject startup. A shape that cannot build a
mesh must also reject a headless server, even with that mesh turned off, such
as an unpairable roof with the roof disabled. Preview the invalid matchup in
Workbench Play and require Play to stop before construction.

## AL-OBS-PLAYER-TRANSITIONS

Run the full matrix against the ordinary `MS_Everon` dedicated-server
composition. A phase counts only when the authority entered it before the
connection event; crossing a boundary while a client is already connecting or
disconnecting does not cover either adjacent row. `LOBBY`, `SELECTING`,
`STARTING`, `COMPLETE`, and `TEARDOWN` normally pass too quickly for attended
input, so use the CLI-only hold described below. Do not change production
timings or treat a phase inferred from client loading as evidence.

Launch the server and joining client with
`-msValidatePlayerTransitions PHASE`, using the exact uppercase Core phase name.
Core emits configured markers and authority snapshots for connection events.
Core host state is authority-only, so there is no Core client-side snapshot to
correlate; the joining client's own view is AL's replicated match state.

For `LOBBY`, `SELECTING`, `STARTING`, `COMPLETE`, and `TEARDOWN`, the authority
also holds the first targeted phase for 60 seconds, extends any Core deadline by
the same interval, then emits a release marker. The joining client may connect
and disconnect inside the same short-phase hold when recording separate join and
leave rows. Core does not hold `PREPARING` or `LIVE`; use their ordinary
validation timing and connect or disconnect only after the authority phase
marker appears.

For every **join** row, launch the server with no players and wait for the
playerless AL match to enter the targeted Core phase before starting one retail
client. Require all of the following:

- the authority records the connection against the targeted phase, match
  sequence, generation, playlist entry, arena, mode, and ruleset;
- the client receives that same current state and no identity, score, result,
  ownership, actor, or presentation state from an earlier generation;
- the player receives the phase-appropriate assignment and body behavior,
  including warm-up admission during `PREPARING`, current round admission
  during `STARTING` or `LIVE`, and safe deferral to the next playable
  generation during `COMPLETE` or `TEARDOWN`;
- the connection neither restarts the phase nor blocks, skips, or duplicates
  the next transition; and
- the client remains healthy across the next phase boundary.

For every **leave** row, ensure exactly one retail client is connected during
the targeted phase, then disconnect that final player. Require all of the
following:

- the authority records the disconnection against the targeted phase,
  sequence, generation, and selected identities;
- every pending spawn, placement, possession, respawn, score subject, player
  state, team assignment, and reservation owned by that connection is either
  cancelled or retained only by an explicitly documented reconnect policy;
- the disconnection does not restart the phase, mutate a frozen result, or
  block, skip, or duplicate the next transition;
- with the matchup's **Minimum Players** at zero, the host continues
  the current heat and subsequent rotation with zero connected players; and
- a later reconnect receives only the current generation and cannot revive
  callbacks, bodies, placement work, or ownership from the disconnected one.

### Join cases

- `AL-OBS-JOIN-LOBBY` — the client sees no stale selected match and follows the
  next single selection.
- `AL-OBS-JOIN-SELECTING` — selection is committed once by the server; the
  client follows the selected entry without restarting selection.
- `AL-OBS-JOIN-PREPARING` — the client enters the active warm-up, receives one
  assignment, and joins the current preparation barrier.
- `AL-OBS-JOIN-STARTING` — the client receives current round placement without
  duplicating replacement work or deadlocking the placement barrier.
- `AL-OBS-JOIN-LIVE` — the client receives current scores and time, then becomes
  a playable participant in the current heat.
- `AL-OBS-JOIN-COMPLETE` — the client receives the frozen result and cannot
  mutate or re-enter the completed heat.
- `AL-OBS-JOIN-TEARDOWN` — the client receives no retiring-generation ownership
  and settles on the next valid generation.

### Leave cases

- `AL-OBS-LEAVE-LOBBY` — removing the last client does not prevent the next
  playerless selection.
- `AL-OBS-LEAVE-SELECTING` — selection completes exactly once with the same
  cursor and compatibility decision.
- `AL-OBS-LEAVE-PREPARING` — warm-up placement and assignment work is removed
  without stalling preparation.
- `AL-OBS-LEAVE-STARTING` — pending replacement and placement work is cancelled
  without deadlocking the starting barrier.
- `AL-OBS-LEAVE-LIVE` — the heat remains live, scores remain valid, and the
  disconnected participant leaves no scoring subject or body ownership.
- `AL-OBS-LEAVE-COMPLETE` — the frozen score, winner, draw, and completion
  values remain unchanged and teardown begins once.
- `AL-OBS-LEAVE-TEARDOWN` — cleanup completes once and the next playerless
  generation receives no retiring state.

A listen host with one local player does not cover the playerless dedicated
admission or final-player leave rows. A second client using the same local Steam
identity is rejected with `PLAYER_MANAGER_DUPLICATE_PLAYER_IDENTITY`, so those
rows need distinct identities, and the dedicated server and client must be the
same engine version.

## AL-OBS-PRESENTATION-CALLBACKS

Presentation cleanup releases everything it owns when the game ends. With a real
local body and smoke emitters present, force repeated rebuild failures and
confirm that retries stay bounded and that a selection notification admits a new
attempt immediately. Then invoke the smoke `OnGameEnd` hook and require zero
queued callbacks, smoke emitters, and retained smoke resources afterwards. A
late selection replication callback must not restart smoke. The
[lifecycle splash acceptance](../ui/lifecycle-splash/validation.md) owns native
loading-instance and frame-update cleanup.

Ordinary failure recovery and callback ownership belong to
[endless-respawn validation](../players/endless-respawn/validation.md).
