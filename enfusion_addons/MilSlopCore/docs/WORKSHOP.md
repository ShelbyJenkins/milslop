# Workshop listing

## Project name

```text
Mil Slop Core
```

## Summary

```text
The match framework and built-in modes behind Mil Slop. The server runs a rotating playlist of short matches with a shared warm-up between them, fills the teams with bots and rebuilds each arena fresh. Includes Aggressive Loitering, Survivor, Free for All and a race mode. It adds no playable scenario: a world such as Mil Slop: Everon places the arenas. Requires Rainbow Veil, VoroDeploy, Motor Pool, Nobody's Sea, Tasty Wax and Modest AI Radio.
```

## Description

```text
MATCH ROTATION
- The server picks each match from its playlist by player count, spaces out repeats and moves on by itself when a match ends.
- Everyone waits out the countdown together in a warm-up area, where teams can be picked by where players stand.
- Each match builds its arena's props and vehicles fresh and clears the last match's bodies, vehicles and items.
- A player who leaves mid-match while alive leaves an AI in their body and gets it back on rejoining during that match.
- Each player keeps the same face and body for as long as the server runs.
- In Survivor and race, players who are out follow another player in an orbiting third-person camera.

MODES
- Aggressive Loitering: timed team deathmatch where damage to enemies scores, plus a bonus for the final hit, with optional zones that score for standing in them.
- Survivor: be alive outside the wall's dangerous side when the round ends, as a team or alone, with or without respawns.
- Free for All: every player and bot for themselves. The most kills wins.
- Race: checkpoints and a finish line, where a late joiner takes over a free bot racer.

TEAMS AND WEATHER
- US, USSR, FIA and Survivors teams, and a free-for-all pool.
- Fifteen weather presets, from clear skies to fog, thunderstorms, gales and snowfall. Each match can set its own time of day, weather and sea state.

FOR SCENARIO MAKERS (WORKBENCH)
- Draw arenas, matchups and warm-up areas in World Editor and set each match's rules, teams, bots, time and weather there.
- Register a body catalog with at least one man and one woman. Core ships none, so a world without one refuses to start.
- Plugins > Mil Slop > Validate Server Startup checks the open world. A server with a broken arena or matchup refuses to start and logs each problem, so authoring mistakes are caught at startup instead of failing a match.
- Start messages, results and the match clock are ordinary layouts you can restyle.
- In Survivor and Aggressive Loitering, a marker sends bots to board nearby vehicles of a chosen type.

CREDITS
- The Cloudy with Tall Clouds preset's cloud settings are adapted from New Volumetric Clouds by EO, under the Arma Public License.
  https://reforger.armaplatform.com/workshop/64E566A088A001D7
- The Party Radio and the radios' multiplayer timing are adapted from Modest AI Radio by Modest23, under the Arma Public License.
  https://reforger.armaplatform.com/workshop/61A6B4C21F6FCF22

REQUIREMENTS
Arma Reforger, Rainbow Veil, VoroDeploy, Motor Pool, Nobody's Sea, Tasty Wax and Modest AI Radio.

LICENSE
Arma Public License https://www.bohemia.net/community/licenses/arma-public-license
```

## Tags

```text
gamemode framework milslop tdm survival race bots modding multiplayer
```
