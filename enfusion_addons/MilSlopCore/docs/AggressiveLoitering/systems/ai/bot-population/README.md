# Bot Population

Aggressive Loitering consumes SaltLine's stable logical bot slots and realizes
them as vanilla AI actors. US, USSR, and FIA each have at most seven bots.
Their target is `max(7 - players, 0)`, with three bot-free seats of padding
before the 10-player hard limit. Logical slots exist for the scenario lifetime;
physical bot actors are created during `STARTING`, remain through `LIVE` and
the bounded `COMPLETE` interval, and are cleared before the next `PREPARING`.

## Current behavior

SaltLine uses the native faction keys `US`, `USSR`, and `FIA` in Vanilla, with
seven replacement bot slots per team. `AL_BotPopulationComponent` owns the
physical group, character, faction, waypoint, death/refill handling, and
live-actor cleanup for each desired slot. The host's
[match registry](../../../../systems/match-ownership/README.md)
retains characters and equipment after AL releases their live records, and
removes any survivors at match teardown. Native garbage may collect them
earlier during play.

Population service readiness is deliberately separate from physical fill.
Once runtime configuration, SaltLine, VoroDeploy's service, RainbowVeil's
active play zone, scoring, and the authored resources are ready,
the match may enter `PREPARING` without
spawning a bot. At every match teardown, and after a failed generation, AL
clears its population in four steps:

1. disables physical population and cancels pending coordinated requests plus
   reconciliation/refill work;
2. marks every live actor absent from its stable SaltLine slot;
3. removes every living managed actor and one-bot group; and
4. clears physical fill/refill state while retaining logical SaltLine bot
   keys.

The success checkpoints below print at debug log level. Clearing the population
logs:

```text
AL_POPULATION event=gameplay_stopped result=1 ... livingBots=0
```

A failed generation logs `generation_failure_cleared` instead.

On entry to `STARTING`, `ActivateGeneration()` resolves the active matchup's
authored bot-convene marker for this match and logs
`AL_BOT_AVAILABILITY event=state_transition state=<state> ... reason=<reason>`,
at error level for a `FAILED_*` state and debug level otherwise.

The damage-enabled, non-scoring `STARTING` phase opens the initial physical
fill. `BeginStartingPopulation()` immediately
submits every missing desired SaltLine key, rotating between the three teams.
VoroDeploy owns the queue and retains its one-materialization-per-frame pacing;
AL does not drip-feed one request at a time on top of that service:

```text
AL_POPULATION event=starting_begin sequence=<n> teams=<team:bots=<n>:humans=<n>,...> ...
AL_POPULATION event=starting_requests_enqueued sequence=<n> submitted=<n>
AL_POPULATION event=starting_population_ready sequence=<n> livingBots=<n> desiredBots=<n> waveElapsedMs=<n> ...
```

The transition to `LIVE` waits only for current human replacements. Initial
bot requests are not a match-phase barrier: if the paced wave is still in
flight when `STARTING` ends, `BeginLivePopulation()` promotes the partial
roster and its pending requests to ordinary live reconciliation. Missing bots
continue to materialize without delaying the live clock:

```text
AL_POPULATION event=live_begin sequence=<n> ... livingBots=<n>
```

On entry to COMPLETE, AL cancels pending bot requests. Standing bots keep their
orders until teardown. Submission, materialization, vacancy handling, and
delayed refill callbacks are phase-gated, so nothing new spawns. Both the
initial wave and later reconciliation submit each missing SaltLine bot key
idempotently; neither calls the geometry resolver or creates an actor directly.

During `LIVE`, joining players lower the logical target but never make a living
bot vanish. SaltLine retains actor presence and reports retirement debt. Each
subsequent bot death consumes one debt and is not refilled; ordinary
replacement resumes when the physical count falls below the recalculated
target. Player departures, including a disconnect with a reserved human seat,
raise the physical replacement target because bot arithmetic counts connected
humans only. The reservation prevents another human from taking that team
capacity; it does not impersonate a present human for bot population. A
departing living player leaves a bot at their position, reserved to their
connector identity. It fills a vacant replacement slot when available and
otherwise remains as an excess bot until death. Reconnecting reclaims that
bot; subsequent deaths refill only slots still needed by the population target.
The deliberate population clear at match teardown is not soft retirement and
does not consume that debt.

Managed bots begin from the character prefab authored for their faction.
Aggressive Loitering does not create or retain OPZO bot identities. It emits
neutral actor-ready, actor-released, and logical-slot-retired events after
SaltLine state commits. The Mil Slop host may consume those events and
apply a default OPZO profile keyed by the SaltLine logical bot key; a standalone
AL consumer may ignore them.

Each one-bot group receives a search-and-destroy waypoint within 10 m of the
active matchup's typed `Bot Convene` child, with a 20 m completion radius.
Every Timed Team Deathmatch matchup prefab includes an enabled starter marker
that authors move directly in Workbench; it belongs to the nearest matchup,
and the entity name is only a label. An inside marker remains the exact
combat center. A matchup whose marker is disabled gives its bots no waypoint:
they stay where they spawn and only react to what they notice.
When scatter would place an individual waypoint outside an irregular or concave
polygon, that waypoint is projected to the nearest playable interior point. An
accidentally exterior marker is likewise recovered to the nearest interior
point and emits an `AL_POPULATION event=combat_centre_adjusted` warning.

The group and its waypoint are both spawned top-level and then attached
beneath the host's per-match cleanup root with `IEntity.AddChild` keeping the
world transform; the waypoint is deleted explicitly whenever its record
retires. Two engine behaviours forced that shape (both found 2026-09-12):
naming the parent in `EntitySpawnParams` makes the engine read a WORLD
transform as parent-local, which put every waypoint at combat centre plus
group origin, nine kilometres off the map, where the engine completed it
within a second and every group idled at spawn; and a group entity follows
its members, so a waypoint parented beneath its group walked away with the
bot it was meant to draw in. A waypoint more than 1 m from its intended
position logs `AL_POPULATION event=waypoint_misplaced` at error level.

At debug log level, roster changes and the diagnostic interval (30 s by
default) emit an `AL_ROSTER` count per team.

The authored center is sequence-scoped and cleared with the population, so one
match never reuses another's. A combat-center failure marks the generation
`FAILED_GENERATION` and opens no bot population; its `reason` is in the
error-level `AL_BOT_AVAILABILITY` transition, and the
`AL_POPULATION event=starting_skipped` and `live_skipped` warnings report the
skipped phase.

On a normal live death, the actor is removed from its group before the empty
group is deleted. The logical slot refills after 10 seconds when still desired.
AL then retains no corpse reference and schedules no deletion: Reforger's
world-wide native character rule controls the corpse exactly as it does for a
player. A corpse may therefore remain through a later phase or match until that
shared lifetime expires.

A replacement request reserves one delayed refill credit but consumes it only
after the complete group/character/waypoint/SaltLine record commits. Cancellation
releases the reservation. Deterministic materializer failures are terminal for
that logical slot until roster churn removes it or the next match resets fill
state, preventing the population poll from creating a fatal retry loop.

## Rules

- SaltLine is the only roster-capacity source of truth.
- SaltLine human counts remain human-only and drive later balancing.
- Service readiness never implies that physical actors have been filled.
- Initial bot readiness is diagnostic only and never blocks `LIVE`.
- `PREPARING` contains no surviving managed bodies or equipment from the prior
  match. Initial spawn work opens in `STARTING`; ordinary refill work remains
  gated until `LIVE`.
- Only replacement bots yield to humans.
- A live human-capacity change yields bots only through soft retirement on
  death. The explicit population clear is the sole forced cleanup path.
- Physical cleanup never retires the stable SaltLine slot.
- Every bot actor is resolved and materialized by the one spawn service;
  current actors and immediate committed anchors enforce the hard spacing floor.
- AL submits the full initial roster as one queueable wave. VoroDeploy, not AL,
  owns the bounded retry and one-materialization-per-frame pacing policy.
- Team spawn-area binding is optional per team, multiple disconnected regions
  may share one binding, and per-binding capacity behavior defaults to waiting.
- Spawn centers and combat waypoints follow the committed RainbowVeil snapshot;
  they are physical placement, not SaltLine geography or team identity.

See [service setup](../../../SETUP.md) for authored values and
[validation](VALIDATION.md) for the checks.
