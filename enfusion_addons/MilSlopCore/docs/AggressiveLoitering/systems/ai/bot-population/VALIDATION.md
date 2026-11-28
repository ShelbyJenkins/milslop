# Bot Population Validation

[Design](README.md) | [Validation rule](../../../../../../../../docs/development/validation.md)

Population counts, phase gating, clear and refill ordering, and slot lifecycle
are established by the authoritative diagnostics of a live hosted session with a
connected client (run with `-logLevel debug`; each client and the server have
their own threshold), never by a world-free suite or fixture. Rendered combat,
corpses, and still-playable presentation need a reviewer watching them.

## AL-OBS-WARMUP-LIVE-HANDOFF

Read the authoritative lifecycle and population diagnostics.

1. **A ready population service does not fill warm-up.** No physical bot actors
   are created during PREPARING. Require the previous teardown's
   `gameplay_stopped` marker before PREPARING (the first heat after startup has
   none), with zero living managed bots, no initial-population submission, and
   no spawn marker until STARTING. The host's registry must have removed any
   surviving match-owned corpse before this new generation.

2. **An automatic warm-up clears the prior live population.** Every automatic
   new heat clears living managed actors before the next live fill, without
   retaining them in the live roster. Correlate automatic restart with a
   fresh `gameplay_stopped` marker and require zero living managed bots before
   the next starting-begin marker. Require the host's completed ownership disposal
   before the next heat, including corpses removed from AL's live records.

3. **Initial population starts during STARTING without blocking LIVE.**
   STARTING submits every missing desired bot key, and LIVE opens once current
   human placement commits, even with bot placements pending. Require the
   ordered `starting_begin`, `starting_requests_enqueued`, `live_begin`, and
   `starting_population_ready` diagnostics. Use a zero-second
   start delay or a wave longer than STARTING. Require live-begin with
   `initialPopulationReady=0`, followed by eventual full population without
   repeated cancelled requests for the same unfilled slot. Repeat with a bot
   killed during STARTING; initial fill must recover during LIVE.

4. **COMPLETE stops population producers.** Standing bots remain during the
   result screen, but deaths, roster changes, and pending refill timers cannot
   enqueue another bot spawn. With a client connected, kill a bot near the LIVE
   deadline and leave a refill or initial placement pending. Observe COMPLETE
   and require no new bot materializations and no repeated cancel and requeue
   work before teardown. Continue into the next match and verify its initial
   fill still runs. Standing bots keep their combat waypoints through the
   result screen; teardown removes them and detaches their observers.

## AL-OBS-SALTLINE-POPULATION

1. **Three teams fill their synchronized SaltLine roster.** Every managed live
   bot is associated with a SaltLine slot on US, USSR, or FIA. Require three
   active teams and synchronized physical and logical roster diagnostics.

2. **Central combat and native corpse lifecycle.** Natural opposing-faction
   combat occurs without operator intervention, and bot corpses follow the same
   world garbage lifetime during play, bounded by match teardown. Require the
   `AL_ROSTER` `deaths` and `spawned` counts to advance, record the
   `MS_GARBAGE event=configured` lifetime, and time a rendered corpse
   observation against it. AL emits no per-corpse cleanup diagnostics by
   design.

3. **Replacement slots and retirement debt.** A live-phase death refills a
   genuinely absent desired slot after the configured delay, while retirement
   debt consumes a death without refill. Correlate population and roster
   diagnostics and require the returned desired count or a lower
   `retirementDebt` on the `AL_ROSTER` line.

## AL-OBS-AI-SOAK

A continuous session holds the declared phase contract, recovers its roster, and
accumulates no unbounded corpses, groups, or actors.

Run it at real capacity. An unattended rotation of five short rounds with 21
bots is not a load fixture for a capacity-31 server, and running one proves
nothing about either.

## AL-STAND-IN — Disconnect replacement and reclaim

Host AL with two authenticated clients. Below the team's soft limit, change
weapons, expend ammunition, receive a bleeding wound and disconnect. AI must
control the same body with that state intact, occupying one replacement slot
without duplicate backfill. Rejoin and reclaim its current body and position
as one human participant. Kill a needed stand-in while its owner is absent:
normal refill timing must produce a bot reserved for that owner. Repeat while
unconscious, seated in a vehicle, and absent beyond vanilla's reconnect timeout.

Above the team's threshold, the stand-in must survive until death and then
retire without refill. Reconnect two clients simultaneously, disconnect during
possession preload, and rotate the match during preload: no double claims or
possession into a retired match. Observe `AL_ROSTER` and any `MS_STAND_IN`
error on the host alongside the clients.
