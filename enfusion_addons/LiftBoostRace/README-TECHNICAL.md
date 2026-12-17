# Lift, Boost, Race

Reusable wheel lift, boost and jump components for wheeled vehicles. Includes the
S105 Sirocco and the M151A2 kart and depends only on Arma Reforger.

Launch the project and its test worlds from [tools](tools). The rally benchmark
and multiplayer test launchers live in [TestContent/tools](TestContent/tools).

## Wheel lift

Add `LBR_WheelLiftComponent` to a vehicle with a signals manager. **Wheel Lift**
adjusts wheel offsets, compression travel, and placed height.

`LBR_S105Test.et` shows the chassis graph and signal setup. Drive the top-level
suspension bones down by `LBR_WheelLift` in model space, and list them in
**Suspension Bones** for the editor preview. Use `LBR_PhysicsActive` to suspend
graph updates when the vehicle sleeps.

## Boost

Add `LBR_BoostComponent` to a car with wheeled simulation. For a charge bar, add
`Configs/UI/LBR_BoostInfo.conf` to the vehicle HUD's **Info Displays**.
Ground boost scales engine torque and power while the throttle and clutch
are engaged. **Boost Wheels** selects wheels for direction checks and slide
damping. An empty list checks all wheels and disables slide damping.

Hold left mouse to boost with the engine running. During boost with full
driving assistance, W selects forward and S selects reverse even while moving.
Without pedal input, boost follows travel direction or starts forward at rest.
Manual gears set direction directly. Held boost resumes at full charge.
Press again to use partial charge.

The driver predicts boost. The server matches presses, releases, direction
changes, run-out and recharge to buffered moves using the driver's physics
position, with a 100 ms deadline. The driver reports remaining charge.

For an amphibious car, use `LBR_AmphibiousBoostComponent`. In water its
**Water Acceleration** pushes the vehicle body in either direction.
**Water Forward Pitch** angles the forward push up or down. Water thrust
uses the same charge and forward boost curve.

## Jump

Add `LBR_JumpComponent` to a vehicle using the car input context. Left Ctrl
launches from ground or water and allows one follow-up before landing. Each
jump recharges separately. **Jump Height** limits the rise per press, measured from
the surface for water launches. Add `LBR_JumpContactComponent` to an attached
collision body to allow takeoff while resting on it.

## Drift benchmark

Depend on `LiftBoostRaceTestContent` for benchmark worlds. On the flat MP test
terrain, add one `LBR_DriftBenchComponent` and set **Car** to the entity name of
a placed boost car. Workbench Play and the shared [benchmark runner](tools/Run-Bench.ps1)
drive a donut and a 50 km/h grip turn with a local player. A valid scorecard
requires at least 50 FPS on average. See the [Kozan drift bench](../KozanGT3000Touge/TestContent/Worlds/Testing/MS_SportsCoupeDriftBench/README.md).

## Rally benchmark

`Run-LBR_RallyBench.cmd` drives the off-road test world's Sirocco with a local
player and prints what it measures, unscored: acceleration, top speed and
braking on a dirt straight, the same run on boost, a rough climb with its crest
jump, a grass bend and a level drop. To measure another boost car, place it in
the `LBR_RallyBench` world and set **Car** on `LBR_RallyBenchComponent`. In a
fresh checkout, open and close the world once with
`Open-World-LBR_RallyBench.cmd` to index the resources.

## S105 Sirocco

The Sirocco is a lifted gravel tune with scaled UAZ469 wheels.
Keep the stock open rear differential. With limited slip, the driver and
server disagree on wheel speeds over rough ground and the car pauses during
corrections. `Test-LBR_SiroccoSync.cmd` in `TestContent/tools` checks for these
pauses on a dedicated server with a connected driver.

`Test-LBR_ReverseBoost.cmd` runs the dedicated server on your SSH alias
`remote-test`. Point the alias at a Linux host with a player's ping, because a
server on this PC never corrects the car and clyde's LAN ping is far below a
player's. The driver holds S and boost with full
driving assistance: from a stop in first gear, again after a release, and from
21 mph forward. Each time the car must back up 15 m with at most one change
between forward and reverse gear.

`Test-LBR_BoostRegression.cmd` checks launches, turns, rocks and held boost
through recharge on clyde. The client measures large corrections per minute
while holding boost and for two seconds after release. Edit the legs and
limits on **BoostRegression** in `Open-World-LBR_BoostRegression.cmd`.

`LBR_PaintComponent.SetPaintColors` takes the body and stripe colors in linear RGB.
Edit suspension on each axle in `LBR_S105Sirocco.et`. Game Master lists a
randomized prefab for each version.

## M151A2 Kart

`LBR_M151Kart.et` is the topless M151A2 on S105 wheels. One player can right it.
Boost briefly lifts the front wheels on launch. The kart reaches about 32 mph
on level ground. Crash damage to occupants and the damage threshold for ejection
are both halved so the same impacts can eject them. **Paint Color** on
`LBR_PaintComponent` sets the body and detail colours. Game Master lists it as
M151A2 Kart.

Keep both unflip actions at 30 Hz during recovery. Using the mapped action
at 5 Hz ejected the driver after 1.1 s. At 30 Hz with the same force, one
player righted the kart in 0.5 s and the seated driver drove away.

## Test worlds

`Open-World-LBR_S105Test.cmd` opens the stock and lifted S105 comparison.
The [Sirocco boost test world](addon/Worlds/Testing/MS_S105SiroccoBoost/README.md) starts the
player in the Sirocco.

The off-road test uses Arland's terrain-only world. In a fresh checkout, open
and close it once with `Open-World-LBR_OffroadTest.cmd` to index the resources.
`Run-LBR_OffroadTest.cmd` starts you in the boost Sirocco with a stock UAZ-469
and the M151A2 kart parked to your left. The two poles on the ridge ahead mark a 170 m climb with
an 18 m rise. Continue over the crest for the descent.

## Release checks

Build the production project and its TestContent project. Run the rally
benchmark on the Sirocco and check its boost and non-boost measurements.
Run `Test-LBR_BoostRegression.cmd`.
In a hosted Game Master session, place both Sirocco entries and the kart, drive them
with a client connected, and verify charge, recharge, and the kart launch.

## Workshop listing

| Workbench field | Draft value |
| --- | --- |
| Project name | Lift Boost Race |
| Summary | Give wheeled vehicles adjustable lift and rechargeable boost, or drive the included S105 Sirocco. |
| Description | [Workshop description](README.md) |
| Preview Image | [lift-boost-sirocco.jpg](docs/art/workshop/lift-boost-sirocco.jpg) |
| Screenshots | [docs/art/workshop/screenshots/](docs/art/workshop/screenshots/) |
| Category | Vehicles |
| Tags | vehicles racing boost suspension sirocco |
| Visibility | Unlisted |
| Version | 1.0.1 |
| License | Custom: Community Code License ([license.txt](addon/license.txt)) |
| Change notes | Improved Sirocco boost timing and driving on uneven roads. Boost now follows the physics simulation, and righting an overturned kart is less likely to eject its driver. |
