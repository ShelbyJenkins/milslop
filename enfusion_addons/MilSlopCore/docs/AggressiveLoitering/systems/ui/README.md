# Aggressive Loitering UI

Aggressive Loitering supplies match state through `AL_MatchHUDSource` to Core's
shared `MS_MatchHUD` presenter and `MS_MatchHUD.layout`. AL attaches
`MS_TeamScoreHUD` with `AL_TeamScoreHUDSource` for two through six ordered
team-score rows and leader borders. `AL_MatchHUDSource` resolves winner names
and supplies result captions; the shared presenter handles their animation.
`MS_WarmupHUDComponent` uses the same clock with `MS_WarmupHUDSource` and no
scoreboard during shared warm-up, when the AL-owned instance is stopped.

During joining and match handoffs, the loading screen covers the HUD and the
match intro plays above it. [Loading screen](lifecycle-splash/README.md)

## Ownership and resource map

| Item | Value |
| --- | --- |
| Layout | `UI/layouts/MS_MatchHUD.layout` |
| Resource GUID | `A17C9F0B2D4E6F81` |
| Root widget | `MS_MatchHUDRoot` (`FrameWidgetClass`) |
| Clock and result widget owner | `MS_MatchHUD` |
| Score cells and leader-border owner | `MS_TeamScoreHUD` |
| Replicated state and authored-layout owner | `AL_TeamScoreComponent` |
| Authored field | `m_rScoreHUDLayout` |
| Runtime z-order | `700` |
| Input behavior | Ignore cursor; no focus, buttons, or pointer input |

SaltLine continues to own automatic team assignment. Deploy, respawn,
inventory, quick-slot, and spectator surfaces remain base-game UI. RainbowVeil
owns its boundary and screen effects.

## Visual design

The card remains at the top center with a 14-unit top offset. Its width is
selected from the supplied scoreboard rows, with the replicated round count as
an early-snapshot fallback, and is then fixed for the entire heat:

```text
width = max(176, rendered scoreboard row count * 80 + 2)
```

The `176`-unit floor keeps the larger clock readable. Each team receives at
least an 80-unit cell: enough for six score digits plus horizontal padding. The
final two units are the one-unit left and right content inset. AL entries select
from the [supported roster](../../SETUP.md#saltline-team-selection). Cards for
two through six teams are `176`, `242`, `322`, `402`, and `482` units wide.
During `STARTING`, `LIVE`, and `COMPLETE`, the leader outline is two units
larger on every side, producing outer widths of `180`, `246`, `326`, `406`,
and `486` units. The presenter has a deliberate six-row ceiling and logs
`MS_UI event=hud_team_overflow` if a future producer violates it.

`ScoreRow` is a `HorizontalLayoutWidget`, Enfusion's flex-row equivalent. Six
generic cells are pre-authored as direct children with `LayoutSlot SizeMode
Fill`; the presenter shows only the occupied prefix. Three or more visible
cells receive exactly 80 units each, while the two-team timer floor gives each
cell 87 units. The presenter reapplies the one-unit bottom inset and the
current first/last outer-side insets whenever the row count changes, keeping
the square color panels beneath the rounded outline.

The phase geometry is:

| Element | Implementation |
| --- | --- |
| `PREPARING` | `242 x 27` in the current three-team mode; timer only, with no score row or leader outline |
| `STARTING` / `LIVE` / `COMPLETE` | `242 x 51` content card inside a `246 x 55` leader outline in the current three-team mode |
| Leader border | A transparent-center inner `outline_rounded_6px` plus the final-rendered outer outline; white for a tie, otherwise the unique leader's team color |
| Border extent | The outline is `2` units larger on every side than the content card; score backgrounds are inset `1` bottom unit, plus `1` outer-side unit on the first and last cards |
| Match timer row | `25` visible inner units; independent neutral black `rounded_6px` panel at `0.38` opacity extends six units beneath the scores |
| Warm-up timer | Independent timer-only overlay at `0.38` opacity with all four `rounded_6px` corners visible |
| Score row | `24` units; two to six equal, supplied-order cells (two through six active teams) |
| Timer type | `RobotoCondensed_Regular`, size `22`, white, with a one-unit black shadow offset by `2 2` |
| Score type | `RobotoCondensed_Regular`, size `18`, white |

Jost/Futura and per-glyph letter spacing are not available in the shipped font
resources, so Roboto Condensed is the closest built-in fallback. The timer's
black tint and text shadow remain neutral for every leader; only the
separate outline receives the team color. This prevents a red, blue, or green
leader from tinting the clock and keeps the white time text readable over both
bright and dark world imagery.

During shared `PREPARING`, Core presents the countdown; the score row and both leader outlines are hidden. A
dedicated `WarmupTimer` supplies the translucent backdrop, clock text, and all
four rounded corners. No `BlurWidget` is used because its edge feathering
introduced visible seams. During `STARTING`, `LIVE`, and `COMPLETE`, the separate match
backdrop extends six units beneath the later-drawn opaque score row. This hides
its lower radii without an internal gap, leaving only the match timer's top
corners rounded and a flush score-row join. All visible score backgrounds are
identical square `ImageWidget` rectangles with square internal joins. The leader
outline is declared after the content, grows one unit beyond it on every side,
and renders on top; its
stroke covers the outer square corner pixels and supplies the one rounded card
silhouette without per-team rounded textures or corner fillers. Its transparent
center prevents the leader color from tinting the timer backdrop.

The presenter tints every score background and the unique-leader outline from
the same Salt Line display color. The included Core teams author:

| Position | Team | Color |
| --- | --- | --- |
| Left | Team key `US` | `#1c406b` / RGBA `0.11, 0.25, 0.42, 1` |
| Center | Team key `USSR` | `#9e1a14` / RGBA `0.62, 0.10, 0.08, 1` |
| Right | Team key `FIA` | `#265c2b` / RGBA `0.15, 0.36, 0.17, 1` |

The cells show only integer aggregate scores and have room for at least six
digits without resizing. Team identity comes from supplied row order and
authored colors, matching the supplied mock. Score text never determines card
width.

## Widget contract

`MS_MatchHUD` requires these exact layout widget names:

```text
MatchCardSize
TimerBackdropSize
WarmupTimer
MatchTime
WarmupMatchTime
```

The optional `MS_TeamScoreHUD` additionally binds:

```text
LeaderBorderSize
LeaderBorderUnderlay
LeaderBorder
ScoreRow
TeamScoreCell0 ... TeamScoreCell5
TeamScoreBackground0 ... TeamScoreBackground5
TeamScore0 ... TeamScore5
```

Score widgets start hidden in the shared layout; attaching the scoreboard
enables them for gameplay. Warm-up needs none of their bindings or metadata.
Results use `MS_ScreenText` and its separate `MS_ScreenText.layout`, centered on a
dimmed, blurred panel during `COMPLETE`. Its authored pop grows the panel from
twice its resting size; the 60-point text keeps its size, since text in a
ScaleWidget never grows past its font size. A missing required card widget
logs `MS_UI event=hud_failed reason=missing_required_widget` and removes the
incomplete tree.

## Authoritative data flow

The HUD is a renderer, not a clock or scoring authority:

```text
server damage or lifecycle event
    -> one phase + timestamps + integer totals + frozen team mask + result transaction
    -> replicated state revision
    -> OnMatchStateReplicated
    -> phase geometry, score, leader outline, result, and timer refresh
```

All authoritative fields live in `AL_TeamScoreComponent`, with the replication
callback on the final revision property. The live deadline therefore publishes
its complete final scores, terminal phase, winner, and timestamp in one
snapshot. Late joiners reconstruct the same display without waiting for a new
damage event.

Authoritative team totals are replicated integers, and ordinary rendering uses
an integer `ToString()` result. The display boundary nevertheless validates its
input defensively. A fractional value logs an error with
`AL_UI event=score_display_input_rejected reason=fractional_input`, including
the team, source value, state revision, and safe text. It then displays the
nearest integer as a safe fallback. A decimal string is never sent to a score
widget, and the fallback must not be treated as permission for fractional
authoritative scoring.

## Match timer

The independent `MatchTime` and `WarmupMatchTime` widgets receive the same
formatted value from one synchronized clock calculation. Their display derives
from replicated absolute timestamps and
`ChimeraWorld.GetServerTimestamp()`; a client never advances the phase or
declares a result.

- `PREPARING` counts down in the borderless, timer-only view, then holds at zero
  while placement finishes.
- `STARTING` shows the full configured live duration without advancing; the
  score row is visible.
- `LIVE` counts down from the replicated deadline.
- `COMPLETE` counts negatively from the exact completion time while the final
  scores and result remain visible.

The [match lifecycle](../match/README.md) owns the authority transitions;
[server configuration](../../SERVER_CONFIG.md) owns timing settings and defaults.

The visual format follows the newer mock:

```text
HH:MM:SS:CC
```

`CC` is centiseconds despite the HTML's `MS` wording. Preparing and live
countdown values round up to the next displayed centisecond and clamp at zero
while awaiting an authoritative transition. Starting displays the replicated
round duration as a fixed value. Complete elapsed values round down and receive
a leading minus sign. The local text refresh runs at 20 Hz, so it does not add
replication traffic and may advance by several centiseconds per frame.

## Result presentation

On completion, a separate `ResultText` element shows the winning SaltLine
team's localized, player-facing `displayName` followed by `WINS`, or `DRAW`.
The current authored values therefore produce `US WINS`, `USSR WINS`, or
`FIA WINS`. SaltLine publishes its display revision as the completion marker
after the whole replicated snapshot and a separate stable revision for team
identity/presentation metadata. AL blocks server readiness until every
enabled scoring team has an authored, non-empty display name. Each client
acknowledges the complete metadata revision before its player can spawn; an
unacknowledged client remains bodyless without blocking ready players or the
match phase. Local HUD creation waits on that same snapshot. AL never
substitutes hardcoded team names or a `Team <ID>` presentation. If the required
metadata later becomes unavailable, the result remains hidden and emits one
diagnostic instead of presenting stale or invented metadata. The 20 Hz local
HUD refresh keeps a valid result visible
for the entire `COMPLETE` phase and drives its one-time two-second entrance pop.
It does not replace the negative timer. Combat may
continue during this wind-down, but post-completion health changes cannot alter
the displayed or authoritative totals. When the complete-phase duration
 expires, the same HUD tree returns to the positive preparing countdown with
all active scores reset to zero, the score row hidden, the outline hidden, and
the timer rounded on all four corners.

## Creation and cleanup

`OnGameModeStart` begins local creation on every peer:

1. Wait for a local player controller.
2. Obtain the `WorkspaceWidget`.
3. Instantiate the GUID-qualified layout.
4. Bind the required widgets and set z-order `700`.
5. Keep the root transparent until a valid authoritative snapshot and
   synchronized time source are available.
6. Apply the frozen heat width and the current phase's `27`- or `51`-unit
   geometry.
7. Reuse the same tree throughout preparing, starting, live, complete, death,
   respawn, and spectating.

`MS_MatchHUD` retries metadata, controller, and workspace acquisition every
250 ms for the normal 20-second startup window, then once per second. Failed
layout creation uses the bounded startup retry window; an empty layout disables
the HUD. A snapshot received before the synchronized clock is usable is
refreshed when that clock becomes available. Headless servers do not construct
the presenter. `OnGameEnd` stops it, cancelling startup and clock callbacks,
removing the widget tree, and clearing its references.

## Acceptance checklist

Runtime validation should cover:

- preparing shows one correctly sized neutral timer with rounded bottom corners,
  no score cells, and no leader outline;
- starting, live, and complete retain their heat width for every two-through-six
  row fixture, hide surplus slots, and preserve equal cell widths and edge insets;
- the current three-team mode uses a `242 x 51` content tree with three 80-unit
  cells beneath a `246 x 55` rounded outline;
- `STARTING` holds the full match time unchanged for its configured duration while
  showing zero scores;
- in `STARTING`, `LIVE`, and `COMPLETE`, every top-score tie uses a white outline;
- in `LIVE` and `COMPLETE`, each unique leader selects the exact same authored
  team color as its score background without changing the timer tint;
- the timer remains readable over bright and dark scenes;
- six-digit values fit inside every cell without resizing the card;
- no decimal score text is displayed, and injected fractional input produces
  the documented `ERROR` plus an integer fallback;
- all score cells have identical square widget bounds, every internal join is
  square, and the final-rendered outline covers the two outer bottom corners;
- the live/complete timer has only its top corners rounded, joins the score row
  without a gap, and the complete HUD has an aligned rounded outer border;
- preparing, starting, live, and complete reuse one widget tree and synchronized timer;
- time-limit completion establishes the correct negative-clock origin and
  frozen result;
- an existing client and late joiner show identical state;
- death, respawn, and spectating do not reset or duplicate the HUD; and
- common aspect ratios and platform safe areas keep the compact card legible.

## AL-OBS-HUD-STARTUP

Host and joining client each show one HUD. Verify that a joining client sees
the current phase immediately and that its HUD follows PREPARING, LIVE, and
COMPLETE through arena rotation.

Run it with a nonzero STARTING duration, so the frozen
countdown is covered: `STARTING` must show the full match card with its clock
held. A clean log establishes the presenter's handling of late replicated state
and nothing about layout, timer correctness, result animation, or camera and
input behavior; a reviewer watches those.

## Source references

- [HUD layout](../../../../addon/UI/layouts/MS_MatchHUD.layout)
- [Layout resource metadata](../../../../addon/UI/layouts/MS_MatchHUD.layout.meta)
- [HUD presenter](../../../../addon/Scripts/Game/Deployment/MS_MatchHUD.c)
- [Replicated scoring/lifecycle owner](../../../../addon/Scripts/Game/Modes/AggressiveLoitering/AL_TeamScoreComponent.c)
- [Damage scoring](../scoring/README.md)
- [Match lifecycle](../match/README.md)
