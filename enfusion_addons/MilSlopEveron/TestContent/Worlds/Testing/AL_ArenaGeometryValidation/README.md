# Arena geometry observation

Refresh the AggressiveLoitering resource database in Workbench, then launch the
world with the local diagnostic game. `milslop/enfusion_addons/MilSlopEveron/TestContent/tools/Invoke-ALArenaGeometryObservation.ps1`
uses a fresh profile and stops only the process it launches. Supply local executable
and addon paths where needed.

A pass logs `AL_ARENA_GEOMETRY event=complete result=pass`. It checks
straight-arena authoring: spawn-area requirements, movement-path compile
and heading, rejection of a path displaced from the wall and of travel faster than
the 4.5 m/s native-collider limit, a crossed control polygon, the sky-height half-plane and spawn
clipping. The tornado checks are listed under RV-TORNADO-001 in
`RainbowVeil/docs/validation.md`.
