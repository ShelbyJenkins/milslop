# Survivor

Survivor awards living participants outside the wall's dangerous inner area.
It shares Mil Slop's warm-up, placement, roster, timer, and spectator services.
Everon's islanded in a stream of stars is its first authored arena.
`MS_SurvivalOutcome` also supplies the vehicle survival variant's completion
rules. `MS_SurvivalPresentationComponent` owns both modes' replicated HUD and
results; deployment, respawns and boundary eligibility stay with each mode.

Add `MS_Matchup_Survivor.et` to an arena. The world assembly must include
`GameMode_MilSlop_Survivor.et` in its game-mode ancestry.
The component's faction character list supplies equipped bots. The shared
Survivor game-mode prefab also supplies its automatic fallback camera.

Configure the matchup in Workbench:

| Setting | Behavior |
| --- | --- |
| Winner scope | Teams deduplicates survivors by team; Individuals awards participant identities. Individuals requires one self-hostile FFA pool. |
| Last contenders | Zero waits until round end and permits multiple winners. One ends when one individual/team remains; higher values allow several. Living characters and eligible pending respawns count as contenders. |
| Allow respawns | Enables replacements while the assigned team has spawn space ahead of the wall. Disable for battle royale. |
| Respawn seconds | Delay before a replacement can spawn. |
| Finish with wall | Uses the moving straight wall's actual remaining travel time, including a speed ramp and its constant-speed remainder. Otherwise the shared matchup time limit applies. |
| Survivor / Testing / Evacuation | Test-only teleport from the bot convene marker to a terrain-snapped destination beyond the final wall. Disabled by default and in islanded in a stream of stars. |
| Bot objective | Use the default Bot Convene child to gather on foot, or disable it and add `MS_BotBoardVehicle.et` beneath the matchup to approach and board a vehicle, or `MS_BotWalkAboard.et` to walk onto a stopped vehicle's deck. |

The shared [Board Vehicle marker](../../../README.md#bot-boarding-objective)
selects eligible vehicles and seat roles in Workbench. The islanded in a stream of stars arena allows
passengers only. Player-controlled bodies and bots reserved for takeover are
excluded. Takeover, evacuation and round end cancel pending boarding orders.

Last-contender completion requires at least one living participant on the safe
side. Pending respawns alone cannot win. The round also ends when nobody is
alive or eligible to respawn. Expiry closes respawns, kills living participants
inside the dangerous area, and collects only living survivors outside it.
Team results contain team keys. Individual results contain participant IDs.
If the wall stops or its publisher becomes unavailable, Survivor scores against
the last valid boundary for this matchup. A wall-timed round keeps its last
published deadline, or uses the matchup time limit if motion never started.

When nobody remains alive to follow, the fallback camera follows the active
wall at 45 degrees downward toward the safe side, including during results.
No arena camera placement or name is required. Its **Height** is editable on
`MS_Runtime > MS_GameMode > MS_SurvivorWallCamera`; the default is 60 metres,
with the same distance ahead of the wall on the safe side. Terrain and water
determine its height along the route. Each client derives its view from the
replicated wall, while the authority moves the streaming target with it.

Respawn availability comes from VoroDeploy's active session, including its
boundary buffer, standard timing and separate human/bot zone eligibility.
Temporary crowding does not close a spawn route. Consumed regions cannot fall
back to another area; authored zones must use the wait-for-capacity behavior. A player who cannot
respawn, including one whose respawn delay would end after the round clock,
spectates a surviving teammate, including a bot, then an enemy when no
teammate remains. Individual rounds have no teammate preference. Failed bot
placements retry while the slot is eligible. An eligible human whose placement
retries run out spectates and still counts as a contender until the route closes
or the round ends. Only confirmed loss of spawn space closes a team's route.

For individual rounds, set the FFA child's **Spawn Mode** to **Authored Zones**
and place `MS_TeamSpawnZone.et` polygons beneath it. They serve the shared
teamless spawn route without forming allied groups. Higher **Priority** values
are tried first while they meet the full enemy-safety distance; if none do,
VoroDeploy relaxes that preference across the available regions. Each polygon
is intersected with the current safe side. A straight arena using only authored
zones needs no `MS_SpawnAreaStraight` child; omit it to let the zone polygons
define their full footprint. Zones consumed by the wall drop out. Arrange
descending priorities along its path to prefer the nearest surviving band;
priorities remain authored values rather than being recalculated by distance.

A player's first entry into a live round takes over a living bot on their
assigned team when one is available, even after spawn zones close or with
respawns disabled. Native possession preserves the body, position, health,
wounds, equipment, ammunition, and vehicle seat. The bot is reserved during
preload and becomes the player's participant only after possession succeeds;
it cannot also be counted, deleted, or respawned as a managed bot. A failed
handoff leaves the bot available and falls back to ordinary spawn eligibility,
then spectating. AI preserves a disconnected player's body for reclaim even
with respawns disabled or zones closed. After death, only needed bots with an
open respawn route return. Returning participants cannot take another bot, and eliminated
identities remain eliminated across reconnects until the next round.

The existing timer HUD is used without score content. Results use
`UI/layouts/MS_SurvivorResults.layout`. Team rounds list the winning teams, or
`NO SURVIVORS`. Individual rounds show `N OUT OF M MADE IT`, prefixed with
`YOU AND` for a surviving viewer; `M` counts every participant who had a
character that round, bots included.

## Live checks

Use a hosted islanded in a stream of stars session with two connected clients on different
teams and bot backfill enabled. In a temporary world copy, enable only its matchup.

- **SURV-WINNERS:** Leave a member of two teams beyond the final inner boundary
  and one living character inside the danger area. At wall completion the
  inside character dies, only the two surviving teams appear, and each appears
  once. Repeat with no safe survivors and observe `NO SURVIVORS` on both clients.
  In an individual matchup, a safe client sees `YOU AND N OUT OF M MADE IT`
  and the other client `N OUT OF M MADE IT`.
- **SURV-SPAWNS:** Die before and after the wall consumes the assigned team's
  final spawn zone. The first death can respawn; the second cannot. No queued
  spawn may materialize behind the wall or fall back to another team's area.
  Repeat with a humans-only zone remaining after the last bot zone closes:
  humans can respawn, dead bots cannot keep the round alive. A surviving strip
  narrower than the configured overall boundary buffer must close both routes.
- **SURV-SPECTATE:** After losing respawns, observe a human teammate, then a bot
  teammate after the human dies, then an enemy after all teammates die. With
  both a healthy and a blood-depleted spectator body, spectate healthy and
  blood-depleted targets: colour and injury effects must stay clear, including
  when switching to a bot or the fallback camera. In third person, orbit with
  mouse or right stick while the target moves and turns; its aim must not rotate
  the orbit, and nearby walls and terrain must keep the camera outside them.
  Use **Switch camera type** to watch the human's relayed view, then switch back
  to the independent orbit. Switch immediately after changing targets: the orbit
  must keep following until the first camera sample arrives, and the relayed
  view must update even while the target's body is still streaming in.
  Pause menus must stop camera input. Results
  must remain visible over the automatic wall camera when the final target
  dies or disconnects, including during results. Repeat with everyone dying
  together before a spectator target is selected. The next round restores the
  player camera, normal camera controls and injury effects for the new body.
  With no placed fallback cameras, verify a 45-degree downward view following
  the wall on both clients and a client joining during results. Moving or
  rotating the arena must move the fallback route with it. Repeat across match
  rotation, checking streamed scenery and the return to the player camera.
- **SURV-EVACUATION:** Explicitly enable **Survivor / Testing / Evacuation**
  for this check. Reach the pickup area on foot and in a boat seat. Observe
  the temporary transfer before the wall reaches the pier, bots remaining at
  the safe destination, the timer reaching zero with wall completion, and the
  next round starting without old actors or spectator cameras. Disable the
  test teleport afterward and confirm normal play performs no automatic evacuation.
- **SURV-BOARDING:** Use the BoardMontique marker in islanded in a stream of stars and watch bots walk down
  the pier before entering Montique's three couch seats and bunk. Each seat
  must have one occupant; additional bots stay ashore and the helm remains free.
  Observe the seated bodies from a connected client, including after joining
  late. Move the boat beyond Vehicle Range or above Maximum Speed and confirm new
  passengers cannot board. Repeat with a reserved or occupied seat, a destroyed
  boat, cancellation before entry, takeover, evacuation and the next round.
  Free a passenger seat and confirm a waiting bot receives a new Get In order.
  Disable the navmesh rebuild for a comparison; if bots stop short, inspect the Soldiers mesh at the pier
  and its connection to land before increasing the boarding range.
- **SURV-LAST:** With respawns disabled and Last contenders set to one, observe
  early completion for the final surviving team. An individual variant uses
  only the hostile FFA pool and awards the last participant. Also kill every
  participant before expiry and observe immediate completion without winners.
- **SURV-TAKEOVER:** Join a dedicated session after spawn closure with a wounded,
  equipped teammate bot seated in a boat. Confirm the joining client controls
  that exact body in the same seat with unchanged wounds and ammunition, the
  roster counts it once, and no replacement bot appears. Repeat on foot and
  with two simultaneous joiners: each bot can be reserved by only one player.
  Kill the reserved bot, disconnect the joiner, or finish the round during
  preload; no late possession may occur, and surviving bots remain available.
  Fail a request while spawns are open and observe ordinary placement; fail it
  after closure and observe spectating. Reconnect an eliminated player and
  confirm they stay eliminated, then enter normally in the next round.
- **SURV-STAND-IN:** Disconnect a living client with respawns disabled, then
  reconnect with the same account. They reclaim their own living bot even
  after spawn zones close; a new joiner cannot take it. Kill the stand-in and
  reconnect again: the eliminated participant cannot regain a life. Repeat
  with respawns enabled below and above the team's bot threshold, verifying
  that only a needed stand-in respawns while its bot spawn route remains open.
  Repeat after changing equipment, expending ammunition and receiving a bleeding
  wound, including while unconscious: disconnecting must preserve that body's
  state and must not restore equipment, ammunition or health.
