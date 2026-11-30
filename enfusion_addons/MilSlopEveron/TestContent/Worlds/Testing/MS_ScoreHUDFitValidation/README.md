# Mil Slop score HUD fit validation

`MS_ScoreHUDFitValidation.ent` is a graphical fit fixture for the production
Aggressive Loitering score-card layout. It creates that exact layout locally,
then automatically loops through its two-, three-, four-, five-, and six-team
variants without requiring a live match or generalized score backend.

Each variant holds these score boundaries for one second apiece:

```text
0
9 / 10
99 / 100
999 / 1000
9999 / 10000
10000 / 10001
55555 / 55556
99998 / 99999
```

The all-zero step uses the white tie outline. Later steps give one rotating
slot a one-point lead, so the fixture exercises adjacent digit widths and each
visible team's leader-outline color. The final five-digit step remains visible
for four seconds before the next team-count variant begins. After six teams,
the complete sequence starts again at two.

## Run

1. Run `tools/Open-World-MS_ScoreHUDFitValidation.cmd`, or open
   `$MilSlopTestContent:Worlds/Testing/MS_ScoreHUDFitValidation/MS_ScoreHUDFitValidation.ent`
   in World Editor.
2. Use **Play inside viewport** or **Play in fullscreen**.
3. Watch the top-center production card and the larger status line below it.
   The status identifies the active team count, score step, values, and leader
   slot.
4. Let the sequence reach
   `MS_SCORE_HUD_FIT_VALIDATION event=cycle_complete ...` in the log to cover
   all five variants once.

Review that:

- the card widths progress through `176`, `242`, `322`, `402`, and `482`;
- exactly two through six equal cells are visible, with no empty suffix cells;
- the first and last color panels remain tucked beneath the rounded outline;
- every transition through `9/10`, `99/100`, `999/1000`, and `9999/10000`
  remains centered;
- `99998` and `99999` fit without clipping, wrapping, resizing, or overlap;
- all-zero scores use a white outline; and
- the unique-leader outline exactly matches its score-cell color.

This fixture establishes rendered layout fit only. It deliberately writes
synthetic widget values and therefore does not establish authoritative scoring,
replication, late joining, or match lifecycle behavior.
