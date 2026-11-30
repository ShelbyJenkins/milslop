# Foam validation for a new CBM boat

Use Trials' `Prefabs/Testing/CBM_FoamValidation.et` for a graphical test.
Telemetry establishes emission mechanics; calibrated captures and visual
review establish appearance. The driver does not acquire visual masks.

The foam mat plays its file as authored: the script never changes its BirthRate, Lifetime or
emitter size, and only places it and switches its births on and off. The width, lifetime and
coverage limits below were written when the script set those values; they now judge the foam
file's own. Requested births are the file's first emitter's BirthRate while the mat births.

## Collect telemetry

1. Place one unoccupied boat on unobstructed water and name it `CBM_Boat`, or
   set Boat Name on the validation component.
2. Add one validation driver. Never let two test components drive the same helm.
3. Configure achievable ahead/astern targets and powered durations in Workbench.
   Allow acceleration and at least two foam lifetimes of steady travel.
4. Press Play. Observe powered ahead/astern travel, coasting and disabling.
   The driver restores saved effect/fuel state and releases the helm afterward.

Analyze the graphical client's log from the CatalinaBoatMixer add-on directory:

```powershell
python tools/validate_foam.py --log <water-script.log> --out <output-dir>
```

Require a completed log, continuous sampling, births/population consistent with
motion and lifetime, a source at the stern point ahead and astern, and drainage after
disabling. Exact mechanics and limits belong to the analyzer and
`tools/foam_validation_limits.json`.

For dry gating, collect a separate initially dry powered segment with the same
boat and driver. Pass it as `--dry-log <dry-script.log>`; omit later coast/disabled
stages from that input. Headless execution cannot validate client particles.

The analyzer writes reports and distinguishes failure from incomplete inputs.
Missing visual or dry data must remain unverified rather than becoming a pass.

## Optional visual evidence

Supply top-down images calibrated to the water plane, with the emitting edge
at top centre and the trail downward. Astern the boat backs over its foam, which comes out
from under the bow: put the bow at top centre for astern views, and
exclude the hull. Include room beyond the expected trail width and enough
length to measure continuity.

Use multiple independent steady-travel frames for each direction. Record
telemetry-relative times, metric width/length and speed. Supply either:

- A foam-only binary mask with documented segmentation.
- A foam-on/off pair with identical frozen state, camera, lighting and exposure.

Whitecaps invalidate raw brightness segmentation. Ordinary screenshots hidden
by the hull or pairs taken after the ocean moves cannot establish these inputs.
Preserve captures and calibration outside the repository.

Create a manifest beside the images; add the required frames for both directions:

```json
{
  "schema": 1,
  "frames": [{
    "phase": "ahead",
    "time_s": 140,
    "speed_kn": 20,
    "steady_seconds": 60,
    "beam_m": 10,
    "width_m": 20,
    "length_m": 110,
    "calibration": "top_down_water_plane",
    "origin": "hull_edge_top_center",
    "mask": "ahead_140_mask.png",
    "foam_only_mask": true
  }]
}
```

For paired images, replace the mask fields with `on`, `off` and
`matched_state: true`. Image analysis requires Pillow.

```powershell
python tools/validate_foam.py --log <water-script.log> --dry-log <dry-script.log> --visual <visual.json> --out <output-dir>
```

Inspect source gaps, sustained trail width, continuity, lane coverage and
detached patches. Visible-distance acceptance scales with actual speed; native
lifetime alone does not prove visible reach. Frame time, direction, speed and
beam must agree with telemetry. The tool trusts supplied calibration and
segmentation provenance.

## Shared limits and approval

Review a reference appearance before setting `appearance_limits_approved`.
Use the versioned shared limits; document a deliberate `--limits` exception
rather than loosening thresholds to clear a failure. A particle-count budget
does not measure GPU performance.

## Offline regression tests

```powershell
python -m unittest discover -s tools/tests -p test_validate_foam.py -v
```

Synthetic fixtures validate the analyzer, not rendered game appearance.
