# Moving-wall native physics experiment

This world checks the existing production straight wall against real native
bodies, including production death on leaving the outer wall. It adds no
pushing or crushing simulation. The runner fails on
`RV_WALL_PHYSICS event=failed` and passes on the completion marker. Run it
again after changes to the collision driver.

The outer wall spans the world from heading anchors 220 m apart, uses the fixed
5 m thickness and moves 40 m at a fixed heading. The fixture fires the trigger,
and a duplicate trigger must be accepted without restarting; RainbowVeil owns
the following five-second delay. The wall authors 4.5 m/s, the native-collider
maximum, and uses its 50 ms interval and maximum 0.3 m step. The
floor is a small, flat base-game test terrain. Zone penalties and environment
are disabled; the outer-wall death rule stays enabled.

For a ramp check in Workbench, select `normal_Path` to show its labels.
Set its Start point's **Speed Metres Per Second** to `0` or `1` and **Transition** to
**Linear Ramp**. Add a `RV_StraightWallPoint.et` child at local Z `20`, with
speed `4.5` and **Hold Speed**. The wall reaches full speed halfway through
the 40 m route and holds it to Finish. The five-second trigger delay remains
on the path. Remove the intermediate point and restore Start to `4.5` with
Hold Speed for the constant maximum-speed check.

For a constant-speed approach, set Start to `1` with Hold Speed and add a
point at Z `10` with `1` and Linear Ramp. Keep the Z `20` point at `4.5`
with Hold Speed. The wall holds 1 m/s for 10 m, accelerates over the next
10 m, then holds 4.5 m/s to Finish. A zero-speed Hold segment must fail
pre-check.

Subjects occupy separate lanes: one rifleman and two S105 cars in the sweep. A
third S105 at Z=165 stays outside the sweep.

Run from the repository root in PowerShell:

```powershell
./milslop/enfusion_addons/RainbowVeil/tools/Invoke-RVValidation.ps1 -World RV_StraightWallPhysicsExperiment
```

The runner uses a fresh temporary profile outside the checkout and stops only
its own process. Native observations are in `console.log`; do not commit
captures or run outcomes. The run fails if movement starts before the
five-second delay, travel does not complete, or the pushed free car or rifleman
dies.

The runner always runs this world on the game client; its `-ServerExecutable`
applies only to the dedicated-server worlds. The fixture itself still runs on a
dedicated server when launched by hand. A headless run has no locally controlled
character and does not qualify player prediction or replication.

Add `-Seat driver` or `-Seat passenger` to seat the possessed rifleman in the
free S105. The run fails unless possession and seating last until death.
Headless runs reject this option.

When travel completes, native teleports move the free car and rifleman across
the stopped wall. Leaving the outer wall is lethal at any height and beyond the
authored anchors. The control car is placed 2000 m up across the extended plane
outside that endpoint and must also be destroyed. The run fails unless the
crossing car and the control are destroyed and, on graphical runs, the
controlled player is dead. Repeat with both seats to verify explicit occupant
death. The production `RV_WALL_DEATH` record, printed at `-logLevel debug`,
identifies each targeted kill.
These probes test the outer-wall death rule independently of the contact
solver's success at blocking ordinary motion.

At 12 seconds the fixture teleports the second swept car across the moving
wall, and the production crossing rule destroys it. This does not qualify
natural crushing. `wreck_pass` checks that the wreck's full world bounds clear
the trailing face and that it settles above the floor in any pose. Add
`-WreckLifecycle` to rebuild the curtain immediately after destruction,
exercising native pair exclusion replacement and cleanup. The rebuilt wall must
still pass the wreck. After the observation window, this option deletes the
wreck and clears runtime availability. `wreck_cleanup` requires the old wall
collision to be unavailable and native pair resources to be removed without
errors in either deletion order.

The outer centreline travels from Z=95 to Z=135 and subjects start at Z=105.
