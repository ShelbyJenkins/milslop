# Flare drop zone test

Open `Open-World-TW_FlareDropZoneTest.cmd` and start Play. The world is
the flat MP test pad at midnight with one flare drop zone: a 100 m octagon
centred 100 m north of the spawn, using the prefab defaults of at most three
flares alive, deployment offsets of 50 to 100 m above the terrain, a 100 m
spacing radius, a drop attempt every 24 to 48 seconds, and full saturation and
value. Watch the octagon from the spawn to see the flares.

A dedicated-server host of this world needs no player. The fixture enables
**Log Drop Details** and logs one `TW_FLARE_DROP_ZONE event=drop` line per drop
with its terrain position, sampled `terrainY`, `heightOffset`, calculated
`deployY`, hue, RGB and live count. Attempts refused by the cap log `event=full`.
The second and third live flares should usually appear farther from the
existing ones, though spacing is a probability rather than a minimum distance. A
rejected outline or setting logs `event=rejected` with its reason and drops
nothing. In a sloped world, verify that `deployY` changes with `terrainY` and
always equals `terrainY + heightOffset`.
