# Mil Slop: Scenarios

Reusable world assembly inside Mil Slop Core: host settings, rotation compilation,
arena content, warm-up bindings, OPZO identity integration, Rainbow Veil,
sea/weather services, and Workbench environment preview. This shared code has no
terrain dependency and activates only the modes selected by its world composition.

A world plays the modes whose matchups it places, and derives its game-mode
prefab from `GameMode_MilSlop_Scenario.et` to add their runtime components. Factories implement
Core's `MS_AuthoredModeFactory` configuration contract. Shared host and warm-up
behavior remains the same for every mode.

Start with `MS_ScenarioAuthoringRoot.et`, set the world ID, and author arenas
and matchups. Set each arena's content snapshot output to the owning world
add-on.

Compose `MS_ScenarioEnvironmentRuntime.et` with the terrain's AI world/navmesh
and selected game mode. Each concrete runtime owns its game-mode child; retain
its inherited component IDs when overriding settings. The terrain supplies its
time/weather manager and selects `MS_ScenarioWeatherStates.conf` for the shared
weather catalog. Everon's implementation lives in the Everon project.

`MS_ScenarioArenaBinding` supplies `MS_ScenarioGameplayEnvironment` through
Core's environment contract. `MS_EnvironmentModeModule` prepares it, starts it
when the host turns the match live, checks it before every live poll and stops
it with the match. No mode calls it or references any terrain.

Starting the environment triggers the arena's authored wall motion in every
mode. The environment owns the trigger and match-start diagnostics.
