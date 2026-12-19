# Custom weapons crate

Everon's `Prefabs/Props/Arsenal/MS_CustomWeaponsCrate.et` uses Reforger's
arsenal inventory and a separate, explicit contents list. Creating or editing
the prefab does not place it in a world or register it in the Game Master catalog.

Keep the saved root entity `ID` in the prefab. Runtime replication uses it to
match the server's crate to the client's prefab. Omitting it can give each
process a different ID and disconnect joining clients with a layout error.

The crate offers unlimited copies without consuming supplies. Its contents
come from `Configs/Arsenal/MS_CustomWeaponsCrate.conf`, independently of faction
catalogs. Authors choose every offered item. The weapon variants carry their
configured optics, suppressors, and launchers. Magazine-fed long guns offer two
magazine choices. The assault rifles and machine gun offer ball and mixed
ball/tracer loads; the sniper rifles offer precision and armor-piercing loads.
Launcher ammunition is a separate selection and includes the compatible
explosive, smoke, and illumination rounds. The RPG uses the native scoped
prefab and offers every compatible vanilla rocket type.

The Five-seveN comes suppressed with a red dot and offers 20-round 5.7 mm
magazines. The MSBS-5.56B comes suppressed with its 4x scope and uses the
existing STANAG magazines. Its compatible collimator red dot is offered
separately. Soviet explosives are the TSh-400 demolition block and KPM-3U1
detonator.

The Desert Eagle .44 Magnum Workshop dependency supplies the chrome and gold
pistols and their 8-round .44 Magnum FMJ magazines.

Handheld smoke and illumination items come from TastyWax:
Chromatic M18, Chromatic RDG-2, Chromatic Flare (M127A1), and Chromatic Flare
(RSP-30). Each model appears once because players select its color before use.
The smoke grenades use the non-lethal throwable category; flares use equipment.
The 40 mm smoke and illumination rounds remain native launcher ammunition;
TastyWax's handheld items cannot replace those rounds.

The US rifle uses the standard M16A2 with its native semi-auto and burst modes.
Its full-length M203 accepts the stock suppressor. Attachment compatibility
and weapon behavior come from the base-game prefabs.

The armored vest is the native 6B3. It retains the base game's protection,
weight, storage, and equipment restrictions, including blocking a separate
chest rig while worn.

The medical backpack is a derived version of the Soviet medical bag. Its
storage slots supply the initial medical items when a new bag is spawned.
Edit the bag prefab to change those contents or quantities. Loose medical
supplies in the arsenal are limited to bandages, morphine, and saline; no
tourniquet is listed separately. The ALICE pack uses the assembled stock
prefab.

The native quick-resupply actions are retained alongside the crate's inventory.
A consuming game mode still controls whether static arsenals and inventory
interactions are enabled. Other native arsenal behavior is inherited.

## Author contents

1. Open the owning project using its launcher and open
   `Configs/Arsenal/MS_CustomWeaponsCrate.conf` in Workbench.
2. Add an `SCR_ArsenalItemStandalone` to **Arsenal Items** for each selected
   item. Set **Item Resource Name** to its prefab and choose the matching
   **Item Type** and **Item Mode**. For example, a fitted rifle uses `RIFLE` and
   `WEAPON_VARIANTS`; its magazine uses `RIFLE` and `AMMUNITION`.
3. Save the config and open the crate prefab. Keep **Overwrite Arsenal
   Config** assigned, including when the list is empty. Removing it returns
   the native component to catalog-based selection. Keep the faction check
   disabled when combining gear from different factions.
4. Run the [live checks](validation.md) in a temporary test world before using
   the crate in a shipping scenario. Restart the test session after changing
   the list so both host and clients load the same resource.

For multiple crate variants, inherit the prefab and assign each variant its own standalone contents config. Editing the shared
config changes every crate that references it, including the watchtower's two
ammo boxes. Fixed stock counts require a
regular storage-crate variant instead of this unlimited arsenal.

Reforger's [crate authoring guide](https://community.bistudio.com/wiki/Arma_Reforger:Weapon_Creation/Prefab_Configuration#Creating_new_faction-less_crates)
describes the native override config used here.
