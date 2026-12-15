# Reusable mortar smoke

The US M819 81 mm and Soviet D832DU 82 mm rounds reference the same
`{273A8DD1950A31DA}Particles/Weapon/Smoke_Mortar_Shell.ptc`.

`{C643000000000010}Prefabs/Smoke/TW_Smoke_Mortar.et` provides the reusable cloud.
It inherits the generic TastyWax emitter and uses the existing particle runtime.
It starts white, emits once when initialized, and accepts
the existing color, start/stop and emitter-parameter API. Set `m_bEmitOnStart 0`
on a consumer that needs to trigger the cloud later.

This prefab supplies the three cloud layers. The vanilla effect's flash, blast
prefab, phosphor trails and sparks are impact effects and are not included.
There is no mortar round, damage, impact audio, or Game Master module in this
cloud prefab. The scripted drop below adds the native delivery and impact.

## Scripted one-shot drop

`{C643000000000011}Prefabs/Smoke/TW_MortarSmokeDrop.et` mirrors the vanilla
Game Master **single mortar-smoke shell** event using the US M819 delivery
prefab. It is scriptable only: there is no new Game Master menu entry or picker.
Choose the RGB color when firing; each instance fires once and rejects another
fire or color change. There are no custom pause, start/stop, repeat, or live
recolor controls.

From a server script (also works in single player):

```c
// World-space target position; RGB is chosen before the shell launches.
TW_MortarSmokeDropComponent drop = TW_MortarSmokeDropComponent.Drop(
    targetPosition, 232, 104, 27);
if (!drop)
    Print("Could not create mortar smoke drop", LogLevel.ERROR);
```

Alternatively, place or spawn `TW_MortarSmokeDrop.et`, find its
`TW_MortarSmokeDropComponent`, then call `Fire(red, green, blue)` once. A direct
prefab spawn waits for that call. `Fire()` defaults to white. RGB is clamped to
0–255 and resolves through the existing nearest-color catalog. `Drop()` returns
null and `Fire()` returns false when called from a client; the calling gameplay
system must make the request on the server. No client-to-server command is
exposed by this prefab.

The native effect module supplies its **0.5-second delay and 200 m spawn offset**,
aims the shell at the requested position, and uses the original projectile
flight, collision, audio, damage and cleanup. The shell and warhead inherit the
stock M819 effect-module assets. Their full white particle effect is replaced
with `TW_MortarSmoke_Impact.ptc`, which contains the exact five native non-smoke
emitters. An additional projectile effect creates one color-configured cloud
at collision. This preserves the native mortar impact, including its damage;
use the original reusable cloud prefab for a smoke-only visual source.

The internal `{C643000000000014}Prefabs/Smoke/Parts/TW_MortarSmokeCloud.et` shares all
three existing smoke palettes. Its component replicates the fixed initial RGB
and server timestamp, waits for that configuration before producing particles,
and lets the native emitters burn out. A late subscriber advances the current
cloud to its server age; an expired cloud is not restarted. Individual particle
positions are simulated locally, rather than replicated as a particle snapshot.
The server removes the cloud when its particles finish. Deleting a pending drop
before launch cancels its delayed callback.

## Sequential smoke screen

Place `Prefabs/Mortars/TW_MortarSmokeLine.et` and reshape its open spline with the
Vector Tool. **Shell Count** distributes impacts evenly along the curve, including
both ends; **Shell Interval** sets the time between launches. One shell uses the
midpoint. The defaults are ten white M819 smoke shells across a 100 m line,
launched 0.5 seconds apart after a five-second start delay.

The component shares the HE line's **Start On Play**, **Start Delay**, **Repeat
Count**, **Repeat Delay** and **Reverse** controls. Zero repeat count runs until
stopped. **Start Hue**, **Hue Sweep**, **Saturation** and **Brightness** color the
smoke itself. Saturation defaults to zero for a white screen; increase it for
colored smoke and set a nonzero hue sweep for a gradient. There is no native-
effects toggle. Preview crosses show the intended impact colors and arrows show
the launch order.

Each scheduled shot calls the existing `TW_MortarSmokeDropComponent.Drop`.
Native shell flight and impact precede the existing three-stage cloud; timing
controls schedule launches, not exact impact times. Terrain height and sea level
are resolved like the HE patterns. All existing smoke materials, palettes,
replication and finite cleanup are reused, with no new particle assets.

Scripts can use the shared `TW_MortarPatternComponent` API: `Start()`, `Stop()`
and `IsRunning()`. Stopping cancels future launches; airborne shells and existing
clouds finish normally. This remains a live smoke mortar with the original
impact damage, rather than a visual-only cloud source.

### Attached smoke line

`Prefabs/Mortars/TW_AttachedMortarSmokeLine.et` inherits the smoke line's settings
with a 100 m line centred on its origin. Parent it to the object in Workbench;
for spawned objects, include it in their prefab or a variant. Local Z `200`
places the centre ahead, `-200` behind; combine X/Z offsets for other directions.
Rotate the spline to orient the screen. Markers preview the ground targets;
an orange arrow links the line to its parent.

Each launch uses the current position and heading, including during repeats.
The path stays horizontal under pitch and roll; targets use terrain or sea
surface height. Stopping or deleting the line cancels future launches.
Airborne shells and deployed smoke finish their native world-space lifecycles.

## Native cloud layers

| Member | Vanilla emitter | Emission | Particle lifetime | Capacity | Material |
| --- | --- | ---: | ---: | ---: | --- |
| `TW_Smoke_Mortar_Instant.ptc` | `Smoke_instant` | 5 s | 5 + random 1 s | 20 | `Smoke_heavy_white_sheet.emat` |
| `TW_Smoke_Mortar_Dense.ptc` | `Smoke_Dense` | 30 s | 16 + random 3 s | 40 | `Smoke_loop_01.emat` |
| `TW_Smoke_Mortar_After.ptc` | `Smoke_After` | 10 s | 46 + random 4 s | 10 | `Smoke_loop_02.emat` |

The After emitter omits `EmittingTime` and `MaxNum` in the vanilla source.
The table records the native defaults read through Workbench, rather than
assuming a duration from the longest-lived particles. Birth and alpha curves
control each stage's onset and fade; these are not three constant-rate timers.
All three are non-repeating, use the original Ellipse shape and LOD range 0–2,
and retain their original material, curves, wind, offsets, velocity-dependent
births and collision behavior. Splitting the effect preserves its top-level
`MinFPS 30` and `CollisionPreset "{5DC8DBF6E2ACBAF5}"` on every member.

The three member masters live in `Particles/Smoke/Mortar/` with resource GUIDs
`C640000000000221` (Instant), `C640000000000222` (Dense), and
`C640000000000223` (After). Only the original near-white color curves are
replaced by the selected static color. Palette selection, profile replay,
color transitions, and native stop/drain cleanup use the existing component.

## Runtime cost

The three masters use the shared generator and a consumer-owned palette
definition. The default 713-color catalog generates three palettes; a different
definition scales the resource count to `3 * color count / 8`, rounded up
per palette. See
[palette definitions](PALETTE_DEFINITIONS.md).

A client creates three live particle-effect entities for the selected color,
with an authored total capacity of 70 particles across the layers. Capacity
is a ceiling, not a measured constant count. Prior colors may coexist while
draining. The 2,139 available swatches are not all live effects: each live
effect plays one of the eight in its PTC.

Headless playback is enabled. The dedicated engine omits the visual-only
Instant member and retains the two occluding members, Dense and After, matching
vanilla. They retain `Occlusion 12`; this establishes particle configuration
parity, not a separate test of AI visibility behavior.

## Validation and authoring

Check the generated palettes, particle parameters, emission and color transitions.
In multiplayer, check shell impact and cloud cleanup on the server, on a connected
client and on a client that joins while the cloud is active.

For manual generation, target `Prefabs/Smoke/TW_Smoke_Mortar.et` in
**TastyWax > Generate Chromatic Smoke Palettes**. That scopes work to its three
members. Restart Workbench after adding the new resource names. The existing
grenade palettes and Rainbow Veil resources do not need regeneration.

Rendered comparisons and AI visibility behavior remain gameplay checks. The
native replay case tests timestamp boundaries locally; the combined runtime
session also requires the separate real-client join-in-progress assertions.
