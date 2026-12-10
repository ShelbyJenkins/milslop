# HMAS Adelaide development

`Prefabs/Vehicles/Boats/HMAS_Adelaide/CBM_HMASAdelaide.et` makes the Workshop
[HMAS Adelaide](https://reforger.armaplatform.com/workshop/5A78300A9F2D7A65) driveable.
It inherits the shared runtime of [Catalina Boat Mixer](../CatalinaBoatMixer/README.md),
called Core below, and retains native crew, damage and wreck behavior.
The [asset credits](PROVENANCE.md) own asset sources and licences.

The add-on includes **Try HMAS Adelaide** and **Adelaide Demo Deck**. Its sea,
driving, anchoring, flooding and effects worlds are in the unpublished
[TestContent](TestContent) project. The recorded deck and sinking
regression worlds belong to the [CBM Development project](../CatalinaBoatMixer/Trials/README.md).
The [Workbench and check launchers](tools) live with Adelaide, and TestContent's
world launchers in [TestContent/tools](TestContent/tools).

## Bridge anchor controls

The captain's helm menu operates four anchors individually or together. Whole-boat commands
skip unavailable assemblies and start available winches together. Only the pilot can use
these controls. TestContent's anchored variant starts them lowered after settling.

Select a placed ship's `CBM_Anchor_*` child in the hierarchy to move it and edit
**PM_BoatAnchorComponent → Start Lowered**. Its **DeploymentPoint** owns exit placement
and model/audio settings. Move the helm interaction context to reposition controls.
The `CBM_BoatAnchor_Adelaide.et` preset owns ship restraint tuning and inherits Core's large-anchor audio.
Do not duplicate its tuning on every ship instance. Recheck the assembly's water-reference
height after changing model trim or calm-water flotation.

Separated hull exits give horizontal tension yaw leverage. The free-play radius applies
at each fitting, so bridge/stern travel can be larger during yaw. Lowering underway can
exceed breaking strength. Owner prediction covers fixed terrain restraint; the server
owns deployment, endpoint drag, damage and breaks. Follow
[anchor calibration](../PhysicsMoorings/docs/anchor-calibration.md) and repeat
hosted checks after helm transfer.

Edit stored model pose on each DeploymentPoint's presentation component. Bow models show
while stowed; stern models retain an editor preview even when hidden in game. Animated
depth compression changes presentation only. Weighing a broken line does not repair its fitting.

The anchor regression runs on the anchored trial world and checks operation
deadlines, endpoint recapture, group hold timing, damaged fitting guards and assembly
deletion. The rendering client checks replicated operations and visual cleanup.
Use the raised-start world for manual group controls, helm permissions and native
action transport. [Anchor regression](tools/tests/Run-AdelaideAnchorRegression.ps1) ·
[Manual anchor checks](../PhysicsMoorings/docs/validation.md#pm-p10-operated-anchors-and-helm-permission)

## The model

The Workshop hull and parts remain visual assets. CBM's collision model adds keel
support, a convex bow with capsule lines along the keel, bilges and deck edges and slabs
under the island's roofs, solid blocks inside the hull's single-skinned walls (sides, bow, stern, under the well dock and the island's base) that vehicles and characters meet in place of the plating, and preserves a stern-down trim so the launch dock has water over its floor. Visible
slots and collision must share the configured trim transform and pivot. The bow ramp supports
grounding; keep it below door-part collision.

Changing initial entity angles is not persistent model trim: native
righting removes that starting pose. Keep the mass near amidships rather than moving it
aft to wet the dock.

Deck nets need a separate walkable collision part because the Workshop fence's FireView
geometry does not support characters. Its slot supplies the hull-trim transform;
keeping it separate preserves root buoyancy bounds. `SternRailCollision` closes the stern
rail gaps with a solid box on the Building layer.
The [netting builder](tools/build_netting_collision.py) takes collision geometry in
the fence's model frame. Keep the existing resource GUID and BuildingFireView preset
when reimporting the result.

Two native vehicle probes light the interior: one for the vehicle deck, well
dock, port passage and ramp, one for the hangars and launch bays. The ship's
`CBM_VehicleDeckVolumes` and `CBM_HangarVolumes` slots each attach a
collision-free model with baked `BOXVOL_` coverage and hold their probe. The
boxes follow the ship's position, yaw, pitch and roll with those parts.

Keep each box inside the surrounding decks and bulkheads and at the plane of
each opening: coverage outside the hull darkens the exterior. The two
`ProbeVolumes/*Volumes.fbx` sources own five lower and eleven upper boxes.
The upper coverage stops forward of the rear elevator. `BOXVOL_WellDockMouth`,
`BOXVOL_HangarAft` and the four `BOXVOL_Elevator*` boxes around the forward
elevator opening fade over 5 m (**Visual > Volume Params > Lerp** 500; the
import value is in centimetres). Each fade starts at its opening and reaches
full strength where the interior boxes begin. Their clip planes keep the fade
inside the hull. Keep the other boxes at 0 for the thin hull skin. Neighbouring
full-strength boxes must overlap: boxes that only touch show a line along the
joint.

Reimporting can change the fades. In Workbench Play, check that lighting blends
at the well dock, aft hangar and forward elevator openings and stays inside the hull.

Both probes request a 1,000 m **Visible Distance**.
Edit lighting on the probes in `Parts/CBM_VehicleDeckVolumes.et` and
`Parts/CBM_HangarVolumes.et`; their placement lives in the boat's Slot Manager.
Restart Play after changing model volumes.
Both probes follow the sky like stock building interiors, with
**LVDiffuseBrightness** -2 and **LVReflectionBrightness** -1.09 for
subdued ambient fill and reflections. **Capture Lights** adds the lamps'
bounce at night. **TopColorEV** 5 supplies downward fill so floors remain
visible when looking outside; **BottomColorEV** 2 supplies ceiling fill.
**Enable HDR Modifications** is off so entering the ship does not apply
a local exposure bias when looking outside.
When editing prefab text, keep **DiffuseColor** and **ReflectionColor**
multipliers in step with their LV brightness values.
Tune both probes together; these controls do not change the baked volume fades.

Past a viewer's shadow distance (80 to 200 m by Shadow Quality) the moving hull
no longer shadows its own interior, so the interior looks sunlit from afar; the
distant-shadow heightmap only takes static objects. `CBM_InteriorVeil` blocks
the two rear entries for those viewers with flat black panels: one just inside
the well dock mouth, raked with the transom from the dock floor up, and one
across the hangar's aft door line. Both face aft, so they are invisible from
inside. The panels exist only in the model's LOD1. The LOD system keeps a
constant triangle-to-pixel ratio, so LOD0 is a hidden strip of 1 mm triangles
inside the deck above the dock. The first **LOD Factors** value on the veil's
MeshObject multiplies that count: raise it to bring the panels closer, lower it
to push them out. At 200 they appear 80 to 100 m behind the stern in a
1080-pixel-high Workbench Play view at a 50 degree field of view. The switch
follows on-screen size, so larger screens and magnified optics see the interior
from further away. **Alpha Mul** in
`CBM_HMASAdelaide_InteriorVeil.emat` sets how much of the interior shows
through. Below 1 the sea still reflects the interior at full brightness, because
reflections leave out semi-transparent surfaces; remove the blend settings for
solid panels the sea reflects as black. The panel corners come from the hull
collider; move them if the hull changes.

The interior fixtures and the floodlights follow the ship hierarchy without
their own replication nodes. The lighting assembly and interactive cargo remain replicated.

Each of the 102 interior fixtures has its own downward-facing light source. Fixtures
mount under the ceilings, including the edges of the elevator openings. Short beam
ranges limit exterior spill; the launch bays and ramp use separate source prefabs.
The four aft well-dock sources and two inside the aft hangar entrance use
`CBM_HMASAdelaide_EntranceLight.et` at **LV** 7.3875 and 12 m range. The six side-bay lamps
and the lamp in the small room at the island's aft end use Core's day and night circuits:
white by day, red with red lens tints at night. The bay sources are
`CBM_HMASAdelaide_BayLight.et` (**LV** 7.1875, 7 m) and its red `_Night` variant (**LV** 6.1875);
the room's are the shadowed `CBM_HMASAdelaide_RoomLight.et` (**LV** 7.1875) and its red `_Night` variant
(**LV** 4.3875).
Tune fixture and source slots together in Workbench. Core's
shared interior lighting switches directly
to the emergency circuit when wrecked. The other lamp sources cast no shadows; edit
**Cast Shadow** on Core's `CBM_IndustrialWallLight_Source.et` in Workbench. Nothing then
stops a lamp's light at the hull, so the bow pair on the vehicle deck and the two
lowest ramp lamps carry a **Light Radius Override** on their slots (9.5, 8 and 8.5 m),
the longest ranges that keep their light off the sea.

The eight red flight-deck floodlights run at **LV** 9 with a 170° cone and local range
overrides: 17 m for the high Flood_06 and 15 m for the others. The lamps cast shadows,
but any range more than 0.3 m past the flight-deck underside leaks some red onto the
hangar's ceiling beams; these ranges accept that leak to light the deck.

Doors, fences, fittings, netting, both elevators and aft stairs merge their
collision into the ship's rigid body through their slots' `MergePhysics`.
The part prefabs use 1 kg collision-only dynamic bodies, so their contacts move
with the ship in the physics solver.

Stairs and fixed elevator platforms provide access between levels. Include them and other
walkable parts in character linking. The root entry accepts part contacts; restricting it
to the hull collider leaves crew unlinked on attached surfaces. The captain's teleport door
returns to the flight deck because the bridge lacks interior floor collision.

The ship enables Surface Relative Crash Damage to use surface-relative closing speed for
vehicle crashes on its hull, decks and dock.

## Toolboxes

Supply boxes on the ship's levels provide native storage. Server refill restores missing
wrenches/bandages to the authored targets, retains extra items/player deposits, and retries
when storage has room. Reuse the toolbox part on variants; no arsenal or supply system is
required for refill. Placement lives in the boat's `CBM_Toolbox_*` slots;
storage and refill settings live in `Parts/CBM_HMASAdelaide_Toolbox.et`.

## CIWS mounts

The `CIWS_*` slots put the Phalanx from
[AutoTurretCore](https://reforger.armaplatform.com/workshop/621E93B201310954-AutoTurretCore)
on the bow deck, the bridge roof and the stern deck. Each slot's yaw faces its turret
at the middle of the arc it can see past the hull: the bow forward and to starboard, the
bridge ahead, the stern astern. The part is decoration: the mesh with
merged collision and no turret logic. A variant that wants working turrets points the
slots at a turret prefab with **Merge Physics** off, so hits reach the turret's own damage.
This part and Mil Slop's turrets replace the Phalanx's flat colours with the painted and
worn metal materials in `Assets/Vehicles/Boats/HMAS_Adelaide/CIWS/`; tune their colour and
**Global Maps UV Transform** tiling in Workbench.

## Flag

The `FlagPole` slot stands the flag above the bridge. `FlagLight` lights it from
directly below the flag's pivot, with a cone wide enough to catch the flag
whichever way the wind turns it.

## Stern walkways

`SternWalkway_Port` and `SternWalkway_Starboard` each mount a platform prefab
with its deck, rails, lamps and ladder mesh. The platforms sit at dock-floor
level and run 1 m wide along the dock walls before turning outboard onto
2 m-deep landings along the transom.
The rails sit about 1 m above the deck. Each platform FBX carries the collision
boxes for its rails and posts, so move those boxes with the visuals.
The always-on `SternLampLight_*` lights use slots to avoid white light squares
in the World Editor. A downward spot shows no source glow
from deck height, and the small lamp drops its glass LODs within a few metres,
so each light carries a vanilla navigation light as the bulb glow, the same at
every range.
The climbs are `LadderComponent`s on the root, like the forward deck ladder, with
one outward-facing prompt each so only swimmers are offered the climb. The
engine orders a root's ladders by component ID, and `m_iLadderComponentIndex`
counts in that order, so a new ladder needs an ID above the existing ones.

## Cargo and vehicles on the decks

Adelaide uses CBM Core's flight-deck carry and playback.
Its `CBM_DeckColliderComponent` supplies 0.3 m thick asphalt sections beneath the
flight deck, bow ramp, fixed rear elevator, hangars, vehicle deck, launch bays
and well-dock floor. Separate sections follow the vehicle-to-hangar ramp and
well-dock exit ramp; the raised central dock passage retains its own height.
The same carry and hold system applies to bodies resting on these lower surfaces.
The rear elevator also enables
Ground Queries and replaces the touching model collision layers while retaining
its visual material. Keep stairs, wells and other openings clear when editing Boxes.

**Deck Placement**, **Snap On Start** and **Snap Distance** on the deck collider
control placement. Adelaide uses a 2 m snap distance. Nearby vehicles and
characters snap to their own deck at startup; vehicles enter carry immediately
and inherit the ship's motion.
In Workbench, placement near a deck snaps automatically. GM geometry placement
previews use the same deck surfaces and reject footprints crossing an edge or
obstructed by the ship.

The shared test deck contains a container, an M151 and ten helicopters, with the
helicopters authored at their deck heights and slope. Startup snapping corrects
small placement errors; native suspension and the hull can still settle.
Demo Deck adds an M151 on the vehicle deck and another in the hangar, both
6 m to port and 30 m aft of the ship origin. Select `CBM_VehicleDeck_M151`
or `CBM_Hangar_M151` in its world to locate them.

## How it floats and drives

The [Adelaide boat config](../CatalinaBoatMixer/tools/boats/HMAS_Adelaide.json)
holds collision trim, the source armor mapping, trial fixtures and tuning limits.
Its `native_buoyancy` settings describe the lift envelope and recovery conditions.
See [trials and tuning](../CatalinaBoatMixer/docs/trials.md) and the
[real-ship reference scope](docs/real-world-motion.md).

The reduced rigid-body mass allows grounding and wreck terrain support but increases
response to deck loads relative to the real ship. Recheck both floating and terrain behavior
when changing mass.

Two azimuth pods provide vectored thrust, underway rudder force and opposed-thrust pivoting.
Tune these with yaw damping. Native buoyancy supplies intact lift; production leaves
scripted reserve lift and water-motion correction off.

Native heave remains shorter than the real reference. Weakening lift solely to lengthen
that period loses reserve and can saturate the points providing pitch/roll righting.
Check recovery at forward speed: static lift alone does not show whether vertical drag
lets the ship rise out of deeper water. Preserve angular damping while comparing reserve
candidates.

Measure the stern launch-dock sill separately from the aft flight deck. A wet sill supports
boat launching and does not mean water is over the flight deck. Check actual craft draught
and clearance in the dock; wetting its floor does not establish room for every landing craft.

## Compartment flooding

The ship uses six Hull regions and one starboard Engine region. Hull regions share flotation;
the Engine reserves health without adding flooding downforce. Box size defines hit coverage,
not health share. The shared settings object owns fill/drain behavior, with ship overrides
for list and trim. The region components and their geometry settings live on the boat root.

Adelaide's Hull hitzone charges surface hits outside all boxes to the nearest region.
Core owns routing, overtopping, prediction and wreck sinking.

Core's large-boat sleep rule puts the wreck to rest. Asleep it
keeps its collision, and a sufficiently strong hit wakes it again.

## Native engine damage

`Engine_01` binds the starboard Engine region to FireGeo geometry covering its volume. The
native HP pool mirrors its Hull-health allocation; it is not additional ship HP.
Workbench encloses a tilted UBX source in axis-aligned collider
bounds, while the flooding component retains its tilted axes. Region, collider, intake and
repair point positions are independent.

Targeted repair heals this Engine allocation without changing other compartments. Retained
water can still prevent startup after mechanical repair.

### Wrench repair points

Hull access points repair the shared Hull compartment pool, regardless of which region
contains the point. The Engine point repairs native Engine health. A held wrench works
underway without a placed station or supplies, up to the authored ceiling; wreck destruction
is terminal. Move points through **ActionsManagerComponent > ActionContexts > Position**.
Changing access points does not move flooding volumes or colliders.

The eight `CBM_Signage_*` entries in **Slot Manager > Slots** each attach one
Surface Text label. Select a slot to move or rotate its sign against the ship;
**Offset** and **Angles** store the ship-local placement. Open that slot's
**Prefab** under `Parts/Signage/` to edit its text, color and size. Bulkhead signs
mark all seven repair points: the six Hull signs center the region name over
**REPAIR**. Their region names identify location; all still repair the shared
Hull pool. The captain's entry has a deck arrow. All eight use the captain's
chosen deck-paint color.

## Fire smoke

The Hull's burning particle uses Core's large-ship fire effect. Move its source through
**Damage Manager > Additional hit zones > Hull > Effects > Particle Offset**. Native fire
also samples water there for extinguishing, so place it at the intended exposed fire source.
Engine mechanical damage does not independently ignite this Hull effect.

Fire damage is the base game's. Under Hull > Flammability, both Hull burn-time
settings are 600 seconds, so an intact ship burns for about ten minutes. Each
second the engine also takes its Fire multiplier's share of the fire rate, on top
of its share of the hull burn: at 0.1 it fails after about five minutes.

The engine room shuts down at 100% flooding so gradual fire damage does not drown
the engine halfway through its burn time. This also raises its tolerance to
flooding caused by other damage.

## Armor and native damage balance

Ship armor is a gameplay equivalent, not a claim about real plating. Native penetration,
ricochet and hitzone multipliers still apply. Solid geometry blocks traced blast/fragment
paths; openings, penetrations and internal explosions can injure occupants. There is no
blanket passenger immunity.

Reimport the FBX after
material assignment changes; metadata-only edits are overwritten by import. Tune weapon
damage against the complete native effect, not only a penetrator's DamageValue.

## Water effects

`WaterErase` carries an inward-facing shell inside the hull's body, the solid part of the
visible hull between its skin and the rooms inside it. The shell lies 1 m inside the skin, or
halfway to the rooms where the body is thinner than 2 m (0.15 m beside the forward hangar), from
1 m under the top-deck edge down around the bottom to the other edge. It runs from the top of
the wet-dock ramp (ship-local Z -45.2 m) to a bow cap just forward of the forward hangar's end
wall (Z 82 m), so the ramp, the well dock and everything aft of it show the sea. At the port
hangar-level recess the shell runs behind the recess's back wall, across the doorway from the
recess into the hangar. The engine hides water along a view from where it first enters the mesh
to where it last leaves, and a view that only leaves it counts as starting at the camera. From
inside the hull forward of the ramp top, every view that ends on the shell therefore hides the
water up to it, and a Rainbow Veil curtain there disappears too. Closed 5 cm slabs shut the
shell's aft end and its top: one across the whole section just aft of the ramp top, one on the
straight line between the shell's top edges, under the flight deck and inside the island. A view
in from outside enters a slab before it meets the shell, so it does not count as starting at the
camera: water in front of the slab shows, including the sea over a heeled or sinking flight deck,
and underwater the fog stays on. A view from inside out through a slab enters it before it leaves
it, so only the slab's own thickness is hidden and the sea that washes up the ramp onto the deck
still shows. A single face there instead would hide that sea. A face outside the hull cuts holes
in the sea and in curtains. Edit `CBM_HMASAdelaide_WaterErase.fbx` and reimport to change the coverage. It
changes rendering only, not buoyancy or compartment flooding.

The mist, foam mat and V are the Catalina's files cloned into `Particles/Boats/HMAS_Adelaide/`
and scaled to the ship: the mist and foam by the waterline beam (12.1 times), the V and the
swirl's placement by the 4 m pod propeller (8.1 times). Spray speeds and times grow by the
root of the scale; the foam's and the V's times also grow by the Catalina's 70 km/h over the
ship's 40. The prefab holds the tuning made in the effects world: mist from 4 km/h, foam from
0.25 km/h, the swirl on and the V switched off. Adelaide's own swirl launches downstream at
3 m/s through a 6-degree outer cone, keeping the rotating sources' corkscrew moving even
when the ship is blocked. The bow points sit 0.85 m aft of the waterline stem and 1 m above
the still waterline, at the edge of the hull effects' contact band, to make the mist intermittent
in state 2 seas. The visible sources follow the water surface; the mist plays 1.2 m above it.
Move the points with the waterline after re-trimming.
The foam's emitter sits 1.5 m under the water so the well-dock floor, 0.61 m under the still
waterline at the sill, hides the patches born under the hull until they pass the stern.
The swirl uses `CBM_HMASAdelaide_PropSwirl.ptc` and its own material in the Adelaide add-on,
so its prop effects load without the Catalina79 add-on.

## Fence sections and LODs

The Fence prefab carries ten rail sections with independent bounds and LODs.
Compatible parts stay batched inside each section. The original 828-triangle
netting remains one draw on the parent, alongside the unchanged collision and
volume data. The separate walkable netting collider is unchanged.

The combined visual LODs contain 28,812 / 13,512 / 8,176 triangles
and 15 render parts each, including the netting. Nearby and distant
sections can select different LODs. **MeshObject > LOD Factors** on each child
uses 20 / 1 / 1 factors; tune transitions there.
Child coordinates place the centred models in the fence's original frame,
so the Fence slot continues to supply the ship's trim.
Spatial LODs trade extra draw submissions for finer culling and less distant
geometry; verify descriptor pressure as well as triangle counts.

## Trial worlds

The add-on ships the free-drive and demo deck scenes. TestContent holds the sea, driving,
anchor, effects and flooding scenes.
Choose the scene for the behavior being changed. FreeDrive's child deck spawn requires
Play from camera position disabled on initial spawn.

In CBM Development, `Prefabs/Testing/CBM_AdelaideDeckTest.et` owns ship selection,
deck bounds and fixture defaults. Each derived scenario selects its check in Workbench.
The CarPeers scenario waits for both players. `CBM_HMASAdelaide_DeckTests` holds the
recorded deck scenarios. **CBM_Helicopters** runs the helicopter, bot, loaded-deck,
jeep and car groups on five ships. A run loads the ships for its selected scenario.

`CBM_HMASAdelaide_DeckFreeDrive` holds Drive and Hold. Select **Default Scenario**
on the entity Workbench Play should run. `CBM_HMASAdelaide_DeckPreview` is manual
multiplayer free play with a cruising ship, one M151 and one UH-1H. Its Adelaide
launcher starts a client with audio and Game Master access and keeps the session
open until the client closes.

Use the [deck checks](../CatalinaBoatMixer/docs/checks.md#demo-deck-cargo-and-helicopters)
for interactions, playback, hold strength and performance. Use the
[sinking checks](../CatalinaBoatMixer/docs/checks.md#cbm-sink-depths---destruction-grounding-and-wreck-rest)
for seabed contact, anchor release, refloating and impact wakes with a connected client.
See the [known deck limitations](../CatalinaBoatMixer/docs/handling-outstanding-issues.md#accepted-deck-limitations)
and the [deck-load measurement experiment](../CatalinaBoatMixer/docs/deck-velocity-matching.md).

## Release gate

Build `addon/CatalinaBoatMixerAdelaide.gproj` for the Workshop with no failed resource
in its log. The [anchor regression](tools/tests/Run-AdelaideAnchorRegression.ps1) runs on TestContent's
anchored world.

## Workshop listing

| Workbench field | Draft value |
| --- | --- |
| Project Name | CBM: HMAS Adelaide |
| Preview Image | [adelaide-workshop-1920x1080.jpg](docs/art/workshop/adelaide-workshop-1920x1080.jpg) |
| Screenshots | None |
| Contributors | None |
| Summary | Makes Worst Case Scenario's HMAS Adelaide driveable. Crew walk its decks under way, vehicles and helicopters ride the moving flight deck, and the captain works four anchors from the bridge. Its compartments flood and the wreck sinks to the seabed. Requires Catalina Boat Mixer, Surface Text, AutoTurretCore and HMAS Adelaide. |
| Description | [Workshop description](README.md) |
| Category | Vehicles |
| Tags | boat boats ship vehicle water naval navy carrier helicopter |
| Visibility | Unlisted |
| Version | 1.0.0 |
| License | Custom: Community Code License ([license.txt](addon/license.txt)) |
| Change notes | Initial release of the driveable HMAS Adelaide with crew and vehicles on its moving decks, four anchors, flooding compartments, sinking, and the Try HMAS Adelaide and Adelaide Demo Deck scenarios. |

Follow the shared publishing procedure (`docs/development/publishing.md`).
