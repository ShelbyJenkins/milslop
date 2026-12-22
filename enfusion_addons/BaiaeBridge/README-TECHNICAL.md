# Baiae Bridge

Floating docks joined by breakable hinges, moored with cables and reached by
a shore bridge. Players use the repair wrench to maintain mooring mounts,
bridge bolts, hinge joints and damaged hulls. The dock prefab also provides
swimming ladders and a toolbox stocked with a wrench.

## Project and dependencies

`BaiaeBridge.gproj` is the single Enfusion project: ID `BaiaeBridge`,
GUID `2F9D7B2082E0CD14`. It depends on Arma Reforger and
[Physics Moorings](../PhysicsMoorings/README.md), which brings the
[PhysicsRope Workshop add-on](https://reforger.armaplatform.com/workshop/69156B5B321244C9-PhysicsRope).
Use the Baiae Bridge launchers in [tools](tools). Opening the project builds its local,
unversioned `resourceDatabase.rdb`.

Resource paths in prefabs and `.meta` files are relative to this project.

## Placing docks and bridges

Use `Prefabs/Props/BB_FloatingDock.et` as the complete dock assembly. Place
stock docks with matching heading and height, **50.15 m apart** along their
forward axis, leaving a 0.15 m seam. The +Z end owns the connection to the
next dock's -Z end. Start near floating height. The stock ocean cable-length
datum uses a level origin 2.69 m above still water, retaining the dock's placed
horizontal position and heading. Rivers and dry ground use the settled dock's
height, pitch and roll for cable lengths, allowing moorings on sloping banks.

Workbench shows hinge pin alignment: green joins as placed, amber is within
the configured capture pull, and red is outside the allowed fit. Right-click
a dock and choose **Align the docks after this one on their seams** to align
the following chain. This also clears saved transforms on inherited fitting
children so they use their prefab placement; world-added children keep theirs.
The editor indicators use the dock's own settings; global overrides apply in Play.

Use `Prefabs/Props/BB_FloatingDockBridge.et` for the shore gangway. Its two
bolt pairs, one near each end, trace for a dock or terrain beneath them and the
shared mooring runtime seats the bridge on those fasteners. Either end may rest
on a dock or on terrain, so the bridge can face either way. Place the ends over
the intended surfaces and check the seating in Play. The bridge has its own
mooring settings; the dock configurator does not apply to it.

## Dock configurator

Place one `Prefabs/Configuration/BB_DockConfigurator.et` before Play. Its
Mooring, Hinge and Flooding components expose the same controls as each dock.
Edit values and read their tooltips in Workbench; the prefabs and attribute
sources define the current defaults.

Each property resolves in this order:

1. An authored override on the dock instance or a prefab derived from
   `BB_FloatingDock.et`.
2. An authored override on the enabled world configurator or its prefab.
3. The shared dock prefab's value.

Zero, false and empty resources are explicit overrides, even when they equal
a default. Revert a property on the dock to inherit it again. Nested break
effect fields resolve individually; explicitly clearing the whole effect
suppresses it. Preserve inherited nested-object IDs when editing prefab data.

**Use Global Configuration** on `BB_DockConfigurationComponent` can exclude
an entire dock. With no enabled configurator, the dock uses its own authored
settings. Multiple enabled configurators in the same world log an error and
leave local settings in effect. A failure to load the shared defaults also
preserves local settings.

Settings are captured once when each dock starts, including docks spawned
later. Restart Play after changing them. The dock whose +Z end owns a seam
supplies its hinge settings; that seam does not read the neighbour's values.
For shared cable controls, see [Physics Moorings configuration](../PhysicsMoorings/docs/cables.md#configure-a-moored-body).

## Damage, repair and reset

On a dock or shore bridge, set **Starting Health Percent** on
`BB_SpawnDamageComponent` in Workbench. The slider defaults to 100 (unchanged)
and applies once on the server after each spawn. Lower values damage the hull
or deck without changing maximum health or child fitting health; zero destroys
it. Partial dock hull damage reduces buoyant reserve, letting it settle lower.
The bridge has no dock flooding component. Refresh the owning Mil Slop area's
snapshot after changing the slider, then save before Play.

Under **Starting Mooring Damage** on the same component, select **Break Right
Front**, **Break Left Front**, **Break Right Rear**, or **Break Left Rear**.
Front is local +Z (the hinge-owning end); right is local +X. The choices follow
the dock's rotation and all default off. Selected direct child mounts start
dismantled with their cables released; hull health, hinges and bridge bolts
are unaffected. Mounts remain resettable with the wrench under the normal
seating-distance rules. Select all four to release every mooring.

Mooring mounts, bridge bolts and clevis joints have fitting health separate
from the dock hull. Damage, dismantling and mechanical overload can destroy
a fitting and release its restraint. A hinge has two clevis joints; each
male half owns its joint's health and the female mate forwards damage to it.
The hinge holds while either joint survives. An overload destroys both joints.
Unbound clevises are hidden and offer no damage or wrench interaction.

Hold the repair wrench within reach of the action point. **Dismantle**
destroys an intact fitting. **Repair** restores a damaged fitting that is
still intact in completed health steps. **Reset** rebuilds a destroyed
fitting and reattaches its restraint, pulling bodies back into place when
needed. A clevis reset repairs in place while the other joint holds. Reset
requires the fitting to be within its allowed reset distance; a failed seating
pull leaves it destroyed. Action duration, repair step and reset controls live in
the relevant prefab's Workbench components.

Hull repair is a separate action at the dock's wall repair point. It restores
health in steps and lets retained water drain. A destroyed hull cannot be repaired.
**Flood Seconds** and **Drain Seconds** on the Flooding component default to 60.
Water rises toward the fraction of hull health lost and drains toward it after
repair. These times describe a full empty-to-full or full-to-empty change;
partial changes take proportionally less time. Starting hull damage also fills
gradually. Retained water removes buoyant reserve, with the sinking margin
ramping in over the final quarter of flooding. Flood Seconds is not an exact
time to submerge: loads, moorings and water depth still affect the motion.
`BB_SupportBoxesComponent` owns sinking detection and wreck handoff to the
garbage system. Its wreck lifetime allows deletion under the garbage rules;
it is not an exact deletion deadline. Worlds need seabed beneath sunk bodies.

See [Physics Moorings fitting rules](../PhysicsMoorings/docs/cables.md#fittings-health-dismantle-repair-and-reset)
for the shared action and reset implementation.

## Runtime constraints

The server owns scripted forces, breaks, resets, navmesh rebuilding and wreck handoff.
Clients receive body movement and fitting state; break effects play on the
rendering machines. Baiae Bridge owns dock hinges, fitting collision,
flooding, support boxes and navmesh integration. Physics Moorings owns cable
restraints, sockets and shared fitting interactions.

Game Master places docks and the bridge from
`Configs/Editor/PlaceableEntities/BB_FloatingDocks.conf`. Moving a placed body
teleports it, which stretches the cables and bolts already holding it until they
break.

`BB_BodyPlaybackComponent` uses CBM's precise position/quaternion approach with
one client playback clock for the dock assembly. **Send Seconds** defaults to
30 updates per second. Bridge bolts have zero play; a bolt pair on terrain forms
a hinge that keeps their ground positions fixed while the bridge pitches.
Startup seating clears terrain, rocks and solid support boxes before fastening.
A bridge end's support box is off until its bolts let go or find nothing to
fasten to, so seating leaves it out.

Client copies are collision-only, so contact alone does not carry characters.
`Prefabs/Characters/Core/Character_Base.et` links standing characters to docks
and the bridge with the base truck-cargo limits.

We accept occasional position corrections when a vehicle has wheels on
two independently moving docks.

Support boxes give dynamic hulls terrain and hull contact. Fitting hit bodies
merge into their dynamic parent; keep fitting entities unscaled. A mesh child
with its own RplComponent must be unscaled too: clients decode a scaled
replicated entity's rotation wrong, so author such meshes at full size. Ladder
and toolbox children also must not add independent rigid bodies that fight the
dock's movement.

`BB_BridgeRampComponent` gives each bridge end a hidden ramp for wheels and
feet. It runs straight from the deck, where the end's own slope begins, to
0.1 m above the end's edge, then once the end's bolts hold, on down to the dock
or ground the end rests on. Wheels ride whichever is higher, so near each edge
they visibly float above the drawn end; boarding needs that. Wheels ignore
shapes merged in from child entities and shapes added to a body after it first
simulates, so the parts that move with the bridge are boxes added as it
initialises: the part over each end, and for a dock a box at each of several
slopes, of which the fit switches on one. Each end's parts are on only while its
bolts hold. Over terrain the fitted part is
static plates, which the navmesh also takes in. No part may press against what
the pinned bridge rests on, or the bridge twitches. The plate model's tiny
corner faces give it its full bounds.

Tick **Show Ramps** under Debug on the bridge's `BB_BridgeRampComponent`, on
the prefab or an instance, to draw its ramp in Play. Each bridge with it on also
logs every 30 s how far the bolts of its ends on terrain moved: at
`-logLevel debug`, or as a warning beyond 2 mm.

`BB_NavmeshBakeComponent` rebuilds after settling, after a released body is
held again by a hinge or bolt, after sinking and after deletion. It needs an AI world.
Normal wave motion does not cause continuous rebuilding, so an adrift body's
navmesh can retain its last baked pose. The dock's hidden navmesh filler
bridges seams without adding physical contact.

## Manual demo and validation

`Worlds/Testing/BB_MooringDemo/BB_MooringDemo.ent` uses Everon's authored sea.
Four docks form the shore chain and `BB_DemoBridge_Shore` joins its inner dock
to the beach. `BB_DemoDock_Offshore` is a separate ordinary dock with all four
mounts. The beach spawn, Bridge engineer loadout and AI world support manual
checks of damage, wrench work, driving and navigation.

Open the world with `Open-World-BB_MooringDemo.cmd` and press Play. Follow the
[current validation procedure](docs/validation.md), including connected-client
checks. Compilation confirms script compatibility; it does not establish
physics behaviour, interaction reach, seating or multiplayer presentation.

## Asset sources

Editable models and packed textures live under [`tools/source-assets`](tools/source-assets/README.md).
Keep imported FBXs beside their `.xob` and `.meta` files.
Workbench builds the fitting textures from the BCR and NMO TIFFs in `Textures/`.

## Release gate

`Run-MultiplayerValidation.cmd` must end with `BB result=PASS`. Then complete the
[validation procedure](docs/validation.md).
The [regression suite](tools/tests/README.md) describes the staged fixtures and additional runs.

## Workshop listing

| Workbench field | Draft value |
| --- | --- |
| Project name | Baiae Bridge |
| Preview Image | [baiae-bridge-workshop-1920x1080.jpg](docs/art/workshop/baiae-bridge-workshop-1920x1080.jpg) |
| Screenshots | [docs/art/workshop/screenshots/](docs/art/workshop/screenshots/) |
| Summary | Hinged floating docks on mooring cables with a bolted shore bridge that players walk and drive across, shoot loose, flood and repair with a wrench. |
| Description | [Workshop description](README.md) |
| Category | Miscellaneous |
| Tags | dock bridge pontoon boats water mooring repair scenario |
| Visibility | Unlisted |
| Version | 1.0.0 |
| License | Custom: Community Code License ([license.txt](addon/license.txt)) |
| Change notes | Initial release with hinged floating docks, shore bridges, flooding and repairable fittings. |
