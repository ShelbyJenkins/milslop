# Workshop listing

## Project name

```text
VoroDeploy
```

## Summary

```text
A server-side spawn placement library for game modes. It picks a safe, legal point inside an authored arena, keeps teams in their regions and away from enemies, spawns squads in facing rings, and paces large waves across frames. For modders: a game mode calls it from script. It does nothing on its own.
```

## Description

```text
WHAT IT DOES
- A game mode asks for a spawn and VoroDeploy returns a position and facing inside the arena, then hands it back for the game mode to create the actor there.
- Every result stays inside the arena and any team region, respects no-spawn areas and other teams' exclusive regions, clears other actors, and passes terrain, water, slope, obstacle and optional navmesh checks.
- Enemy distance and ally spacing are preferences. Each result reports whether it got the preferred distance, a relaxed one or the best available, and never passes a relaxed result off as preferred.

ARENAS (WORKBENCH)
- Draw the arena as one closed polygon and add team regions, no-spawn areas and spawn pads under it. A template prefab has every piece.
- Regions can be exclusive to one team, ranked by priority, kept for players only or bots only, or limited to woods or town using the world's sound map.
- Each region has a facing arrow you aim with a rotation gizmo; solo spawns face it.
- Spawn pads take exact placement, including airborne and waterborne vehicles.
- Separate round-start regions and pads for each team's first wave.

SQUADS AND WAVES
- Teammates queued together spawn as one squad in a ring facing its centre, with the squad size and spacing set on the region. A squad that cannot be created whole is rolled back.
- Large waves are spread across frames, one actor per frame by default, so the server does not stall at round start.
- Humans and bots share each team's queue and are never placed in the same squad.

FOR MODDERS
- A game mode supplies three script callbacks: who is nearby, how to create the actor, and an optional state observer.
- VoroDeploy does not assign factions, create AI, run rounds or replicate anything. The game mode keeps those.
- Test worlds spawn real infantry squads for inspection and benchmark spawn waves.

REQUIREMENTS
Arma Reforger.
```

## Tags

```text
spawn spawning library framework multiplayer scenario gamemode modding
```
