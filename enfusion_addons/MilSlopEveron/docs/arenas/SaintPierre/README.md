# Saint-Pierre

`Worlds/MS_Everon_Layers/SaintPierre.layer` is the four-faction Timed Team
Deathmatch arena. The arena root sits at `9679.432 14.156 1553.849`, the
base game's `Prefabs/World/Locations/Eden/St_Pierre.et` location marker. This
identifies the town; the world instance supplies the authored combat boundary.

The zone ID is `saintpierre`, the matchup ID is `saintpierre-ttdm`, and its
rotation order is `3`. Activation is `Enabled` for normal rotation. The closed
arena has an authored polygon and positioned bot convene marker. It inherits
the shared RainbowVeil settings. Timing,
time of day, and weather inherit the world/mode defaults.

| Team | Player ratio | Warm-up area | Geo marker |
| --- | --- | --- | --- |
| US | 0.25 | 3 | 1 |
| USSR | 0.25 | 3 | 2 |
| FIA | 0.25 | 3 | 3 |
| Survivors | 0.25 | 3 | 4 |

`WarmUpArea_3` is enabled in `default.layer` and supplies all four markers.
Warm-up area `1` retains its original three markers.

The `props_saint_pierre` group holds a driveable Adelaide whose keel rests on
the seabed afloat and wrecked. Its world instance is an `MS_HMASAdelaide.et` with
its own helm and flooding settings and its deck props attached; the generated
arena snapshot preserves that authored instance. Everon depends on
[CBM: HMAS Adelaide](../../../../Adelaide/README.md)
for the ship's assets. The dependency note in
[DEPENDENCY_COMPATIBILITY.md](../../DEPENDENCY_COMPATIBILITY.md) explains why
the Workshop vehicle could not be placed directly.

The ship's MotorPool sequence starts its engine at idle. CBM Boat Events lowers
the port bow and stern anchors at 40 seconds and sets whole-boat compartment
health to 10% at 55 seconds. No movement rule is authored on this sequence.
The deck carries a parked UH-1H and
`Prefabs/Vehicles/Cessna172/MS_Cessna172DeckTakeoff.et`, whose
`MS_CessnaDeckTakeoffComponent` connects MotorPool's takeoff to the CBM deck.
Edit their settings on the ship's children in Workbench.

All teams use `Authored Zones`, with one round-start/standard zone and one
additional standard zone per team. They retain the ordinary AL defaults:
seven replacement bot slots and a seven-seat backfill cap.
Player capacity inherits Everon's 30-player maximum; equal ratios do not
require that maximum to divide evenly by four. Existing matchups keep their
own team lists and warm-up assignments. Marker `4` is ignored when unassigned.

The world registers all four Core team prefabs through `MS_ScenarioTeams.et`.
`MS_ScenarioLoadoutManager.et` extends AL's native player manager with the 24
Survivors combat presets, using the entries from Core's Survivors manager.
AL already maps `SURVIVORS` bots to that same combat catalog. If the combat pool
changes, keep Everon's player entries aligned with it.

## Authoring and play checks

1. Open `MS_Everon.ent` through `tools/Open-World-MS_Everon.cmd`, make
   `SaintPierre` the active layer, and select the arena root. Inspect the closed
   terrain-fitted polygon with the Vector Tool. Keep its points on the world
   instance, not an inherited prefab.
2. Inspect the matchup's bot convene marker and each team's authored spawn zones.
   Check roads, water, buildings, and available infantry paths. See the
   [arena procedure](../../ADD_ARENA.md).
3. In warm-up area `3`, confirm all four factions can be selected by moving
   within its polygon. Its geo marker IDs are `1` through `4`, and the
   matchup's Warmup Area Id is `3`. Keep warm-up area `1` at its original
   three markers.
4. Add any resettable gameplay props to `props_saint_pierre`, inside the arena. If adding props,
   enable automatic content capture, run **Refresh Arena Snapshot**, and save
   the generated content with the world. Capture stays disabled while there
   are no authored props.
5. Confirm `Teams` is still first in `default.layer`, the native manager has
   US, USSR, FIA, SURVIVORS and neutral MILSLOP, and there is one native player
   loadout manager. Let the Teams configurator synchronize its generated
   native faction array when opening the world.
6. Select Saint-Pierre's matchup and use **Plugins > Mil Slop > Play >
   Play Matchup** for a focused real match. Activation remains unchanged.

Build Everon for PC and HEADLESS, then host it with connected clients. Observe
all four faction assignments, native character affiliation, human respawn,
bot fill/refill, hostile AI interactions, four score cells and results, and
late-join state. Rotate from an existing three-team matchup to Saint-Pierre
and back, verifying that Survivors leaves the active scores and population
when unselected. The [composition checks](../../../../MilSlopCore/docs/TEAM_COMPOSITION_VALIDATION.md)
describe the multiplayer acceptance requirements; a successful compile alone
does not establish them.
