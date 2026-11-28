# Registered teams and match composition

This page owns the integration contract for additional and replacement factions while
preserving current gameplay. SaltLine's service contract remains in
[Team selection](TEAM_SELECTION.md).

Use the existing Core team prefabs, native faction manager, and SaltLine
configuration path. US, USSR, and FIA remain optional content definitions.
AL accepts two through six participating faction keys. This work
does not introduce a generic resource registry, player loadout profiles, bot
role selection, or a new faction-relationship service.

## Available teams and participation

Core's existing Teams configurator supplies the world's available team
definitions. Each definition has a unique native faction key and presentation
metadata. SaltLine already treats those keys as opaque and returns runtime
copies of the configured definitions.

The existing playlist selects participating teams and supplies their ratios,
capacities, and bot counts. A team omitted from one match must remain
available to later entries. On each prepare, overwrite every participating
team's population policy from the selected entry and disable the remaining
definitions; do not inherit the previous match's policy accidentally.

Retain SaltLine's current limit of six configured definitions, including
disabled entries. AL expands to two through six participating teams drawn
from that configuration. A larger world catalog can be considered when it is
needed; it is not required to add a fourth faction or replace the stock set.

## Keys and slots

Keep the existing convention: a Mil Slop team key is its linked native
`FactionKey`. SaltLine treats that value as opaque. Name, color, native
faction index, and source equipment family are not team identities.

Each match has dense score slots in its selected team order. A slot identifies
a position in that match only. Scores and actor callbacks must be checked
against the owning match generation and team key, including when the next
match reuses the slot. Renaming or recoloring a team does not change its key.
A different faction uses its own key.

## Existing resource paths

The native faction reference stays on the reusable Core team prefab. SaltLine
continues supplying team keys and existing display metadata. No additional
SaltLine resource fields or named binding roles are required for this change.

Human spawning keeps the native loadout-manager behavior: retain a valid
assigned loadout or request a random eligible loadout for the assigned faction.
A new faction needs matching entries in that existing manager. It does not
need a new loadout profile type or a change to player loadout selection.

AL keeps bot character selection in its existing bot resource configuration,
keyed by faction. Do not add bot roles, equipment selection, or another
population policy.

[Core's faction integration](../../TEAMS_AND_FACTIONS.md#resource-integration)
owns the required native authoring. Native catalogs and current faction
relationships remain on their existing paths. Missing required faction or
spawn data must produce an explicit error rather than a stock-faction fallback.

## Configuration and swaps

Reuse `ConfigureTeams` and the existing host boundary that activates queued
configuration and resets assignments. Validate selected keys, team count,
population values, native affiliation, and the loadout/bot data needed for the
current behavior before play. Membership and order stay fixed during a match.
A successful queue operation does not mean the new team set is already active.

Client assignment requests remain limited to active teams. Switching among
configured factions follows the existing between-match lifecycle. Installing
or removing an addon changes the server/client composition and requires loading
that composition again. This work adds no live administration or hot-loading API.

Preserve the current teardown, reconnect, and logical bot-slot semantics.
Retiring matches cancel spawn/refill work and subscriptions; callbacks from a
retired generation cannot affect the next match. Player identity survives,
while active assignments and reconnect reservations reset at the match
boundary. Reconnect within a locked match still restores the reserved team.
Historical alternation and rejoin restoration cannot select a team absent from
the current roster.

Logical bot identity stays tied to its team key and bot slot, not to a HUD
slot. Preserve existing slot retirement and actor-absence notifications.
Inactive teams have no living managed bots or pending physical work, and
reenabling a team must use the new entry's policy.

## Scores and presentation

AL replicates its ordered active team keys and generic score slots as part of
its existing match snapshot and revision. Clients resolve display information
from SaltLine by key, never by matching array indices. Reuse the existing
metadata-readiness checks so a score cannot be shown under an unrelated
faction's name or color. SaltLine's display revision and AL's score revision
are independent; they are not compared as if they were the same counter.

Late joiners receive the current authoritative match snapshot. Cleared score
slots carry no previous key, score, winner, or color. Keep the already
implemented two-through-six-cell layout and shared team colors.

## Implementation and acceptance

AL now uses keyed score and bot records, six generic replicated score slots,
and the playlist's selected order. The stock-key allowlist and three-team
loops are removed. The stock bot prefab references moved unchanged to
`m_aTeamCharacters` on the existing game-mode prefab. No SaltLine runtime API
or loadout-selection feature was added.

The cross-system acceptance procedure is owned by
[Mil Slop team composition validation](../../TEAM_COMPOSITION_VALIDATION.md).
It covers the existing stock content and custom factions with none of US,
USSR, or FIA registered, including changed participants between matches.
