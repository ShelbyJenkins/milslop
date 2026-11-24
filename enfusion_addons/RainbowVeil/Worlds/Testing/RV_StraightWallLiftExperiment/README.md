# Ball gravity and shove trial

Open `Open-World-RV_StraightWallLiftExperiment.cmd` to observe native spheres on
a raised runway. Ball masses are shown by color on the HUD. Lift and shove
remain independent of mass; the shared direction variation gives each ball
its own drift.

Edit the zone's **Settings > Curtain > Outer Curtain - Contact** for field
distances and strengths; edit its path and point components for movement. Keep Outer
Curtain Collision disabled: the fixture calls the shared formulas directly.
On the game mode, disable **Push Enabled** to observe continuous forces alone.
Also set **Drift Acceleration** to zero on the zone to isolate vertical gravity.
**Repeat** on the game mode restarts after all balls land. Player and vehicle
trials instead use the full production contact path.

Red marks the wall, yellow marks liftoff, blue marks field entry and green marks
the curtain's inner edge. The HUD reports signed closing speed, acceleration
and flight measurements. `RV_LIFT` and `RV_PUSH` messages record crossings,
impulses and landings. Observation flags do not change the gravity calculation.

Watch inward lift increase, outward lift remain nonnegative inside liftoff,
and ordinary gravity resume outside the field. A sphere overlapping the plane
remains in the field until its entire body passes behind it. With push enabled,
compare predicted and actual flight, clearance and landing gap. Native contacts
may change the result. See [soft contact](../../../docs/PRESENTATION.md#soft-contact).

This trial isolates the force model; it does not establish character control,
buoyancy, networking or full-match performance.
