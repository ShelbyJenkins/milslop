# Tornadoes

RainbowVeil can populate a zone with roaming tornadoes from the
`TornadoAndEarthquake` Workshop add-on (`69E70AC1B8CCA0CB`), which is now a
RainbowVeil dependency. The add-on supplies the funnel particle, its sound and
all of its gameplay physics. RainbowVeil supplies the three things that add-on
has no way to know: how many funnels this arena wants, what each one should
cost in lifetime and speed, and where it is allowed to go.

The add-on's own `Tornado_Random.et` World Editor randomizer is deliberately
unused. It roams the whole map or a circle around a placed controller, neither
of which respects a veil.

## Authoring

Everything is on the **Environment** settings component, under the
**Tornadoes** category, so it inherits and overrides exactly like every other
environment feature: shared defaults, then the arena's own Settings child, then
the selected per-match override host. The script default is off, but the shared
`RV_DefaultSettings.et` turns tornadoes on, with Maximum Count 2 and Wall
Clearance 20 m, so a zone that inherits it gets tornadoes without authoring the
category.

```text
Enabled                   master switch, also gated by Environment Enabled
Variant                   Random | Light | Medium | Heavy
Light/Medium/Heavy Prefab the three add-on prefabs; clear one to drop it
                          from the random roll
Maximum Count             most funnels alive at once
Spawn Chance %            chance one appears at a given attempt
Spawn Attempt Interval    seconds between attempts
Minimum/Maximum Lifetime  seconds, rolled per tornado
Minimum/Maximum Speed     metres per second, rolled per tornado
Allow wandering into play area  permit entry after spawning; off by default
Wall Clearance            spawn offset outside the inner wall, in metres
Minimum Separation        metres between two funnels at spawn
Player Proximity          metres; only spawn this close to a live player
Debug Log                 one line per spawn and per declined attempt
```

`Variant: Random` rolls for every tornado, not once per match, and only among
the prefabs that actually loaded. The rolled lifetime and speed replace the
prefab's authored values, so all three variants obey the arena's ranges while
keeping their own funnel size, capture radii and forces.

**Tornadoes are an event, not a population.** Every Spawn Attempt Interval the
director makes one attempt: if the arena is already at Maximum Count it skips,
otherwise it rolls Spawn Chance once. A success places a single funnel. A
failure places nothing and is not made up later — no backlog, no catch-up, no
target headcount to converge on. When a funnel's lifetime expires it is simply
gone, and the arena stays empty until some later attempt succeeds.

That is what makes them intermittent. The gap between funnels is geometric:
with a 30 s interval at 25 percent the expected wait is about two minutes, but
any individual gap can be much longer, and stretches with nothing at all are
the normal case rather than a fault. Chance sets rarity, interval sets the
grain, Maximum Count sets the ceiling. Set the chance to 100 to get a funnel on
every attempt until the ceiling is reached, which is the deterministic setting.

### Player Proximity

A large arena has corners nobody walks into for a whole match. A funnel
there is a replicated entity, a moving sound source and a physics query
per frame spent on something no one sees or hears, so the director will
not place one further than **Player Proximity** metres from the nearest
live player. The default is 500 m. Zero turns the gate off and spawns
anywhere along the wall.

The distance is horizontal and measured to the spawn position, not to the
arena: a veil far wider than the radius still gets tornadoes, they just
appear on the side people are on. A player riding in a vehicle is
measured at the vehicle, because a character in a compartment is parented
into it and its own origin is not where the vehicle is. Dead players do
not count.

Two consequences worth knowing:

- **Nobody connected means nothing spawns.** With the gate on and no live
  players the attempt is skipped before the chance is rolled, so an empty
  server stays empty. A headless test or a world you want funnels in
  regardless has to set the radius to zero; the review world does.
- **The gate is checked per candidate, not once per arena.** Candidates
  are drawn around a randomly chosen player rather than across the whole
  veil, so the search cost does not grow with arena size. A candidate
  still has to be projected onto the wall, and that projection can push
  it back out of range -- a player far from the wall may have no legal position within the radius at all, in which
  case the attempt fails placement and retries on the usual five second
  backoff.

The gate sits ahead of the chance roll deliberately. An attempt that
could not have spawned anything is not an attempt the chance was spent
on, so walking into a quiet arena does not mean waiting out a backlog of
rolls that were consumed while nobody was there.

## Spawn placement and roaming

Every funnel starts on the unsafe side, at a fixed signed distance:

```text
spawn distance = max(0, inner curtain offset) + Wall Clearance
```

Placement is independent of **Allow wandering into play area**. Player
proximity, separation, chance and count limits still apply.

With **Allow wandering into play area** off, destinations and approach paths stay
outside the current inner wall plus clearance. A moving wall refreshes that
geometry and recovers a funnel that has become too far inside it. Small curved
path deviations have a one-metre recovery tolerance. With the toggle on, the same
waypoint walk may carry the funnel into the play area after spawning. The toggle
grants permission; it does not guarantee every funnel enters.

In both modes no funnel passes the outer wall at Outer Bounds, including an
Outer Bounds set by a per-match override. Destinations and paths stay inside it,
every wall movement refreshes it, and a funnel found beyond it is recovered with
the same one-metre tolerance. The logical Outer Bounds distance is the only
outer limit. A spawn distance on or past the outer wall is rejected with
`event=containment_rejected reason=empty_band`, and no tornado spawns.

A closed arena uses its current perimeter. A straight arena uses only its moving
half-plane wall, never a spawn-area polygon. The same spawn placement and toggle
apply to both. Tornadoes placed by hand or Game Master keep their stock behavior.

Clearance measures the funnel centre. Its visible body and forces extend beyond
that point, so increase clearance if those should start farther from players.

## Runtime

`RV_TornadoDirectorComponent` is installed on the shared runtime prefab
`RV_DefaultRuntime.et`, so a consumer gets it by updating RainbowVeil and needs
no prefab edit. It is a `RV_RuntimeRuleComponent`, so it starts on the game
mode start event.

Tornado entities are replicated, and the shared runtime host is created locally
on every machine, so the director returns immediately on anything that is not
the authority. It re-reads its configuration and retires its whole population
whenever the play zone publishes a new snapshot, because a different arena
means different geometry and different settings.

Log lines are prefixed `RV_TORNADO`. `event=ready` is the gate that the
director started; `event=startup_deferred reason=...` says what it is waiting
for. With Debug Log on, `event=attempt_declined` is a failed chance roll and
`event=attempt_skipped reason=no_live_players` is the proximity gate refusing
to roll at all.

## Audio

Each variant has its own audio project under `Sounds/Tornado/`, so each has its
own volume and its own falloff. All three use an explicit attenuation curve in
metres rather than a preset:

```text
                 full          then                        silent   reach
Light    Y 0.45 @ 10 m    0.060 @ 90 m   0.005 @ 250 m     1000 m   10 km
Medium   Y 0.70 @ 18 m    0.100 @ 120 m  0.010 @ 350 m     1000 m   10 km
Heavy    Y 1.00 @ 30 m    0.150 @ 150 m  0.015 @ 400 m     1000 m   10 km
```

`X` is distance in metres and `Y` is amplitude. Peak `Y` is what makes one
variant louder than another; the first point's distance is that variant's
funnel, so full volume means standing in it. The distance points are
deliberately weighted toward the funnel -- each is half the value a plain
inverse curve would give -- so the sound drops away quickly once you leave it.

**The reach and the audibility are deliberately separate.** Amplitude hits
zero at 1 km, so nothing is audible past it. The curve then carries a final
point at 10 km still at zero: that buys reach without loudness, so the voice
is never culled for being out of range. Dropping that trailing point would
make the range 1 km and reintroduce the trap below.

The add-on calls `StartLoopSound` exactly once, from `EOnInit`, and never
again. The audio engine culls a looping voice when the listener leaves the
amplitude's range, and nothing restarts it, so a funnel that once went out of
range was silent for the rest of its life even when you walked back. The
original `outerRange 400` hid this: on a 256 m test map you could not get far
enough away. A short realistic range exposes it immediately. Keeping the range
map-sized means the cull condition never arises, which is a better fix than
polling for a dead handle and restarting it.

To retune, open the `.acp` in the Audio Project editor and move the curve
points, or scale the `Y` values to change a variant's volume. Volume is
deliberately authored data rather than a configurator slider: the engine
exposes no per-handle volume setter, and driving it from script would mean
wiring a signal into the audio graph by hand.

## Earthquakes

The same add-on ships `GM_EarthQuake_Light.et` and `GM_EarthQuake_Heavy.et`,
plus a screen-shake component with its own radius settings. They are available
through Game Master now that the dependency exists, but nothing in RainbowVeil
drives them.

## Review

[`RV_TornadoTest`](../Worlds/Testing/RV_TornadoTest/README.md) is the world for
watching this: a small arena inside a deliberately thick glass veil.
