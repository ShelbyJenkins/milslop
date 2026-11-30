# BaiaeBridge regression tests

The shared runner injects these sources and fixtures into the existing add-on
for one session, launches a dedicated server and graphical client, then removes
the injections. BB temporarily adds MotorPool for native AI driving; Sea and
Swing add Nobody's Sea. Each restores the original project bytes afterward.
Staging strips the `.fixture` suffix from Enforce scripts and fixtures. The
suffix keeps test scripts out of the PAK and fixture GUIDs out of the loose
project's resource database.
The runner binds to loopback on a free UDP port; `ServerPort` can select one
explicitly without taking over an occupied port.

`Run-BB_Regression.ps1` runs BB, Sea, and the physics A/B comparison in separate
sessions. The narrower wrappers run Sea, Swing or A/B. Test configuration uses
Workbench attributes; launcher paths and timeouts are PowerShell parameters.

| Suite | Assertions | Timeout |
| --- | --- | --- |
| BB | Initialized lines/pins/hinges and resolved settings; 30 seconds of per-frame shore-bolt vertical range within 2 mm on both peers; native TRUE damage with interleaved sources; fitting dismantle, repair and reset; paired shore hinge release/reset; native joint teardown; infantry across the bridge and all four docks before and after reset; AI-driven UAZ crossing; deleted deck's navigation surface removed; replicated client baseline/reset screenshot capture | 900 s |
| Sea | Seven expected bodies; four attached lines before the single-line test leaves one; state 0-6 break limits; lowered, settled hull at 60% and 30% health, then depth/destruction/garbage insertion; one navmesh request after hinge reset; client final sea values, accepted simulation-material writes and screenshot capture | 1200 s |
| Swing | A dock left on one line, spawned with its centre of mass downstream of the surviving corner mount and its line at least 60 degrees from upstream in a 0.5 m/s current in sea state 2 over open water at least 4 m deep within 120 m, lies to its line (line lead from upstream and hull trail from downstream both within 30 degrees) within 150 s, then lies there in at least 90% of 60 s of samples with yaw-rate RMS at most 0.5 degrees/s; server only | 420 s |
| BenchmarkOn/Off | Valid matched frame/profile periods after warmup; script-on minus script-off server simulation delta at most 2 ms and client frame-time delta at most 4 ms | 420 s each |

Sea holds each state for 90 seconds with 20-second transitions. Its controller
starts at state 0 while the dedicated test waits for a connected player and a
20-second loading grace. Empty, disabled, failed or unfinished flood/navmesh
checks cannot pass the full suite.

Pass requires fresh server and client completion records. Failed assertions,
missing completion, process exit or timeout fail the run. Benchmark comparison
also rejects missing or invalid profiler samples.

The two benchmark worlds inherit the shipping dock demo and share a fixed camera.
The off case disables mooring restraints, dock joints and flooding while native
buoyancy and collision continue. Keep rendering settings and server frame caps
matched. The runner raises the client cap and disables VSync and video limiting
in its scratch profile. Check the achieved frame rate to catch external limits.
Review the cost budgets if the fixture changes the workload.

BB waits for navigation tiles across the whole dock footprint before rebaking.
Crossings require arrival, visits to the bridge and all four docks, and no swimming.
The parked BTR and Ural are removed to clear the lane.

The damage checks call native damage managers; they do not fire weapons or
operate player controls. Sea's single-line check verifies attachment; Swing
covers the turn in current. Material checks observe accepted SetParam calls and
the applied local controller values; they do not read back shader parameters or
analyze rendered waves. Screenshots prove capture succeeded and still need visual inspection.

Player reach, hold cancellation, weapon collisions, rope appearance, alternate
bridge layouts and late join remain manual checks.
