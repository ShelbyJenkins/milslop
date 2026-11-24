# Tasty Wax technical guide

TastyWax provides static-color smoke, selectable-color M18 and RDG-2 smoke
grenades, reusable mortar smoke, selectable handheld flares, scriptable smoke
and flare mortar events, spline-authored colored HE mortar patterns, a polygon
that drops randomly colored flares, and the independent identity-color generator
used by Arma Arcade.

## Open the project

Add `TastyWax.gproj` in Workbench. Inside the private repository, use the launchers
in `EnfusionMods/tools/TastyWax` for the project and its example worlds.

## Prefab layout

Placeable prefabs and public runtime entry points stay in their category folders.
Implementation-only prefabs live one level below them in `Parts`, including
mortar impact helpers, weapon projectiles and warheads.

## Static smoke colors

`TW_ChromaticSmokeEmitterComponent` owns one logical source composed of one or
more member master PTCs. Every emitter of a master plays: in one effect on a
fixed-position source, or on each puff for a source with physics puffs. Any 8-bit RGB request selects the nearest canonical
color in OKLab, with one generated particle effect per member slot. Every
member uses the same selected color; on a fixed-position source, previous
effects stop births and drain before deletion when the color changes.

[`Configs/TW_StaticSmokePalette.conf`](Configs/TW_StaticSmokePalette.conf)
owns the color catalog. The [static smoke specification](docs/STATIC_SMOKE_COLOR_SPEC.md)
owns palette policy, selection, generation, and runtime resource ownership.
Consumer prefabs provide their own members and share the canonical definition.
For moving, colliding smoke see [physics puffs](docs/PHYSICS_PUFFS.md).

## Authoring workflow

Follow the [implementation guide](docs/IMPLEMENTATION_GUIDE.md) to author a
member composition, generate its palettes, and configure runtime parameters.
New palettes require the explicit **TastyWax > Generate Chromatic Smoke
Palettes** action; saving or rebuilding refreshes palettes that already exist.
Generated PTCs and metadata are tracked resources. Commit changed outputs after
regeneration; see [generated resource ownership](docs/STATIC_SMOKE_COLOR_SPEC.md#generated-files-are-tracked).
Restart Workbench when generation introduces new resource names.

### Smoke and flare test world

Open `Open-World-TW_StaticRainbowRingTest.cmd` and start Play for an
empty test pad. The player spawns with three each of chromatic M18, RDG-2,
M127A1 and RSP-30 in the backpack. Equip them through the normal inventory.

## Runtime smoke API

Use `Prefabs/TW_ChromaticSmokeEmitter.et` as the generic runtime base for a
standalone smoke source. A consumer must assign its own member master PTCs on
the component; TastyWax does not provide a default generated smoke palette:

```c
TW_ChromaticSmokeEmitterComponent smoke =
    TW_ChromaticSmokeEmitterComponent.Cast(
        entity.FindComponent(TW_ChromaticSmokeEmitterComponent)
    );

// Any RGB remains valid; it maps to the nearest fixed resource.
smoke.SetColorRGB(232, 104, 27);
smoke.SetBirthRate(8.0);
smoke.SetLifetime(14.0);
smoke.SetSize(3.5);
smoke.SetWind(true);
smoke.StartEmission();
```

`SetBlendColorRGB` remains as a compatibility alias for `SetColorRGB`, but it
does not blend resources. `GetRequestedRGB01()` reports the clamped request;
`GetSelectedRGB01()` and `GetResolvedRGB01()` report the selected swatch.
`GetSelectedResourceIndex()`, `GetSelectedColorName()`, active/draining index
snapshots, and the materialized-effect count are available for diagnostics.
`GetSelectedLayerCount()` is zero before a valid selection and one otherwise.

For the complete writable particle surface, use `SetFloatEmitterParam`,
`SetIntegerEmitterParam`, `SetBooleanEmitterParam`, or
`SetVectorEmitterParam` with the correct value type. Runtime overrides are
applied to the active resource and replayed when a later color is selected.
`CURRENT_TIME` and `ACTIVE_PARTICLES` are read-only.

`SetReferenceEmitterSource(referenceComponent)` and
`SetProfileSnapshot(snapshot)` may be called before deferred initialization.
They allow runtime systems to share one cached tuning snapshot
without sharing particle entities or color state.

## World Editor sources

Place or inherit `Prefabs/TW_ChromaticSmokeEmitter.et` for an individual logical
source, then assign the consumer-owned member masters. Its component exposes
enabled/start flags, the ordered reference PTC list (or a single reference),
and initial RGB. The ordinary
entity transform controls position and rotation.

## Polygon fog

Place `Prefabs/Smoke/TW_FogBank.et` and edit its closed outline with the Vector
Tool. **Fog > Emitter Spacing** sets terrain-following patch spacing; larger
values make thinner fog. Crosses preview the selected polygon's sources.
Layouts are limited to 1,024 grid cells and sources. Wisps extend beyond the
outline.

## Polygon smoke

Place `Prefabs/Smoke/TW_PolygonSmoke.et` and draw its outline with the Vector
Tool. **Distance** sets source spacing in metres, with 3 to 128 sources.
**Saturation** and **Value** sample the fixed 713-color palette. Select the
polygon to preview the offset sources.
**Size Multiplier** sets the M18 Main size and scales Far in proportion.
**Start Time** and **Stop Time** are seconds after scenario start. Start Time 0
starts immediately. Stop Time 0 loops continuously. Existing smoke fades after
a timed stop.

## Selectable smoke grenades

`Prefabs/Weapons/TW_Smoke_M18_ColorSelectable.et` retains the stock M18 weapon
settings and replaces its inherited green smoke with the Main and Far
vanilla-derived TastyWax layers; the Near layer is off until an engine fix
because it can crash clients ([details](docs/M18_SMOKE.md#near-layer)).
`Prefabs/Weapons/TW_Smoke_RDG2_ColorSelectable.et` inherits the
vanilla RDG-2 and assigns the same smoke layers. Each grenade retains its
own model, animations, throw, fuse, audio, physics and inventory behavior.
Only the particles are shared, including their 90-second emission after each
grenade's own trigger. Inventory and Game Master display them as **Chromatic
M18** and **Chromatic RDG-2**, with selectable-color descriptions and distinct
spectrum-marked item icons. Their US/USSR faction labels remain available.

The grenades share the same near, main and far palettes and color definition:
**three palette families, 2,139 swatches total** with the default 713 colors.
RDG-2 adds no generated assets. See [shared grenade smoke](docs/M18_SMOKE.md)
for behavior and validation.

The selectable input uses the same control scheme with higher hue resolution:

- hold the configured Freelook action and look around to select one of 180
  two-degree hue positions;
- while Freelook remains held, use the mouse wheel for saturation in 10% steps;
- hold Sprint as a modifier while using Freelook plus the wheel to adjust
  value/brightness in 10% steps;
- the exact grenade stores and replicates RGB30 state, authority validates the
  equipped item, and the held-to-projectile handoff preserves it on throw.

At deployment, the resulting 8-bit RGB request is simply mapped to the nearest
static PTC. Picker state, input actions, replication, grenade validation, and
fuse behavior are not quantized to the catalog and were not redesigned.

## Reusable mortar smoke

`Prefabs/Smoke/TW_Smoke_Mortar.et` reproduces the three cloud layers from the
vanilla particle effect shared by US M819 and Soviet D832DU mortar rounds.
It starts white and uses the existing TastyWax color and lifecycle API. The
cloud retains its native burst, dense and lingering stages; impact flash,
sparks, trails and blast effects are outside this reusable smoke prefab.

`Prefabs/Smoke/TW_MortarSmokeDrop.et` adds a scriptable single-shell drop matching
the native Game Master event. From a server script, call
`TW_MortarSmokeDropComponent.Drop(targetPosition, red, green, blue)`. Color is
chosen before firing and stays fixed for the shot. Native flight, impact, sound,
damage and finite smoke cleanup are retained. This is not registered in Game Master.

`Prefabs/Mortars/TW_MortarSmokeLine.et` lays a sequential smoke screen along an
open spline. It reuses the single-shell drop and existing smoke palettes. The
default is ten white smoke shells across 100 m, launched half a second apart.
Edit the spline, shell count, interval, playback and color controls in Workbench.
This smoke-only pattern has no native-effects toggle.

`Prefabs/Mortars/TW_AttachedMortarSmokeLine.et` follows a parent vehicle or item.
Set its local transform for the offset; Workbench shows the parent link.
See [attached smoke lines](docs/MORTAR_SMOKE.md#attached-smoke-line).

Three dedicated particle palettes preserve the mortar's baked shapes and
curves, with 2,139 swatches at the default 713 colors. The drop shares those
palettes and adds only one PTC for the native impact effects. See
[mortar smoke](docs/MORTAR_SMOKE.md) for native timing, asset cost and validation.

## Colored HE mortar patterns

`Prefabs/Mortars/TW_MortarLine.et` walks HE impacts along an open spline.
`Prefabs/Mortars/TW_MortarCreepingBarrage.et` advances perpendicular rows along
a route spline. Draw with the Vector Tool and edit count, spacing, timing,
playback and color settings on the component. Colored impact markers and
direction arrows preview the layout in Workbench.

**Damage > Damage Scale** on the HE line, creeping barrage, smoke line and
single-shell drop components controls damage: `1` keeps native damage, `0.5`
halves it, and `0` disables it. The default is `1`. Flight, impact visuals and
sound retain their normal settings. Each shot captures its scale at launch.

Both expose start hue, signed hue sweep, saturation and brightness; creeping
adds hue shift per row. The native M821 blast retains its damage, sound and
flight and surface-dependent grey smoke, with matching RGB flame sprites and a
native point-light flash at collision. There is no in-flight trail. The existing
static-color generator builds 713 variants from `Particles/Mortars/TW_Explosion_Mortar.ptc`;
only flame and light colors change. Edit that shared master and run **TastyWax >
Generate Static Color Smokes** to refresh the palette. Native size, timing and
emissive settings are preserved. Enable **Effects > Use Native Effects** on either
pattern for the original M821 visuals; both modes retain the explosion audio fix. Local material variants enable light reception
for the native dark cloud and dirt-burst particles.

Enable **Effects > Shell Glow** for a translucent incoming shell glow matching
the impact color. It is off by default on both HE prefabs and enabled in the test
world. Edit the shared `Particles/Mortars/TW_MortarShellGlow.ptc` master and run
the same static-color generator to refresh its palette.

`Open-World-TW_MortarPatterns.cmd` opens the side-by-side visual test pad.
See the [pattern guide](Worlds/Testing/TW_MortarPatterns/README.md) for Workbench
controls, the server API, timing semantics and live validation.

## Selectable flares

`Prefabs/Weapons/TW_Flare_M127A1_ColorSelectable.et` and
`Prefabs/Weapons/TW_Flare_RSP30_ColorSelectable.et` retain their respective
vanilla handheld behavior and use the smoke grenades' color controls. The
selected color is fixed when fired and survives native rocket-to-flare
deployment. Both start fully saturated red, like the smoke grenades, so
choosing a hue immediately updates the casing preview and firing color.

For a scriptable mortar-flare event, call
`TW_MortarFlareDropComponent.Drop(targetPosition, red, green, blue)` on the
server. This mirrors vanilla's S-832S illumination event: a one-second delay,
75 m spawn offset, native descent and cleanup. It has no Game Master entry.

`Prefabs/Flares/TW_FlareDropZone.et` is a closed polygon that drops that
mortar flare at random points inside itself while the game runs. Draw the
outline with the Vector Tool and set saturation, value, the most flares alive
at once, the height range above the terrain and the wait between drops on its
component; hue, position and height are random per drop. The test pad is
`Open-World-TW_FlareDropZoneTest.cmd`.

`Prefabs/Flares/TW_AttachedFlareDropZone.et` follows a parent vehicle or item.
Author its offset with the local transform; Workbench shows the area and its
parent link. See [attached flare zones](docs/FLARES.md#attached-flare-drop-zone).

Both handheld flares are placeable inventory items in Game Master: **Chromatic
Flare (M127A1)** and **Chromatic Flare (RSP-30)**. Search for `Chromatic` with
modded content enabled, place an item, then pick it up and choose its color.

All four handheld casings use a faint, albedo-tinted emissive material
(`EmissiveLV -5`) so their selected color remains visible at night. This is
material-only; it adds no light entities or time-of-day logic. The four item
icons have editable SVG sources and can be regenerated with
`python tools/Generate-TastyWaxItemIcons.py`, then imported by Workbench.

Flares retain vanilla effect particles and materials. They add **no smoke
palettes, PTCs or generated swatches**. See [flares](docs/FLARES.md) for prefabs,
API and validation.

## Identity colors

`TW_IdentityColorGenerator` issues identity colors, one per
request, never handing out a color that is still held. It is independent of
static smoke selection and of the grenade's RGB30 helpers. The consumer-facing
operations are:

```text
RequestColor() -> Color
RequestColors(count, packedColors) -> issued count
ReleaseColors(packedColors) -> released count
```

There is no identity parameter. A color stays held until its consumer releases
it. Single and batch requests use the same sequential selection; releases
rebuild candidate statistics without changing colors still held.

Selection combines nearest-held Oklab distance with a mild, linear colorfulness
preference and a crowding penalty across overlapping hue groups. The preference
ranges from 0.75 for neutrals to 1 at each hue's available chroma maximum.
Teal and violet receive half shares; pink receives a quarter share. Neutrals
use the ordinary group weight. Nearby hues compete across group boundaries.
These are explicit composition choices: the generator does not maximize
unweighted distance alone. Reported separation is ordinary Oklab distance times
100, before weighting.

The fixed candidate pool samples Oklab at 0.01 intervals across lightness
0..1 and both color axes -0.4..0.4, rejects out-of-sRGB points, deduplicates
the resulting bytes, and includes the eight exact RGB cube corners. This
provides about 54,000 candidates spanning vivid, muted, pale, dark, and neutral
colors. HSV saturation and brightness bounds filter the final bytes.

The first color uses a private seeded random stream; later score ties resolve
in grid order. Releases rebuild affected nearest-color caches and group loads.
Held colors never move or repeat. Exhausting the candidate pool returns no
color until colors are released. State is process-local.

`Worlds/Testing/TW_IdentityColorLaboratory/TW_IdentityColorLaboratory.ent` issues
one color every 111 milliseconds and stops at a complete 1,000-card board.
It also offers an independent generator-only stress pass. Open it with
`Open-World-TW_IdentityColorLaboratory.cmd`; its world README documents both
modes.

## Palette editor

`Worlds/Authoring/TW_PaletteEditor/TW_PaletteEditor.ent` contains the
object-based palette wheel. Edit `Configs/Authoring/TW_PaletteEditorDraft.conf`,
save it, and restart graphical Play to rebuild the wheel without rendering
particles. Publish a reviewed draft with
`Plugins > TastyWax > Palette Editor > Publish Palette Editor Draft`. Open the
world with `Open-World-TW_PaletteEditor.cmd`.

TastyWax ships no assertion-style test suites. The rainbow ring and identity
color laboratory worlds under `Worlds/Testing/` are visual instruments built
on production APIs; consumers still validate their own integration against the
production emitter and palette APIs.

## Release gate

Run these from the private repository root against the release commit, with the
Workbench, game `addons` and dedicated-server paths each page names. Every
runner works in a disposable copy under `tmp/` and leaves the source untouched
unless given `--apply`.

- `EnfusionMods/tools/TastyWax/Validate-TastyWaxSmokeGeneration.py`
  ([palette definitions](docs/PALETTE_DEFINITIONS.md#validation))
- `EnfusionMods/tools/TastyWax/Validate-TastyWaxM18.py`
  ([shared grenade smoke](docs/M18_SMOKE.md#validation))
- `EnfusionMods/tools/TastyWax/Validate-TastyWaxMortar.py`
  ([mortar smoke](docs/MORTAR_SMOKE.md#validation-and-authoring))
- `EnfusionMods/tools/TastyWax/Validate-TastyWaxFlares.py` with `--workbench`
  ([flares](docs/FLARES.md#implementation-and-validation))

`Run-MultiplayerValidation.cmd` is the combined runtime check. The same
dedicated server first runs the M18, mortar smoke, mortar drop and flare native
cases in sequence, preserving their individual assertions, results and cleanup.
It then connects a client that equips,
colors and throws or fires the handheld items through normal input, and
connects a second client after the effects are running. Both clients open full
screen and muted; keep the keyboard and mouse idle while it runs, because Freelook drives
the color picker. All four native cases and all three peers must report their
checks passed. The native cases remain individually under five minutes; the
whole session may take longer. Workbench generation/configuration checks remain
separate. Standalone server modes are diagnostic subsets of this runtime run.
Rendered appearance
and audio remain manual, as in the
[mortar pattern live checks](Worlds/Testing/TW_MortarPatterns/README.md#live-checks).

Follow the shared publishing procedure.

## Workshop listing

| Workbench field | Draft value |
| --- | --- |
| Project name | Tasty Wax |
| Summary | Smoke grenades and handheld flares in any color you pick, plus colored mortar smoke, HE barrages and flare drops for scenario makers. Hold Freelook and look around to choose a hue, scroll for saturation, and hold Sprint while scrolling for brightness. Adds the Chromatic M18 and RDG-2 smoke grenades and the Chromatic M127A1 and RSP-30 flares. Requires only the base game. |
| Description | [Workshop description](README.md) |
| Category | Miscellaneous |
| Tags | smoke grenade flare mortar color effects gamemaster scenario |
| Visibility | Public |
| Version | 1.0.0 |
| License | Pending author selection |
| Change notes | Initial release with chromatic smoke grenades and flares, scenario effects, and palette authoring tools. |
