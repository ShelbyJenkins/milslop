# Salt Line

Salt Line is Mil Slop Core's system for generic,
server-authoritative team selection and connector identity resolution. It
resolves opaque team keys and leaves factions, loadouts, spawning, objectives,
and other game-mode behavior to the consumer.

The maintained service supports balanced batch assignment, an opt-in seeded
batch-order shuffle, fail-closed geographic assignment, and incremental late
joins. Geographic mode ranks each connector by horizontal distance to exact
team signal points; missing team signals or connector samples reject the
operation rather than falling back. Salt Line also owns stable logical bot slots and reports
the desired replacement bot population for each team.
Bots never enter human ratio balancing; the consuming
mode owns their physical actors. Hybrid selection remains planned.

SaltLine is also the repository's authority for connected-player identity. It
maps transient engine `playerId` values to generation-tagged connectors,
resolves and normalizes the best available Game Identity asynchronously,
accepts Workbench's `00bbbddd-*` value as `LOCAL_SESSION`, rejects duplicate
live identities, and emits registration/change/unregistration events. The one
trusted rebind is `LOCAL_SESSION -> BACKEND_GAME_IDENTITY`; SaltLine migrates
match history and rejoin reservations before notifying consumers. Cosmetic
systems such as OPZO receive the resolved string as opaque data through a
game-mode adapter and do not interpret BI audit state themselves.

`SL_TeamSelectionComponent` includes an opt-in lightweight preset for the base
game US, USSR, and FIA factions. It supplies three ordinary team definitions,
display metadata, colors, and base-game logo references. Consumers can use the
preset unchanged or select `Custom` and author their own definitions.

## Documentation

- [Team selection](TEAM_SELECTION.md) defines the behavior, ownership
  boundaries, exact-selection protocol, live population semantics,
  replayable selection algorithms, and faction authority contract.
- [Registered teams and match composition](TEAM_REGISTRATION.md) owns
  the integration contract for additional and replacement factions using the existing team
  configuration and resource paths, without new loadout or bot features.
- [Setup and external API](SETUP.md) explains sandbox development,
  faction/UI adapter configuration, and game-mode integration.
- [Customizing the team-selection UI](UI_CUSTOMIZATION.md) explains team
  presentation metadata, stock layout edits, full replacement, and testing.
- [Validation](VALIDATION.md) owns the acceptance cases and the live
  observation each requires.
- [Status](STATUS.md) tracks the remaining work.
- [Repository setup](../../../../../../docs/development/setup.md) explains the shared
  development environment.

## Workbench

The production team-selection and logical bot-slot service ships in Mil Slop
Core under `Scripts/Game/SaltLine/`, with the `SL_` configs, layouts and sandbox
game mode. Its scripts use only the base game, never Mil Slop classes.
Open `MilSlopCore.gproj` for development.

For the complete compile loop and game-mode integration, see
[Setup and external API](SETUP.md). For current
implementation and integration maturity, see [Status](STATUS.md).
