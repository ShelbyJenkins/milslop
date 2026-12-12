# Shootin' Seats

A rider sits attached to the vehicle, outside its compartments, so personal
weapons work. Each shooting seat must be explicitly selected.

## Setting up a vehicle

- Vehicles inheriting `Vehicle_Base.et` already carry **Shootin' Seats**
  (`STS_VehicleComponent`). Other vehicle roots need the component. Uncheck
  **Enabled** on a prefab to turn off all its shooting seats.
- **Seat on a compartment:** fill the compartment's Shootin' Seat object. Its
  get-in and switch-seat prompts then put a player on the seat.
- **Seat with no compartment:** add a take-seat action (`STS_TakeSeatAction`)
  to the vehicle's own Actions Manager and fill its seat. A player standing
  on a boat deck cannot take one.

To support a stock or add-on vehicle, edit **Vehicle Profiles** on the component
in Shootin' Seats' `Vehicle_Base.et`. Enter the vehicle prefab GUID and the
names and settings of its eligible compartments. Variants inherit the closest
matching profile. A compartment's own Shootin' Seat takes precedence. The
'79 Catalina profile enables `BowPort`, `BowStarboard` and `BowFront` whenever
both add-ons are loaded.

The stock S105, T601 and V2101 profiles enable the front-right and both rear
passengers. Each seat names its adjacent breakable side pane in **Window Slot**.
The Mil Slop S105 Sirocco (Race) inherits the S105 profile. The official Rally
cars have one passenger compartment beside the driver.

Stock profiles cover the front passenger on military and civilian open
UAZ-469s, and all three cab passengers on the open M998, including MERDC.
The canvas-roof M151A2, covered UAZ-469, short- and long-canvas M998, and
M1025 hardtop enable the front passenger and both outer rear passengers.
The M997 ambulance enables only its front passenger. The seats in its windowless
medical compartment use vanilla behavior. All enabled seats use native weapon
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

- `STS_VehicleComponent.Find(vehicle)`, `GetSeats()`, `FindSeatOf(character)`
  (the server's record) and `ReleaseRider(character)` (server).
- `STS_VehicleComponent.GetSeatOf(character)` and `STS_Seat.GetRider()`: who
  is attached on this machine.
- `SCR_CharacterControllerComponent.STS_GetOff()`: gets off as jump out does,
  on the rider's own machine.
- Subclass `STS_Seat` to carry a vehicle's own seat settings.

The player animation graph in `addon/anims/workspaces/player` uses the
compartment owner's passenger graph, animation instance and start node.
`STS_SelectedSeat` supplies the compartment's native `SeatType` when that
graph evaluates. An add-on that re-points the same base-game Locomotion
nodes cannot load beside it.

## Release checks

Open `Open-World-STS_NeutralSeat.cmd` and press Play. The test compares the
open UAZ front passenger and all three covered UAZ shooting seats with their
stock counterparts. Both rear benches use the same stock idle clip in this
test world because the UAZ normally picks one at random. With the rifle in
hand, it compares the hips, legs, torso lean and centered first-person camera.
Holstering the rifle also checks the chest, head and hands. The console
reports each difference under `STS_NEUTRAL`. Negative forward lean and
negative camera Z mean farther back than stock.

Host a vehicle with a compartment seat and one with a take-seat action, with
a second client. On both peers: board from the ground, from a compartment and
from another seat; fire; turn to the aim limit; get off parked and moving; and
join late with a rider already seated.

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
