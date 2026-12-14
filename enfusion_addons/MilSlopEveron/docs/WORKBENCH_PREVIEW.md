# Launch matches and previews

Open a Mil Slop world and stop Play. Under **Plugins > Mil Slop > Play**:

- **Play Matchup** runs the selected matchup once, including a Disabled matchup,
  then returns to World Editor after results and cleanup.
- **Preview Matchup** previews the selected matchup's environment, boundary
  overrides and arena combat content, including a Disabled matchup.
- **Preview Arena** previews the selected arena. Its sole enabled matchup
  supplies overrides; with several enabled matchups, use Preview Matchup.
  An arena without enabled matchups uses global and arena defaults.
- **Base World Only** uses the global environment and removes arena and warm-up
  props for this session. It needs no selection.

Selecting a child also selects its owning matchup or arena for the action.
Actions start full-screen Play immediately. Previews remain open until Stop.
Launches do not change activation, world settings or the world's saved selection.
Ordinary Play afterward uses the authored playlist or Base World Only setting.
Launch preferences apply only to local Workbench Play. Use the maintained
hosted runners for multiplayer validation.

**Mil Slop Play Settings** saves preferences for the Workbench user.
Select a matchup or one of its children before opening settings to see its bot share.

- **Override Maximum Players** sets the total seats (1–128) for all **Play
  Matchup** launches. Each team must receive at least one seat.
- **Override Bot Share** sets the percentage for every team in the selected
  matchup. At 75%, a 12-seat team targets nine participants. One human leaves
  eight bots. Zero disables bots. Clear the checkbox to use the matchup's share.
- **Include Warmup** runs the world countdown. **Override Warmup Seconds**
  runs a test countdown of 0–300 seconds. With both off, roster preparation
  goes straight to combat deployment.
- **Start In Game Master**, on by default, opens Game Master for previews.
  Clear it to start with the debug camera.

The debug camera starts at the Workbench viewport. Game Master uses its native
settings, including **Game Master Settings > Start On World Editor Camera**.
Closing Game Master returns to the debug camera; later switches preserve the
current view. The native **Ctrl+Alt+C** shortcut remains available.

Arena and matchup previews need valid geometry, visual settings and content.
They can run without a gameplay-ready roster, spawn layout, warm-up area or
playlist. Invalid preview startup reports its reason and returns to World Editor.

RainbowVeil's local boundary effects follow the active camera. Movement paths,
weather and sea timelines start when the preview view is ready. Environment
inheritance and random selection follow match rules; stop and relaunch to reroll
or apply authoring edits. Game Master can change the running environment.

Arena and matchup previews retire originals from all managed arenas and warm-up
areas, then build only the selected combat layout.
Refresh generated snapshots through the ordinary
[arena content workflow](../../MilSlopCore/docs/systems/arena-content/README.md).
Reproduce experiments worth keeping in World Editor after stopping Play.

## Live validation

Use a graphical Workbench session with the actual world and prefabs loaded.

- **MS-OBS-PLAY-MATCHUP:** Launch each mode with Include Warmup off. Observe
  correct teams, humans and bots reaching combat without warm-up props, bodies,
  smoke or countdown. Observe results, completed cleanup and automatic return
  to World Editor. Repeat with Include Warmup on and observe the authored
  staging, countdown and transition before the selected match.
- **MS-OBS-BASE-WORLD-ONLY:** With the world setting off, launch Base World Only.
  Check that arena and warm-up props are gone. Observe the global environment
  and camera for longer than the warm-up interval with fixed and advancing clocks.
  No match, player body, bots or rotation starts. Stop and confirm the setting
  is still off and ordinary Play uses the playlist.
- **MS-OBS-PREVIEW-ARENA:** Preview an arena with one enabled matchup, a Disabled
  matchup explicitly, and an arena with no enabled matchups. Inspect the correct
  props, environment and boundary effects. Confirm no duplicate props and no
  content from inactive arenas or warm-up sites.
- **MS-OBS-PREVIEW-CAMERAS:** Move the Workbench viewport to a distinct position
  and direction. Check preview startup with Start In Game Master both ways and
  the native editor-camera preference enabled. Move and switch between cameras;
  preserve the new view, responsive controls, world audio and a cleared splash.
- **MS-OBS-PREVIEW-REJECTION:** Preview Arena with several enabled matchups;
  require a visible refusal directing the author to Preview Matchup. Retry with
  one selection and observe recovery. Invalid selected authoring must not start
  a different preview or ordinary gameplay.
- **MS-OBS-PLAY-ISOLATION:** Stop during preview, preparation and gameplay, then
  use ordinary Play. Observe the full authored playlist and normal warm-up.
  Repeat launches and check that cameras, effects and content do not accumulate.
  Close and reopen Workbench to verify saved preferences persist. Cancel settings
  edits and confirm the previously saved values remain in use.

For the existing arena-isolation instrumentation, open the world through the
TestContent project with `-msValidateArenaIsolation` and launch an arena preview.
Require `MS_ISOLATION event=preview` with `passed=1`, zero original survivors and
no prior content scope at build completion, alongside the attended visual checks.
