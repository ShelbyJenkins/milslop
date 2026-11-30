# Match ownership validation

Follow the shared [validation rule](../../../../../../docs/development/validation.md).
Use Mil Slop TestContent with the normal Everon world, one dedicated server,
and one connected diagnostic client. Its observer is inert unless
`-msValidateMatchOwnership` is supplied on both peers. Visual review and normal
player input remain part of acceptance; observer output only describes what
that live session measured.

Open TestContent using its maintained project launcher. Allow the resource scan
to finish and close Workbench normally before launching the game processes.
Repeat after bringing new resources into a worktree.

From the repository root, prepare a new directory outside the checkout, then
run the ownership observer:

```powershell
& ./milslop/enfusion_addons/MilSlopCore/tools/Invoke-ALSpawnBenchmark.ps1 -PrepareOnly -LocalTestIdentity -ExerciseRespawn -WarmupSeconds 25 -LiveSeconds 45 -OutputDirectory C:/Temp/ms-ownership
& ./milslop/enfusion_addons/MilSlopEveron/TestContent/tools/Invoke-MSOwnershipValidation.ps1 -SessionDirectory C:/Temp/ms-ownership -ShowClient
```

After three normal disposals, the observer holds the fourth arena halfway
through construction and interrupts it to exercise partial-build cleanup.

The local identity option belongs only to unpublished TestContent and permits
this direct diagnostic connection without backend identity service. The runner
uses one client, checks the manifest's server port (2001 by default), waits for
the client before starting, and stops its own processes at completion. Reusing
peer logs is rejected; prepare a fresh session directory for each run.
A join-in-progress or multi-identity release check requires the
separate match lifecycle procedures.

## MS-OWN-ROTATION

Observe three complete match generations. Each has fresh MatchRoot, Arena,
Warmup and Actors layers before arena activation; cleanup completes before the
next selection. The Warmup layer and its contents must disappear before combat
construction; MatchRoot, Arena and Actors remain through LIVE. Require zero surviving registered entities on the authority and
zero matching replicated entities on the client, with a nonzero set actually
observed before deletion. Verify the client stays connected and receives the
next match's normal warm-up and combat bodies.

## MS-OWN-PREFAB-CENSUS

Repeat Vanilla for three rounds, then exercise the partial fourth build. The
observer snapshots the world before and after arena construction without using
registry membership as its source. It follows static and dynamic spatial entities, active entities,
their ancestors, children and inventory, and also records returned placement
roots. Every newly observed construction entity must disappear at disposal.
The census uses valid engine entity IDs and excludes ambient bird visuals;
birds authored into snapshots remain included.
Require `MS_PREFAB_CENSUS event=verify` with nonzero capture, `remaining=0` and
`complete=1` for all four generations. Investigate each survivor by its logged
identity, class, prefab and position even if `MS_MATCH_ROOT` reports zero.

Cowbell Pond's two towers and their doors, ladders, cabins and crates must be
fresh each round; their virtual inventory helpers must retire with them. Keep
all 60 Mozzie grenades available during each round and verify their retirement.
Repeat on Pils Dock to cover the inherited Adelaide prefab's captured loadout,
and Saint-Pierre for its flattened ship assembly and separate deck placements.
On Saint-Pierre, verify all five authored crew are alive on their decks after
the ship settles, with native deck contact and clearance from parked vehicles.
The client cleanup receipt includes independently discovered replicated entities too.
Keep the test round long enough for its authored sea/weather transitions, or
shorten those transitions in the temporary test world.

For an assembly with separate roots, the observer also spawns another instance
against the closed registry. Require nonzero `constructed`, `remaining=0` and
`accepted=0` in `event=late_spawn`, plus `remaining=0` and `complete=1` in the
independent `event=late_verify` world census. Temporarily disable member
recording in a development run and confirm the census fails on the towers.
An unregistered prop spawned during late completion must also fail the census.
Restore capture and remove probes before repeating the checks. A new inherited
member without the ownership component must fail startup with
`arena_content_snapshot_ownership` until refreshed. An explicit Content marker
referencing an uninstrumented multipart prefab must fail with
`arena_content_prefab_ownership`; single-entity marker placements remain valid.

These scans run at validation checkpoints and can stall a frame. They are not
a performance benchmark or a census of arbitrary client-local effects.

## MS-OWN-MOVEMENT

During LIVE, watch bots walk and fight and use the human body's normal movement
and camera controls. Bot groups belong to the logical Actors layer; character
entities have no physical parent. Waypoints stay at their resolved world
position while groups move. The observer reports logical groups, physical
character parents, and one bot's sampled displacement; a zero displacement for
a bot killed early does not establish a movement failure or a successful check.

## MS-OWN-INVENTORY

In LIVE, drop a weapon, reload, pick up equipment and kill a bot. Also let the
runner's existing human death/respawn exercise complete. At teardown, observe
that the corpse, detached equipment, old player bodies, and diagnostic loose
item disappear. Equipment added after initial spawning must be included even
after the mode removes that actor from its live roster.

## MS-OWN-ISOLATION

The observer creates one unrelated replicated layer outside match ownership.
Require it to remain present on server and client after every disposal while
all observed match-owned objects disappear. Other world and host services
continue functioning. No global garbage flush occurs.

## MS-OWN-LATE-COMPLETION

The observer schedules a real delayed spawn against the retired registry after
disposal. Require a successfully created result, rejected adoption and deletion
of that result, while the unrelated sentinel and next generation survive.
Repeated disposal remains harmless.

## MS-OWN-FAILURE

The observer captures the partial fourth match on both peers, then calls the
host's forced shutdown. Require closed ownership, zero survivors and the
unrelated sentinel still present. In an attended development composition,
repeat with a live match and exercise a mode teardown failure or timeout.
Producers must stop before disposal, and ownership must remain closed. A partial
arena build must leave no registered entity before rotation advances. If
retirement or disposal cannot finish, require TEARDOWN to remain blocked with
the original context and no next generation.

## MS-OWN-SURVIVOR

In a development-only hosted composition with a connected client, suppress
deletion of a registered prop in the warm-up scope. Require combat construction
to remain blocked and the cleanup receipt to retain the prop. Keep suppression
active through the start and teardown deadlines. Require a disposal-blocked
error with the survivor's generation and identity, no successful cleanup log,
and no next generation. Repeat for a prop in combat teardown.

Allow deletion to recover before the host deadline in a separate run. Require
zero survivors before successful cleanup and the next normal handoff. A terminal
teardown failure must not resume merely because the object later disappears.

## MS-OWN-OCCUPIED-RETIREMENT

With a connected client seated in a match-owned vehicle, complete the match.
Require the occupant to exit its compartment while both body and vehicle still
exist, then player retirement, mode cleanup, and zero owned survivors.
Repeat while interrupting warmup and while failing a partially constructed
mode start. No body may be deleted while its native compartment is occupied.

## MS-OWN-POSSESSION

Combat possession must follow its committed spawn transaction even if the same
player still has an unfinished warm-up intent. The live observer seeds that
stale intent at each generation's first combat possession. Require the combat
body to remain registered, the intent to be cleared, and no warm-up placement
or loadout completion for that body. Continue through real human death and
respawn, then verify cleanup and the following generation's ordinary handoff.
