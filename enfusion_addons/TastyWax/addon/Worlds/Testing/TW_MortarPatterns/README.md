# Colored HE mortar patterns

Open `Open-World-TW_MortarPatterns.cmd`. The stock test pad has a creeping
HE route north of the player spawn, with native damage and fragmentation.

Select `TW_CreepingMortars` and edit its component.
Use the Vector Tool to reshape the open spline. Colored crosses preview the
intended terrain impact positions; white arrows show progression. The preview
refreshes while editing and limits drawing to approximately 512 crosses.

## Authoring controls

`Prefabs/Mortars/TW_MortarLine.et` distributes **Shell Count** shots evenly by
horizontal distance along its spline, including the endpoints. **Shell Interval**
sets the time between launches. A single shell uses the midpoint.

`Prefabs/Mortars/TW_MortarCreepingBarrage.et` uses its spline as the route of
advance. **Row Width** and **Shells Per Row** define a perpendicular row;
**Advance Per Row** sets the distance between rows. Rows start at the route's
beginning and stop before exceeding its length. One shell per row uses the
centre. **Row Interval** is measured between row starts. **Row Sweep Time**
spreads launches across a row, or launches them together when zero. Sweep time
must be shorter than the row interval. Sharp turns can overlap neighbouring
rows; inspect the preview when shaping the route.

Both prefabs expose **Effects > Use Native Effects**. Enable it for the original
M821 flame, point light and surface-dependent smoke. It bypasses the color palette
and local smoke material variants, ignores the color controls, and shows orange
preview markers. The explosion audio fix remains active in both modes. The toggle
is off by default, preserving existing colored patterns.

Both HE prefabs also expose **Effects > Shell Glow**, on by default for the
creeping barrage and off for the line. It adds one
translucent emissive sprite attached to each incoming shell and removes it at
impact or shell deletion. The glow selects the same catalog color as the flame
and light; **Use Native Effects** gives it the native flame's orange instead.
The mortar test world's HE instances enable it for previewing.

Edit `Particles/Mortars/TW_MortarShellGlow.ptc` for shared size and alpha, and
`Particles/Mortars/Materials/TW_MortarShellGlow.emat` for emissive brightness.
**TastyWax > Generate Static Color Smokes** rebuilds its 713 colors through
`Configs/Mortars/TW_MortarGlowStaticColorSmokes.conf`. Keep this manifest and the
impact manifest on the same color catalog. The glow has no point light and does
not change explosion size, timing, emissivity, or audio.

Both patterns expose exactly four shared color controls: **Start Hue**, signed
**Hue Sweep**, **Saturation**, and **Brightness**. The default sweep of 360
traverses the full hue circle, so both gradient endpoints are red. Use 300 for
red through violet/magenta without returning to red. A negative sweep reverses
the spectrum. Creeping adds **Hue Shift Per Row**, default zero.

For a solid color per creeping row, set **Hue Sweep** to **0** and
**Hue Shift Per Row** to **30**. Every shell in a row uses the same hue; each
following row advances 30 degrees, wrapping after twelve rows. **Start Hue**
sets the first row's color. No additional prefab or mode is needed.

The line's color positions run from the first authored anchor to the last.
Creeping colors run left to right when facing the authored route direction.
**Reverse** reverses progression without flipping these spatial gradients.
Hue shift is applied by firing-row order and resets on each repeated pass.

**Start On Play**, **Start Delay**, **Repeat Count** (total passes; zero means
continuous), and **Repeat Delay** control playback. Repeat delay starts after
the last launch. All configuration lives in Workbench.

## Shared flash editing

Edit `Particles/Mortars/TW_Explosion_Mortar.ptc` in Particle Editor. This is
one shared master for both spline patterns and standalone HE drops. Its flame
size, emission timing, lifetime, animation and emissivity match the native M821
effect. The built-in point light retains the native intensity curve and response,
LV 7, 30 m radius and 3 m offset.

Run **TastyWax > Generate Static Color Smokes** after editing the master or
palette. `Configs/Mortars/TW_MortarFlashStaticColorSmokes.conf` expands one request
into the existing 713-color catalog, eight colors to a file. Generation changes only
`Explosion_Flame`'s color and `Light`'s light color. Restart Workbench after adding new resources.
The impact selects the nearest catalog color in OKLab; the flame and point light
use that same RGB. Size, timing and emissive settings are never boosted.

The point light illuminates nearby surfaces and materials that receive lighting.
Emissivity alone does not illuminate smoke. Smoke and dust keep their native
shape and lifecycle. The dark cloud and third dirt-burst materials have local
variants that inherit the native ones with `ReceiveLights` enabled; other native smoke materials already receive
lights. Illumination ends with the native flash, and daylight affects its visibility.

Each pass is limited to 4,096 shells, with at most 128 shells per creeping row.
Invalid geometry or settings reject playback with `TW_MORTAR_PATTERN` in the
log. The layout is captured at Start; moving the authoring entity while a
pattern is running does not move its planned shots.

## Impact and scripting

Timing controls schedule launches. The native half-second module delay and
flight time follow them. Shells target terrain height on land and sea level over the ocean; buildings
or other intervening geometry can intercept them. The light appears at the actual
collision, not at a scheduled marker. Optional shell glow follows the projectile
without leaving a trail.

The HE projectile inherits the stock M821 effect-module projectile, including
damage, sound and flight. At collision, a replicated event plays either its color from a
generated explosion PTC or the original native PTC. The projectile and warhead's fixed particle references
are cleared so the orange blast does not play a second time. Each generated color
includes the native flame, point light and local contact trigger. The trigger
retains the native surface choice and redirects five blast resources to copies
with light-receiving materials. Water and other surface effects retain their
original resources. No colored smoke is added.

`TW_Warhead_M821_HEDrop.et` inherits the M821 warhead and assigns
`Sounds/Mortars/TW_MortarHE.acp`. This uses the native HE samples and sound-travel
delay, with a source limit of 64. It routes to `Sounds/Mortars/TW_MortarHE.afm`,
a private copy of the native mixer whose explosion input has a distinct ID
and a limit of 64. The shared native explosion input defaults to eight sounds;
raising the audio project's limit alone does not raise that downstream limit.
Keep the private input ID distinct: reusing the native input ID retained the
shared ceiling in runtime checks. Native processing, including reverb and
distance behavior, is retained. Both resources are editable in Audio Editor;
the base-game mixer is unchanged. More than 64 overlapping reports can still
exceed this budget.

Server scripts can find `TW_MortarPatternComponent` on either prefab and call
`Start()`, `Stop()`, or `IsRunning()`. Start rejects an already-running pattern;
Stop cancels future launches while existing shells and effects finish. Deleting
the pattern also stops its scheduler. Clients never schedule shots. The impact
event replicates its native-effects toggle, palette index, resolved RGB and timestamp. A client plays
the complete effect once when receiving an event less than one second old; older
events do not replay. The event is removed after two seconds, while the local
particle effect finishes independently. Dedicated servers create no visual effect.

For a standalone shot, call
`TW_MortarHEDropComponent.Drop(position, red, green, blue)` on the server.
Pass `true` as the optional fifth argument for native visuals with fixed audio.

## Live checks

- In Play, observe the left curve firing sequentially and the right rows
  advancing at the configured interval. Each impact should produce a brief
  matching RGB flame and native point light, with no light before collision.
- Change count, timing, curve shape, reverse, signed sweep, saturation,
  brightness and row hue shift in Workbench. Verify that the markers predict
  the played layout and spatial colors. Check a one-shell line and a one-shell
  row, and confirm a closed or zero-length spline refuses playback.
- Tune the shared master and regenerate its palette. Compare day
  and night illumination. Test hills and an intervening roof: shells should
  collide naturally and lights should follow the actual impact.
- Listen to single shots, simultaneous twelve-shell rows, and five eight-shell
  rows at 0.555-second intervals from the same position. Check the initial
  explosion reports, not just incoming whistles or lingering sound tails.
  Playback-state probes must allow for sound-travel delay: an event can report
  active while waiting to start and then be discarded at its arrival time.
- Host the world with a connected client. Verify matching shots and colors,
  then join after an impact: old events must not replay.
  Repeat on a dedicated server, where the light is visual-only.
- Stop or delete a running pattern and observe no further launches. Let
  airborne shells finish, then check that their lights and drop entities clear.
