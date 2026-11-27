# Straight-wall rainbow authoring validation

This graphical world exercises production wall authoring, smoke emitters and
the triggered straight movement path. It collects no performance measurements.

Run `./milslop/enfusion_addons/RainbowVeil/tools/Invoke-RVValidation.ps1 -World RV_StraightWallRainbowValidation`
from the repository root.

The native runner selects these authored cases:

- A world-spanning wall positioned by two short heading anchors, with a 100 m
  RGB cycle and requested 10 m emitter spacing. The duration-authored movement
  travels 10 m in a nominal five seconds.
  Existing emitter identities and colors must survive translation.
- The same wall rebuilt with a 200 m color cycle.
- Inside Side set to Right: distance zero remains at the expanded wall end in
  the authored direction despite reversed curtain winding.
- A wall whose centre and heading anchors produce a span of at least 60 km,
  with a 1,000 m cycle and requested 200 m emitter spacing.

Wait for `RV_WALL_RGB event=complete result=pass`; any `event=failed` or script
error fails the run.
