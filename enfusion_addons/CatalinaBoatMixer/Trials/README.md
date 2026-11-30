# CBM Development

`CatalinaBoatMixerPublicTrials.gproj` owns the regression harness, benchmarks,
camera and contact recorders, sinking diagnostics, Montique's helm and
sequence regression worlds, and Adelaide's recorded flight-deck and sinking worlds
and test prefabs. It depends on CBM Core and Montique.
`CBM_DEVELOPMENT` enables the instrumented checks while this project is loaded.

The Workbench launchers live in [tools](tools). The [check and tuning runners](../tools)
live in the parent add-on. The launchers use the
[world manifest](../../tools/world-addons/CatalinaBoatMixerPublicTrials.json) to load
Adelaide for its worlds. When opening a world directly in Workbench, load
Adelaide for the worlds listed in the manifest.

Flight-deck tools under `Scripts/Game` are split by purpose:

- `Checks/ShipAcceptance` and `Testing/ShipAcceptance`: shared ship checks,
  recorders and Workbench settings. Each boat owns its geometry, fixture lists
  and test worlds. See [ship integration](../docs/flight-deck.md).
- `Checks/LibraryDiagnostics`: physics investigations and benchmarks for library
  maintenance. See [engine checks](../docs/checks.md).
