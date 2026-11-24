# Swimmer lift trial

Open `Open-World-RV_StraightWallWaterLiftExperiment.cmd` to possess an armed
rifleman in deep water. The observer waits for native swimming before starting
the wall. It shares the [player trial](../RV_StraightWallPlayerLiftExperiment/README.md)
and production contact path. Keep **Water Test** enabled and the wall offshore.
Edit field settings on the zone and movement on the path and its point components.

## RV-LIFT-WATER-01 — Lift and water re-entry

Observe lowest-bound clearance at impact, the shove and water re-entry. Lift
and shove must use the current water surface, rather than the submerged entry
height. Inspect `boundsClearance`, native `inWater` and velocity to determine
whether water drag is consuming the shove. Waves and buoyancy remain active.

Check retained inventory; native swimming normally stows the equipped weapon.
Repeat with movement input and the remote-owner procedure from the player trial.
**Damage Enabled** permits contact and boundary-death trials.

Reduced gravity can leave a returning body too shallow for native swimming to
resume. This is an accepted limitation; the field has no swim-recovery override.
Observe recovery after leaving the field without treating re-entry alone as
proof of restored swimming.
