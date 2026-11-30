# Everon runtime regression validation

## Release gate

Publish under the Arma Public License to match the Modest AI Radio and pickup
adaptations in [Workshop compatibility](DEPENDENCY_COMPATIBILITY.md).
Then pass Mil Slop Core's [release gate](../../MilSlopCore/README.md#release-gate).

## MS-REMOVAL-001 - Streamed scenery and late join

In a temporary copy of `MS_Everon`, duplicate the Green Valley willow marker at
`8865.384 95.09 2757.645` and offset its saved coordinates by 1 m. Copy a bridge
marker to an empty spot near the starting camera. Keep the editor open for 65 seconds,
then run Play for 65 seconds with all observers far from the willow. Only the misplaced
bridge should warn in either world.
Visit the willow for six seconds, leave its 128 m radius, then return for 12 seconds.
The original willow must disappear. Only the offset copy should warn on the second visit.

Repeat with a marked prop that has an `RplComponent`. Join after the host removes it.
Verify the prop is absent on the client, the willow disappears on both peers, and only
the authority reports missing targets.
The Everon runtime log check rejects removal warnings in the unmodified validation world.

## MS-ENVIRONMENT-001 - Calendar and Game Master weather presets

Host a temporary copy of Everon with one connected client. Set a fixed global
month/day, clock time and Clear weather preset. On successive matchups, author
a different fixed date with Rain, inherit the global date with a different
clock hour and Cloudy, and inherit all values. Observe warm-up and LIVE through
the rotation. Require `dateSource`, `date` and `actualDate` in both environment
diagnostics (run with `-logLevel debug`; each client and the server have their
own threshold) to agree with the selected month/day and retain the world's year.
The inheriting match must restore the global date and Clear weather. Observe
the lighting, sun/moon and weather on the client at each handoff.

Repeat with the global date continued and a matchup that overrides only its
date; the existing clock must continue. Check a late join receives the server's date,
clock and weather through the native manager.

In separate temporary copies, require startup rejection for April 31, month
13, day zero and invalid duration overrides. February 29 must apply in a leap
world year; a non-leap world year must report a refused date without silently
moving to another date. Returning fields to inheritance or continuation must
leave unused month/day fields inactive.

## MS-RV-RUNTIME-001 - Shared curtain lookup and host rotation

This check covers the integration failure where RV's shared runtime started,
but Everon's mode adapter still searched the game mode for the curtain. The
world opened and RV initialized, while every match failed preparation and
teardown. Component startup alone could not detect it.

### Run

1. Start a fresh Workbench or host process with the `MilSlopTestContent`
   project and `Worlds/Testing/MS_EveronRuntimeValidation/MS_EveronRuntimeValidation.ent`
   (`Open-World-MS_EveronRuntimeValidation.cmd`). The world inherits Everon
   and adds the entity that runs the loaded-world checks. It uses Everon's
   normal timings; add `-alValidateMatchLifecycle` for the accelerated
   lifecycle review. In Workbench, enter Play.
2. Observe the first match reach LIVE, complete, tear down and hand off to
   another arena that reaches LIVE. Keep the same host process running.
3. From the repository root, check that session's authority log:

   ```powershell
   & ./milslop/enfusion_addons/MilSlopEveron/tools/Assert-EveronRuntime.ps1 `
     -LogPath 'C:\path\to\this-session\script.log'
   ```

   `console.log` is also accepted. Require exit code zero and
   `MS_EVERON_RUNTIME_CHECK result=PASS`. An unfinished run fails with
   `rotation_incomplete`; run the command again after the required transitions.

For the authored-arena content check, let Vanilla, islanded in a stream of stars, Pils and
Skau Point finish and the returning match reach LIVE, then require:

```powershell
& ./milslop/enfusion_addons/MilSlopEveron/tools/Assert-EveronRuntime.ps1 `
  -LogPath 'C:\path\to\this-session\script.log' `
  -RequiredLiveMatches 5 -RequiredArenas 4 `
  -RequiredArenaNames vanilla,islanded-in-a-stream-of-stars,pils,skaupoint
```

Use a log from one fresh process and one Play session. Repeated Play sessions,
concatenated logs, and logs starting midway through a match are rejected so
an earlier success cannot hide a failed restart. The checker reads only and
can run while the engine still has the file open. No output files are created.

### Required observations

- The loaded game mode has a shared `RV_RuntimeEntity` and its curtain.
  A read-only probe calls the actual Everon adapter's protected resolver and
  compares its result with that exact curtain instance. A direct game-mode
  lookup, a missing shared feature, or a dormant legacy copy fails this check.
- `MS_RV_RUNTIME_VALIDATION event=curtain_lookup result=PASS`, a successful
  `MS_AUTHORING_LIVE event=complete`, one Everon host startup and one shared RV
  startup are all present. Missing or repeated checks fail.
- Host phases follow SELECTING, PREPARING, STARTING, LIVE, COMPLETE, TEARDOWN,
  then SELECTING. Sequence and generation increment once at the next
  PREPARING; entry, arena, mode and ruleset remain stable within a match.
- Each match logs `MS_WARMUP_TEARDOWN_VALIDATION event=checked ... result=PASS`
  once it is LIVE: no original placement authored under any warm-up area is
  left in the world. A survivor names its area, prefab and position.
- At least two distinct arenas reach LIVE by default. Every preceding match
  completes and tears down. No host failure, shared-runtime startup failure,
  or failed enabled authoring/lifecycle checkpoint is tolerated, including
  failures after an earlier successful match.
- The native item catalog must initialize with a faction manager. A missing
  `SCR_FactionManager` during catalog initialization or a later null
  `m_FactionManager` access fails the log check even if the match reaches LIVE.

Arena IDs and playlist size are not pinned by the checker. An intentionally
disabled wall is valid: the curtain service must still be available to the
mode's lifecycle calls. This check
does not require every arena to render a wall.

The observer does not prepare a second mode, bind a match root, select a zone,
or stop a curtain. The shipping Everon world does not contain it.
`-alValidateMatchLifecycle` separately adds its accelerated timing and
gameplay probes.

The accelerated lifecycle review lets normal initialization and setup heats
run while the client loads. Once team metadata and authoritative possession
are ready, measurement begins at the next complete warm-up. Setup does not
count toward its three measured heats, and a 180-second setup deadline reports
an incomplete validation if readiness or the next warm-up never arrives. See
[AL-OBS-LIFECYCLE-READINESS](../../MilSlopCore/docs/AggressiveLoitering/systems/match/VALIDATION.md#al-obs-lifecycle-readiness)
for the dedicated-client procedure. Passing the normal runtime check does not
establish the accelerated gameplay probes.

### Traps

The saved world's creation order matters. With the generic teams wrapper placed
after `MS_Runtime`, its preload manager initializes a medic's medical bag
before the faction manager exists. `Teams` belongs directly at the world root.

A truncated log, a concatenated log, or a log starting midway through a match
is rejected on purpose, so an earlier success cannot hide a failed restart.

This is a runtime integration regression check. It says nothing about rendered
appearance, a remote client, dedicated authority, or performance.

## MS-MATCHUP-AUTHORING-001 - Unnamed arena subtrees

Every child of an arena, including matchups, teams, and spawn polygons, can be
placed and duplicated with an empty engine name. Team identity follows the
selected Core team prefab. Each team's settings and geometry remain attached
to that team across duplication, undo/redo, saving, reopening, and Play.

1. In an isolated copy of the Everon world, create a layer and add an arena
   there as [Add an arena to Everon](ADD_ARENA.md) describes. Verify that its
   children have empty Name fields and that loading the world produces no
   duplicate-entity-name errors from that subtree.
2. Place `MS_MatchupTeam.et` twice beneath the matchup, then duplicate a team
   with authored spawn polygons. Choose distinct configured team prefabs and
   warm-up geo markers, and author valid population ratios and spawn settings.
   Give the teams different settings and polygon shapes so accidental sharing
   or lost overrides is observable. Exercise undo/redo, save the copy, close
   it and reopen it in a fresh process. Check that the team references,
   settings and polygons remain on their respective owners.
3. Place an `MS_ScenarioAuthoringIntegrationValidationEntity` from
   `MilSlopTestContent` in the valid copy and host it with a connected
   client. Observe team selection and each participating
   team's population and spawn behavior through a rotation handoff. Review the
   loaded-world authoring checks and runtime gate described above. Preserve the
   source projects' resource databases in a diagnostic copy so replicated
   prefab GUIDs remain registered. `-alValidateMatchLifecycle` adds
   accelerated timings and the connected-player lifecycle probes.

A diagnostic copy that omits the Core and Everon resource databases fails in a
way that looks like a gameplay bug: the engine rejects replicated prefab GUIDs
including the warm-up body, possession stays pending, and round preparation
keeps failing and retrying until `START_TIMEOUT`. Restore the databases before concluding anything about
arena authoring.

## Warm-up vehicles

Everon no longer depends on ARGH_HORSE. Its rideable variants share one
movement component that produces repeated yaw jumps beneath a rotated warm-up
parent, and its audio project has no connected distance attenuation or
spatiality processing; no supplied variant corrects both. Evaluate a novelty
warm-up vehicle against those two failure modes before adding it, and expect to
place it at the world root rather than under a rotated parent.
