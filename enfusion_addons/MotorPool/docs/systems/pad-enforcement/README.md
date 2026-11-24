# Pad enforcement

**Deferred.** Nothing on this page runs. It is the anti-camping design, kept for
when the work is scheduled: a clock and escalating damage for whatever blocks
or camps a pad, fallback destruction and cleanup, and spawn protection for new
vehicles and their occupants. None of its settings, compilation or team groups
exist in code.

Version 1 removes a vehicle left on a needed pad by AFK players and clears
wrecks; see [pad spawning](../pad-spawning/README.md). Enforcement covers every
other blocker.

## Pad geometry

A pad uses its complete world transform. Local `+Z` is the vehicle nose and
exit direction, local `+X` is right, and local `+Y` is up.

Each pad has three regions with different jobs:

- The spawn volume is v1's
  [clearance box](../pad-spawning/README.md#clearance-box): the exact
  materialization envelope and final collision test. Occupying it starts
  occupancy, and targets in it receive active-cycle damage.
- The exit region is the spawn envelope plus a forward widening corridor that
  keeps the vehicle's departure path clear. Occupying it starts occupancy, and
  targets in it receive active-cycle damage.
- The buffer region is a horizontal circle with a derived vertical band. It
  does not start occupancy, but once the pad is damaging its targets receive
  damage, so a blocker cannot escape the effect by crossing the exit boundary.

Valid terrain, roads and support slabs beneath a ground vehicle are support,
not blockers. Compile validation fails for invalid settings and known authored
engine/system or static-map intrusions into the usable clearance volume.

### Exit region

Treat the exit region as the union of the spawn envelope and a forward
truncated cone. Starting at the spawn envelope's front face:

```text
0 <= forwardDistance <= exitLength
halfWidth = spawnHalfWidth
          + forwardDistance * tan((exitAngle * DEG2RAD) / 2)
```

This gives the author the requested length and cone angle without creating a
gap between the spawned vehicle and its exit path. Its vertical centre and
half-extent come from the authored spawn box, keeping the exit query consistent
with the pad's author-selected height.

No native cone query is required. Use one oriented broad-phase query around the
region, transform candidates into pad-local space, then test their complete
footprint against the widening corridor. Do not test only an entity origin: the
rear of a long vehicle must continue to occupy the exit region after its pivot
has crossed the boundary.

### Buffer region

- The buffer is a horizontal circle around the pad with a derived vertical
  band, not an infinite world-height cylinder.
- The complete horizontal footprint of a vehicle, character, or generic
  physical object determines membership.
- The buffer must fully contain the spawn and exit regions. Compilation rejects
  a radius too small to contain the furthest authored spawn or exit corner.
- Being only in the buffer does not start an idle pad's occupancy clock.
- Once a pad reaches `DAMAGING`, every eligible target in the buffer receives
  the current damage strength. Leaving the buffer removes MotorPool's damage
  contribution immediately.

Spawn volumes from different pads must not overlap. Buffer overlap is allowed;
the shared damage coordinator described below prevents two pads from fighting
over the same damage effect. Exit-region overlap should produce an authoring
warning because one departing vehicle can occupy two pads even when the spawn
volumes themselves are valid.

## Pad state machine

MotorPool keeps the long-lived pad state machine, separate from VoroDeploy's
immediate pre-materialization check. The public state remains deliberately
small:

```text
UNOCCUPIED -> OCCUPIED -> DAMAGING -> UNOCCUPIED
```

- `UNOCCUPIED` means the pad is clear, physically revalidated, and eligible for
  materialization.
- `OCCUPIED` is the reversible warning period before damage begins.
- `DAMAGING` is latched. Once entered, the pad completes the destroy, cleanup,
  and ready sequence even if the original blocker leaves.

A separate fault flag is not a fourth lifecycle state. It disables a pad when
an invariant fails, such as an unexpected map-loaded obstruction appearing
after startup.

### What starts occupancy

Normal occupancy sources are:

- a non-destroyed vehicle intersecting the spawn or exit region; and
- a live character outside a vehicle intersecting the spawn or exit region.

Characters inside vehicles are excluded with `ChimeraCharacter.IsInVehicle()`;
the enclosing vehicle is the one blocker and damage target.

A dynamic generic physical `IEntity` in the spawn or exit region must also
start occupancy as a defensive rule. Without it, a buildable or modded prop
could block the materialization volume forever without starting any cleanup
clock.

A wreck or corpse already present on an otherwise clean pad enters the latched
cycle at its cleanup-only segment. It does not wait through a meaningless
warning and damage ramp, but it still receives the configured linger time
before removal. Version 1 already removes wrecks; this adds corpses and the
linger.

### Pad clock

Each pad keeps one authority-owned progress clock and the last sampled world
time. The five configured points are:

```text
damageStart < damageMaximum < fallbackDestroy < cleanup < ready
```

The configuration compiler requires that:

- all values are non-negative;
- every point is strictly later than the previous point;
- the pre-damage decay fraction is greater than zero and at most one;
- the damage curve and maximum damage rate are positive; and
- the optional per-target fallback-delete timeout is no earlier than cleanup.

Before `damageStart`, an observed occupancy source advances the clock by
elapsed server time. When the trigger region clears, the clock decays by
`elapsed * decayFraction`, so re-entering cannot reset it immediately. At zero,
and only after a fresh physical-clearance query, the pad returns to
`UNOCCUPIED`.

Reaching `damageStart` changes the state to `DAMAGING` and latches the
sequence:

1. Damage strength rises from zero at `damageStart`.
2. Damage reaches full configured strength at `damageMaximum`.
3. At `fallbackDestroy`, every still-present damage-capable target is killed
   through its native damage manager.
4. At `cleanup`, after the visible linger period, destroyed targets and
   eligible dynamic blockers are removed after occupant-safety checks.
5. At `ready`, MotorPool reruns the spawn and exit clearance checks. It returns
   to `UNOCCUPIED` only when both are clear; otherwise it remains unavailable
   and continues bounded cleanup retries.

The latch prevents moving in and out of the trigger region from cancelling a
cycle after damage has begun. The slower pre-damage decay prevents the same
behavior from cheaply erasing accumulated warning time before the latch.

A target that leaves the buffer loses MotorPool's damage effect immediately,
even while the pad's latched clock continues. A newly arriving target must be
tracked separately so an old pad cycle cannot immediately hard-delete an entity
that has only just entered the buffer.

## Damage and destruction

Damage and cleanup need visible and audible feedback; vehicles must not simply
disappear.

### Time-based curve

RainbowVeil supplies proven Reforger damage plumbing, but its strength curve is
linear in boundary distance. MotorPool needs its own time curve. For time `t`
between `damageStart` and `damageMaximum`:

```text
u = clamp((t - damageStart) / (damageMaximum - damageStart), 0, 1)
growth = Math.Pow(Math.E, curve * u)
maximumGrowth = Math.Pow(Math.E, curve)
strength = (growth - 1) / (maximumGrowth - 1)
```

`curve > 0` controls how late the damage accelerates. Strength stays at `1`
after `damageMaximum` until destruction or effect removal.

### Vehicles and generic damageable objects

- Resolve `SCR_DamageManagerComponent` and its default hit zone on authority.
- Skip a destroyed manager or proxy hit zone.
- Apply one `EDamageType.TRUE` damage-over-time value to the default hit zone.
- Scale DPS as `maxHealth * maximumHealthFractionPerSecond * strength` so the
  configured rate behaves consistently across vehicle health pools.
- Do not write the same DOT to every physical hit zone. RainbowVeil uses only
  the default vehicle-health collector, and applying it to every physical hit
  zone can crash the engine.
- At `fallbackDestroy`, call `SCR_DamageManagerComponent.Kill(instigator)` when
  the manager still reports a live target. This invokes native destruction; it
  is not entity deletion.

The same default-hit-zone path can damage a dynamically placed generic object
when it exposes an `SCR_DamageManagerComponent`. A generic object without a
damage manager cannot be gracefully destroyed; it waits for the optional hard
cleanup path.

### Characters

- Only on-foot `ChimeraCharacter` targets receive character damage directly.
- Reuse RainbowVeil's native `SCR_BleedingDamageEffect` pattern on a configured
  torso hit zone, but drive DPS with MotorPool's time strength.
- Preserve any pre-existing combat bleed as a baseline.
- If MotorPool created the only bleed effect, terminate it when the character
  leaves the buffer. If it reused an existing effect, restore the external
  baseline instead of curing the wound.
- At `fallbackDestroy`, use the character's damage manager `Kill()` path if the
  character remains alive in the buffer.

### Shared effect ownership

MotorPool needs one central damage coordinator keyed by canonical target, not
one independent DOT writer per pad. When multiple buffers overlap:

- each pad publishes its current contribution;
- the strongest MotorPool contribution wins rather than stacking damage;
- the coordinator captures and preserves the non-MotorPool baseline;
- external changes observed while MotorPool is active update that baseline; and
- the baseline is restored only after the final pad contribution disappears.

This prevents overlapping pads from treating another pad's write as external
damage and progressively inflating the baseline.

### Destruction, linger, and deletion

Destruction and cleanup are separate operations:

- Native damage and `Kill()` produce the ordinary destroyed vehicle, wreck, or
  corpse state and associated game effects.
- The target remains through the interval between `fallbackDestroy` and
  `cleanup`, making the result visible to nearby players.
- Hard deletion happens only at cleanup or at the optional absolute fallback
  timeout.
- Before recursively deleting a vehicle, inspect its compartments and
  hierarchy. Living occupants must be exited or ejected and allowed to detach
  over subsequent frames. Never recursively delete a vehicle hierarchy
  containing a living player or AI character.
- Dead occupants may be removed with the wreck after the configured linger.

There is no documented global opacity control for arbitrary world entities, so
a generic vehicle fade-out is not dependable. Cleanup presentation should use a
replicated MotorPool effect anchor, vanilla particles, light and audio, then a
binary hide or delete after the effect masks the transition. This may borrow
the architecture of RainbowVeil feedback without adding RainbowVeil as a
dependency or copying its particle choice.

## Blocker identity and cleanup targets

The engine exposes useful types and state, but it does not expose a native
"external blocker" category or MotorPool spawn provenance.

Canonical blocker kinds are:

- `BaseVehicle`, with a controller-component fallback for unusual drivable mod
  entities;
- `ChimeraCharacter`;
- another physical `IEntity`; or
- a terrain or world collision for which no removable `IEntity` exists.

There is no formal "engine/system entity" blocker class. MotorPool instead
keeps a narrow protected set containing its own pad marker, authoring entities,
query helpers, validation prefab, currently materializing vehicle, and
presentation anchors. These are excluded before blocker classification.

Queries can return a child, proxy, turret, attachment, or other member rather
than the entity that should own state. Canonicalization therefore proceeds in
this order:

1. Walk parents only far enough to find a recognized `BaseVehicle` or
   `ChimeraCharacter`.
2. Deduplicate all hits by that recognized root.
3. For a generic entity, find the nearest dynamically spawned ancestor that
   owns replication or a consuming-mode cleanup adapter.
4. Stop immediately before a protected or map-loaded ancestor. Never use
   `GetRootParent()` blindly as a deletion target.

Track the canonical entity ID, first and last observed times, current regions,
damage manager, destroyed state, MotorPool ownership, and resolved cleanup
target. A target leaving the buffer ends its damage contribution. Its
target-specific hard-delete dwell time resets; the pad's latched lifecycle does
not.

Pad enforcement may affect an unowned dynamic blocker because its scope is an
explicitly authored hazard volume. That does not make the blocker
MotorPool-owned.

## Fallback hard cleanup

An optional global fallback may delete a remaining dynamic blocker after a
configured maximum duration. It never authorizes deletion of engine/system,
static-map or terrain entities. It should be disabled by default, and
destructive handling of unknown external blockers defaults to never.

`IEntity.IsLoaded()` is the relevant provenance check: it is `true` for
entities loaded from the map and `false` for dynamically spawned entities. This
is different from `EntityFlags.STATIC`, which is a scene-linking, mostly-static
hint and can also be present on runtime entities.

The hard cleanup rules are:

- authority only;
- globally disableable;
- idempotent;
- never target an entity for which `IsLoaded()` is true;
- never target terrain or world geometry;
- never target the protected MotorPool set;
- never delete an unresolved hierarchy or a generic target whose resolved root
  spans far outside the pad's cleanup envelope; and
- never recursively delete a hierarchy containing a living character.

If a dynamic target is safe to remove, use
`SCR_EntityHelper.DeleteEntityAndChildren()`. It wraps
`RplComponent.DeleteRplEntity(entity, false)`, so an authority call removes the
replicated entity physically on server and proxies. Recognized building roots
should prefer `SCR_EntityHelper.DeleteBuilding()` or a consuming game mode's
building adapter so interior entities and mode bookkeeping are handled.

If the global fallback is disabled, or a target fails a deletion safety guard,
the pad remains unavailable and emits a stable diagnostic instead of pretending
to be clean. A terrain or map-loaded obstruction fails loaded-world validation;
if one unexpectedly appears after startup, the pad faults rather than trying to
delete part of the map.

## Spawn protection

After materialization MotorPool applies collision and damage protection to the
vehicle and its passengers, with movement-gated expiry and safe restoration.
Protection lasts until a time `N` after the vehicle first moves away from its
spawn point.

Its validation needs two clients for the driver and passenger. A test adapter
creates two temporary collision gates, drives the exact production prefab with
physics velocity rather than teleportation, injects damage through
`DamageManager.HandleDamage()`, records raw evidence, and removes all test
entities.

The core case proves that:

- an unprotected control reaches but cannot cross the first gate;
- an unrelated unprotected vehicle remains solid and damageable while the
  MotorPool vehicle is protected, catching world-wide interaction changes;
- waiting longer than `N` while stationary does not latch movement or expire
  collision or damage protection;
- spawn-relative movement crosses the threshold exactly once;
- the protected vehicle crosses the first gate before movement plus `N` while
  retaining terrain support and both occupants;
- deterministic damage changes the unprotected controls, changes neither the
  protected vehicle nor its passengers, and works again after expiry;
- collision is restored before the vehicle reaches the second gate; and
- original collision behavior and pre-existing damage-handling states are
  restored before cleanup.

The second case expires protection while the vehicle overlaps a gate. The
implementation may defer restoration, separate the bodies, or relocate safely,
but it must not create a destructive impulse, damage or eject occupants, or
leave collision or damage handling disabled afterward.

`HitZone.SetHealth()` is not a valid immunity probe because it bypasses normal
damage handling. The test adapter must use the manager path, and MotorPool's
own cleanup and destruction must explicitly honor active spawn protection
before using any forced-health or deletion path.

### Ghost physics bodies

[`Physics.CreateGhostEx()`](https://community.bistudio.com/wikidata/external-data/arma-reforger/EnfusionScriptAPIPublic/interfacePhysics.html#a20a3741523328a68bee5cd333b4eb2f8)
creates a custom overlap-only physics body. Vanilla `SCR_SectorSpawn` uses one
as a box sensor and receives touch and contact events without making the box a
solid obstacle. Ghost means physics sensor, not invisible or transparent.

Ghost bodies are appropriate for MotorPool's spawn, exit, and buffer sensors.
They are not a switch that converts an existing vehicle into noclip: replacing
a vehicle's dynamic body would discard its normal mass, suspension, wheels,
rotors, and drivetrain behavior. Temporary vehicle noclip must retain the real
vehicle body and suppress selected interactions; a separate child ghost may be
used when overlap reporting is still required.

## Physical queries

Pad selection, the final authority-side physical query, and materialization
form one operation. Compilation resolves inheritance and validates the five
thresholds, curve values, derived region containment, unique keys and vehicle
references. Loaded-world startup validation checks every enabled pad against
every allowed vehicle and rejects authored terrain or static obstructions; only
a loaded world can prove terrain and obstruction fit, so a failure there fails
the validation mission and production server startup alike.

- Use `BaseWorld.QueryEntitiesByOBB()` to enumerate entity candidates touched
  by the oriented spawn volume.
- Use `TraceOBB` with `BaseWorld.TracePosition()` and
  `TraceFlags.ENTS | TraceFlags.WORLD | TraceFlags.OCEAN` for physical
  penetration. `TraceFlags.WORLD` is what detects terrain; an entity query
  cannot return terrain.
- Use query flags broadly enough to include static-flagged and dynamic
  entities, then classify map provenance with `IsLoaded()`. `NO_PROXIES`
  reduces duplicate child hits, but canonical deduplication is still required.
- Exclude MotorPool's own authoring and runtime helpers and the explicit
  validation subject through `TraceParam.Exclude` or `ExcludeArray`.
- For a ground-contact vehicle, terrain or a road directly under its contact
  plane is required support, not an obstruction. Accept a small authored
  support slab and fail only when terrain or loaded geometry intrudes into the
  vehicle clearance volume above that tolerance.
- For an airborne exact transform, any world or entity intrusion into the
  inflated vehicle volume fails.

A blanket "terrain detected" test would reject every valid ground pad, and a
blanket "static entity detected" test would reject pads on roads or concrete
slabs. Support-surface traces and obstruction-volume traces must be separate.

The strongest development validator is an explicit test mode that spawns one
real validation prefab at a time, waits for initialization and physics, checks
its actual bounds and contact policy, removes it, and fails the run on any
mismatch. Production startup may use conservative profile volumes; test mode
proves that those profiles match the real prefab.

## Checks

When enforcement is built, its validation covers:

- valid ground support versus terrain intrusion;
- a map-loaded object in the spawn volume causing startup failure;
- each allowed vehicle fitting and one deliberately oversized vehicle failing;
- a vehicle leaving before `damageStart` and the clock decaying;
- repeated exit and re-entry accumulating warning time;
- a post-`damageStart` exit proving the cycle stays latched while its effect is
  removed outside the buffer;
- vehicle damage ramp, native destruction, wreck linger, cleanup, and ready;
- an on-foot player or bot and an in-vehicle character deduplication case;
- a wreck or corpse present before a cycle entering cleanup-only handling;
- a dynamically spawned generic prop or buildable with and without a damage
  manager;
- global fallback deletion disabled;
- a map-loaded entity and terrain never becoming deletion targets;
- overlapping buffers choosing one maximum damage contribution;
- occupant-safe wreck removal;
- final pre-spawn collision rejection after startup validation passed; and
- both spawn-protection cases above.

## References

Engine API:

- [BaseWorld queries and `TracePosition`](https://community.bistudio.com/wikidata/external-data/arma-reforger/EnfusionScriptAPIPublic/interfaceBaseWorld.html)
- [`TraceOBB` oriented collision shape](https://community.bistudio.com/wikidata/external-data/arma-reforger/EnfusionScriptAPIPublic/interfaceTraceOBB.html)
- [`TraceFlags` and `EQueryEntitiesFlags`](https://community.bistudio.com/wikidata/external-data/arma-reforger/EnfusionScriptAPIPublic/group__World.html)
- [`Physics`, including entity/geometry layers and `CreateGhostEx()`](https://community.bistudio.com/wikidata/external-data/arma-reforger/EnfusionScriptAPIPublic/interfacePhysics.html)
- [`PhysicsWorld.SetInteractionLayer()` world-matrix scope](https://community.bistudio.com/wikidata/external-data/arma-reforger/EnfusionScriptAPIPublic/interfacePhysicsWorld.html)
- [`PhysicsBlock` pairwise collision suppression](https://community.bistudio.com/wikidata/external-data/arma-reforger/EnfusionScriptAPIPublic/interfacePhysicsBlock.html)
- [`Math.Pow()`, `Math.E`, and angle conversion constants](https://community.bistudio.com/wikidata/external-data/arma-reforger/EnfusionScriptAPIPublic/interfaceMath.html)
- [`IEntity`, including `IsLoaded()` and hierarchy APIs](https://community.bistudio.com/wikidata/external-data/arma-reforger/EnfusionScriptAPIPublic/interfaceIEntity.html)
- [`BaseVehicle` and its damage manager](https://community.bistudio.com/wikidata/external-data/arma-reforger/ArmaReforgerScriptAPIPublic/interfaceBaseVehicle.html)
- [`ChimeraCharacter`, including `IsInVehicle()`](https://community.bistudio.com/wikidata/external-data/arma-reforger/ArmaReforgerScriptAPIPublic/interfaceSCR__ChimeraCharacter.html)
- [`DamageManagerComponent`, including damage-handling state and hierarchy hit zones](https://community.bistudio.com/wikidata/external-data/arma-reforger/ArmaReforgerScriptAPIPublic/interfaceDamageManagerComponent.html)
- [`SCR_DamageManagerComponent.Kill()` and default-hit-zone helpers](https://community.bistudio.com/wikidata/external-data/arma-reforger/ArmaReforgerScriptAPIPublic/interfaceSCR__DamageManagerComponent.html)
- [`HitZone.SetDamageOverTime()`](https://community.bistudio.com/wikidata/external-data/arma-reforger/ArmaReforgerScriptAPIPublic/interfaceHitZone.html)
- [`SCR_VehicleDamageManagerComponent` destruction invokers](https://community.bistudio.com/wikidata/external-data/arma-reforger/ArmaReforgerScriptAPIPublic/interfaceSCR__VehicleDamageManagerComponent.html)
- [`SCR_EntityHelper` deletion helpers](https://community.bistudio.com/wikidata/external-data/arma-reforger/ArmaReforgerScriptAPIPublic/interfaceSCR__EntityHelper.html)
- [`RplComponent.DeleteRplEntity()` authority semantics](https://community.bistudio.com/wikidata/external-data/arma-reforger/ArmaReforgerScriptAPIPublic/interfaceRplComponent.html)
- [Multiplayer scripting and replication roles](https://community.bistudio.com/wiki/Arma_Reforger%3AMultiplayer_Scripting)
- [`Instigator` construction](https://community.bistudio.com/wikidata/external-data/arma-reforger/ArmaReforgerScriptAPIPublic/interfaceInstigator.html)

Local sources:

- `RainbowVeil/Scripts/Game/Rules/RV_RuleVehicleEffectsComponent.c` applies
  default-hit-zone `TRUE` DOT with baseline preservation, authority checks,
  and replicated feedback anchors.
- `RainbowVeil/Scripts/Game/Rules/RV_RuleBleedComponent.c` creates native
  bleeding, finds cloned effects, preserves the baseline, and terminates the
  effect.
- `VoroDeploy/Scripts/Game/VDEP_GroundValidator.c` separates terrain height,
  world and entity traces, support resolution, and body clearance.
- Roadblock Runners' former pad code, removed with the mode, covers oriented
  blocker queries, queue transaction behavior, and occupant-safe cleanup:

```powershell
git show 950348b^:addons/modes/RoadblockRunners/Scripts/Game/RR_VehiclePadEntity.c
git show 950348b^:addons/modes/RoadblockRunners/Scripts/Game/RR_VehicleSpawnComponent.c
```
