# Per-consumer color definitions

Each `TW_ChromaticSmokeEmitterComponent` has an `m_rPaletteDefinition` resource
picker under **Tasty Wax / Color**. It selects an engine-native
`TW_StaticSmokePaletteDefinition` `.conf` for every member of that composition.
An empty assignment uses `Configs/TW_StaticSmokePalette.conf`, preserving the
existing 713-color preset, generated filenames, and resource GUIDs.

Consumers may use different definitions in the same world. Two consumers share
generated assets when **both their member master PTC and definition match**.
Sharing a definition does not merge different particle behaviors into one PTC.

## Choose the color budget

1. Duplicate the default `.conf` in Workbench into the implementing addon.
   Give the copy its own registered resource GUID; do not copy the default's
   metadata identity.
2. Edit the base hue count, saturation bands, value entries within each band,
   and standalone neutral entries. A value entry's hue count of zero inherits
   the base count; a positive count can reduce it for that variant.
3. Assign that resource to the consumer's `m_rPaletteDefinition`.
4. Run **TastyWax > Generate Chromatic Smoke Palettes** and select the consumer
   prefab. The tool reads its masters and assigned definition. The build
   confirmation lists the pairs and total swatch-file budget before writing.
5. Restart Workbench after creating new resources. Restart Play after changing
   a definition; existing selections retain their original catalog snapshot.

Counts are authored as arrays, so saturation/value counts are the number of
entries you add. They are not restricted to a fixed layout. For example:

```text
TW_StaticSmokePaletteDefinition {
 m_iHueCount 24
 m_aSaturationSteps {
  TW_StaticSmokePaletteSaturationStep {
   m_iSaturationPercent 100
   m_aValueValues {
    TW_StaticSmokePaletteValue { m_iValuePercent 100 }
    TW_StaticSmokePaletteValue { m_iValuePercent 50 }
   }
  }
  TW_StaticSmokePaletteSaturationStep {
   m_iSaturationPercent 50
   m_aValueValues {
    TW_StaticSmokePaletteValue { m_iValuePercent 100 }
    TW_StaticSmokePaletteValue { m_iValuePercent 50 }
   }
  }
 }
 m_aNeutralValueValues {
  TW_StaticSmokePaletteValue { m_iValuePercent 100 }
  TW_StaticSmokePaletteValue { m_iValuePercent 75 }
  TW_StaticSmokePaletteValue { m_iValuePercent 50 }
  TW_StaticSmokePaletteValue { m_iValuePercent 25 }
  TW_StaticSmokePaletteValue { m_iValuePercent 0 }
 }
}
```

This example produces `24 × 2 × 2 + 5 = 101` colors per member master.
The 720-color validation ceiling applies independently to each definition.
Duplicate realized RGB values are rejected. This example is a sizing guide;
it is not a chosen replacement preset for the grenades.

## Rebuild scope and resource identity

- A prefab build refreshes its assigned master/definition pairs.
- A master build refreshes the discovered definitions using that master.
- A definition build refreshes the discovered masters using that definition.
- **All Discovered** explicitly processes all discovered pairs. Discovery is
  deduplicated and rebuilt from current prefab assignments.
- A manual master target accepts a **Palette Definition** picker. If omitted,
  the tool uses its sole discovered definition, or the default for an unused
  master. Multiple definitions require an explicit choice.
- The commandline `-master` path accepts `-palette={GUID}path.conf`.
  `-prefab` reads the prefab's assignment, and `-all=1` processes all
  discovered pairs. Hooks and commandline runs refresh existing palettes; the
  menu, or a commandline run with `-create=1`, also creates missing swatches
  after increasing the color count. See
  `EnfusionMods/tools/TastyWax/Invoke-TastyWaxPaletteGeneration.ps1` in the
  [implementation guide](IMPLEMENTATION_GUIDE.md).

The default remains `Generated/<Member>_C####.ptc`. Custom definitions use
`Generated/Palette_<definition GUID>/<Member>_C####.ptc` with GUIDs derived from
the master GUID, definition GUID and index. Definition contents are not part
of the identity: editing a definition updates its existing numbered files.
Shrinking reports only that pair's excess indices for manual deletion in
Resource Manager; it does not flag another definition's files as stale.

All generated PTCs and metadata are tracked. Commit the selected pair's outputs
when adopting a new definition. Existing checked-in consumers still use the
default; this feature does not change their current color budgets or particle
behavior.

## Runtime and Rainbow Veil

`SetPaletteDefinition(resource)` can configure an emitter before initialization.
It preserves the requested RGB and resolves it against the new catalog.
`SetReferenceEmitterSource` copies the source's definition along with its
composition. Once initialized, an emitter's definition is fixed for its lifetime.
The network contract remains RGB30; palette indices are local to each catalog.

`TW_StaticSmokePalette.GetCatalog(resource)` returns the shared catalog for a
definition. Selections and hue rings retain it, including their index bounds,
RGB values and names. Existing static APIs default to the original definition
and also accept an optional final definition resource argument.

Rainbow Veil's **Curtain Smoke / Rainbow Smoke** configuration exposes
`m_rPaletteDefinition`. Its hue ring and spawned emitters use that same resource.
For automatic rebuild discovery, assign the matching master and definition to
`Prefabs/Presentation/RV_CurtainSmokePaletteSource.et`, or to another authoring
prefab containing a disabled TastyWax emitter. As with the existing master
assignment, a dynamically configured world source needs this prefab opt-in;
TastyWax does not discover arbitrary world-script assignments.

## Palette editor

Set the color wheel's existing definition picker to the draft you are editing.
**Publish Palette Editor Draft** and **Reset Palette Editor Draft** now show
both a published-definition picker and a draft picker. Publish replaces the
chosen definition's contents while keeping its GUID and refreshing only its
consumers. Reset copies the published contents back to that draft. The existing
canonical/draft pair remains the initial choice. Keep drafts separate from
consumer assignments when you want preview edits to stay out of generation.

## Validation

`EnfusionMods/tools/TastyWax/Validate-TastyWaxSmokeGeneration.py` runs native Workbench checks in a
disposable addon copy. It checks different definitions on one master, catalog
selection and hue-ring context, stable default identities, custom GUID/path
separation, discovery deduplication, scoped rebuilds, shrinking/growing, and
publish/reset. It compares particle-file hashes and timestamps to catch writes
to unrelated definitions and grenade palettes.

Pass `--workshop-addons '<Arma Reforger workshop addons directory>'` to include
the actual Rainbow Veil scripts and its existing smoke-layout/hue-ring tests.
That directory must contain Rainbow Veil's installed `TornadoAndEarthquake`
dependency. The runner invokes the production rebuild callback with native
metadata explicitly because commandline startup precedes the editor plugin
lifecycle. Interactive dialogs and rendered particle behavior are not automated.
