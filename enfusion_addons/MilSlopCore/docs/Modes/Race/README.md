# Mil Slop: Race

Built-in vehicle race in Core, used to exercise mode rotation. It owns
`MS_RaceMatchupEntity`, `MS_RaceModeFactory`, `MS_RaceModeModule`
and the `MS_RaceTrackEntity` course.
An individual race does not depend on Everon, AL, or FFA; the hostile FFA affiliation,
participant roster and standings line are shared Core services.
A matchup with two or more teams is a team race: AL's match controller hosts its
teams under `MS_TeamRaceRules`, so the game mode needs AL's runtime components.

`MS_Matchup_LastSurvivorRace.et` is the Last Survivor matchup: one life, no
checkpoints or finish requirement, and every racer alive at the time limit wins.
**Last Contenders** is zero to wait for the timer, or a positive count to end
early. No living racers ends the round without winners. Unfilled starting
requests are cancelled at release; late arrivals can possess living bots.
Eliminated identities cannot return. The HUD shows time and living/starting racers;
the results show the match length.

Place `MS_RacePursuer.et` beneath the matchup, on the ground where the pursuer
should start. Rotate it to face the racers. It spawns at the marker when the
countdown ends. After each death a new one spawns there once no vehicle or
living character stands in its space and the moving wall has not reached it.
To give racers a longer head start, move the marker farther
behind the grid. It can sit before the course begins, inside the arena. Its native
AI follows the closest eligible racer. If it moves less than 2 m in 10 s while
more than 5 m from where it is heading, it is lifted 1 m where it stands. Its
prefab controls perception, speed and attacks. Grid release triggers the arena's
moving wall.
For a path arena, set **Path Zone Id** on the separately placed wall's Movement
Path. Its points set the wall's speed and stopping point.

`MS_SurvivalOutcome` and `MS_SurvivalPresentationComponent` are shared with
Survivor. HUD layout pickers are on that presentation component. Race owns
vehicle deployment and navigation; RainbowVeil owns curtain rendering and
cleanup.

The world's arena binding supplies `MS_GameplayEnvironment`
through the match context. Place one `MS_RaceTrack.et` beneath the matchup.
Draw its open course from start through finish using either its spline points
or one native `PolylineShapeEntity` child with a **Hierarchy** component. The
child polyline supplies the course for progress, checkpoints and AI marker placement
instead of the parent spline.
Place `MS_RaceCheckpoint.et` children beneath that track. Each is a real marker
entity: drag it to slide along the course, and rotate it to author its crossing
angle. The straight crossing line extends from the marker to the arena walls
on both sides. Course shape is edited separately with the Vector Tool; moving
a checkpoint never changes the course. Checkpoints and finish lines count on
crossing in either direction or when the server sees the racer inside the
arena beyond the line. Height is ignored.
Aircraft checkpoints span the matchup's **Outer Bounds**. Server startup and
**Validate Server Startup** require a closed boundary and working crossings at both ends.

Select the course shape and use the Vector Tool's **Subdivide** and **Snap to
terrain** to place points manually. Snapping affects the selected points, so
add points where the ground changes. Set water and bridge heights manually;
terrain snapping uses the ground beneath them.

Set each marker's **Checkpoint** number from `1`, with no gaps, in course order.
Use **Type / Required** for ordinary checkpoints and **Type / Recovery** for
optional recovery pads after the required course. Child respawn pads inherit the
marker's number. An ordinary race needs one **Type / Finish** marker after its required
checkpoints; it sets the course end even if the track continues beyond it.
Its checkpoint number is ignored. A matchup with a named finish point
uses that entity instead and must have no finish marker. Recovery checkpoints
require a named finish point.

Registration rejects missing or duplicate numbers, out-of-order crossings and
angles that cross the track zero or multiple times. The track crossing supplies
the progress mark. Respawn settings remain editable on the matchup
in Workbench.

Set **Race / Vehicles / Race Vehicles** on an individual race or Last Survivor
matchup. An empty list uses pad choices. One prefab fixes the model. With
several, the server draws once for the heat, including bots and replacement
vehicles. Team races use their team spawn zones.

Server startup and **Validate Server Startup** check each listed model against
the course, its slots and the placement rules for humans and bots. A checkpoint
without a respawn source needs room for the preceding source's slot at the line.
The race supplies each bot profile's equipped beach character
from the shared [race roster](../../TEAMS_AND_FACTIONS.md#individual-competition).
A vehicle with a MotorPool color component takes its competitor's identity color.
Give the track a unique entity name and set its VoroDeploy **Arena Key**.
Its pad arena includes the starting group and all checkpoint pads beneath it.

On an individual race or Last Survivor matchup, **Race / Camera / Spawn Camera**
overrides every MotorPool pad and spawn area, including checkpoint respawns.
**Use Pad Setting** is the default. **First Person** and **Third Person** set
the initial view, and players can switch views after spawning.

Set **Race / Start Checkpoint** on the matchup to start everyone at an authored
checkpoint's pads or spawn areas. `0` uses the normal start. The selected
checkpoint must exist and have an enabled spawn location. Earlier checkpoints
and the selected checkpoint count as completed; AI resumes from there. With no
existing human to follow, late joiners also use this starting checkpoint.

Selecting the track shows compact labels at the start, checkpoints and finish.
The start shows **Preview Speed**; each checkpoint and the finish show distance
and estimated time from the start at that speed. Ordinary checkpoints read
`CP 1`, recovery checkpoints `R 18`, and the finish has no number.
Selecting its child polyline also shows these labels.

Aircraft pads require a MotorPool
[aircraft route](https://github.com/ShelbyJenkins/milslop/blob/a411f6e516c8d91df876911c34ff46839e10b490/enfusion_addons/MotorPool/docs/systems/aircraft-automation/README.md)
in **Race / Bots / Aircraft Route**. Bots resume flight from their progress or
respawn checkpoint, then approach any landing target after the last required
checkpoint. Takeover or teardown releases flight guidance. Leave the field
blank for native ground driving.

Each racer requests a vehicle from the start group. Fixed pads favor free
positions far from other racers. Ground and water spawn areas use VoroDeploy
to find room. Racers whose area searches need more time stay in staging.
Busy fixed pads and area capacity waits can queue while the ready field counts down.
If the entire grid loses readiness, staging resumes and the countdown restarts
when drivers are ready again.

MotorPool creates a human's equipped body with the vehicle, and the player
takes it over in the driver's seat. Bots use its one-man AI crew. The race
adopts each vehicle, driver and bot group on handover. Pending area requests
are cancelled if their player leaves before handover or the match ends.
Every vehicle stays held until all drivers have control and their engines
are ready, then through the matchup's **Start Countdown Seconds**: nobody can
drive or get out, and a racer who dies waits for the start. The race then
releases the entire field together. Use MotorPool's **Air Spawn
Width** on an airborne start pad for a vertical grid across the course.
Racers can cross the checkpoint lines in order on foot or in any vehicle seat.
The first to cross the finish line after every checkpoint wins. If the match
time limit expires without an eligible finisher, the leading eligible racer
wins by course progress; a tie retains roster order. Disconnected players'
stand-ins cannot win or trigger a finish wait.

Select the matchup in Workbench to set **Time Limit Seconds** under
**Mil Slop / Matchup / Timing**. Set **Finish Wait Rule** under **Race / Finish**.
**Fixed Time** uses **Finish Wait Seconds** (default 20). With **Second Place
Last Checkpoint**, that is the longer wait and applies if second place has
already crossed the last checkpoint when the winner finishes. Otherwise,
including solo finishes, the race uses **Short Finish Wait Seconds** (default 5).
On a course with no intermediate checkpoints, any eligible runner-up qualifies
for the longer wait.
The short wait is capped at one second below the longer wait. A **Finish Wait
Seconds** value of one gives either case one second, and zero goes straight to
results.

The first winner stays locked while other racers finish. The match clock
immediately drops to the configured finish wait, or gains it when less time is
left. The countdown can extend beyond the original match deadline and runs to
expiry even if everyone finishes early.
Finished players can stop and use the normal get-out action without losing
their place or being reseated. A finisher who dies spectates for the remaining countdown, and every dead racer through the results.
Reconnecting restores their existing race entry and finish place; without a
living body they spectate until the next warm-up. Finished racers do not
respawn or become available for bot takeover. When the wait ends, the normal
results cooldown runs. A time-limit win starts that cooldown immediately.
During that cooldown, the results align white **1st**, **2nd** and **3rd** labels
beside the names in each racer's progress-marker color. A player outside the
top three also sees their own position and colored name in the same format
below the podium. Above the placements, the time runs from the end of the start
countdown to the first valid finish, excluding the finish wait. If nobody
finishes, it shows the match length. Team race results show the same time.
Each row uses the team-result pop animation, entering in order with a 0.35-second
stagger. Each row's **MessageScale** has an **MS_ScreenTextAnimationComponent**;
its **Delay Seconds** and entrance settings are editable in Layout Editor.
Races with fewer than three competitors show only the available places.

Combat hostility remains enabled. Bots hold fire while seated. On foot, they
continue through the remaining navigation destinations using native movement
and fire at will, including destinations marked Direct. The native waypoint
queue advances on arrival and allows combat to interrupt movement. Boarding
again restores hold fire and driving from the vehicle's course position. MotorPool's
[vehicle automation](https://github.com/ShelbyJenkins/milslop/blob/a411f6e516c8d91df876911c34ff46839e10b490/enfusion_addons/MotorPool/docs/systems/vehicle-automation/README.md)
prepares drivers. Ground race vehicles need MotorPool
[vehicle navigation](https://github.com/ShelbyJenkins/milslop/blob/a411f6e516c8d91df876911c34ff46839e10b490/enfusion_addons/MotorPool/docs/systems/vehicle-navigation/README.md);
the race fails without it. Ground bots execute manually placed AI navigation markers in course order.
Place `MS_RaceNavigationGroup.et` beneath the track, then put
`MS_RaceNavigation.et` inside that group.
Drag each marker to snap it onto the course. A marker's
**Navigation** type controls the incoming leg: **Native** leaves steering,
and obstacle avoidance to the engine. **Native Cruise Speed Kmh** sets the
incoming vehicle's cruise target (default 100 km/h). **Direct** takes over steering and
throttle to follow the race track to the marker. The author must ensure the course
is passable; a bot stuck on a Direct leg backs off and retries, then
continues on foot. On each marker, **Direct Control** selects **Throttle** (the default,
**Direct Throttle Percent** = 100) or **Speed**, which holds **Direct Speed Kmh**.
Zero throttle coasts. The marker's speed also sets the steering look-ahead estimate
in throttle mode. These settings apply only to that incoming Direct leg; steering
still uses the vehicle's MotorPool **Look Ahead** and **Turn Radius** settings.

For a native marker at distance B, **Overlap** creates a fixed move target at
B + overlap and a transition at B - overlap, both sampled along the course.
At the transition between Native legs, the race moves the driver's active
waypoint to the next target. Select the marker or track to see **Move target**
and **Next order**. Leave enough course before and after each marker, and
keep transition points in increasing course order. Direct requests the next
Native move on approach and releases the controls at its marker. The native
driver may stop or reverse at a handoff. A final Direct order stops at its
marker. Place the final Native target beyond the finish.

Use as few markers as the route needs. Add native destinations where testing
shows the engine choosing the wrong route, or where a Direct leg must begin.
For a gap, place a native approach marker, a Direct marker at the far end,
then a native destination to resume normal driving. Direct controls the leg
**to** its marker: add intermediate Direct markers for speed or throttle
changes. Track bends need no extra Direct markers. Checkpoints need no matching
navigation markers, and neither type needs regular spacing along the course.

To test a stretch without driving the whole course, tick **Test Start** on a
marker before it. Racers that join the course before that marker continue from
it, at rest and facing along the course, with earlier checkpoints counted as
crossed. Tick one marker at most, and clear it when done.

Place markers by racing, working down the course in order. Race one bot from
a Test Start a marker or two before the next untested stretch. Where it gets
stuck, add one marker or change one, then race again from just before it. Race
the full field once a single bot finishes. A spot no marker fixes, such as a
turn tighter than the car can make, a gap narrower than it or a stairway, needs
a course or wall change instead.

[`Run-RaceNav.ps1`](../../../tools/RaceNav/Run-RaceNav.ps1) runs these races
on a copy of the world, on a dedicated server on a hidden desktop. It enables only the
matchup, sets its bot count, ticks Test Start in the copy, and stops when a car
stops progressing, every racer finishes or the race ends.
The [`racenav.py`](../../../tools/RaceNav/racenav.py) summary shows where a car
stopped, its order and nearby obstacles. Each `direct_to_native` event records
waypoint reuse, the car's pose and the native path at release. Wheeled vehicle
samples include brake input (1 is full). The tool also edits markers and maps obstacles.

Native driving uses the engine's navigation mesh. Place markers where its route
departs from the course. Direct follows the authored track from the car's current
progress; sharp turns can still swing wide, and slow legs can stall on kerbs.

Orders and track geometry are built once per race. Direct transitions copy the
remaining section with enough following track to steer through the marker. The
driver searches locally at 10 Hz; paths are rebuilt only when orders change.
A conscious driver in a drivable vehicle retries a stuck or unreachable Native
waypoint twice, waiting one second before each retry. A new destination or
2 m of forward progress restores both retries. After a third consecutive
failure the driver can continue on foot. Spawn areas with a connector first send bots
to their course connector. Enable **Direct Connection** on that connector if
vehicles can drive straight from the spawn area to it. The approach uses the
next Direct marker's throttle or speed. Other respawns and stand-ins resume
with the next order at their course progress. No navigation markers means no ground
AI orders; checkpoints never supply fallback orders. Navigation destinations
stay fixed even when a named scoring finish moves. Player takeover, death,
finish and match teardown release the race's navigation controls.
Holding fire stops
the moment between two waypoints from sending an unarmed vehicle's crew out to fight.
Race bots also skip the native side-step away from incoming vehicles, which
stalled the pack wherever vehicles closed on each other.
During staging, departed humans leave the readiness cohort. Their vehicles remain
owned by the match for normal cleanup, and later arrivals request starting pads.

A late joiner takes the available seated bot closest behind the last connected
human along the track, falling back to the closest available bot. With no human,
they take the leading bot. Other players' stand-ins remain reserved. An
incompatible beach outfit causes a driver replacement in the selected vehicle;
it never changes the bot selection. The bot races until native possession
succeeds, preserving its vehicle, paint, seat and progress. The driver takes
the player's identity and clothing color; their next vehicle is their color.
That bot returns only when a departure raises the bot target. Death, disconnect
or match retirement cancels an unfinished handoff.

With no free seated bot, the joiner inherits the last human's required and
recovery checkpoints. With no human, they use **Start Checkpoint**. The race
requests the nearest preceding pad group. Ground vehicles move to a checkpoint
without pads once the line is clear; aircraft keep the air pad's authored position.

Disconnecting preserves the driver, equipment, wounds, seat, color and progress
under AI control. Only the returning owner can reclaim it, including on foot
with a missing, wrecked or occupied vehicle. The stand-in resumes its navigation orders but cannot win. It respawns only while needed for the configured bot
target; otherwise it retires on death. Seating timeouts retry with a new vehicle
and preserve the reservation rather than counting as a death.

If a bot finishes while a requested takeover is still loading, its finish and
any winner credit remain under the bot's identity. The possession can still
complete and release the bot's group, but the player does not inherit that
completed result. A takeover completed before the finish races under the
player's identity as usual.

A competitor who dies gets a new vehicle under the same identity once the
matchup's **Respawn Seconds** have passed. **Bot Respawn Seconds** sets a separate
delay for bots and disconnected players' AI stand-ins; -1 inherits the player
delay, and zero allows immediate respawn. They request pads linked to the latest
checkpoint they crossed that has pads, or the starting pads before then.
The race distributes requests across that group; MotorPool decides whether
each pad can serve, reclaims eligible vehicles, and reports busy pads for
retry. MotorPool's **Inactivity Seconds** in Workbench defaults to 30 seconds
without movement with a running engine and a living seated driver; dead or
empty vehicles get the same grace period and then clear automatically. A vehicle
that has left its pad stays with the match and retains the pad's optional
**MotorPool / Cleanup / Vehicle Lifetime Seconds** for native garbage collection.
On death, standings progress and the HUD marker immediately return to the
selected respawn checkpoint, or the start, throughout the delay and any wait
for a free pad. Progress resumes at the selected pads, and the lines already
crossed still count toward finishing. A dead player follows the leading living
racer, human or bot, through Core's `MS_SpectatorComponent` until that racer
dies, or the finish camera while nobody else is racing,
until they take over the body the pad created with their new vehicle. A dead
bot is replaced by the pad's AI crew, which heads for the line after the
selected respawn checkpoint.

The finish camera needs no placement. It faces the checkpoint before the
finish, or the start on a course without checkpoints, and follows a finish
point that moves. The matchup's **Finish Camera Angle** defaults to -1: the
camera stands over the finish and aims at that checkpoint. From 10 to 90 it
instead looks down at the finish at that many degrees below the horizon; 90
looks straight down. Its **Height** is editable on
`MS_Runtime > MS_GameMode > MS_RaceFinishCamera`; the default is 60 metres.

Place `MS_RaceFinishSmoke.et` beneath a race matchup, individual or team, that
ends at a Finish checkpoint for the warm-up marker smoke and repeating mortar
flare where the finish line meets each arena wall. Both default to white and
last from race start until teardown. The matchup can override the smoke prefab
and flare color.

In Workbench, put starting MotorPool pads beneath an `MS_RaceRespawnPads.et`
group directly under the track. Place checkpoint pads beneath their
`MS_RaceCheckpoint.et` marker, directly or inside an optional organizing group.
The marker supplies the checkpoint number, including after renumbering, and
moving or rotating it carries its pads with it. The finish cannot own pads.
Give every pad a key unique within the matchup. Place fixed pads near their
checkpoint, aimed along the course with a clear route to the next line.
Race spawn areas create a child course connector automatically. Delete it on a
starting grid to have AI drivers follow course orders immediately. Checkpoint
spawn areas require a connector. Drag it along the track to choose where AI
drivers rejoin. Its line shows the
connection back to the area. Selecting the area, its outline, or its connector
also shows the course. The connector stays within the area's checkpoint leg.
Keep the area on safe spawning ground with a passable drive to its connector.
AI drivers resume course orders within fifteen metres of the connector, or
immediately if they spawn past it where the area's outline covers the course.
Checkpoints without pads keep the previous respawn location. Taking over a bot
or reconnecting to a stand-in keeps that competitor's crossed checkpoints.
See [timing and respawn validation](validation.md) for the hosted checks.

From spawn, progress is each racer's horizontal distance along
the track to the nearest point within their current checkpoint leg. The whole
leg is searched so native detours and wide spawn areas cannot leave progress
stuck on an earlier section.
Respawning resets that physical leg while preserving checkpoints already earned.
The race publishes every competitor's
progress, place (finish order, then furthest along) and lines crossed, and the
progress at each checkpoint, to Core's `MS_StandingsLineComponent` on the game mode. While
the race is live, it uses the shared match clock without changing its appearance.
The viewer's place, such as 3/8, sits to its left, and an unboxed line below it
runs from the start on the left to the finish on the right,
marked at each checkpoint. An arrow shows the leader. A diamond shows the
viewer, or the runner-up while the viewer leads, and stays drawn
over the arrow as it catches up. Both use their competitor's identity
color. The viewer's progress fill takes their color at the arrow's translucency.
The diamond's vertical points and checkpoint
marks share the same progress axis inside the leader's arrow. The leader's arrow
and the rail's finish arrow share the diamond's 45-degree front edges and a flat
back. Until a winner is decided,
the moving arrow stays at least one screen pixel short of the finish silhouette.
The winner's arrow covers it exactly, and the final standings remain visible
through the end-of-round phase.
Checkpoint tips protrude from behind the bar: dark grey before crossing and
light grey after, with no line showing through the bar.
Bots use the colors their round gave them.

The rank and rail are authored in `UI/layouts/MS_MatchHUD.layout` beside the
shared timer; the rail is 280 design units wide and carries no labels or key.

The [Everon individual-mode composition](../../../../MilSlopEveron/docs/IndividualModes/README.md)
owns the airport pads, eight-bot fixture, warm-up area, and rotation test.

## Finish points

Set **Race / Finish / Finish Point** to an `MS_RaceFinishPoint.et` name,
or leave it blank for the placed finish marker. After every required
checkpoint, a living racer finishes within the point's **Radius**. Parent it to
a vehicle to move the final leg and rescale HUD progress with that target.

**Enter Pilot Seat** instead requires boarding the parent vehicle's pilot seat.
Distance uses the seat's first entry point; landing, exiting or standing there
does not finish. Control handoff belongs to the vehicle's own tools.

Unfinished racers rank by completed checkpoints (capped at the respawn checkpoint
while dead), then living racers ahead of those awaiting respawn. On the final
leg, three-dimensional distance to the point breaks ties, including walking
after exiting. At timeout the leading living
eligible racer wins. Stand-ins cannot win; exact ties retain roster order.
The first finish locks the result and starts the configured finish wait.

Markers with **Type / Recovery** have respawn pads but no HUD marks and never
gate the finish. Number them after all required checkpoints. After the required
course, crossing one unlocks it only when the finish is **Recovery Setback**
metres ahead. Set that distance on the track. Progress still measures distance
to the live finish.

## Moving deck finish

Set **Race / Finish / Finish Point** on the matchup to the entity name of
an `MS_RaceDeckFinish.et` instance parented to the ship. Its local transform
and half-extents define the finish volume. The ship keeps its own movement
controller; the race reads its current pose and velocity.
MotorPool's `MP_VehiclePlatform` supplies wheel contact, relative stop speed
and on-foot support checks; the race owns the volume, settling time and result.

The final track point follows this volume. The course through the last ordinary
checkpoint stays fixed; only the final checkpoint-to-finish leg changes length.
The standings HUD receives recalculated racer positions and checkpoint marks
against that live total. On the final leg, progress uses remaining horizontal
distance to the finish, so overshooting the ship does not create extra progress.

After every checkpoint, the assigned vehicle must stop inside the volume with
at least two wheels touching that ship. **Maximum Stop Speed** is relative to
the deck at the vehicle's position, including ship rotation. After **Settle
Seconds**, the living racer must get out and stand on that deck inside the
volume while the vehicle remains stopped there. Flying across the endpoint
does not finish. The HUD remains short of full progress until a winning finish.
If the time limit expires without a deck finisher, nobody wins and the results
show only the match length. The ordinary line-crossing race retains its
progress-based timeout result.

Use the [Cessna race demonstration](../../../../MilSlopEveron/addon/Worlds/Testing/MS_CessnaRace/README.md)
to observe a scripted approach, deck-relative stopping, dismount detection and
the shared HUD following a moving Adelaide. MotorPool owns aircraft flight
control; the Core finish rule uses native vehicle contact and deck geometry.

Everon supplies `MS_RaceWaterNavigation.et` for water move orders. Place it in
the track's navigation group. Its child **Sequence** reuses CBM's navigation,
waypoint and event authoring tools; select **Direct** or **CBM** there. Place
the sequence start at the preceding order and its last waypoint at the water
order marker. The race cancels each execution on order changes, takeover and
respawn; water spawn connectors use CBM direct steering to rejoin the course.
