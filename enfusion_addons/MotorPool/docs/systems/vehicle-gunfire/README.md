# Vehicle gunfire

`MP_VehicleGunfireComponent` bursts fixed weapons at the nearest enemy vehicle
in a forward cone, using native ammunition, damage and faction hostility.
It looks for a target at most once a second and can keep firing at it until
the next look, even if the vehicle has just left the cone.
It supplies no aiming, steering, ballistic lead or line-of-sight planning.

Author settings under **MotorPool / Automation** in Workbench:

- **Weapon Slot** names an attachment with a `TurretControllerComponent`;
  empty uses the vehicle's own. Weapons must point along local +Z.
- **Target Component** filters by component class; empty accepts any vehicle.
  An invalid class disables targeting and logs an error.
- **Require Target Pilot** requires a living pilot's faction. If disabled,
  an unpiloted vehicle can use its own faction.
- **Minimum Speed** and **Minimum Target Speed** are m/s; zero permits parked
  vehicles. **Range**, **Cone Half Angle**, **Burst Seconds** and **Pause Seconds**
  control acquisition and trigger timing.

On authority, call `SetBotPilot(driver)` with a conscious, seated AI pilot;
pass null to disable. The controller checks the pilot before each burst.
Seat exit, loss of consciousness, and player takeover release the trigger.
Pilots that lack these notifications are checked on each update.
Between bursts the controller sleeps until its next scan
or the end of the firing pause. Extend `IsEligibleTarget` for
additional target policy. `MP_VEHICLE_GUNFIRE` logs bursts.
The [Armed Cessna](../../../../ArmedCessna/README.md) add-on owns the Cessna's
weapon assets, and Everon its gunfire settings.
