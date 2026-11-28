# Team Selection Validation

Salt Line's acceptance cases. Use
[Setup and external API](SETUP.md#sandbox-development) to open the sandbox.

Assignment decisions, targets, tie-breaks, reservations, identity transitions,
and bot-slot deltas are established by observing them against real connections
in a hosted session. See the shared
[validation rule](../../../../../../docs/development/validation.md).

## Reading a case

For each nonvisual case, work from the authoritative roster artifact. It must
carry player IDs, mode, team keys and names, counts, ratios, limits, resolved
targets, reservations, match sequence, resolution steps, and scores as
applicable. Rendered roster, world-label, and selector presentation are the
reviewer's own judgment.

## SL-OBS-AUTO-ASSIGN

Automatic assignment applies a valid configuration, deterministically resolves
ratio targets, honors capacity, maintains stable connector
identity, and preserves active rejoin reservations.

Against multiple real clients, correlate each target, selection order,
reservation transition, and rejection with the artifact.

## SL-OBS-BOT-POPULATION

Salt Line owns logical bot slots, their desired count, retirement debt, and
actor-replacement intent, without treating bots as human participants.

Require stable slots, human-only balance, replacement, retirement debt, and
rejection of invalid configuration in the artifact. Consumer actor integration
is a separate live check.

## SL-OBS-GEOGRAPHIC

Geographic assignment resolves from enabled team signals and current connector
positions, rejects missing prerequisites, and preserves a locked roster.

With four teams and multiple real clients, require exact targets, deterministic
tie behavior, target fallthrough, locked positions, missing-sample rejection,
and missing-signal rejection in the artifact.

## SL-OBS-FACTION-UI

The consumer receives an authoritative display read model and can request an
exact assignment without a faction mismatch or a capacity race.

Correlate request, committed assignment, rollback, and rejection markers with
the artifact, then review the rendered selector.

## SL-OBS-DISCONNECT-CLEANUP

In a hosted Mil Slop match with replacement bots, connect a real client and
disconnect it while its assigned character is alive. The native controller
faction clears without a faction-lockdown rejection or an affiliation repair.
Salt Line removes the human assignment and increases the replacement target;
the retained stand-in occupies the newly desired slot without a dormant-bind
rejection or a second actor spawning for that slot. Rejoin during the same
match and verify the player can reclaim the retained body and team.

Repeat during warm-up, when no stand-in is created. While connected, attempt
both a native faction switch and a null-faction request: lockdown still rejects
them and preserves the committed assignment.

## SL-OBS-AFFILIATION-SHUTDOWN

A queued `BindPlayerAffiliation` callback cannot run after `Shutdown`.

With a real local controlled body and affiliation present, queue the production
bind callback and invoke production `Shutdown` before the queue runs. Require
zero binds afterwards, zero retained affiliation subscriptions, and cleared
configuration readiness.

## SL-OBS-RR-GEO-ASSIGN

A consumer applies Salt Line geographic selection and preserves a locked roster
across the relevant lifecycle. Require the consumer's authoritative mode,
target, rank, lock, and failure diagnostics.

## SL-OBS-RR-PARITY

Shadow-mode parity compares a legacy selection against Salt Line's without
changing visible gameplay. Compare the recorded authoritative inputs and
decisions for each declared parity case.

Both consumer cases were written against Roadblock Runners, which is out of
commission. They need a current consumer before they can run.
