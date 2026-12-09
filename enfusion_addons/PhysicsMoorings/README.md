Boat to shore and boat to boat, and when ever you want to attach two things together with semi-realistic physics. Put it on your helicopter and bait the FIA to try and steal it, IDK, go crazy.

Physics Moorings is a dependency for scenarios and add-ons, with no Game Master entries. Boats get tie-off points and anchors from the add-ons and scenarios built with it.

MOORING LINES
- Elastic, tension-only cables hold a boat, floating dock or any other physics body to the terrain, a pier or another moving body. Moving ends pull both bodies.
- The server decides every break, and a boat's owner can predict its cable forces. Each client draws its own cables with PhysicsRope.
- A line breaks when it stretches or pulls too hard and falls away. Players who join later see the line already broken.

TIE OFF AND UNTIE
- Mooring points give Tie off and Untie at both ends, on a pier, a boat's cleat or a floating dock. Free points find a nearby mate by themselves.
- Cleat, pad eye and VineGrip fittings to place in Workbench, with brown rope or black cable. Lines can start tied.

BOAT ANCHORS
- Lower and Weigh commands that a boat add-on puts in the captain's menu, optionally for the driver only.
- The anchor drags across the seabed until it holds. The boat add-on supplies the anchor model and winch sounds.
- Several separate anchors hold a heading; one bow anchor lets the stern swing.

DAMAGE AND REPAIR
- Fittings have their own health. Shooting or blowing one up releases its line, and a damaged fitting under load can give way.
- With a wrench, dismantle a fitting to release its line, repair a damaged one, or reset a destroyed one to reattach its line.

FOR SCENARIO MAKERS AND MODDERS (WORKBENCH)
- Add the mooring component to a physics body and place points as its children. Each point traces to terrain, binds a named marker or fastens to whatever it touches.
- Fasteners and pins hold bodies together without a visible cable.
- A test world holds a floating cargo container on four cables.

LIMITS
Cables are elastic restraints, not chains. They do not collide and can pass through terrain.

REQUIREMENTS
Arma Reforger and PhysicsRope (https://reforger.armaplatform.com/workshop/69156B5B321244C9).

The GitHub source link is omitted because the repository is private.

PadEye_01's galvanized texture uses swatches from Feuerverzinkte Oberfläche by
TMg (public domain) and Light grey galvanized slightly scuffed dirty seamless
metal steel texture by Sisters.seamless (CC0). The material was rebaked to the
cleaned mesh.
https://commons.wikimedia.org/wiki/File:Feuerverzinkte_Oberfl%C3%A4che.jpg
https://commons.wikimedia.org/wiki/File:Light_grey_galvanized_slightly_scuffed_dirty_seamless_metal_steel_texture.jpg

LICENSE
Community Code License
