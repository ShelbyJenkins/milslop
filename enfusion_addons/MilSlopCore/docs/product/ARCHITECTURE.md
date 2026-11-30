# Mil Slop Architecture

Mil Slop runs reusable match modules inside one long-lived scenario per
world. Everon hosts Aggressive Loitering, Free for All, Survivor and race.
This page describes product boundaries; the
[add-on catalog](../../../../../EnfusionMods/README.md) routes to each implementation.

## Ownership

- **Core** owns selection, match generation, phase transitions, deadlines,
  generic results, teardown, recovery, shared arena/matchup authoring, warm-up,
  deployment mechanisms, reusable team resources, and native faction integration.
  The same add-on packages scenario assembly and AL, FFA, and race in separate
  code directories; the shared
  framework does not call AL to run other modes. World coordinates and server
  process control remain outside Core. See
  [Mil Slop Core](../../README.md).
- **A mode** owns rules, scoring, team participation and population policy,
  readiness, bots, respawn policy, its gameplay HUD, and any additional
  matchup fields its rules require. It exposes host-neutral match
  contracts. It does not select the next match or end the engine scenario.
  [Aggressive Loitering](../AggressiveLoitering/OVERVIEW.md)
  is one built-in implementation alongside FFA and the race.
- **A world assembly** owns the scenario, mission, engine game mode, staging
  areas, placed arena content, and explicit playlist. Its adapters translate
  shared authoring and mode lifecycle contracts into Core contracts. Each world
  has a separate project so terrain dependencies and release lifecycles remain
  isolated. See [Everon](../../../MilSlopEveron/README.md).
- **Reusable systems** provide generic services and remain usable without
  Mil Slop. They have no dependency on a concrete mode or world assembly.
- **Server operations** selects another world scenario and restarts the server
  when the actual terrain changes. Modes and systems never write server
  configuration or control that process. See [operations](operations/README.md).

Faction content is selected by stable opaque keys. Reusable definitions and
native resource integration belong to Core; SaltLine supplies logical
assignment and presentation, and modes select their participating teams.
The [additional-faction support](../systems/salt-line/TEAM_REGISTRATION.md)
reuses those existing paths so AL can use custom factions without requiring
any of the three stock competitors or changing current loadout/bot behavior.

World add-ons depend on Core, which packages the shared framework, scenario
assembly, and built-in modes. Within Core, modes use shared contracts and
reusable systems. Reusable system add-ons depend on the base game or another
generic system. Code ownership
and add-on packaging are separate: shared services use mode-neutral contracts,
and a mode never depends back on its world assembly. Each `.gproj` owns the
exact dependency list.

## Match and server lifetimes

Only one mode and arena are active at a time. Changing an arena or mode within
the loaded world keeps the engine scenario alive. Selection consumes compiled
playlist entries; arena hierarchy order is not selection policy, and the
assembly does not maintain a second hard-coded arena list.

The host runs the same sequence for every mode: select arena and matchup,
build and run shared warm-up, retire its players, verify disposal, prepare the
selected gameplay module, construct arena content, start gameplay, then tear
down. AL is not initialized to provide warm-up for another mode. Shared
services receive an explicit optional bot provider from the active module;
they never discover AL components. Core's countdown and AL's gameplay HUD have
separate lifetimes.

Each match has a unique generation and ownership scope. A mode stops its
producers, timers, subscriptions, and delayed work during teardown; callbacks
must reject retiring generations. Core's
[match registry](../systems/match-ownership/README.md)
retains entity ownership independently of logical hierarchy and disposes it
after producers stop. Cleanup is idempotent and leaves unrelated world content
alone. Native garbage collection continues during play; match disposal does
not flush the global collector.

Services intentionally retained across matches belong to the engine-level
host. SaltLine resolves connection identity; the assembly passes its opaque
key, generation, and revision to OPZO. OPZO retains cosmetic profiles for the
server process and neither authenticates nor rejects player spawns. Concrete
modes do not select or reset player identity. The
[Everon identity contract](../../../MilSlopEveron/README.md#server-level-player-identity)
owns ordering, reconnect, and appearance behavior.

## Documentation owners

- [Naming](NAMING.md) owns the agreed vocabulary and remaining rename work.
- [Arena and matchup authoring](AUTHORING.md) owns the authoring rules, the
  prefab catalog, and the compile contract;
  [Everon arena authoring](../../../MilSlopEveron/docs/ADD_ARENA.md)
  owns the Everon procedure; [AL server configuration](../AggressiveLoitering/SERVER_CONFIG.md)
  owns configuration schema and precedence.
- [AL's project queue](../AggressiveLoitering/PROJECT.md)
  owns current AL priorities.
- [Test strategy](TEST_STRATEGY.md) owns whole-product release gates and links
  to the module-owned cases.
- [Shared development guidance](../../../../../docs/development/setup.md) owns setup,
  validation, documentation, and publication procedures.
