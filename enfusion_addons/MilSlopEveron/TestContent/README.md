# Mil Slop Test Content

Unpublished worlds and resources for observing production Mil Slop behavior.
This project depends on Mil Slop Everon, Shootin' Seats tests and the base game.

## Worlds

- `Open-World-MS_EveronShootingSeats.cmd` opens a test world with the cargo
  and transport pickups and both Suburbans in the front row. They use the
  [built-in profiles](../../ShootinSeats/README-TECHNICAL.md#in-shootin-seats).
  The Suburbans' rear windows slide toward the back.
- `MS_S105ShootingSeats` starts in manual mode. Tap Z in a passenger seat when
  the door check hint appears to test the keyboard binding and adjacent door.
  Enable the car's `MS_S105ShootingSeatTestComponent` for automatic checks of
  free-look seat transfers, the door action, entry, exit, weapon draw and rider
  placement. Disable Play from camera position to use the authored spawn.
- The seat checks share the vehicle lineup with [Shootin' Seats](../../ShootinSeats/README-TECHNICAL.md).
  `Test-MS_S105DoorKey.cmd` starts muted Workbench Play
  directly. In the stock S105, tap Z after the door check hint. The result shows
  whether the bound action fired and only the adjacent door moved. Tap again to
  close it. The driver's seat provides a stock comparison for the three passengers.
  `Test-MS_S105ShootingSeats.cmd` runs muted on a listen host and a connected
  player. It checks all nine first-person seat prompts and triggers the named
  door action from each passenger seat. Look for `MS_S105_SHOOTING_TEST` in each peer's log.
- `Test-MS_S105SingleX.cmd` compares a single Get Out action in each parked S105
  passenger seat with the same seat on a stock control car. It checks the exit
  animation, the adjacent door, and where the rider ends up.
  `Test-MS_S105SingleXKeyboard.cmd` runs the same comparison with a physical X tap at each prompt.
- `Test-MS_EnclosedSeatChecks.cmd` checks first-person transfers on the listen
  host and connected player, including all six directed passenger pairs on
  the open, short-canvas and long-canvas M998 and the M1025. The five covered
  layouts also check boarding, the door key and a single Get Out tap against
  stock seats at each side window or doorway.
- `Test-MS_WindowMelee.cmd` runs the mapped melee action from all three window seats
  in the S105, covered UAZ, both canvas M998s, and the M1025. The muted host and
  connected rider check the struck pane and neighboring glass. Each hardtop pane must
  take the same damage as its stock counterpart from the same melee impact.
- `Test-MS_UH1HSeatTransfers.cmd` runs ten first-person free-look transfers in the parked UH-1H. It checks the selected interior action and the seat actually occupied on arrival, including both cockpit seats. From each of the eight cabin seats, it also checks that two taps of the door action move only the adjacent sliding door and return it to its starting position.
- `MS_WaterNavigation` is a playable 5.3 km Catalina race with two bots and no
  intermediate checkpoints. Nine orders alternate Direct and CBM through long
  legs, slaloms, a hairpin and the return to the finish. Throttle stays at 50%
  and the race has a 15-minute limit. Edit each order's child sequence with the
  production waypoint tools. `Open-World-MS_WaterNavigation.cmd` opens the race; Play starts
  it with the normal race HUD, water spawns and respawns from the start.
- `MS_WaterNavigationSequence` retains the isolated sequence regression.
  `Open-World-MS_WaterNavigationSequence.cmd`, then Play, runs its 26 checks
  in about 30 seconds and logs `MS_WATER_NAV_TEST event=done`.
- `MS_PhysicsContacts` isolates dynamic/kinematic contacts, pair exclusions,
  and repeated body replacement. Tune its `ContactTest` entity in Workbench.
- `MS_MacGuffinTest` spawns one
  [MacGuffin](../../MilSlopCore/docs/systems/macguffin/README.md) beside the
  spawn point, with a capture zone on the ground and another riding a jeep.
  Select `MS_MacGuffinTestConfigurator` to swap the ground smoke, glow, or
  carried effect. Its ground smoke uses `MS_MacGuffinGroundSmoke.ptc`, which
  you can edit independently of the carried trail in Particle Editor. Edit
  `MS_MacGuffinLight.ptc` there to tune the light. Press Play, then equip
  and drop the item to compare both states.
- [Ship spawns](Worlds/Testing/MS_ShipSpawns/README.md) exercises faction
  deployment and respawn on moving Adelaides replaced each round, with bots enabled.
- [Saint-Pierre beached ship](Worlds/Testing/MS_SaintPierreBeach/README.md) puts
  the Saint-Pierre ship where it lands on the beach, alive and without a match,
  and logs what the grounded hull costs.
- [Weather authoring](Worlds/Testing/MS_WeatherAuthoring/README.md) previews native
  weather configs and Mil Slop transitions with fixed lighting, vegetation, and
  distance references.

- [Survivors tint preview](Worlds/Testing/MS_SurvivorsTintPreview/README.md)
  keeps all 24 combat presets lined up with original/navy A/B pairs and
  a normal walk-around player view. No custom test UI or camera controls.
- [Faction content preview](Worlds/Testing/MS_FactionContentPreview/README.md)
  cycles Core's real Survivors catalog and Everon's unarmed warm-up characters, with a
  native-spawned local observer and per-subject affiliation/weapon diagnostics.
- [Score HUD fit validation](Worlds/Testing/MS_ScoreHUDFitValidation/README.md)
  cycles the production layout through two through six cells and five-digit
  scores. Its scores are synthetic; it does not validate the backend.
- [Everon runtime validation](../docs/RUNTIME_VALIDATION.md#ms-rv-runtime-001---shared-curtain-lookup-and-host-rotation)
  is Everon plus the loaded-world scenario checks that
  `enfusion_addons/MilSlopEveron/tools/Assert-EveronRuntime.ps1` requires.
- These checks have their own pages:
  [startup validation](Worlds/Testing/MS_StartupValidation/README.md),
  [arena geometry](Worlds/Testing/AL_ArenaGeometryValidation/README.md),
  [identity color](Worlds/Testing/MS_IdentityColorValidation/README.md),
  [warm-up presentation](Worlds/Testing/MS_WarmupPresentationValidation/README.md),
  [Montique lift](Worlds/Testing/MS_MontiqueLiftExperiment/README.md) and
  [OnePointZeroOne](../../MilSlopCore/docs/systems/one-point-zero-one/validation.md).

Every other world opens with its `tools/Open-World-*.cmd`.

`tools/Run-MS_MatchCheck.cmd` checks each enabled matchup once in a shuffled
cycle, with the burn-in server below hosting and this PC connected. It waits for
the client before selecting the first match and stops at the first host failure.
Edit `Prefabs/Testing/MS_BurnInSettings.et` in Workbench to tune its timings:
a 10-second warm-up, long enough to stage the client; zero start, splash,
result and race-finish waits, and one-second live rounds by default.
Favorite Movie gets at least ten seconds and uses the base armed Cessna.
The connected pilot must maintain at least 30 m/s along the launch heading
and stay within 10 m of launch altitude or higher for the first five seconds.
A missing client result fails the check. Weather
and sea transitions are immediate and their periods are shortened to fit;
multiple periods require at least one second each.
These changes affect only the temporary test world. Survivor uses the live
timer instead of wall progress.
Disabled matchups stay disabled.

`tools/Run-MS_BurnIn.cmd` burns in the production rotation with a dedicated
server on a Linux host reached by SSH and the game on this PC. A temporary copy of MS_Everon plays
every enabled matchup twice in shuffled cycles with 31 bots beside the PC's
client. The runner copies changed add-ons to the host's `~/reforger/burnin`, updates
its server build to match this PC's, waits for the client before selecting
the first match, and stops both peers when the rotation ends. Burn-in and match
checks keep the temporary world loaded throughout the rotation. The runner needs
the SSH alias `linux-test` pointing at the host, its
`~/reforger/server` and steamcmd install, and a current `resourceDatabase.rdb` in
each local add-on, which Workbench writes. Logs and `summary.txt` go to
`%LOCALAPPDATA%\Mil Slop\burn-in`.
`slowdowns.log` groups both peers' timings by match sequence and phase. Each
five-second window includes a baseline or slowdown average. Windows averaging
25 ms per frame or containing a frame of at least 100 ms also show that
window's slowest frame. `lead` names a scope accounting for at least half the
frame time, or `unattributed`. Compare steps per frame and physics time per step
with deck-ragdoll updates, hull motion and low-gravity collider lookups.
`sim_to_post_ms` includes physics integration and the entity simulation callbacks
between the two deck hooks. Hull contact counts, the busiest hull and the deepest
observed contact identify the objects involved. Each `after_<point>_ms` is the
time from that engine update point to the next point the tracer observes, so
together they sum to `frame_ms`. The span that ends a frame also covers the
time between frames, such as waiting for `-maxFPS`. The engine's simulation,
render and GPU timings can identify a lead on a window average. A peak gets a
`timed_op` when a logged spawn search or smoke layout occupied at least half of
that same frame on that peer.
A round counts at retirement if this PC stayed connected from live play through
the result and teardown. Losing this PC ends the run and preserves earlier
completions. Use `Stop-MS_BurnIn.cmd` for an intentional stop (`STOPPED`, exit
code 2). An interrupted match has a `Retry-Match.cmd` in its session directory
that runs that matchup once in a fresh session with the same bot count and
full-length or quick timing mode. A pass requires logs from both peers
without host failures or unsupported runtime destructibles. Other runtime
diagnostics are reported for review and do not change the verdict.
`tools/Run-MS_BurnIn-FourCycles.cmd` runs the same enabled rotation four times.
`tools/Run-MS_BurnIn-Visuals.cmd` runs it with the client's view replaced by a
camera 25 m above the highest surface at each arena's centre, turning clockwise
once every **Camera Turn Seconds** of `MS_BurnInSettings`. It faces north when
`server_s` is a multiple of that time.

`tools/Run-MS_ScenarioReload.cmd` runs two quick rotations. The world root's
**Matches Between Reloads** must trigger a reload before the final match.
Each world must reach live play on both peers, the client must regain a character,
and the next world must have no surviving sampled entities or stale ownership
and authoring entries. `MS_SCENARIO_RELOAD` logs record production decisions and
restored state; `MS_RELOAD` records the test observer's worlds and entity samples.
These checks do not establish that every native subsystem or allocation resets.
The ordinary runtime-error gate still applies to reload runs.

`tools/Run-MS_ScenarioReloadRecovery.cmd` limits that run to SkauPoint and
Saint-Pierre, twice each, with three bots. The temporary world reloads after two matches.
It ignores the first readiness report in each world, requires a retry within
ten seconds, and verifies that an older epoch cannot acknowledge the new world.
The test reports a recovery verdict for every loaded world.

While a burn-in runs, any other PC on the network with Steam and Arma
Reforger can join it with the `Join-MS_BurnIn.cmd` that the runner's
output links on the host's share (`http://<host>:2080/`). It downloads the
server's add-ons and world, then starts the game. Each extra player takes the
seat of one team bot.

The [match ownership procedure](../../MilSlopCore/docs/systems/match-ownership/validation.md)
uses the production Everon world with a CLI-only server/client observer. It
checks registry disposal, logical group membership, unrelated entity survival,
and delayed spawn rejection across match rotation.

The [arena construction extension](../../MilSlopCore/docs/systems/arena-content/validation.md)
adds authored prefab placements, repeats the same venue and cancels a partial
fourth build. Enable it with the ownership runner's `-ArenaContent` switch.

The same procedure describes `Invoke-MSArenaContentAcceptance.ps1`, which runs
late-join, authoring and runtime rejection, timeout recovery, and a visible
session for an attended movement and interaction check.

The arena isolation regression runs three native rounds (Vanilla, Pils,
Vanilla) with unused arenas still authored in the temporary world. It checks
source-original removal, warm-up/combat exclusivity, and authority and client
cleanup. It also runs receipt-pairing cases, including ambiguous overrides and
stale receipts.
Use an unused session directory outside the repository and leave UDP port 2001
free; the runner stops only the processes it starts:

```powershell
& ./enfusion_addons/MilSlopEveron/TestContent/tools/Invoke-MSArenaIsolationValidation.ps1 -SessionDirectory C:/Temp/ms-arena-isolation
```

`-PrepareOnly` creates the temporary world copies without launching either
peer. Clients open full screen by default; `-ShowClient:$false` hides them. Recheck existing
logs with `Read-MSArenaIsolationValidation.ps1 -SessionDirectory <directory>`.
For arena Preview, use the opt-in flag and checks in the
[Workbench preview guide](../docs/WORKBENCH_PREVIEW.md).
These checks cover content after startup retirement; they do not assert that
inactive authored objects were never initially instantiated by the engine.
