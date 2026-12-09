# Sea-state tuning

Each State 0-9 has a simulation and surface `.emat` pair under `Materials/SeaStates/`.
The [controller prefab](../addon/Prefabs/NS_SeaStateController.et) selects the pairs and owns
transition and hold times and each state's **Wave Height**, the H1/3 a transition's
flashes are counted from; wave and appearance values belong in the materials. States
0-4 use a 256x256 grid and States 5-9 use 512x512; patch sizes are authored per material.
A transition passes through every intermediate state, sharing its duration equally without
holds, and changes the sea only under a flash, once per **Flash Height Step** of wave height it covers: each
flash shows the values interpolated at its state. Boolean, integer and grid options switch
halfway between states. Runtime and Edit-mode grid changes rebuild from a simulation
material with the selected grid. Patch size interpolates at each flash step. Textures, resource bindings and UV modifier
lists must match; editor and runtime reject a mismatch before changing the ocean.
WMO codes describe significant wave height, not period, wavelength or current, so measure
height and spacing after tuning.

State 2 uses native Everon's `oceanSimIsland.emat` and `ocean.emat` values. An offshore
64-probe NS_OceanTest sample on game build 24903726 measured about 0.70 m H1/3
(WMO State 3, slight seas), with a mean passing-wave period of about 4 s. This
preset intentionally occupies our State 2 slot.

## Workbench actions

These World Editor actions are under **Plugins > Nobody's Sea**. Those that change the
ocean need an open world with one native ocean entity, stopped Play, and editable ocean
and controller layers.

- **Edit Sea State Materials** opens a state's two materials. With **Preview** it also
  assigns them to the ocean and every sea controller in Edit mode, sets the controllers'
  **Initial Code** to that state, and turns on live material tuning for the controllers
  and the test configurator.
- **Switch Sea State** does the same assignment without opening the materials. Undo
  restores the previous assignment; save the world to keep it.
- **Preview Sea Transition** runs a temporary transition in flash steps, without the flash.
- **Set Ocean Wind Direction** previews an `OceanWindAngle` of 0-360 degrees, held
  through transition previews. Weather and material files are unchanged.
- **Restore Sea Preview** ends previews and calibration and restores the assigned
  values. Previews add a temporary helper entity, so restore before saving the world.
  Switching state or starting Play also ends them.
- **Calibrate Sea Height**, **Sea Height Calibration Status** and **Stop Sea Height
  Calibration** run the [automatic height calibration](#automatic-height-calibration).

## Edit one state

1. Run **Edit Sea State Materials** with **Preview**. The simulation material holds wave
   geometry; the surface material holds foam, scattering and shore appearance.
2. Press Play in [Playground](testing.md); Material Editor saves then reach the ocean
   without controller resets. Change one control at a time, keeping camera, weather and
   time comparable.
3. Read the [wave HUD](testing.md#wave-hud)'s H1/3, then inspect the moving water from a
   boat and from shore. The [Everon trials](../Trials/README.md) add a flat beach and
   boats.
4. Review adjacent transitions in both directions, and on both peers for multiplayer
   presets. Restore a worse edit; the saved pair is the authority.

For automated captures, run the **SeaState** suite (`tools/Run-NS-Test.ps1 -Suite
SeaState`); **Sea Quick Height**, **Sea Sample Seconds** and the other Sea capture
settings come from the [test settings](testing.md#automated-runs). Its single-station
four-sigma classification can differ from the HUD's H1/3.

## Automatic height calibration

**Calibrate Sea Height** assigns a State 1-8 preset in Edit mode and adjusts only its
`OceanHeightCorrection` until one stable 180-300 s H1/3 sample is within 10% of the
upper limit of the state's WMO band (0.1, 0.5, 1.25, 2.5, 4, 6, 9 or 14 m), then saves
the simulation material. It measures like the HUD, over one patch from the chosen
southwest grid origin. State 0's band has zero width and State 9 has no upper limit, so
neither can be calibrated. Save both materials first, keep every probe offshore and keep
the ocean animating; samples use simulation time, so a slow editor takes longer. Copy a
new reading into the state's **Wave Height** in the controller prefab.

Each correction ramps over ten seconds, then measures afresh. Calibration restores the
saved correction without saving after ten corrections, five minutes without a consistent
sample, 30 minutes, a material edit, a state switch, a preview, **Stop Sea Height
Calibration**, **Restore Sea Preview** or Play. **Sea Height Calibration Status**, the
viewport panels and `NS_CALIBRATION` log lines show progress. Stop before saving the
world so its temporary helper is removed.

Workbench scripts start one state with `NS_SeaHeightCalibrationPlugin.Start(state,
origin, out reason)` and read the outcome from `NS_SeaHeightCalibration`; only a result
with `m_Saved` confirms the save.

## Useful controls

- **Amplitude / height correction:** amplitude has a nonlinear response; height
  correction changes vertical scale. Remeasure after changing either.
- **Patch size / grid:** patch size changes physical mode spacing; grid size changes
  sampling resolution and cost. Changing patch size requires rechecking height, timing,
  appearance and boat response.
- **Choppiness:** changes horizontal displacement, sharpness and foam. Hold the
  state's saved value fixed while comparing other controls; inspect folds and slits.
- **Foam:** compute power generates foam; immediate power strengthens the current
  compression response; dissolve controls persistence. Surface `FoamPower` shapes the
  mask and must stay positive. Use zero mask sharpness to disable surface foam.
- **Scattering:** use dark colour, visibility and sharpness together. The native mask
  provides soft upper-wave emphasis rather than an exact mean-sea-level cutoff.
- **Normal power:** different normal powers can make the water visibly move fast during
  a transition. State 2 retains native Everon's values; inspect its adjacent transitions.
- **Shore waves:** length, amplitude, sharpness, speed and depth fade are separate
  controls. Shore foam is phase-locked and does not implement a breaking-fluid solver,
  detached whitewater or airborne spray.

Native short-wave damping is `exp[-k^2 * (L * setting)^2]`, with
`L = OceanWindSpeed^2 / OceanGravity`; the setting is a fraction of that scale, not
metres. FFT and shore depth fades use
`pow(saturate((depth - end) / (start - end)), exponent)`. Keep start greater than end.
Shore length also affects horizontal displacement at fixed shore sharpness.
One shore wave lasts `sqrt(2 * pi * length / 9.81) / speed` seconds, and skip count N
shows one crest per N + 1 waves. States 3-9 share a 5.56-second wave so blends between
them do not slide crests; skip count matches the crest interval to the open sea.
Wind influence fades shore waves by the world weather wind against the shore, not by
the ocean material's wind angle.
