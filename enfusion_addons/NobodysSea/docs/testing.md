# Test worlds and suites

Nobody's Sea uses two worlds. Each automated suite spawns its own fixture; Playground
spawns the standard rig.

- [NS_OceanTest](../addon/Worlds/Testing/NS_OceanTest/NS_OceanTest.ent) is standalone. Use it
  for sea states, weather coupling, ocean current, floating props, networking, and
  performance. A submerged terrain tile beneath the dock supplies the terrain bounds
  required by native player spawning.
- [NS_RiverTest](../addon/Worlds/Testing/NS_RiverTest/NS_RiverTest.ent) uses Everon and adds
  `NS_PlaygroundCreek`, a raised, widened copy of Buhrstone Creek. Use it for river
  current, river swimmer motion, and native inland-water exclusion.

Open the matching `tools/Open-World-NS_OceanTest.cmd` or
`tools/Open-World-NS_RiverTest.cmd` launcher. Select `NS_TestConfigurator` in the world
hierarchy and expand **Settings** in **Object Properties** before Play. These launchers
also load the unpublished [test content project](../TestContent/NobodysSeaTestContent.gproj),
which adds **Mode**, **Suite** and the suites' fixtures; without it the configurator runs
Playground.

- **Mode = Playground** gives normal player controls and no timed test sequence. Disable
  **Play from camera position** to use the dock or bank spawn. Enable **Live Material
  Tuning** for repeated Material Editor saves during an ocean tuning session; **Switch
  Sea State** and **Edit Sea State Materials** with **Preview** enable it for you.
- **Playground Sea** starts a timed transition when Play starts and can replace the rig's
  **Flash Height Step**.
- **Mode = Automated** runs the selected **Suite**. Choose a suite supported by the
  loaded world and set its capture options before Play. Network suites require a
  connected client.
- Stop Play, change settings, save the world, and restart Play.

In Workbench Play, **Ctrl+Alt+C** toggles the native debug camera. In a world without
terrain it flies freely; terrain worlds keep their terrain-following settings.

In Playground the configurator spawns
[NS_OceanPlayground](../addon/Prefabs/Testing/Fixtures/NS_OceanPlayground.et) or
[NS_RiverPlayground](../addon/Prefabs/Testing/Fixtures/NS_RiverPlayground.et); edit them to
change the standard controller and props, or assign a custom rig through **Playground
Prefab**. Both enable swimmer current. The ocean rig starts at State 1 with a beach ball
and the heavy sphere at the dock, with wind-driven current off and 0.8 m/s independent
current along X. The river rig puts beach balls, the heavy sphere and its
`NS_PlaygroundCurrent` controller on the creek.

## Wave HUD

[NS_WaveMeasurementHUD](../addon/Prefabs/Testing/NS_WaveMeasurementHUD.et) sits under
`NS_GameMode` in NS_OceanTest and the Everon trial; drag it under the game mode of other
ocean worlds. It is enabled by default; uncheck **Enabled** on its
`NS_LiveSeaHeightOverlayComponent` to hide it. It samples 64 fixed probes covering one
simulation patch from **Probe Origin**; camera and boat motion do not move them. The
patch size comes from the assigned material, or from **Probe Span** when the world does
not expose it; keep every probe offshore.

Tune with its **H1/3** value, the mean crest-to-trough height of the largest third of
complete passing waves. Wait for **Stable sample** (at least 180 s; the record rolls
after 300 s); **Still variable** means its consistency checks have not passed.
Four-sigma height is a diagnostic. The wavelength row uses its own offshore line, set on
the component; align it across wave crests. Saving either assigned material during
Workbench Play resets the reading. **Log Measurements** writes `samples.csv`,
`waves.csv` and `summary.csv` to a new
`$profile:NobodysSea/WaveMeasurements/<unixtime>-<n>/` folder on each reset; the
`NS_WAVEHUD event=reset` log line names it.

## Transition panel

[NS_SeaTransitionPanel](../addon/Prefabs/Testing/NS_SeaTransitionPanel.et), placed in NS_OceanTest,
shows sea transitions, their predicted flashes and each state's **Wave Height**: in Edit
mode for **Preview Sea Transition**, from the controller prefab's templates, and in Play for
the world's sea controller. Drag it into other worlds to use it there.

## Height ruler

[NS_OceanHeightRuler](../addon/Prefabs/Testing/NS_OceanHeightRuler.et) is a translucent -50 to
+50 m scale at mean sea level, centred on its placed X/Z and running along ocean wind.
It is placed offshore in NS_OceanTest and the Everon trial. **Length**, **Opacity** and
**Enabled** are on the entity.

## Automated runs

`tools/Run-NS-Test.ps1 -Suite <name>` selects the world, runs isolated profiles, and
writes results outside the repository. Runners read their settings from
`Configs/Testing/NS_TestSettings.conf`, or from another NS_TestSettings resource saved in
Workbench and passed with `-SettingsPath`; those settings override the world's
configurator. **SeaState** and the performance suites hand over to the [sea-state
capture](sea-state-tuning.md) and [performance](current-performance-world.md) runners.

**RiverRapidMotion** runs the river playground rig with a connected client, lets the
beach balls and heavy sphere that are in the water drift for 20 s, then records each
one's drawn height every frame for 30 s, on the server and on the client, and its
simulated vertical velocity on the server. It fails on a 1-4 Hz pulse in either, drawn
height that strays off its smooth path, or a jump in drawn height between frames, above
the limits set on `NS_RapidMotionTrialComponent`. The client also finds, for each frame,
the point of the server's track nearest its drawn horizontal position and fails when its
drawn height differs there by more than the limits. A prop that ends on the bank is
reported and not judged, and the suite fails when fewer than two are left in the water.
It also runs in Workbench Play with **Mode = Automated**, which runs only the server half
and so does not check client drawing. Run it after any change to the current or to the
props.
