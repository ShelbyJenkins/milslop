# Aggressive Loitering Implementation

AL owns combat rules, scoring, bot population, respawn policy, results and its
HUD. Core owns arenas, matchup compilation, shared warm-up, team assignment,
body deployment and transition presentation. Everon composes both in
`GameMode_MilSlop_EveronModes.et`, inheriting `GameMode_MilSlop_Session.et`.

The host runs shared warm-up and waits for authority/client disposal before
invoking `MS_AggressiveLoiteringModeModule.BeginPrepare` in Core. That adapter
activates AL services and supplies the match context. After arena construction,
`BeginStart` performs combat placement and the AL start delay. AL's bot provider
is attached to shared deployment and optional identity presentation only for
its gameplay lifetime. The score HUD follows the AL snapshot's initialized
state; the Core countdown has an independent lifetime.

`AL_MatchupEntity` extends the neutral matchup type. The shared compiler
resolves team and arena authoring;
AL validates its own combat loadouts and bot resources on activation.

Each match creates an `AL_Ruleset`: timed team deathmatch, or the rules of a
mode that hosts its teams on the match controller. TTDM owns
damage awards, elimination bonuses, timeout results, human spawn admission,
and bot admission/refill decisions. The runtime retains subscriptions, score
transactions, replicated state, and population mechanics. Core's
`MS_DeploymentPolicy` exposes only human admission; shared deployment checks
it before submitting, materializing, and possessing a gameplay body. Warm-up
uses host-owned admission without constructing an AL ruleset.

Matchup children may carry `AL_MatchModifierComponent` implementations. Their
authoring is validated during compilation, and each active match builds fresh
runtime instances. The host live poll collects their extra score awards before
asking the ruleset for a result. Teardown releases them with the ruleset.
`AL_ScoreZone.et` supplies the optional polygon occupancy modifier.

## Lifecycle and result boundary

Core is the outer lifecycle authority. AL has no automatic next-match call or
playlist cursor. It returns an AL-owned result that the Core adapter converts
to `MS_MatchResult`; Core controls the result interval and teardown deadline.
Core host state is authority-only. AL owns the replicated snapshot consumed by
its clients.

The [match lifecycle](systems/match/README.md) describes AL phase behavior,
winner selection, and cleanup. The [scoring service](systems/scoring/README.md)
owns damage attribution. Keep those rules in their owners instead of copying
them into this architecture overview.

## Configuration ownership

The [server configuration guide](SERVER_CONFIG.md) owns the schema, defaults,
and override precedence. Runtime configuration controls match timings and bot
service policy. Team participation, ratios, and bot targets belong to each
authored matchup; they cannot be overridden by the profile JSON.

The world assembly and Core host own arena selection, playlist order, result
duration, and native garbage lifetimes.

## Runtime code boundaries

- [AL_MatchController](../../addon/Scripts/Game/Modes/AggressiveLoitering/AL_MatchController.c) owns AL preparation,
  deployment, countdowns, completion, and teardown. The scenario adapter calls
  this authority-only controller; it coordinates the existing population,
  deployment, scoring, and diagnostic services.
- [AL_TeamScoreComponent](../../addon/Scripts/Game/Modes/AggressiveLoitering/AL_TeamScoreComponent.c) owns the
  replicated match snapshot, damage and modifier score transactions, and HUD.
  It creates the controller on authority and forwards game start/end callbacks.
  The controller changes the snapshot through explicit scoring-service methods;
  the score component does not advance phases or manage deployment.
- [AL_TeamScorePolicy](../../addon/Scripts/Game/Modes/AggressiveLoitering/AL_TeamScorePolicy.c) supplies roster
  validation and TTDM's health-loss arithmetic and timeout tie resolution.
  Scoring computes each hit without allocating a result object.
- [AL_MatchLifecycleDiagnostics](../../addon/Scripts/Game/Modes/AggressiveLoitering/AL_MatchLifecycleDiagnostics.c)
  owns the opt-in lifecycle checkpoints, damage probe callback, and validation
  counters. It reads the score component's public state and receives transition
  details at each checkpoint. Host teardown cancels its pending probe while
  retaining results across heats; game end stops and releases the helper.
- [AL_DamageScoreSubject](../../addon/Scripts/Game/Modes/AggressiveLoitering/AL_DamageScoreSubject.c) owns each
  actor's health subscriptions and deferred baseline updates. Stopping it
  removes both the subscriptions and its pending callback.
- [MS_MatchHUD](../../addon/Scripts/Game/Deployment/MS_MatchHUD.c)
  owns the shared clock and result widgets, startup
  retries, and the local clock callback. `AL_MatchHUDSource` supplies timing and
  resolves AL winner captions. The optional `MS_TeamScoreHUD` owns score cells
  and leader borders, reading `AL_TeamScoreHUDSource`. Dedicated servers do not
  construct these presenters; game end stops them before the owner releases them.

The HUD layout and test lifecycle preset remain authored on the score
component with their existing properties and resource GUIDs. Replicated
properties, their ordering, and the final snapshot callback stay on that
component. Normal matches do not construct the lifecycle diagnostics helper;
`-alValidateMatchLifecycle` enables it. The score mutation boundary retains
its small `-alValidateFractionalScoreInput` self-check.

## Reusable-system boundary

Aggressive Loitering neither configures nor calls OnePointZeroOne. Server-level
player identity belongs to the concrete Mil Slop composition so it survives
mode teardown and applies consistently to every mode hosted by that process.
AL publishes neutral bot actor lifecycle events only. The concrete Mil Slop
adapter can use SaltLine logical bot keys to apply default OPZO profiles; AL
does not know whether that optional cosmetic consumer exists.

RainbowVeil now exposes `RV_PlayZoneSelectionComponent`, which applies and
replicates an externally selected stable ID. It does not rotate IDs or know
about matches. VoroDeploy publishes generic arena and team-area routing.
SaltLine publishes generic roster state. None of those systems depends on
Mil Slop or Aggressive Loitering.

Mode-specific adapters stay in Core when they translate AL state
into a generic request. Everon-specific IDs, entities, and routing stay in the
world assembly.

## Validation ownership

The [project queue](PROJECT.md) owns remaining integration work. The checks
themselves belong to the owning [match](systems/match/VALIDATION.md),
[population](systems/ai/bot-population/VALIDATION.md), and
[UI](systems/ui/README.md#al-obs-hud-startup) pages.
