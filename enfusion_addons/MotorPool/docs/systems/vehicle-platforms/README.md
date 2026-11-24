# Vehicle platforms

`MP_VehiclePlatform` provides native vehicle and character support checks.
Pass a surface or its child marker; its root defines the physical platform.

- `VelocityAt(surface, position)`: point velocity including rotation, or zero
  without physics.
- `RelativeVelocity(vehicle, surface)`: vehicle velocity minus platform
  velocity at the vehicle origin.
- `FindWheelSurface(vehicle)`: first wheel-contact entity's root.
  Terrain without an entity needs an authored runway marker.
- `HasWheelContact(vehicle, surface, minimumContacts = 2, anySurface = false)`:
  counts contacts with that root. Explicit `anySurface` permits terrain contact.
- `IsStopped(vehicle, surface, maximumSpeed, minimumContacts = 2, anySurface = false)`:
  requires a living vehicle, wheel contact and relative speed below the limit.
- `IsOnFoot(character, surface)`: living character outside a compartment,
  with a downward trace hitting the platform.

Landing uses two wheel contacts; takeoff uses one. Mil Slop's deck finish adds
its volume and settling duration. CBM owns deck carrying and exit transitions.
