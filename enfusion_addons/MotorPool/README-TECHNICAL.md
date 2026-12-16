# MotorPool

MotorPool supplies vehicle spawning and automation. Its VoroDeploy pads
spawn a vehicle whenever the game mode asks for one, remove a vehicle left on
them by AFK players when the pad is needed, and clear wrecks off them.
After departure, an age-gated cap removes excess wrecks and abandoned vehicles
farthest from humans first, alongside native cleanup.
Airplane pads support ordinary ground startup, a running parked
aircraft with a breakable parking restraint, and an airborne start at an
authored position and angle. Water pads spawn compatible
boats and amphibious vehicles at the water surface. Spawn areas find
fresh positions inside an editable outline, with an approximate capacity
preview in Workbench and queued overflow when space is occupied.
Respawning ground and water pads keep an uncrewed vehicle available, using
one prefab or a random list, and replace it after vacancy, wrecking or abandonment.
Remaining work is in the [project](docs/PROJECT.md).

Anti-camping is deferred: damaging players and vehicles that block a pad, the
exit corridor and buffer around it, and spawn protection. Its design is kept in
[pad enforcement](docs/systems/pad-enforcement/README.md); nothing at runtime
uses it.

## Ownership

[VoroDeploy](../VoroDeploy/README.md) owns pad transforms and facing, team
access, request admission, queues and retries, and the ground checks it makes
for a standing actor. MotorPool is the materializer VoroDeploy calls once a pad
passes: it checks the box of the pad's vehicle slot, creates the vehicle, seats
its occupants and starts its engine only when the caller requests it. For outlined areas, MotorPool supplies
vehicle layouts to VoroDeploy's validation, batch transaction and retry queue.
Each pad or area selects its vehicle prefab and clearance-slot prefab. Choose
a slot box large enough for the vehicle; catalogue membership is not required.
**Vehicle Prefabs** optionally chooses a random vehicle for each request,
including individual requests in an area; every entry must fit its slot.
The consuming mode decides when a pad needs a vehicle and for which team, and
takes each new vehicle into its own ownership so it can remove it when its
match ends; Mil Slop does that through Core's
match ownership.

MotorPool depends on Arma Reforger, [VoroDeploy](../VoroDeploy/README.md),
[Propeller Flight Core](https://reforger.armaplatform.com/workshop/69A8A34027DA65C5), and
[Physics Moorings](../PhysicsMoorings/README.md).
Everon depends on the [Armed Cessna](../ArmedCessna/README.md) add-on and owns
the Cessna's adapter, race, CBM deck integration and the worlds that exercise
MotorPool with it.

### Driver view

MotorPool leaves vehicle rendering to the engine at every frame rate.
Drawing the car at its physics pose can repeat frames between physics steps.
Shootin' Seats updates rider mounts on vehicle movement and each frame.

These owner correction counts predate removal of the custom view. Each pair
covers two 15 s drives in run order on the same Everon road at about 36 mph
and 90 FPS, without boost or forced displacements.

| Source car | Source alone | Same car with Everon's add-ons | Race variant with add-ons |
| --- | --- | --- | --- |
| Vanilla S105 | 2 / 4 | 4 / 2 | Sirocco 3 / 4 |
| White Workshop Kozan | 1 / 3 | 2 / 2 | Touge 2 / 3 |

Both variants stayed within the ranges of their source cars. The pairs
differed without showing a clear gameplay regression. Two vanilla S105 runs
diverged before the first pedal input. The server sometimes held an input
one step longer on both stock and tuned cars. Compare input timing on both
peers before attributing a hitch to vehicle tuning.

## Documentation

- [Project](docs/PROJECT.md) lists the remaining v1 work and what is deferred.
- [Pad spawning](docs/systems/pad-spawning/README.md) is the v1 design and
  authoring guide; its [validation](docs/systems/pad-spawning/validation.md)
  holds the v1 checks.
- [Pad enforcement](docs/systems/pad-enforcement/README.md) is the deferred
  anti-camping design.
- [Vehicle automation](docs/systems/vehicle-automation/README.md): native AI
  driving and pilot lifecycle, including boarding, progress and human takeover.
- [Vehicle sequences](docs/systems/vehicle-sequence/README.md): timed movement,
  routes and generic events, with add-on event sources sharing their clock.
- [Vehicle navigation](docs/systems/vehicle-navigation/README.md): authored
  land/water routes for native and amphibious vehicles, with a CBM adapter.
- [Aircraft automation](docs/systems/aircraft-automation/README.md): routes,
  terrain following, takeoff, landing and support for other flight mods.
- [Vehicle gunfire](docs/systems/vehicle-gunfire/README.md): fixed-weapon bursts.
- [Platform helpers](docs/systems/vehicle-platforms/README.md): contact and
  relative-motion checks for vehicles and characters.
- [Test content](TestContent/README.md): vehicle pads and spawn areas.

## Release gate

The [respawning-pad scene](TestContent/Worlds/Testing/MP_RespawningVehiclePad/README.md)
has a hosted runner. The remaining checks in [pad spawning validation](docs/systems/pad-spawning/validation.md)
are manual.

## Workshop listing

| Workbench field | Draft value |
| --- | --- |
| Project name | Motor Pool |
| Summary | Vehicle pads and AI drivers for game modes. Pads spawn crewed, running cars, boats and airplanes on request, clear abandoned vehicles and wrecks, and lay out race grids. Ground and water pads can also restock uncrewed vehicles automatically. AI pilots drive routes over land and water and fly aircraft. Requires VoroDeploy, Physics Moorings and Propeller Flight Core. |
| Description | [Workshop description](README.md) |
| Category | Miscellaneous |
| Tags | vehicle vehicles spawn ai driving aircraft boats framework modding gamemode |
| Visibility | Unlisted |
| Version | 1.0.0 |
| License | Custom: Community Code License ([license.txt](addon/license.txt)) |
| Change notes | Initial release with vehicle pads, spawn areas, respawning stock and vehicle automation. |
