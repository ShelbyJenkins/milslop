# Endless Respawn

Aggressive Loitering keeps respawn behavior inside the
[match lifecycle](../../match/README.md). That owner defines phase timing,
transition retirement, result freezing, and automatic rotation. The inherited
`SCR_ScoringSystemComponent` action list is empty in the AL prefab, so vanilla
TDM does not end the scenario between heats.

Humans retain their assigned faction and loadout through `MS_SpawnLogic`, then
use the normal possess-respawn handler for the final player handoff. Bots use
SaltLine's stable logical slots. While the population gate is `LIVE`, each
team earns one replacement credit per configured refill interval; several
vacancies therefore refill over successive intervals. Both submit structured
requests to VoroDeploy's authoritative service.
It resolves a threat-aware, standable position inside the current RainbowVeil
overall area and any selected logical-team spawn area, then immediately invokes
the scenario materializer. There are no hard-coded faction spawn clusters in AL
population or respawn code.

Before any human spawn request, the owning client must acknowledge SaltLine's
complete stable team-metadata revision. The gate is per player: an
unacknowledged client remains connected and bodyless, is excluded from the
warm-up roster and transition possession wave, and retries indefinitely at a
bounded rate. Ready players and the match continue normally. Once acknowledged,
the player joins through the same incremental assignment and VoroDeploy spawn
path used by an ordinary late join.
A player whose spawn requests keep being refused is treated the same way: after
100 attempts the server logs `spawn_blocked`, stops holding the others for them
and retries once a second.
Admission retries are coalesced per connected controller. Each scheduled call
also carries its own ticket, so a disconnected player or an older retry cannot
consume a newer connection's work. A recorded warm-up intent resumes submission
when metadata becomes ready without counting or retiring the player again.

`PREPARING` is a protected human warm-up in the Core-owned warm-up area the
active playlist entry selects. Authority full-heals every connected human once,
disables damage handling, and opens a VoroDeploy teamless zone over that area's
polygon. VoroDeploy chooses each point and performs
all containment, ground, clearance, spacing, and final-placement checks. The
polygon does not assign a named team; SaltLine samples only the body's committed
position.
`OnPlayerSpawned_S` and `OnPlayerEntityChanged_S` reapply warm-up protection.
If an unexpected controlled body did not come through the resolved warm-up
path, the spawn hook retires it and requests a fresh final-position body; it
never relocates that character. A player may move nearer a team point marker
before SaltLine locks the geographic roster.

Entering `PREPARING` is a bodyless transition. Authority silently deletes the
old body, VoroDeploy resolves the final warm-up transform, AL creates a fresh
body at that transform, and only then does the respawn system give it to the
player. No character is moved or teleported.

RainbowVeil's active snapshot is temporarily published as `CLEARED` during
this phase. That suppresses out-of-bounds rules, boundary presentation, and
public VoroDeploy queries while retaining the selected location ID and immutable
snapshot. The ID was selected externally by the world assembly; RainbowVeil
owns no rotation policy. Warm-up placement uses its separate scenario-owned
polygon override.
After the geographic roster locks, authority opens a retained active-location
query and switches the adapter to combat placement. The
[match transition](../../match/README.md#preparing-and-starting) retires staged bodies and
restores public RainbowVeil state before the replacement batch is submitted.
Each batch is resolved first, created directly at its final transform, and then
possessed through `SCR_PossessSpawnData`. `STARTING` begins only after the
metadata-ready human placement cohort has committed.

The connected-human wave is bounded and submitted synchronously before the
VoroDeploy worker runs. Its requests therefore override the generic batch
collection window to zero: compatible teammates already queued still share a
formation batch, while ordinary respawns, bots, and other VoroDeploy consumers
retain their authored collection policy.

Solo infantry in an authored `MS_TeamSpawnZoneEntity` use its inherited
`Spawn Facing Direction` arrow, edited with a rotation gizmo at the polygon's
first point. Aiming the arrow leaves the zone's transform and vertices intact.
Its inherited `Maximum Batch Size` and `Batch Neighbor Distance` settings
control infantry batches in that zone. These controls share the zone's
`Spawn Settings` group, as described in the
[VoroDeploy authoring guide](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_addons/VoroDeploy/README-TECHNICAL.md#author-an-arena).
AL's human materializer supports transactional rollback and can batch eligible
human requests. Its bot materializer does not support that contract, so bot
requests materialize individually even when the zone allows larger batches.
Human infantry batches use VoroDeploy's regular ring, with every member facing
horizontally toward
the shared center. Each character receives the resolved heading when it is
created; a batch reduced to one
request uses the solo destination heading. See VoroDeploy's
[batch placement contract](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_addons/VoroDeploy/README-TECHNICAL.md#queue-scheduling-and-batches)
for ring spacing and fit limits.

The AL adapter owns one `MS_HumanSpawnTransaction` per player, containing the
request identity, match sequence, body, placement result, and handoff state.
VoroDeploy terminal callbacks must match that exact transaction; engine
possession callbacks must also match its body. A transition wave waits for all
of its bodies to receive VoroDeploy's commit notification before requesting
possession. Repeated possession callbacks complete the transaction only once.

An ordinary failed placement or rejected possession retries until the player
is placed, after 250, 500, 750 milliseconds and so on. The waiting transaction blocks
other spawn submissions until its own retry runs. Transition placement keeps
its existing single-retry policy. Scope closure or disconnection cancels the
transaction and deletes an unpossessed pending body; it never deletes a body
that the player already controls. Delayed recovery and stale callbacks cannot
revive a replaced transaction.

Automatic heats repeat the transaction; it is not limited to the first world
load. The [validation procedure](validation.md) owns the required diagnostic
ordering and the client camera, input, and placement observations.

## Rules

- Respawn always uses the participant's assigned faction.
- Every combat spawn is contained by the same play-zone shape that draws the
  visible border. Neutral warm-up placement instead commits inside the shared
  staging polygon while that border is publicly cleared.
- A round-start human does not count as complete and cannot open `STARTING`
  until VoroDeploy's service commits that exact controlled body.
- Death does not preserve gear, inventory, position, or progress.
- A bot actor may be recreated without retiring its SaltLine key.

See [validation](validation.md) and
[bot population](../../ai/bot-population/README.md).
