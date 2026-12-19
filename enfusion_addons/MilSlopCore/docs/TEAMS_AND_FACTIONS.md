# Teams and factions

Mil Slop Core owns reusable team prefabs and the bridge into Reforger's
native faction manager. Maps select an active roster by parenting team prefab
instances beneath their `Teams` configurator. Game modes consume the resulting
Core roster and never author their own team definitions or native mappings.

The faction-independent integration contract is defined in
[Registered teams and match composition](systems/salt-line/TEAM_REGISTRATION.md).
It reuses this authoring model so AL can select additional or entirely custom
factions while preserving current gameplay. The implementation is undergoing
[live acceptance](TEAM_COMPOSITION_VALIDATION.md); unrun cases remain explicit.

The ownership chain is:

```text
MS_TeamEntity prefab
  -> child of MS_FactionConfiguratorEntity
  -> generated MS_FactionDefinition (a real SCR_Faction)
  -> MS_TeamSelectionComponent / MS_FactionIntegrationComponent
  -> Salt Line logical assignment and native faction affiliation
```

`MS_FactionConfiguratorEntity` is both the typed `Teams` hierarchy and the
world's actual `SCR_FactionManager`. Reforger requires native factions to be
serialized into the manager before it is constructed, so the configurator
keeps that engine array synchronized from its direct child team prefabs in
Workbench. The array is generated implementation data and must not be edited by
hand. Factions that other add-ons add to the base faction manager, such as
Bacon Zombies' zombie faction, stay in it.

Salt Line stays generic. It knows stable string team keys but does not know
what a Mil Slop team or faction is. For faction-backed teams, Core uses the
linked native `FactionKey` directly as that team key; no second Mil Slop ID or
mapping table exists. Core's adapter subclass supplies the active configurator
definitions to Salt Line when the game mode starts.

## Included prefabs

Core supplies:

| Purpose | Prefab |
| --- | --- |
| Blank cloneable team | `Prefabs/Teams/MS_Team_Template.et` |
| US | `Prefabs/Teams/MS_Team_US.et` |
| USSR | `Prefabs/Teams/MS_Team_USSR.et` |
| FIA | `Prefabs/Teams/MS_Team_FIA.et` |
| Survivors (US/USSR/FIA union) | `Prefabs/Teams/MS_Team_Survivors.et` |
| Neutral Mil Slop team | `Prefabs/Teams/MS_Team_MilSlop.et` |
| Blank Teams configurator | `Prefabs/Authoring/Teams/MS_FactionConfigurator.et` |
| Configurator with all three defaults | `Prefabs/Authoring/Teams/MS_DefaultTeams.et` |

The three defaults reference the matching base-game `SCR_Faction` configs.
Consequently the engine continues supplying their allegiance, entity catalogs,
loadout behavior, identities, faction key, icon, UI information, and other
native faction data. A reusable team can author an optional Mil Slop display
color and plain-English color name; transparent color falls back to the native
faction color. The included US, USSR, and FIA prefabs use the shared Mil Slop
navy, deep-red, and forest-green palette so every Salt Line UI consumer sees
the same colors. The reusable prefab also owns an optional Mil Slop-specific
selection effect. All four combat-team prefabs supply selection smoke in their
team color, including orange for Survivors. Aggressive Loitering requires this
effect for each active warm-up team. Team instances supply the display-name
override. Team
identity is the faction key read from the linked config. Teams carry no
population policy:
capacities, balancing ratios, and bot rules are game-mode concerns (Aggressive
Loitering authors them per matchup), and the roster hands Salt Line a
neutral unconstrained policy until the owning mode configures its own.

`GameMode_MilSlop_FactionTeams.et` installs the Core-owned Salt Line
adapters. A concrete game mode inherits that prefab and authors only its own
rules. Aggressive Loitering consumes this base but contains no Mil Slop team
definitions or faction-manager prefab.

## The neutral Mil Slop faction

Core also owns one neutral faction, `Configs/Factions/MS_MilSlop.conf`
(faction key `MILSLOP`, non-combatant base). Warm-up bodies affiliate with it.
Its character, item, vehicle, group, and tripod-weapon catalogs are all
explicitly empty. Inventory/editor code query unused categories too; omitting
a category can produce a missing-catalog warning. There are no Mil Slop
player-loadout entries or bot mappings; a staging mode uses its warm-up
character prefabs directly through its spawn path.

Everon supplies the staging character `Prefabs/Characters/MS_Character_MilSlop.et`
and its men's and women's warm-up outfits beside it, and declares the
Mil Slop Content dependency they need. OnePointZeroOne gives each body its
profile's face and skin once it exists. Each warm-up outfit carries one Tasty
Wax Chromatic M18 smoke grenade and one Chromatic M127A1 flare in its skirt or
shorts pockets.

The configurator always registers the Mil Slop faction in the generated native
array — first, ahead of the roster teams — whether or not any
`MS_Team_MilSlop` instance is placed. Warm-up staging bodies affiliate
with it so nothing about a staged body reveals a team assignment, and the
runtime configuration build rejects a world whose serialized manager cannot
resolve `MILSLOP` (reopen such a world in Workbench so the synchronization
regenerates the array). Placing `MS_Team_MilSlop.et` beneath the
configurator additionally makes it a Salt Line roster team. A non-combat
individual mode can use it as its sole affiliation pool; hostile individual
modes use the FFA faction described below.

## Survivors

`Configs/Factions/MS_Survivors.conf` defines the distinct native key
`SURVIVORS`. "Survivors" is a working name for former US, Soviet, and FIA
personnel united by survival. Its native/UI color is orange and its uniforms
use the shared slate/navy tint described below; the white flag is a placeholder.

The faction supplies:

- **222 stock-derived character presets:** the US (78), USSR (120), and FIA
  (22) faction catalogs, plus the two FIA Capture-and-Hold presets already used
  by AL. Thin inherited prefabs preserve the original clothing and equipment
  combinations. Crew and pilot presets are characters only, not vehicles.
- **The original identity pools:** 26 visual and 18 sound identities, 69 first
  names, and 69 surnames combined into the native faction identity. Native
  random selection uses the combined pools; names/appearances are not locked
  to a former faction's uniform. Existing assembly-level player identity
  application is unchanged.
- **A personal-inventory catalog:** 343 deduplicated stock item entries, of
  which 334 are active and nine retain their stock disabled state. Clothing,
  handheld weapons, ammunition, and personal equipment retain native arsenal
  metadata. Aircraft weapons, mounted/mortar assemblies, support stations,
  construction/deployable kits, vehicles, groups, and compositions are excluded
  from the faction catalogs. Preset-carried personal kit is inherited intact,
  including ammo-bearer supplies; no equipment redesign is performed.
- **Ordinary native player loadouts:**
  `Prefabs/MP/Managers/Loadouts/MS_LoadoutManager_Survivors.et` contains the 222
  `SCR_FactionPlayerLoadout` entries. It is a standalone Survivors-only manager,
  not a second loadout system. A mixed-faction world combines its entries with
  that world's other factions in its one native manager.

Character affiliation and editable random-variant references point to
Survivors, including variants inherited from stock role prefabs. Adding a new
stock preset later requires a Survivors wrapper and corresponding native
catalog/loadout entries; changing only the team display name is insufficient.

Use `MS_Team_Survivors.et` beneath the chosen world's Teams configurator.
`MS_DefaultTeams.et` remains the three-stock-faction convenience roster. World
assemblies opt into Survivors and compose its native player loadouts; see
[Everon's four-faction composition](../../MilSlopEveron/README.md). AL's
keyed bot settings already reference the separate Survivors combat catalog
described below. Mil Slop intentionally has no such bot configuration.

See [faction content validation](FACTION_CONTENT_VALIDATION.md) for the live
preview and its limits.

## World hierarchy

Every Mil Slop world places one configurator directly at the world root.
Its child team prefabs stay beneath it. The world settings remain separate
from this early faction manager entity:

```text
Teams                           native faction manager, direct world root
|-- US
|-- USSR
`-- FIA
MilSlop                       concrete world root
```

Keep the configurator outside organizational wrapper entities and ahead of
runtime/preload managers in the saved world. Preloading a medic creates its
medical bag, whose arsenal storage requests faction catalogs during creation.
If that request arrives before the faction manager exists, the native catalog
can retain a failed initialization even after the manager appears. Everon's
saved/reopened world is checked for this ordering in its
[runtime validation](../../MilSlopEveron/docs/RUNTIME_VALIDATION.md).

The presence and order of direct child team prefab instances define the active
world roster. `MS_DefaultTeams.et` is a convenience composition for the common
US/USSR/FIA roster. A world with a different roster uses the blank
`MS_FactionConfigurator.et` and parents only the desired reusable team prefabs.

## Creating or editing a reusable team

To create a team:

1. Inherit or clone `MS_Team_Template.et` into the product-level addon that
   owns the team.
2. Open that reusable prefab and set its shared **Native Faction Config**
   definition field. The faction key, icon, localized name, and description
   come from the linked `SCR_Faction` config. Optionally author an **Mil Slop
   Display Color**, its plain-English name, and a selection effect there. A
   transparent Mil Slop color inherits the native faction color.
3. Set the prefab's default display-name override.
4. Parent an instance directly beneath a world's `Teams` configurator.

The placed world instance deliberately exposes only **Enabled** and **Display
Name**. The native faction link, Mil Slop display color metadata, and selection
effect are entity-class prefab data shared by every instance, so they cannot be
changed as local layer overrides. Population is deliberately absent: each game
mode configures capacities, ratios, and bot rules itself (Aggressive Loitering
authors them per matchup and applies them at every match prepare).

To edit an existing reusable team definition, edit or override its prefab.
Every world that uses that prefab inherits the change; opening the world lets
the configurator reconcile the generated native faction array. Edit the team
prefab for its Mil Slop display color. To change the faction's catalogs,
loadouts, identities, native color, icon, or other native data, edit or
override the linked `SCR_Faction` config itself.

Changing only the player-facing display-name override requires
no new `.conf`. A genuinely new native arsenal, identity, entity catalog,
loadout family, or faction presentation still requires an `SCR_Faction` config
because those systems are owned by Reforger. Point the team prefab's **Native
Faction Config** definition field at that resource.

The configurator rejects empty native references,
duplicate faction keys resolved from those references, or a
generated manager that cannot resolve a configured key. These are Core
invariants; consuming modes do not repeat them.

## Resource integration

Keep the current reusable team prefab's native faction link and its conversion
to SaltLine identity/presentation data. Additional factions use this same
authoring path. No new SaltLine resource bindings are required.

Human loadouts remain ordinary `SCR_FactionPlayerLoadout` entries in the
existing `SCR_LoadoutManager`. Add matching entries when a new faction needs
them, and keep the current assigned-loadout/random-faction-loadout behavior.
The stock manager remains a default content composition. A custom-only world
supplies a native loadout-manager composition with the selected factions'
entries and no required stock-faction inheritance. This needs no new Core
loadout profile type, generated loadout registry, or player selection feature.

AL selects bot characters per faction through `m_aTeamCharacters`, a keyed
list in its existing bot configuration. `m_rCharacterPrefab` retains the
single-character behavior used by the stock factions. An optional
`m_rCharacterCatalog` points to a native CHARACTER catalog and takes precedence:
AL validates every enabled entry's affiliation, then chooses an entry uniformly
on every initial spawn or refill. Empty, duplicate, wrong-type, or incorrectly
affiliated pools are rejected; they do not silently fall back to a rifleman.
This does not alter human loadouts, AI tactics, or population policy.

Survivors supplies the separate 24-entry
`Configs/EntityCatalog/Survivors/MS_Survivors_CombatCharacters.conf` pool. The
default AL game-mode prefab includes its optional mapping, but a world still
must explicitly enable the team and configure its bot slots. No production
world roster or playlist is changed by the mapping. The full native faction
catalog and native player-loadout manager still retain all 222 presets.

Survivors' native/UI color is orange (`0.9 0.55 0.22 1`); its equipped jackets
and trousers, headgear and body armor use the independent shared
`Configs/Factions/MS_Survivors_UniformTint.conf` navy multiplier.
`MS_UniformTintComponent` uses the garments' existing parametric material
instances and refreshes after native loadout changes. It does not recolor
skin, weapons, load-bearing webbing, boots, or packs, or replace any art resource.
Removed items are restored; newly equipped clothing/headgear/armor are tinted.
The styling component is attached only to Survivors wrappers, not stock
characters. A minimal native `VestArmored_Base.et` override adds a neutral
`ParametricMaterialInstanceComponent` because vanilla armor lacks one; it
authors no tint and retains the base's equipment/protection values. Jackets,
trousers and headgear already have native material instances. Future wrappers
can reference the same settings without
per-prefab color values. Existing camo pigments still affect the result;
uniform changes need a visual spot-check, not an assumption of identical blue.

A content addon can reuse existing equipment while supplying a distinct native
faction key and correctly affiliated character/loadout variants. Two team
prefabs linked to the same native key still describe one faction. Validate
the actual character/loadout affiliation and required native references;
resource existence alone is insufficient. Native random loadout variants
must also have the selected affiliation; cloning a stock character without
replacing or clearing its inherited variant list is insufficient. Faction packs remain declared
dependencies of their consuming composition.

Preserve current competitive relationships through native faction authoring.
Custom AL competitors must be friendly to themselves and hostile to the other
competitors, including when their source assets are shared. Check both
directions during validation. The Core-generated neutral `MILSLOP` faction resolves friendliness against
the current native manager instead of inheriting a list of stock keys.
Competitive relationships remain authored on the factions; no general
relationship-policy/override service is added.

The implementation and its limits must be observed using
[team composition validation](TEAM_COMPOSITION_VALIDATION.md).

## Team loadouts

A Matchup Team's **Men's Character** and **Women's Character** replace its
faction kit in that matchup, for players and bots in every mode. Each body
joins the team's faction and takes its player's or bot's face, and an identity
garment takes their identity color. Blank keeps the faction kit. Everon's
`MS_MilSlop_Pistol_*` and `MS_MilSlop_NoGun_*` inherit the racing prefabs without
the rifle, and without either firearm.

In faction matches, the team prefab's **Player Radio** is issued once per
player body. Rejoining a living body preserves its current equipment. US and
Survivors use the AN/PRC-68. USSR and FIA use their respective R-148s. Each
uses stock tuning and its faction's encryption key.

## Individual competition

Everon's individual races use men's and women's beach characters from the
neutral MILSLOP roster. The equipped variants live in Everon's
`Prefabs/Characters/MilSlop/`. Each inherits its gender's warm-up outfit and
affiliates with the self-hostile `FFA` faction. Each matchup team selects a
pair as its [loadout](#team-loadouts). Without an outfit override, FFA draws
US, USSR and FIA rifleman kits with equal odds. Each kit lasts through respawns
and reconnects until the match ends. Taking over a bot carries its kit forward.

The pistol pair carries a gold Desert Eagle and two spare 8-round .44 Magnum
magazines. The gun-free pair clears both firearm slots. Both carry two M67
grenades (one in the grenade slot), two Tasty Wax Chromatic M18 smoke grenades,
and the standard US rifleman's map, compass, binoculars, watch, flashlight,
entrenching tool, two Tasty Wax Chromatic M127A1 flares, two dressings,
tourniquet and morphine. The no-cross Soviet shoulder bag holds the spare
grenades and any ammunition. The existing shorts and skirt have 1600 units of
storage for the US utility kit; the shirt and jacket have 400 for the flashlight.
Clothing models and materials are unchanged.

Garments retain identity colors. When a player takes over a bot of the other
body gender, the race replaces just the driver so the outfit stays fitted.

Individual competition can use one native affiliation pool while the mode
reports zero competitive teams. `MS_Team_FreeForAll.et` links to a native
faction with **Friendly To Self** disabled. Keep each AI competitor in a
separate group. `MS_ParticipantRoster` binds stable Salt Line player identities
and bot-slot keys to successive bodies; it does not combine participants by
faction or own scores. The mode owns its score rules and result metrics.
FFA deathmatch uses `MS_IndividualDeploymentPolicy`, which opts into
`UsesIndividualSpawns()` so VoroDeploy treats every other occupant as an enemy
and never batches them into allied formations. Admission distinguishes
round-start entry, late joining, and respawning, and deathmatch permits all
three. The race configures no policy, so shared deployment admits nobody:
the race creates each racer's body in a vehicle, and once it is live a late arrival
gets their team from shared deployment and takes over a bot's driver, or with no
bot left starts in a new vehicle. Shared deployment retains the entry reason
through placement and possession, and records gameplay admission only after
possession succeeds.
AL retains its own two-to-six-team authoring limits.

## Vehicles

Anyone may board any vehicle. Reforger refuses a seat in a vehicle whose
affiliated faction is hostile to the character, so a vehicle never holds one;
its crew's faction is its perceived faction instead. Read a vehicle's faction
with `SCR_AIFactionHandling.GetEntityPerceivedFaction`, not its affiliation.
