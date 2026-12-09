# Aggressive Loitering Documentation

This index links the maintained implementation, configuration, design, and
validation pages. The module overview lives in the
[mode overview](OVERVIEW.md).

## Start here

- [Current implementation](IMPLEMENTATION.md)
- [Server runtime configuration](SERVER_CONFIG.md)
- [Annotated mode and physical-population setup](SETUP.md)
- [Official `3 / 60` AL lifecycle test preset](../../addon/Configs/Testing/AL_MatchLifecycleTest.conf)
- [Official three-cycle lifecycle live validation](systems/match/VALIDATION.md)
- [Arena and matchup authoring rules](../product/AUTHORING.md)
- [Add an arena to Everon](../../../MilSlopEveron/docs/ADD_ARENA.md)
- [Pending validation](PROJECT.md)
- [Shared development setup](../../../../../docs/development/setup.md)
- [Validation rule](../../../../../docs/development/validation.md)

Every rule below is established by observing a hosted session with a live
client. Suites, fixtures, and builds guard that behavior against later
breakage; they never establish it.

## Systems

- Teams: [team assignment](systems/teams/team-assignment/README.md)
  ([validation](systems/teams/team-assignment/validation.md))
- AI: [bot population](systems/ai/bot-population/README.md)
  ([validation](systems/ai/bot-population/VALIDATION.md))
- Players: [endless respawn](systems/players/endless-respawn/README.md)
  ([validation](systems/players/endless-respawn/validation.md))
- Players: [warm-up loadout](systems/players/warmup-loadout/README.md)
  ([validation](systems/players/warmup-loadout/validation.md))
- Scoring: [damage scoring](systems/scoring/README.md)
  ([validation](systems/scoring/validation.md))
- Match: [lifecycle and win conditions](systems/match/README.md)
  ([live validation](systems/match/VALIDATION.md))
- UI: [Aggressive Loitering UI](systems/ui/README.md)

## World assembly and arenas

- [Everon scenario organization](../../../MilSlopEveron/docs/arenas/Everon/README.md)
- [Vanilla arena](../../../MilSlopEveron/docs/arenas/Vanilla/README.md)
  ([validation](../../../MilSlopEveron/docs/arenas/Vanilla/VALIDATION.md))
- [islanded in a stream of stars arena](../../../MilSlopEveron/docs/arenas/IslandedInAStreamOfStars/README.md)
- [Pils arena](../../../MilSlopEveron/docs/arenas/Pils/README.md)
