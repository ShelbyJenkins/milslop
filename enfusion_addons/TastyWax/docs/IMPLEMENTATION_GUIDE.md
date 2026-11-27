# Author a chromatic smoke source

1. Inherit `Prefabs/TW_ChromaticSmokeEmitter.et`. Assign member masters through
   `m_aReferenceParticleEffects` or the legacy single reference. The list takes
   precedence. Every emitter in a member plays in one effect, or on each
   carrier for [physics puffs](PHYSICS_PUFFS.md).
2. Keep the default `713` colors or assign a
   [palette definition](PALETTE_DEFINITIONS.md). A master and definition pair
   shares its generated resources across consumers.
3. In Workbench use **TastyWax > Generate Chromatic Smoke Palettes**. Select the
   master or prefab and review the swatch count. Saving or rebuilding refreshes
   existing palettes. Commit changed PTCs and metadata. Restart Workbench when
   new resource names are generated.
4. Set color with `SetColorRGB`. Configure runtime tuning with a shared
   `TW_SmokeProfileSnapshot` or the [emitter API](../README-TECHNICAL.md#runtime-smoke-api).
   `SetBirthRate` preserves ratios across members. Use
   `SetFloatEmitterParam(slot, EmitterParam.BIRTH_RATE, value)` for a single
   member. Call `StartEmission()` and `StopEmission()` to control emission.

## Command-line generation

From the private repository, run `milslop/enfusion_addons/TastyWax/tools/Invoke-TastyWaxPaletteGeneration.ps1`.
It accepts `-Master` with optional `-Palette`, `-Prefab`, or `-All` with
`-ProjectPath`. The target project must load Tasty Wax. Use `-Create` to
generate missing palettes. Close other editors using the same project before
generation. The tool reports the Workbench log and generator verdict.

See the [static smoke specification](STATIC_SMOKE_COLOR_SPEC.md) for baked
and runtime settings, swatch identity, and output ownership.
