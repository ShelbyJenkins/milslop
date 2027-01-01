# Workshop listing

## Project name

```text
Mil Slop Core
```

## Summary

```text
Build a rotating playlist of short matches with shared warm-ups, bots and four game modes. Mil Slop Core runs the matches. Your scenario supplies the arenas.
```

## Description

```text
Mil Slop Core supplies the game modes and match rotation for scenario makers. To play, install Mil Slop Everon and choose "Mil Slop - Everon" from the scenario list. Core has no standalone scenario.

MATCH ROTATION
- During a match, open the pause menu and choose Vote for next match. Each player has one equal share of the draw. Unused shares go to the server's weighted rotation, which spaces out repeats.
- Admins can vote, queue the next match or end the round early from Match Management. An admin pick overrides the draw for one match.
- Everyone waits out the countdown together in a warm-up area, where teams can be picked by where players stand.
- Each match builds its arena's props and vehicles fresh and clears the last match's bodies, vehicles and items.
- A player who leaves mid-match while alive leaves an AI in their body and gets it back on rejoining during that match.
- Each player keeps the same face and body for as long as the server runs.
- In Survivor and race, players who are out follow another player in an orbiting third-person camera.

MODES
- Aggressive Loitering awards points for damage and a bonus for the final hit. Add scoring zones for king of the hill.
- In Survivor, stay on the safe side of the moving wall until time runs out. Play solo or in teams, with or without respawns.
- In Free for All, the player or bot with the most kills wins.
- Race through checkpoints solo or in teams, or give everyone one life and see who survives until the timer runs out.

TEAMS AND WEATHER
- US, USSR, FIA and Survivors teams, and a free-for-all pool.
- Seventeen weather presets, from clear skies to fog, squalls, thunderstorms, gales and snowfall. Each match can set its own time of day, weather and sea state.

FOR SCENARIO MAKERS (WORKBENCH)
- Draw arenas, matchups and warm-up areas in World Editor and set each match's rules, teams, bots, time and weather there.
- Register a body catalog with at least one man and one woman. Core ships none, so a world without one refuses to start.
- Plugins > Mil Slop > Validate Server Startup checks the open world. A server with a broken arena or matchup refuses to start and logs each problem, so authoring mistakes are caught at startup instead of failing a match.
- Start messages, results and the match clock are ordinary layouts you can restyle.
- In Survivor and Aggressive Loitering, a marker sends bots to board nearby vehicles of a chosen type.

Source: https://github.com/ShelbyJenkins/milslop

CREDITS
Both adaptations retain the Arma Public License.
https://www.bohemia.net/en/licenses/arma-public-license

- The Cloudy with Tall Clouds preset's cloud settings are adapted from New Volumetric Clouds by EO.
  https://reforger.armaplatform.com/workshop/64E566A088A001D7
- The Party Radio and the radios' multiplayer timing are adapted from Modest AI Radio by Modest23.
  https://reforger.armaplatform.com/workshop/61A6B4C21F6FCF22
```

## License

Select **Custom** in Workbench. The [Community Code License](../addon/license.txt) covers original work.

## Tags

```text
gamemode framework milslop tdm survival race bots modding multiplayer
```
