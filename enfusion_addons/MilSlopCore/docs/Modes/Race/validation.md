# Race timing, joins, stand-ins and checkpoint respawns

Run `Run-MS_IndependentModes.cmd` for Everon's test world with a listen host,
connected client and authored bots. Tune **Respawn Seconds** in Workbench.
The starting area is checkpoint 0; the bend has checkpoint-1 pads. Observe
both peers and the host's `MS_RACE` events.

## RACE-START-CHECKPOINT

Set the matchup's **Start Checkpoint** to a checkpoint with vehicle pads or a
spawn area. Host with a connected client and bots: everyone must spawn there,
skip preceding checkpoints and AI orders, and continue to the finish. Check
respawns and a late join with no existing human. Starting at the final required
checkpoint qualifies the runner-up for the longer finish wait.
An absent checkpoint or one without enabled spawn locations must fail startup.
Set it back to `0` and confirm the normal start is restored.

## RACE-PROGRESS-HANDOFF

Start from a checkpoint whose spawn area sits beside an earlier course leg.
Let bots navigate to a native marker followed by a Direct marker at a road end.
Progress and the leader's HUD color must follow the cars along the current
checkpoint leg, and each bot must switch orders at the displayed transition.
Respawn after passing a checkpoint without pads: progress must restart at the
earlier pad's leg, advance again, and retain earned checkpoints.

## RACE-AREA-OVERFLOW

The starting area fits fewer vehicles than the field. Confirm
`starting_slots_full` (at `-logLevel debug`), then a live race with the ready subset. As vehicles
leave, queued humans and bots must spawn and take control without another
submission. In a world copy, block the entire starting area or shrink its
outline below one vehicle's clearance. Run **Validate Server Startup** in Edit
mode, then launch the server: both must report the starting spawn area and why
its placement search failed. Startup must
log an `MS_STARTUP_VALIDATION error=` line and close before warm-up or
vehicle creation. Restore usable space and confirm startup succeeds. Repeat
with a checkpoint's respawn area moved outside the race's walls.
Disconnect a queued player, then end a match with pending requests:
cancelled requests must never spawn afterwards.

During the countdown, remove every staged driver and vehicle while leaving
the pads usable. Confirm the clock clears, replacements stage, and a fresh
countdown takes the race live. Repeat with one usable slot and the rest busy.

## RACE-AUTHORED-CHECKPOINTS

Host `MS_IndependentModes` with a connected client and bots. Its checkpoints are
marker entities under the track, with straight crossing lines spanning the walls.
Cross the required checkpoint in
either direction, then finish; verify progress, bot targets and checkpoint-1
respawns. Stopping short of a checkpoint must not count. Extend the track beyond
the finish: progress and travel-time estimates must still end at the finish marker.

Leave the car before the checkpoint and have another racer drive it across.
Your marker must stay with you. Cross on foot, then ride as a passenger across
the finish. Verify your marker, checkpoint credit and finish place.

In Workbench, drag a checkpoint off the course and edit its coordinates: it must
snap back onto the course without reshaping it. Rotate it and confirm its straight
line reaches both walls at the authored angle. Edit the course, undo, save and
reopen; markers must remain on the course and keep their numbers and angles.
Labels appear while the track or its course polyline is selected, at the start, checkpoints
and finish, with no screen-space summary. Checkpoints show `CP` and their number;
the finish has no number. Distance and estimated elapsed time update with the
course and **Preview Speed**. An angle parallel to the
course or crossing another course leg must fail validation and server startup.
Restore the world after each check.
After course edits, verify each affected spawn area fits a car and a respawned
bot can drive back onto the course.

## RACE-MARKER-NAVIGATION

Place an AI Navigation group beneath a track, with native and direct markers
inside. Reparent existing markers into it without moving them. Move and rotate
the group, drag its markers and edit the course, then undo and reopen: markers
must stay snapped and the native
transition/target previews must remain at the configured overlap distances.
Invalid overlap bounds or reversed transition order must fail validation.

In one game instance, run Native, Native, Direct, Direct, Native legs in order.
Native targets must stay fixed between markers. Direct legs must follow track
bends between markers without intermediate navigation markers, starting at the
vehicle's course progress. Orders change only at the displayed transitions.
Direct legs must stay scripted across land/water and native move
failures must not cause a scripted takeover or race retry. Verify the car
continues through intermediate transitions, including at speed; inspect actual
movement separately from target positions. Confirm the final direct leg brakes.
Set successive Direct markers to different speeds and throttle percentages.
Verify each incoming leg uses its marker's setting, including speed control on
a vehicle with Full Throttle enabled, zero-throttle coasting and 100% throttle.
Invalid Direct speed or throttle values must fail Validate and startup.
Profile 32 simultaneous Direct drivers: control calculations run at 10 Hz,
with a fresh calculation after each new order. Check recovery pauses retain
their durations and endpoint braking still stops the vehicle.

## RACE-TEST-START

Tick **Test Start** on a marker past a checkpoint. Bots must join the course at
that marker, at rest and facing along it, run the next marker's order and count
the earlier checkpoint. A bot that respawns before the marker must return to it.
Ticking a second marker must fail startup. Clear it and confirm the normal start.

Respawn after a checkpoint and resume beyond preceding AI markers. Take over a
bot during a direct leg and verify immediate release of its controls. Finish or
retire a match during direct driving and verify cleanup. Remove all AI markers:
bots must receive no orders from checkpoints or course samples. Checkpoint
scoring, native road choice and the authored course remain independent.

## RACE-DISMOUNT-COMBAT

With a connected client and armed race bots, observe dismounts from native and
Direct legs. Bots must engage visible hostile players and bots on foot, then
continue through multiple remaining navigation destinations, including Direct
markers, using native movement. Direct driving must release its controls and
reactivate the dismounted AI. Reboarding must discard the walking queue, restore
hold fire and resume driving from the vehicle's position. Repeat after respawn
and a player disconnect; verify cleanup on death, finish and teardown, and that
human-controlled drivers are unaffected.

## RACE-AIR-START-GRID

Host FavoriteMovie with a real client and enough bots to fill more than one
row of its starting grid. Humans and bots must use distinct slots in the same
formation, with each vehicle's clearance box inside the authored width. The
field spreads across the grid in a new pattern each race; all noses start at
the same forward position. Observe aircraft staying in place while boarding
and possession complete, then releasing together at the live transition.
Airborne respawns after the start must release when ready without waiting for
another grid.
In Workbench, change width, count and spacing and verify the preview matches
the runtime layout, including a partial last row and a single-column grid.

## RACE-START-OVERFLOW

Host with a connected client and more competitors than starting slots, for
example by disabling some of the starting pads. Each competitor
beyond the slots logs `MS_RACE event=starting_slots_full` once (at `-logLevel debug`) and does not
hold up the start countdown, which begins as soon as every competitor with a
slot is driving. As the field leaves the grid, each waiting competitor gets a vehicle on
a cleared starting slot and races from the start under its own identity,
joining the standings line with that vehicle. No staged or racing vehicle is
removed to make room. Repeat with the client among the waiting competitors:
they take over their driver in a starting vehicle after the start. Disconnect
while waiting: the competitor leaves the race without an error.

## RACE-AIR-COURSE

In a separate world copy, enable only FavoriteMovie's matchup. For one human and 12 bots
in the 30-seat race, set the matchup's **Bot Share Percent** to 43.
Provide a starting formation slot for each bot and connected human.
Use the authored **Aircraft Route** without test flight overrides. Host with
a real client and verify resolved native player identities before testing
admission. Unpublished local content needs a listen server for this check.

Observe checkpoint respawns, the ridge climb, and the transition from route
flight to the moving landing target. Let the full seventeen-minute limit
expire without a captain-seat finish. Require timeout standings on both
peers, retirement of the ship and aircraft, a fresh ship at its authored
position, and successful human and bot admission into the next race. Check
that recovery checkpoints remain absent from the HUD.

## RACE-TIME-LIMIT

In Workbench, shorten the matchup's **Time Limit Seconds** enough that nobody
can finish. With the connected human and bots at different course progress,
the clock expires and the leading eligible competitor wins, then the normal
results cooldown begins immediately. Repeat with a disconnected human's
stand-in ahead and verify the leading connected human or replacement bot wins.
An equal-progress tie retains roster order. Repeat with a finish just after
the limit: the leader at the deadline still wins. Restore the match length
afterward.

Repeat with two vehicles close to the finish and a crossing just after the limit
within the same host poll. The leader at the deadline still wins even if its
vehicle has moved beyond the finish by the next poll; normalizing the displayed
finish position must not change the physical progress used for that decision.

Repeat with the leading racer dead and awaiting a replacement vehicle: its
progress must already be at its respawn checkpoint. Arrange the pad handover
just after the limit but before the next race poll: standings at that checkpoint
decide the result. Repeat with the handover just before the limit:
the replacement vehicle's progress at the limit decides
the standings. A finish crossed by that replacement after the limit must not
be dated before its handover or start a finish wait.

In a team race, cross just before and just after the time limit in the final
server poll. The first starts the finish wait and uses the crossing time; the
second times out using each team's progress at the deadline.

## RACE-FINISH-POINT

Host a race with a connected client and an `MS_RaceFinishPoint` parented to
a vehicle, with **Enter Pilot Seat** enabled. Complete the required checkpoints,
leave the assigned vehicle and approach the entry point. Standing there must
not finish; entering the target pilot seat must finish and start the configured
finish wait. Entering before completing the checkpoints must not win.

For a CBM boat with a MotorPool pilot and **Allow Player Takeover**, use the
normal captain get-in action. Observe both peers: automation stops, throttle
and rudder retain their previous settings, and the captain can adjust both.
Repeat with another player already seated: their seat must not be taken.

## RACE-FINISH-POINT-TIMEOUT

Let the clock expire before anyone enters the target seat. Among living racers
with the same completed checkpoints, the one nearest its entry point must win.
Leave one racer's assigned vehicle farther away and walk closer to the target:
their character's distance must count. A racer missing a required checkpoint
must rank behind one who completed it, and a disconnected stand-in cannot win.
Move the target during the final leg and observe the standings rescale.

## RACE-FINISH-WAIT-FIXED

Set **Finish Wait Rule** to **Fixed Time** and **Finish Wait Seconds** to 20.
Keep at least one racer unfinished. After the winner crosses, the clock shows
the configured 20-second countdown immediately, other racers continue
crossing, and the winner stays first even if they reverse or die. Finish order
stays fixed. At expiry, the results cooldown starts. Repeat with the first
finish less than 20 seconds before the match time limit: the clock gains 20
seconds instead. Set the wait to another value and observe that countdown,
then set it to zero: results begin immediately. A later finish must not reset
the countdown.

## RACE-FINISH-WAIT-LAST-CHECKPOINT

Set **Finish Wait Rule** to **Second Place Last Checkpoint**, **Finish Wait
Seconds** to 20, and **Short Finish Wait Seconds** to 5. Arrange the runner-up
past the last required checkpoint when the winner crosses and observe the
20-second countdown, even on a long final leg. Repeat with the runner-up
before that checkpoint and observe the 5-second countdown. Crossing the
checkpoint after the winning finish, including later in the same host poll,
leaves that countdown running. A departed player's stand-in does not qualify
for the longer wait. On a course without intermediate checkpoints, an eligible
runner-up qualifies from the start. With only one eligible racer, observe the
5-second countdown before results.

Repeat with a runner-up respawning between the previous race poll and the
poll that detects the winner's finish. Put a third racer between the runner-up's
old progress and its respawn pad, on the other side of the last-checkpoint
qualification. A handover after the winning crossing leaves the old runner-up
in second for the wait decision; a handover before the crossing uses the new
vehicle's progress and can put the third racer second instead.

## RACE-SPAWN-CONNECTION

In Workbench, place a MotorPool spawn area beneath a race checkpoint, or move
an existing area there. Require one automatically created connector. Drag it
along the track: it snaps within that checkpoint leg and draws a connection
back to the area. Select the area, its outline, and its connector separately;
each selection keeps the course visible without selecting the track too.
Duplicate the area, undo and redo, and save/reopen; each area
keeps one connector and its authored connection. Moving the area or reshaping
the track must retain a connector on the course.

Respawn bots from both ends of `Mount2Mount_Respawn02` with the connector
before the bridge. Each bot must reach the connector, then take the bridge
approach and crossing orders.

Place the connector on the next checkpoint. Enter its arrival radius while
remaining short of the gate: rejoining must not award that checkpoint. Cross
the gate afterward and require one checkpoint credit. Also cross the gate
while reaching the connector in one movement sample; that crossing must count.

## RACE-FINISH-GET-OUT

With a connected human client, select **Fixed Time**. Cross every checkpoint
and the finish while driving the assigned vehicle, stop, then use the normal get-out
action. The player can walk away and get back in without losing their finish
place, receiving a new vehicle, being reseated, or restarting the countdown.
Repeat as a finisher after first place, and after taking over a bot's driver.

## RACE-FINISH-LIFECYCLE

Set a fixed finish wait long enough to reconnect, and keep another racer
unfinished. Finish as a connected human, get out, then kill that character.
The player spectates the leading living racer or the race camera, retains their
finish place, and receives no replacement vehicle. Disconnect and reconnect
under the same identity during the wait, including with a new engine player
ID. The existing entry is rebound without adding a competitor, taking over
another bot, or requesting a starting pad. With no retained living body the
returning player spectates; a retained living body keeps normal control.
The winner identity and countdown stay unchanged throughout.

## RACE-FINISH-TAKEOVER

Join while a bot approaches the finish so its driver takeover remains in
client preload when it crosses. The bot keeps its
finish place and, when first, its winner identity in the standings and final
result. Completing possession must not transfer that result to the joining
player or remove its participant identity. The player can control the body
without receiving the bot's finished place. Repeat with the takeover complete
before the finish: the player receives that finish normally. Disconnect the
joining client while preload is pending and reconnect during the wait; no
stale response may replace the finished identity or duplicate a competitor.

## RACE-FINISH-WAIT-COMPLETION

During either finish wait, let every remaining eligible racer finish. The
countdown runs to expiry before results appear. Finish two racers within one
host poll and observe their crossing order, including when the first finish
starts the wait just before the original match deadline. A connected human
joining during the wait receives the remaining countdown. Joining, respawning
or a later finish leaves the countdown and winner in place. Rotate through
FFA and back to race and check the new race starts with its full match clock
and fresh standings.

## RACE-RESULTS-PODIUM

Finish outside the top three with at least four racers. During the results
cooldown, the client sees the winner, second and third by name, followed by
their own final position and name in the same format. Compare these with the frozen
standings. Repeat in each podium place: the player's name appears once in the
podium, with no extra position line. Humans use their in-game player names;
bots use their character names. Each name matches its racer's progress-marker
color and place labels stay white, including the viewer's extra row. Position
labels share a right edge and names share a left edge across a consistent gap.
Each row has a rounded, blurred background centered below the clock; the
background and its position/name pair enter together.
The rows pop in one at a time: first, second, third, then the player's extra
row when present. Each position and name animate together, with the same
two-second pop as the team result and a 0.35-second delay between row starts.
Later rows reserve their space before appearing; the earlier rows do not move
as the list fills. Further result snapshots do not restart the entrance.
A name containing angle brackets remains readable without changing formatting.
Check a time-limit finish and finish waits with and without unfinished racers
when the countdown expires.
Above the places, both peers show the same race time from the end of the start
countdown to the first eligible finish, without the finish wait. Later finishes
do not change it. If no racer finishes before the time limit, it shows the
match length. Check the same first-finish and no-finish results in a team race.
In vehicle survival, check both early completion and timeout: the result shows
the match length without the start countdown.
When a deck race ends without a finisher, show the match length without podium rows.

Repeat with one and two competitors; only existing places appear. Kill a
finisher and complete a pending bot takeover after the bot finishes; its name
and place remain with the original finisher. Observe a connected remote client
and a listen host at 1280x720 and 1920x1080. Results stay readable throughout
the cooldown and disappear at retirement, with no stale podium in FFA or the
next race.

## RACE-RESPAWN-START

Kill the human driver before crossing the bend. After the respawn delay they
receive a new vehicle on a starting pad, retaining their identity and color.
Checkpoint-1 pads stay unused by competitors who have not crossed the bend.
At death, the progress marker returns to the start and the place updates
before the respawn delay elapses.

## RACE-RESPAWN-CHECKPOINT

Drive through the bend in the race direction, then kill the human driver.
The client spectates until it takes control of the replacement driver at
a checkpoint 1 pad. Its crossed
checkpoint remains marked, its marker and standings drop to checkpoint 1 on
the first race update after death, and it can win by crossing the finish.
Repeat the death before crossing another line;
the respawn remains at checkpoint 1.
Keep a living competitor between the checkpoint and the death location:
it must move ahead immediately. Repeat with busy checkpoint pads; the dead
racer stays at checkpoint progress until a replacement arrives. Repeat with
a proximity finish and with recovery checkpoints. Finished racers keep their place.

## RACE-RESPAWN-BOT

Set **Respawn Seconds** to 3 and **Bot Respawn Seconds** to 30. Kill a human
and a bot driver after they cross the bend. Neither replacement may be
requested before its own delay; a busy pad can delay it further. Repeat with
the bot delay at -1 to inherit the player delay and at zero for no added wait.
Check an AI stand-in uses the bot delay and a bot taken over by a human uses
the player delay on its next death. The bot's replacement appears at a
checkpoint-1 pad under the same competitor identity and drives toward the
finish without returning to the start. Take over a bot after the bend and
repeat the human check. Disconnect after the bend and reconnect while the
stand-in is alive; the returned competitor keeps its checkpoint.

## RACE-LATE-JOIN-POSITION

Host with two humans, one bot just ahead of the last human and two farther
behind. A third client must receive the closest bot behind, retaining its vehicle,
paint and progress, with the player's identity and clothing color; their standings
color and next vehicle must be their own. The taken bot must not return while
that player stays. Repeat with all bots ahead, requiring the closest; then
include a level bot, which must take priority. Repeat with an incompatible
beach outfit: the selected vehicle must remain the same.
Simultaneous joiners must receive different drivers, and neither may take
another player's stand-in.

## RACE-LATE-JOIN-CHECKPOINT

With no free seated bot, join after the last human passes a checkpoint: receive
a new vehicle there with crossed lines credited. Repeat before any checkpoint and
at a checkpoint without pads; ground vehicles move from an earlier pad group
once the line is clear. Aircraft must retain the earlier air pad's altitude,
heading and launch speed. Repeat after the last human earns a recovery
checkpoint: the joiner inherits it without adding a required HUD checkpoint.

## RACE-POSSESSION-CANCELLATION

With a client preloading its driver, kill that driver, disconnect that client,
and end the race in separate runs. Repeat for a starting-grid driver, a normal
checkpoint respawn and a late arrival receiving a vehicle because no bot is free.
No delayed request may possess the dead driver or a body from the ended race.
A connected player must retry with a valid driver, and staging must still
complete when every valid driver finishes preloading.

## RACE-STAND-IN-LIFETIME

Disconnect while driving, let the stand-in advance, and reconnect: reclaim the
same driver with its seat, equipment and wounds, with no extra racer. Repeat
after connection loss beyond vanilla's reconnect timeout; the living stand-in
must remain available. Kill an excess stand-in and require removal from standings
without refill. Take over enough bots to make the stand-in necessary, then kill
it: require checkpoint respawn and owner reclaim. Repeat
RACE-POSSESSION-CANCELLATION with a reserved stand-in.

After reclaim, bot death and race end, observe beyond the next AI movement
update: emptied driver groups must stop without a missing-leader exception.

Disconnect while a pad prepares a driver, then occupy its seat past the
three-second seating deadline with the bot target filled. Require another vehicle
and a reclaimable reservation; seating failure must not count as death.

## RACE-STAND-IN-ON-FOOT

Let MotorPool reclaim a vehicle while its driver survives, then disconnect. AI must
retain that body without an error. Rejoin and reclaim it on foot with equipment,
wounds and checkpoint progress. Repeat with a wrecked vehicle and an occupied seat.
New arrivals must still require an available seated driver for bot selection.

## RACE-LIFECYCLE-REGRESSION

Attach `MS_CoreTestRunnerComponent` to a validation world copy with **Run On Init**
enabled. Require `MS_TEST event=core_complete` with zero failures. Race fixtures
cover missing vehicles, unseated reclaim, possession lifetime and cancellation.
They replace engine queries and AI work; hosted checks above establish ownership
transfer and client preload behavior.

## RACE-RESPAWN-BUSY

After crossing the bend, occupy all four checkpoint pads with living vehicles,
then kill another eligible competitor. It requests checkpoint pads and waits
while MotorPool protects the fresh occupants, even while starting pads are
unused. Leave the vehicles parked past MotorPool's **Inactivity Seconds** and observe a
set reclaimed and exactly one replacement served for each accepted
request. A fifth simultaneous respawn must not remove a fresh replacement.

## RACE-AIRCRAFT-TERRAIN

Host FavoriteMovie with twelve bots and a connected client, using the authored
route and its **Maximum Height Above Terrain**. Observe early ridge climbs,
recovery spawns, descent after terrain drops and the moving landing approach.
Measure actual height, climb rate, elevator and throttle: targets must remain
within the height limit and physical overshoot must recover. Require at least
one bot to clear the ridge without test flight overrides; inspect both peers
for script exceptions. Human flight remains unrestricted.

Change marker heights without moving their horizontal course: terrain guidance
and gates must remain independent of those heights. Then disable **Follow
Terrain** on a leg and raise its destination above the limit. Guidance and gates
must use the limited terrain-relative height, while lower authored heights work.

## RACE-RESPAWN-PAD-CLEANUP

Kill a replacement driver before its vehicle leaves a checkpoint pad. MotorPool
removes that vehicle after **Inactivity Seconds** from death and the same pad can
serve again. Repeat beyond the group's pad count; dead-driver vehicles must not
exhaust the group. Repeat with a wrecked vehicle. Get a living driver out of a
parked vehicle and request its pad: after the same grace period, the empty vehicle
is cleared without deleting the driver standing outside it.

## RACE-RESPAWN-LINKS

Rotate between two races with different VoroDeploy pad arenas, then return to
the first. Each round must use only its own starting and checkpoint pads, with
no requests retained from the previous arena. Leave the game mode's pad-root
name blank so this exercises the race's authored track selection.

In Workbench, place checkpoint marker 2 and MotorPool pads beneath it, with
unique pad keys. Death after crossing only checkpoint 1 still uses its pads;
death after checkpoint 2 uses its pads. Move and rotate the marker, then undo:
its pads must follow and return with it. Renumber two checkpoints into a valid
course order and confirm their pads inherit the new numbers. Remove checkpoint 2's pads and
repeat: checkpoint 1 remains the respawn location, with both crossed lines
retained for finishing, but death immediately ranks and displays the racer at
checkpoint 1, including with proximity standings. On a separate run, author
place pads beneath the finish or remove all starting pads; the race reports
the invalid respawn authoring instead of
placing competitors on unrelated pads. Restore the authored world afterward.
