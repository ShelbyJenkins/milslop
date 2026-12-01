# Match loading screens

**Loading Screen Fade Seconds** on the world root under **Mil Slop / Transitions**
sets the duration for both directions. The default is 0.75 seconds. Zero uses hard cuts.
If a countdown is shorter than the fade, the screen starts partway through the blend.
The matchup's **Loading Screen Image** or shared rally art fades in during the
last part of warmup. It is opaque at warmup zero, when the server records
team-selection positions and retires the warmup characters.

At round end, **Complete Duration Ms** (world root, default 10 seconds) sets
the scoreboard interval. The return image fades in behind the scoreboard and
is opaque when the interval ends. Add `.edds` textures to **Mil Slop / Warm-up /
Warmup Return Images** on the world root.
The default pool contains the *Everon Herald* painting. The server picks one image
per completed match for all players. An empty pool shows black.

**Loading Screen Minimum Seconds**, also under **Mil Slop / Transitions**, sets
how long each client holds the fully opaque screen. The default is 3 seconds.
Gameplay begins to appear once that minimum has elapsed and the destination is ready.
The match intro starts its authored fade-out at reveal. On return, the scoreboard
fades with the image.
The spawn system preloads before possession. A player
needs the new character, a player or manual camera, and the arena curtain in
combat or a cleared wall in warmup. Results and active spectator views can
appear without a character. Joining an ongoing session uses black.

A prolonged wait logs the missing prerequisite. A host failure opens the session error dialog.
[Acceptance checks](validation.md)
