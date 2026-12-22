# Everon world assembly

The world and mission resources are named `MS_Everon`. The world
inherits Everon terrain and owns the Mil Slop host, shared managers, and one
typed world-authoring root in `default.layer`. Every arena is one arena
entity in its own layer file.

`RV_PlayZoneComponent` remains the single active runtime provider. The
location's bot marker, VoroDeploy content, rules, and presentation resolve from
the same compiled ownership tree, its outer wall is distance-derived at Outer
Bounds, and inactive sibling locations are authored data only. How a location
is registered and what the compiler rejects belong to
[Add an arena to Everon](../../ADD_ARENA.md).

See [Vanilla](../Vanilla/README.md),
[islanded in a stream of stars](../IslandedInAStreamOfStars/README.md), and
[Pils](../Pils/README.md).
