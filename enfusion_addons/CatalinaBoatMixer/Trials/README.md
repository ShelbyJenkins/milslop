# CBM Development

`CatalinaBoatMixerPublicTrials.gproj` owns the regression harness, benchmarks,
camera and contact recorders, sinking diagnostics, Montique's helm and
sequence regression worlds, and Adelaide's recorded flight-deck and sinking worlds
and test prefabs. It depends on CBM Core and Montique.
`CBM_DEVELOPMENT` enables the instrumented checks while this project is loaded.

The Workbench launchers live in [tools](tools). The check and tuning runners
live in the private repository under `EnfusionMods/CatalinaBoatMixer/tools`. The launchers use the
[world manifest](../../tools/world-addons/CatalinaBoatMixerPublicTrials.json) to load
Adelaide for its worlds. When opening a world directly in Workbench, load
Adelaide for the worlds listed in the manifest.

Flight-deck tools under `Scripts/Game` are split by purpose:

- `Checks/ShipAcceptance` and `Testing/ShipAcceptance`: shared ship checks,
  recorders and Workbench settings. Each boat owns its geometry, fixture lists
  and test worlds. See `docs/flight-deck.md` in the private repository's Catalina Boat
  Mixer suite for ship integration.
- `Checks/LibraryDiagnostics`: physics investigations and benchmarks for library
  maintenance. See `docs/checks.md` in the private repository's Catalina Boat Mixer
  suite for the engine checks.
