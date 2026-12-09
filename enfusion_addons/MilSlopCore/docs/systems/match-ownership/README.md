# Match ownership

Core creates fresh combat and warm-up ownership registries and logical layers before activating
an arena. Arena builders and modes register their runtime spawn results with
that match. The registry remains the owner when an entity dies, leaves a group,
drops equipment, or changes parents.

The Warmup layer, staging bodies and equipment belong to `m_WarmupEntities`.
Before combat construction, Core disposes them and waits for the remote
controllers present at warm-up closure to confirm removal. The Arena and Actors
layers belong to `m_Entities`. See [warm-up content](../../WARM_UP_AREAS.md#rebuilding-warm-up-content).

Logical layers organize content without making character movement depend on a
parent transform. Their Individual Children flag lets Game Master select the
runtime vehicles and props directly while the organizational layers stay
non-interactive. The prefab must support logical parenting on both server and
clients. A server-only hierarchy flag change is insufficient. AL's groups
opt into a layer-compatible native interaction; their characters retain native
group membership. Human bodies and AI waypoints use registry ownership without
changing their native editor interaction rules.

Register each new entity before giving it to gameplay. Registration captures
physical descendants and inventory, and subscribes to native inventory add
and remove events so asynchronous loadouts and dropped items stay owned. A
callback must retain the registry of the match that requested it. A closed
registry rejects and deletes a new result instead of admitting it to the next
match. Registries never reopen. Capturing an object already owned by another
registry does not transfer it or give it a second owner; ownership follows its
creation scope, including when inventory or physical parenting changes.

Arena construction uses `SpawnPrefab` on that registry. Snapshot generation
adds `MS_PrefabOwnershipComponent` to every member, including inherited parts.
Its constructor records the actual instance in the current spawn operation;
after native initialization, the operation adopts all recorded members, even
those born as separate roots. Nested operations retain their own scope.
Startup rejects snapshots with an uninstrumented member, including new parts
introduced by an ancestor prefab change; refresh the affected snapshot.
Explicit Content markers and the spawn boundary also reject uninstrumented
multipart prefabs. Single-entity placements can use their returned root directly.
The root retains its captured members so Adelaide can release its own loadout
without finding another ship's members by proximity. Ordinary direct spawns
still need explicit adoption or an ownership-aware producer.

At match closure Core records owned replication roots before releasing vehicle
occupants and retiring bodies. It then stops the mode, deactivates the arena,
and sweeps both registries, including newly detached roots. After server
disposal, each connected remote controller confirms that the roots have left
its local replication table. Disconnects release that connection's wait. At
the teardown deadline the host logs `MS_MATCH_CLEANUP event=peer_timeout` and
advances if only client acknowledgements remain. Completed receipts expire.

A failed player retirement, failed server disposal, or a deadline reached while
the host still owns the match stops rotation in TEARDOWN. The host retains the
closed ownership and match context, logs `MS_HOST event=server_stopped`, and
closes the server. World shutdown makes a final disposal attempt.

The native world garbage policy applies during play and to objects outside
match ownership. MotorPool pads can override their spawned vehicles' native
cleanup lifetime. Match disposal does not flush that global collector.
Static world content, host services, player controllers, and cosmetic identity
profiles remain outside the registry.

## Integration boundaries

AL bodies and their inventory belong to the match, including equipment picked
up by those bodies. Core replaces player bodies and equipment at match
boundaries; this integration provides no equipment carryover. A future mode
with persistent equipment needs an explicit ownership-transfer policy before
using this inventory adoption rule.

RainbowVeil owns its local presentation generations on each peer. Static
server curtain children are captured through the Arena layer at disposal;
client-local meshes, smoke and probes continue to use RainbowVeil's own
generation teardown. A server entity registry cannot discover client-local
objects.

An authored arena remains configuration for selecting and building runtime
content. This service does not reconstruct existing terrain buildings or undo
damage to the persistent world. The [arena content builder](../arena-content/README.md)
creates authored prefab placements through the match context and registers each
result. Arbitrary engine
debris and projectiles need their own creation hooks if they must be included.

Automatic arena snapshots use the same builder and registry. Native building
destruction's `SCR_TimedPrefab` results inherit the registry of the building
that produced them. The ownership lookup verifies the source entity as well
as its ID, and is released after deletion. Survivors of failed disposal retain that
lookup for their original closed scope. This covers spawned building ruins;
it does not capture client-local particles or every form of small debris.

The [live validation procedure](validation.md) covers the production AL host.
The [isolated hierarchy experiment](../../../Tests/ArenaLifecycleTest/README.md)
provides the physical-versus-logical movement comparison.

The unresolved [native client retirement crash investigation](retirement-crash-investigation.txt)
records the failure fingerprint, preserved evidence, and next reproduction experiment.
