# MotorPool Project

## Deferred

- Large ships, including Adelaide: their deck occupants and carried vehicles
  need a different inactivity and cleanup policy.
- [Pad enforcement](systems/pad-enforcement/README.md): damaging and removing
  players, vehicles and objects that block a pad, and spawn protection.
- Helicopter checks: that a pad's aircraft reaches rotor speed with the
  [air startup](systems/pad-spawning/README.md#helicopter-startup) method and stays
  on its pad until a player flies it. An AI-crewed UH1H leaves its pad and
  climbs away within seconds of reaching rotor speed, even without a waypoint.
- Vehicle spawning in VoroDeploy zones.
- Batching several pad vehicles into one transaction; each pad request stays
  its own.
