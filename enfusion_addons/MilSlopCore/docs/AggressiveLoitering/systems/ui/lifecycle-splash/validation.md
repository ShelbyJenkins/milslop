# Loading-screen acceptance

Run Everon with a dedicated server, connected clients and RainbowVeil enabled.
Check client presentation and peer logs. [Match hosting](../../match/VALIDATION.md) · [Lifecycle preset](../../../../../addon/Configs/Testing/AL_MatchLifecycleTest.conf)

## AL-SPLASH-01 joining

Check mission and direct world launches.

- Join early in warmup. Both clients see the same pick from **Server Join Images**.
- Join with 5 seconds left at default settings. Check that matchup art appears
  first and warmup stays hidden until combat.
- Join a matchup with its own image during the start countdown and during live
  play. Its art appears first. Check the story, location and reveal timing.
- Join during results or let the round end before the first reveal. Neither
  the scoreboard nor the results image appears.

## AL-SPLASH-02 warmup

At warmup zero, check that the server retains team-selection positions and
retires the warmup bodies without a death or respawn. Delay combat setup and
repeat with a dead warmup player. Check destination preloading before possession.
Keep combat loading past the intro's authored duration. Check the text stays on
the artwork and starts its authored fade-out as gameplay is revealed. A blank
story layout or location name omits that text. Coordinates and time still display.

## AL-SPLASH-03 rotation

Rotate Skau Point to a matchup without art and back. Include a spectator.
With a zero-second warmup, check that the previous results give way to the
round's join image for the blank matchup and Skau Point's own art on return.
An empty join list should show Reforger's default on join and blank matchups.
Set two distinct **Post Match Images**. Check the same scoreboard background
on both clients at the end of the results interval. An empty list shows black.
Use a results interval shorter than the podium entrance. Populated rows must
remain readable through cleanup and fade with the return image at reveal.
In Workbench, skipping warmup uses a black loading screen.

## AL-SPLASH-04 presentation

At reveal, check the arena wall, props, HUD, audio, cursor and player controls.
Check the location card when the weapon HUD shows extra rows.
Repeat with the native debug and Game Master cameras active through possession,
then close the manual camera and check control of the new character.

## AL-SPLASH-05 readiness and shutdown

Check both handoffs with a fade longer than one second. It must start one fade
duration before the warmup or results deadline and reach full opacity at the
deadline. Measure the default three-second minimum from full opacity, then repeat
with a different minimum and with zero. With a destination
ready early, reveal starts at that minimum. With a later destination, it starts
at readiness. Zero fade seconds restores cuts at the same points. Check a disabled
curtain, a missing body, and a wait long enough to log the prerequisite. Exit while the
art is visible and rejoin in the same process. Check for duplicate widgets or
mission callbacks.
