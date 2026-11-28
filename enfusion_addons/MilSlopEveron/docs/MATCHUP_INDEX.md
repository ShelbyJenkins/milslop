# Everon matchup index

`MS_Everon` authors 14 arenas and 16 matchups. Fourteen matchups are enabled.
The [world](../Worlds/MS_Everon_Layers/default.layer), [mission](../Missions/MS_Everon.conf)
and [host image](../../../../EnfusionMods/tools/MilSlop/hosting/image/settings.env) each set
the human cap to 30.

## Matchups

Arena names below are the authored display names. Ratios and derived human
seats are listed in faction order. Bot slots and backfill caps are per faction.
All listed bot counts and caps fit their faction's seat share at 30.
[Team capacity rules](../../MilSlopCore/Scripts/Game/Teams/MS_TeamPopulationPolicy.c)

| Arena | Matchup | Rotation | Warm-up | Factions · ratio → seats | Bot slots / backfill cap | Loading location |
| --- | --- | --- | ---: | --- | --- | --- |
| [Vanilla](../Worlds/MS_Everon_Layers/Vanilla.layer) | TTDM · `vanilla-ttdm` | Enabled | 1 | US / USSR / FIA · 34/33/33% → 10/10/10 | 7/7 each | Coordinates |
| Vanilla | Fort KOTH · `vanilla-fort-koth` | Enabled | 1 | US / USSR / FIA · 34/33/33% → 10/10/10 | 7/7 each | Coordinates |
| [Pils](../Worlds/MS_Everon_Layers/Pils.layer) | TTDM · `pils-ttdm` | Enabled | 1 | US / USSR / FIA · 34/33/33% → 10/10/10 | 7/7 each | Coordinates |
| Pils | Dock KOTH · `pils-dock-koth` | Enabled | 1 | US / USSR · 50/50% → 15/15 | 7/7 each | Coordinates |
| [Skau Point](../Worlds/MS_Everon_Layers/SkauPoint.layer) | TTDM · `skaupoint-timed-team-deathmatch` | Enabled | 2 | US / USSR · 50/50% → 15/15 | 9/9 each | Coordinates |
| [Saint-Pierre](../Worlds/MS_Everon_Layers/SaintPierre.layer) | TTDM · `saintpierre-ttdm` | Enabled | 3 | US / USSR / FIA / Survivors · 25% each → 8/8/7/7 | 7/7 each | Coordinates |
| [Argent Artifact Assault](../Worlds/MS_Everon_Layers/Argent.layer) | TTDM · `argent-ttdm` | Enabled | 1 | Survivors / US · 50/50% → 15/15 | 7/7 each | Coordinates |
| [islanded in a stream of stars](../Worlds/MS_Everon_Layers/IslandedInAStreamOfStars.layer) | Team Survivor · `islanded-in-a-stream-of-stars-survivor` | Enabled | 1 | US / USSR / FIA · 34/33/33% → 10/10/10 | 7/7 each | Coordinates |
| [sine qua non](../Worlds/MS_Everon_Layers/SineQuaNon.layer) | Individual Survivor · `sine-qua-non-survival` | Enabled | 4 | FFA · 100% → 30 | 12/12 | Coordinates |
| [32 Miles an Hour](../Worlds/MS_Everon_Layers/ThirtyTwoMilesAnHour.layer) | Last Survivor Race · `thirty-two-miles-an-hour-survival` | Enabled | 4 | FFA · 100% → 30 | 3/3 | Arena name |
| [mount 2 mount](../Worlds/MS_Everon_Layers/Mount2Mount.layer) | Race · `mount-2-mount` | Enabled | 4 | FFA · 100% → 30 | 8/8 | Arena name |
| [The Fast and the Tyrannous](../Worlds/MS_Everon_Layers/TheFastAndTheTyrannous.layer) | Race · `the-fast-and-the-tyrannous-race` | Enabled | 4 | FFA · 100% → 30 | 3/3 | Arena name |
| [it's better than i ever even knew](../Worlds/MS_Everon_Layers/ItsBetterThanIEverEvenKnew.layer) | Race · `its-better-than-i-ever-even-knew-race` | Enabled | 4 | FFA · 100% → 30 | 0/7 | Arena name |
| [it's like i'm living in my favorite movie!](../Worlds/MS_Everon_Layers/FavoriteMovie.layer) | Race · `favorite-movie-race` | Enabled | 4 | FFA · 100% → 30 | 7/7 | Arena name |
| [Duck Down](../Worlds/MS_Everon_Layers/DownDuck.layer) | Race · `duck-down` | Disabled | 4 | FFA · 100% → 30 | 8/8 | Arena name |
| [Adelaide, Bismarck, Chase](../Worlds/MS_Everon_Layers/ABC.layer) | Team Race · `abc` | Disabled | 1 | US / USSR · 50/50% → 15/15 | 7/7 each | Arena name |

- **Entry splash.** Duck Down uses its own image. The other 15 matchups use
  the shared Race Day image. Everon Herald is the return-to-warm-up image.
  [Loading screen rules](../../MilSlopCore/docs/AggressiveLoitering/systems/ui/lifecycle-splash/README.md)
- **Loading location.** Coordinates means the card has no authored name line.
  Coordinates and date/time still appear.
  [Card rendering](../../MilSlopCore/Scripts/Game/Runtime/MS_HostComponent.c)
- **Opening text.** `islanded-in-a-stream-of-stars-survivor`,
  `sine-qua-non-survival`, `the-fast-and-the-tyrannous-race` and
  `thirty-two-miles-an-hour-survival` have authored story layouts.
  [Start messages](../UI/layouts/StartMessages)
- **Roster exceptions.** `its-better-than-i-ever-even-knew-race` requires two
  humans. Its inherited seven-seat backfill cap has zero replacement slots to fill.

## 128-player validation

There is no recorded 128-human combat start for any indexed arena or matchup.
The [Core load case](../../MilSlopCore/docs/product/TEST_STRATEGY.md#required-population-cases)
uses 126 bots and one human observer.

| Warm-up area | Enabled matchups | 128-human result | Placement evidence |
| --- | ---: | --- | --- |
| `WarmUpArea_1` | 6 | Unverified | One-off dedicated probe on 2026-11-27. Authored polygon placed 35 of 128 synthetic bodies in 30 seconds. A temporary 4,415 m² footprint with frame-paced retries placed 128 in 3.9 seconds. All 128 were alive and inside one second later. |
| `WarmUpArea_2` | 1 | Unverified | No 128-body placement result recorded. |
| `WarmUpArea_3` | 1 | Unverified | No 128-body placement result recorded. |
| `WarmUpArea_4_FFA` | 6 | Unverified | No 128-body placement result recorded. |

## Remaining

### Shared

- [ ] Validate warm-up admission and possession with 128 connected humans in
  each area used by the release rotation. For area 1, recheck placement on
  the saved release footprint and retry policy.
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
  authored 36-slot Cessna formation. [Formation](../README.md)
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
  replacement bot counts, and backfill caps at the intended host capacity.
- [ ] Verify the saved arena, gameplay rules, warm-up and round timing in a
  hosted match through results, cleanup and the next match.
- [ ] Validate the warm-up area and combat start at 128 humans. Record the
  revision, occupancy, last possession time and result.
- [ ] Resolve outstanding defects and record the applicable release checks.
```
