# Faction content validation

The checks for the reusable Survivors, Mil Slop warm-up and equipped racing content described in
[Teams and factions](TEAMS_AND_FACTIONS.md). Separate from
[team-composition acceptance](TEAM_COMPOSITION_VALIDATION.md).

Run MS-FC-001 through MS-FC-003 in TestContent's
[MS_FactionContentPreview](../../MilSlopEveron/TestContent/Worlds/Testing/MS_FactionContentPreview/README.md)
and `MS_SurvivorsTintPreview`, which inherit the native flat MP test terrain.
Register only SURVIVORS and MILSLOP; leave US, USSR, and FIA unregistered. Use
native faction and loadout managers and live unpossessed display subjects
rather than synthetic connectors or active AI groups.

## MS-FC-001: Survivors native content

Every Survivors character preset spawns, resolves native faction key
`SURVIVORS` with a nonempty native identity, and reflects its source preset's
armed or unarmed role in its weapon slots, with no missing character resource,
spawn failure, or affiliation mismatch. The ordinary native player-loadout and
auto-spawn path places the connected local player in Survivors.

Sweep the complete preset list. Check that the native manager's loadout count,
initialized character count, and active inventory entries agree with the
authored catalog, that stock-disabled entries are removed by native catalog
initialization rather than by hand, and that vehicle, group, and tripod-weapon
catalogs initialize empty.

Watch for a preset that inherits a *different* affiliation component ID from
its siblings: the two FIA Capture-and-Hold presets did, which broke their
identity, affiliation, and weapon initialization. The fix is to correct the
inherited component, not to add a second one.

Spawning every preset and observing live affiliation does not inspect every
item, animation, face and voice combination, or randomized loadout draw. The
name and appearance pools are shared across the merged faction and are not
culturally paired to a uniform.

## MS-FC-002: shared Mil Slop warm-up content

Every warm-up preset spawns with native key `MILSLOP`, no firearms, one Tasty
Wax Chromatic M18 smoke grenade and one Chromatic M127A1 US flare. Both items
must be in the skirt or shorts inventory.
The native manager exposes no Mil Slop player-loadout entries, Mil Slop's
faction catalogs are empty, and there is no bot configuration.

Inspect each female jacket, skirt, body, and hair combination and each male
turtleneck, shorts, and cowboy-hat combination. The shared game-mode base owns
one OPZO component, and Everon declares the Mil Slop Content dependency the
bodies require.

Direct prefab spawning is not a staging game mode. A separate Everon
lifecycle run must stage an Everon warm-up body through the production warm-up
path, apply the identity adapter, retire it at round start, and reach LIVE.

## MS-FC-003: combat pool and slate/navy tint

Every selected combat preset spawns as a tinted and an untinted pair of the
same prefab, resolves `SURVIVORS` with armed slots intact, and produces no
spawn or content-mismatch error.

An untinted control reports zero styled items. A tinted copy styles its
equipped jacket, trousers, headgear, and body armor according to its native
loadout. The retained tint is `0.38 0.74 1 1`; the native faction and UI color
is independently orange (`0.9 0.55 0.22 1`). US-derived camouflage, helmets,
and armor must read visibly blue beside their controls while keeping their camo
detail — dark source fabric still reads darker than light source fabric, which
is expected.

Only the Survivors character component applies the tint. The native
armored-vest-base override adds neutral material-instance support and no
faction color, models, textures, or protection changes.

This is a material and content preview, not a match. Remote-client and
late-join appearance, clothing transfers, and a visual sweep of the full preset
list are separate.

## MS-FC-004: Survivors AL catalog materialization and refill

A single-`SURVIVORS` Aggressive Loitering match materializes its replacement bots
from the combat catalog, passes native faction validation on each, and refills
a killed bot through the ordinary path into the same roster slot, with the
replacement passing position and roster verification.

Configure the TestContent team-composition validation world temporarily with
one `SURVIVORS` team and the inherited combat catalog mapping, and launch it
with `-alRespawnKillBot`. Restore the world, team, loadout-manager, and
game-mode changes afterwards.

One replacement is not a role-by-role draw audit, remote clients, late joins,
bot combat, or a refill soak.

## MS-FC-005: beach roster in race

Use Everon's `Worlds/Testing/MS_IndependentModes.ent` with a connected client.
Select each of the nine OPZO profiles in Workbench across separate runs and
observe warm-up, race, death, respawn and a return to warm-up. Each initial
or replacement race body retains the appropriate warm-up outfit and profile,
uses native key `FFA`, and carries the MSBS-5.56B and the Soviet shoulder bag
without a cross. Warm-up carries one chromatic smoke grenade and one chromatic
US flare per character. Let the world rotate to FFA and verify its original
rifleman characters and loadouts remain in use.

Inspect the inventory on each body: a loaded rifle, six spare STANAG magazines,
two M67 grenades including the grenade slot, two Tasty Wax Chromatic M18 smoke
grenades, two dressings, tourniquet, morphine, map, compass, flashlight,
entrenching tool, two Tasty Wax Chromatic M127A1 flares, binoculars and watch,
with no radio. Fire and reload. Require every item to be present without
overflow or failed-storage warnings. Inspect the bag, skirt, shorts, shirt and
jacket while standing and seated, including from a remote client; their colors
and the original clothing meshes must remain intact.

Observe both male and female race drivers, including a replacement
after death. Join a live race with a compatible bot and verify takeover retains
a fitted outfit in the player's color and the vehicle with its paint. Repeat
without a compatible bot: the joining player gets a new vehicle and their
profile's equipped body from a free pad. Disconnect and reconnect a human racer;
the stand-in keeps that outfit and competitor color. Require self-hostility and
normal round cleanup.

## Structural gates

Standalone Core, Aggressive Loitering, and Everon PC Workbench script
validation, local metadata-uniqueness across the Core metadata files, and a
Core compile with the armor override and tint component. These are gates, not
substitutes for the checks above.

The flat preview terrain has no navmesh or minimap, and the local environment
logs existing emote and animation warnings. A sweep completing without a
script exception does not establish that the wider dependency set is
warning-free.
