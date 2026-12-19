# Match loading screens

The server picks one join image per round and one results image at completion
from **Mil Slop / Transitions** on the world root.

| Screen | Image | If empty |
| --- | --- | --- |
| Join during warmup or results | **Server Join Images** | Reforger default |
| Match start or mid-match join | Matchup's **Loading Screen Image** | Round's join image |
| Results | **Post Match Images** | Black |

Reforger shows connection progress without the mission photo or title.
The server picks the first round's join image when the world starts, so
joining clients show it while the host prepares that round, including after a
scenario reload. Reforger's loading spinner
turns in the corner whenever no art covers the black. Joining during results skips the scoreboard.
If warmup has at most the loading minimum plus 2 seconds left, a new client
goes straight to matchup art and waits for combat.

**Loading Screen Fade Seconds** controls both fades (default 0.75, zero for cuts).
**Loading Screen Minimum Seconds** starts at full opacity on each client (default 5).
Reveal also waits for possession, camera and curtain readiness. Spectators need
only a spectator view.

## Placement checklist

Check art and start messages against the UI drawn over them at 16:9:

- **Post Match Images** carry the standings and winner text
  ([MS_StandingsResults](../../../../../addon/UI/layouts/MS_StandingsResults.layout),
  [MS_ScreenText](../../../../../addon/UI/layouts/MS_ScreenText.layout))
  centred on the art. People may sit under the table. Keep the space below
  it open for more rows.
- A **Loading Screen Image** carries the matchup's start message and the
  bottom-right location card. Place the message clear of faces, painted text
  and the card.
- The start message stays up after the fade into gameplay, so it must also
  clear the timer and race standings in
  [MS_MatchHUD](../../../../../addon/UI/layouts/MS_MatchHUD.layout), Everon's
  ship status, the base game's weapon info, which can fill 600 × 250 of
  the bottom-right corner at 1920 × 1080, and the vehicle gauges and the
  control hints that briefly appear above them, which fill up to 680 × 361
  of the bottom-left corner in the race cars and boats.
  [MS_ScreenTextParagraph](../../../../../addon/UI/Layouts/MS_ScreenTextParagraph.layout)'s
  top padding keeps top-anchored messages below the top-centre HUD.

[Acceptance checks](validation.md)
