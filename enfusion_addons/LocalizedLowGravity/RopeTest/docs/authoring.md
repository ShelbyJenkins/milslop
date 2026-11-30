# Rope sandbox authoring and diagnostics

This project owns the `LLG_` restraint and placement prefabs, test worlds,
vehicles, launchers, driving harness and experimental contact code.
[Physics Moorings](../../../PhysicsMoorings/README.md) supplies
PadEye and VineGrip art and owns the separate `PM_` cable runtime.
Stop Play and preserve unsaved changes before reopening externally moved or
edited resources.

The [restraint authoring guide](restraint-authoring.md) covers placement and tuning.

## Place a fixed tether

Use the canonical [placement guide](restraint-authoring.md#place-a-fixed-tether).

## Which break setting matters?

Use the runtime [break-setting guide](restraint-authoring.md#which-break-setting-matters).

## Test impacts deliberately

Disable both projectile launchers before a quiet impact-world run; saved
author edits may have enabled them. First observe the boat without touching
it. Check smooth motion, retained lines and native player
controls. The second boat anchor is the no-load-break control, intentionally
given an extremely low threshold to show that the switch takes precedence.

For a hull impact, explicitly enable `LLG_BoatImpactLauncher`'s test component
before Play, or drive the jeep into the hull. The projectile is a heavy body,
not a damage-free animation: even a low speed may destroy a vulnerable
target. Restart Play to restore the authored hull. Do not use a destroyed hull
to decide whether the intact-boat rope tuning is satisfactory.

For a mid-rope interaction, use the separate `LLG_ContactRope` fixture and its
jeep. Its projectile launcher is separately opt-in. The boat's four normal
moorings do not have the contact experiment enabled.

## Experimental mid-rope coupling

`LLG_RopeContactExperimentComponent` samples the public PhysicsRope particle
path with a bounded number of segment sphere traces. It applies a reaction
impulse to a contacted dynamic body and a corresponding particle kick to the
rope. Bent path length and the last segment direction inform the hull load.
This is approximate coupling, not a native cable collision/constraint solver.
The contact-force cap is integrated over the frame duration; the third-party
particle simulation and contact sampling still depend on rendered updates.

Add `LLG_RopeImpulseRelayComponent` to vehicles or props that may be owned by
a remote client. The server determines contact impulses; no client-selected
force request is accepted. Native vehicles receive the impulse on authority
and on the owning client's prediction. Loose networked props retain a single
physics owner. The test
jeep includes this relay. Bodies without a relay are handled only when their
physics is local to the rope authority; remote contacts are skipped with a
warning rather than pushed on the wrong peer.

Target names are an authoring input resolved by the server. Runtime clients
use the replicated target ID, since streamed vehicles need not retain their
scene names. Keep the target's replication component. Network ownership is not
the same as vehicle physics authority: native vehicle movement still needs its
server-side force, even while the driver owns the replication node. Ordinary
remote client proxies must not apply these forces.

This has not been accepted for vehicle barriers, sustained wrapping, very fast
crossings, grazing contacts, low-FPS equivalence, many simultaneous lines or
latency/ownership transfer. It excludes characters. PhysicsRope's own collision
queries may visually respond to dynamic geometry through the response matrix,
but its inspected collision routine does not apply reaction forces to that
geometry. Do not infer supported target classes solely from its `LayerMask`;
see the [trace API](https://community.bistudio.com/wikidata/external-data/arma-reforger/EnfusionScriptAPIPublic/interfaceTraceParam.html).

Review the cases in [validation](validation.md) before using this beyond an
attended prototype. Rope appearance uses the installed dependency's gravity
and wind settings separately from the rigid-body field; their environmental
consistency is not completed by the contact adapter.

## Multiplayer vehicle check

This remains a diagnostic procedure, not a multiplayer-ready release: the
attended run exposed a loaded-handoff/session-stability failure. Do not repeat
an occupied load test without reviewing the candidate's limits first. Review
[the current result](validation.md#llg-r03-authority-replication-and-join-in-progress)
before repeating it, and do not escalate collision speeds to compensate for
the weak mid-rope response.

For the active rope-restraint check, use `LLG_VehicleHandoffTest` with matching
source and dependencies on a local dedicated server and the game client.
It is now self-contained: a free jeep and a tethered jeep, native vehicle
gravity and prediction, no gravity zones, no contact experiment and no
projectile launchers. Both vehicle gravity handlers are explicitly disabled.
The tether retains the original attended fixture's attachment and 3 m slack.
Load breaking is disabled so release does not obscure ownership testing.

1. Spawn and confirm ordinary movement and driver-seat entry.
2. Confirm normal driving in the free jeep. There is no mid-rope collision
   obstacle in this isolated restraint scene.
3. Use the already-tethered jeep. Ease forward until it loads the line, stop,
   exit, and re-enter. Check restraint, visible continuity and retained native
   controls through each ownership change.
4. Disconnect and reconnect, then repeat. A second simultaneous client and
   a latency run are separate checks, not implied by a localhost success.

For attended driving, leave **Enabled** on each `LLG_VehicleForceProbeComponent`
OFF, as saved in the handoff world. This switch disables the automated loads,
initial kick and synthetic ownership transfers; normal gameplay ownership
changes still occur. The mooring and its passive diagnostics remain active.
Do not enable this automation in an occupied gameplay session.

For an unattended empty-vehicle comparison, explicitly enable both probes
before starting matching peers. After a real client connects, they apply a
bounded initial horizontal kick and sustained horizontal test load, then cycle
client/server ownership. These are test impulses, not simulated throttle or
player inputs. Restart the world between runs; turn the probes off again
before handing it to a driver. Neither mode changes gravity or prediction.

`OWNER` records replication ownership. `[LLG-ROPE-HANDOFF]` adds the observed
position, velocity, retained rest length and last sampled load/extension at
each transition. The continuous anchor-side motion audit remains active while
remote vehicle callbacks are suspended. Compare the free jeep too: corrections
from an external test kick before the line is taut are not rope-restraint
evidence. Empty-vehicle results do not qualify driver-seat behavior.

The older `LLG_MooringMultiplayerTest` still contains the separate mid-rope
contact course and its prop gravity fixture; it is not the active rope-only
scene. That contact workflow is deferred during restraint isolation. When it
is resumed, match server `REQUEST` with client `RECEIVE` and `APPLY` IDs. Native
vehicles can legitimately apply on authority and owner prediction; this is
not two impulses on the same simulated body.

Restart both peers after changing replicated script fields. Workbench must
also recompile before another Play session. Preserve any unsaved scene edits
before reloading. The current acceptance and remaining limits belong in
[validation](validation.md#llg-r03-authority-replication-and-join-in-progress).

## Scripted native-driving reproduction

`LLG_RopeDriveTestComponent` is a live-engine diagnostic attached only to the
handoff scene's anchor. It is inert unless the process has the explicit
`-llgRopeDriveTest` flag. Ordinary Workbench Play does not enable it. Keep the
older empty-vehicle force probes OFF; they are not this test.

From the Mil Slop repository root, run:

```powershell
.\enfusion_addons\LocalizedLowGravity\RopeTest\tools\Run-LLG_RopeDriveTest.ps1 -ServerFPS 60 -ClientFPS 60
```

The launcher accepts `GameDirectory`, `ServerDirectory` and
`WorkshopAddonsDirectory` overrides for other installations. It creates a
fresh temporary profile for each peer, connects a real local diagnostic
client, and retains their logs. Clients open full screen by default; use
`-ShowClient:$false` to hide them. Do not drive the scripted client manually
while the test owns its inputs. The launcher refuses an occupied UDP port 2001 and stops
only its own processes on completion or failure. Direct-world server mode
binds port 2001 on all interfaces, not loopback-only; it is not published in
the server browser. Do not change another server or a firewall to make room.
Coordinate an uninterrupted test window with other running tasks: refusing
an occupied port cannot protect this test from another task terminating its
processes. An early process exit is reported with its PID and exit code;
the launcher still stops only the processes it created.

For the force-off control and detailed impulse comparison, run separately:

```powershell
.\enfusion_addons\LocalizedLowGravity\RopeTest\tools\Run-LLG_RopeDriveTest.ps1 -NoRopeForce -StepTrace
.\enfusion_addons\LocalizedLowGravity\RopeTest\tools\Run-LLG_RopeDriveTest.ps1 -StepTrace
```

`-NoRopeForce` suppresses this diagnostic anchor's calls to `ApplyImpulseAt`
on both peers; it does not change saved authoring values or native gravity.
The visual line and load calculation remain present. The control uses the
same throttle/braking/seat sequence, but does not require a nonexistent rope
load before exiting. Zero submitted impulses must be verified in the logs.
Both switches require the main driving-test flag and the authored test anchor.

After resolving that anchor's target, the sandbox controller installs its
`LLG_MooringStepAudit` extension on the target's mooring body. The extension
owns force suppression and per-step tracing; the reusable runtime does not
interpret these command-line flags. A missing native-step mooring body makes
the diagnostic inconclusive. Counters begin when the extension is installed.

The scene has a static runout from x=250 to x=1050 at the inherited terrain's
measured y=1 height. This prevents the unrestrained control driving off the
original 256 m terrain. Initial ground probes log the loaded collision bounds
and downward traces. Leaving the driving surface invalidates the run; a fall
from the old terrain edge is not evidence of rope-induced reconciliation.

Counters account for every body simulation callback and every submitted rope
impulse, with summaries every half second. `-StepTrace` additionally records
each callback's dt, eligibility/owner flags and line count, its force budget
and blend age, and each submitted impulse with velocities immediately before
and after the API call. `SUBMITTED` is script-side accounting, not proof that
the native prediction/replay retained the impulse. Multiple callbacks at one
world timestamp can be normal catch-up steps; do not call them duplicates
without comparing their accumulated dt. `RplGiven` is recorded separately.

Summarize a retained same-host paired run with:

```powershell
.\enfusion_addons\LocalizedLowGravity\RopeTest\tools\Measure-LLG_RopeDriveTest.ps1 -SessionDirectory '<temporary session directory printed by the launcher>'
```

The reader aligns drive phases by same-machine log timestamps, reports
per-peer callback/impulse totals, and marks incomplete windows. It does not
classify an interrupted run as a pass or substitute for visual review.

The client puts its fresh character in the driver's seat for initial fixture
setup, then uses native forward pedal input and the native engine/parking
brake controls. It confirms forward gear before driving. After loading the
line, it stops with the parking brake, requests normal animated exit, waits
outside, and requests animated re-entry. This repeats three times. Using the
brake/reverse pedal while stationary is deliberately avoided: it selected
reverse in an early harness trial and contaminated the second cycle.

Only the initial character placement uses the engine's seat-teleport option.
The harness never teleports the vehicle, sets its velocity, injects a driving
impulse, forces replication ownership, or changes gravity, damage or native
prediction. Driver controls are changed only in this explicitly flagged
diagnostic client. They are released at termination. The server observes;
native seat occupancy determines the vehicle ownership transitions.

`[LLG-DRIVE-STAGE]`, `ENTRY`, `EXIT` and `RESULT` identify the sequence and any
missing prerequisites. `MOTION` records peer ownership, seat occupant/life
state and vehicle motion on both peers; `LOAD` records actual native throttle,
brake, gear and rope load. `JUMP` flags a velocity-prediction residual above
0.25 m, not a direct engine reconciliation notification. Check server death
and crash logs as well as the terminal client result. A completed script is
not attended visual acceptance, and an absent prerequisite is inconclusive.
Stage/cycle numbers belong to the client controller; align server observations
by timestamps and ownership events, not its observer's stage-zero label.
An already-observed motion failure is retained if a later drive cannot
complete. The failure criterion requires qualified driving/load, at least
three residuals above 0.25 m, and a peak above 0.5 m. The launcher returns a
nonzero exit code for failure or inconclusive completion; that is expected
when the current snap-back bug is reproduced.
