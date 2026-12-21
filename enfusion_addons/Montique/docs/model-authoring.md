# Montique

The [Montique project](../addon/Montique.gproj) owns the runtime resources, model sources and export tools. Paths below are relative to the add-on directory.

Montique is the Chernarussian fishing boat from Arma 2, by Bohemia Interactive
under the Arma Public License, rebuilt with an enterable, furnished wheelhouse
for Catalina Boat Mixer. Sources, licenses and the required attribution are in
[PROVENANCE.md](../PROVENANCE.md). It is distinct from the '79 Catalina and uses
none of that boat's purchased content.

The project depends on Arma Reforger (`58D0FB3206B6F859`), Catalina Boat
Mixer Core (`ADE1A1DE00000001`) and Surface Text (`BA4A831D755A49F3`).

## Model files

- `tools/source-assets/Converted/Montique-cabin-remodel.blend` is the
  canonical model (Blender 5.2.1 LTS) and the only source of truth for its
  geometry and materials. Every image is packed into it. Edit the model there.
- `Montique-source.blend`, in the same folder, holds all 14 LODs of the
  original P3D as imported. The collision build takes the keel from its
  Geometry LOD.
- `tools/source-assets/Arma2/CA/Water2/FISHING_BOAT/fishing_boat.p3d` is the
  original model. Its converted textures are in
  `tools/source-assets/Converted/Textures/`.
- `tools/source-assets/Converted/ProductionStaging/` is the current export of
  the canonical model with game material slots: hull, outer door, wheel,
  pennant, propeller and rudder, plus separate companionway-hatch leaf and
  collision FBXs, the breakable window panes in `Windows/` and the lit lenses in
  `Lights/`. All are live.
- `Assets/Vehicles/Boats/Montique/` holds the live hull, door, wheel, pennant,
  propeller, rudder, companionway-hatch leaf, water eraser and collision FBX/XOB pairs, the window panes in `Windows/`, the lit
  lenses in `Lights/` and the game materials in `Data/`. Its `Compass/` and `SwitchBank/` folders
  hold the dash compass and switch bank with their own materials. `Ignition/` holds the ignition switch and
  `KeyFloat/` the blue key float material.
- CBM Core owns the shared depth-sounder component, digit mesh and textures.
  Three slot instances display the live depth; the decimal point and metre
  label remain part of the hull.
- `tools/source-assets/SwitchBank7/Montique_HelmSwitchBank7_Textured.blend` is
  the source of the seven-rocker helm switch bank, with an OFF-ON-OFF action
  per rocker. It is not part of the canonical model.

## LODs

| Part | LODs | Notes |
| --- | --- | --- |
| Hull | 5 | |
| Outer door | 4 | Plus the `UCX_MontiqueDoor` collider and the `FireGeo` sheet `UTM_MontiqueDoorFire`, open at the window |
| Companionway hatch | 1 | Door and fold leaves; the door leaf carries the `UCX_MontiqueHatch` collider over the whole closed opening, and each leaf a `FireGeo` sheet |
| Water eraser | 1 | 1,688 faces |
| Steering wheel | 4 | |
| Pennant | 3 | Two-sided |
| Compass | 1 | Separate housing, card and needle meshes |
| Depth display digit | 1 | One quad, reused in three slots |
| Switch bank | 2 | 3,438 / 132 faces, without rockers |
| Helm rockers | 1 | Seven, 294 faces each |
| Lit lenses | 3 | Sidelights 196 / 116 / 68, anchor light 98 / 58 / 34 and dome 960 / 256 / 256 faces; the gauge faces have 1 LOD |
| Ignition switch | 1 | 518 faces |
| Propeller | 3 | 40 / 16 / 9 faces, from the original `vrtule` selection |
| Rudder | 3 | 12 / 4 / 4 faces, from the original `kormidlo` selection |
| Window panes | 1 | 14 panes, each with a wreck model and a `FireGeo` collider |
| Collision | 1 | Three `VehicleSimple` keel convexes from the Arma Geometry LOD, a `BuildingFireView` walk mesh, the `FireGeo` hull shell `UTM_shell`, the `UBX_FG_Engine_01` engine box and three `FireView` boxes on the aft door frame |

`UTM_shell` is the outside of the hull skin up to the bulwark top, with the
keel bar, stern post and shaft deadwood. Its `FireGeo` preset meets only
fire-geometry traces and projectiles, so the hull water effects and the CBM
tuning tools find the outside of the hull while characters and vehicles never
touch it. It has no deck; take deck heights from `UTM_hull`.

`UTM_hull`'s aft doorway is 1.124 m wide, its jambs 12 cm outside the
visible frame's, and `UCX_MontiqueDoor` is trimmed from its cabin side, the
side that faces the doorway when the door is open, to 3 cm thick, so the character's 0.75 m capsule passes with the boat rolled
up to about 14 degrees. The `UBX_FV_Door*` boxes keep the frame's fire and
view geometry.

The fire geometry uses Montique's own ballistic materials in `Data/`:
`Montique_HullSkin`, 2.25 mm steel, on the hull, bulwark, roof and outer
wheelhouse faces; `Montique_CabinWall`, 4 mm, on the cabin lining, ceiling,
helm chair, door frame and the door and hatch sheets; and `Montique_Wood`,
48 mm and as strong as the cabin wall, on the floors, decks, furniture and roof
screen.
Fired at the wheelhouse below its windows, the lower cabin side or the door,
intermediate rifle rounds hurt someone inside in 37% of hits and full-power
7.62 mm rounds in 62%, at about a quarter of their damage; 12.7 mm rounds
always pass. The Trials `penetration` check measures this.

The original P3D has 14 LODs, including Geometry, View Geometry and View Cargo
but no Roadway. Cabin furnishings and fittings are in hull LOD0-2; the chart
station and extinguisher are in LOD0-1 only, and the bunk and lower-cabin
dome light in LOD0.

## Cabin

The wheelhouse is about 3.5 m wide and is entered through the aft door.
Heights below are Blender z above the model origin.

- **Lower cabin:** four steps down from the 0.643 m cabin sole, beside the
  dash, lead to a floor at z -0.08 with about 1.9 m of headroom. It runs
  forward under the foredeck and has two glazed portholes with anodized sleeves
  and trim rings in each side. The dash front is cut back to a vertical wall to
  widen it, and above the deck to the cabin-front lining. A single bunk runs
  along the starboard side from that wall to the foot of the exit flight: a
  walnut locker base with two latched doors under a vinyl cushion, 0.46 m high.
- **Companionway:** on the centreline at the forward end of the raised
  foredeck, eight rises of about 0.242 m on 0.16 m treads climb from the lower
  cabin floor to the foredeck at z 1.858, with a stainless handrail. A flush
  0.85 x 1.79 m two-panel bi-fold hatch covers the opening. When open, it
  stands as one double panel along the port edge.
- **Helm (starboard):** a captain's chair on a bolted pedestal with a crowned,
  welted cushion, two transverse channels and a footrest. The dashboard is a
  rectangular box from x 0.18 to the starboard corner post at x 1.508, with a
  dark-walnut top and a graphite instrument plate. A lining-colored sill fills
  the wedge between it and the angled cabin front. Centered on the plate are
  fuel and RPM gauges, backlit while the engine runs, and a compass set flush
  into it. All three use the compass housing and lens.
  The dash face carries the switch bank and a depth
  sounder showing waterline-to-bottom depth in metres while the engine runs.
  Its three digits cover 0.0–99.9 m; dashes mean no valid return, and the
  digits go dark with the engine off. The switch bank's seven rockers switch,
  from the left, the bow anchor, the navigation lights, the anchor light, the
  wall and roof searchlights, the cabin lights and the deck light; each lights
  up and tilts 14 degrees while it is on.
  A brass key switch 115 mm to its right holds the key, with a blue glowing
  key float hanging from it. The wheel is scaled to
  72%, and its shaft runs straight into the middle of the instrument plate. A
  pantograph wiper is parked outside the starboard windshield, and the
  windshield's sill is lowered to z 2.130 across its width.
- **Corner couch:** an L-shaped three-place couch. The aft inboard place faces
  forward and the two places on the port return face starboard; the corner is
  left free, since forward-facing legs there would run into the return. Its
  locker bases have aged-brass pulls.
- **Chart station:** a compact 0.305 x 0.370 m shelf on the wheelhouse's
  starboard wall under the aft window, 0.86 m above the cabin sole, with a
  fictional coastal chart under an unbranded shielded chart lamp that is
  always on, just bright enough to light the chart.
- **Fittings:** three 16.2 cm dome lights, two in the wheelhouse and one over
  the lower cabin's aisle, which light the cabin with warm light, and a flush
  sole hatch over the engine.
- **Windows:** the aft and middle side bays have silver-anodized frames and
  tinted marine glass. Every window pane, porthole and the door window can be
  shot out. Rifle rounds break the other panes in one hit; the two windshield
  panes have six times the health and take two to four.
- **Exterior:** an extinguisher is strapped below the aft port window, and a
  lifebuoy lies on the starboard foredeck. Project-authored red and green
  sidelights sit at the original model's port and starboard light points, and
  an all-round white light at the stern. Under way the navigation lights are
  the sidelights and the all-round white light; at anchor the all-round white
  light alone is the anchor light. Each switch turns the other off. The
  original mast lamp is unlit. The base
  game's `LampIndustrial_03` hangs from the mast's aft boom over the work
  deck, the original model's pennant flies from the mast top, and Core's claw
  anchor stows through the stem-head notch. A base-game rung ladder hangs from the port
  transom cap for swimmers, and the rung ladder on the wheelhouse's aft face
  climbs to the cabin roof.
- **Roof:** two aimable BRDM-2 searchlights. One stands on a welded steel
  bracket at the centre of the plank screen's inner face and looks forward
  over its cap; the other stands on a 76 mm pole at the roof's starboard aft
  corner and looks aft.

The original rooftop wheel and upper dash, foredeck barrel and handrail loop,
both raised foredeck hatch covers, slanted forward corner posts, settee, broad
chart shelf and aft grab bar are removed. Two aft mast fittings are 5 cm
shorter.

## Seats

The boat animates its seats with the base game's M923A1 vehicle graph and
player set. The captain's chair (contact z 1.57) is the pilot position, in the
truck driver's pose; its hands stop about 0.15 m short of the wheel rim and its
feet above the footrest. The three couch places (contact z 1.080) are cargo
positions in the truck's bench passenger poses. The lower bunk is a cargo
position in `Parts/Montique_Bunk.et`, whose M997 ambulance graph lays the
occupant on the cushion in the stretcher patient's pose, head aft.

Player boarding uses small interaction spheres that face into the cabin and
require line of sight. The captain's prompt sits at the top of the chair back.
The couch and bunk prompts sit above their cushions.
Each place has its own door, whose point on the floor is where its occupant
gets in from and out to: behind the chair for the captain, between the couch
and the chair for the couch places and in the lower cabin's aisle for the
bunk. Each roof searchlight has a standing operator position behind it; the
pole light's operator stands 0.45 m from the pole.

Native AI **Get In** orders use a separate approach point beside the port aft
quarter, at boat-local `-4.5 1.4 -4`. Moor that side beside a navigable pier.
The helm, couch, bunk and searchlights use their existing teleporting doors
after the bot reaches that point. Passenger-only orders must allow cargo and
disable driver and gunner roles. The boat must be a root vehicle at runtime;
physical parenting under a scenery group breaks native AI vehicle identity.
This does not provide AI boat navigation or a moving deck navmesh.

## Moving parts

| Part | Motion | Game asset |
| --- | --- | --- |
| Outer aft door | Starboard hinge, opens outward 95 degrees (frames 1/30/60) | `Montique_Door.xob` in `Montique_CabinDoor.et` |
| Steering wheel | Two radians each way; Enfusion mount (0.94, 1.95, 0.45) | `Montique_Wheel.xob` in `Montique_SteeringWheel.et` |
| Fuel and RPM needles | Fuel fraction and engine RPM, with damped movement | `Montique_GaugeNeedle.xob` in `Montique_FuelNeedle.et` and `Montique_RpmNeedle.et` |
| Compass needle | Turns toward north | `MTQ_FabCompass_Needle.xob` in `MTQ_FabCompass_Needle.et` |
| Companionway hatch | Port hinge up 95 degrees, fold hinge 180 degrees with it | `Montique_CompanionwayHatch.xob` and `Montique_CompanionwayHatchFold.xob` in `Parts/Montique_CompanionwayHatch.et` |
| Pennant | Turns about the mast-top pole | `Montique_Pennant.xob` in `Parts/Montique_Pennant.et` |
| Propeller | Spins with propulsion demand | `Montique_Propeller.xob` in `Parts/Montique_Propeller.et` |
| Rudder | 35 degrees each way about its stock | `Montique_Rudder.xob` in `Parts/Montique_Rudder.et` |
| Helm rockers 1-7 | Tilt 14 degrees to ON | `Montique_HelmSwitchRocker_01-07.xob` in `Parts/Montique_HelmRocker_*.et` |

All move in game. The hatch's door leaf opens with the base-game door action
from the foredeck or the flight; `MTQ_HatchFoldComponent`, on it, turns the
fold leaf by 180 degrees times the door's open fraction.
`MTQ_RockerSwitchComponent`, on each rocker, reads its light type (on the boat
or, with `m_sLightSlot`, on a slotted light part) or the anchor every 0.1 s,
lights the rocker and eases it to the ON tilt over 0.08 s.
`MTQ_SteeringWheelComponent` turns the wheel with the CBM boat's steering
input, and Core's `CBM_CompassNeedleComponent` turns the needle in the plane
of the tilted compass face. Core's `CBM_GaugeNeedleComponent` drives the fuel
needle from the fraction of fuel remaining and the tachometer from engine RPM
on its 0–3000 scale. RPM returns to zero when the engine stops; fuel continues
to show the tank level. Both settle over 0.35 s and retain the recessed housings.
Core's `CBM_PropellerComponent` spins the
propeller about its shaft, the part's local X. `MTQ_RudderComponent`, on the
boat, turns the rudder with the steering input. `MTQ_PennantComponent`, on the boat, turns the
pennant toward where the wind felt aboard blows (the weather's wind less the
boat's velocity), with a flutter that grows with that wind.

## Materials

The interior uses the Intourist Amber palette, a brown and tobacco scheme
inspired by Soviet cruise ships:

- muted tobacco vinyl upholstery with darker welts and seams, a fine pebble
  grain and worn patches where each person sits;
- a graphite molded-rubber sole with staggered stud panels, traffic polish
  along the door, helm and stair route, and grime at the entry;
- cool smoked dark-walnut couch laminate and restrained aged brass on the chart
  lamp and couch pulls;
- a dark-walnut dash and wheel sharing the same grain, an aged graphite
  instrument plate and steering column, and rubbed enamel on the helm paint;
- worn enamel lining and ceiling panels with joint and fastener relief.

The `Montique_Paint` material marks the topsides on each hull LOD. The vehicle
root draws the LOD0 topsides and colours the band between the red sheer and boot
stripes. The hull uses the Paint01 atlas and the fittings use Paint02. The forward and side decks have
weathered gray-brown wood with plank relief on LOD0-4. The aft work deck has its own UV map and a 25-plank
painted finish with wear at the cabin exit, work area, locker and stern and a
fine non-skid grit on LOD0-3. On LOD0 the cabin walls and roof have a mottled
satin roughness and fine paint grain over the Paint02 atlas. The extinguisher
has a red enamel finish. The original clan-sign faces and masthead flare are
never drawn.

These Blender materials are not exported. The `GameMaterials` FBXs map each
slot to a game material in `Assets/Vehicles/Boats/Montique/Data/`.
Paint01, Paint02, DeckWood, AftDeck, CabinPaint and Extinguisher use compiled
BCR textures of the canonical model's exterior maps, and the two decks and
CabinPaint NMO textures too. Paint, on the hull sides, draws Paint01's BCR and,
where its mask covers the topsides, their shading in the colour that
`CBM_PaintComponent` on the boat gives it. DashWood and WheelWood share walnut
BCR and NMO maps; HelmMetal has separate aged-metal maps for the plate and steering column.
Glass, CabinCeiling, CabinFloor, GaugeFace and
ChartPrint use compiled BCR textures. Clan and Flare draw nothing. SeatVinyl
is a flat color and roughness: the average of the baked Blender upholstery,
shared by its welts and seams. The red and green navigation lenses have their
own NavLensRed and NavLensGreen materials, and the anchor light's lens and
the dome diffusers share LampLens; these lenses and GaugeFace glow only
through their light parts. The chart lamp's bulb and reflector glow with their
own dim ChartLampBulb. The
searchlight bracket and pole use Interior. The sole hatch's seam and lift-ring
recesses sample an unused black area of the Paint02 atlas. The interior
materials take no rain wetness.

The compass and switch bank use their own materials. The switch bank's
BCR map bakes in the tints of its plate, nylon and screw-slot materials, and
its rockers are opaque. Rockers 1-7 use `MTQ_HelmSwitchRocker.emat`, the
switch bank's maps with an emissive that takes the rocker's own red. The
ignition switch adds no texture: its bezel and key use the brass of Core's
key float fittings, its face `Montique_DashMetal` and its marks
`Montique_DashGauge`.

The depth sounder uses CBM Core's [shared instrument assets](../../CatalinaBoatMixer/docs/authoring.md#depth-sounder).
It swaps individual 0–9 digit materials on three small screen
meshes, with a dash texture for no return and a plain black material for off.
`CBM_DepthSounderComponent` samples a downward trace on the server, excluding
the boat and other vehicles or characters, and replicates the rounded reading.
The trace includes terrain and underwater collision geometry. The transducer
must be submerged. Sensor position, maximum depth, update interval, smoothing,
engine-power requirement and display materials are editable on the component
in Workbench. Defaults are a 99.9 m range, four samples per second and 0.75 s
smoothing; this reading is depth below the waterline, not clearance below the keel.

## Prefabs

- `Montique.et` is the boat. It inherits CBM's boat base
  and uses the collision XOB, which also draws the painted hull sides, as its
  mesh. It has a pilot slot and three couch
  cargo slots, and it mounts the prefabs below. After the '79 Catalina it
  carries CBM's systems: an Ural-4320 diesel sound played from the propeller
  hub (`Sounds/Vehicles/Boats/Montique/Montique_Engine.acp`, 8 dB quieter,
  its five RPM samples spread over the boat's 840 to 6,000 rpm at their
  recorded pitch, 5 percent lower, randomly detuned by up to
  about 1 percent, its other sounds 3 percent lower, and falling off faster
  than the truck's), the M923A1 horn, crash
  effects for hard stops only (Core's Hard Stops Only filter, the smallest
  blast and the short-range wooden-hull knock of
  `Sounds/Vehicles/Boats/Montique/Montique_Crashes.acp`), 800 L of fuel with
  its filler point on the inside of the transom, a couch-locker store
  with bandages, flares and a wrench, Bow, Stern and Engine
  flooding compartments with an air intake at the wheelhouse vent panel (Bow
  and Stern split the hull fore and aft; their Capacity Override gives them 33
  and 67 percent of the flotation, by length), hull and engine hit zones with twice the Catalina's health (8000 and
  2000), wrench repair of the hull from the lower cabin floor
  and of the engine at the sole hatch, an engine-linked dash light, hull and
  propeller water effects, climb logic for the swim and roof ladders, and the
  bow anchor, Core's medium claw preset. Its light manager has Rear for the
  navigation lights, SearchLight for the anchor light and Dashboard for the
  dash light and gauges. The navigation and anchor-light actions are Core's
  `CBM_ExclusiveLightUserAction`.
- Small off-white Surface Text labels mark the lower-cabin hull repair point,
  engine hatch and transom fuel filler. Edit their text and placement on the
  `MTQ_Label_*` children in `Montique.et`.
- `Montique.et`'s `CBM_WheelhouseVolumes` and `CBM_LowerCabinVolumes`
  slots each attach a box-only model, `ProbeVolumes/Montique_*Volumes.xob`,
  and hold a native vehicle probe; the model's one `BOXVOL_` box is that
  probe's coverage. The boxes turn, pitch and roll with the hull, and the
  probe settings live in `Parts/Montique_WheelhouseVolumes.et` and
  `Parts/Montique_LowerCabinVolumes.et`; placement lives in the Slot Manager. The
  wheelhouse probe is at the stock vehicle level and the lower cabin's is
  3 EV darker; where the boxes overlap, the wheelhouse's lower Priority wins.
  Reshape a box in its FBX and reimport. Its fade (Lerp, in centimetres) and EV
  are under the model's **Visual > Volume Params**. Paint01, Paint02,
  CabinPaint, DeckWood and Glass set Disable Priority Probes and ignore both
  probes. Set it on any other material seen from outside.
- `Parts/Montique_Screw.et` is the propulsion: Core's `CBM_Pod` on the centre
  line at the propeller hub, with no pivot, a 35-degree push lock like the
  rudder's and the 0.65 m propeller's prop wash. The helm pushes the boat
  there, which also spins the propeller.
- `Parts/Montique_HullVisual.et` shows `Montique.xob`.
- `Montique_CabinDoor.et` inherits the base-game door and swings the whole leaf.
  `Parts/Montique_CompanionwayHatch.et` inherits it too: its slot turns it so
  that the hinge, fore and aft, is its up axis, and it carries the fold leaf,
  `Parts/Montique_CompanionwayHatchFold.et`, in a slot at the fold hinge. Both
  door slots disable physics interaction with the boat.
- `Parts/Montique_WaterErase.et` shows `Montique_WaterErase.xob` in a slot
  that disables physics interaction.
- `Parts/Windows/` has a prefab per window pane on the base game's
  `DestructibleVehicleGlass_Base.et`: a glass hit zone that swaps the pane for
  its wreck, a jagged band of glass along the frame. The boat mounts the hull
  panes and the door mounts its own.
- `Parts/Montique_Pennant.et` shows the pennant.
- `Parts/Montique_NavLenses.et`, `_AnchorLightLens.et`, `_DomeLenses.et` and
  `_GaugeFaces.et` show the lit lenses split from the hull, and
  `Parts/Montique_DeckLamp.et` the base game's `LampIndustrial_03.xob`. All are
  on the base game's `VehicleEmissiveSurface_Base.et` and glow with their
  light; `_AnchorLightLens.et` glows with the navigation lights or the anchor
  light.
- `Parts/Montique_DeckLight.et`, at the mast's aft boom, and
  `Parts/Montique_CabinLights.et` have their own light managers, like the
  searchlights. The first holds the deck lamp and the SearchLight slot whose
  `Parts/Montique_DeckLampLight.et` shines down from it; the second holds the
  dome lenses and three warm `Parts/Montique_DomeLight.et` lights. Their
  registering slots bind their Deck
  Light and Cabin Lights actions to rockers 7 and 6, and no driver key, HUD or
  AI driver reaches them.
- `Parts/Montique_Propeller.et` and `Parts/Montique_Rudder.et` show the
  running gear; `Parts/Montique_DashLight.et` is the dim dash light and
  `Parts/Montique_ChartLamp.et` the always-on dim chart lamp light.
- `Parts/Montique_SwimLadder.et` shows the base game's
  `Ladder_RecreationCenter_01_153_B.xob` without its static rigid body; the
  boat root carries the climb logic for it and for the hull's roof ladder.
- `Parts/Montique_Spotlight.et`, on the base game's `Turret_Base.et`, is a
  BRDM-2 searchlight with its own light manager and a standing operator;
  `_Wall.et` and `_Roof.et` mount it on the roof screen and the pole.
- `Parts/Montique_Bunk.et`, on the base game's `Vehicle_Cargo_Base.et`, holds
  the lower bunk's cargo slot, door, occupant context and M997 vehicle graph;
  the boat mounts it with its actions and compartments registered. Its get-in
  context is on the boat: the player's interaction trace offers only contexts
  of the entity it hits, and the part has no collider.
- `Montique_SteeringWheel.et` carries `MTQ_SteeringWheelComponent`.
- `Parts/Montique_HelmSwitchBank7.et` shows
  the switch bank. `Parts/Montique_HelmRocker.et`, on the base
  game's `VehicleEmissiveSurface_Base.et`, carries `MTQ_RockerSwitchComponent`;
  its `_Anchor`, `_Navigation`, `_AnchorLight`, `_SpotWall`, `_SpotRoof`,
  `_CabinLights` and `_DeckLight` children show rockers 1-7 from the left.
- `Parts/Montique_IgnitionSwitch.et` shows the ignition switch, and
  `Parts/Montique_KeyFloat.et`, Core's key float with a blue float material
  and light, hangs from its key.
- `Parts/MTQ_FabCompass_Housing.et`, `_Card.et` and `_Needle.et` share one slot
  transform, pitched 23.96 degrees to the plate, with the dial 8 mm above it.
  The needle carries `CBM_CompassNeedleComponent`.
- `Montique_Black.et` and `Montique_Navy.et` are colourways: each sets only
  **Paint Color** on `CBM_PaintComponent`, and its Game Master name and image.
  The Montique's own topsides are white, so it is the base for new colourways.
  MotorPool's vehicle colour, which race mode assigns, replaces the paint while
  set.
- `Prefabs/Characters/Core/Character_Base.et` links standing characters to the
  boat's `UTM_hull`. `Prefabs/Editor/Modes/EditorModeEdit.et` and
  `Configs/Editor/PlaceableEntities/Montique.conf` list it and its colourways
  for Game Master.

## Water effects

The boat plays a bow mist from 1.71 km/h and a foam mat from 0.107 km/h, and
the screw plays the V and swirl at the propeller; the bow and stern waves are
off. The files in `Particles/Boats/Montique/` and the effects settings are the
HMAS Adelaide's, scaled to the Montique: the mist and foam by the 3.55 m
waterline beam (0.112 times), the V and the swirl by the 0.65 m propeller
(0.1625 times). Speeds and times scale by the root of that and births by its
inverse, so each effect keeps its particle count. The foam's and the V's times
also grow by the Adelaide's 40 km/h full speed over the Montique's 17.1, and
the start speeds and birth-rate speed factors follow that ratio.
The foam is born just astern of the transom, not under the hull as on the
Adelaide, whose well-dock floor hides those births; the Montique's lower cabin
floor lies below the waterline. The V starts at the transom for the same reason.

The water eraser, Core's `CBM_WaterErase.emat` on a closed, inward-facing
mesh, stops the sea being drawn inside the engine space, lower cabin and
wheelhouse. It lies inside the hull and under the side decks and runs up the
wheelhouse and trunk walls to y 1.80, 1.56 m above the 20 t waterline and
below the windows and the lower cabin ceiling. It ends just inside the
wheelhouse's aft wall, so the aft work deck takes water.

## Tuning

The [Montique boat config](../../CatalinaBoatMixer/tools/boats/Montique.json) configures the CBM tuning tools.
Montique's native buoyancy is tuned as the HMAS Adelaide's is. Its reserve
component adds 21 stations fitted by `fit_reserve_stations.py` at the 20 t
waterline, y 0.245, up to the deck at y 0.643, and the water plane, which
averages chop shorter than the hull. Roll damping is 1.2, a damping ratio of
about 0.35, so the hull does not resonate in short seas. The bands describe a plausible 1980s 14 m steel coastal fishing
boat of this hull at 20 t, with one 110 to 150 kW diesel making 9 to 9.5 kn;
no published vessel stands behind them. Its thrust ahead runs above the bands,
for a top speed of 11.7 kn. At 20 t the hull floats at y 0.244, a 1.09 m
draught. It turns by the screw pod's 35 degree push against yaw damping 0.6,
a 23 m circle at 13 degrees/s in calm water; the push astern turns it tighter
than a real single-screw boat, about 25 m.
The trials prefab and the `CBM_Montique_SeaTrials`, `_DrivingTrials`,
`_FreeDrive`, `_Effects` and `_Flooding` worlds are bundled with Montique, and
each tuning step's run takes about four minutes. The free-drive world carries
the movement check's test layout, and the config's `checks` section sets up the
engine checks. **Try Montique** opens the free-drive scenario without development addons.

The bow anchor is tuned for the 20 t hull: an 18 kg anchor with seabed drag
64 holds 11.3 kN, about 70 percent of the 15.6 kN full-ahead thrust, on a
65 kN/m, 7.2 kN s/m rode. Its line breaks at 51 kN, which a catch at about
8.7 kn or faster exceeds. The bundled `CBM_Montique_Anchored` world
lowers it on hold and catch boats and logs the line loads.

## Mooring cleats

Six `PM_MooringAnchor_BrownRope.et` children sit on the port and starboard forward,
aft and stern cleats. Each offers **Tie off / Untie** with a free nearby point on a
pier, dock or boat. **Moored Length** defaults to 1 m, plus 5 cm Slack. Select a point
in the placed boat's hierarchy to move it or edit **Start Tied**, **Spawn Pair** and
**Moored Length** on **PM_MooringAnchorComponent**.
The boat supplies brown rope to generic dock points. Each Tie Off Wrap is fitted
to the built-in hardware and uses the connected cable's appearance.

## Viewing world

`Worlds/Testing/Montique_CabinTrials` is an Eden subscene with the boat and a
VoroDeploy spawn area in its cabin. Open it with the
`Open-World-Montique_CabinTrials` launcher.

## Building

Blender scripts run headless in Blender 5.2.1 LTS with factory startup.
Workbench export and Game Master preview registration use
shared Python helpers.

1. **Export:** `stage_cabin_production_assets.py` writes `ProductionStaging`
   from the canonical model. Copy its hull, door, wheel, pennant, propeller,
   rudder and collision FBXs into `Assets/Vehicles/Boats/Montique/` as
   `Montique.fbx`, `Montique_Door.fbx`, `Montique_Wheel.fbx`,
   `Montique_Pennant.fbx`, `Montique_Propeller.fbx`, `Montique_Rudder.fbx` and
   `Montique_Collision.fbx`, plus `Montique_GaugeNeedle.fbx`, its two companionway-hatch FBXs under their own
   names, and its `Windows/` and `Lights/` folders into
   `Assets/Vehicles/Boats/Montique/`.
   `build_switch_bank.py` writes the switch bank plate and the seven rockers'
   FBXs, each rocker's first `.xob.meta`, and the BCR and NMO TIFFs
   into `SwitchBank/`. `build_ignition_switch.py` models the ignition switch
   and writes its FBX into `Ignition/`.
2. **Textures:** `generate_cabin_textures.py` writes the ceiling, floor, gauge
   and chart BCR TIFFs, and calls `generate_helm_textures.py` for the shared
   walnut and aged-metal BCR/NMO maps. `make_glass_bcr.py` writes the glass BCR TIFF.
   `generate_exterior_textures.py`, in Blender, writes the exterior BCR and NMO
   TIFFs from the canonical model's packed images.
3. **Workbench:** Open Montique and reimport the changed FBXs and TIFFs using
   their existing resource IDs. Check the model LODs and material assignments
   in Resource Manager. The compass is an adapted Fab download and is kept as
   compiled. After a hull change, the suite's `build_water_erase.py`, with
   the `water_erase` settings in the [Montique boat config](../../CatalinaBoatMixer/tools/boats/Montique.json), rebuilds the water
   eraser from the live hull and collision FBXs and exports it through Workbench.

`import_source_p3d.py` rebuilds `Montique-source.blend` from the P3D through
ArmAToolbox 4.2.3.

## Workshop

The publishing checklist is in `ADDON_INDEX.md` in the private repository.
