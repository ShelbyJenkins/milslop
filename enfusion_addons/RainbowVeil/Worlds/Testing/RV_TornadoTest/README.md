# Tornado containment review

A small arena with a deliberately thick veil, for watching tornadoes spawn
outside the inner wall and roam between the inner and outer walls.

Open `tools/Open-World-RV_TornadoTest.cmd` from RainbowVeil, or open
`RV_TornadoTest.ent` in World Editor. The world resource is
`{1F2725207F57A17F}Worlds/Testing/RV_TornadoTest/RV_TornadoTest.ent`.

This world requires the `TornadoAndEarthquake` Workshop add-on
(`69E70AC1B8CCA0CB`), which RainbowVeil now depends on.

## Geometry

`MpTest_Basic` is a 256 m square of flat terrain, so everything is sized to
stay on it:

```text
zone centre            128, 128
inner polygon          regular octagon, 40 m radius, corner roundness 1
Outer Bounds           80 m
outer wall             120 m from the centre  (terrain spans 8 m to 248 m)
Wall Clearance         5 m
tornado spawn          signed distance 5 m
tornado limit          signed distance 80 m, the outer wall
Player Proximity       0 m  (gate off -- see below)
```

Player Proximity is zero here on purpose. The shipped default is 500 m,
and with the gate on an arena holding no live players gets no tornadoes
at all -- which is exactly what a dedicated headless run is. Leaving the
default in would make the fixture report `no_spawn_attempt_made` forever.
The cost is that this world does not exercise the gate; see **Limits**.

Both curtains are enabled and glass, so the two walls the tornadoes stay
between are visible from anywhere. Smoke and glints are off so nothing competes
with the funnels. The camera starts on the south edge in free-fly.

The static shadow caster is off here as well (`m_bRoofShadowCasterEnabled 0` on
the Settings child), so the band between the walls is not shaded.

## What to look for

Enter Play. The director is server-authoritative and starts with the game mode,
so a listen host or a dedicated host both drive it; a pure client only renders.

1. The director makes one spawn attempt every 1 s and this world rolls a
   50 percent chance on each. Only one funnel is alive at a time, so the 100 m
   separation never comes into play.
2. Every funnel spawns 5 m outside the inner wall, never crosses into the
   middle and never leaves through the outer wall. Watch a funnel round a corner in
   particular: that is where a straight roam leg runs closest to the wall.

   Expect wandering, not orbiting. A funnel moves outward and back repeatedly
   rather than tracking around the arena.
3. Each funnel deletes itself between 60 s and 150 s and is NOT automatically
   replaced. The arena stays empty until a later attempt happens to succeed.

Turn **Debug Log** on in the Tornadoes settings to get a line per spawn and
per declined attempt; without it the director is quiet and only the fixture's
summary reports the counts:

```text
RV_TORNADO event=ready variant=1 allowIntoPlayArea=0 spawnDistance=5 chance=50 maximum=1 attemptSeconds=1 playerRadius=0
RV_TORNADO event=spawned position=<x y z> lifetime=<s> speed=<m/s> active=1 maximum=1 total=2
RV_TORNADO event=attempt_declined chance=50 active=0 attempts=4 declined=2
```

`event=attempt_declined` is the chance gate working: an attempt came up, the
roll failed, and nothing was spawned or queued. An attempt at the cap is skipped
before the roll, so here `attempt_declined` always reports `active=0`.

`event=ready` is the gate: without it the director never started, and the
`event=startup_deferred reason=...` line above it says what it is waiting for.

## Reading a containment failure

Both limits are enforced when a destination is chosen, and the whole
straight leg to that destination is sampled before it is accepted. A funnel that still ends
up more than a metre outside is pushed back along the local wall normal on the
next movement update, which is a visible sideways slide rather than a smooth
path. If you see that slide, the destination search is not the problem —
something moved the zone or the terrain query under a live tornado.

The metre of slack is load-bearing. Without it this world failed its own
fixture: a leg is checked at eight points, so a path running tangent to the
curved limit bulges a few tenths of a metre past it between two accepted
samples, and a zero-tolerance check treated that as an escape and teleported
the funnel. Watch for a recovery count above zero, not for a funnel sitting a
few centimetres proud of the line.

A tornado placed by hand or through Game Master receives no limit and roams the
stock 1 km circle. That is expected: only tornadoes the director spawns are
contained.

## Limits

This world checks placement, roaming and containment against one rounded convex
octagon on flat ground. It does not check a concave arena, sloped or water
terrain, or what a funnel does to players and vehicles that walk into it.

The Player Proximity gate is not exercised here. Its empty-arena branch is the
rule itself: with the gate on, a host with no players skips every attempt
before the roll. The branch that matters in a real match -- a funnel landing
near the players instead of on the far side of a big veil -- cannot be checked
here either: `MpTest_Basic` is 256 m square, so no two points in this world are
more than about 360 m apart and a 500 m radius accepts everything even with a
player standing in it. Measuring that needs a real terrain and a veil wider than
the radius.


## Run with the validation runner

From the repository root:

```powershell
./EnfusionMods/RainbowVeil/tools/Invoke-RVValidation.ps1 -World RV_TornadoTest
```

The runner starts the dedicated server on this world. The validator observes
for 200 s once the director is running, then prints its verdict. The world
passes on:

```text
RV_TORNADO_TEST event=complete status=PASS violations=0 reason=
```
