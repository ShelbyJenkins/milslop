# Match loading screens

Everon's mission header shows the airfield before the world loads.
On the `MilSlop` world root, add `.edds` textures under **Mil Slop / Transitions / Generic Loading Screen Images**.
The server picks one per round for joins and matchups without a **Loading Screen Image**.
An empty list uses Reforger's default mission image. Matchup artwork applies only at match start.

**Mil Slop / Warm-up / Warmup Return Images** supplies the background behind
the scoreboard. The server picks one per completed round. An empty list shows black.

Under **Transitions**, **Loading Screen Fade Seconds** controls both fades
(default 0.75, zero for cuts). The image reaches full opacity at the end of
warmup or the scoreboard interval (**Complete Duration Ms**, default 10000).
**Loading Screen Minimum Seconds** holds it there for at least 3 seconds by default.
Reveal waits for possession, camera and curtain readiness. Results and spectators
can appear without a character. Prolonged waits log the missing prerequisite.

[Acceptance checks](validation.md)
