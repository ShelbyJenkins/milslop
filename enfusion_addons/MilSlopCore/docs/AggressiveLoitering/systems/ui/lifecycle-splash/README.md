# Match loading screens

The server picks one join image per round and one results image at completion
from **Mil Slop / Transitions** on the world root.

| Screen | Image | If empty |
| --- | --- | --- |
| Join during warmup or results | **Server Join Images** | Reforger default |
| Match start or mid-match join | Matchup's **Loading Screen Image** | Round's join image |
| Results | **Post Match Images** | Black |

Reforger shows connection progress without the mission photo or title.
Clients wait for the round before showing art. Joining during results skips the scoreboard.
If warmup has at most the loading minimum plus 2 seconds left, a new client
goes straight to matchup art and waits for combat.

**Loading Screen Fade Seconds** controls both fades (default 0.75, zero for cuts).
**Loading Screen Minimum Seconds** starts at full opacity on each client (default 5).
Reveal also waits for possession, camera and curtain readiness. Spectators need
only a spectator view.

[Acceptance checks](validation.md)
