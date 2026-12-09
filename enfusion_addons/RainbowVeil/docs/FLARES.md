# RGB flares

**Environment > RGB Flares** drops TastyWax mortar flares along one curtain
wall, each lit in the RGB color of its wall position. It is off in the script
defaults. `RV_DefaultSettings.et` turns it on, dropping from the top of the
outer wall every 51 s.

Unlike the curtain smoke, flares are replicated entities. The server's
`RV_FlareDirectorComponent`, on the shared runtime prefab, drops them, so every
player sees the same flares and their light.

- **Points and color** come from the RGB smoke's layout code: Spacing, Offset,
  Wall and Wall Position fit the points, and the shared **RGB Colors** settings
  (RGB Cycle Distance, Match Across, Saturation, Value) color them. A flare
  light takes any RGB, so the hue is continuous instead of snapping to a smoke
  palette tier.
- **Offset** resolves the point where the flare ignites. The default
  `0, 75, 0` from Bottom of Wall is the stock 75 m above the ground on the
  wall. The flare then descends on its parachute and burns for about 60 s.
- **Refresh Interval** is the time between drops at each point. Zero drops one
  flare per point.
- **Player Range** holds a point back until a live player is within that
  horizontal distance of it; the point then drops within a second. Zero drops
  at every point.

A moving straight wall carries its points with it; flares already in the air
stay where they were dropped. The flares of a zone are deleted when its
settings or geometry are replaced. A zone without a resolvable wall layout,
such as a circle, logs `RV_FLARE event=layout_unavailable` and drops nothing.
