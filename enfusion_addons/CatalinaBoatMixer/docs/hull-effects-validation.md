# Hull mist and wake validation

Use the graphical validation drivers for Core's hull effects. See
[boat runtime](boat-runtime.md) for configuration and
[authoring](authoring.md#water-effects) for source placement.

## Run without screenshots

Place one unoccupied boat named `CBM_Boat` on unobstructed water and add one
Trials validation prefab:

- `Prefabs/Testing/CBM_MistValidation.et`.
- `Prefabs/Testing/CBM_WakeValidation.et`.

Set leg duration and speed targets in Workbench. Allow a large ship enough time
to reverse. Press Play and observe straight travel and both turns ahead/astern,
coasting and disabling. The driver restores saved effect/fuel state and releases
the helm; camera capture is separate.

Analyze the graphical log from the CatalinaBoatMixer add-on directory:

```powershell
python tools/validate_hull_effects.py --log <water-script.log> --out <output-dir>
```

Check actual travel direction and turning, per-source emission/population,
capacity, outward clearance, water/contact gating and drainage. A command to
reverse or turn does not establish that the boat did so. Inspect blocked
emitters and steep-wave source clearance rather than relaxing limits.

For dry gating, provide a separate initially dry powered segment with matching
mode and hull dimensions through `--dry-log`. Require a completed water sequence
and inspect native errors. Missing dry or visual input remains unverified.

## Visual evidence

Telemetry cannot establish wet appearance, texture quality or old particles
intersecting the hull after a turn. Acquire calibrated top-down masks separately:
unoccluded effect, hull footprint and a tightly framed review region. Ordinary
occluded screenshots cannot prove an overlap pass. Retain captures and
calibration outside the repository.

Supply multiple independent frames for every powered phase:

```json
{
  "schema": 1,
  "appearance_limits_approved": false,
  "oblique_reference_approved": false,
  "frames": [{
    "phase": "ahead",
    "time_s": 55,
    "calibration": "top_down_water_plane",
    "pixels_per_metre": 20,
    "unoccluded_effect_mask": true,
    "effect_mask": "ahead_55_effect.png",
    "hull_mask": "ahead_55_hull.png",
    "region_mask": "ahead_55_region.png",
    "sources_px": [[180, 120], [320, 120]]
  }]
}
```

Pass the manifest with `--visual <manifest.json>`. Use source coordinates
matching the selected effect and frame times matching telemetry. Inspect source
gaps, hull overlap and coverage; wake must remain connected to its sources,
while mist can contain detached droplets. Limits and minimum inputs belong to
the analyzer.

Review oblique/side views in calm water and waves for spray height, clumps,
waterline attachment, flat stamps and popping. Approve both masks/limits and
oblique appearance before setting the manifest's approval flags. The analyzer
trusts capture provenance; binary masks cannot replace that visual judgment.

## Offline regression tests

```powershell
python -m unittest discover -s tools/tests -p 'test_validate*.py' -v
```

Synthetic fixtures validate mechanics and image analysis, not live appearance.
