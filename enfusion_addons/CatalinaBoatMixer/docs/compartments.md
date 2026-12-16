# Compartment flooding

Native vehicle damage owns health, armor, fire, destruction and wreck collision. CBM maps
actual health loss to authored compartments, retains water and applies flooding forces.
Repair seals damage; water drains separately. The server owns compartment state, and the
vehicle authority/owner prediction applies the replicated flooding load.

## Add flooding to another boat

Add `CBM_FloodingComponent` beside native buoyancy and the damage manager on the boat root.
It needs a default Hull hitzone and positive buoyant reserve. Invalid setup leaves native
sinking active and logs an authoring error.

Add `CBM_HullCompartmentComponent` and `CBM_EngineCompartmentComponent` to the boat
root. Assign unique consecutive **Slot** numbers starting at zero. Select a component's
**Offset** or **Angles** property to show its box and placement gizmo; use
**Half Extents** or **Scale** to resize it. Only the last chosen region is shown;
deselecting the boat clears the preview. These regions classify damage; they have
no collider and do not make empty space hittable.

Expand the root component's `m_Settings`, inherited from `CBM_FloodingDefaults.conf`, to
tune one boat. Edit the shared config only for changes intended for every inheriting boat.
Compartment components override individual capacities, fill/drain times and role-specific settings.
Positive capacities/times override; zero inherits. Strength and engine-threshold overrides
use -1 to inherit, allowing zero as an explicit value.

Box size controls hit coverage, not capacity. Health shares normalize capacity across Hull
and Engine regions. Flotation shares normalize only across Hull regions; Engine water
adds no downforce. Adding an Engine region changes health allocation without reducing
existing Hull flotation shares.

Flood force points derive from box centers and list/trim strength at center-of-mass height.
Use a centered Hull region or zero list/trim strength for uniform settling. Changing box
height changes damage coverage and the default opening plane, not force height. Keep
intact buoyancy and mass fixed while establishing flooding behavior.

## What the simulation does

A hull hit damages the box containing the impact, Hull or Engine alike; where boxes
overlap, the one with the nearest centre. HP beyond that compartment's remaining share
passes to the next nearest box until spent, so a large hit, or further hits on an
exhausted region, breach its neighbours. A hit on an engine's FireGeo collider damages
only its Engine room, so a round that passes through the hull into the engine damages
each once. Positionless damage, collisions and direct health changes spread over
remaining capacity. Hull destruction opens every compartment.

With a stock Hull hitzone, or `CBM_HullHitZone` with its armour against explosions alone, a
hit outside every box reduces native HP without damaging a compartment.
`CBM_CompartmentHullHitZone` also charges that hit to the nearest box, so native Hull HP
always equals the compartments' remaining health.

Without overtopping, water approaches each region's damage fraction at the fill/drain rate.
Hull water adds downward force without changing rigid-body mass or native lift points.
The full-flood load removes native buoyant reserve and adds the configured central sinking
margin. Engine water does not contribute to total buoyancy flooding or that margin.
At full wreck flooding, native lift and its cancelling load fade out together using the native
`BuoyancyLossDestroyed` rate. This avoids a sudden upward kick and stops the scripted load
from continuing to press a grounded hull into terrain. The shared boat prefab supplies the
native loss rate and health threshold; intact boats retain their normal buoyancy.

Destroyed boats stop helm handling and reserve lift immediately and break deployed
anchors, including fittings with independent health. Intact boats release Auto Terrain
anchor tension after sustained supporting ground contact. They keep the lines attached,
pay out slack while grounded, and resume holding after a second clear of support. This
avoids anchor preload on refloating; retrieving and lowering restores the normal radius.

A destroyed boat lying still on solid ground sleeps by the hull's
[sleep rule](boat-runtime.md#large-boats), however far it has flooded and wherever it
touches, and its flooding ends there. A blow that wakes it lets it move, rotate and
sleep again without restarting handling or flooding.
Adelaide keeps deck carrying and cargo holds during sinking, then restores ordinary
cargo contact and ownership when settled. Its artificial rounding velocity correction
stops immediately on destruction.

## Overtopping damaged compartments

Select a compartment's **Offset** or **Angles** in Workbench to show its box and amber opening plane.
The plane defaults to the box's positive-Y face.
Enable the separate height override when the real opening lies elsewhere. The plane follows
the component's rotation/scale and retains the box's X/Z span; changing it does not change hit coverage.

Damaged compartments admit extra water when the plane's center or corners are wet. Ingress
scales with damage and average depth exposure and can fill above the ordinary damage target.
Intact compartments remain sealed; water does not spread automatically between regions.
Wet samples block drainage. Once every sample remains dry for the dry delay, drainage
resumes toward the damage target. Full repair permits drainage even while submerged.

## Engine compartments

An Engine region reserves Hull health and stores water without affecting flotation. Its
shutdown/restart thresholds provide hysteresis: reaching shutdown stops propulsion;
draining to recovery permits a deliberate restart. Recovery never starts the engine or
repairs machinery. Any inhibited Engine room can block propulsion.

Engine-room flooding and intake starvation share native drowning. Leave the native
controller's `AirIntakes` list empty and use CBM intake point components. Do not add another writer
to `SetEngineDrowned` on the same boat. Fuel and mechanical damage restrictions still apply
when water sources clear.

### Native mechanical damage and repair

Every Engine compartment needs exactly one `CBM_CompartmentEngineHitZone` and resolved
FireGeo collider geometry. Add the hitzone under the damage manager's Additional hit zones,
inherit `CBM_EngineHitZone.conf`, bind its compartment slot, and assign its collider names.
Missing, duplicate or invalid bindings prevent flooding initialization. Hull-only layouts
need no engine bindings.

Build/reposition engine geometry with `tools/update_engine_collider.py` and reimport the
collision FBX in Workbench. Moving a flooding region or repair context does not move the
collider. Use separate slots and collider names for separate engines. Keep the collider
enclosed by hull structure: FireGeo stops bullets but not sight, so a box exposed to a deck
absorbs shots that AI and players see through it.

Native engine health mirrors its compartment's mechanical damage. Direct engine hits
reconcile to that region and its allocated Hull-health share. Targeted engine repair heals
only that allocation. Ordinary native Hull healing reduces compartment damage proportionally.
Neither path removes retained water immediately, and draining water does not repair damage.
Set native Engine MaxHealth equal to its allocated Hull share when one engine HP should
represent one total ship HP.

Use `CBM_RepairAtSeaAction` with the native Hull/Engine repair config for wrench repairs
underway. It supports an at-sea ceiling and heal-per-use budget; a valid repair station can
use native supply rules above the ceiling. The corresponding inherited stock repair action
is suppressed to keep one interaction. `CBM_HullRepairAtSeaAction` repairs the shared Hull
compartment pool while leaving Engine health unchanged; its context position does not
select a local compartment. Destroyed wrecks remain terminal.

### Engine air intakes

Add `CBM_EngineAirIntakeComponent` and one `CBM_EngineAirIntakePointComponent` per
air opening to the boat root. Set each point's **Offset** with its Workbench gizmo.
Selecting **Offset** previews that intake in cyan, replacing any compartment preview.
No enabled points means no restriction.

All intakes must remain wet through the submerged grace to starve the engine. Any dry intake
must remain dry through the recovery grace to release that source. Engine-room flooding must
also recover before native drowning clears. Air starvation changes no mechanical health.

## Verification

Use [engine checks](checks.md) and the flooding worlds for controlled damage and water
settings. Flooding trial prefabs add manual-control components on the boat, each bound to a
compartment **Slot**; production boats contain none. Disable manual overrides
before testing ordinary damage or repair.

Moving Montique 12 cm on the server produced no confirmed correction.
A shift of 1.2 m horizontally and 0.6 m vertically triggered corrections
with the hull dry and half flooded. In both cases the captain kept control
and the two hull heights converged to within 1 mm.

Check one-sided partial flooding, opposing loads, a fully flooded side, repair/drainage,
overtopping, engine-only water, mechanical engine failure and intake starvation separately.
Compare a connected pilot and observer, late join and helm transfer. Check full sinking
and grounding on real terrain; outside terrain tiles a sinking body can leave world bounds.
Keep native wreck lifetime and cleanup, apart from the flight deck's
[removal rule](flight-deck.md#what-core-does-and-why).
