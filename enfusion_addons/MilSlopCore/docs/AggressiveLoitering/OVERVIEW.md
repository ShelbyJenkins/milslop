# Aggressive Loitering

Aggressive Loitering is a built-in mode in the Mil Slop Core add-on. It owns
damage scoring, combat population, respawn policy,
results, and its gameplay HUD. Core owns arenas, matchup compilation, shared
warm-up, team selection and deployment mechanisms. AL activates only after the
host retires and disposes warm-up; teardown stops its producers and presenter.

`AL_MatchController` coordinates AL preparation, countdowns, completion and
teardown. `AL_TeamScoreComponent` owns scoring and the replicated HUD snapshot;
its component lifetime also owns the authority-only controller.

`AL_MatchupEntity` extends Core's `MS_MatchupEntity` with AL's match rules. The TTDM
prefab supplies their defaults and a bot objective marker. Several AL matchups can
reuse an arena with different teams or settings; other modes use the same shared
arena authoring without inheriting an AL matchup or invoking AL's runtime.
See [arena and matchup authoring](../product/AUTHORING.md).

Optional matchup modifiers extend those rules without changing the shared
host. `Prefabs/Authoring/AL_ScoreZone.et` adds a configurable polygon that
awards team points for its occupants; its checkboxes select humans and bots,
and its dropdown controls contested scoring. See [team scoring](systems/scoring/README.md).

Core also supplies AL's [mode factory, lifecycle adapter, and preview integration](INTEGRATION.md).
World compositions select AL and its runtime components; Everon uses
`GameMode_MilSlop_EveronModes.et`. AL uses shared contracts without depending on Everon's world implementation.

## Development entry points

- [Implementation and service boundaries](IMPLEMENTATION.md)
- [Server runtime configuration](SERVER_CONFIG.md)
- [Mode and population authoring](SETUP.md)
- [System designs and validation](README.md)
- [Current work and validation queue](PROJECT.md)
- [Arena and matchup authoring](../product/AUTHORING.md)
- [Add an arena to Everon](../../../MilSlopEveron/docs/ADD_ARENA.md)
- [Shared development setup](../../../../../docs/development/setup.md)

Configuration defaults live in the runtime configuration and authored world.
The configuration guide explains precedence; the system pages own gameplay
rules. This README intentionally keeps no second copy of those settings.

## Validation

Follow the shared [validation rule](../../../../../docs/development/validation.md).
Host the Everon scenario with a connected client and observe the changed
behavior. The [match lifecycle procedure](systems/match/VALIDATION.md)
covers the accelerated three-match acceptance run; the
[bot population procedure](systems/ai/bot-population/VALIDATION.md)
covers population handoff, refill, and cleanup. Builds and existing suites
check structural regressions and do not establish live gameplay behavior.
