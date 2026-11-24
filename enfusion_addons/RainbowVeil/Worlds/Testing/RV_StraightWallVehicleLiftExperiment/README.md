# Vehicle lift trial

Open `Open-World-RV_StraightWallVehicleLiftExperiment.cmd`. A native vehicle
settles on a generated runway before the wall approaches. The camera follows
it while the production field supplies lift, drift and the contact shove.

On the game mode, **Vehicle** selects the prefab, **Damage Enabled** permits
contact and crash damage, and **Approach Speed** supplies one initial velocity
toward the wall after settling. The project must contain the selected vehicle's
dependencies. Edit field settings on the zone and movement on its path and point components.
Restart Play for another vehicle; this observer does not repeat automatically.

## RV-LIFT-VEHICLE-01 — Lift and landing

Observe clearance, the single shove, rotation and landing. The field must not
maintain a target horizontal velocity. Its drift acceleration remains
active inside liftoff; native drag, brakes and contacts also affect movement.
`RV_VEHICLE_LIFT` reports velocity, clearance and health. `reference_return`
means the lowest bound reached its initial resting height; it does not establish
wheel contact or that bouncing has stopped. Repeat across masses and wall speeds.

## RV-LIFT-VEHICLE-02 — Native crash damage

Enable damage and set Approach Speed high enough to hit the wall during its
start delay. Compare health and destruction immediately before and after impact
in the observer's reports. The native crash calculation must add damage to the
fixed contact hit; sufficiently hard impacts can destroy the vehicle. Repeat
at lower approach speeds to inspect nonfatal impacts.

Use Everon's [Montique trial](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/MilSlopEveron/Worlds/Testing/MS_MontiqueLiftExperiment/README.md)
for hull clearance and water re-entry. See [soft contact](../../../docs/PRESENTATION.md#soft-contact)
for the shared field and shove rules.
