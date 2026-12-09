# Cessna airplane pads

`MS_AirplanePads` exercises ground, parked and airborne starts on the base-game
MP test terrain. Its `MS_CessnaPad_*` presets select the armed Mil Slop Cessna and
MotorPool's aircraft clearance slot. The [world manifest](../../../../../tools/world-addons/MilSlopEveron.json)
loads MotorPool's test project for the pad harness.

`Run-MS_AirplanePads.cmd` opens one listen host and an initial client. The
controls beside the spawn point let either player request a ground, parked or
airborne start through the same pad API, without changing the world or restarting.
Leave **Seat Players** off: the requesting player is seated before release.
**Crew Size** is zero and automatic pilots are disabled. **Vehicle Color**
repaints each Cessna's red livery and its rudder's anti-collision light; zero
alpha keeps the original colors.

The ground pad is on the left, parked pad in the middle, and air pad at 150 m
with authored pitch/heading, 50 m/s speed and 75% throttle. Edit **Parking Hold**,
**Air Throttle** and **Air Speed** on the pads. The air pad's full transform
sets launch pose; it does not enable autonomous flight.

Use the [pad checks](https://github.com/ShelbyJenkins/milslop/blob/a411f6e516c8d91df876911c34ff46839e10b490/enfusion_addons/MotorPool/docs/systems/pad-spawning/validation.md#mp-pad-airplane-ground)
as separately recorded cases in this one session:

1. Request all three starts as the host, then as the connected pilot. Review
   startup, seating, parking release/re-arm, impact breakaway, clearance and
   control takeover on both peers. Clear an occupied slot before its next request.
2. Change pilots on the same aircraft and check retained throttle, RPM and
   parking state; entering must not reapply launch velocity.
3. Leave an aircraft in a changed state. The launcher's prompt opens a fresh
   late observer only when this review is ready. Inspect that client's state
   before it operates anything, then check late entry and ownership transfer.
4. Return players to foot, destroy/remove restrained aircraft, request
   replacements and use **Start next review round**. Check cleanup on all peers.

These remain attended cases, with individual durations unconfirmed. Requests
log `MP_AIRPLANE_REVIEW`; native handover and cleanup retain their existing logs.
A successful launcher exit does not mark the manual observations passed.
Workbench edits to authored transforms, speeds or clearances still require a
fresh run; those authoring variants are not covered by the default scenario.
