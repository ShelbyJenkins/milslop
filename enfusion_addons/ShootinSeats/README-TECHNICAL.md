# Shootin' Seats

Shooting seats attach riders to the vehicle outside native compartments.

## Setting up a vehicle

### In Shootin' Seats

For stock and third-party vehicles that inherit
[`Vehicle_Base.et`](addon/Prefabs/Vehicles/Core/Vehicle_Base.et), edit its
**Vehicle Profiles**. Enter the prefab GUID from the target's `.et.meta`
as 16 hex digits. Use exact compartment names on `STS_NamedSeat` or
`STS_WindowSeat`. The nearest matching prefab supplies the entire profile.
Neither add-on needs to depend on the other.

- Kozan GT 3000 (`C74C55E166BB7890`) selects only the front passenger and
  maps the adjacent `window_rf` pane.
- Suburban 1989 (`83C6E39531F90A14`) supplies all three passenger seats to
  both the standard and armored models through prefab inheritance.
- The 4x4 Pickup Truck variants and Everon copies have separate prefab GUIDs.
  Each entry inherits either the [cargo](addon/Configs/ShootinSeats/STS_PickupCargo.conf)
  layout for the front passenger or the [transport](addon/Configs/ShootinSeats/STS_PickupTransport.conf)
  layout that also includes both bed seats.

The pickup and Suburban rely on vehicle collision. Neither provides a separate
damageable pane for **Window Slot**.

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

See [supported seats](README.md). The S105 Sirocco inherits the S105 profile.
The canvas M151A2 uses the front-right and two outer rear seats. The M997
uses the front passenger seat.

Use `STS_WindowSeat` when the cab can obstruct a raised item, including
an open vehicle with a windshield. Set **Window Slot** to the adjacent
pane, such as `Canvas/Window_RF`, or leave it empty for seats without one.

A compartment seat defaults to its passenger point, native seated animation
and a 120° aim limit. With the weapon raised, the spine and head turn over
the seated hips before hand IK. Seats without a passenger animation use
the configured pose, defaulting to the S105 codriver.

## Riding

The server reserves seats. Each machine attaches riders to a local mount
so shots can hit the vehicle and its glass. The rider's machine handles
native compartment actions. AI stays in compartments.

- Entry uses the vehicle's door and boarding animation. The server checks
  compartment occupancy or, for a take-seat action, range and lock. Occupied
  seats hide their prompts. Riders can switch to unlocked seats in the
  same compartment section.
- Get out uses the normal exit. Jump out uses the compartment's jump action
  when available or the exit point on a seat without a compartment.
- The door key toggles the main door. Handles operate the selected door.
- Rifles, machine guns, sniper rifles and pistols are allowed. Stance, jump,
  roll, lean, bipod, item placement and emotes are blocked. Vehicle add-ons
  can use the movement keys.
- From inside, ordinary glass breaks in at most three melee hits per pane.
  Quarter windows break separately. Armored glass and hits from outside
  keep stock damage. A broken pane allows the weapon through. Small turns
  catch at the frame for up to 180 ms. Wider turns release immediately.
- Riders receive occupant damage. They detach on destruction, sustained
  roll or pitch past 120°, crashes over the seat threshold, death, loss of
  consciousness, swimming or transfer to AI.

## Script

- `STS_VehicleComponent.Find(vehicle)` returns the component. Its `GetSeats()`
  returns `array<ref STS_Seat>`. `FindSeatOf(character)` reads the server's
  record. `ReleaseRider(character)` runs on the server.
- `STS_VehicleComponent.GetSeatOf(character)` and `STS_Seat.GetRider()`
  read local attachments.
- `SCR_CharacterControllerComponent.STS_GetOff()` requests a jump out on the rider's machine.
- Mark `STS_Seat` subclasses with `[BaseContainerProps()]` for Workbench.

The player animation graph in `addon/anims/workspaces/player` uses the
compartment owner's passenger graph, animation instance and start node.
`STS_SelectedSeat` supplies the compartment's native `SeatType` when that
graph evaluates. An add-on that re-points the same base-game Locomotion
nodes cannot load beside it.

## Manual test

Run `Open-World-STS_VanillaShootingSeats.cmd` and press Play for a
16-vehicle lineup with sound. The trucks, open M151A2 and UH-1H
use test-only seats.

## Release checks

Run `Open-World-STS_NeutralSeat.cmd` without Catalina and press Play.
The test boards 81 seats across the 16 layouts and their stock counterparts.
Test graphs fix random passenger idles for both sides of the comparison.

- `STS_PROFILES PASS` checks inheritance, overrides, seat counts, compartment
  bindings and the expected pane paths.
- `STS_WINDOW` checks clearance, pose, glass damage, firing and sight recovery.
  Cases include the V2101 cross-cabin view, van and UAZ turns, and both
  UH-1H sliding doors across eight seats.
- `STS_NEUTRAL PASS` checks boarding and compares camera and body position
  with stock. It checks hands only when holstered.

[Mil Slop listen tests](../MilSlopEveron/TestContent/README.md) cover seat
transfers, doors, exits, adjacent panes and armored glass.

On a dedicated server with two clients, verify both seat types while parked
and moving. Check late joins, simultaneous requests for one seat, disconnect
and re-entry, immediate exits, and destruction with both seats occupied.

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
