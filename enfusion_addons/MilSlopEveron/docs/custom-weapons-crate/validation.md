# Custom weapons crate validation

Use a temporary multiplayer test world in Everon, with the native inventory
and static arsenals enabled. Place the crate in that
test world, host it, and connect a live client. Keep temporary placements and
temporary contents out of shipping worlds and configs. Follow the shared
[validation rule](../../../../../docs/development/validation.md).

## MS-CRATE-EMPTY - Empty list stays empty

Assign a temporary empty standalone config to a temporary derived crate and
open it from the connected client. It must be visible and interactive but
offer no items. Repeat with different player factions; no faction catalog
should appear.

## MS-CRATE-CONTENTS - Only authored items are offered

In a fresh hosted session, compare every offered item with the shared
contents config. Take each item and inspect its attachments or nested
inventory. No unlisted item should be offered by the arsenal, including loose
tourniquets. Repeat with clients on different factions.

Confirm there is one entry each for Chromatic M18, Chromatic RDG-2, Chromatic
Flare (M127A1), and Chromatic Flare (RSP-30), with their correct names and icons.
Take each item, choose a color, and deploy it; another client should see the
selected color. The old AN-M8 and separate white/red/green RSP-30 entries should
be absent. Native 40 mm smoke and illumination ammunition should still appear
and load into its matching launcher.

## MS-CRATE-WEAPONS - Fitted weapons work with both magazine choices

Take every configured weapon. Confirm its authored scope, suppressor, and
launcher are already fitted, where applicable. Inspect their placement and
use each sight. For magazine-fed weapons, fire and reload both variants; check
magazine capacity, the expected tracer pattern, and compatibility with the
intended gun. Confirm that the sniper rifles offer their precision and
armor-piercing magazines, with no tracer magazine in either sniper pair.
The AK uses the configured extended magazine when first taken and when
resupplied. The US rifle retains native semi-auto and three-round burst.

Fire and reload each configured round through its matching underbarrel
launcher, including smoke and illumination ammunition. Switch back to the
rifle and confirm its optic and suppressor still work. Detach and reattach
removable attachments to check native compatibility.

## MS-CRATE-RPG - Scoped launcher accepts every offered rocket

Take the RPG and confirm its PGO optic is fitted and usable. Load and fire
each rocket listed for it in the contents config, checking the native optic's
appropriate range scale for that rocket. Repeat from the connected client,
then confirm another client sees the equipped optic and loaded rocket.
Empty the launcher and use quick resupply to verify that its default rocket
is available from the crate.

## MS-CRATE-ARMOR - Native armor and backpack behavior is preserved

Take the 6B3 from the crate and equip it. Compare its armor slot, weight,
storage, and attached items with the stock 6B3 under the same conditions.
Confirm that a separate chest rig cannot be equipped alongside it. Equip
each offered backpack in turn while wearing the vest, then drop and retrieve
the vest and confirm its inventory persists. Repeat from the connected
client and check that another client sees the equipped vest.

## MS-CRATE-MEDICAL-BAG - Every new bag contains its authored kit

Take a stocked medical bag from the crate and compare its contents and counts
with the bag prefab's storage slots. Equip it, consume and transfer items,
then drop and retrieve it. The bag must preserve the remaining contents
without refilling. Take a second new bag and confirm it contains a fresh kit.
Repeat with another client and a client joining after the first withdrawal.
The assembled ALICE pack must equip and accept inventory normally.

## MS-CRATE-SUPPLY - Repeated withdrawals need no supplies

Use the shared crate in a mode with supplies enabled, with no supply
source near the crate. Repeatedly take its configured items from two clients.
The selected items must remain available, both clients must receive them, and
withdrawals must not require a supply balance. Join with another client after
withdrawals and confirm it sees the same configured selection.

## MS-CRATE-ACTIONS - Native quick resupply remains available

Approach the shared crate with a compatible weapon and room for its
magazines. Compare the quick-resupply actions with the stock arsenal under
the same conditions, execute a supported resupply action, and confirm the
client receives a configured magazine. Repeat for the other native quick-resupply
actions with their required equipment and inventory space. The inventory
selection must still follow the custom config.
