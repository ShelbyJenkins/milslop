# Aggressive Loitering validation priorities

Aggressive Loitering is a built-in mode of Mil Slop Core. Everon owns the
scenario, arena content and playlist. The product-wide [release gates](../product/TEST_STRATEGY.md)
and the linked system validation pages define the checks.

Remaining focused work includes:

- Establish the [rendered replacement presentation](systems/players/endless-respawn/validation.md#4-rendered-replacement-presentation)
  across warm-up, respawn and arena transitions, and the
  [warm-up loadout](systems/players/warmup-loadout/validation.md) with late joins.
- Validate custom-only matches and faction swaps with the
  [team composition cases](../TEAM_COMPOSITION_VALIDATION.md).
- Exercise population refill and cancellation, scoring, join-in-progress and
  teardown recovery with connected clients; see the
  [population](systems/ai/bot-population/VALIDATION.md),
  [scoring](systems/scoring/validation.md) and
  [lifecycle](systems/match/VALIDATION.md) cases.
- Measure queue-to-control latency with real clients and resolve bot batch
  rollback and replacement eligibility before using AL bots for throughput
  comparison. A maximum-population comparison requires a validation composition:
  the shipping playlist's backfill limits cannot be overridden by the AL profile.
