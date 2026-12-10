# Shootin' Seats

A rider sits attached to the vehicle, outside its compartments, so personal
weapons work. Only a vehicle that carries the component has seats, and only
the seats set up on it.

## Setting up a vehicle

- Add the **Shootin' Seats** component (`STS_VehicleComponent`) to the vehicle
  prefab. An inheriting prefab turns the seats off by unchecking the
  component's Enabled.
- **Seat on a compartment:** fill the compartment's Shootin' Seat object. Its
  get-in and switch-seat prompts then put a player on the seat.
- **Seat with no compartment:** add a take-seat action (`STS_TakeSeatAction`)
  to the vehicle's own Actions Manager and fill its seat. A player standing
  on a boat deck cannot take one.

Every seat field works left empty: the seat sits at the compartment's
passenger point in the codriver pose with a 120 degree aim limit.

AI stays in the compartment. While a seat has a rider its compartment is
closed and its prompts are hidden.

## Riding

The server records who sits where on the component, and every machine
attaches a recorded rider as a child of the vehicle. Compartment calls are
made on the rider's own machine, the only one the engine takes them from.

- Jump out gets off. A compartment's seat boards the compartment and performs
  its jump-out or get-out, so the vehicle's own exit applies. Any other seat
  puts the rider at its exit point.
- The vehicle's other get-in prompts work from a seat as switch seat.
- Rifles, machine guns, sniper rifles and pistols only. Stance changes, jump,
  roll, lean, bipod, melee, item placement and emotes are blocked. Movement
  keys do nothing to the rider, so a vehicle add-on can read them.
- A rider comes off when the vehicle is destroyed or stays rolled or pitched
  past 120 degrees, when they die, pass out or swim, and in a crash over the
  seat's crash eject damage.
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

The player animation graph patch in `addon/anims/workspaces/player` adds the
`STS_Pose` and `STS_FootPoints` variables. An add-on that re-points the same
base-game Locomotion nodes cannot load beside it.

## Release checks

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
