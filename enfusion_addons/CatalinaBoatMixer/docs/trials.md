# Trials and tuning

[Boat configs](../README-TECHNICAL.md#projects) own reference bands, acceptance limits and tuning
steps. Boat records in `docs/boats` own hull decisions and reference sources;
[authoring](authoring.md) covers prefab construction.

Commands below run from the CatalinaBoatMixer add-on directory. Local tuning
utilities and the Catalina 79 config live in the private repository.

## Solve the initial tune

For a boat with an authored `native_buoyancy` recipe, fit calm flotation and righting.
Hold propulsion fixed during the fit. Screen finite-depth lift, moving recovery,
rebound work, sampling and force geometry, and the authored attitude and velocity
limits. Check reference bands against measured trials in waves.

`response_requirements` samples combinations of immersion, pitch, roll, water
gradient, vertical/forward speed and angular rate. Named limits bound upward
acceleration, approximate pitch/roll acceleration and lift power. These are
instantaneous rejection screens, with approximate box inertia; they do not
integrate a wave encounter or include propulsion and scripted assistance.
For Catalina, the fixed geometry recipe makes period matching secondary: it
holds the accepted geometry and damping ratios while screening flotation and
entry/exit response. It cannot enlarge the sampling box merely to fit a period.

A scalar depth boost cannot raise the native lift ceiling. Point placement and
upper-point wet entry determine usable reserve; negative depth offsets can make
lift decrease as immersion grows. Judge the full profile and recovery at both
vertical and forward speeds, not only the fully submerged ceiling or calm period.

`preserve_geometry` holds the sampling and application geometry while adjusting
flotation. It preserves effective calm drag and pitch/roll damping unless the
recipe explicitly selects vertical drag. That does not imply unchanged forces
at every wave attitude or depth. Geometry changes couple flotation, periods,
drag and the propulsion lever, so repeat earlier checks after a native solve.

Apply settings through [Workbench authoring](authoring.md#native-buoyancy-in-workbench).
Native-only readbacks must establish inactive reserve/water-motion assistance;
`-Handling 1` alone changes helm handling and does not establish this.
Use the existing assisted workflow for a hull without an authored recipe.

After selecting buoyancy, calibrate propulsion with a fresh calm-water session.
Fit thrust and longitudinal drag while preserving buoyancy and righting. Use
complete ahead, coast and crash-stop evidence whose
readbacks match production and whose powered stages contain no engine stop.
Repeat moving-wave checks afterward. Use the hull's own estimates for initial
propulsion settings until trial evidence is available.

Use source hull dimensions or collision geometry while authoring the model.
Hold propulsion when fitting heave and equilibrium. Check submerged reserve,
hull-inertia assumptions, turning and terrain support in
engine trials. Reference bands scale through `scaled_real_ship`; verify source
scale before comparing a resized model with the real vessel.

## Run trials

Install the dedicated server and required Workshop add-ons. Register new
resources through each owning project's Workbench validation first.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/Run-CBM_Trials.ps1 -Boat Catalina_79
python tools/Summarize-CBM_Trials.py <run>/driving
```

The runner loads the boat addon and starts its sea/driving worlds without the
development addons. Use `-Trial Sea` or
`Driving` for one programme, and `-SessionDirectory` for another output location.
It stops its own servers. Each session includes a manifest, captured boat config,
native logs, samples and generated reports. Keep sessions outside the repository.
Reports use the captured config. Selection verifies local sources, compiled hull
and physics resources, ocean materials and server identity; changes need fresh
captures.

Useful experiments:

- `-Step <name>` runs the config's selected tuning step.
- `-SeaStates 4,6` selects sea blocks; `none` omits them.
- `-DrivingSea 0` selects calm propulsion calibration.
- `-Handling` compares native and authored assisted helm handling; buoyancy
  assistance is controlled separately.
- `-Solo AHEAD` isolates ahead boats, including comparison variants.
- `-Course "x,z,heading"` moves the boats retained by `-Solo`; survey the full
  path before using beam or quartering courses.
- `-ManoeuvreSeconds` changes manoeuvre durations; short runs may miss steady
  speed or complete turns.
- `-ReleaseAfter` observes drivetrain rundown and is excluded from tune selection.
- `-MaxConcurrentServers` limits simultaneous simulations; startup spacing and
  the `-MinFreeGB` memory gate still apply. `-TimeoutSeconds`, `-Port` and
  `-ServerDirectory` control execution.

For the authored head-seas protocol:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/Run-CBM_Trials.ps1 -Boat Catalina_79 -Trial Driving -DrivingSea 8 -ManoeuvreSeconds 180,30,20,40,20,90,40 -Solo AHEAD
```

Compare variants within the same run on ocean-lattice-aligned lanes.
Different speeds eventually move boats out of wave phase.

## Programmes and placement

Sea trials measure calm equilibrium, free decay and point loads before
observing successive seas. Driving trials measure acceleration, speed,
rudder response, coasting, stopping and turning. Watch-only probes record
stationary hulls or wrecks. Shoal guards invalidate manoeuvres that approach
the seabed. Configure build and observation windows long enough for settling.

Survey terrain and check placements:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/Run-CBM_Trials.ps1 -Boat Catalina_79 -Trial Survey -SurveySpacing 50
python tools/place_driving_trials.py Catalina_79 <run>/survey/seabed.csv --check
```

Omit `--check` to print suggested coordinates, headings and turn sides.
`--session <run>/driving` uses recorded paths and a fitted propulsion model.
Without a usable session, placement uses conservative reference bands.
Paths need seabed clearance and separation from every other path and watch-only
boat. Refine the survey or shorten manoeuvres if placement fails.

## Assisted handling

Setting 3's derived assisted handling needs the hull's own drag and turning radius. Measure them
from the calm driving trials at native handling:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/Run-CBM_Trials.ps1 -Boat Montique -Trial Driving
```

Fit drag along the hull from the shipped ahead, coast and crash stop and take the
radius from the shipped turn. Set the helm's Measured values and assisted targets
in Workbench. Measure again after changing thrust,
hydrodynamic drag or the hull. Compare a `-Handling 3` run with the predictions.

## Spin-out lock

Turned too far at full helm, a boat loses headway and spins out. Find the most lock that holds a
full-throttle turn in calm water:

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/Run-CBM_Trials.ps1 -Boat Catalina_79 -Trial Driving -Handling 1 -Solo TURN -LockSearch 40
```

The turning ship tries each lock from `-LockSearch` down, a degree at a time, until a turn keeps
headway for 60 seconds without still slowing at their end, and the run prints that lock. Author it
as the helm's Lock Angle; `build_steering_clip.py` authors the motor's visible swing.

## Tuning in steps

The config's `tuning` section assigns attributes and tests to ordered steps:
float, calm motion, rest in waves, ahead in waves and handling in waves.
Preserve earlier accepted behavior when working on a later step.

```powershell
powershell.exe -NoProfile -ExecutionPolicy Bypass -File tools/Run-CBM_Trials.ps1 -Boat HMAS_Adelaide -Step rest_in_waves
```

A step runs only its required programmes, seas and manoeuvres. Rank a driving
step's sea-state sessions together. Attribute ownership and `approved` gate
ordinary sweeps; the native recipe has its own approval and coupled constraints.
Reopen approval deliberately. Native geometry/drag changes require earlier
checks again even when working on a later step. Acceptance requires driving.

## Sweeping a tune in waves

Preview native candidates to screen their settings and lane placements. Native mode
retains the current production boat as `shipped`, including its assistance,
and adds `native_control` with only assistance disabled. It disables assistance
on named `native_` candidates and enforces the recipe's physical envelope.
The control is diagnostic and cannot be recommended for promotion by the ranker.
The reference is an editable starting point; each run captures its effective
settings in `comparison.json`. Changing the selected reference requires fresh runs.
Apply the same baseline and candidate screens to explicit fixtures.
An optional recipe schedule governs the run; otherwise use the world's
Workbench sea-state and duration controls. **Ahead At Speed** selects a full
underway comparison; propulsion calibration must start from rest.

Sweeps can use a grid or specific candidate settings. Ordinary sweeps use
one tuning step and its unapproved settings. Assistance, damping and
propulsion sweeps retain the production centre of mass and buoyancy geometry;
only flotation changes trigger a draught solve. Their calm-period predictions
describe native forces only, so measure the assisted equilibrium too. Outboard and thrust-point changes
require the corresponding authored propulsion.

Use surveyed lanes. The tool leaves the layer unchanged if lanes cannot fit;
without a survey, seabed clearance is unchecked. Run the printed step command,
inspect effective component readbacks, then compare raw samples. Regenerating
`metrics.csv` is not required for ranking.

Only manoeuvres shared by all variants are compared. Ahead uses the complete
order, including startup and later slowdowns; turns begin at the reference
speed threshold and retain later slowdowns. Rest measurements
use the wait immediately before that manoeuvre. Ranking compares burial,
lift-off, free fall, short skips, landing severity and engine stops against
`shipped` by sea state and course. The worst relative ratio governs, with a sum
breaking ties; denominator floors prevent a zero baseline from dominating.
Native recipes may impose absolute `wave_limits` as well. Catalina requires
no engine drown stops and retains its whole-hull immersion limits; a relative
winner that fails those limits is not eligible for promotion.
Repeated sessions for the same sea and course each retain their paired reference;
the worst ratio across all runs governs. Repeat comparable exposure and swap
lanes or courses before interpreting small differences as improvements.
Partial rankings remain diagnostic: selection requires every configured sea for
the measured driving manoeuvres (or the native recipe's ahead comparison).
General seakeeping limits remain reference columns unless explicitly included in
the native recipe's wave acceptance limits.

Reject comparisons with failed trial stages, malformed samples, incomplete runs,
shoal guards, throttle-release experiments or mismatched source captures.
Drowning may interrupt a manoeuvre: the trial driver restarts after recovery.
A manoeuvre that never resumes is invalid for propulsion calibration, but remains
in the seakeeping comparison with its engine-stop penalty. Reduced speed or slam
after drowning is not evidence of better powered handling. Gameplay still requires
the captain to restart deliberately.

Native contact contradictions and whole-hull flat ocean readings also invalidate
selection. Partial or short query faults can remain in the metrics: inspect
single-row burial spikes and compare the rendered surface before retuning.
Use `-Solo` as a control for inconsistent fleet sampling.

Drive the selected candidate in hosted play before applying it to production.
Remove sweep entities and rerun the applicable steps. Repeat close comparisons
because lane phase and sampled wave exposure can differ.

## Reading the report

`motion-events.json` traces observed native lift-contact loss/recontact and
burial/emergence cycles, including half a second of follow-through. It records
departure velocity, pitch reversal, stern immersion and re-entry acceleration.
Incomplete cycles remain visible and are excluded from completed-event metrics;
if exposure occurs without any complete cycle, those metrics are unavailable.
Crest traces require all native lift points to become dry and then regain contact.
They are water-query proxies, not independent proof of flight or crest position.
The bow-dry rising-water flag cannot establish recontact: it also clears when
the water starts falling. Event comparisons remain subject to the same contact
and water-query quality gates as the aggregate report.
Native comparisons also report measured vertical speeds outside the recipe's
force-screen range. This identifies extrapolation; being inside the range alone
does not validate the combined attitude, water slope or recovery trajectory.

Calm tables compare equilibrium, decay and load response with the model and
reference bands. Sea tables compare motion with a waterplane-driven oscillator;
build diagnostics identify insufficient settling. Driving tables distinguish
measured manoeuvres from model extrapolation. Fits use recorded signed power;
their RMS is a speed residual, and fitting a crash stop ends at its first stop.
Measured acceleration begins from the logged starting speed; model ahead
predictions begin from rest. Extrapolation does not establish top speed or a
complete turn.

Interpret the diagnostics carefully:

- Keel dryness and `airborne_*` report reconstructed native point wetness.
  They do not establish ballistic flight, submerged hull volume or absent forces.
- `freefall_*`, `short_freefall_episodes_per_min` and `slam_g` use body motion.
  Downward water drag can produce free-fall-like acceleration while still wet;
  a physics-step peak can differ greatly from a sustained landing.
- `skips_per_min` counts brief all-points-dry queries, which can include faulty
  contact readings. It does not independently establish airborne motion.
- Hull-end burial and `submerged_*` describe different geometry: a buried bow
  alone does not mean the whole hull is underwater. Query faults can corrupt both.
  Aft-deck readings are separate from a launch-dock sill intended to admit water.
- `engine_stops` retains propulsion interruptions in the seakeeping comparison.
- `contacts` counts entity collisions, not water contact. Displacement-based
  surface estimates do not independently establish the rendered ocean.
- Contact mismatch and waterplane held/lost-reading diagnostics identify suspect
  water data. A centre-of-mass agreement check does not prove every lift point.

Inspect drivetrain columns, effective settings and native logs alongside the
score. See [boat runtime](boat-runtime.md) for the guard and waterplane mechanisms.
