# Saint-Pierre beached ship

`MS_SaintPierreBeach` puts the Saint-Pierre arena's ship on the Saint-Pierre
beach where it lands in matches, alive, with no match, bots, deck vehicles,
fire or health rule. It shows what the grounded hull costs on its own.
`Open-World-MS_SaintPierreBeach.cmd` opens it; press Play. The player spawns
on the shore beside the landings.

`MS_SaintPierreShip` uses the authored `MS_SaintPierreAdelaide.et` shared with
the arena, including its route, navigation settings and anchors. This world only retimes its route
child: it departs at once, and its fire, health and horn rules start after
100,000 seconds. The ship sets off from the arena's starting place, so its
route is laid as in a match. Three seconds later `MS_SaintPierreBeachTest`
moves it to the entry its **Landing** selects in **Landings** and gives it
that entry's speed, damage and water. The ship's own navigation keeps driving
it at the beach as it does in a match, and its anchors drop five seconds after
the move, as the arena's rule does after the first ground contact.

**Landings** holds states recorded from the ship in 22 Saint-Pierre matches on
2026-11-11 and 2026-11-12:

1. The first ground contact, at its recorded 30 m/s, with the water the
   arena's fire has let in by then. The ship crashes, slides up the beach and
   stops on its own, as in a match; where it stops varies.
2. The resting places, named by their distance up the beach from the shortest
   recorded landing: 60 to 67 m (9 of the 22), 74 to 82 m (4), 100 m (3),
   46 m (1) and under 25 m (5). The 100 m pose pairs a recorded position with
   the orientation the test ship took 1.4 m away; the others are recorded whole.
   Their water is what the crash left in the two matches that logged it.

The log gets one `MS_BEACH` line every two seconds and whenever the hull
changes between `awake` and `held`. `physics_ms_step` is the wall time inside
the physics update per step over that window, for the whole world;
`physics_ms_frame` is the same per frame, which is two steps below 60 fps;
`drift_m` is the distance from the placed position.
`Run-MS_SaintPierreBeach.cmd` runs every landing in turn on a local dedicated
server and prints those costs as a table.

When the shared ship's route, fire or anchor timing, or the terrain changes,
record the landings again.
