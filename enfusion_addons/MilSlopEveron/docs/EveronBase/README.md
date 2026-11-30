# Everon terrain setup

Terrain-specific defaults within the Everon project: its world ID, vehicle navmesh, and
time/weather-manager override. This is an implementation of
[Core scenario assembly](../../../MilSlopCore/docs/Scenarios/README.md), not a dependency of the framework
or any game mode. Other terrains create their own world implementation.

`MS_EveronAuthoringRoot.et` supplies the Everon world ID on the shared scenario
root. `MS_EveronEnvironmentRuntime.et` adds Everon's AI world and vehicle navmesh
to the shared environment runtime. `MS_EveronBaseRuntime.et` adds the shared
scenario game mode without registering gameplay modes.

The [individual-mode test world](../IndividualModes/README.md)
adds FFA, race, and the airport validation world. The
[full Everon composition](../../README.md) additionally supplies AL.
