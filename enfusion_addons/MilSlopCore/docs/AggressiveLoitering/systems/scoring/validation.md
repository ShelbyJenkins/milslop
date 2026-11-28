# Damage Scoring, Result, and HUD Validation

Run this matrix in `MS_Everon` with a live client dealing and taking
real damage. Compilation is required but does not prove live damage callbacks,
deadline ordering, result identity, replication, teardown, or rendered HUD
behavior, and no fixture reproduces them.

The applied-health matrix is read from the replicated team totals. The
fractional-input defense and the lifecycle and deadline cases are read from the
`AL_SCORE` and `AL_MATCH` authority lines that live run emits (run with
`-logLevel debug`; each client and the server have their own threshold). The
rendered HUD - score rows, timer presentation, and the COMPLETE result pop,
including its animation - is the reviewer's own judgment.

For accelerated runs use `-alValidateMatchLifecycle`. The expected mode config
checkpoint is:

```text
AL_MATCH event=lifecycle_config source=test id=official-test-20-60 startDelaySeconds=3 timeLimitSeconds=60 ...
```

The ten-second complete interval is Core host policy and is not printed as an
AL configuration field.

## Applied-health matrix

Use fresh victims unless a case explicitly tests healing or final-hit
deduplication. Record raw health before/after and every peer's HUD total.

| Case | Expected authority result |
| --- | --- |
| Remove 60% from a 100-max enemy | `+60` damage points |
| Remove 60% from a different native maximum | the same normalized `+60` |
| Victim at 8%; nominal 40% overkill | only `+8` damage points |
| Armor absorbs the hit | no credit for unapplied damage |
| Raw normalized event `24.3312` | integer damage award `25` |
| Raw normalized event `33.9207` | integer damage award `34` |
| Raw normalized event `36.8313` | integer damage award `37` |
| Three raw `0.2`-point accepted hits | each rounds independently; total rises by `3` |
| Heal from 40% to 90% | no score change |
| Enemy then removes the restored 50% | new `+50`; no stale baseline |
| Fatal enemy event with raw `33.9207` | `34` damage plus one `25` bonus, total award `59` |
| Duplicate fatal notification | no second bonus |
| Friendly or self damage | no score change |
| World, fall, RainbowVeil bleed, or unattributed damage | no score change |
| Native DOT or direct health mutation followed by a bullet | unattributed loss is rebaselined and not inherited by the bullet |

Exercise valid and invalid cases across human/human, human/bot, bot/human, and
bot/bot attribution. All committed score fields and replicated totals must be
integers.

## Fractional-input defense

In one focused live session add `-alValidateFractionalScoreInput`. The harness
submits `24.5` to the mutation and display boundaries. Require the expected
defensive diagnostics plus a passing checkpoint:

```text
AL_SCORE event=input_rejected reason=fractional_score_input ... award=24.5
AL_UI event=score_display_input_rejected ... score=24.5 ... safeText=25
AL_SCORE_VALIDATION checkpoint=fractional_input_rejected result=1 ...
```

Those error-level defenses are expected only with the explicit validation flag.
Any fractional score boundary error in ordinary play fails acceptance.

## Lifecycle and deadline matrix

| Case | Expected result |
| --- | --- |
| Damage in AL `PREPARING` | handling is disabled; health and score do not move |
| Placement barrier | Core remains `PREPARING`; one committed replacement is required per current human |
| Damage in AL `STARTING` | health may move; score remains zero and live clock stays frozen |
| Starting deadline | AL rebaselines and reports ready; Core enters `LIVE` once |
| Team total exceeds `5000` | score publishes; no score-limit completion exists |
| Award callback at/after deadline | award is rejected; host poll resolves timeout |
| Unique high score | that team wins |
| Exact nonzero top tie | earliest current-total attainment wins |
| Three zero totals | draw |
| Damage after live result | scores and result remain frozen |
| Core complete deadline | Core enters teardown; AL does not start another match |
| Successful teardown | Core selects the next playlist entry with sequence and generation incremented |

Do not accept a base-game hard end screen or world reload. Players remain in
the same engine scenario while Core presents the result, tears the match down,
and selects the next entry.

## Required multi-match run

Complete all three accelerated entries and reach the fourth preparation in one
continuous authority session:

1. Vanilla: deal no valid damage; require a zero-score draw.
2. Wait through Core's ten-second result interval. Require one AL teardown, one
   arena deactivation, and islanded in a stream of stars activation with fresh zero scores.
3. islanded in a stream of stars: produce a clear nonzero leader, continue scoring past 100,
   and require the match to remain live until timeout.
4. Continue damage after completion and require no mutation.
5. Wait for one clean teardown and Pils activation. Require no duplicate HUD,
   callbacks, health audit, spawn scope, bot work, or match tick.
6. Pils: complete the mixed spawn-policy checks and timed result.
7. Wait through teardown and require Vanilla to activate with a new sequence
   and generation, proving wraparound without a scenario restart.

The authoritative outline is:

```text
MS_SCENARIO event=arena_activated arenaId=vanilla ...
AL_MATCH event=complete reason=timeout ...
MS_SCENARIO event=arena_deactivated arenaId=vanilla
MS_SCENARIO event=arena_activated arenaId=islanded-in-a-stream-of-stars ...
AL_MATCH event=complete reason=timeout ...
MS_SCENARIO event=arena_deactivated arenaId=islanded-in-a-stream-of-stars
MS_SCENARIO event=arena_activated arenaId=pils ...
AL_MATCH event=complete reason=timeout ...
MS_SCENARIO event=arena_deactivated arenaId=pils
MS_SCENARIO event=arena_activated arenaId=vanilla ...
AL_LIFECYCLE_VALIDATION event=summary result=PASS cycles=3 ... failures=0
```

## HUD and replication

- The top-center card displays the heat's active supported teams in supplied
  scoreboard-row order, using their authored colors for both tile and leader
  outline. Card width and visible cells match the row count. The presenter and
  layout and score snapshot accept two through six configured faction keys.
  Custom-only backend and cross-match acceptance are recorded separately in
  [team composition validation](../../../TEAM_COMPOSITION_VALIDATION.md).
- `PREPARING` counts down its warm-up; `STARTING` holds the full live time;
  `LIVE` counts down; `COMPLETE` retains the frozen result during Core's result
  interval.
- `PREPARING` shows only the warm-up timer: the score row, leader border, and
  live timer backdrop are hidden. During `LIVE`, the leader border extends by
  the configured margin around the card.
- The clock renders centiseconds without reversing progress within a phase;
  its negative prefix appears only when displaying overtime.
- An all-zero or top-score tie uses the neutral border; a unique leader uses
  the authored team color.
- Winner/draw text does not replace or duplicate the timer and score widgets.
- At `COMPLETE`, result text appears once, plays one ease-out pop, and settles
  at its resting size without replay. Include a transition immediately after
  a phase or scoreboard update in the same frame. A missing or negative
  synchronized clock must not start or rewind the animation; result text stays
  visible without animation while the clock is unavailable.
- Observe two consecutive heats: the next `PREPARING` replaces the result and
  resets the pop, so each heat produces one independent settled animation.
- Death, respawn, spectator, teardown, and next selection do not duplicate or
  strand the HUD tree.

After producing nonzero scores, connect a late client during `LIVE`, then
repeat during `COMPLETE`. Phase, timestamps, integer totals, border, selected
arena, and result must match authority without waiting for another damage
event. No client may display decimal score text or a previous generation.

The zero-score draw, the reset preparation, the nonzero winner, Pils live play,
and the HUD states above are visual requirements: a reviewer watches them.
