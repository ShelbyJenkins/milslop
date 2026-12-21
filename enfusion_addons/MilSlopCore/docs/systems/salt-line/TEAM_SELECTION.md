# Team Selection

Salt Line provides generic, server-authoritative team assignment. It supports
balanced automatic assignment and fail-closed geographic assignment.
Consumer-specific policies and hybrid selection remain planned extensions.

This page owns both the behavioral contract and the deterministic arithmetic.
The same inputs, including an optional recorded randomization seed, produce the
same result on every run. Salt Line never uses randomness that cannot be
replayed from roster diagnostics.

## Vocabulary and ownership

- A **team** is an opaque non-empty string key supplied by the consumer. Its optional
  name is log and diagnostic metadata only.
- A **connector** is server-owned state for one human team-assignment
  participant and one engine connection generation. It carries eligibility,
  SaltLine-resolved identity metadata, and geographic samples.
- A **bot slot** is a separate server-owned logical participant with a stable
  key, permanent opaque team key, desired activation state, and consumer-
  reported actor presence. It is never an engine player connection.
- A **roster** maps participant IDs to opaque team keys and includes targets
  and diagnostics.
- **Match history** is bounded, server-owned, in-memory assignment state keyed
  by a trusted stable identity string.
- The **consumer** owns factions, sides, loadouts, spawning, objectives, and
  physical player or bot entry. SaltLine owns connected-player identity
  resolution; consumers treat the emitted identity as opaque.

All mutation is authoritative. A client cannot set a team. The included
selector sends an exact-assignment request, which only server code accepts or
rejects.

## Team and connector state

### Team configuration

The service accepts one through six configured teams by default, including
disabled definitions, with at least one enabled team. Each enabled team has:

- a unique non-empty `teamKey`;
- an optional diagnostic `name`;
- a positive ratio;
- a soft limit and hard limit satisfying `0 <= softLimit <= hardLimit`; and
- a declaration index derived from authored team order.

The component may lower the maximum configured-team count. Team keys remain
opaque regardless of the number of teams. The
[additional-faction plan](TEAM_REGISTRATION.md) retains this limit and the
existing configuration API while removing stock-key assumptions in consumers.

Configuration may come from SaltLine's built-in US/USSR/FIA preset, an authored
component array, or a complete startup document. The
[runtime config declaration](../../../addon/Scripts/Game/SaltLine/SL_RuntimeConfig.c) owns the JSON
schema, and the [team definitions](../../../addon/Scripts/Game/SaltLine/SL_TeamDefinition.c) own
the preset values. Faction-backed teams use native faction keys such as `US`,
`USSR`, and `FIA`. A valid startup document atomically replaces the selected
preset or authored configuration. Live administrator configuration is not
supported. [Setup](SETUP.md#configuration) owns the authoring and activation order.

### Display metadata and UI read model

The optional UI integration adds these fields to every team definition:

- `displayName`: localization-capable player-facing name;
- `tagline`: localization-capable one-sentence description;
- `displayColor`: packed ARGB value used by JSON and runtime code;
- `authoredDisplayColor`: prefab color-picker value; a non-transparent value
  overrides `displayColor` when the runtime copy is built; and
- `colorName`: plain-English color description for accessibility and logs;
- `logoFavicon`: optional compact imported `.edds` texture;
- `logoImage`: optional full imported `.edds` logo texture;
- `logoAltText`: localization-capable accessible logo description; and
- `selectionSmokeEffect`: optional consumer-facing particle resource for a
  spatial team-selection marker.

The included selector colors the logo placeholder with `displayColor` when no
texture is configured or the configured texture cannot be loaded.

The existing `name` remains diagnostic metadata. Display fields never enter
selection arithmetic, identity, capacity, faction mapping, or authority
decisions. Color is not a team identity. The included selector treats it as a
decorative accent and identifies the team through `displayName`; custom
accessible screens may also expose `colorName`.

Clients read fresh `SL_TeamDisplayInfo` copies from `GetTeamDisplayInfo()`.
The replicated model contains only display-safe values, including logo and
selection-smoke fields, population counts, `selectable`, and
`unavailableReason`; it does not expose mutable team definitions, connectors,
or roster state. `TryGetTeamDisplayColor` and
`TryGetTeamSelectionSmokeEffect` provide narrow marker-presentation queries.
Missing metadata falls back to `Team <key>`, gray, and `unspecified`; a smoke
effect remains optional and none of these fields changes assignment validity.
See [Customizing the team-selection UI](UI_CUSTOMIZATION.md).

`IsTeamDisplayStateReady` distinguishes a complete replicated snapshot from
startup defaults. Metadata has a separate revision from population and
availability, so changing counts does not invalidate metadata-dependent
gameplay. The owning client acknowledges that revision through its affiliation
component; authority derives player identity from ownership and exposes
`IsPlayerTeamDisplayMetadataReady`. A consumer can hold only that unready
player in pre-spawn state. Required display fields remain consumer policy;
generic fallbacks do not satisfy AL's required authored team names.

The read model uses these definitions consistently:

- humans are connected players currently committed in the assignment map.
  Disconnected rejoin reservations consume capacity without adding to this count.
- bots are physical actors currently reported present by the consumer.
- total is displayed humans plus displayed bots.
- maximum is the team's human seat limit (`hardLimit`).

Availability for a new human is based on assigned humans plus active rejoin
reservations being below `hardLimit`. It is not calculated as
`totalPlayerCount < maxPlayerCount`: replacement bots yield their logical
slots to humans. A living replacement bot waiting to retire may therefore make
the displayed total exceed maximum without invalidating a human request.

### Connector state

An authoritative player connection registers a connector. A consumer may
also register or unregister one explicitly.

Each connector carries a transient player ID, connection generation, identity
revision and scope, eligibility, optional player
name, resolved identity, current assignment, latest position, lock position,
and bounded position samples.
Automatic assignment stores position samples but does not use them.
Geographic assignment requires a server-owned sample for every eligible
connector and captures the latest sample as its immutable lock position.

SaltLine resolves `SCR_PlayerIdentityUtils.GetPlayerIdentityId(playerId)` on
the authoritative server and retries during a bounded asynchronous window.
It normalizes valid UUIDs to lowercase and classifies them as:

- `UNRESOLVED` before a usable value exists;
- `LOCAL_SESSION` for the `00bbbddd-*` placeholder family. Workbench and listen
  servers supply one. When a dedicated server's window ends without an identity,
  SaltLine issues one that lasts for that connection; or
- `BACKEND_GAME_IDENTITY` for any other usable Game Identity UUID.

The same non-empty identity cannot be bound to two live connectors.
`SetConnectorIdentity` remains a trusted integration/test seam and enforces
the same normalization, duplicate, and transition rules as automatic
resolution. Initial unresolved-to-local or unresolved-to-backend binding is
allowed. The only later transition is local-to-backend; local-to-different-
local, backend-to-different-backend, and backend-to-local are rejected.
Identity and name metadata never affect ordinary ratio calculation.

Every registration receives a monotonically increasing connection generation,
and every accepted identity commit increments its revision. Registration,
identity-change, and unregistration invokers carry that ordering metadata so a
consumer can reject delayed callbacks after disconnect or numeric `playerId`
reuse. `TryGetConnectorIdentity` exposes an order-consistent snapshot.

Marking a connector ineligible removes it from batch eligibility and clears
its assignment. An incremental request for that connector returns an
`"ineligible"` unassigned result.

### Authoritative UI assignments

The default and custom assignment UI sends only an opaque team key and a
monotonic request ID through the requesting player's own
`SCR_PlayerFactionAffiliationComponent`. Authority derives player ID from RPC
ownership, validates the selection window, connector, rate limit, and live
reserved human capacity, and commits a non-empty requested team exactly or
rejects it. The client remains pending and does not change faction or dismiss
the selector before a matching success result.

The server caches the latest completed result per player. An exact duplicate
request ID replays that result without repeating assignment or consumer side
effects; stale request IDs are rejected. Success follows logical assignment
and faction application, with the synchronous committed-assignment hook invoked
before the owner response. Failed faction application rolls back the new
logical assignment and is reported as a rejection.

Competing requests for the last human seat are safe because authority performs
the final capacity check and assignment mutation synchronously. The first
request processed commits the seat; the next request observes the updated
count and receives a full rejection. Replicated `selectable` is presentation,
not authorization, and is always rechecked at request time.

`SL_TeamKey.UNASSIGNED` (the empty string) selects the separate deterministic Auto-assign path.
The default screen exposes one Auto-assign control. Timing out or attempting to
close the modal requests that path only while capacity exists and waits for the
same approval.

The selection window is independent of roster lock. Roster lock preserves an
initial batch decision; an open selection window may still accept an eligible,
unassigned incremental join. Closing the selection window disables exact and
automatic UI requests without rewriting the locked roster.

#### Bot participants

The public API exposes bots separately from player IDs. `GetBotSlots` returns
every stable logical slot; `GetDesiredBotSlots` returns the subset that a
consumer should currently materialize; `SetBotActorPresent` is the
consumer-to-core lifecycle acknowledgement. A bot actor's death or replacement
does not alter the slot or team. The same key is returned for its replacement.

Bots have no stable player identity, reconnect reservation,
or player match history. They do not enter player ratio targets, human counts,
soft limits, hard limits, or target-deficit calculations.

### Bot population and human replacement

Every `SL_TeamDefinition` exposes these values:

```text
replacementBotCount  R  stable bots that backfill soft-limit seats
softLimit             S  human seats eligible for backfill
hardLimit             D  absolute human capacity
```

The configuration must satisfy `0 <= R <= D` and `0 <= S <= D`.

Let `H` be the number of currently assigned human players on a team. Salt Line
calculates the replacement-bot target as follows.

```text
replacementTarget = min(R, max(0, S - H))
```

`GetBotPopulation` and `SL_TeamRoster.botPopulations` report these as desired
logical counts. The consumer-owned bot adapter spawns missing actors until its
actual population reaches the target. A lower target does not authorize
deleting living actors. Existing actors remain reported present and become
retirement debt; their later deaths go unrefilled until the debt reaches zero.
A bot death does not clear the logical participant or its team assignment.

Salt Line retains a stable bot key for every configured slot.
When a human displaces a replacement bot, that logical bot
becomes dormant rather than being forgotten. A living actor bound to that slot
may remain until ordinary gameplay removes it; the same key reactivates if a
later departure restores the replacement target. This lets a consumer reapply
the same bot-specific state, such as a cosmetic identity, whenever a slot
returns.

Human assignment remains independent of those counts. Batch ratios,
target deficits, and human hard-limit checks use only
eligible human connectors. After Salt Line assigns a human to a team, its
replacement target drops; after that human leaves, the target rises. This
means bots fill a team's unused occupancy but never cause a player to be
balanced toward another team.

For `S = 7`, `D = 10`, and `R = 7`, the empty team has
seven desired replacement bots. Seven assigned humans produce a zero-bot
target, while players eight through ten occupy hard-limit padding. If all
seven players join at once, the seven live bots remain and retirement debt is
seven. Each subsequent bot death lowers that debt without a replacement.

`GetBotRetirementDebt(teamKey)` returns
`max(presentReplacementBots - desiredReplacementBots, 0)`.
`GetMissingDesiredBotActorCount(teamKey)` reports absent desired actors.
These queries let every consumer reuse the policy without
giving Salt Line ownership of `IEntity` objects.

### Batch and incremental operations

`RequestRoster(SL_MODE_AUTO_ASSIGN, points)` performs balanced automatic batch
assignment. It ignores `points`, writes one entry per eligible connector, and
locks the successful roster. By default it processes connector IDs in ascending
numeric order. When `RandomizeAutoAssignmentOrder` is enabled—authored or via
`SetAutoAssignmentOrderRandomized(true)` before lock—it first sorts the IDs,
generates a server seed, and applies a seeded Fisher-Yates shuffle. Target
calculation, history rules, and hard limits are unchanged; only
the order in which players claim the balanced target seats changes.

The randomization seed and final `assignmentOrder` are part of the locked
roster. Repeated requests return those exact values, so a retry cannot silently
reroll. Incremental late joins append to the recorded order without moving the
original batch. Geographic assignment never uses this option.

`RequestRoster(SL_MODE_GEOGRAPHIC, {})` performs deterministic geographic batch
assignment against signals previously accepted by
`ConfigureGeographicSignals`. Geographic signals cannot be supplied at roster
lock. Repeated batch requests return the locked snapshot until
`ResetForWarmup`.

`AssignSingle(playerId)` performs incremental assignment for
a late join or a retry after no capacity. It can register a missing connector,
but it does not move an already assigned player; that request returns
`"already-assigned"`.

`AssignSingle` uses the locked geographic signals and the connector's latest
server-owned sample after a geographic batch. A geographic late join without a
sample remains unassigned with `"missing-geographic-sample"`. Hybrid requests
return one `"unsupported-mode"` entry per eligible connector and do not lock a
roster.

### Match history and reconnects

For a SaltLine-identified player, match history retains a bounded list of assignments
with the match sequence, player and team keys and names, timestamp, and
resolution step. It is runtime state for the current game-mode component, not
profile or disk persistence.

Active rejoin restoration and slot reservation are enabled by default. After
a successful roster lock:

- disconnecting an identified player reserves that active team seat;
- the reservation contributes to team counts and late-join targets; and
- reconnecting with the same stable identity can reclaim the recorded team
  through `AssignSingle`, producing `"active-rejoin-history"`.

If reservation is disabled, restoration still cannot exceed the team's hard
limit. The active reservation ends when it is claimed, the player becomes
ineligible, or the next warmup begins.

Historical alternation is disabled by default. When enabled, a different
hard-valid team may be selected only when it has a positive current target
deficit. This is a best-effort balancing preference, not forced round-robin
behavior.

If a local-session placeholder upgrades to a backend identity, SaltLine first
migrates the local history root and every nested assignment entry, merges any
compatible backend history in timestamp order, and moves compatible active
rejoin reservations. Conflicting active teams or reservation teams reject the
transition. Only after this state commit does SaltLine update the connector
and emit its identity-change event.

### Warmup lifecycle

`ResetForWarmup`:

- activates queued configuration;
- unlocks the roster;
- preserves live connector bindings and eligibility;
- clears assignments, diagnostics, samples, positions, active
  match state, and rejoin reservations; and
- retains bounded past assignment entries for the component lifetime.

## Replayable selection math

### Inputs

Target and assignment calculation uses:

- enabled team definitions with key, ratio, limits, and declaration index;
- the eligible connector set for the operation;
- the optional recorded automatic-order randomization seed;
- current assignments and active rejoin reservations; and
- for geographic mode, validated team signal points and connector lock positions;
- for planned policy adapters only, explicit target overrides.

### Ideal shares and integer targets

For eligible count `E` and enabled teams `t1..tn` with ratios `r1..rn`:

```text
ideal_share(t) = E * ratio(t) / sum(ratio(t1..tn))
```

Integer targets use the largest-remainder method:

1. Set `floor_target(t) = floor(ideal_share(t))` for every team.
2. Set `remainder(t) = ideal_share(t) - floor_target(t)`.
3. Set `seats_left = E - sum(floor_target(t1..tn))`.
4. Give remaining seats to teams in descending remainder order.
5. Break an exact remainder tie by declaration index, lower first.

The result depends only on eligible count, ratios, and authored declaration
order.

#### Two equal teams

For equal Red and Blue ratios and `E = 7`:

```text
ideal_share(Red)  = 3.5
ideal_share(Blue) = 3.5
floor targets     = 3, 3
remaining seats   = 1
```

If Red is declared first, the result is Red `4`, Blue `3`. A consumer that
needs alternating ownership of the odd seat must supply that planned policy
explicitly; the generic core does not infer it.

#### Three unequal teams

For ratios Alpha `2`, Bravo `1`, Charlie `1`, and `E = 10`:

```text
ideal shares = 5.0, 2.5, 2.5
floor targets = 5, 2, 2
remaining seats = 1
```

Bravo and Charlie tie on remainder, so their declaration order decides the
extra seat.

### Hard-limit adjustment

Targets are adjusted against hard limits:

1. Clamp each target above its hard limit and collect the rejected seats.
2. Redistribute those seats by largest remainder among teams that remain
   below their hard limits.
3. Repeat if another team fills during redistribution.
4. If every team is hard-full, retain the partial target map. Excess
   connectors receive no-capacity results.

A soft limit does not change a target. It is the bot-backed fill line described
above; a geographic batch may seat humans up to it.

### Assignment resolution

For each connector:

1. When historical alternation is enabled and an identified player's last
   historical team has a different hard-valid alternative with a positive
   target deficit, assign that alternative with `"history-alternate"`.
2. Otherwise compare all hard-valid teams by `target(t) - count(t)` and choose
   the greatest deficit, with `"ratio-deficit"`. A configured bot does not
   enter player selection; its team comes from its team's population target.
3. If no hard-valid team remains, return an empty team key with
   `"no-capacity"`.

Exact deficit ties use declaration index and then lexical team-key order.

An automatic batch realizes its assignable targets.

An incremental join recomputes targets for the current eligible population but
never moves an existing player. Largest-remainder targets are not
house-monotone, so incremental counts may differ from a fresh batch target.
For example, ratios `1:3:3` produce targets `1:1:1` at `E = 3` and `0:2:2` at
`E = 4`; assigning only the fourth connector cannot move the first team's
existing seat. Incremental behavior is therefore deterministic,
capacity-safe, best-effort balancing.

### No-capacity result

When every team is at its hard limit, the connector receives
an unassigned empty team key and a diagnostic reason. The
consumer decides whether that means queueing, rejection, spectator placement,
or another game-mode outcome.

### Diagnostics

Each roster entry records the selected team or no-capacity outcome,
`resolutionStep`, and the score or deficit used. The roster also reports
resolved targets, eligible count, reservations, match sequence, whether the
automatic order was randomized, its seed, and the final assignment order.
These values make the decision auditable and are required by
[Validation](VALIDATION.md).

## Geographic selection

Geographic selection converts exact world points into generic team-choice
signals without importing consumer team names, objectives, areas, or world
entities. It deliberately has no inside/outside classification.

### Required initialization

The consumer calls `ConfigureGeographicSignals` after configuring teams and
during authoritative game-mode initialization. `SL_TeamPoint` represents one
exact signal. Every enabled team requires at least one enabled signal; multiple
signals for one team are supported and that team's nearest signal wins.
The point's `capacity` and `priority` fields are consumer metadata; selection
uses the configured team capacities and horizontal signal distance.

Initialization rejects missing team signals, signals for unknown teams, proxy
calls, and changes while a roster is locked. Rejection clears any unlocked
prior signals so stale configuration cannot remain active. Roster-lock calls
cannot supply inline signals. The former bounds-named methods remain
compatibility aliases only.

This contract is deliberately fail-closed:

- every enabled team must have at least one usable configured signal;
- every eligible connector must have a server-owned position sample;
- an incomplete batch returns `"invalid-geographic-configuration"` or
  `"incomplete-geographic-samples"` for every eligible connector;
- a rejected batch does not increment the match sequence, assign anyone, or
  lock the roster; and
- geographic mode never falls back to automatic ratio-only placement.

Consumers must treat a failed initialization call as a game-mode
configuration error. Their prefab/world validation and startup tests must make
that error fatal rather than starting geographic play.

### Distance and assignment

For each valid request:

1. Capture every eligible connector's latest sample as its lock position.
2. Calculate horizontal distance to each exact signal. When a team has more
   than one signal, use its smallest signal distance.
3. Order connectors by their shortest team distance, nearest first. Break an
   exact distance tie by lower numeric player ID.
4. For each connector, rank open teams by signal distance. A team is open
   below its hard limit and its seat limit. Break an exact team-distance tie
   by declaration index and then team key.
5. Assign the nearest open team. If a nearer team has reached its seat limit,
   continue through the geographic ranking and record
   `"geographic-target-fallthrough"`.
6. Return `"no-capacity"` only when no team is open.

A seat limit is the team's target. A batch raises it to the soft limit when
`replacementBotCount >= softLimit`: those humans only take bot seats, so a
group can share a team while team sizes stay even. With soft limits of 4, six
players at one of two signals produce four humans against two humans and two
bots. A late join keeps the target because a bot whose seat it takes stays
alive until it dies.

`SL_RosterEntry.score` is the negative selected signal distance.
`lockPosition`, `hasGeographicPosition`, and `geographicChoiceRank` retain the
authoritative decision inputs. The roster snapshots the configured signals
in `geographicPoints`.

Automatic sampling, `SL_ITeamSelectionPolicy`, and `AttachPolicy` remain
deferred.

## Planned priority quotas and adapter policy

A consumer-specific adapter may need a fixed target formula for one team. The
planned target-override rule is:

1. The adapter computes an override bounded by the team's limits.
2. The core removes the override seats and that team from the remaining ratio
   pool.
3. The core applies largest remainder to the remaining eligible count and
   teams.

For a future Roadblock Runners adapter:

```text
override(FAI) = floor(E / 7)
remaining_E = E - override(FAI)
Red and Blue = equal-ratio largest remainder over remaining_E
```

This yields `3/3/1` at seven eligible players and `6/6/2` at fourteen.
Roadblock Runners' outside-boundary ranking, capture affinity, and Red/Blue
round alternation remain adapter policy; Salt Line does not assign meaning to
those team keys.

An adapter that alternates an equally ranked extra seat uses a server-owned
round sequence:

```text
extra_seat_team =
  (round_sequence is odd) ? first_team : second_team
```

That is a deliberate adapter tie-break substitution, not a generic core rule.

## Engine faction mapping and identity consumers

Salt Line returns opaque team keys and separately resolves connector identity.
A consumer maps each team result to its own faction, side, loadout, spawn
profile, or other engine meaning. Team names, player names, display colors,
and stable identity IDs never perform team mapping. An identity consumer such
as OPZO receives the SaltLine identity through an adapter and must not infer
scope, authentication, or team semantics from the string.

The optional `SL_FactionIntegrationComponent` resolves each `teamKey` directly
as a native faction key for consumers that use vanilla faction-dependent
systems. There is no separate mapping table; declaration order and
client-supplied faction indexes never identify a team. After assignment commit,
authoritative consumer code calls
`ApplyCommittedAssignment`; controller and character affiliation then converge
on the mapped faction across spawn, respawn, reconnect, observed changes, and
bounded reconciliation.

The optional controller-first overload is only for consumers that immediately
replace a transitional body and validate the replacement before gameplay. It
does not relax the default controller-and-character transaction.

When the adapter is enabled, its vanilla entry policy is mandatory:

- **Hide** removes and disables the vanilla faction-selection controls.
- **Redirect** consumes vanilla faction-selection actions and opens the
  included logical-team assignment screen when that screen is enabled.

Presentation is not the authority boundary. In either mode,
`CanRequestFaction_S` rejects client-originated vanilla faction changes while
legitimate server application uses `SetFaction_S` directly. Rejections are
error-logged with player, requested/current/expected faction, roster phase,
and reason. Unexpected controller or character divergence is repaired and
error-logged with team, expected/observed faction, object type, trigger,
result, and failure reason. Normal first application after assignment commit
uses normal diagnostic logging.

The adapter is inert when absent or disabled. It never changes global faction
behavior for a consumer that did not opt in. Configuration and lifecycle
wiring are documented in [Setup and external API](SETUP.md#optional-faction-and-selection-ui-adapter).

When `m_bDisablePlayerGroupManagement` is enabled, the adapter also removes the
pause-menu Group entry and Player-list Invite action, disables the deploy-menu
group selector without requiring group membership to spawn, and rejects
playable-group creation, membership, movement, leadership, privacy, radio,
rally-point, and display-attribute mutations. This applies only to groups
registered as playable with `SCR_GroupsManagerComponent`. Unregistered
`SCR_AIGroup` instances remain available to consumer-owned bot and waypoint
systems. The setting defaults off.

## Deferred extensions

Party grouping, force-team actions, elaborate loadout/role UX, live
administrator configuration, and policy hooks are outside the current
contract. Each requires an explicit authority, capacity, and lifecycle design.

## Related

- [Setup and external API](SETUP.md) defines integration and callable
  surfaces.
- [Customizing the team-selection UI](UI_CUSTOMIZATION.md) documents metadata,
  stock layout edits, full replacement, and UI validation.
- [Validation](VALIDATION.md) defines acceptance and evidence.
- [Status](STATUS.md) tracks the remaining work.
