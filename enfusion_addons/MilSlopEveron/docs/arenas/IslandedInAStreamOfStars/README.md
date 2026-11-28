# islanded in a stream of stars

`IslandedInAStreamOfStars.layer` owns the straight-wall arena and its
[Survivor matchup](../../../../MilSlopCore/docs/Modes/Survivor/README.md).
US, USSR and FIA have separate spawn zones. Respawns remain available only
while a team's zones have space on the safe side of the wall.

The round ends at the wall's destination, or when everyone is dead with no
remaining respawn. Every team with a living member outside the dangerous inner
area at expiry wins; remaining characters inside that area die before results.

## Wall and escape route

The intended sweep lasts 12 minutes. It starts slowly, reaches the lighthouse
at 10:30 at 5.5 m/s, then accelerates over the final 700 metres. The angled route
clears the northern land escape. Swimming estimates must include travel from
a valid spawn to the shore as well as the swim; shoreline clearance alone does
not establish an escape.

The arena's Settings child enables [soft contact](https://github.com/ShelbyJenkins/milslop/blob/fc52dd6c69c6f6db6a43467c4f28d95fd8557705/enfusion_addons/RainbowVeil/docs/PRESENTATION.md#soft-contact)
across the curtain. The straight path sets travel direction and distance; its four
point components set the approach and two acceleration segments. Visual Cadence
and Effects Cadence can be tuned independently on the path.
The matchup's Settings child disables optional Rules and Environment effects;
wall forces, contact/crash damage, camera clipping and boundary death remain active.

## Boarding and departure

The matchup's **BoardMontique** child uses Core's `MS_BotBoardVehicle.et` at
the pier. Its **Board Vehicle** controls select the boat, approach ranges and
local navmesh rebuild. Bots first visit Bot Convene, then approach the pier
marker and receive native passenger Get In orders. The boat's AI entry point
beside its port aft quarter must meet the pier navmesh, and that navmesh must
connect to land. A rebuild cannot supply missing collision geometry. The helm
and searchlight remain outside automatic boarding, and approach orders cancel
once the boat is moving.

The Montique's six visible cleats carry brown-rope mooring points. The
`Montique_IslandedInAStreamOfStars.et` variant starts its port stern and port aft points
tied to the two pier cleats, with the anchor stowed. The stern pair uses
**Spawn Pair** `IslandedInAStreamOfStarsPierBack`; the aft pair uses
`IslandedInAStreamOfStarsPierFront`. **Start Tied** is enabled on both ends of each pair.
Players can untie from either end and retie to any nearby free point. Untie
both lines before departure. Configure pairing and length on the main mooring
point in Workbench, not its `LinePoint` child. Refresh the arena snapshot after
boat-instance edits.

The variant also starts with an empty tank. Six full 20 L jerry cans,
`Jerrycan_01_IslandedInAStreamOfStars.et` on the base game's can, stand beside arena
vehicles in `props_islanded_in_a_stream_of_stars`. Pour one at the filler point on the inside of the
transom: at full throttle it covers the straight 1 km run from the pier to the wall's
destination with about 200 m to spare. Refresh the arena snapshot after
moving or adding cans. Game Master lists the same can as an item through
`E_Jerrycan_01_IslandedInAStreamOfStars.et` and `MilSlopEveron.conf`.
The can's **Special Item** component preserves it and its holder from native
and MotorPool overflow cleanup until match teardown, even without world
lifetime overrides. Ordinary fuel cans remain eligible.

A player drives the boat away; this objective does not author an AI departure
route. **Survivor / Testing / Evacuation** retains an optional teleport shortcut
for testing. Keep it disabled for normal play. Its destination must be on safe
land beyond the final boundary.

## Workbench play

Select this matchup and use **Plugins > Mil Slop > Play > Play Matchup**
for a focused match. Survivor's shared game mode supplies the fallback view when no living
participant remains to follow, including during results. It follows the moving
wall at 45 degrees downward; no separate camera needs placing in this arena.
