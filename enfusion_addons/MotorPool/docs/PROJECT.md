# MotorPool Project

## Version 1

[Pad spawning](systems/pad-spawning/README.md) owns the v1 design. A pad serves
a crewed, running wheeled vehicle through VoroDeploy, retries while its
clearance box is blocked and lets go of the vehicle once it has left the box.
It clears dead or empty vehicles after the configured inactivity timeout,
reclaims occupied AFK vehicles when requested, and is cleared by `StartRound`.

## Dependency maintenance

Check [Propeller Flight Core](https://reforger.armaplatform.com/workshop/69A8A34027DA65C5)
weekly for a release fixing the removed `GetGamepadControlAircraft` call in 1.0.18.
Retire MotorPool's `PFC_PilotUtil.c` and `PFC_FreeLookController.c` overrides once
`MotorPoolTestContent` and `ArmaArcadeEveron` compile against the updated dependency
without them. Remove this reminder when resolved.

## Deferred

- Large ships, including Adelaide: their deck occupants and carried vehicles
  need a different inactivity and cleanup policy.
- [Pad enforcement](systems/pad-enforcement/README.md): damaging and removing
  players, vehicles and objects that block a pad, and spawn protection.
- Helicopter checks: that a pad's aircraft reaches rotor speed with the
  [air startup](systems/pad-spawning/README.md#helicopter-startup) method and stays
  on its pad until a player flies it. An AI-crewed UH1H leaves its pad and
  climbs away within seconds of reaching rotor speed, even without a waypoint;
  Roadblock Runners held aircraft in place while a player left the controls
  untouched.
- Vehicle spawning in VoroDeploy zones.
- Batching several pad vehicles into one transaction; each pad request stays
  its own.
