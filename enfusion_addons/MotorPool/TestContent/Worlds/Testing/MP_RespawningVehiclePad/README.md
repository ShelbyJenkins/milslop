# Respawning vehicle pads

`MP_RespawningVehiclePad` has a fixed M151A2, a random M151A2/M998 pad on Eden's
runway, and a BTR-70 water pad. `MP_RespawnSecondRoot` holds one more M151A2
pad, which the harness serves as a second pad group. Select a pad's
**MP_RespawningVehicleComponent** in Workbench for its timers and vehicle list.
Automatic stock starts with its engine off. The harness explicitly requests
the second group's first vehicle with its engine running and starts engines
when seating replacement AI drivers. Later automatic restocking stays off.
The fixture uses five seconds each for vacancy and wreck removal, and fifteen
seconds of abandonment. Removal is followed by the vacancy delay.

`Run-MP_RespawningVehiclePad.cmd` starts a listen host and observer client.
It stops both after their automatic verdicts, or on a failure or timeout.
The fixed camera overlooks the runway pads; disable **MP_RaceCameraComponent**
for the normal player camera. The harness begins after two players connect.
For manual Workbench Play inspection, remove **MP_RespawnPadTestHarnessComponent** and move
`MP_Respawn_Blocker` off the fixed pad. Retain the fixture's authored timers
for its automatic exercise.

## MP-PAD-RESPAWN

The harness first checks
that a map-authored vehicle blocks the ground pad, then moves it clear. It leaves
the spawned vehicle untouched, moves it out and back before the vacancy deadline, then
leaves the slot clear for a full deadline. It wrecks its replacement, boards an
AI driver through an abandonment deadline, removes that driver and waits for
abandonment. It also tracks the departed vehicle through overflow cleanup,
checking the initial grace period, living-occupant protection and a fresh grace
period after exit before removal. It exercises water wreck/vacancy replacements,
blocks a queued ground replacement and checks that clearing the blocker starts
a full vacancy delay. Finally it starts a round while a vehicle is away with a
living driver and checks that both survive. Random choices must belong to the
authored list; valid repeats are allowed. Last, it removes the spawner's own
pad group: that group's held vehicle goes, while the second group keeps its
vehicle and restocks it after a wreck.

Expect one uncrewed vehicle per clear pad; an untouched or occupied vehicle
stays available. Returning restarts vacancy. A continuously clear pad restocks
while preserving the departed vehicle. Wrecks and used, unoccupied vehicles
are removed and replaced. Checkpoints compare each peer's actual vehicle and
character roster by replicated identity, prefab, engine/damage state and seated
vehicle. Removed actors must previously have been seen by the observer and must
disappear there. Fixture actors stay streamed in, including the distant water pad.
The first checkpoint allows up to thirty seconds of world time for initial actor
delivery. Each peer requests streaming through its player controller once per
second until the host receives an actual roster match from every peer. This
startup exchange does not count as a checkpoint pass; normal validation follows.
Host deadline checks run before checkpoint preparation, which streams the actors
and waits up to ten seconds for all pads to finish startup. Peers then have eight
seconds to converge and must hold a matching roster for 0.3 seconds; a match at
the deadline may finish that interval, but any further mismatch fails. The host
allows ten seconds for reports. Subsequent timed actions begin after the checkpoint.

Both logs must contain `MP_VALIDATION suite=respawn` with their own
`peer=host` or `peer=client` and `event=complete result=PASS`. Case failures name
the check and reason; missing reports fail rather than count as passes.
Ground contact, water appearance and visual overlap still need scene inspection.
