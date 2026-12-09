# Closed wall vehicle lift

The closed-zone counterpart of the
[straight vehicle trial](../RV_StraightWallVehicleLiftExperiment/README.md).
Both run `RV_StraightWallVehicleLiftExperimentComponent` against the same
field settings, so their numbers compare directly.

A straight wall travels into a parked vehicle. A closed wall never moves, so
the vehicle supplies the whole closing speed: **Approach Speed** launches a
stock S105 at the east face from 40 m inside it. A driverless car brakes hard
once it is rolling, so the speed has to be well above the speed you want at
the wall; 45 m/s arrives at roughly 38.

Watch `RV_VEHICLE_LIFT` in the log. `impact` and `launch` report the gap at
contact against the authored Contact Lead Distance, `reference_return` reports
where the shove put the car down, and `damage` reports the hit zone. Rules are
on with vehicle impairment off, which soft contact requires.

Low approach speeds are not a failure: the car stalls inside the field under
its own brakes without ever reaching liftoff. Cancelled gravity does not
remove tyre and brake forces.

See [soft contact](../../../../docs/PRESENTATION.md#soft-contact).
