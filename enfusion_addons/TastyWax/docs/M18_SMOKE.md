# Shared M18 and RDG-2 layered smoke

The selectable M18 uses the three smoke emitters from
the installed vanilla `Smoke_grenade_M18_Green.ptc`, split into single-emitter
masters for TastyWax. Only the smoke color is replaced by the selected palette
color. Both grenades compose only the Main and Far masters; see
[Near layer](#near-layer). The selectable RDG-2 inherits the vanilla
`Smoke_RDG2.et` and assigns the same M18 smoke masters. Each grenade preserves its own model, fuse,
audio, animations, throw and safety behavior, inventory, physics and UI settings.
The particles alone are shared: the same layers, 90-second emission, palette
definition and playback options. Each grenade's native trigger starts its
TastyWax emitter. The editable wrappers retain their M18/US and RDG-2/USSR labels.

## Palettes and live effects

| Member | Master GUID | Client LOD | Authored rate / velocity rate | Lifetime | Material |
| --- | --- | --- | --- | --- | --- |
| `TW_Smoke_M18_Near.ptc` | `C640000000000205` | 0 | 10 / 7 | 5 seconds | `Smoke_heavy_white_sheet.emat` |
| `TW_Smoke_M18_Main.ptc` | `C640000000000211` | 0–1 | 3 / 1 | 11 + random 4 seconds | `Smoke_loop_01.emat` |
| `TW_Smoke_M18_Far.ptc` | `C640000000000212` | 2 | 0.8 / 1 | 11 + random 4 seconds | `Smoke_loop_01.emat` |

All masters live in `Particles/Smoke/Grenades/M18/`. Each retains the original
emitter name, material, shape, LOD limits, capacity, particle and master curves,
motion-dependent births, wind, collisions, occlusion and 90-second non-repeating
emission. Rates above are coefficients; the authored curves and movement modify
the actual birth rate.

The prefab's ordered `m_aReferenceParticleEffects` list selects Main and Far.
Its single-reference field points to Main for compatibility with the
primary-profile API and inherited consumers that clear the composition list.
The RGB30 picker, replication and stock timer trigger remain the deployment
contract. Both layers use the same resolved color.

At the default 713 colors, both grenades share three generated palettes. A
client creates two live effects for the selected color: Main at LOD 0 and 1,
and Far at LOD 2. Changing the [palette definition](PALETTE_DEFINITIONS.md)
changes the number of generated resources, not the number of live layers.

RDG-2 now uses M18's 90-second emission and layer orientation, with no separate
ignition flame. The 90 seconds describes particle emission,
not the weapon's fuse; RDG-2 retains its own native fuse and safety behavior.

## Near layer

The Near master mirrors the vanilla M18 and RDG-2 `smoke_01` emitter. In engine
1.8.0.13 its effects can crash the client, mostly in a smoke's first seconds and
more often when the machine is loaded. Zeroing `VelAffect` or
`ParentVelRelToAir` did not prevent it; Main and Far never showed it. The
grenades therefore compose Main and Far only until an engine update fixes it.
The Near master and its palette stay generated so the
layer can return. To re-add it, put Near back as the first entry of both
grenade prefabs' `m_aReferenceParticleEffects`, point their
`m_rReferenceParticleEffect` back to Near, and set `m_GrenadeSlots` in
`milslop/enfusion_addons/TastyWax/tools/tests/TW_M18SmokeValidationPlugin.c` in Mil Slop to `{0, 1, 2}`.

## Runtime lifecycle

`m_bUseParentAsVelocitySource` is enabled on both grenades so attached effects use the
grenade's physical velocity, including while it tumbles. The default remains
disabled for existing non-grenade consumers.

Generated resources retain `BirthRateVel`, which has no writable runtime enum.
Zeroing ordinary `BIRTH_RATE` is therefore insufficient to stop a moving plume.
The runtime now initializes and pauses a new effect synchronously, restores its
profile, and then resumes it before the next simulation frame. Stopping a source
or changing its color calls native `StopEmission()` so existing particles decay.
Reactivating a stopping effect first restores its native playing state, then
pauses and reapplies the profile: native `Play()` otherwise resets rate and
`Repeat` to the generated resource defaults.

Finite effects are checked for native completion. Once every member has stopped,
the component releases the group and clears the emission request. Emission is
not cut off by a guessed timer; the native 90-second duration and particle
lifetimes determine when the group has finished.

Both grenade emitters enable `m_bPlayOnHeadlessClient`. Profile capture accepts the engine's
empty layout for a visual-only member while retaining its composition slot. It
spawns only members that the headless engine actually loaded. In the inspected
1.8.0.13 build, vanilla and TastyWax both retain **Main and Far**, with Near
omitted. Both occluding layers preserve `Occlusion 12`. Other consumers keep
their previous headless opt-out until explicitly enabled.

## Validation

The authoring runner checks palette generation, native parameters, grenade
behavior, emission lifecycle and color transitions. `Run-MultiplayerValidation.cmd`
reuses the native headless particle/burnout assertions in its server session
before client input, color replication and late joining. `--server` remains a
standalone diagnostic subset; AI visibility is a separate observation.

```powershell
python milslop/enfusion_addons/TastyWax/tools/Validate-TastyWaxM18.py --workbench '<Workbench executable>' --game-addons '<Arma Reforger>/addons'
```

The runner uses a disposable addon in the system temporary directory. `--apply` copies its validated
M18 swatches and metadata back into the source addon; `--runtime-only` skips
generation when checking runtime edits. Test scripts stay outside production
`Scripts/` and are copied only into the disposable addon.

The palette regression runner checks shared master/definition discovery and
Rainbow Veil rebuild isolation. Rendered appearance and smoke-loop timing
remain manual checks.
