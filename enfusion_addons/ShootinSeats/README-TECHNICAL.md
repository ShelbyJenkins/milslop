# Shootin' Seats

A rider sits attached to the vehicle, outside its compartments, so personal
weapons work. Each shooting seat must be explicitly selected.

## Setting up a vehicle

### In Shootin' Seats

For stock and third-party vehicles that inherit
[`Vehicle_Base.et`](addon/Prefabs/Vehicles/Core/Vehicle_Base.et), edit its
**Vehicle Profiles**. Enter the prefab GUID from the target's `.et.meta`
as 16 hex digits. Use exact compartment names on `STS_NamedSeat` or
`STS_WindowSeat`. The nearest matching prefab supplies the entire profile.
Neither add-on needs to depend on the other.

### In your own add-on

Declare Shootin' Seats (`7692E14D31484DA5`) as a dependency. Add
`STS_VehicleComponent` if the vehicle doesn't inherit it from `Vehicle_Base.et`.
Uncheck **Enabled** to disable all shooting seats on a vehicle.

- On a compartment, set `STS_Seat` under **Shootin' Seats**. It overrides
  the profile for that compartment only.
- Without a compartment, set the seat on an `STS_TakeSeatAction` in the
  vehicle's Actions Manager. Players standing on a deck cannot use it.

## Vehicles and seat settings

The '79 Catalina profile (`ADE1A1DE00000200`) enables `BowPort`,
`BowStarboard` and `BowFront`.

The stock S105, T601 and V2101 profiles enable the front-right and both rear
passengers. Each seat names its adjacent breakable side pane in **Window Slot**.
The Mil Slop S105 Sirocco (Race) inherits the S105 profile. The official Rally
cars have one passenger compartment beside the driver.

Stock profiles cover the front passenger on military and civilian open
UAZ-469s, and all three cab passengers on the open M998, including MERDC.
The canvas-roof M151A2, covered UAZ-469, short- and long-canvas M998, and
M1025 hardtop enable the front passenger and both outer rear passengers.
The M997 ambulance enables only its front passenger. The seats in its windowless
medical compartment use vanilla behavior. Stock profiles enable native weapon
obstruction. The enclosed cabs map each seat to its adjacent breakable door
window. For a window on a removable door or roof, **Window Slot** takes a
slash-separated path from the vehicle, such as `Canvas/Window_RF`.

With the seat fields left empty, the rider uses the compartment's passenger
point and seated animation, with a 120 degree aim limit. With a rifle in
hand, the centered view follows the passenger's seated torso and head while
the weapon animation controls the arms. A seat without a passenger
animation uses its configured pose, which defaults to the S105 codriver.

AI stays in the compartment. While a seat has a rider its compartment is
closed and its prompts are hidden.

## Riding

The server records who sits where on the component. Each machine attaches
riders to a local mount that follows the vehicle so their shots can hit its
body and glass. The engine handles compartment calls on the rider's own machine.

- Get out uses the compartment's normal exit and door animation. Jump out uses
  its jump-out action when available. On a seat without a compartment, Jump out
  puts the rider at its exit point.
- A seated rider can use the vehicle's interior switch-seat prompts or its
  get-in prompts to move to another seat in the same compartment section.
- In helicopter shooting seats, a blocked weapon can retract while the
  first-person camera stays on the cabin side of the airframe.
- The vehicle door key toggles the compartment's main door. Using a door
  handle opens or closes the selected door while the rider stays seated.
- Boarding a compartment from outside uses the vehicle's door and entry
  animation. The server accepts the shooting seat once the player occupies
  that compartment. Take-seat actions check interaction range and the vehicle
  lock. A seated player can switch within their compartment section while
  the target seat is unlocked.
- Rifles, machine guns, sniper rifles and pistols only. Stance changes, jump,
  roll, lean, bipod, item placement and emotes are blocked. Movement
  keys do nothing to the rider, so a vehicle add-on can read them.
- From a seat with a **Window Slot**, aim at the pane and use the normal melee
  control. Each pane takes its own damage, including the small quarter windows.
  The equipped weapon determines the damage and how far the strike reaches. If
  the rifle was pressed against the glass, it briefly lowers to clear the
  broken opening.
- A rider comes off when the vehicle is destroyed or stays rolled or pitched
  past 120 degrees, when they die, pass out, swim or return to AI control, and
  in a crash over the seat's crash eject damage.
- Damage the vehicle deals to its occupants also reaches the riders of its
  compartments' seats.

For two frames while the engine takes a rider from a seat into a compartment,
it draws the body offset by the seat's position in the vehicle.

## Script

- `STS_VehicleComponent.Find(vehicle)` returns the component. Its `GetSeats()`
  returns `array<ref STS_Seat>`. `FindSeatOf(character)` reads the server's
  record. `ReleaseRider(character)` runs on the server.
- `STS_VehicleComponent.GetSeatOf(character)` and `STS_Seat.GetRider()`: who
  is attached on this machine.
- `SCR_CharacterControllerComponent.STS_GetOff()`: gets off as jump out does,
  on the rider's own machine.
- Mark `STS_Seat` subclasses with `[BaseContainerProps()]` for Workbench.

The player animation graph in `addon/anims/workspaces/player` uses the
compartment owner's passenger graph, animation instance and start node.
`STS_SelectedSeat` supplies the compartment's native `SeatType` when that
graph evaluates. An add-on that re-points the same base-game Locomotion
nodes cannot load beside it.

## Manual test

Run `TestContent/tools/Open-World-STS_VanillaShootingSeats.cmd` and press Play
to spawn beside 16 vehicles. The vans, trucks, open M151A2, open UAZ rear seats
and UH-1H have trial seats specific to the test lineup.

## Release checks

Open `Open-World-STS_NeutralSeat.cmd` and press Play without Catalina.
`STS_PROFILES PASS` covers the UAZ and M151A2 layouts, prefab inheritance,
local seats, overrides, missing compartments and per-vehicle bindings.
The test compares the open UAZ front passenger and all three covered UAZ
shooting seats with their stock counterparts. Both rear benches use the same
stock idle clip because the UAZ normally picks one at random. With the rifle in
hand, it compares the hips, legs, torso lean and centered first-person camera.
Holstering the rifle also checks the chest, head and hands. The console
reports each difference under `STS_NEUTRAL`. Negative forward lean and
negative camera Z mean farther back than stock.

Test both compartment seats and take-seat actions with two clients. Check
entry, seat transfers, aim limits, firing and exits while parked and moving.
On a dedicated server, join with a rider already seated and confirm both
clients see the same rider and seat. Have both players request one free seat
together. Only one should get it. Disconnect that rider, confirm the seat
clears, then reconnect and take it again. Try exiting immediately after
boarding. Destroy a vehicle with both seat types occupied and check the
wreck's damage callbacks for errors.

## Workshop listing

| Workbench field | Draft value |
| --- | --- |
| Project name | Shootin' Seats |
| Summary | Vehicle seats where players use their own weapons, set up per vehicle and per seat in Workbench. |
| Description | [Workshop description](README.md) |
| Category | Miscellaneous |
| Tags | vehicles seats weapons workbench |
| Visibility | Unlisted |
| Version | 1.0.0 |
| License | Custom: Community Code License ([license.txt](addon/license.txt)) |
| Change notes | Initial release. |

Follow the shared publishing procedure (`docs/development/publishing.md`).
