# Implementation guide

## Static smoke colors

1. Inherit `Prefabs/TW_ChromaticSmokeEmitter.et` as the logical smoke entity
   and assign the implementation's own member master PTC(s); the generic
   prefab intentionally has no default members or generated palettes.
2. A smoke source is a **composition of member master PTCs** (a "virtual
   PTC"): set the ordered `m_aReferenceParticleEffects` list, or the legacy
   single `m_rReferenceParticleEffect` for a one-member source. Generation
   projects and recolors every emitter of a member in place, and every
   emitter plays: on each puff for a source with physics puffs, otherwise in
   the member's one fixed-position effect (LOD variants are emitters paired
   by `LodMin`/`LodMax` in one member). Compositions that reference the same
   member PTC and color definition share its generated palette.
3. Assign `m_rPaletteDefinition` to a consumer-owned `.conf` for independent
   hue/saturation/value counts, or retain the default definition. See
   [per-consumer color definitions](PALETTE_DEFINITIONS.md).
   Call `SetColorRGB(red, green, blue)` with arbitrary 8-bit channels. The
   component selects the nearest fixed color from `TW_StaticSmokePalette`; all
   members of a source wear the same color.
4. Building the consumer prefab refreshes existing palettes. A member with no
   palette yet is built from the explicit
   **TastyWax > Generate Chromatic Smoke Palettes** action. Choose the master
   PTC or consumer prefab in its target dialog; **All Discovered** is an
   explicit global refresh. The next dialog lists the selected master/definition
   pairs and total swatch-file count before writing anything.
5. Configure runtime particle behavior through a shared
   `TW_SmokeProfileSnapshot`, or the component's emitter-parameter API (the
   emitter index addresses the member slot). `SetBirthRate` is
   ratio-preserving across slots; per-slot absolute control goes through
   `SetFloatEmitterParam(slot, EmitterParam.BIRTH_RATE, value)`.
6. Call `StartEmission()` and `StopEmission()` for lifecycle control.

Each source materializes one effect per member slot for the selected color. A
change of selected color lets the old effects drain before deletion.
`SetBlendColorRGB` remains a source-compatible alias with the same behavior.

The configurable canonical definition and index ordering are documented
in [STATIC_SMOKE_COLOR_SPEC.md](STATIC_SMOKE_COLOR_SPEC.md).

### Generated resource ownership

Generated palette PTCs are shells: compile-time particle settings remain baked,
while runtime-replayable member settings are captured and applied when an
effect starts. The shared parameter registry owns this boundary. See the
[static smoke specification](STATIC_SMOKE_COLOR_SPEC.md#generation) for the
canonical generation and runtime replay contract.

### Rebuilding resources

Edit/save a member master PTC or save/rebuild a consumer prefab referencing
it. `TW_StaticSmokePaletteGeneratorPlugin` discovers members through both
component properties together with the assigned color definition. Default
palettes live in `Generated/`; custom definitions use
`Generated/Palette_<definition GUID>/` beside the master.
The composition list takes precedence over an inherited single reference,
matching runtime selection. For a manual Rainbow Veil refresh, choose
`Particles/RainbowVeil/RV_TWSmokeProfile_Master.ptc` in the generator's target
dialog and leave **All Discovered** unchecked. Preflight, generation, and stale
swatch reporting then inspect only that target. A single Resource Manager
selection pre-fills the target; it can also be picked directly from any module.
Generated PTCs and metadata are tracked; commit regenerated changes rather than
editing generated files by hand.
If generation creates new resource names (including after increasing hue count
or changing variant values), restart Workbench once. Rebuilding an existing
resource set does not require a restart.

Regeneration is content-driven. Each swatch shell is serialized to a scratch
file and compared against the existing output, and only differing files are
written and rebuilt. Editing a runtime-replayable member parameter therefore
rebuilds nothing (`changed=false unchanged=N`): the new value flows through
the runtime profile capture instead. Editing a compile-time parameter, the
assigned color definition, or the layout rewrites exactly the affected files.

The build hook never creates a palette that does not exist yet; it fails with
`reason=palette_required`. A commandline run fails the same way unless it
passes `-create=1`, which builds the palette. The explicit menu run builds it
after confirmation. Script cannot delete addon files, so the menu run reports
stale swatches (`event=stale_swatch`, e.g. after shrinking the selected
definition) for manual deletion in Resource Manager.

`EnfusionMods/tools/TastyWax/Invoke-TastyWaxPaletteGeneration.ps1` at the repository root runs the
same generator headless, without a Workbench window:

```powershell
./EnfusionMods/tools/TastyWax/Invoke-TastyWaxPaletteGeneration.ps1 -Master ./EnfusionMods/RainbowVeil/Particles/RainbowVeil/RV_TWSmokeProfile_Master.ptc
```

It takes `-Master` (with an optional `-Palette`), `-Prefab`, or `-All` with
`-ProjectPath`, mirroring the menu's target dialog. `-Create` builds missing
palettes; without it a missing palette fails with `reason=palette_required`.
Workbench loads the project that owns the target, so that project's closure
must include TastyWax. The script prints each `TW_CHROMATIC_SMOKE_GENERATOR`
result line and exits 1 on a failed result, no result, a compile failure or
crash in the log, or a run longer than `-TimeoutSeconds`. The engine's
"Application hangs" watchdog line is not treated as a failure, because a cold
resource database imports synchronously for a while. Close any Workbench with
the same project open first.

Each consumer chooses a typed `.conf` through `m_rPaletteDefinition`; an empty
assignment retains `Configs/TW_StaticSmokePalette.conf`. Edit that definition's
base hue count, saturation steps, value variants and per-variant hue counts,
and standalone neutrals. Validation retains the 720-color ceiling per
definition (`sum of variant hue counts + standalone neutrals`).

A definition rebuild refreshes only discovered pairs assigned to it. A master
rebuild refreshes all discovered definitions using that master. A manual master
target with several definitions requires an explicit **Palette Definition**;
a prefab target always uses its own assignment. The color wheel can preview
any definition, and publish/reset now accept a chosen draft and published
definition. Existing consumers retain the default 713 colors until reassigned.
See [PALETTE_DEFINITIONS.md](PALETTE_DEFINITIONS.md) for the complete workflow,
runtime API, Rainbow Veil configuration and resource identity contract.

## Selectable grenades

Keep `TW_ColorSelectableSmokeGrenadeComponent` and the RGB30 network
contract for anything related to picking and replicating a color. Both grenades
share vanilla M18-derived single-emitter masters. Both currently use Main and
Far; Near is retained but disabled as described in [the shared grenade
implementation](M18_SMOKE.md#near-layer). Each prefab inherits its own vanilla
weapon. RDG-2 preserves its model,
animations, fuse, audio, ballistics, physics, inventory and UI settings while
assigning the same smoke masters and particle playback options as M18.
Only their final call to `SetColorRGB` crosses into static resource selection.

Do not pre-quantize picker state to a swatch index. Preserving the requested RGB
keeps preview, replication, and future catalog revisions decoupled from the
physical grenade state.

The [shared grenade implementation](M18_SMOKE.md) documents the three palettes, native
particle behavior, lifecycle, server occlusion path, resource compatibility and
validation. Its three members share the default 713-color definition and create
2,139 swatches shared by both grenades. To change that budget for both, assign
the same `m_rPaletteDefinition` to both grenade components. Shared master or
definition edits affect both consumers; their weapon settings remain independent.

## Mortar smoke

Use `{C643000000000010}Prefabs/Smoke/TW_Smoke_Mortar.et` for the common vanilla
M819/D832DU cloud. Its three members preserve the instant, dense and lingering
smoke layers and share the selected color. It inherits the generic emitter,
starts white, and enables native headless occluding layers. Disable
`m_bEmitOnStart` in consumers that need an explicit trigger.

The three mortar palettes use the existing default definition, with independent
particle resources because their baked shapes and curves differ from grenades.
Target the mortar prefab to generate only these members. See
[MORTAR_SMOKE.md](MORTAR_SMOKE.md) for the implementation, cost and native checks.

For a native single-shell drop, use
`{C643000000000011}Prefabs/Smoke/TW_MortarSmokeDrop.et`. On the server, call
`TW_MortarSmokeDropComponent.Drop(targetPosition, red, green, blue)`, or find the
component on a placed instance and call `Fire(red, green, blue)` once. The color
is fixed before the native launch delay; smoke starts at collision and ends
naturally. The scriptable drop is not registered in Game Master. Its internal
cloud shares the same palettes, so target `TW_Smoke_Mortar.et` for generation.

## Flares

Use `Prefabs/Weapons/TW_Flare_M127A1_ColorSelectable.et` or
`Prefabs/Weapons/TW_Flare_RSP30_ColorSelectable.et` for handheld flares with the
same color controls as the smoke grenades. Each retains its native weapon
behavior. The selected color is locked when fired and transferred through the
native rocket and submunition stages.

For a scriptable mortar-flare event, use
`{C643000000000031}Prefabs/Flares/TW_MortarFlareDrop.et` and call
`TW_MortarFlareDropComponent.Drop(targetPosition, red, green, blue)` on the
server, or call `Fire(red, green, blue)` once on a placed component. It mirrors
vanilla's one-second delay and 75 m illumination-flare deployment. There is no
Game Master event registration. Flares use runtime light color and native
particles/materials, so no palette generation is needed. See [FLARES.md](FLARES.md).

## Authoring verification

- Start from `Prefabs/Smoke/TW_Smoke_Mortar.et` and the master PTCs it
  references for the file layout of a new smoke.
- Run the generator for a prefab containing
  `TW_ChromaticSmokeEmitterComponent` and confirm it reports `changed=true`.
- Open `Worlds/Authoring/TW_PaletteEditor/TW_PaletteEditor.ent` with
  `Open-World-TW_PaletteEditor.cmd` for the hue atlas, hue strip, and paired
  exact-request/palette-result acceptance ring.
- Compile the project in Workbench after changing production scripts or
  resources.

Resource/script compilation and the graphical editor require Workbench.
