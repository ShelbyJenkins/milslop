# Weather authoring

Open `MS_WeatherAuthoring.ent` in the **MilSlopTestContent** project and
press Play. This small flat world uses a native spawned observer, vegetation,
a colored tent, and visibility references. It runs Mil Slop's weather resolver
and transition controller without a combat match or bot population.

## Edit-mode tools

With Play stopped, use **Plugins > Mil Slop Weather**:

- **Preview Weather** holds the selected From config.
- **Preview Weather Transition** blends From to To over Seconds of real time.
- **Edit Weather Config** opens the selected file in Resource Manager.
- **Restore Weather Preview** restores the original catalog, clock, overrides,
  and automatic/pinned weather behavior.

Every Mil Slop weather menu action cleans up the previous preview and any stale helper
entities. Saved helpers also remove themselves when the world opens. Starting
Play ends the active preview; returning to Edit mode removes any remaining helpers.

Set **Time Scale** to game seconds per real second. At 12x, a smooth blend needs
at least 51 real seconds; zero switches immediately. **Hold Lighting** freezes
the sun while weather advances. Wind bearings describe where wind comes from.
Save config edits and run the preview again; no catalog refresh or rebuild is
needed for these Edit-mode previews. Production and Play-mode selections still
use the catalog workflow below. Rain and snow particles are not currently
visible in Edit mode; use Play to inspect precipitation appearance.

## Play-mode authoring world
The preview area sits on a flat 12.8 km terrain with 128 cells per side. The
terrain uses the vanilla MP test terrain's flat tile and surface data, with
100 m cell spacing. This matches Everon's horizontal extent without loading
its scenery. Native volumetric clouds become vertically stretched on the
256 m MP test terrain and when no terrain is present; increasing world bounds
alone does not fix that. Keep the terrain entity at the origin and preserve
its extent when editing this world. Cloud materials and weather preset sizes
remain vanilla.

Select **WeatherAuthoring** and its **Mil Slop Weather Authoring Component** in
Workbench. **Fixed state** uses **Fixed Weather Config**. Under **Weather Transitions**,
give each schedule a **Starting Weather Config** and its periods. **Transitions** plays
one schedule. **Random Transitions** draws one with equal odds each time the preview begins.
**Hour** and **Time Scale** control lighting;
zero time scale freezes the sun while weather keeps advancing. **Warmup
Seconds**, **Match Seconds**, and **Repeat** control the preview sequence.
Stop and replay to restart after editing. The prefab's 570-second transition example
starts with Clear, cuts immediately to Light Showers, then blends to Overcast with Light Rain and Fog
and vanilla Rainy as a control. It then previews Clear with Light Fog, Clear-Day Flurries,
Overcast Snow, Blizzard, light showers, drizzle/fog, a thunderstorm, a dry thunderstorm,
overcast with dense fog, a gale, and vanilla Clear, Cloudy, Overcast, and Rainy.
Storm periods last 60 seconds to allow native lightning to occur. The four
vanilla presets remain selectable, as does the foggy overcast example.
The shared configs are in **MilSlopCore/Configs/Weather**; their
rain, wind, fog, and lightning settings are editable in Resource Manager.

The native weather manager's **Day Duration** is 1200 seconds while the preview
freezes the sun. This allows 10-second blends. Native smooth transitions have
a minimum of 0.167 in-game hours; changing Time Scale changes the minimum real
duration. At 12×, use at least 51 seconds and lengthen the periods accordingly.
Zero transition seconds is an immediate cut at any clock speed.

To create a condition, duplicate a vanilla `WeatherVariant` config or
`Configs/Weather/MS_OvercastWithDenseFog.conf` into the owning content add-on. Edit it
in Resource Manager, including its Weather Items for cloud and lighting
curves. Keep the variant's self-transition destination consistent with its
Variant Name. In inherited configs, edit the inherited wind/rain/fog blocks
instead of replacing their object IDs. Select the new `.conf` in the desired
rule or fixed condition. Run **Plugins > Mil Slop Weather > Refresh Weather Catalog**,
wait for completion, save, then Play. The tool writes the world's `_Weather.conf`
beside its `.ent`; do not edit that generated catalog by hand.

The first refresh includes all shared presets and retains valid custom files
from previous refreshes. Refresh after deleting an unused custom file to remove
its registration. Changing between these presets or editing timings does
not require another refresh. Saved preset edits need no script reload; stop and
replay, or rerun an Edit-mode preview. Register each new custom file in the
production world using the same refresh action before using it in a matchup. The native manager cannot hot-load an
unregistered state at runtime. The [Everon weather procedure](../../../../README.md#match-environment)
owns production timing, inheritance and catalog rules.

## Live checks

Every two seconds, `MS_WEATHER_OBSERVED` records the actual native state and next
state, rain intensity, rain-override flag, fog, wind, and wetness on authority and
clients. A player-facing readout shows the same values. Inspect rain outdoors in
Play: nonzero intensity alone does not establish that drops render. Compare Light
Showers and Overcast with Light Rain and Fog with the vanilla Rainy control, then confirm rain stops in
a dry state. Repeat with a connected and late-joining client. No automatic success
is inferred from issuing a weather command.

- **MS-WEATHER-CONFIG**: In Fixed state, select an edited fog example. Observe
  the intended fog and clouds against the distance references; confirm the
  file's actual rain and wind values take effect. Select an invalid config
  type or an unregistered custom variant and confirm an explicit failure.
- **MS-WEATHER-TIMING**: With Time Scale at zero, delay the first period.
  Observe the initial weather through warm-up and until that period starts,
  then each transition and hold in order. Repeat at an accelerated clock rate
  and compare elapsed real time. Zero transition duration must cut immediately.
- **MS-WEATHER-LIFECYCLE**: In the real Mil Slop host, repeat a matchup, move to a
  different schedule, abort during a transition, then select continuation or
  automatic weather. No cancelled schedule may trigger another period.
- **MS-WEATHER-NETWORK**: Host the authoring world, connect a client, and join
  another during a blend and during a hold. Compare sky, fog and rain with
  authority; clients must not restart the sequence on joining.
- **MS-WEATHER-RULES**: In a production matchup, try duplicate or decreasing
  starts, then a blend that runs past the next start or the match time limit.
  Each must reject startup with the matchup and offending rule identified.

The prefab's timeline starts with Light Showers, Overcast with Light Rain and Fog, and vanilla Rainy,
then Clear with Light Fog and the three snow conditions. Select a snow config in Resource Manager to edit its Snow Density
and Snow Speed alongside the native cloud, fog and wind settings. Snow is rendered
by the engine on clients; the dedicated server replicates its current intensity.

Rain verification on 2026-10-17 (game build 1.8.0.13): engine screenshots confirmed
rain streaks and ground splashes for Overcast with Light Rain and Fog (intensity range 0.50–0.55) and
Light Showers (0.55–0.65), with vanilla Rainy and rain-disabled controls. A late
joining standalone client rendered Overcast with Light Rain and Fog at the server's intensity 0.524599,
followed the timed transition to Light Showers at 0.633450, and stopped rendering
rain when authority switched to Clear (0). These checks cover precipitation;
they do not establish fog visibility or every automatic-weather exit.
Immediate editor switches held both wet states without an active state transition;
the separate 10-second blend completed in 10.003 seconds. Restoring after each
preview and entering Play succeeded, with native Overcast with Light Rain and Fog rain and no rain override.

Automatic snow verification on 2026-10-17 (game build 1.8.0.13): a local game
used a temporary deterministic native cycle with accelerated holds and blends:
Clear -> Clear Day Flurries -> Overcast Snow -> Blizzard -> Rainy -> Clear.
Screenshots confirmed all three snow effects. Runtime sampling confirmed smooth
density/speed blends to 0.055/0.55, 0.35/1.1 and 0.9/2.5 respectively, zero rain
in settled snow conditions, and zero snow after returning to rain and clear.
The production snow controller ran unchanged; the temporary catalog and probe
were removed. This run did not test multiplayer or late-join snow replication.
