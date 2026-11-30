# Selectable flares

TastyWax adds selectable-color US M127A1 and Soviet RSP-30 handheld flares,
plus a scriptable S-832S mortar-flare event. Each retains its own vanilla
weapon, projectile and flare behavior. Color is chosen before firing and is
fixed for that shot.

## Native effect particles and materials

In the installed vanilla assets, red/green/white flares share the particle
effect and differ in `SCR_FlareEffectComponent` light data. TastyWax changes
the light on each individual instance. It retains the native glow, sparks,
smoke, parachute behavior and materials, including the trail's native colors.
This follows vanilla's colored-light appearance; it does not replace the
trail with colored smoke.

The handheld effects retain `Particles/Weapon/Flare_Parachute.ptc`. The mortar
effect retains `Particles/Weapon/Flare_Parachute_82mm.ptc`. There are **zero
new PTCs, zero generated swatches and zero palettes**. Handheld casing material
variants add faint albedo-tinted emission at `EmissiveLV -5`, matching the
chromatic smoke grenades. This uses only material properties, with no lighting
component or time-of-day script. Existing smoke palette builds do not involve
these resources.

Runtime rendering has the native number of lights and emitters. Color state
is one packed integer on the deployed flare. The light subclass runs vanilla's
flicker calculation and reapplies the selected color when the intensity
updates, at vanilla's 20 Hz flicker rate. It never mutates shared prefab light
data or adds another particle effect.

Colored flare lights receive a luminance-based output boost capped at 3x.
The estimate uses normalized linear RGB with weights 0.2126/0.7152/0.0722;
the boost is applied to the original floating-point light color, preserving
the selected brightness and native LV flicker. White and gray are unchanged.
The compensated color is cached when the shot color arrives, including on
replicas. This applies to both handheld effects and the scriptable mortar
flare; it adds no lights or replicated fields. The cap needs visual tuning
in game, especially for saturated blue.

## Handheld flares

| Prefab | Native source |
| --- | --- |
| `{C643000000000037}Prefabs/Weapons/TW_Flare_M127A1_ColorSelectable.et` | US M127A1 white star-parachute flare |
| `{C643000000000038}Prefabs/Weapons/TW_Flare_RSP30_ColorSelectable.et` | Soviet RSP-30 white flare |

Place these in World Editor or use them in a scenario/loadout. Both start
fully saturated red, like the smoke grenades, so hue selection immediately
changes the casing preview and firing color. While holding one, use the same
controls as the TastyWax smoke grenades:

- Hold Freelook and look around to choose hue.
- Use the mouse wheel with Freelook held to change saturation.
- Add Sprint while using Freelook and the wheel to change brightness.

The Game Master item browser includes **Chromatic Flare (M127A1)** and
**Chromatic Flare (RSP-30)** alongside **Chromatic M18** and **Chromatic RDG-2**.
Enable modded content and search for `Chromatic`. These entries place handheld
items to pick up; select the color while holding the item before firing.
The scriptable mortar-flare drop remains separate.

Inventory and Game Master share each item's name, description and distinct
spectrum-marked icon. String-table entries make the names searchable; the
provided English text is used as a fallback for the supported game languages.
Native 3D inventory previews retain each model and its casing material.

The shared picker retains 180 hue positions, eleven saturation/value levels,
RGB30 state, per-item material preview, HUD hints, and server-side validation
of the exact equipped item. The last committed flare color is remembered
when equipping another selectable flare. Grenade color memory is separate.

For an initial scripted handheld color, configure its component on authority
before firing:

```c
TW_ColorSelectableFlareComponent flare = TW_ColorSelectableFlareComponent.Cast(
    weapon.FindComponent(TW_ColorSelectableFlareComponent));
// RGB30 channels, each 0..30; blue in this example.
flare.ApplyRememberedColor(0, 0, 30);
```

The native `OnProjectileShot` event snapshots the launcher's color onto the
rocket. Paired projectile effects scope that color around the native
`SubmunitionEffect` deployment. The native effect still controls its two-second
deployment delay, launch velocity and sound. This also lets simultaneous
different-colored flares keep independent state after their launchers are
discarded. The deployed flare waits for color before creating its light.

The source white variants retain different native timers and projectile
lifetimes: M127A1 has a 40-second trigger and 30-second projectile TTL; RSP-30
has a 20-second trigger and 40-second TTL. TastyWax preserves both values
rather than imposing a shared burn duration. Models, animation, handling,
inventory, ammunition and audio also remain specific to the original weapon.

## Scripted mortar flare

From a server script or single-player scenario:

```c
TW_MortarFlareDropComponent.Drop(targetPosition, 232, 104, 27);
```

Or place/spawn `{C643000000000031}Prefabs/Flares/TW_MortarFlareDrop.et`, find
its `TW_MortarFlareDropComponent`, then call `Fire(red, green, blue)` once.
A directly placed prefab remains idle until `Fire`. RGB channels are clamped
to 0..255; omitted channels default to white. The call returns false after
the first shot and on clients/proxies. `Drop` returns null on failure.

This inherits vanilla Game Master's **mortar illumination** module, which
deploys an S-832S flare **75 m above the target after a one-second delay**.
It follows the native flare descent and has a 60-second trigger and projectile
TTL. Native light radius is 100 m, compared with 75 m for the handheld effects.
Deleting the source before its delay expires cancels the pending deployment.
Native projectile/module logic performs normal expiry and cleanup.

An optional last argument to `Drop` and `Fire` sets the deployment height in
metres above the target. Zero or less keeps the module's authored 75 m.

There is no Game Master menu registration, color picker, repeating mode or
custom start/stop control for this event. It follows the scriptable-only
scope of the mortar smoke drop.

## Flare drop zone

`{C643000000000039}Prefabs/Flares/TW_FlareDropZone.et` is a closed polygon that
drops the scripted mortar flare at random points inside itself while the game
runs. Drag it into a world and draw its outline with the Vector Tool (V); the
outline is read once at game start, so it must be closed with at least three
points and is not tracked afterwards. The loop runs on the authority only.

`TW_FlareDropZoneComponent` on the polygon holds the settings:

- saturation and value, shared by every flare; hue is random per drop
- most flares alive at once, counted from the drop until the native burn ends
- lowest and highest deployment offset in metres above the terrain at the
  drop point; the terrain height is queried at each selected X/Z, regardless
  of the polygon's authored elevation
- spacing radius in metres (100 by default); points near an active flare are
  less likely, with the preference fading to uniform beyond this radius;
  zero disables the bias
- shortest and longest wait in seconds between drop attempts

Each attempt waits a random time in the interval range, then either drops one
flare at a random point inside the outline, at a random offset in the height
range and a random hue, or drops nothing because the cap is reached. The point
picker samples up to 64 candidates within the outline and weights them by
horizontal distance to the nearest active flare. Nearby points keep a small
chance of being chosen, so narrow zones can still fill. Pending flares use
their drop location; deployed flares use their current position. Spent
drops are released as their flares burn out; deleting the zone deletes its
live flares. Enable **Log Drop Details** on the zone to log, at
`-logLevel debug`, `TW_FLARE_DROP_ZONE event=drop` with the terrain position,
`terrainY`, `heightOffset`, their sum `deployY`, hue, RGB and live count. An unclosed
outline, fewer than three points, an inverted range, a negative spacing radius
or a zero cap logs `event=rejected` and drops nothing.

`Worlds/Testing/TW_FlareDropZoneTest/TW_FlareDropZoneTest.ent` places one zone
with the prefab defaults on the flat night pad; open it with
`Open-World-TW_FlareDropZoneTest.cmd`.

### Attached flare drop zone

`{C64300000000003A}Prefabs/Flares/TW_AttachedFlareDropZone.et` inherits the
static zone's settings and cleanup. Parent it to the object in World Editor;
for spawned objects, author it inside their prefab or a variant. Reshape the
100 m square with the Vector Tool. Local Z `200` puts the centre 200 m ahead,
`-200` behind; combine X/Z offsets for other directions. Offsets follow the
native parent transform. Workbench draws the footprint and an orange parent
link.

Each new drop uses the current position and heading. The footprint stays
horizontal when its parent pitches or rolls. Height is measured above terrain
or sea surface. Deployed flares retain their world-space flight and lifetime;
deleting the zone removes its live flares.

## Implementation and validation

`TW_ColorSelectableWeaponComponent` contains the shared input and permission
checks. Its RGB30 channels replicate together in one packed property so that
a change to only red or green also reaches the color callback. The original
grenade component retains its native trigger and smoke-emitter logic, and
existing grenade prefab/component identities and public calls are preserved.

`TW_FlareEffectComponent` owns the fixed, replicated light color. The vanilla
replicated projectile still owns its age, movement and deletion; no second
timer or replaying effect is introduced for late clients.

The two rocket prefabs copy their small native flare-specific ammo profiles
over `Ammo_GrenadeLauncher_Base.et`. This lets them own the timer's effect
array: an inherited array otherwise places its original submunition before
new entries, regardless of their written order. The native `SubmunitionEffect`
is preserved between the color begin/end effects, and native rocket settings
are checked against the stock white variants. Source research used installed
Arma Reforger 1.8.0.13 assets.

Run authoring validation against a disposable addon copy:

```powershell
python milslop/enfusion_addons/TastyWax/tools/Validate-TastyWaxFlares.py --workbench '<Workbench executable>' --game-addons '<Arma Reforger>/addons'
```

The authoring and runtime checks cover inherited native profiles, independent light colors, the
handheld picker and immutable shot snapshot, deployment through the actual
native submunition effect, native light/flicker behavior, full burn/cleanup,
and smoke-picker regression. The runner checks that existing particles and
materials keep both their bytes and modification times. The combined
`Run-MultiplayerValidation.cmd` session runs the native flare assertions before
client input, replication and late-join cases on the same server. The optional
`--server` mode remains a standalone diagnostic subset.
