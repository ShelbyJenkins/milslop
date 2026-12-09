# Salt Line Setup and External API

This page owns consumer integration. [Team
selection](TEAM_SELECTION.md) owns assignment, identity, capacity, and lifecycle
policy; [UI customization](UI_CUSTOMIZATION.md) owns presentation. Exact method
signatures and data fields live in the [source](#api-reference).

## Prerequisites

Install the targeted Arma Reforger Tools version, check out the repository, and
follow the shared [Workbench setup](../../../../../../docs/development/setup.md).

## Sandbox development

Open [MilSlopCore.gproj](../../../addon/MilSlopCore.gproj) in Workbench. The
[SL_GameMode sandbox prefab](../../../addon/Prefabs/MP/Modes/SL_GameMode.et) adds the team
selection component to the base game mode without Mil Slop's game-mode setup.

[Validation](VALIDATION.md) owns the acceptance cases and the live observation
each one requires, under the shared
[validation rule](../../../../../../docs/development/validation.md).

## Consuming Salt Line

1. Salt Line ships in Mil Slop Core; a consumer in another project depends
   on Core. Do not copy the scripts or depend on TestContent.
2. Attach `SL_TeamSelectionComponent` to the consumer's own game-mode prefab.
   Keep the sandbox prefab for sandbox work.
3. Select the included US/USSR/FIA preset, or select `Custom` and author the
   `Teams` array. The preset ignores that array; `MaximumTeams` must permit all
   enabled teams. See [configuration](#configuration).
4. For geographic assignment, configure exact team signals after the teams are
   active, during authoritative initialization. Require
   `ConfigureGeographicSignals` to succeed and supply server-owned position
   samples before requesting a roster. Treat initialization failure as a
   consumer configuration error; see [geographic selection](TEAM_SELECTION.md#geographic-selection).
5. Let authoritative player events register connectors, or register explicitly.
   Use the [identity adapter pattern](#identity-consumer-adapter-pattern) when
   another service needs SaltLine's opaque identity.
6. Request a batch roster or incrementally assign a late join, then apply the
   returned team keys to consumer-owned faction, loadout, spawn, and mode state.
   Reconcile physical bot actors separately through the
   [bot lifecycle integration](#bot-population-and-lifecycle).

All mutation belongs on authority. Clients request assignments through their
owned affiliation component; they cannot commit a team or faction. SaltLine
must remain independent of every consumer. The full boundary is in
[vocabulary and ownership](TEAM_SELECTION.md#vocabulary-and-ownership).

## Configuration

Use [SL_TeamDefinition](../../../addon/Scripts/Game/SaltLine/SL_TeamDefinition.c) for authored
properties, preset content, and the JSON team representation. Team keys are
non-empty opaque strings; faction-backed consumers use native faction keys.
Names and identity strings never provide an alternate team mapping.

A valid startup document replaces the entire preset/authored configuration;
invalid input leaves it unchanged. Create the document at the configured
`ProfileConfigPath` (normally `$profile:SaltLine/runtime-config.json`) and enable
`UseProfileConfigOverride`. Use the schema declared by
[SL_RuntimeConfig](../../../addon/Scripts/Game/SaltLine/SL_RuntimeConfig.c).
Do not copy the runtime struct layout into JSON: that class owns conversion to
and from the JSON representation. Administrator configuration remains
unsupported; see [team configuration](TEAM_SELECTION.md#team-configuration).

For between-match reconfiguration, call `ConfigureTeams`. A valid set submitted
while the roster is locked queues until `ResetForWarmup`; configure geographic
signals after that activation. Read `GetLastConfigurationRejectionReason` or
`GetLastGeographicValidationReason` when a call fails, and stop the consumer's
startup when a required configuration was rejected.

## Assignment operations

For automatic batches, call `RequestRoster(SL_MODE_AUTO_ASSIGN, {})`; choose
any randomized processing order before the first lock. For geographic batches,
configure signals and sample connectors first, then call
`RequestRoster(SL_MODE_GEOGRAPHIC, {})`. Inline signals are rejected. Repeating
a successful batch request returns the locked snapshot until `ResetForWarmup`.
The [batch and incremental contract](TEAM_SELECTION.md#batch-and-incremental-operations)
owns ordering, replay, and late-join behavior.

Use `AssignSingle` for an incremental join or retry after no capacity; an exact
UI selection uses the faction adapter below.
Inspect both `teamKey` and `resolutionStep`: an empty key is an unassigned
outcome whose downstream treatment belongs to the consumer.

At the next warm-up, call `ResetForWarmup` before collecting fresh position
samples. The [warm-up lifecycle](TEAM_SELECTION.md#warmup-lifecycle)
owns what is retained or cleared. `matchSequence` scopes this component's
active-match history; it is not a durable match identifier.

## Optional faction and selection-UI adapter

Attach [SL_FactionIntegrationComponent](../../../addon/Scripts/Game/SaltLine/Adapters/SL_FactionIntegrationComponent.c)
beside the selector only when the consumer wants vanilla faction protection
and reconciliation. Every enabled `teamKey` must resolve directly through the
active `FactionManager`; an empty or unknown key keeps the adapter unready.
There is no numeric mapping array.

Choose the entry policy with `m_eUIEntryPolicy` and
`m_bUseDefaultSelectionScreen`:

- For automatic assignment without a selector, use Hide and disable the default
  screen. After a consumer-owned `AssignSingle`, call
  `ApplyCommittedAssignment(playerId, trigger)`.
- For the included selector opened by vanilla faction actions, use Redirect and
  enable the default screen. Redirect without it cannot open a screen unless
  consumer code replaces that redirect behavior.
- For a consumer-owned screen, use Hide, disable the default screen, and supply
  the consumer's own entry point against the
  [read/submit boundary](UI_CUSTOMIZATION.md#building-a-consumer-owned-screen).

Keep a direct-selection player registered but unassigned in consumer-owned
pre-spawn presentation. Resume spawning from `GetOnCommittedAssignment`, after
logical assignment and controller/character faction application. The callback
is synchronous and runs before the successful owner response. A rejected
request must leave the player unassigned and on the selector. SaltLine does
not own the staging camera, spawn point, loadout, or physical entity.

The default faction application covers the controller and current character
transactionally. A consumer immediately replacing a transitional body may pass
`applyControlledCharacter = false`; it must protect gameplay and verify the
replacement's faction before activation. This exception does not relax the
default transaction. [Faction integration policy](TEAM_SELECTION.md#engine-faction-mapping-and-identity-consumers)
owns vanilla-request rejection, reconciliation, and repair logging.

Use `SetSelectionWindowOpen` for mode lifecycle control. It is independent of
roster lock. The adapter's authored request interval, selector timeout, and
reconciliation interval bound those operations; exact fields and defaults are
in [its component definition](../../../addon/Scripts/Game/SaltLine/Adapters/SL_FactionIntegrationComponent.c).

If spawning depends on displayed team metadata, wait for
`IsPlayerTeamDisplayMetadataReady(playerId)` on authority. The owning client
acknowledges the separate metadata revision automatically; population changes
do not require a new metadata acknowledgement. Keep only the unready player in
pre-spawn state. Generic UI fallbacks do not waive a consumer's own required
fields, such as AL's non-empty authored display names. See the
[display read model](TEAM_SELECTION.md#display-metadata-and-ui-read-model).

Enable `m_bDisablePlayerGroupManagement` only when logical teams replace vanilla
playable groups. The [group policy](TEAM_SELECTION.md#engine-faction-mapping-and-identity-consumers)
distinguishes playable groups from consumer-owned AI groups. The default leaves
vanilla groups available. Aggressive Loitering demonstrates Hide with strict
group policy.

## Bot population and lifecycle

Read desired logical slots and reconcile consumer-owned actors:

1. Use `GetDesiredBotSlots` or `GetMissingDesiredBotActorCount` to find refill
   demand, then materialize an actor with the slot's stable key and team.
2. Report successful binding through `SetBotActorPresent(botKey, true)` and
   report death or removal with `false`.
3. When the desired target falls, keep living actors reported present. Let
   `GetBotRetirementDebt` drain through gameplay; refill only slots still
   desired afterward.
4. Reuse the logical key when binding a replacement or reactivating a dormant
   slot. A cosmetic adapter may pass that key to an identity service such as
   OPZO; SaltLine owns neither cosmetics nor `IEntity` references.

Bots never register as player connectors. The
[population policy](TEAM_SELECTION.md#bot-population-and-human-replacement)
owns capacity constraints, replacement targets, and the distinction between
human limits, desired bots, and living retirement debt. The
[bot data declarations](../../../addon/Scripts/Game/SaltLine/SL_BotPopulation.c) own exact fields.

## Connector identity and history

Treat identity strings and scopes as SaltLine-owned metadata. A transient
`playerId` alone cannot identify a connection: retain its connection generation
and identity revision. `SetConnectorIdentity` is a trusted integration seam,
not an alternate client authentication path. Transition and reservation rules
belong to [connector state](TEAM_SELECTION.md#connector-state) and
[match history](TEAM_SELECTION.md#match-history-and-reconnects).

`GetPlayerMatchHistory` returns a deep copy, or `null` for an empty/unknown
identity. History lasts only for the component lifetime; it is not profile or
disk persistence. Do not infer current assignment by editing that copy.

### Identity-consumer adapter pattern

Subscribe to all three connector invokers, then reconcile already connected
players so startup order cannot lose an event. Forward generation and revision
unchanged. For an opaque cosmetic consumer such as OPZO, the sequence is:

```text
registered -> BeginPlayerConnection(playerId, generation)
first identity -> BindPlayerIdentity(playerId, generation, revision, id)
trusted transition -> RebindPlayerIdentity(playerId, generation, revision, oldId, newId)
unregistered -> UnbindPlayerConnection(playerId, generation)
```

Accept events only for the current generation and reject obsolete identity
revisions. Identity events follow SaltLine's state commit, including history
and reservation migration for a local-to-backend transition. Permit entity/spawn
and identity arrival in either order: missing identity is pending state, not an
authentication failure or reason to reject a spawn. Remove consumer subscriptions
and pending consumer work when that adapter shuts down.

## API reference

Use these declarations instead of maintaining a parallel signature inventory:

- [SL_TeamSelectionComponent](../../../addon/Scripts/Game/SaltLine/SL_TeamSelectionComponent.c):
  authoritative configuration, connector events, assignment, population,
  display queries, and reset operations.
- [SL_FactionIntegrationComponent](../../../addon/Scripts/Game/SaltLine/Adapters/SL_FactionIntegrationComponent.c):
  faction application, selection-window requests, and the typed committed hook.
- [SL_TeamDefinition](../../../addon/Scripts/Game/SaltLine/SL_TeamDefinition.c) and
  [SL_RuntimeConfig](../../../addon/Scripts/Game/SaltLine/SL_RuntimeConfig.c): enums, team/display
  types, presets, and configuration documents.
- [SL_Connector](../../../addon/Scripts/Game/SaltLine/SL_Connector.c),
  [SL_TeamRoster](../../../addon/Scripts/Game/SaltLine/SL_TeamRoster.c),
  [SL_PlayerMatchHistory](../../../addon/Scripts/Game/SaltLine/SL_PlayerMatchHistory.c), and
  [SL_BotPopulation](../../../addon/Scripts/Game/SaltLine/SL_BotPopulation.c): event signatures and
  returned data shapes.

The bounds-named geographic methods are compatibility aliases. New code
uses the signal-named methods, which represent exact points.

## Build and verify

Recompile the edited project and inspect Workbench diagnostics, then follow the
applicable case in [Validation](VALIDATION.md). For UI work, use the
[UI checklist](UI_CUSTOMIZATION.md#validation-checklist). Keep pure
selection arithmetic independent of world entities and component state.
