# Team Assignment Validation

[Design](README.md) | [Validation rule](../../../../../../../../docs/development/validation.md)

Assignment, replacement, rejoin, collision, and roster-lock behavior are
established by the SaltLine and Aggressive Loitering authority diagnostics of a
live hosted session with real connections (run with `-logLevel debug`; each
client and the server have their own threshold), never by a fixture standing in
for one.

## AL-OBS-TEAM-ASSIGNMENT

1. **A joining human receives one team.** Each connected human receives exactly
   one of the enabled teams under the configured balance policy. Read
   `SL_SELECTION event=decision` and `AL_ROSTER` for every declared connection.

2. **A joining human replaces a bot rather than enlarging a team.** The assigned
   team loses one replaceable bot while the team total stays within the
   configured limit. Compare authoritative before-and-after team, human, bot,
   and total counts across the connection sequence.

3. **Disconnect and reconnect retain the team.** A trusted reconnect restores
   the active reservation and original team without rerolling the locked roster.
   Read `SaltLine: connector identity committed`, `SL_SELECTION event=decision`
   and `AL_ROSTER` for the same stable identity.

4. **Concurrent joins do not collide.** Multiple joins receive separate
   assignments and consume separate slots, with no duplicate removal or orphaned
   bots. Correlate `SL_SELECTION event=decision` and `AL_ROSTER` for each client.

5. **Each heat locks one geographic roster.** The warm-up boundary produces one
   geographic roster, applied consistently to every current replacement actor.
   Read `MS_WARMUP event=prepared`, `SaltLine: roster locked` and `AL_ROSTER`
   across the declared arena sequence.

6. **Failure stays protected and late join does not reroll.** A bounded consumer
   failure keeps the phase protected, and a later join cannot rewrite the locked
   roster. Read `MS_ROUND_ROSTER event=prepare_failed`,
   `MS_ASSIGNMENT event=rejected` and the `SaltLine: roster locked` line of the
   same heat.

## Visual requirements

Faction identity, teammate context, spawn-cluster visibility, and selector
presentation are judged by a reviewer watching a live session.

## AL-OBS-TEAM-MARKER-FLARES

Host the Everon scenario with a connected client, a fixed nighttime clock and
a warm-up longer than 125 seconds in a temporary configuration. Observe each
enabled team's smoke marker and the mortar flare deployed above it. The light
must match SaltLine's team display color; the native flare glow, descent and
smoke trail remain native. Let two burns expire and require one replacement
drop per marker after each expiry, with the native one-second deployment
delay. Ordinary roster updates must not create extra flares or restart them.

Connect another client while a flare is already burning. Both clients must
see the same flare and color, with no extra client-created drop or reset of
its descent. Watch the warm-up-to-round transition and the next warm-up:
pending drops, airborne flares and smoke must leave the retired area, then
appear only at the newly assigned markers. Repeat with a different area and
team mapping, a disabled team, a teamless setup and the presentation checkbox
disabled. End the session while a drop is pending and while a flare is burning
to cover both cleanup paths. Smoke and flares must follow the same enabled
team set, and disabling presentation must suppress both effects.

## AL-OBS-SPAWN-ZONE-FLARES

Host the Everon scenario with a connected client at a fixed nighttime clock,
on a matchup that has two authored-zones teams with several enabled zones each
and one random-in-arena team. When the round enters `STARTING`, one flare must
deploy above every enabled spawn zone, in its team's display color, and none
for the random-in-arena team. The server log must show
`AL_MATCH event=spawn_zone_flares_dropped` once per round, with `flares`
equal to `zones` (run with `-logLevel debug`; each client and the server have
their own threshold). Each flare burns out without a replacement. Repeat over
two rounds, and end a round with a forced teardown while a flare is still
burning: the flare must be removed.
