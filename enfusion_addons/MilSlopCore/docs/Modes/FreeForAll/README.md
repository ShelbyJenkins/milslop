# Mil Slop: Free for All

Built-in individual deathmatch mode in Core. It owns `MS_FreeForAllMatchupEntity`,
`MS_FreeForAllModeFactory`, `MS_FreeForAllModeModule`, and `MS_FreeForAllComponent`.
Its gameplay does not depend on Everon, AL, or race.

A scenario that places an FFA matchup adds `MS_FreeForAllComponent` and Core's
`MS_StandingsLineComponent` to its game mode. The matchup authors its duration
and respawn delay. The world's arena binding supplies
`MS_GameplayEnvironment` through the match context.

Participants share Core's self-hostile FFA affiliation but retain individual
scores and result identities. Humans and bots spawn throughout the arena and
respawn with the authored delay.

On disconnect, AI retains the player's body, gear, wounds, identity, and score.
Rejoining restores the player's [personal radio](../../WARM_UP_AREAS.md#personal-radios).
Only replacements needed by the configured population respawn.

While scoring is live, FFA publishes its standings by kills to a rounded score
bar below the shared match clock. The viewer's place, such as 3/13, sits to the
clock's left. The bar's right end represents the leading score, and a position
along it compares kills directly with that score: 15 kills against a leader's
20 sits at 75%. Equal kills still share a place. With no kills, the bar stays
neutral and the comparison sits at the left end.

The leading competitor's identity color fills the bar. One circle shows the
viewer while they trail; when they lead, it shows the strongest other competitor
instead. A tied leader sees the other contender at the right end. A sole
competitor has no comparison circle. The circle and bar caps share the same
radius and height, so their shapes coincide at either end. Bots use their
round's identity colors. There are no checkpoints or finish marker; FFA ends
on its match deadline.

The rank and bar are authored in `UI/layouts/MS_MatchHUD.layout` beside the
shared timer; the bar is 280 design units wide and carries no labels or key.

The [Everon individual-mode composition](../../../../MilSlopEveron/docs/IndividualModes/README.md)
provides the airport fixture and connected-client rotation validation.

For disconnect validation, host that fixture with two authenticated clients.
Score a kill, change equipment, expend ammunition and receive a wound. Disconnect
and rejoin after the bot moves: reclaim the same body with its current state,
one competitor and the original score. With the bot target already filled,
kill an excess stand-in and require no refill; its returning owner must spawn
normally. Disconnect during possession preload and match rotation: neither may
leave a duplicate body or allow possession into the next match.
