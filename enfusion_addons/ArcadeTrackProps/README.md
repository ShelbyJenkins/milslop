# Arcade Track Props

Requires Arma Reforger and [Surface Text](../SurfaceText/README.md) for
painted barricade markings.

- `Prefabs/Props/Tires` has loose tire stacks and plain, striped, and arrow
  barricades.
- `Prefabs/Props/Ramps` has terrain-fitting duckboard ramps and wooden car and
  boat jump ramps.

Tune mass and damping on `AA_Tire_BTR70_Realistic.et` and friction in
`Materials/Tires/AA_TireRubber.physmat`. Keep the surface reference in
`AA_TireRubber.emat` so the engine loads the physics material.

After knocking a barricade apart, check its settled positions on a
late-joining client. Check that arena teardown removes all the parts and the
next round restores the barricade.

Release this add-on with the matching Core and Everon updates so the moved
resources have one owner.
