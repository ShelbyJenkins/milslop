# Team Assignment

AL accepts two through six configured factions. SaltLine uses their native
faction keys directly. `MS_SpawnLogic` coordinates a fresh geographic roster
from one shared deployment area at every heat boundary. Stock factions are
optional content, not required runtime identities.

## Current behavior

On first spawn or a late join after roster lock, `MS_SpawnLogic` registers the
connection and calls `SL_TeamSelectionComponent.AssignSingle`. Server-level
player body identity is already owned independently
by the long-lived Mil Slop game mode.

The playlist's configured ratios balance humans only. Once assigned, one
replacement-bot slot on that team becomes dormant. During a locked heat, an
identified disconnect removes the transient assignment but reserves the same
team's human capacity. Physical bot targets still count connected humans only,
so the stable replacement slot becomes desired while that player is absent.
Reconnecting under a new player ID with the same trusted identity claims the
reserved human seat before ordinary late-join balancing, receives
`"active-rejoin-history"`, and makes the replacement slot dormant again.

At the beginning of `PREPARING`, AL resets SaltLine exactly once, configures
the selected teams' world-authored geographic point signals, and opens a VoroDeploy
teamless zone over the shared staging polygon. VoroDeploy chooses, validates,
and commits each controlled human's physical position inside that polygon.
SaltLine receives fresh server-owned samples only after that commit and
throughout the countdown. A player can move nearer a selected team's marker
to raise that team in their ranking; a player who stays in staging still
receives a capacity-balanced assignment. SaltLine itself does not use a team
spawn-area containment test.

At the end of `PREPARING`, `PrepareRoundRoster(matchSequence)` forces one final
sample and requests `SL_MODE_GEOGRAPHIC`. SaltLine orders connectors by their
distance to the team signals and fills the entry's authored population targets,
falling through to the next geographic choice when the nearest team is full.
The lock position, choice rank, resolution step, signal points, and final
order remain in SaltLine's locked diagnostics.

Before requesting any replacement body, AL validates the complete roster and
applies every entry to the forced-spawn faction cache and controller. The
warm-up character is intentionally transitional: a controlled character prefab
cannot reliably change its authored faction in place. AL then notifies the
physical bot adapter of the new desired slots and issues the one-shot
round-start respawn batch. Before submitting it, AL retires the warm-up
characters and restores RainbowVeil through the
[match handoff](../../match/README.md#preparing-and-starting). It requires every VoroDeploy replacement
body to match the committed faction before LIVE. AL remains in `PREPARING`
until the roster postcondition succeeds, then begins the full configured
`STARTING` delay.

The transaction fails closed. A failure leaves damage and scoring disabled in
`PREPARING`. A missing body or geographic sample delays the boundary instead
of silently auto-assigning. A retry reuses the same locked SaltLine roster and
never calls `ResetForWarmup` a second time for that heat. A connection arriving
after the batch lock receives an incremental geographic assignment from the
neutral staging anchor without moving existing players.

SaltLine's strict playable-group setting is also enabled. The pause-menu Group
entry, deploy group selector, and Player-list Invite action are unavailable;
playable-group creation, joining, movement, and attribute mutation are rejected
at the authoritative state-changing boundaries. This does not disable AL's
consumer-owned AI groups, which remain unregistered from the playable-group
manager and continue to hold one bot each.

## Rules

- Team keys are the linked native faction keys, not numeric team slots.
- Assignment remains fixed across deaths within a heat and is reconsidered as
  one geographic batch at the next `PREPARING` to `STARTING` boundary.
- Warm-up areas and their team-selection markers are Core-owned world
  authoring, selected per matchup. They do not rotate with the active
  RainbowVeil location.
- Team display color and optional selection-smoke resource belong to the
  SaltLine team definition; AL places the authored effect at its marker only
  during warm-up.
- Every eligible connector must have a server-owned warm-up position sample;
  automatic roster mode is not a fallback for incomplete geographic input.
- Disconnect/reconnect within a locked heat retains the same team by trusted
  identity; the reservation and active-match state clear at the next warmup.
- Vanilla playable-group functionality is disabled; SaltLine teams are the
  only human grouping and capacity authority.
- Failure or an unmapped team blocks spawning; random vanilla assignment is
  not a fallback.
- Team changes and round-start replacements do not reroll the independent
  server-level player body identity.
- SaltLine owns assignment and logical slots; Aggressive Loitering owns
  spawning and physical actors and consumes Core's native faction integration.

## Faction-independent backend

The shared scope and existing configuration paths are described in
[Registered teams and match composition](../../../../systems/salt-line/TEAM_REGISTRATION.md).
The AL backend consumes two through six teams from the existing
Core/SaltLine configuration. Authoring validates team references and the data
required by current spawning, with no stock-key allowlist or implicit roster.

The playlist's team order becomes the stable score/display order for that
match. Dense runtime slots identify positions only; their team keys come from
the activated configuration. Each score record contains the key, integer
total, and attainment order. All selected teams participate in damage-credit,
leader, timeout, and tie calculations. An all-zero result is a draw; a
nonzero tie keeps the existing earliest-attainment rule. Membership checks use
the active team set, never a three-faction bitmask or native faction index.

The replication transport uses six generic score slots plus an active
count and ordered keys in the existing match snapshot. Runtime algorithms
iterate active records; no slot is permanently assigned to a faction. The
HUD resolves names and colors from SaltLine by key, using existing metadata
readiness checks, and clears unused cells when the count shrinks.
The cell background and winning outline retain the same resolved color.

Bot population uses per-team records for resources, living actors, initial
fill, refill credits, and pending requests. Its fair submission loop iterates
the selected team count. The existing bot character settings are a keyed
list in AL's bot configuration, preserving one character prefab per faction.
Human loadouts keep the native manager's existing selection and request path.
VoroDeploy continues receiving opaque team keys and the selected entry's
physical spawn configuration. The fixed bot attributes and stock-faction
spawn mapping have been generalized together, with no new resource registry.

Prepare every entry using the configured definitions and that entry's own
population policy. A team absent from one match must be selectable in the next
without carrying the old match's ratios, bot state, scores, or callbacks.
Diagnostics report key/value team records rather than fixed US/USSR/FIA
columns. Validation helpers must be able to select their subjects from custom
keys too.

The cross-system acceptance cases, including a roster with no vanilla
competitors, are in
[team composition validation](../../../../TEAM_COMPOSITION_VALIDATION.md).

See [service setup](../../../SETUP.md) and [validation](validation.md).
