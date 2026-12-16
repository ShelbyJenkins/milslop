# Kozan GT 3000 Touge

A drift tune for the white coupe from the Kozan GT 3000 Workshop add-on
(`6AA5186CBAF307E5`). Wheel lift and boost come from [Lift, Boost, Race](../LiftBoostRace/README.md).

`DRC_KozanGT3000Touge.et` owns the tyres, springs, anti-roll bars, weight,
handbrake, locking rear differential, clutch, steering, shifting and lift.
**Paint Color** applies to the body, doors, pop-up headlights, bumpers and spoiler.
`DRC_AntiLag.acp` supplies the exhaust pops.

`DRC_KozanGT3000TougeBoost.et` adds engine boost, slide damping, assisted
shifts and a first-drive hint. Game Master lists a Randomized prefab for each
version in `Variants/`.

Before MotorPool removed its custom view, the white Workshop Kozan recorded
1 / 3 owner corrections, the same car with Everon's add-ons 2 / 2 and the
race Touge 2 / 3. Each pair covers two 15 s drives on a paved Everon road at
about 36 mph without boost or forced displacements. The Windows client ran
at 90 FPS with 60 Hz physics and 51–55 ms median ping to the Linux server.
The Touge stayed within the Workshop car's range. The server sometimes held
an input for an extra step on both stock and tuned cars. Compare input timing
on both peers before attributing a hitch to the drift tune.

The [test world](addon/Worlds/Testing/MS_SportsCoupeTest/README.md) seats the driver
in the boost car. The [drift bench](TestContent/Worlds/Testing/MS_SportsCoupeDriftBench/README.md)
scores its handling.

The project and test world launchers live in [tools](tools). The drift bench
launchers live in [TestContent/tools](TestContent/tools).

## Release checks

Build the production and TestContent projects with both dependencies.
Run the drift benchmark and review its handling targets. In a hosted Game
Master session, place and drive both entries. Check boost, paint, and the
exhaust pops with a connected client.

## Workshop listing

| Workbench field | Draft value |
| --- | --- |
| Project name | Kozan GT 3000 Touge |
| Summary | Drive standard and boosted drift tunes of the Kozan GT 3000 sports coupe. |
| Description | [Workshop description](README.md) |
| Preview Image | [kozan-touge-cover.jpg](docs/art/workshop/kozan-touge-cover.jpg) |
| Screenshots | [docs/art/workshop/screenshots/](docs/art/workshop/screenshots/) |
| Category | Vehicles |
| Tags | vehicles drift racing boost coupe |
| Visibility | Unlisted |
| Version | 1.0.0 |
| License | Custom: Community Code License ([license.txt](addon/license.txt)) |
| Change notes | Initial release with standard and boosted drift tunes, adjustable paint, and randomized Game Master entries. |
