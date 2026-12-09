# Zone balance validation

This playable world spawns one team's infantry through the real VoroDeploy
service into seven zones: one on each of the three floors of a house ruin, one
on each of the three levels of a church ruin, and one open yard. The test
materializer creates base-game riflemen at the returned transform and disables
their AI, so every body stays in the zone it spawned in and the next search
finds that zone fuller.

## VDEP-OBS-ZONE-BALANCE — Stacked and open zones fill evenly

One local observer, the VoroDeployTestContent project, and the included `MpTest_Basic`
world are sufficient. The check takes a few seconds once the observer has
spawned.

1. Open
   `$VoroDeployTestContent:Worlds/Testing/VDEP_ZoneBalanceValidation/VDEP_ZoneBalanceValidation.ent`
   in World Editor. In a Mil Slop checkout, `Open-World-VDEP_ZoneBalanceValidation.cmd`
   opens the same world.
2. Use **Play inside viewport** or **Play in fullscreen** and wait for the
   observer to spawn. The test starts by itself.
3. Each zone's label shows the bodies it holds. It turns green when the zone
   ends within one body of its share and red otherwise.
4. Wait for `VDEP_ZONE_BALANCE_TEST event=complete result=pass` in the console.
   Each zone prints `event=zone name=<zone> bodies=<n>`, and a failed check
   prints its name, body and zone. An absent completion is not a pass.
5. Walk through both ruins. Bodies stand on every floor and in the yard. Stop
   play to remove them; play again to repeat the run.

The runner checks that every request committed through an authored zone, that
each body stays where it was created, that it stands on the floor of the zone
the service reported, and that no zone ends more than one body above or below
its share. One body of slack covers the first spawns, which run while the
service is still testing each zone's spots and can sample a hole or rubble on
the ruins' upper levels. A `VDEP_SPAWN event=region_spots` warning identifies
a zone with no usable spots.

## Change a case

Select `VDEP_ZoneBalanceGameMode` and change **Bodies Per Zone** on its
validation component. Move, reshape or add `VDEP_TeamSpawnRegionEntity` zones
beneath `VDEP_ZoneBalanceGroup`; the runner reads them at start. A zone on a
floor needs **Use Polygon Height Range** on, its first point at the floor's
height, and a search band smaller than the gap to the next floor.

The yard is wide enough to offer spots 18 m from the allies standing in it. A
picker that spaced allies apart but ignored which zones were occupied would
keep returning to it; that is the failure this world shows.

## Scope

The verdict measures server-side placement of real, unpossessed infantry. A
dedicated process runs the same check without an observer; the labels are
drawn only on a graphical host. The selection rules behind the result have
fixed-input checks in the [geometry validation suite](../../../../docs/validation.md#5-loaded-world-geometry).
