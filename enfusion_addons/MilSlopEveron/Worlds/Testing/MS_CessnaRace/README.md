# Cessna race demonstration

`MS_CessnaRace` is the single local Workbench race demo on the small base-game
MP test terrain. Three armed bots fly about ten minutes through three 90-degree
turns and a 180-degree hairpin, change altitude, then attempt to land on the
moving Adelaide, brake and get out alive to finish. Failed legs respawn at the
last cleared air pad. This is a bot preview outside the multiplayer rotation.
MotorPool supplies [aircraft automation](https://github.com/ShelbyJenkins/milslop/blob/a411f6e516c8d91df876911c34ff46839e10b490/enfusion_addons/MotorPool/docs/systems/aircraft-automation/README.md).
This world owns the course, credit, retries, weapons, standings and deck finish.

Select `MS_CessnaRaceTest`. Its **MotorPool / Aircraft Route** component sets
off-course distance, bank limit, maximum height above terrain and progress
timeout; the hairpin needs the 1,000 m off-course distance.
Its **Cessna Race** component sets start-pad and gate-pad keys, respawn delay,
clock and landing settings, including a separate landing/exit timeout.
Bots fly a line from their pad through the remaining gates. Passing a gate's
point on that line credits it and selects its pad for retries. Completing the
route transfers the flight controller to the race's deck landing task.
Each bot's plane, tracers and standings mark share its color: blue, orange,
then green. The chase camera and HUD follow the first bot. Disable Chase Camera to use the
normal player/debug camera. `Open-World-MS_CessnaRace.cmd` opens the demo.

The air pads under `MS_CessnaRacePads` set the line's points and heights,
speed, and spawn/respawn pose. Their **MotorPool / Flight Altitude** settings
leave terrain following off, so bots fly the pads' heights, limited by the
route's height limit. Keep respawn poses above ground and within that limit,
and the line clear of obstacles and climbs beyond the plane's capability.

The armed Cessna's MotorPool gunfire component sets 500 m range, 15-degree cone
half-angle, quarter-second burst and 3.75-second pause. Guns use normal damage
and finite ammunition, stop for landing and never aim or steer toward a target.
The ship uses the existing MotorPool vehicle sequence at 70% ahead thrust in calm water.
Its inherited handling and physics supply the movement; select
`MS_AdelaideSequence` to edit the rule.

The last gate starts the landing attempt. `MS_AdelaideFinish`, parented to
the ship, supplies the moving target and Core's stop-and-exit checks. Both
brakes engage after wheel contact. A finish requires the assigned plane stopped
relative to that deck and the living pilot outside it, standing on the ship.
The approach remains experimental and can crash; the latest air pad permits a
retry. Successful bots stay on deck. The HUD rescales its final leg and marks
as the ship moves, and uses ordered legs through the overlapping hairpin.

In Play, observe gun bursts, altitude changes, every turn and ordered gate.
Destroy a plane after a checkpoint and observe the replacement resume there.
Follow the approach through contact, braking and CBM's deck-relative exit; a fly-through
must not finish. Compare the shared HUD with the moving finish. A completed
landing produces `MS_CESSNA_RACE event=finish` after the pilot exits on deck.
