# Match Lifecycle and Win Conditions

Aggressive Loitering implements a timed, three-team damage-scoring match under
the Mil Slop host. Mil Slop Core owns outer match sequencing and arena
rotation; `AL_MatchController` owns AL gameplay preparation, countdowns, result
construction, and cleanup. `AL_TeamScoreComponent` owns damage and modifier
scoring, ruleset evaluation, and the replicated match snapshot.

## Ownership at a glance

| Concern | Owner |
| --- | --- |
| Playlist cycle, selected world/arena/mode/ruleset | Mil Slop Core and the world assembly |
| Host phases, deadlines, generation, result interval, failure recovery | Mil Slop Core |
| Arena roots, RainbowVeil IDs, team/spawn authoring and warm-up | Core and the consuming world |
| Translation of shared compiled arenas into Everon runtime arenas | MilSlopEveron |
| Combat starting delay, live duration, damage scoring, winner, and AL HUD | Aggressive Loitering |
| Selection and publication of one stable authored zone ID | RainbowVeil |

There is no AL-owned automatic restart and no AL-owned arena rotation.

## Defaults and test configuration

The [server configuration guide](../../SERVER_CONFIG.md) owns mode settings
and precedence. Read current defaults from the configuration example and the
authored world instead of maintaining a second timing table here.

The host policy supplies the result interval, currently `10 seconds` in the
Everon assembly. That value is not part of the AL configuration.

[`AL_MatchLifecycleTest.conf`](../../../../addon/Configs/Testing/AL_MatchLifecycleTest.conf)
uses test-preset schema `2` and replaces AL's start/live timings for
focused runs.
The existing lifecycle self-validator expects the Everon host's ten-second
result interval. It requires timeout completion at the deadline and permits
objective completion between the live start and deadline. The result phase
must preserve the ruleset's completion time, reason, winner, and draw state.

## Host and mode phases

Core publishes:

```text
LOBBY -> SELECTING -> PREPARING -> STARTING -> LIVE
      -> COMPLETE -> TEARDOWN -> SELECTING
```

AL mirrors only the mode-relevant phases needed by its HUD and services. Core
calls the mode contract; AL never advances Core directly.

### Preparing and starting

Core runs shared warm-up, configures and locks the selected teams, retires its
bodies, restores arena availability, and waits for authority/client disposal.
Only then does it prepare AL. AL validates its resources and initializes scores;
it never runs the warm-up countdown or its presentation. An ended countdown waits
at most five seconds for players without a body; they spawn at round start.

After arena construction, AL opens its combat placement scope through Core's
VoroDeploy adapter. Shared spawn logic constructs fresh bodies at resolved
positions. When the initial human placement barrier completes, AL begins its
combat start delay and bot wave. Scoring stays disabled and the gameplay clock
stays frozen until the delay ends; health is rebaselined before scoring opens.
The host's start timeout bounds preparation, construction and deployment.

### Live

AL opens scoring after the start delay and human placement barrier are
complete. The initial bot wave begins during STARTING and may finish during
LIVE; it does not hold the human barrier. During live play:

- eligible enemy health loss and fatal bonuses update team totals;
- death, respawn, joining, disconnecting, bot replacement, and roster target
  changes do not reset the match;
- late joiners receive the replicated AL phase, scores, result state, and
  authoritative timestamps; and
- callbacks at or after the live deadline cannot score.

The host polls the module. When its rules complete the match, AL freezes and
returns an `MS_MatchResult` before Core enters `COMPLETE`. The result retains
the completion reason, winners, team score metrics, and draw flag.

### Complete

Core owns the complete-phase deadline. AL retains its final scores, winner or
draw, and mode HUD state during that interval, but it has no restart timer.
Players and standing bots remain in the play area during COMPLETE, and bots
keep their orders until teardown. No bot spawns: pending requests are cancelled
and producers are phase-gated. Damage and death callbacks received after live
play cannot change the result.

When the host interval expires, Core enters teardown and calls the AL teardown
contract. At that boundary AL silently retires current player bodies and holds
respawning. Teardown remains pending until the issued player/entity pairs are
dead, bodyless, or disconnected; an unexpected replacement or bounded
confirmation timeout fails the barrier and enters Core's forced-cleanup path.
The next playlist entry is selected only after the barrier and cleanup complete.

### Teardown

AL teardown is idempotent and performs the mode-owned cleanup needed for the
next generation:

- stop authority damage subjects and the health audit;
- on a normal completed-game transition, retire current player bodies and hold
  respawning until the asynchronous retirement barrier completes and their warmup
  replacements are requested;
- on forced cleanup outside COMPLETE, silently delete current player bodies;
- deactivate and clear managed population;
- close the active VoroDeploy scope;
- clear active match context, phase timestamps, and initialized state; and
- publish the reset AL snapshot.

Core then releases registered match-owned resources and asks the Everon arena
binding to deactivate. Failed cleanup is bounded by host timeout and forced
cleanup paths.

## Damage scoring

Authority observes the applied before/after loss on each tracked character's
default health hit zone. It clamps the loss, normalizes it to a 100-point
full-health pool, rounds the award, and adds the elimination bonus once when
the same eligible enemy event is fatal.

The following never score:

- self or friendly damage;
- healing;
- protected preparation or non-scoring starting damage;
- damage without a valid enemy team attribution;
- deferred native effects that only update the health baseline; and
- any callback at or after the live deadline.

## Time-limit result

At the live deadline:

1. The unique highest team score wins.
2. If teams share the exact highest nonzero score, the team that reached that
   exact total first wins. If multiple teams reached it in the same modifier
   scoring tick, the result is a draw.
3. If every team has zero, the result is a draw.
4. There is no overtime.

The returned Core result identifies the match sequence, generation, playlist
entry, world, arena, mode, and ruleset. Its score metrics are one entry per
scoring team, keyed by that team's SaltLine team key rather than by faction,
and the draw summary value accompanies them. Core rejects a result whose
identity does not match the active context.

## Replication and join in progress

Core host state is authority-only. AL replicates its own compact phase,
sequence, timestamps, scores, tie-break state, winner, draw, and completion
reason for its HUD. The module also exposes a small join-in-progress state map
to Core.

Clients may render that state but cannot select, start, complete, reset, or
declare a match. Runtime replicated prefabs must persist their entity IDs in
the resource: a generated local ID can load on the host but fail a joining
client's prefab reconstruction. The match root and AL AI group both need this
identity independently of their resource GUID and component IDs.

Known issue, not fixed by choice: a connected client occasionally disconnects
31 s after its warm-up body streams in at a match transition. The client logs
`RPL (E): Reliable channel's order sequence appears to be stalled`, and the
server sees disconnect `reason=6`. The engine drops a client after 30 s on a
stuck reliable message, and that limit can't be changed. The player rejoins
into the running match. Burn-ins have shown it only on a client's first
transition out of Pils.

## Validation

[Match validation](VALIDATION.md) owns lifecycle and join/leave cases.
[Respawn validation](../players/endless-respawn/validation.md) owns body
retirement, placement ordering, and playable handoff checks. Use those procedures
and their latest results instead of maintaining another acceptance list here.
