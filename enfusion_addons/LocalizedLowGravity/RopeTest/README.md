# Localized Low Gravity Rope Test

Optional test worlds and diagnostics for this sandbox's `LLG_` restraint and
[localized gravity fields](../README-TECHNICAL.md). Its runtime
scripts and placement prefabs live here. This is a sandbox, not a production
dependency or a finished vehicle barrier.
The active investigation is rope restraint under normal vehicle gravity.
Loaded multiplayer driving is not accepted: an attended test ejected and killed
the driver, independently of low gravity. Read
[LLG-R03](docs/validation.md#llg-r03-authority-replication-and-join-in-progress)
before repeating an occupied test. Low-gravity comparisons are deferred.
There is no buoyancy simulation, target altitude or player-gravity script.
Ordinary player behavior is unchanged. The explicitly enabled diagnostic
client described below can script native driving and driver-seat transitions.

[Physics Moorings](../../PhysicsMoorings/README.md) supplies
PadEye and VineGrip's meshes, materials and textures; their three `LLG_`
placement prefabs stay here. Physics Moorings carries the separate `PM_`
cable runtime and depends on neither this sandbox nor Localized Low Gravity.

The project directly depends on Physics Moorings, the separate gravity
test-content project, Arma Reforger and
[PhysicsRope by WhoaItsLouie / Shadow Haven Studios](https://reforger.armaplatform.com/workshop/69156B5B321244C9-PhysicsRope).
It uses the installed addon's public API and prefab reference. No third-party
scripts or assets are copied or repacked. There is no tornado dependency.

## Remaining work

- Isolate rope force accounting through the native vehicle handoff, so the
  snap-back can be attributed rather than guessed at.
- Make the rope span interact with rigid bodies along its length, not only at
  its endpoints.
- Accept the combined scene and the reusable packages together, once the
  endpoint correction in this sandbox's restraint has landed.

A live run needs an uninterrupted test window on this machine: worktrees
isolate source, not game processes, UDP port 2001, or Workbench resource
registrations.

## Test worlds and procedures

The existing Workbench and diagnostic launchers are in the private repository under
`EnfusionMods/LocalizedLowGravity/RopeTest/tools`.

Open [the impact/contact world](Worlds/Testing/LLG_MooringImpactTest/LLG_MooringImpactTest.ent) for
the current boat, four moorings, separate mid-rope contact experiment and
drivable test jeeps. Check both launcher settings before Play: saved author
edits can enable automatic impacts. The hull retains native destruction;
an enabled launcher can damage or destroy it. Stop Play and reload the world
after external changes.

[The rope-only handoff world](Worlds/Testing/LLG_VehicleHandoffTest/LLG_VehicleHandoffTest.ent) is the
current driving-test scene: one free jeep and one tethered jeep, without
gravity zones or contact experiments. Automated test loads are saved OFF;
they are separately opt-in for empty-vehicle comparisons. Follow the
[attended procedure](docs/authoring.md#multiplayer-vehicle-check).
The older multiplayer contact course is preserved but is not the active
restraint-isolation scene.

Use `Run-LLG_RopeDriveTest.ps1` to
exercise native throttle, loaded animated exit and re-entry with a real local
client. This has reproduced repeated client snap-backs and excessive stretch;
it has not reproduced the entire fatal ejection sequence. The harness is
inert in normal Workbench Play and requires an explicit process flag. See
[setup, safety and log interpretation](docs/authoring.md#scripted-native-driving-reproduction).

Place the runtime prefabs from this project's `Prefabs/Mooring` using the
[restraint authoring guide](docs/restraint-authoring.md). Configure load release in
`LLG_MooringComponent`, not PhysicsRope's `Break Tension`. A separate
no-load-break preset removes the ambiguity when an intact line is required.

[The normal boat world](Worlds/Testing/LLG_FloatingBoatTest/LLG_FloatingBoatTest.ent) retains the
user's layout. [The older stress world](Worlds/Testing/LLG_MooringStressTest/LLG_MooringStressTest.ent)
still deliberately applies a hull impulse; it is not the quiet tuning scene.
Bullet cuts, anchor-damage release actions and other destruction mechanisms
are deferred. Native deletion of an endpoint still removes its restraint.

See [validation](docs/validation.md) for the checks these worlds exist to
run.
