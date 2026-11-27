# Nobody's Sea: Everon trials

This separate project tunes sea materials against Everon's shore and boats. It depends on
Catalina Boat Mixer's Montique project so the core add-on stays base-game
only.

[NS_MontiqueSeaTrial](Worlds/Testing/NS_MontiqueSeaTrial/NS_MontiqueSeaTrial.ent) has a flat pebble beach spawn at X 1470,
Z 6320. Current is off. Its `NS_SeaStateController` holds the sea state without changing
weather and turns the ocean wind with the weather wind, as the Mil Slop sea does, so shore
waves fade when that wind runs along the beach. Preview turns on live material tuning,
which takes the ocean wind from the material instead; tune it as in [sea-state
tuning](../docs/sea-state-tuning.md). Montique lies just beyond the shallows. To start on a boat, disable **Spawn Point Enabled** on
`NS_BeachSpawn` and enable it on `NS_MontiqueDeckSpawn` before
Play.

The world includes the [wave HUD](../docs/testing.md#wave-hud) and the [height
ruler](../docs/testing.md#height-ruler).

The private repository provides the dedicated ocean runners and analyzer
under `EnfusionMods/NobodysSea/Trials/tools`. Machine paths and host details
stay in ignored local configuration.
