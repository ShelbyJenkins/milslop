# Cessna deck exercise

`MS_CessnaDeck` starts a seated pilot on Adelaide's clear port-side runway.
The helper starts the engine and holds the parking brake until the ship is
underway. After the countdown, release the parking brake for manual takeoff.

- **F8** toggles the port-side chase camera and cockpit view.
- **F9** sets up another manual approach behind the moving ship at about
  53 knots, with landing flaps selected and the parking brake released.
  The aircraft keeps its damage and needs a working engine.
- **Landing** starts the exercise on approach. **Scripted Takeoff** flies the
  departure until the aircraft clears the bow and climbs 40 m. Pitch, roll,
  rudder, wheel brake or throttle reduction returns control to the pilot.

Edit the approach, countdown and camera on `MS_CessnaDeckTest` in Workbench.
Edit ship speed and acceleration on `MS_Adelaide`, water conditions on
`MS_CessnaDeckSea`, and time and weather on `MS_CessnaDeckGameMode`.
Defaults are a calm sea, clear sky and noon.

The local multiplayer run starts a dedicated server and a connected pilot.
`MS_CESSNA_DECK` records aircraft motion and flight stages on both peers.
For landing checks, observe first wheel contact, braking to a stop and travel
with the deck. For impact checks, verify that a hard or nose-first touchdown
cannot put the fuselage through the deck.
