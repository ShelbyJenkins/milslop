# Everon matchup index

`MS_Everon` authors 14 arenas and 16 matchups. Fourteen matchups are enabled.
The [world](../addon/Worlds/MS_Everon_Layers/default.layer), [mission](../addon/Missions/MS_Everon.conf)
and [host image](../../../../EnfusionMods/tools/MilSlop/hosting/image/settings.env) each set
the human cap to 30.

## Matchups

Arena names below are the authored display names. Ratios and derived human
seats are listed in faction order. Every team uses the default Bot Ratio of 0.5. Empty-team bot counts round half seats up.
[Team capacity rules](../../MilSlopCore/addon/Scripts/Game/Teams/MS_TeamPopulationPolicy.c)

| Arena | Matchup | Rotation | Warm-up | Factions · ratio → seats | Bots per empty team | Loading location |
| --- | --- | --- | ---: | --- | --- | --- |
| [Vanilla](../addon/Worlds/MS_Everon_Layers/Vanilla.layer) | TTDM · `vanilla-ttdm` | Enabled | 1 | US / USSR / FIA · 34/33/33% → 10/10/10 | 5 each | Vanilla TDM |
| Vanilla | Fort KOTH · `vanilla-fort-koth` | Enabled | 1 | US / USSR / FIA · 34/33/33% → 10/10/10 | 5 each | Vanilla KoTH |
| [Pils](../addon/Worlds/MS_Everon_Layers/Pils.layer) | TTDM · `pils-ttdm` | Enabled | 1 | US / USSR / FIA · 34/33/33% → 10/10/10 | 5 each | Coordinates |
| Pils | Dock KOTH · `pils-dock-koth` | Enabled | 1 | US / USSR · 50/50% → 15/15 | 8 each | Coordinates |
| [Skau Point](../addon/Worlds/MS_Everon_Layers/SkauPoint.layer) | TTDM · `skaupoint-timed-team-deathmatch` | Enabled | 2 | US / USSR · 50/50% → 15/15 | 8 each | Coordinates |
| [Saint-Pierre](../addon/Worlds/MS_Everon_Layers/SaintPierre.layer) | TTDM · `saintpierre-ttdm` | Enabled | 3 | US / USSR / FIA / Survivors · 25% each → 8/8/7/7 | 4 each | Coordinates |
| [Argent Artifact Assault](../addon/Worlds/MS_Everon_Layers/Argent.layer) | TTDM · `argent-ttdm` | Enabled | 1 | Survivors / US · 50/50% → 15/15 | 8 each | Coordinates |
| [islanded in a stream of stars](../addon/Worlds/MS_Everon_Layers/IslandedInAStreamOfStars.layer) | Team Survivor · `islanded-in-a-stream-of-stars-survivor` | Enabled | 1 | US / USSR / FIA · 34/33/33% → 10/10/10 | 5 each | Arena name |
| [sine qua non](../addon/Worlds/MS_Everon_Layers/SineQuaNon.layer) | Individual Survivor · `sine-qua-non-survival` | Enabled | 4 | FFA · 100% → 30 | 15 | Arena name |
| [32 Miles an Hour](../addon/Worlds/MS_Everon_Layers/ThirtyTwoMilesAnHour.layer) | Last Survivor Race · `thirty-two-miles-an-hour-survival` | Enabled | 4 | FFA · 100% → 30 | 15 | Arena name |
| [mount 2 mount](../addon/Worlds/MS_Everon_Layers/Mount2Mount.layer) | Race · `mount-2-mount` | Enabled | 4 | FFA · 100% → 30 | 15 | Arena name |
| [The Fast and the Tyrannous](../addon/Worlds/MS_Everon_Layers/TheFastAndTheTyrannous.layer) | Race · `the-fast-and-the-tyrannous-race` | Enabled | 4 | FFA · 100% → 30 | 15 | Arena name |
| [it's better than i ever even knew](../addon/Worlds/MS_Everon_Layers/ItsBetterThanIEverEvenKnew.layer) | Race · `its-better-than-i-ever-even-knew-race` | Enabled | 4 | FFA · 100% → 30 | 15 | Arena name |
| [it's like i'm living in my favorite movie!](../addon/Worlds/MS_Everon_Layers/FavoriteMovie.layer) | Race · `favorite-movie-race` | Enabled | 4 | FFA · 100% → 30 | 15 | Somewhere over the sea |
| [Duck Down](../addon/Worlds/MS_Everon_Layers/DownDuck.layer) | Race · `duck-down` | Disabled | 4 | FFA · 100% → 30 | 15 | Arena name |
| [Adelaide, Bismarck, Chase](../addon/Worlds/MS_Everon_Layers/ABC.layer) | Team Race · `abc` | Disabled | 1 | US / USSR · 50/50% → 15/15 | 8 each | Arena name |

- **Entry splash.** Both Vanilla matchups share the [Vanilla image](../addon/UI/Textures/LoadingScreens/MS_Vanilla_UI.png).
  Skau Point, Islanded in a Stream of Stars, Sine Qua Non, Duck Down, 32 Miles an Hour,
  Mount-2-Mount, The Fast and the Tyrannous, Favorite Movie and
  [ABC](../addon/UI/Textures/LoadingScreens/MS_ABC_UI.png) each use their own image.
  Other matchups use the round's pick from **Server Join Images** on the world root,
  currently just the [airfield painting](../../MilSlopCore/addon/UI/Textures/LoadingScreens/MS_MatchEntry_UI.png).
  [Loading screen rules](../../MilSlopCore/docs/AggressiveLoitering/systems/ui/lifecycle-splash/README.md)
- **Loading location.** Coordinates means the card has no authored name line.
  Coordinates and date/time still appear.
  [Card rendering](../../MilSlopCore/addon/Scripts/Game/Runtime/MS_HostComponent.c)
- **Opening text.** Both Vanilla matchups, `islanded-in-a-stream-of-stars-survivor`,
  `sine-qua-non-survival`, `the-fast-and-the-tyrannous-race` and
  `thirty-two-miles-an-hour-survival` have authored story layouts.
  [Start messages](../addon/UI/layouts/StartMessages)
- The Catalina race (`its-better-than-i-ever-even-knew-race`) requires one connected human to start.

## 128-player validation

There is no recorded 128-human combat start for any indexed arena or matchup.
The [Core load case](../../MilSlopCore/docs/product/TEST_STRATEGY.md#required-population-cases)
uses 126 bots and one human observer.

On 2026-11-27 the dedicated placement probe queued 128 warm-up characters at
once and timed the last body created. Each comparison used the same polygon
and spacing on a fresh server capped at 60 FPS. One second after the final
body appeared, all 128 were standing at full health inside the active area.

The stock infantry profile specifies 1.25 m between centers. For the warm-up
characters, the smallest spacing that cleared every tested approach was 1.028 m.
The probe alternated the two staging prefabs across six sites per area. It
checked native clearance every half degree, to the nearest millimetre, both
immediately after creation and after settling. At 1.027 m an oblique approach
on the beach still failed.

| Warm-up area | Enabled matchups | 128-human result | Previous time to 128 bodies | Updated time, two runs |
| --- | ---: | --- | ---: | ---: |
| `WarmUpArea_1` | 6 | Unverified | 3.367 s | 1.502–1.566 s |
| `WarmUpArea_2` | 1 | Unverified | 3.546 s | 1.477–1.493 s |
| `WarmUpArea_3` | 1 | Unverified | 3.981 s | 1.607–1.619 s |
| `WarmUpArea_4_FFA` | 6 | Unverified | 3.773 s | 1.575–1.605 s |

The eight updated waves completed without rescheduling a placement request.
Area 1's saved beach polygon covers 5,635 m². On its original 457 m² footprint
the previous solver placed 119 bodies by the 60-second cutoff. The updated
solver placed all 128 in 1.538 s and 1.548 s there.

### Initial infantry placement

On 2026-11-27, dedicated Everon servers running `b47c04c6b` queued 128
synthetic human requests in one opening wave. Each test used the matchup's
team ratios, spawn areas, combat character prefabs and 1.25 m infantry
clearance floor. The test world allowed 128 players and omitted backfill bots.
Times run from submission to creation of the last body. In every completed
wave, all 128 bodies were at full health inside the arena and any selected
team region one second later. Client possession was outside the probe.

| Matchup | Infantry per team in faction order above | Time to 128 bodies |
| --- | --- | ---: |
| Vanilla TTDM | 44 / 42 / 42 | 4.825 s |
| Vanilla Fort KOTH | 44 / 42 / 42 | 4.879 s |
| Pils TTDM | 44 / 42 / 42 | 8.787 s |
| Pils Dock KOTH | 64 / 64 | 3.433 s |
| Skau Point TTDM | 64 / 64 | 5.115 s with the VoroDeploy terrain cache (`0cb30c6f`) |
| Saint-Pierre TTDM | 32 / 32 / 32 / 32 | 2.960 s |
| Argent Artifact Assault TTDM | 64 / 64 | 4.355 s |
| islanded in a stream of stars | 44 / 42 / 42 | 3.200 s |
| sine qua non | 128 FFA | 3.550 s |
| Adelaide, Bismarck, Chase (disabled, infantry on ship decks) | 64 / 64 | 7.595 s |

Skau Point's USSR side placed all 64 within 2.8 s on both original runs. The US
side repeatedly exhausted VoroDeploy's physical validation budget in its
designated opening zone. It placed 31 of 64 by 100 s on the first run.
The second run placed all 128 in 93.785 s.
In two test runs, the US search sampled fresh points across that same zone.
All 64 US bodies landed inside it, and the full 128-body wave completed in
4.385 s and 4.399 s with the usual spacing and final placement checks.
A separate test opened all four existing US zones for the initial wave
and placed all 128 in 3.571 s.

The opening infantry search now tries another point in the same zone when a
4 m cell has yielded water, steep ground or a fixed obstacle. In a fresh
Skau Point comparison, time to the last body fell from 26.119 s to 5.115 s
and failed US placement attempts fell from 136 to 10. All 64 per side were
at full health inside their designated zones. Two additional runs with
per-attempt performance logging took 5.150 s and 5.229 s with the cache.
The corresponding control runs took 18.454 s and 11.482 s.

## Remaining

### Shared

- [ ] Validate warm-up admission and possession with 128 connected humans in
  each area used by the release rotation.
- [ ] Validate the 128-human combat start for each arena and matchup in the
  release rotation. Record the revision, connected count, controlled bodies
  and last successful possession time.
- [ ] Confirm that coordinate-only loading cards are intentional for Vanilla
  TTDM and Fort KOTH, Pils TTDM and Dock KOTH, Skau Point, Saint-Pierre,
  Argent Artifact Assault, islanded in a stream of stars, and sine qua non.
- [ ] Align the [Workshop listing](WORKSHOP.md) with the release rotation. The
  draft omits Argent, Pils Dock KOTH, 32 Miles an Hour and the ordinary races.
- [ ] Record a passing [Everon release gate](RUNTIME_VALIDATION.md#release-gate)
  for the release revision.

### Matchups

- [ ] `pils-ttdm` and `pils-dock-koth`. Run the hosted spawn-region checks.
  [Pils validation](arenas/Pils/README.md#validation)
- [ ] `pils-dock-koth`. Verify US bots can reach the shore objective from the
  ship-facing gangway. [Known issue](arenas/Pils/README.md#known-issue)
- [ ] `favorite-movie-race`. Verify 128-human staging and release with the
  authored Cessna formation. [Starting pads](../addon/Worlds/MS_Everon_Layers/FavoriteMovie.layer)
- [ ] `duck-down`. Finish the native road-network crash verification before
  enabling it. [Duck Down notes](../README.md)

## Make-ready template

Copy only the open checks under the owning matchup or shared section. Remove
each check when complete, and remove a matchup's **Remaining** entry when it
has no open work. Keep recorded results in the index.

```markdown
### Matchup ID

- [ ] Verify the arena display name and loading location. Confirm a custom
  splash or the shared default, and check any authored opening text in-game.
- [ ] Confirm intended factions, human seat ratios, minimum players,
  and bot ratios at the intended host capacity.
- [ ] Verify the saved arena, gameplay rules, warm-up and round timing in a
  hosted match through results, cleanup and the next match.
- [ ] Validate the warm-up area and combat start at 128 humans. Record the
  revision, occupancy, last possession time and result.
- [ ] Resolve outstanding defects and record the applicable release checks.
```
