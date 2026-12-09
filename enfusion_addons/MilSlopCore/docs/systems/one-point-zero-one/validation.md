# OnePointZeroOne Validation

The OnePointZeroOne validation gate.

The fixtures live in Everon's test project, `MilSlopTestContent`; run them
under its `.gproj`. All running-game fixtures inherit the small, quick-loading:

```text
{A701424D70022078}worlds/MP/MpTest/MpTest_Basic.ent
```

The fixtures and matrices below are regression guards on behavior already
observed working with a live client. They run after a feature works, not while
it is being written, and a green matrix never qualifies new behavior. Rendered
identity - running-world rendering, exact forced selection, respawn
application, reconnect restoration, and lifecycle-boundary
reapplication - is judged by a reviewer watching it. See the shared
[validation rule](../../../../../../docs/development/validation.md).

A fixture can encode the bug. `MigrateRuntimeIdentity` once kept the interim
local-session profile and discarded a profile already retained under the
backend key, so a returning player's appearance silently changed on every
reconnect that resolved through the local placeholder - and the binding
fixture's assertions codified that reroll as correct, so rerunning it would
never have caught the defect. Check what an assertion is asserting before
trusting a green run.

## OPZO-BUILD-001 - Project boundary

**Contract:** Mil Slop Core, Mil Slop: Everon and Mil Slop Content
keep the dependency boundaries documented in the
[README](README.md#projects-and-dependencies). No production resource
references an OPZO test catalog, component, or world.

**Method:**

1. Build `ArmaAssets/MilSlopContent/MilSlopContent.gproj`, requiring a
   fresh resource database and no reference to a Mil Slop script class.
2. Build `milslop/enfusion_addons/MilSlopCore/addon/MilSlopCore.gproj` without Content
   mounted, requiring no script/compiler error and no Content resource.
3. Build `milslop/enfusion_addons/MilSlopEveron/addon/MilSlopEveron.gproj`, requiring
   every catalog resource to resolve.
4. Run static validation against each project and reject unexpected
   dependencies, cross-project implementation references, missing metadata,
   invalid prefabs, or unresolved resources.

## OPZO-SELECT-001 - Integer shares and profile selection

**Contract:** Gender selection uses integer shares only. Each value is in
`[0, 1000000]`, both cannot be zero, and the draw range is `[0, MEN + WOMEN)`.
Selection never escapes the selected gender's sealed profile pool. The
reserved default policy and every named policy are validated at startup, and
a retained identity records the exact policy key and share pair used for its
first selection.

**Method:** Run `OPZO_BodyIdentityTestSuite` through both forced-gender runtime
fixtures. Require all deterministic boundary cases to pass before either
fixture may report success.

The deterministic suite covers:

- valid, empty, whitespace-containing, and oversized policy keys;
- default `101:100`, even `1:1`, men-only `1:0`, and women-only `0:1`;
- both negative positions, both excessive positions, both-zero, and maximum
  valid shares;
- a missing JSON member retaining an invalid sentinel;
- every default and maximum draw boundary; and
- valid and invalid profile-index boundaries.

The runtime fixture additionally authors deterministic `test.men` and
`test.women` policies. It verifies policy discovery and defensive copies,
connection-policy binding, policy-aware player and bot selection, missing-key
rejection, selection metadata, and the rule that a later policy request does
not reroll an existing mapping.

## OPZO-STARTUP-001 - Fail-closed preflight

**Contract:** An authoritative scenario contains exactly one valid
`OPZO_BodyIdentityComponent`. Any component, settings, catalog, profile, or
resource error logs a fatal reason and terminates the scenario before the
service can become ready or accept players.

Both genders require at least one applicable profile even when that gender's
share is zero.

**Method:** Start each isolated negative fixture in a dedicated process and
require:

- the fixture's exact expected reason;
- `OnePointZeroOne Identity: FATAL startup preflight failed`;
- the startup-abort diagnostic;
- a natural process exit;
- no `READY` record;
- no accepted connection;
- no fixture FAIL record; and
- no Virtual Machine exception.

The matrix is:

| Case | Invalid condition |
| --- | --- |
| Zero component | No OPZO component on the authoritative game mode |
| Duplicate component | Two OPZO components |
| Shares both zero | Authored `MEN=0`, `WOMEN=0` |
| Share out of range | Authored share greater than `1,000,000` |
| Settings schema | Present override has an unsupported schema or missing required structure |
| Settings non-integer | Present override contains a fractional share |
| No catalogs | Empty consumer catalog registration list |
| Duplicate catalog | Same catalog resource registered twice |
| Wrong catalog root | Resource does not deserialize as `OPZO_BodyIdentityCatalog` |
| Catalog schema | Catalog schema is unsupported |
| Invalid gender | Profile gender is neither `MEN` nor `WOMEN` |
| Invalid profile | Required profile metadata is invalid |
| Invalid resource | Head or body resource is unresolved |
| Wrong resource kind | Resource exists but is not a mesh-bearing entity prefab |
| Men missing at zero share | No applicable men's profile while `MEN=0` |

## OPZO-RUNTIME-001 - Application and runtime state

**Contract:** OnePointZeroOne retains state by an opaque host-supplied
identity, applies the selected profile through an idempotent reconciliation
path at spawn and possession boundaries, repairs the current binding during
spawn finalization, and does not run a recurring repair loop.

**Fixtures:**

| Branch | Resource | Shares |
| --- | --- | --- |
| Women | `{25C334183474A8F7}Worlds/Testing/OPZO_BodyIdentityValidation/OPZO_BodyIdentityValidation.ent` | `0:1` |
| Men | `{7C3AE84D12B64F90}Worlds/Testing/OPZO_BodyIdentityValidationMen/OPZO_BodyIdentityValidationMen.ent` | `1:0` |

**Method:** Each fixture must:

1. Reach service readiness with a controlled player entity.
2. Prove the forced gender and exact sealed profile resources.
3. Prove `GetIdentity` returns a defensive copy.
4. Inject a finalization mismatch and prove finalization idempotently repairs
   the entity from the current binding.
5. Deliberately overwrite head/body, wait longer than the former polling
   interval, and prove no recurring repair occurred.
6. Restore through the production `ApplyIdentity` API.
7. Possess a replacement entity and return to the main entity through the real
   player-controller API, proving application occurs inside both
   pre-possession boundaries.
8. Exercise individual and all-player resets.
9. Kill the main body and use the production respawn path to prove a queued
   reset is consumed only after death and during respawn preparation.
10. Run both read-only validation APIs over retained and applied state.
11. Exercise identity-first and entity-first ordering, duplicate revision
    idempotence, stale revision rejection, disconnect/reused-player-ID
    generation rejection, and local-to-backend rekeying without rerolling.

```text
OnePointZeroOne Validation: PASS ... integerShares=1 opaqueIdentityState=1
connectionBinding=1 defensiveCopies=1 finalizeReconciled=1
noPeriodicRepair=1 prePossession=1 resetResultBranches=1
resetAllConnectedAndDisconnected=1 queuedResetPreservesIdentity=1
individualNextRespawn=1 nextRespawnDeathGate=1 readOnlyChecks=1 runtimeOnly=1
```

The separate binding marker must report identity-first, entity-first,
backend-profile restoration, first-upgrade rekeying, stale-generation/revision
rejection, and duplicate event idempotence:

```text
OnePointZeroOne Connection Binding Validation: PASS identityFirst=1
entityFirst=1 backendProfileRestored=1 firstUpgradeRekeyed=1
staleGenerationRejected=1 staleRevisionRejected=1 duplicateEventIdempotent=1
```

The local-to-backend upgrade preserves without rerolling in both directions:
a profile already retained under the backend key is the returning player's
server-lifetime appearance and wins the migration, while a first-time upgrade
rekeys the connection's local-session roll unchanged. The fixture forces the
seeded backend profile to differ from the local roll so restoration cannot
pass by coincidence. The deliberate-overwrite probe still prevents a
timer-based repair from being mistaken for lifecycle application.

## OPZO-RESET-001 - Reset semantics

**Contract:**

- A queued reset survives a living disconnect and reconnect. The server
  consumes it when spawning a new character after the main body's death.
- Reset-all includes every retained mapping, including disconnected players.
- A reset with no eligible different profile reports `NO_ALTERNATIVE` without
  mutating state or pending flags.

**Method:** Use the two full runtime fixtures for successful paths and:

```text
{0B3A26F0855B42A7}Worlds/Testing/OPZO_NoAlternativeValidation/OPZO_NoAlternativeValidation.ent
```

for the no-alternative paths. The latter exposes one profile per gender,
forces women, and checks individual and bulk resets against connected and
disconnected identities.

```text
OnePointZeroOne NoAlternative Validation: PASS
individualNextRespawn=1 resetAllNextRespawn=1 unchangedStateAndPending=1
```

## OPZO-RECONNECT-001 - Reconnect and process lifetime

**Contract:** When the identity authority supplies the same opaque backend
identity after reconnect, the running authoritative server process restores
the exact retained cosmetic profile even if the engine gives the connection a
different numeric `playerId`. This includes a reconnect that resolves through
an interim local-session identity before upgrading to the backend key: the
retained backend profile wins the migration and the interim local roll is
discarded. A living character keeps its queued reset. A new server process starts with zero
retained mappings. OPZO does not make an authentication claim itself.

**Fixtures:**

| Scope | Resource |
| --- | --- |
| Local network/lifecycle surrogate | `{83BD0E526F1D4E65}Worlds/Testing/OPZO_LocalReconnectValidation/OPZO_LocalReconnectValidation.ent` |
| Backend-authority gate | `{A3C219F49612401A}Worlds/Testing/OPZO_AuthenticatedReconnectValidation/OPZO_AuthenticatedReconnectValidation.ent` |

Both fixtures use a test-only authority adapter and OPZO's production
opaque binding API. The local fixture supplies the explicit local-session UUID
`00bbbddd-0000-4000-8000-000000000001`. The backend fixture requires the
adapter to resolve a non-placeholder engine identity before making a backend
reconnect claim.

**Method:**

1. Start a fresh dedicated-server process and require
   `freshProcessEmpty=1 retained=0`.
2. Join with a graphical client and wait for an applied identity.
3. Queue a reset while the character is living.
4. Disconnect and require the exact opaque key, profile, and pending state to
   remain in the server map.
5. Join again from a separate client process and require the exact profile and
   applied resources without consuming the queue.
6. Stop the server, start another process, and again require zero retained
   mappings.

The backend gate repeats that sequence with the authority resolving the same
real Game Identity. Numeric `playerId` values are connection diagnostics only;
a numeric change is not substituted for an opaque-key comparison.

The local fixture is the network and lifecycle surrogate. The backend Game
Identity and Workshop gate cannot run until publication.

A passing run emits:

```text
OnePointZeroOne Runtime Restart Validation: PASS freshProcessEmpty=1 retained=0
OnePointZeroOne Reconnect Validation: PASS backendRequired=0
stableIdentity=1 nonPlaceholder=0 exactIdentityMapping=1 pendingReset=1
livingDisconnect=1 numericPlayerIdChanged=1 firstPlayerId=1
reconnectPlayerId=2
```

That establishes the real transport disconnect and reconnect path, retained-map
behavior, queued-reset behavior, numeric-ID independence, pre-possession
application, and process-local lifetime.

An unpublished local `-server` session does not supply the external client with
a backend Game Identity, which is why the local fixture is deliberately
synthetic and reports `nonPlaceholder=0`. The distribution-realistic dedicated
`-config` flow resolves add-ons from Workshop and does not support locally
loaded unpublished add-ons, so it needs a published Mil Slop Core and a
private Workshop upload of Test Content, which carries the scenario. Run it with
[its server config](../../../../../../EnfusionMods/tools/MilSlop/OPZO_AuthenticatedReconnect.server.json). A local pass claims no backend-authenticated scope and
no Workshop delivery. The
backend gate closes only when the authority reports `backendRequired=1`,
`nonPlaceholder=1`, and the same opaque backend identity before and after
reconnect.

## OPZO-BOT-IDENTITY-001 - Persistent bot cosmetics

This case covers the separate server-owned bot identity API described in the
[README](README.md#server-owned-bot-identities). It does not extend
the human connection-binding API to bots.

**Contract:** A consumer-owned stable bot key selects one runtime cosmetic
mapping in a store separate from player profiles. Replacing the physical actor
for that same logical bot reapplies the exact head and body. A temporarily
dormant bot slot retains its mapping when it is activated again. Player
connection changes and queued respawns preserve both bot mappings.

**Method:**

1. On the authoritative server, register two distinct namespaced bot keys and
   require two valid retained bot mappings.
2. Apply the first key to a bot actor and verify its exact head and body with
   a read-only check.
3. Destroy or retire that actor, create a replacement actor for the same key,
   and require the identical retained profile and applied resources.
4. Make that logical bot slot dormant, reactivate it, and repeat the exact
   resource check.
5. Bind a player, disconnect, reconnect, and queue a respawn reset. Verify both
   bot mappings retain their original profiles.
6. Verify malformed and empty bot keys are rejected. Also supply one valid bot
   key to the opaque player API and prove the player and bot stores remain
   independent rather than relying on namespace classification.

**Pass condition:** One server-owned bot API path reports a separate store,
exact replacement application, dormant-slot reuse, and no player-lifecycle
cross-talk. The evidence must identify the bot keys only through safe
diagnostic hashes or controlled fixture labels.

