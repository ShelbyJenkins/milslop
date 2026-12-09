# Current performance checks

The **CurrentPerformance**, **CurrentPopulationPerformance**, and
**CurrentSpherePerformance** suites run in
[NS_OceanTest](../addon/Worlds/Testing/NS_OceanTest/NS_OceanTest.ent). The performance fixture
uses 999 server-owned heavy spheres in three distant groups of 333. A connected client
observes one group; the other 666 should be absent through native streaming.

For recorded runs, use `tools/Run-NS-CurrentPerformance.ps1`; it starts an isolated
server/client pair and writes reports outside the repository. `-Suite` picks the suite
(CurrentPerformance by default); the **Performance** settings come from the [test
settings](testing.md#automated-runs). **Perf Quick** is a loading and wiring check, not a
performance baseline.

## Modes

Each mode from Tune to Streaming has a matching **Perf** setting, such as **Perf Range**
or the **Perf Cadence** step list; with none set, the run is a Baseline, and `-Probe`
selects Probe. CurrentPopulationPerformance defaults to Population and
CurrentSpherePerformance to NativeProxy.

- **Baseline** repeats current-off and server-current phases. Keep resolution, frame
  caps, affinity, streaming controls, and settling time fixed across comparisons.
- **Tune** compares one change against the stable saved baseline passed with
  `-BaselineFile`. Use only a baseline from the same fixture, observed group, and
  machine settings.
- **Cadence** compares experimental push intervals against the production interval.
  These overrides exist only in the test fixture.
- **Range** compares observed-group client-current radii. It requires 333 actual client
  replicas, 111 inside the chosen radius, and 222 outside. Server current continues on
  all 999.
- **ClientScript** compares the test component with client script callbacks enabled and
  bypassed while native replication remains active.
- **NativeProxy** compares the heavy sphere's native client simulation and
  collision-only proxy modes. Client current is bypassed.
- **Population** compares 0, 111, and 333 actual client replicas while all 999 server
  bodies continue moving.
- **Streaming** records which replicas load as the client approaches and retreats.
  Native grid settings do not promise a circular distance cutoff.
- **Probe** is a short diagnostic with no baseline or cross-run comparison.

`-WhatIf` shows the chosen fixture and settings without starting a process.
Clients open full screen by default; `-ShowClient:$false` hides them.
Use **Perf Pilot** for visual inspection outside measured windows;
**Perf Server Only** omits replication and client rendering. NativeProxy and Population
runs write `tune-<name>.conf` and a `tune-<name>.txt` command that runs Tune with it.
[Validation](validation.md) covers behavior alongside cost.
