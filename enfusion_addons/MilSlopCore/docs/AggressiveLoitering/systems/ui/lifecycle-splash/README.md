# Match loading screens

Everon's mission header shows the airfield until the client receives the round's image.
The `MilSlop` world root has two `.edds` lists under **Mil Slop / Transitions**.

- From **Server Join Images**, the server picks one image per round for joining
  players. An empty list uses Reforger's default image.
- From **Post Match Images**, the server picks one scoreboard background per
  completed round. An empty list shows black.

At match start the matchup's **Loading Screen Image** takes priority.
Leave it blank to reuse the round's server join image.

Under **Transitions**, **Loading Screen Fade Seconds** controls both fades
(default 0.75, zero for cuts). The image reaches full opacity at the end of
warmup or the scoreboard interval (**Complete Duration Ms**, default 10000).
**Loading Screen Minimum Seconds** holds it there for at least 3 seconds by default.
Reveal waits for possession, camera and curtain readiness. Results and spectators
can appear without a character. Prolonged waits log the missing prerequisite.

[Acceptance checks](validation.md)
