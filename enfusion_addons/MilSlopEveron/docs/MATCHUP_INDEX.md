# Everon matchup index

`MS_Everon` authors 14 arenas and 16 matchups.
The [world](../addon/Worlds/MS_Everon_Layers/default.layer) defaults to 30 seats.
[Server settings](../README.md#server-settings) can override capacity and matchups.
See the [Workshop listing](WORKSHOP.md) for the player-facing rotation and the
[release gate](RUNTIME_VALIDATION.md#release-gate) for validation requirements.

## Matchups

Arena names below are the authored display names. Ratios are listed in
faction order.
[Team capacity rules](../../MilSlopCore/addon/Scripts/Game/Teams/MS_TeamPopulationPolicy.c)

| Arena | Matchup | Warm-up area | Factions · ratio | Loading location |
| --- | --- | ---: | --- | --- |
| [Vanilla](../addon/Worlds/MS_Everon_Layers/Vanilla.layer) | TTDM · `vanilla-ttdm` | 1 | US / USSR / FIA · 34/33/33% | Vanilla TDM |
| Vanilla | Fort KOTH · `vanilla-fort-koth` | 1 | US / USSR / FIA · 34/33/33% | Vanilla KoTH |
| [Pils](../addon/Worlds/MS_Everon_Layers/Pils.layer) | TTDM · `pils-ttdm` | 1 | US / USSR / FIA · 34/33/33% | Pils |
| Pils | Dock KOTH · `pils-dock-koth` | 2 | US / USSR · 50/50% | Pils - King of the Ruin |
| [Skau Point](../addon/Worlds/MS_Everon_Layers/SkauPoint.layer) | TTDM · `skaupoint-timed-team-deathmatch` | 2 | US / USSR · 50/50% | Skau Point Recreation Area |
| [Saint-Pierre](../addon/Worlds/MS_Everon_Layers/SaintPierre.layer) | TTDM · `saintpierre-ttdm` | 3 | US / USSR / FIA / Survivors · 25% each | Saint-Pierre |
| [Argent Artifact Assault](../addon/Worlds/MS_Everon_Layers/Argent.layer) | TTDM · `argent-ttdm` | 2 | Survivors / US · 50/50% | Argent Artifact Assault |
| [islanded in a stream of stars](../addon/Worlds/MS_Everon_Layers/IslandedInAStreamOfStars.layer) | Team Survivor · `islanded-in-a-stream-of-stars-survivor` | 1 | US / USSR / FIA · 34/33/33% | Islanded in a Stream of Stars |
| [sine qua non](../addon/Worlds/MS_Everon_Layers/SineQuaNon.layer) | Individual Survivor · `sine-qua-non-survival` | 4 | FFA · 100% | Sine Qua Non |
| [32 Miles an Hour](../addon/Worlds/MS_Everon_Layers/ThirtyTwoMilesAnHour.layer) | Last Survivor Race · `thirty-two-miles-an-hour-survival` | 4 | FFA · 100% | The 37th Annual Harvest Fest Kart Race and BBQ |
| [mount 2 mount](../addon/Worlds/MS_Everon_Layers/Mount2Mount.layer) | Race · `mount-2-mount` | 4 | FFA · 100% | Mount-2-Mount |
| [The Fast and the Tyrannous](../addon/Worlds/MS_Everon_Layers/TheFastAndTheTyrannous.layer) | Race · `the-fast-and-the-tyrannous-race` | 4 | FFA · 100% | The Fast and the Tyrannous |
| [it's better than i ever even knew](../addon/Worlds/MS_Everon_Layers/ItsBetterThanIEverEvenKnew.layer) | Race · `its-better-than-i-ever-even-knew-race` | 4 | FFA · 100% | It's Not an Airboat |
| [it's like i'm living in my favorite movie!](../addon/Worlds/MS_Everon_Layers/FavoriteMovie.layer) | Race · `favorite-movie-race` | 4 | FFA · 100% | Somewhere over the sea |
| [Duck Down](../addon/Worlds/MS_Everon_Layers/DownDuck.layer) | Race · `duck-down` | 4 | FFA · 100% | Duck Down |
| [Adelaide, Bismarck, Chase](../addon/Worlds/MS_Everon_Layers/ABC.layer) | Team Race · `abc` | 2 | US / USSR · 50/50% | Adelaide. Bismarck. Chase! |

- **Entry splash.** Both Vanilla matchups share the [Vanilla image](../addon/UI/Textures/LoadingScreens/MS_Vanilla_UI.jpg).
  Both Pils matchups share the [Pils image](../addon/UI/Textures/LoadingScreens/MS_Pils_UI.jpg).
  Skau Point, Saint-Pierre, [Argent Artifact Assault](../addon/UI/Textures/LoadingScreens/MS_Argent_UI.jpg),
  Islanded in a Stream of Stars, Sine Qua Non, Duck Down, 32 Miles an Hour,
  Mount-2-Mount, The Fast and the Tyrannous,
  It's better than i ever even knew, Favorite Movie and
  [ABC](../addon/UI/Textures/LoadingScreens/MS_ABC_UI.jpg) each use their own image.
  Other matchups use the round's pick from **Server Join Images** on the world root.
  [Loading screen rules](../../MilSlopCore/docs/AggressiveLoitering/systems/ui/lifecycle-splash/README.md)
- **Loading location.** Each card shows the location listed above alongside
  coordinates and the in-game date and time.
  [Card rendering](../../MilSlopCore/addon/Scripts/Game/Runtime/MS_HostComponent.c)
- **Opening text.** Both Vanilla matchups share a start message. The two Pils
  matchups and mount 2 mount have no layout override in their arena layers.
  [Start messages](../addon/UI/layouts/StartMessages)
- **Pils Dock KOTH.** US bots remain aboard Adelaide. USSR bots head for
  the shore objective. See the [Pils setup](arenas/Pils/README.md#dock-koth).
- The Catalina race (`its-better-than-i-ever-even-knew-race`) requires one connected human to start.

## Remaining

### Shared

- [ ] Validate warm-up admission and possession with 128 connected humans in
  each area used by the release rotation.
- [ ] Validate the 128-human combat start for each arena and matchup in the
  release rotation. Record the revision, connected count, controlled bodies
  and last successful possession time.

### Matchups

- [ ] `favorite-movie-race`. Verify 128-human staging and release with the
  authored Cessna formation. [Starting pads](../addon/Worlds/MS_Everon_Layers/FavoriteMovie.layer)

## Make-ready template

Copy only the open checks under the owning matchup or shared section. Remove
each check when complete, and remove a matchup's **Remaining** entry when it
has no open work.

```markdown
### Matchup ID

- [ ] Verify the arena display name and loading location. Confirm a custom
  splash or the shared default, and check any authored opening text in-game.
- [ ] Confirm intended factions, human seat ratios, minimum players,
  and bot share at the intended host capacity.
- [ ] Verify the saved arena, gameplay rules, warm-up and round timing in a
  hosted match through results, cleanup and the next match.
- [ ] Validate the warm-up area and combat start at 128 humans. Record the
  revision, occupancy, last possession time and result.
- [ ] Resolve outstanding defects and record the applicable release checks.
```
