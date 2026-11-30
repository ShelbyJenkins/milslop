# Everon individual-mode test world

A test world inside the Everon project that activates only [Free for All](../../../MilSlopCore/docs/Modes/FreeForAll/README.md)
and [Race](../../../MilSlopCore/docs/Modes/Race/README.md), using Everon's shared
[terrain setup](../EveronBase/README.md).

Its world places only FFA and race matchups. `GameMode_MilSlop_EveronIndividualModes.et` adds the FFA runtime and
standings line components; `MS_EveronIndividualRuntime.et` composes it with Everon's
shared environment.
The main Everon world selects its modes from the same shared foundation.

The validation world owns its airport geometry, match settings, and warm-up
area 4. Its race matchup holds twelve starting MotorPool pads under
`MS_AirfieldRacePads`, served by the game mode's pad spawner, and a track from the
front row of pads to the finish. The track bends 30 m to one side halfway, with a
placed checkpoint marker and four additional pads linked to checkpoint 1.
The course has an explicitly placed finish marker.
The starting group sits beneath the track; the bend's four respawn pads sit
beneath checkpoint 1 and inherit its number and transform. The track carries
the VoroDeploy pad arena configuration.

## AL-independent validation

Open `Worlds/Testing/MS_IndependentModes.ent` using the owning launcher. All test
settings are authored in this world and editable in Workbench. The world rotates
FFA and race through markerless warm-up area 4. FFA lasts 30 seconds with a
90-second warm-up to admit a client; race uses its three-minute deadline and a
15-second warm-up.

Host this test world with a connected AFK client. Core includes all built-in
modes, but this world places no AL matchup and supplies no AL runtime components.
Observe FFA start, the FFA bar below the clock with its comparison circle and the human's place
moving as kills land, retirement, area 4, eight race competitors with bots filling
vacant seats, the race line below the clock with the human's diamond, the leader's and the
bend's mark, the human's place left of the clock, bots driving through the bend,
and return to area 4. Require automatic roster assignment without geo
signals, completed cleanup before the next mode, and no mode-related errors.
Check that the shared timer retains its position, font, size and time format
and sits vertically centered in its bubble,
the rank sits outside it. For race, the player diamond and leader arrow sit on the bar,
the diamond slides underneath the arrow as they catch up, and it shows the
runner-up while they lead. Require matching arrow and progress-fill tints. Checkpoint
tips alone change from dark grey to light grey when the diamond's vertical
points cross them. Before a valid finish, the leader's tip stays at least
one screen pixel short of the finish arrow. At completion, require identical
arrow positions and silhouettes, a final first-place rank for the winner,
and removal of the standings when the round retires.
For FFA, require a bar rounded at both ends, with the leading score fixed at
its right cap. Show only the viewer's circle while they trail, or the strongest
other competitor's circle while they lead. Check correct identity colors,
zero scores, ties, a sole competitor, and circle/cap alignment at both ends.
At 1280x720 and 1920x1080, require a readable rank and clock,
unclipped markers at both ends of the track, and no overlap with the native HUD.
Change resolution or UI scale while scores stay unchanged and while the race's
final standings are held. Require the bars and markers to redraw at the new scale
without waiting for another standings update.
Load the full Everon composition separately to verify its AL adapters and authored
arena matchups still compile and start.
