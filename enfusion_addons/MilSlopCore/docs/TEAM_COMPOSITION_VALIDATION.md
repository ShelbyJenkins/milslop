# Team composition validation

Cross-system acceptance of
[registered teams and match composition](systems/salt-line/TEAM_REGISTRATION.md)
through the existing Core and SaltLine paths, the native loadout path, and AL's
generalized backend. Current loadout, bot, and scoring behavior must be
preserved. Compilation and static checks cannot establish any case here; a
local development session cannot establish replication.

Use unpublished TestContent compositions while developing. See the
[repository validation rule](../../../../docs/development/validation.md).

Two failure modes found while building this: a missing bot mapping and an
inherited stock-affiliated random loadout variant both rejected preparation
before play. The second exposed a real native random-variant path, which now
gets deterministic preflight.
A teardown once crashed inside native `AddBloodToClothes` and has not
reproduced — watch for it in a long soak.

## Required composition

Configure six test factions with distinct custom keys. Register none of US,
USSR, or FIA as native factions or playable teams. The base game may remain an
asset dependency; reusing its equipment does not make a stock faction a
participant. At least two custom factions should reuse the same source
equipment family while their characters and loadouts have distinct native
affiliations. Give the teams distinguishable display metadata and valid human
loadouts; provide bot characters for the teams with bot population enabled.

Host the real Mil Slop lifecycle and AL backend with two connected clients, and
use an additional connection or reconnect for late-join checks. Observe both
the game and authoritative diagnostics. Supply human loadouts through ordinary
native manager entries and bot characters through AL's keyed configuration.

## MS-TC-001: entirely custom roster

Four custom factions support human assignment, native
affiliation, loadout selection, respawn, bot fill, enemy damage scoring, and
results with no stock factions registered.

Host the custom composition, join on separate teams, inspect the
registered keys and actual controlled/bot faction keys, respawn, and complete
a scored match. Observe bots from all four teams engaging opponents and both
clients seeing the matching totals and faction presentation. Check actual
loadout affiliation as well as its equipment appearance.

## MS-TC-002: configured teams and active teams

Six configured definitions can supply different
two-through-six-team AL matches. An unselected team consumes no active score or
population slot. The existing six-definition SaltLine limit is preserved.

In the same hosted scenario, select and play each AL count from two
through six while inspecting the six configured definitions and selected keys.
Observe only the selected teams in assignment, population, and HUD output.
Attempt one- and seven-team AL candidates and observe rejection before play, with a
team-count error and no fallback to stock teams.

## MS-TC-003: remove, add, reorder, and restore

Each match uses its selected team set and population policy,
regardless of the prior match or the native manager's order. A removed
participant remains available in the configured definitions.

Label the six definitions A through F for the procedure. Run
`[A,B,C,D] -> [E,B] -> [F,E,D,C,B,A] -> [D,C,B,A]` without restarting the
scenario. Score before each transition and use different population ratios
on the entries that repeat B. Observe correct new slot/key pairs, zeroed
scores, entry-specific population, and the restored factions in the final
match. Repeat with a different authored native-manager order.

## MS-TC-004: generation isolation and reconnect

Reconnect restores a reserved team only in its original
locked match. Swapping teams preserves player identity while removing old
assignments, reservations, actors, and pending physical work.

Disconnect and reconnect a client during a scored match and observe
its original team restoration. Disconnect again, advance to an entry that
omits that team, and reconnect. Observe the same resolved player identity and
a valid new assignment. Hold a bot refill/spawn callback across the boundary;
when released, it must create no actor and mutate no score or population in
the new generation. Inspect the existing logical-slot and actor-presence
notifications, including absence of actors and pending work for inactive teams.

## MS-TC-005: faction relationships

Native faction authoring preserves AL's current behavior:
selected factions are friendly to themselves and hostile to each other,
including factions sharing source assets.

Observe every selected faction pair in both directions through
native relationship queries and live AI engagement. Damage a teammate and an
opponent to check the existing scoring behavior. Repeat after changing the
selected team subset. This checks correct faction content and affiliation;
it does not require a new relationship override service.

## MS-TC-006: complete client snapshots and score presentation

Existing and late-joining clients see the selected keys,
scores, names, and colors from one matching configuration. A slot reused for a
new faction never displays its previous occupant's score or winning outline.

Join a client after scoring has begun and another during a roster
transition. Observe HUD updates on both clients while the count shrinks and
grows. Exercise all-zero draws and nonzero ties involving later slots, and
advance scores to 99999. Verify identical results and the same resolved color
on the leader outline and corresponding cell. Where possible delay metadata
relative to scores to observe the incomplete-state handling.

The existing
[HUD fitment world](../../MilSlopEveron/TestContent/Worlds/Testing/MS_ScoreHUDFitValidation/README.md)
can support layout review, but its synthetic rows do not establish backend
registration, scoring, or replication behavior.

## MS-TC-007: invalid content and request rejection

Invalid team or spawn data produces a precise failure before
play. Client requests cannot extend the active team set. A bot character is
only required for a participating team configured to have bots.

Try duplicate keys, an unconfigured selected key, no native loadout
matching the selected faction, a missing or duplicate required bot-character
mapping, an unresolved bot prefab, and a loadout/character with the wrong
faction. Observe the failed key and requirement, no partial activation, and no
vanilla substitute. Repeat the missing-bot case for a team with no configured
bots and observe normal human play.
Request an inactive or unknown team from a client and observe rejection with
unchanged assignment. Observe the next playlist entry's configuration
activating at the existing match boundary.

## MS-TC-008: composition restart and compatibility

Existing loadout selection, fixed bot characters, population,
and scoring remain unchanged for the stock factions. New factions use the same
native authoring paths. Missing dependencies are detected before play.

Run the existing two- and three-stock-faction entries. Observe a
valid assigned human loadout being retained and the existing random faction
loadout path when a new choice is required. Check that the keyed bot settings
produce the same stock character prefabs, fill/refill behavior, and scoring.
On a separate launch, use only custom faction and native loadout definitions.
Remove one selected definition or its addon from the next composition and
observe the unresolved reference before play. Correct it and play again.

