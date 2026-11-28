# Endless Respawn Validation

[Design](README.md) | [Validation rule](../../../../../../../../docs/development/validation.md)

Transitions silently retire old bodies, restore RainbowVeil, create the
replacement at VoroDeploy's final transform, and possess it afterward. A retail
dedicated server and an attended retail client establish playable handoff and
presentation; the diagnostics below are how you read what the authority did.

## AL-OBS-SPAWN-FACING-EDITOR — Direction arrow authoring

Open a validation copy of a world with an asymmetric `MS_TeamSpawnZoneEntity`.
Select its `Spawn Facing Direction` property and activate the property's scene
rotation gizmo. The green arrow and gizmo pivot sit at the first authored
polygon point, even when that point differs from the zone's entity origin.

Drag the vertical-axis ring through oblique headings. Only the direction
changes: the zone's position, rotation, scale, and all polygon vertices remain
identical. Check the same operation under a translated, rotated, scaled, and
tilted parent; the pivot follows the first point in world space and the arrow
stays horizontal. An attempted vertical direction edit resolves horizontally.

Move the first point, then reorder or remove it. The pivot and arrow follow
the new first point without changing the saved heading. Undo and redo both
the direction and vertex edits, duplicate the zone, and save and reopen the
world. The direction must survive each operation and remain independent for
each copy. Repeat with a standalone `VDEP_TeamSpawnRegionEntity` to establish
that AL inherits the same behavior.

## AL-OBS-SPAWN-BATCH-EDITOR — Zone size and spacing controls

In a validation world, select an `MS_TeamSpawnZoneEntity`. Its `Spawn Settings`
group contains `Spawn Facing Direction`, `Maximum Batch Size`, `Batch Neighbor
Distance`, `Priority`, `Exclusive`, `Round Start Usage`, `Allowed Spawns`, and `Enabled`. The zone
draws its facing arrow without batch circles, footprints, or fit labels.

Exercise counts 1, 2, 3, 4, 8, 16, and 32 and spacing from 1.25 through 3 m.
The default stays 1.5 m. Pre-existing values below the slider minimum must
still load and be raised to the runtime actor-profile floor.
Both controls enforce their editor ranges. Direct asset values outside the
legacy-compatible runtime limits (size 1-32, spacing 0.5-3 m) must be rejected
by zone compilation. A retained 0.5-1.24 m value is valid legacy data, with its
effective spacing raised to 1.25 m for stock infantry.
Change size and spacing, undo and redo, duplicate, save, and reopen. The values
must survive those operations without changing the zone's geometry or heading.
Repeat with a standalone `VDEP_TeamSpawnRegionEntity`, whose shared spawn
controls use the same group.

## AL-OBS-SPAWN-BATCH-ZONE — Zone settings govern real infantry batches

The standalone [infantry batch validation world](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_addons/VoroDeploy/Worlds/Testing/VDEP_InfantryBatchValidation/README.md)
provides an automatic placement check and retained bodies for inspection before
this AL integration check. It exercises the shared service without human
possession or AL's population lifecycle.

Use the [infantry batch benchmark](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_addons/VoroDeploy/Worlds/Testing/VDEP_InfantryBatchBenchmark/README.md)
to tune placement budgets, batch caps and spacing with repeated equal workloads
before checking those settings in this attended match.

Host a validation copy of Aggressive Loitering with eight same-team attended
clients, a large open-ground zone set to eight members at 2 m spacing, and no
eligible pads. Submit a round-start wave and observe one eight-member inward
ring, approximately 5.23 m across. This must not stop at the arena default of
four. Repeat for ordinary respawn waves, bot-only batches, and simultaneous
human/bot waves. Humans and bots must form separate batches even when they
share a team and submit together. Character bodies and initial view headings
must be correct before possession or movement.

Set a single zone to one and confirm requests release individually without
waiting to fill an arena-sized batch. Set it to two and queue eight players:
each committed batch is at most two, overflow retains FIFO order and wait
time, and no actor is duplicated. Set spacing to 1.25, 1.5, and 3 m, observing
the actor-safe floor as well as the authored larger separations. With enough
actors and open ground, repeat at 32 members; the ring is not limited by the
arena's default pairwise spread cap.

Give one team two zones with different limits, spacing, and priorities,
including overlapping zones. A full batch may use only a zone that supports
its count and complete clearance circle; every member remains within that
selected zone and uses its spacing. A high-priority small zone must not mask
an eligible larger zone. Constrain both until only a smaller FIFO prefix fits.
Repeat with designated round-start regions, exact and automatic pads,
teamless requests, disabled arena batching, and teams using unbound random
placement. Pads and unbound routes keep the arena policy; teamless requests
stay solo. Change a selected zone's settings or geometry before the final
placement check and confirm stale count, spacing, or containment is rejected.

## AL-OBS-SPAWN-FACING — Solo zone heading and inward infantry batches

Use an Aggressive Loitering host with a valid open-ground authored spawn zone
and four attended clients assigned to the same named team. Use a validation
copy of the content, with one enabled zone for that team and no eligible pads
for the zone cases. Keep the default four-member batch limit and 1.5 m minimum
spacing. Correlate requests by batch ID, index, size, and committed position
(run with `-alSpawnBenchmark` and `-logLevel debug`; each client and the server
have their own threshold).

1. Spawn one player with no compatible peers queued. Repeat with the zone's
   `Spawn Facing Direction` arrow aimed in several directions, including an
   oblique heading. From the first controlled frame, the body and initial view
   follow the arrow. Aim it without moving the polygon vertices, then rotate
   its parent and confirm the spawn heading still matches the arrow.
2. Queue two, three, and four same-team players in one collection window and
   repeat at round start. On open level ground they occupy, respectively,
   opposite points, an equilateral triangle, and a square around an empty
   center. Every body and initial view face inward from the first controlled
   frame. Check before any player moves or turns. Confirm at least 1.5 m
   neighbor separation and approximately 2.12 m between opposite members of
   a four-person batch with the default actor profile.
3. Repeat with a round-start-only zone, with separate human and bot batches,
   and with a designated or exact pad in the validation content. A solo pad
   spawn follows pad local +Z; each infantry batch member faces the center.
   Observe bots before AI movement or aiming overrides their initial heading.
4. Constrain the zone or add obstacles so the full batch cannot fit. A smaller
   released batch still faces inward; a request released alone follows its
   selected destination's solo heading. No member appears outside the valid
   area or inside an obstacle. Repeat on sloped but permitted ground: yaw is
   horizontal, with no character pitch or roll toward the center.
5. Exercise a frame-paced spawn while its valid zone or pad heading changes
   between selection and creation. A solo spawn uses the refreshed heading;
   a batch retains inward facing after the final validation pass. Confirm no
   rotation or translation is applied after possession.

## AL-OBS-SPAWN-TIMINGS — Correlated authority and client handoffs

Run the authored `MS_Everon` playlist on a diagnostic dedicated server with an
attended diagnostic client. The [local timing launcher](../../../../../tools/Invoke-ALSpawnBenchmark.ps1)
creates separate temporary profiles, enables `-alSpawnBenchmark` on both
processes and `-vdepSpawnPerf` on the authority, and stops its own processes at
the observation deadline. `-LaunchClient` opens the game client for the
reviewer; it does not start Workbench. The default 30-player capacity retains
the shipping population authoring. Its accelerated timings make this an
exploratory baseline; the [product performance gate](../../../../product/TEST_STRATEGY.md#layer-5-performance)
still requires production timings and the specified population cases.

Steam must be running. Everon's per-player warm-up character selection needs
a resolved identity, which the direct diagnostic `-server`/`-client` connection
does not authenticate. For this local experiment, pass `-LocalTestIdentity`.
It loads MilSlopTestContent and enables a fixture that assigns an otherwise
unresolved engine connection a temporary local identity through SaltLine's
normal resolution path. Each connection receives a new identity; existing
resolved identities are preserved. This supports timing the real warm-up,
loadout, placement and possession paths, but excludes authentication,
persistent identity and reconnect behavior. The manifest records the fixture.
A null identity or a client exit before possession is an incomplete run, not
a timing sample. Authenticated validation requires a separately configured
backend server and its normal client join flow.

Use `-PrepareOnly` to inspect the generated commands and profile before
launching. If unfinished, disabled arena content prevents the world from
loading, `-ExcludeDraftArena <entity-name>` creates identical temporary world
copies of every world layer in both profiles and excludes only the named
disabled arena. It refuses an enabled arena. Review the generated
layers and record the exclusion when interpreting
results; this measures the retained authored arenas and does not validate the
unmodified shipping world. The checkout's world assets are not edited.

1. Start the launcher with `-LaunchClient -LocalTestIdentity`. Join a named team
   during warm-up,
   stay through multiple arena transitions, and observe ordinary death and
   replacement during LIVE. `-ExerciseRespawn` adds the optional shared deployment
   validation component to the temporary game mode and enables its death trigger for the first human subject after 30 seconds, so the ordinary
   replacement path can be observed without relying on combat. Keep the client
   updating and note machine,
   graphics settings and any competing workload. A second engine benchmark
   must not run on the same machine during this observation.
2. At each handoff, observe the initial camera, facing, ground contact and
   usable look/movement. Report any intermediate position, view jump or input
   lock. Observe the first handoff before moving; then exercise normal input.
   Review at least 30 seconds after creation to include ongoing simulation.
3. Match `queued`, `materialized`, `possession_requested` and
   `server_possessed` by request, match sequence and player. Correlate the
   resulting body replication ID with client `proxy_init`, `client_controlled`
   and `client_first_update`. Check requested batch ID/index/size against
   actual participants. Keep failed, cancelled and incomplete requests visible
   when interpreting the successful handoffs.
   Before providing look input, compare the requested `yaw` with `actualYaw`
   on `materialized` and `server_possessed`, then with `yaw` and `cameraYaw`
   on the client's `client_facing` samples. These sample around 100, 500 and
   1000 ms after control; `elapsedMs` records the actual delay. The early
   camera sample may still be in the view transition. Entity yaw comes from
   `GetYawPitchRoll()`, since `GetAngles()[0]` is rotation around X, not yaw.
4. Run [Summarize-ALSpawnBenchmark.py](../../../../../tools/Summarize-ALSpawnBenchmark.py)
   with the authority log, `--client-log` for each client, a new external
   `--output-dir`, and the reviewer's actual observations in `--reviewer-note`.
   Add `--same-machine` only when every process used the same computer and wall
   clock. Inspect missing pairs and body IDs before interpreting durations.
   The report retains the adjacent launcher manifest, observed arena phases
   and live human/bot counts. Use `--manifest` if the log was moved separately;
   a capacity setting alone does not establish the actual population.

Engine ticks start separately in each process. The summary uses ticks only
within a process; optional cross-process estimates use log wall timestamps and
the recorded delay between observation and logging. These estimates include
scheduling and logging uncertainty and do not isolate network transport.
`proxy_init` observes script initialization; `client_first_update` observes a
controller update after possession. Neither establishes rendered visibility or
working input without the attended observation. Client frame windows include
other engine work and remain separate from VoroDeploy's service timings.
Allocation deltas are changes in outstanding allocations, not allocation-call
counts. A single observer does not establish simultaneous multi-client arrival
or full human batch behavior; use the zone-batch check for those cases.

## AL-OBS-SPAWN-FULL-POPULATION — Human handoffs with 120 combatants

Use the timing launcher's `-FullPopulation` preset with one attended client.
It selects capacity 120 and generates identical temporary worlds for server
and client. Every authored matchup team gets replacement slots and backfill up
to its derived team hard limit. The authored team ratios determine
the split. The human occupies one seat and replacement bots fill the other
119. The checkout's world and shipping population policy remain unchanged.
`-Capacity` can select another load, but changing capacity alone retains the
authored bot policy.

Prepare without starting either process:

```powershell
.\milslop\enfusion_addons\MilSlopCore\tools\Invoke-ALSpawnBenchmark.ps1 -FullPopulation -LaunchClient -LocalTestIdentity -ExerciseRespawn -PrepareOnly
```

Apply the timing check's `-ExcludeDraftArena` option when disabled unfinished
content prevents loading. Inspect the generated layer, manifest and commands.
Remove `-PrepareOnly` when ready to run, keep one client connected throughout
the playlist, and observe warm-up, combat entry, ordinary respawn, and return
to warm-up. Use a longer `-DurationSeconds` if the requested window cannot
complete the playlist under load.

After the session, run the generated `Summarize-Run.ps1`, passing the actual
observation in `-ReviewerNote`. The summary must find a LIVE snapshot with
119 living bots and one living, controlled human together in every started
combat round. It also requires matching population targets, a paired combat
handoff, and a completed round for every enabled playlist entry recorded in
the manifest. With `-ExerciseRespawn`, it requires a paired ordinary combat
replacement as well. Missing counts, incomplete coverage or server/client script
errors leave this check incomplete and make the summarizer return nonzero.

Read `population.csv` and each round's living-count distribution and proportion
of full samples. Combat deaths and replacement delays can lower later samples;
reaching full population once does not mean it was sustained. Snapshots are
taken at LIVE entry and about once per second while population polling runs.
They count non-dead character entities and exclude missing bodies and corpses.
Compare server frame windows by phase, client frame intervals and human
handoff timings with a matching lower-load run. Observe camera and input
responsiveness during fighting as well as spawning.
Server windows use the host's logged phase; windows crossing a phase change
are reported separately as `TRANSITION`.

This exercises local server simulation and one client's experience with a
full actor population. Bots do not simulate additional network connections,
and this check does not establish simultaneous multi-human batch possession
or authenticated remote-client behavior. The timing check's fixture and
measurement limitations still apply.

## AL-OBS-ENDLESS-RESPAWN

Read the current VoroDeploy and match authority diagnostics (run with
`-logLevel debug`; each client and the server have their own threshold).

### 1. Death requests one normal replacement

A qualifying human or managed bot death uses the ordinary VoroDeploy replacement
path, with no duplicate or bypassed spawn. Correlate the death, replacement
request, selection, commit, and completion diagnostics for one declared actor.

### 2. The returned actor is inside the shared play zone

Each replacement commits inside the active arena's valid placement area with the
required safety and generation state. Require the selected-position,
effective-area, protection, and commit diagnostics from the same replacement
sequence.

### 3. Repeated deaths do not degrade the service

Repeated replacement activity does not strand a client, duplicate an actor, or
leave a pending request across match transitions. Require the matching terminal
diagnostics for each sequence and no unexpected pending request after the
declared cleanup boundary.

### 4. Rendered replacement presentation

Warm-up entry, round start, ordinary respawn, and repeated arena transitions
render no intermediate or bootstrap location, and ordinary death uses the native
delayed-respawn presentation.

Use a dedicated server with `-vdepPlayerSpawn` and `-logLevel debug`, and an attended graphical client.
Repeat with `match.respawnDelaySeconds` at `0` and `5`. Inspect every handoff,
including successive arena rotations, from loss of the old body to control of
the replacement. Correlate the first controlled frame with final placement and
possession; no post-possession relocation is allowed.

At zero delay, ordinary timing is unchanged. During the five-second wait, only
native death and spectator presentation appears: no custom countdown overlay,
replacement body, or spawn request. Also delay VoroDeploy completion
deliberately; native loading and death presentation must persist until final
placement is ready. Duplicate death and entity-lost callbacks must yield one
delay and one replacement. Disconnect or transition during the wait and confirm
cancellation leaves no stale callback, body, request, or anchor.

Case 5's playability observation does not establish frame-by-frame
presentation.

### 5. Round-start replacement is playable

The PREPARING-to-STARTING barrier retires the warm-up character, restores
RainbowVeil, creates the combat body at the final transform, and then possesses
it without a stuck camera or missing input.

Confirm retirement clears every living warm-up character without a kill-feed
entry. Require a successful `warmup_retire_barrier` and one `possession_complete`
per player before `AL_MATCH event=starting`. Check faction, camera, floor
contact, look and movement before LIVE.

### 6. Round completion returns the player to warm-up

Automatic round completion deletes the combat body. The player remains bodyless
until a new body is created in the protected warm-up area and possessed.
Correlate teardown, warm-up replacement, placement commit, and controlled-entity
diagnostics across one complete arena rotation. A reviewer confirms normal
ground contact, camera, and input in warm-up and after the following combat
handoff.

### 7. Transitions retire bodies without death events

PREPARING-to-STARTING and COMPLETE expiry silently retire the current bodies
while holding respawn. Fresh bodies are created at their final locations after
the barrier resolves. No body is moved between locations, and retirement
introduces no corpse or death-feed entry. Corpses from ordinary combat remain
governed by native garbage policy.

Require case 5's retirement markers for warm-up exit. At completed teardown,
require `match_retire_barrier ... result=1`, then one fresh warm-up
placement per ready player, and no replacement before barrier success. Confirm
the published winner and scores do not change. A retail reviewer observes that
transition retirement itself adds no corpse or death-feed entry.

### 8. Failed requests recover without accepting stale callbacks

An ordinary materialization failure or rejected possession uses bounded
recovery. A replaced request cannot change its successor, a waiting retry cannot
be bypassed, and duplicate possession completes only once. A rejected handoff
removes its unpossessed body before retrying.

In a temporary TestContent-only fixture, fail the first ordinary LIVE
materialization before native creation, or reject its handoff before the engine
request. Observe the production terminal callback, retry, and replacement
possession. Replay the previous request's terminal, failure, and cancellation
callbacks against the replacement, and repeat an exact-body possession callback.
Require unchanged successor identity and state, one completion, and recovery
within 15 seconds. Keep the fixture out of the shipping source.

On Adelaide, delay the remote client's first deck preload acknowledgement beyond
the 30-second handoff deadline. Require `possession_timeout` and one retry.
Release it during the retry and match the replacement's `server_possessed` and
`client_controlled` body IDs (`-alSpawnBenchmark` on both peers). Withhold it
through both attempts and confirm the host enters `LIVE` with the other player.
The remote client must never control either expired body.

### 9. Admission retries belong to one connection and schedule

Repeated admission triggers coalesce into one queued retry. An older schedule,
or a disconnected or replaced admission record, cannot consume or mutate a newer
one. Disconnecting a different player does not cancel the selected diagnostic
respawn subject.

On a connected engine controller, issue duplicate generic and metadata
schedules, replace the metadata ticket before its callback, then replace and
detach the whole admission record while callbacks remain queued. Observe actual
queue deliveries without letting the fixture spawn or kill a body. Require the
newer state to remain unchanged and the unrelated-player cancellation to
preserve delivery of the selected diagnostic callback. In a separate host and
client run, disconnect player 2 after player 1's diagnostic kill is queued and
LIVE begins; player 1's kill and ordinary respawn must still run.

This covers an unrelated player's departure while a selected callback is
pending. It does not cover network-level player-ID reuse or the final-player
leave matrix in
[match validation](../../match/VALIDATION.md#al-obs-player-transitions).
