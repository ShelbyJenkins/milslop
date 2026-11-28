# OnePointZeroOne

OnePointZeroOne (OPZO) is the Mil Slop Core system that assigns a curated
head-and-body profile to an opaque player identity on the authoritative
server. It owns cosmetic selection, lifecycle application, and reset behavior;
the host integration owns player authentication, identity resolution, and
connection lifecycle.

Player identity state is runtime-only. A disconnect and reconnect to the same
running server process restores the same selection. Restarting the server
process begins with no player identity state.

[validation.md](validation.md) owns the checks. Identity behavior is
established by observing it with a live client; the fixtures guard it
afterward.

## Projects and dependencies

OPZO spans three Enfusion projects:

- **Mil Slop Core** (`8B5098845F376FFD`) holds the OPZO scripts and the
  convenience game-mode prefab. It registers no catalog.
- **Mil Slop: Everon** (`2B1C8E0B26D77770`) holds the Mil Slop catalog
  and registers it on its game modes. Its test project holds the OPZO test
  worlds.
- **Mil Slop Content** (`D0CE60ED04C28ACD`, under `ArmaAssets/`) holds the
  heads, bodies, hair, and women characters the catalog references.

Each project's `.gproj` declares its own dependency list; read it there rather
than from a copy here.

Core depends on neither of the others, and Content depends on no Mil Slop
project. A catalog, or a game mode carrying the OPZO component, belongs to Core
or to a project that depends on Core.

Any addon that directly references a catalog, head, or body resource must
declare the addon that owns that resource. Those dependencies must be
available to both server and clients. OPZO does not discover, download, or
activate content providers.

The test worlds exercise the same registration surface as a production game
mode. No production resource references their catalogs or components.

## Integration

Add exactly one `OPZO_BodyIdentityComponent` to the authoritative
`SCR_BaseGameMode`.

OPZO is an active game-mode dependency: loading Mil Slop Core without an
OPZO component is an invalid configuration, as is adding more than one
component. Both cases abort authoritative scenario startup.

A game mode may inherit from or place:

```text
{1D120F2EDEE0E9E6}Prefabs/MP/Modes/OPZO_GameMode.et
```

That prefab already contains one configured component but registers no
catalog. Register at least one with both genders, such as Everon's Mil Slop
catalog:

```text
{B54D325FC0492911}Configs/OPZO_BodyIdentityCatalog.conf
```

It is a convenience base, not a complete playable mission or an identity
authority. Do not add a second OPZO component when using it. A production
composition must also supply a server-side identity adapter; Mil Slop uses
a SaltLine-backed adapter.

A game mode that does not inherit it configures its own component with:

- integer **Men Share** and **Women Share** values;
- the optional profile-settings toggle and path;
- one or more `OPZO_BodyIdentityCatalogRegistration` entries.

At least one catalog is required, and the merged catalogs must contain at
least one applicable men's profile and one applicable women's profile.

Other gameplay systems must not overwrite the selected head or body after an
OPZO lifecycle application and expect a background repair. If a consumer
intentionally changes either resource, it can call `ApplyIdentity` at its own
explicit lifecycle point.

## Identity authority boundary

OPZO does not authenticate a player, call
`SCR_PlayerIdentityUtils.GetPlayerIdentityId`, subscribe to BI audit results,
classify UUID namespaces, or kick a connection. It accepts a nonempty opaque
identity string from a trusted server integration and uses the exact supplied
string as its cosmetic-profile key.

SaltLine is the production identity authority used by this repository. It:

- registers the transient engine `playerId` as an `SL_Connector`;
- allocates a monotonically increasing connection generation;
- asynchronously resolves and normalizes the engine Game Identity;
- labels the identity `LOCAL_SESSION` or `BACKEND_GAME_IDENTITY`;
- rejects duplicate live identities and arbitrary identity-to-identity
  reassignment;
- authorizes only the trusted `LOCAL_SESSION -> BACKEND_GAME_IDENTITY`
  transition; and
- migrates match history and active rejoin reservations before notifying
  consumers.

The game-mode adapter passes only `playerId`, connection generation, identity
revision, and opaque identity strings to OPZO. Identity scope remains a
SaltLine concern. OPZO exposes this binding surface:

```text
BeginPlayerConnection(playerId, connectionGeneration)
BindPlayerIdentity(playerId, connectionGeneration, identityRevision, identityId)
RebindPlayerIdentity(playerId, connectionGeneration, identityRevision, previousId, currentId)
UnbindPlayerConnection(playerId, connectionGeneration)
BindPlayerEntity(playerId, connectionGeneration, entity, isSpawnEntity)
```

Generation and revision checks make duplicate events idempotent and reject
late callbacks for a disconnected connection or a reused numeric `playerId`.
An integration must call `BeginPlayerConnection` before binding identity.

Workbench's `00bbbddd-*` UUID is a valid SaltLine `LOCAL_SESSION` identity. It
is useful for local-session behavior but is not evidence of backend
authentication or production reconnect identity. If SaltLine later resolves a
backend Game Identity for that connector, it emits the trusted transition and
OPZO rekeys the existing cosmetic profile without selecting again.

## Server-owned bot identities

Bot identity support is server-authoritative and separate from player
connection bindings. A bot uses a logical server-owned key and never enters
the human connection lifecycle.

The API keeps bot mappings in a distinct, server-owned namespace.
A consumer supplies a stable, namespaced bot key such as
`rr:bot:team-1:slot-3`; it is never accepted from a client and has no audit or
network-authentication meaning. The API is:

```text
EnsureBotIdentity(botKey)
EnsureBotIdentityForPolicy(botKey, policyKey)
GetBotIdentity(botKey)
ApplyBotIdentity(botKey, character)
RetireBotIdentity(botKey)
```

These operations are separate from `EnsureIdentity`, `GetIdentity`,
`ApplyIdentity`, and player reset operations so player-only behavior cannot
accidentally mutate bot state. Bot identities do not use player connection
events or the player's respawn queue.

On first use, OPZO selects and retains one head-and-body mapping for the bot
key. A consumer calls `ApplyBotIdentity` whenever it creates a bot actor or
replaces a dead one. Removing an actor does not remove the mapping: a dormant
logical bot slot can later return with the same appearance. Call
`RetireBotIdentity` only when that logical slot is permanently removed. The
mapping remains runtime-only and is cleared on server-process restart unless a
future persistence feature explicitly says otherwise.

OPZO does not depend on Salt Line. A Salt Line consumer may pass its stable
bot slot key to OPZO, but Salt Line continues to own team population and OPZO
continues to own only cosmetic selection and application.

## Runtime identity lifecycle

OnePointZeroOne owns two kinds of in-memory state:

```text
playerId + connectionGeneration
    -> current opaque identity + entity + applied revisions

opaque player identity
    -> policy key + selection-share snapshot
       + gender + profile ID + head + body + pending-reset state
```

For a bound player, the server:

1. Restores the existing mapping when that opaque identity is already known.
2. Otherwise selects a gender and profile and retains the new mapping.
3. Applies that exact profile to the player's relevant character entities.

Disconnect removes only the transient connection and entity observations. The
opaque identity mapping remains, including a queued reset. Rebinding the same
identity to the same running server process therefore restores the same
gender, profile ID, head, body, and pending-reset state.

The map exists only in memory. A server-process restart starts empty.
OnePointZeroOne performs no identity-state file reads or writes and exposes no
identity-state import or export API.

The optional settings JSON described below configures relative shares only; it
does not contain player state.

## Application boundaries

Identity and entity arrival are order-independent:

- identity first: OPZO retains the binding and applies when an entity arrives;
- entity first: OPZO permits the spawn, remembers the entity, and applies when
  the adapter supplies identity;
- identity transition: OPZO rekeys without rerolling and reapplies if an
  entity is present; and
- disconnect first: generation checks reject a late identity callback.

`PreparePlayerEntity_S` returns `false` only when its base implementation
fails. Missing OPZO readiness, binding, or identity never rejects a spawn.
Preparation, spawn finalization, and possessing-manager callbacks all call the
same idempotent reconciliation path when they observe an entity.

Identity normally resolves before preparation, so the selected profile is
applied before possession. If it resolves later, a short vanilla-appearance
window is possible; OPZO favors a successful spawn over authentication-based
spawn rejection. A product requiring a no-pop presentation must implement a
short bounded barrier in its spawn coordinator, not inside OPZO.

There is no timer, polling loop, or recurring `500` millisecond reconciliation.
A later overwrite remains visible until another explicit application boundary
or a consumer call to `ApplyIdentity`.

Bot identities have no engine player lifecycle callback. Their consumer must
explicitly call `ApplyBotIdentity` after every bot spawn or actor replacement.
As with player application, the target character must have an
`SCR_CharacterIdentityComponent` with a mutable visual identity.

## Relative gender shares

Gender selection uses symmetric integer shares. The component defaults are:

```text
MEN   = 101
WOMEN = 100
```

For a new mapping:

```text
total = MEN + WOMEN
draw  = random integer in [0, total)

MEN   when draw < MEN
WOMEN otherwise
```

The defaults preserve the `1.01:1` relationship: approximately `50.2488%`
men and `49.7512%` women. Profile counts do not alter gender probability.

Each share must be an integer from `0` through `1,000,000`, inclusive. Both
cannot be zero. `1:1` is even, `1:0` forces men, and `0:1` forces women.

### Named selection policies

A scenario that needs different ratios for different teams may author
`SelectionPolicies` on `OPZO_BodyIdentityComponent`. Each
`OPZO_BodyIdentitySelectionPolicy` entry has:

- a nonempty, whitespace-free `PolicyKey` of at most 64 characters;
- a `MenShare`; and
- a `WomenShare`.

The component always creates a reserved `default` policy from the active
component or profile-JSON shares. Authored keys must be unique and cannot use
`default`. Every policy is validated and sealed during startup; an invalid
key, duplicate key, or invalid share pair fails initialization.

The usual adapter sequence for a human connection is:

```text
service = OPZO_BodyIdentityComponent.GetInstance()
require service.IsReady()
require service.HasSelectionPolicy(teamPolicyKey)
require service.SetConnectionSelectionPolicy(playerId, teamPolicyKey)
require service.BeginPlayerConnection(playerId, connectionGeneration)
require service.BindPlayerIdentity(
    playerId,
    connectionGeneration,
    identityRevision,
    opaqueIdentityId)
```

The adapter must set the connection policy before OPZO first creates that
identity's mapping. A trusted server integration may instead call
`EnsureIdentityForPolicy(opaqueIdentityId, policyKey)` directly when it does
not need the connection/entity state machine.

For a logical bot, call
`EnsureBotIdentityForPolicy(botKey, policyKey)` before
`ApplyBotIdentity(botKey, character)`.

A policy affects only the first selection for an opaque player identity or bot key.
Supplying a different policy later does not reroll an existing mapping. The
retained state records the selected policy key and its MEN/WOMEN share
snapshot, and resets continue to use that snapshot. This preserves identity
stability if a player later changes teams or an authored policy is edited.

### Optional server settings

With **Load Profile Settings** enabled, the server checks:

```text
$profile:OnePointZeroOne/body-identity-settings.json
```

An absent file leaves the component-authored values active. A present file is
a complete schema-version `1` document no larger than 16 KiB:

```json
{
  "schemaVersion": "1",
  "genderShares": {
    "MEN": 101,
    "WOMEN": 100
  }
}
```

Both uppercase members are required. Invalid JSON, an unsupported schema,
missing members, non-integer values, out-of-range values, an invalid file
size, or two zero shares aborts startup. A present invalid override never
silently falls back to component values.

The JSON changes only the reserved `default` policy. Named policies remain
component-authored.

## Catalogs

An `OPZO_BodyIdentityCatalog` is a schema-version `1` `.conf` resource with a
flat `m_aProfiles` collection. Each `OPZO_BodyIdentityProfile` declares:

- `m_eGender`: `MEN` or `WOMEN`;
- `m_sProfileId`: a nonempty, globally unique stable ID of at most 64
  characters;
- `m_sDisplayName`: optional diagnostic metadata of at most 128 characters;
- `m_rHead`: a valid mesh-bearing entity prefab;
- `m_rBody`: a valid mesh-bearing entity prefab;
- `m_rOutfitBody`: an optional body prefab that her garments go over;
- `m_rSwimsuitBody`: an optional body prefab in swimwear alone; and
- `m_aGarments`: optional mesh-bearing garment prefabs.

A character that already wears any profile's outfit body gets the outfit
body of the profile it is given; every other character gets `m_rBody`. Mil
Slop's women wear their black-swimsuit bodies this way in the Mil Slop
characters and their underwear bodies in every other character OPZO dresses.
Everon's party guests take the swimsuit body, whose swimsuit takes a color,
from the catalog themselves.

After inventory initialization, the server replaces worn garments with fitted
variants of the same parent prefab. Pocket contents that cannot transfer stay
in the dropped garment. `GetOnGarmentReplaced()` lets the host carry its tint across.

Startup rejects duplicate catalog registrations, duplicate profile IDs, and
unloadable head, body, outfit body, swimsuit body, or garment models, including
separate worn models.

Both genders must have at least one applicable profile even when one gender's
share is zero. A zero share prevents selection; it does not excuse missing or
invalid content.

Stable profile IDs identify retained mappings during the running process.
Catalogs are validated again from scratch in a later process, which begins
with no player mappings.

Everon's Mil Slop catalog references Mil Slop Content's heads and bodies.
A new character's models and prefabs go in Content; its profile entry goes in
the catalog.

## Reset behavior

`ResetIdentity(playerIdentityId)` queues a reset for the next respawn after
the main body's death. At character creation, the host uses one selected
profile for the body and outfit. A reset queued after selection waits for
a later respawn. If the connection upgrades to an account with a different saved
gender, the dressed character keeps its profile until a fresh character spawns.

Disconnecting and reconnecting while the character is still living does not
consume the queue. Possession changes, identity rebinding, and direct
`ApplyIdentity` calls also leave it queued.

A reset requires another eligible profile under the identity's saved
selection policy. Otherwise it returns `NO_ALTERNATIVE` and preserves the
profile and pending state.

`ResetAllIdentities` visits every mapping retained by the current process,
including disconnected players. It cannot affect identities that have never
been supplied to that process.

## Fail-closed startup

Before the authoritative scenario becomes ready, OPZO validates:

- that the game mode contains exactly one `OPZO_BodyIdentityComponent`;
- component-authored and optional JSON share settings;
- every named selection-policy key and share pair;
- every catalog registration, root type, and schema;
- every profile gender, ID, metadata length, head, body, and garment;
- global catalog and profile-ID uniqueness;
- at least one applicable profile for each gender, regardless of shares;
- compatibility of any runtime mappings retained by the same process; and
- the required `SCR_PossessingManagerComponent`.

Any error logs:

```text
OnePointZeroOne Identity: FATAL startup preflight failed reason='...'
```

The game requests a terminate transition and never enters a degraded ready
state. A valid startup logs, at `-logLevel debug`:

```text
OnePointZeroOne Identity: READY schema=1 ... runtimeOnly=1
```

## Opaque profile color

A retained profile carries one optional opaque color for the host integration:

```text
TryGetProfileColor(stableBiIdentityId, out packedColor)
SetProfileColor(stableBiIdentityId, packedColor)
HasProfileColor(stableBiIdentityId)
GetOnIdentityProfileSelected()
```

OPZO neither generates nor interprets this value, has no opinion about its
color space, and never replicates it. It stores whatever packed integer a
trusted integration supplies and returns the same one for the same opaque
identity, on exactly the same terms as the rest of the profile: a reconnect to
the same running process restores it, and a process restart starts empty.

New profiles start without a color. `GetOnIdentityProfileSelected()` fires
with the opaque identity on first selection and when a respawn consumes a
queued reset. The host can assign the new color in that callback.

During an identity migration the color rides along with whichever profile is
retained and is deliberately not merged. The discarded value is dropped. An
integration that never recycles its colors must leave that value burned rather
than returning it to circulation.

Mil Slop uses this to store a TastyWax-generated display color. That wiring
lives entirely in the consumer game mode: OPZO does not depend on TastyWax, and
TastyWax does not depend on OPZO.

## Public component API

Service and configuration inspection:

- `OPZO_BodyIdentityComponent.GetInstance()`
- `IsReady()`
- `IsServerAuthoritative()`
- `GetStartupError()`
- `GetMenShare()` and `GetWomenShare()`
- `SetDefaultWomenPercentageForNewIdentities(womenPercentage, out
  rejectionReason)` sets the literal WOMEN percentage for subsequently unseen
  keys; MEN receives the remainder and retained mappings are unchanged.
- `GetDefaultSelectionPolicyKey()`
- `HasSelectionPolicy(policyKey)`
- `GetSelectionPolicy(policyKey)` (defensive copy)
- `SetConnectionSelectionPolicy(playerId, policyKey)`
- `GetConnectionSelectionPolicyKey(playerId)`
- `GetMenProfileCount()` and `GetWomenProfileCount()`
- `GetRetainedIdentityCount()`
- `GetRetainedBotIdentityCount()`
- `GetBoundPlayerConnectionCount()`
- `IsBotIdentityKeyValid(botKey)`

Connection-binding operations:

- `BeginPlayerConnection(playerId, connectionGeneration)` starts or
  idempotently confirms the transient binding.
- `BindPlayerIdentity(playerId, connectionGeneration, identityRevision,
  playerIdentityId)` binds the first opaque identity.
- `RebindPlayerIdentity(playerId, connectionGeneration, identityRevision,
  previousIdentityId, currentIdentityId)` trusts an authority-approved
  transition and migrates the retained profile without rerolling.
- `BindPlayerEntity(playerId, connectionGeneration, entity, isSpawnEntity)`
  records an entity and reconciles when identity is also present.
- `UnbindPlayerConnection(playerId, connectionGeneration)` releases transient
  state while retaining the identity-keyed profile.
- `GetPlayerConnectionState(playerId)` returns a defensive connection snapshot.

Direct profile operations:

- `EnsureIdentity(playerIdentityId)` restores or selects a runtime mapping.
  The trusted caller owns the meaning and validity of the opaque key.
- `EnsureIdentityForPolicy(playerIdentityId, policyKey)` uses the named
  policy only when it creates a previously unseen mapping.
- `GetIdentity(playerIdentityId)` returns a defensive
  `OPZO_PlayerIdentityState` copy, or `null` when no mapping exists.
- `GetPlayerSpawnIdentity(playerId)` selects the profile for a gendered outfit.
  At character creation, `ApplySpawnOutfit(playerId, character)` binds that selection.
- `ApplyIdentity(playerIdentityId, character)` applies the retained profile
  when it fits the character's existing outfit.
- `ResetIdentity(playerIdentityId)` queues one retained identity for reset.
- `ResetAllIdentities()` queues all retained identities and returns an
  `OPZO_IdentityResetReport`.

These are player-profile operations. Bot operations are separate server-only
methods and use a distinct map even when a caller supplies the same string to
both APIs:

- `EnsureBotIdentity(botKey)` restores or selects a runtime bot mapping.
- `EnsureBotIdentityForPolicy(botKey, policyKey)` uses the named policy only
  when it creates a previously unseen bot mapping.
- `GetBotIdentity(botKey)` returns a defensive `OPZO_BotIdentityState` copy.
- `ApplyBotIdentity(botKey, character)` applies and verifies the retained
  profile on the supplied bot actor.
- `RetireBotIdentity(botKey)` removes a permanently retired logical bot slot.

`ResetIdentity` returns `QUEUED`, `NO_ALTERNATIVE`, `NOT_FOUND`, `NOT_READY`
or `INVALID_ARGUMENT`. The bulk report counts requested, queued, ineligible
and invalid mappings. `IsCompleteSuccess()` requires every request to be queued.

`OPZO_PlayerIdentityState` exposes canonical `m_sPlayerIdentityId` plus the
temporary compatibility alias `m_sStableBiIdentityId`; OPZO assigns the same
opaque value to both and does not interpret it as BI data.
`OPZO_PlayerIdentityState` and `OPZO_BotIdentityState` also expose
`m_sSelectionPolicyKey`, `m_iMenShareAtSelection`, and
`m_iWomenShareAtSelection` as read-only-by-convention diagnostic metadata on
their defensive copies. Numeric `playerId` values exist only in transient
connection state and are never retained in a cosmetic profile.

### Test-only read-only API

Automated fixtures may call:

- `ValidateIdentityStateForTesting(out errors)`; and
- `ValidateAppliedIdentityForTesting(playerIdentityId, character, out errors)`.

These methods inspect state and appearance without selecting, resetting, or
applying an identity. They are diagnostic seams, not required gameplay
integration calls.

## Validation content

The test worlds live in Everon's test project, `MilSlopTestContent`, because
their catalogs use Mil Slop Content's women. They use the small,
quick-loading base world:

```text
{A701424D70022078}worlds/MP/MpTest/MpTest_Basic.ent
```

Principal fixture worlds are:

| Fixture | Resource |
| --- | --- |
| Forced women runtime validation | `{25C334183474A8F7}Worlds/Testing/OPZO_BodyIdentityValidation/OPZO_BodyIdentityValidation.ent` |
| Forced men runtime validation | `{7C3AE84D12B64F90}Worlds/Testing/OPZO_BodyIdentityValidationMen/OPZO_BodyIdentityValidationMen.ent` |
| No-alternative reset validation | `{0B3A26F0855B42A7}Worlds/Testing/OPZO_NoAlternativeValidation/OPZO_NoAlternativeValidation.ent` |
| Local reconnect transport surrogate | `{83BD0E526F1D4E65}Worlds/Testing/OPZO_LocalReconnectValidation/OPZO_LocalReconnectValidation.ent` |
| Backend-authority reconnect validation | `{A3C219F49612401A}Worlds/Testing/OPZO_AuthenticatedReconnectValidation/OPZO_AuthenticatedReconnectValidation.ent` |

The startup-failure matrix contains additional isolated worlds. The checks and
their methods are in [validation.md](validation.md).

Both reconnect fixtures use a test-only authority adapter that drives
the same opaque OPZO binding API as a production integration. The local
fixture supplies an explicit `00bbbddd-*` local-session UUID and does not claim
backend authentication. The backend fixture requires a non-placeholder engine
identity before it claims backend reconnect coverage.

Shared repository setup and documentation conventions are in
[the addon setup guide](../../../../../../docs/development/setup.md) and
[the documentation rules](../../../../../../docs/development/documentation.md).
