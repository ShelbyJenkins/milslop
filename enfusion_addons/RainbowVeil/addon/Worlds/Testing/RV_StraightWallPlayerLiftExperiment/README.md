# Armed-player lift trial

Open `Open-World-RV_StraightWallPlayerLiftExperiment.cmd` to possess an armed
rifleman on native flat ground. The observer uses production wall forces and
normal player controls. Red marks contact, yellow marks liftoff and blue marks
field entry.

Edit the field under the zone's **Settings > Curtain > Outer Curtain - Contact**
and movement on the path and its point components. On the game mode, **Damage Enabled**
permits damage trials; leave it off to inspect controls. **Repeat** returns the
player and wall to their starts after a completed pass and a recovery interval.
See [soft contact](../../../../docs/PRESENTATION.md#soft-contact).

## RV-LIFT-PLAYER-01 — Lift, weapon retention and controls

Stand still for the first pass. Observe ground release, the single shove and
landing. Inspect the body and weapon with normal camera controls. After landing,
walk, jump and fire; the weapon must remain held and the field must not request
ragdoll. Repeat with movement input during approach and flight.

The HUD shows the phase and reset countdown. `RV_PLAYER_LIFT` reports height,
velocity, landing distance, inventory and control flags. Those flags are
diagnostics; exercise real inputs to verify control recovery.

## RV-LIFT-PLAYER-02 — Remote ownership

Enable **Wait For Remote Player**, host the world and connect another client
using the same saved project. The first remote player receives the rifleman.
Observe the pass on both peers, then exercise movement, jumping and firing on
the owning client. Ownership logs must identify the client as owner and the host
as non-owner authority. Disable the option for local play.

Use the [water trial](../RV_StraightWallWaterLiftExperiment/README.md) for
swimmers and the [vehicle trial](../RV_StraightWallVehicleLiftExperiment/README.md)
for rigid bodies. This flat-ground trial does not establish arbitrary-terrain
or full-match performance.
