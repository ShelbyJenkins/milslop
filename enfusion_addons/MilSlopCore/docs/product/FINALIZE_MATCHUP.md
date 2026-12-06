# Finalize an arena and matchup

Use this checklist for each matchup, including matchups that share an arena.

- [ ] **Finish authoring.** Confirm the arena bounds, props, spawns, teams,
  and mode rules are ready.
  Follow the [arena and matchup authoring guide](AUTHORING.md).
- [ ] **Review rotation eligibility and weighting.** Set the matchup's
  **Activation** and review **Minimum Players** on both the arena and matchup.
  With **Shuffle Playlist** enabled, **Weight** sets the matchup's turns per
  cycle, each turn left has equal odds on a draw, and **Cooldown Matches**
  controls spacing. With shuffle disabled, each matchup gets one turn; set
  **Rotation Order**.
  Review the arena's share of the cycle if it has several enabled matchups.
  See [activation and rotation](AUTHORING.md#activation-and-rotation).
- [ ] **Set Bot Ratio** on each matchup team. Multiply its seat count by this
  fraction and round to the nearest seat (halves round up). Each assigned
  human replaces one bot until the target reaches zero.
- [ ] **Author time and weather.** Set the matchup's **Time** and **Weather**
  in Workbench, including the intended start time or range and weather policy.
  Confirm any inherited values are intentional and verify the result in-game.
  See the [match environment guide](../../../MilSlopEveron/README.md#match-environment).
- [ ] **Set match timing where it matters.** Use the matchup's **Timing**
  settings in Workbench to set the warm-up countdown and live round limit.
  Play a hosted round at the authored timings to check that players have time
  to get ready and that the round ends as intended.
- [ ] **Validate the saved world.** Refresh and save any changed arena or
  warm-up snapshots. Run **Plugins > Mil Slop > Validate Server Startup**
  in Workbench with the matchup enabled for validation. Fix reported issues.
  See [snapshot refresh](../systems/arena-content/SNAPSHOT-REFRESH.md).
- [ ] **Set the loading screen image.** Set **Loading Screen Image** on the
  matchup and verify that its artwork displays on the connected client.
  See the [loading screen guide](../AggressiveLoitering/systems/ui/lifecycle-splash/README.md).
- [ ] **Set the loading screen text.** Author the intro in **Start message
  layout** and set **Loading Screen Location** if the location card needs a
  name. Watch the actual handoff and check that the text is readable over
  the artwork. See the [Core authoring notes](../../README.md).
- [ ] **Play a hosted round.** With the authored bot counts, check population,
  warm-up, team spawns, mode rules, results, and the next round's handoff.
  Join during live play and confirm the client enters the current match correctly.
- [ ] **Pass client/server burn-in.** Include the matchup in the enabled
  test rotation. Check the run summary for repeated completions with the
  client connected through teardown. Review both peers' logs and fix new errors
  and warnings. See the [Everon burn-in](../../../MilSlopEveron/TestContent/README.md).
- [ ] **Check performance.** At representative player and bot load, review
  server frame times and memory across repeated rounds and watch for client
  hitches during play and transitions. Resolve regressions and meet the
  applicable [performance targets](TEST_STRATEGY.md#layer-5-performance).
