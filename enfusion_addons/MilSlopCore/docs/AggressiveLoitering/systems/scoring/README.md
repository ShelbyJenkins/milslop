# Team scoring

`AL_TeamScoreComponent` observes applied health changes and asks the active
`AL_Ruleset` for damage and final-hit awards. TTDM rounds each accepted
normalized damage event up to an integer. Damage and modifier awards share
one authoritative match snapshot and the existing HUD.

## Polygon occupancy modifier

Drag `Prefabs/Authoring/AL_ScoreZone.et` beneath an `AL_MatchupEntity` in
Workbench. Draw at least three points and keep **Is Closed** checked. A group
between the matchup and the polygon is allowed. The polygon's **AL Modifier**
component exposes:

- **Enabled**: activate this modifier for that matchup.
- **Scoring Mode**: **Per Member** (default) multiplies the rate by eligible
  occupants; **Per Team** awards the rate once per occupied eligible team.
- **Points Per Second**: an integer from 1 to 1000.
- **Count Humans** and **Count Bots**: independently select who earns points
  and contests the zone. At least one must be checked when enabled.
- **Contest Policy**: **Each Team Scores**, or **Uncontested Only**. The latter
  awards nothing when eligible members of more than one team occupy the zone.

At a rate of 2, three eligible teammates earn 6 team points per tick in
**Per Member** mode, or 2 in **Per Team** mode. An empty team earns nothing.
Both modes respect the same participant and contest settings.
Counts include living characters, including unconscious
characters, belonging to the current human roster or AL-managed bot population.
Each tick reads their current bodies and positions directly, independently of
damage tracking. A player-controlled bot counts once, as a human.
Dead bodies, unassigned actors, and disabled participant types do not count.
Membership uses the character origin in the polygon's horizontal footprint;
height and stance do not change it.

**AL Score Zone Smoke** marks the same outline during the owning matchup's
live phase. Turn off **Smoke Enabled** on a polygon to keep scoring without
the marker. Select the polygon to preview the sources. **Start Time** and
**Stop Time** count from LIVE. Stop Time `0` keeps emitting until the round ends.

Ticks begin one second after LIVE starts and stop with the match. They do not
run during warm-up, starting, or results. A stalled server samples once when it
resumes, without paying for missed occupancy observations. Multiple polygons
add their awards, including overlaps. Simultaneous team awards share one
attainment order: a tie at the same earliest attainment is a draw rather than
being decided by team iteration order. Ordinary TTDM damage tie-breaking is
unchanged. Scores replicate through the normal HUD, including to late joiners.

Invalid enabled settings or geometry reject matchup compilation. Disabled
polygons are ignored. Runtime geometry is snapshotted for each active match,
including its parent transforms, and discarded at teardown.

## Live validation

Use an authored AL matchup with the modifier and a connected client. With a
rate of 2 in Per Member mode, observe two teammates entering and leaving: the
team gains 4 points per observed second while both are inside, then 2 while
one remains. In Per Team mode, verify 2 points with either one or two members
inside, and zero after the last member leaves. Check
each humans/bots checkbox and both contest policies with a second team present.
Observe that death stops the actor's contribution, late joiners see the same
score, overlapping polygons add, and warm-up/results award nothing. Repeat the
match and confirm no score or occupancy carries over. With the modifier
disabled, verify ordinary TTDM damage scores, timeout results, and respawns.

The scoring rule is literal: removing health from an enemy awards
proportional points. Healing restores health normally but neither awards nor
removes points. If damage later removes that restored health, it can score
again. There is no per-life point budget and no special healing ledger.

A valid enemy final hit also awards a small, separate elimination bonus. Match
duration and winner selection belong to the implemented
[match lifecycle](../match/README.md), not to the scoring calculation.

## Damage points

Normalize every scoring health change to a 100-point full-health pool so humans
and bots have the same scoring value regardless of their native maximum health.
The observed health values and normalized intermediate remain floats, but the
accepted damage award is rounded up before it reaches a team score:

```text
raw damage points =
    effective health removed / maximum health x 100

damage points = ceil(raw damage points)
```

Examples of the event boundary are:

| Raw normalized damage | Integer damage points |
| ---: | ---: |
| `24.3312` | `25` |
| `33.9207` | `34` |
| `36.8313` | `37` |

Ceiling happens once for every accepted damage event, before any elimination
bonus.

For example:

```text
Enemy starts at 100% health.
US removes 60% health.       US earns 60 damage points.
Enemy heals back to 90%.     Nobody earns points.
USSR removes 90% and kills.  USSR earns 90 damage points plus the kill bonus.
```

That life generates more than 100 damage points because healing created real
health that an enemy later removed. This is expected. Each team receives
credit for the effective enemy health loss it caused.

## Effective health removed

Score the actual health change applied by a damage event:

```text
effective health removed =
    health before damage - health after damage
```

Clamp effective health removed to the interval from zero through the victim's
pre-damage health. This naturally excludes overkill:

```text
Victim has 8% health.
A shot nominally deals 40%.
Only 8 damage points are awarded.
```

Blocked, resisted, absorbed, or otherwise unapplied damage awards nothing
because it does not reduce health. Healing is not negative damage: it changes
the health available for later damage but never changes an existing score.

## Integer event awards

Damage points, the elimination bonus, the complete event award, and replicated
team totals are all integers. Every positive accepted normalized event is
ceiled independently. For example, three accepted events worth `0.2` raw
points each award `1 + 1 + 1 = 3`, not a retained fractional total of `0.6`.

The score mutation boundary remains deliberately defensive: if a future caller
supplies a fractional award, it logs
`AL_SCORE event=input_rejected reason=fractional_score_input` at error level and
rejects the transaction before changing a total, attainment marker, revision,
or result. The HUD formatter has the same defense. A fractional formatter input
logs `AL_UI event=score_display_input_rejected` at error level and emits safe
rounded integer text; it never renders a decimal score.

## Elimination bonus

The final valid enemy hit adds a separate elimination bonus after its damage
points. The authored default is:

```text
default elimination bonus = 25 points
```

Under that default, an enemy eliminated from full health without
healing is worth:

```text
100 damage points
 25 default elimination bonus
---
125 total points
```

The bonus makes finishing an opponent meaningful while leaving most credit
with the attackers who removed health. It is awarded once, to the valid enemy
source of the final hit. A kill without a valid enemy final-hit source receives
no bonus. For example, a final hit with `33.9207` raw damage points contributes
`34 + 25 = 59` points under the default bonus.

## Integer totals and match comparisons

Scores accumulate for the entire live phase; there is no score threshold that
ends the match. Live leader and time-limit winner/tie comparisons all use the
same replicated integer totals shown on the HUD, so there is no hidden
fractional total that can disagree with the display.

At timeout, an exact nonzero tie means two or more teams have the same highest
integer total. The existing attainment-order rule selects the team that reached
that exact total first. All-zero totals remain a draw for any supported team count.

## Eligibility and attribution

Both the attacker and victim must resolve to supported SaltLine teams, and the
team keys must differ. Humans resolve through their SaltLine player assignment;
managed bots resolve through their `AL_BotPopulationComponent` logical slot.
Faction prefabs, faction keys, loadouts, body appearances, and internal
bot-array indices are not scoring identities.

For the first implementation:

| Source or event | Score result |
| --- | --- |
| Enemy health actually removed | Normalized damage points, ceiled for that event |
| Valid enemy final hit | Damage points plus one elimination bonus |
| Healing | No points and no score reduction |
| Enemy damage against restored health | Newly normalized and ceiled damage points |
| Friendly damage | No points |
| Self-damage | No points |
| Unattributed environmental damage | No points |
| RainbowVeil damage | No points |
| Overkill or unapplied damage | No points for the unapplied amount |

RainbowVeil remains ineligible even if another system could associate a recent
attacker with the victim. The scoring event itself must have a valid, direct
enemy source. There are no assists, personal scores, penalties, recent-attacker
fallbacks, per-life caps, or healing deductions.

## Authoritative flow

The server should process a health-loss event in this order:

1. Accept events only while the match lifecycle is live and before its deadline.
2. Capture the victim's health immediately before and after the applied event.
3. Reject healing, zero loss, and ineligible damage sources.
4. Resolve attacker and victim to supported SaltLine teams and require them to
   be enemies.
5. Normalize the effective health removed and ceil it to integer damage points.
6. If the event is the valid final hit, add the configured integer elimination
   bonus exactly once.
7. Require the complete award to be an integer and reject any fractional score
   mutation input before changing authoritative state.
8. Replicate the revised integer totals and update the HUD.

Damage credit must be committed from the applied before/after health change,
not the weapon's nominal damage. Final-hit deduplication must prevent repeated
death notifications from awarding the elimination bonus more than once.

## State and configuration

The scoring component remains server authoritative and exposes read-only totals
to clients and other game systems. Its state is:

- one integer accumulated total for each of US, USSR, and FIA;
- an initialized flag and replicated revision;
- one authority-side tracker per controllable, caching the default health hit
  zone's applied health before each ordinary damage callback; and
- final-hit deduplication for each victim life.

The elimination bonus is tunable rather than a permanent rule constant: it is
authored on each Aggressive Loitering matchup (or overridden by the
server-profile JSON) and applied through the resolved server configuration.
The time limit is a separate match setting with the same ownership.

## Acceptance cases

The implementation is ready for runtime acceptance when it demonstrates:

- equal normalized points for equal percentage loss on actors with different
  native maximum-health values;
- partial damage credit based on the observed health delta;
- no points for the unapplied part of overkill, blocked damage, healing,
  friendly fire, self-damage, unattributed environmental damage, or
  RainbowVeil damage;
- new damage credit after healing restores health;
- per-event ceiling, including `24.3312 -> 25`, `33.9207 -> 34`, and
  `36.8313 -> 37`;
- integer-only damage points, bonuses, awards, replicated totals, timeout
  comparisons, and HUD text;
- error-level rejection of fractional score mutation inputs without any state
  mutation, plus safe integer HUD fallback text for fractional formatter input;
- exactly one default elimination bonus for a valid enemy final hit;
- correct human-versus-human, human-versus-bot, bot-versus-human, and
  bot-versus-bot attribution;
- identical replicated totals for existing and late-joining clients; and
- score updates stopping as soon as the match leaves its live state.

The [scoring validation](validation.md) contains the damage, lifecycle, HUD,
and replication matrix for runtime acceptance.

## Implementation references

The implementation is in
[`AL_TeamScoreComponent.c`](../../../../addon/Scripts/Game/Modes/AggressiveLoitering/AL_TeamScoreComponent.c),
with managed-bot team resolution in
[`AL_BotPopulationComponent.c`](../../../../addon/Scripts/Game/Modes/AggressiveLoitering/AL_BotPopulationComponent.c).
The component and empty vanilla scoring-action array are authored in
[`GameMode_MilSlop_EveronModes.et`](../../../../../MilSlopEveron/addon/Prefabs/GameModes/GameMode_MilSlop_EveronModes.et),
and the existing display is
[`MS_MatchHUD.layout`](../../../../addon/UI/layouts/MS_MatchHUD.layout).
