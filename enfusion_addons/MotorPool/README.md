Beep beep! You get a car and you get a car and you get a car!

VEHICLE PADS
- A pad spawns one vehicle when the game mode asks, facing along its arrow, with its crew seated and its engine running. A blocked pad waits without holding up the others.
- A vehicle that drives off its pad belongs to the game mode. Empty vehicles and wrecks left on a pad are cleared after a timeout, and a vehicle an idle player leaves parked there can be reclaimed.
- Water pads spawn boats and amphibious vehicles at the surface.
- Respawning ground and water pads keep an uncrewed vehicle available, choosing one prefab or a random list. They replenish a clear slot and replace wrecked or abandoned vehicles; living occupants protect against abandonment.
- A pad grid lays out several ground or water slots from one pad, such as a race's starting grid, and drops the slots that trees, walls or rocks block.
- Airplane pads start an aircraft on the ground, parked against a restraint that a hard knock breaks, or already flying at an authored height, angle and speed.
- Each pad can admit only some teams and set how long its vehicles last once abandoned.

AI DRIVING AND FLYING
- Native AI drivers that board, report progress, and hand the vehicle over to a player.
- Routes across land and water for amphibious vehicles, and uncrewed routes for boats that an add-on such as Catalina Boat Mixer steers.
- Aircraft routes with terrain following, takeoff, and an experimental landing that can target a moving deck, for aircraft built on Propeller Flight Core.
- Fixed weapons that fire bursts at enemy vehicles ahead.

FOR MODDERS
- Pads are VoroDeploy spawn pads. Place them in Workbench and set them up there; a game mode requests a vehicle by pad and team from script.
- Every new vehicle and its crew are handed to the game mode, so it can remove them when its match ends.

REQUIREMENTS
Arma Reforger, VoroDeploy, Physics Moorings, and Propeller Flight Core (https://reforger.armaplatform.com/workshop/69A8A34027DA65C5).

Loading Motor Pool stops scripted rebuilds from changing the AI road network in every world, not only Motor Pool's; navmeshes still rebuild. On Reforger 1.9 a road-network rebuild can crash the server while AI cars are driving.

The source repository is private.

LICENSE
Community Code License
