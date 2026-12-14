# Match loading screens

On the `MilSlop` world root, **Mil Slop / Transitions** holds two `.edds` lists.
The server picks a join image per round and a results image at completion.
Join and results images live in Core, a matchup's own image in the add-on that authors it.

| Screen | Image | If empty |
| --- | --- | --- |
| Server join | **Server Join Images** | Reforger default |
| Match start | Matchup's **Loading Screen Image** | Round's join image |
| Results | **Post Match Images** | Black |

Until the server's pick arrives, the client uses the first join image.
Everon lists the airfield first because its mission header uses it.
Players joining during results wait on the join screen.

**Loading Screen Fade Seconds** controls both fades (0.75 by default, zero for cuts).
The image reaches full opacity at the end of warmup or **Complete Duration Ms**.
**Loading Screen Minimum Seconds** holds it there for at least 3 seconds by default.
Reveal waits for possession, camera and curtain readiness. Results and spectators
can appear without a character.

[Acceptance checks](validation.md)
