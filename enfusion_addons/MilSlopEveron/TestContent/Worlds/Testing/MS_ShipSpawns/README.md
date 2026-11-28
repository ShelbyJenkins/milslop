# Ship spawns

Two captured Adelaides exercise faction spawning and ship replacement every round.
For authoring and deck snapping, see [VoroDeploy](https://github.com/ShelbyJenkins/milslop/blob/main/enfusion_addons/VoroDeploy/README-TECHNICAL.md#ship-decks).

`Open-World-MS_ShipSpawns.cmd` opens the example. `Run-MS_ShipSpawns.cmd` starts
the maintained listen-host and observer-client session. The host enters US,
the observer enters USSR, and each faction backfills up to two seats with normal AI.
Workbench owns the timing: 180-second rounds, a human death after 30 seconds,
and ships accelerating toward 6 m/s after 5 seconds.

## MS-SHIP-DEPLOY — Moving faction bases

Run two rounds. Both factions must deploy and respawn on their own current ship;
old ships must disappear and `MS_SPAWN_SURFACE event=bound` must report new IDs
(run with `-logLevel debug`; each client and the server have their own
threshold). Both peers must have clean script logs, placement/possession checks
must pass, and `MS_RESPAWN_VALIDATION checkpoint=human_respawn_verified result=1`
must appear.
Use the existing CBM `spawnpoint` checks for deployment at rest and during turns,
and the Pils dock KOTH matchup for bots walking from the stopped ship to shore.
Obstructing, submerging, destroying or driving the deck outside the arena must
prevent placement there. Restore authored changes after checking rejection.

## MS-SHIP-EDITOR — Deck placement and undo

Drag a zone onto the deck, then move and rotate the ship. Check deck height,
tilt, vehicle name and relative placement. Undo must restore transforms and
the name while the zone stays under its faction.
