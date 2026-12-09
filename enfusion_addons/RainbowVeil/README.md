I needed this for a very specific reason: making enclosed player areas. However, you should be able to use it for more creative things. For example, excluding players from a certain area of the map. One thing we might want for things like MOB protection is a faction based identification which would be trivial to add if you're interested in adding it.

THE WALL
- Draw a polygon in Workbench and give it a Zone ID. Corners can be rounded. A circle zone gets the ground line and the boundary effects, but no walls.
- An inner curtain players can walk through, and an outer wall at the edge of the Outer Bounds (100 m by default) that blocks characters and vehicles. Anyone who gets past the outer wall dies, and vehicles beyond it are destroyed with their crews.
- Every wall shares one flat top above the highest ground, and extra see-through walls can be added between them.
- Optional rainbow plasma and smoke along the walls through Tasty Wax, glints, a ground line along the exact boundary, a shadow over the band between the walls and darker lighting inside it.
- RGB flares drop from the top of the outer wall near players. They are on by default.

STRAIGHT WALLS
- An open wall that spans the whole map, so no one can go around its ends.
- Once the scenario starts it, it can travel to a destination at set speeds, with ramps between them. Workbench shows when it reaches each point.

OUTSIDE THE BOUNDARY
Each effect is optional and strengthens with distance:
- Color fringing and darkening vision.
- Shorter radio range.
- Bleeding.
- Vehicles slowed and damaged, with a crackle of static and a glowing corona.

TORNADOES
A zone can turn on funnels from TornadoAndEarthquake. They spawn outside the inner wall and never pass the outer wall. A zone can keep them out of the play area or let them in.
Loading Rainbow Veil restyles all TornadoAndEarthquake tornadoes, including ones placed by hand or Game Master. Their movement stays stock.

FOR SCENARIO MAKERS (WORKBENCH)
- Every setting is on the zone's Settings child in Workbench, inherited from shared defaults. Each zone can override any of them.
- The game mode needs RV_PlayZoneComponent and RV_RuntimeComponent, plus RV_VeilMotionComponent for moving walls. Set its Authored Zone ID to pick the zone.
- Starting a moving wall and per-match overrides need game mode script.
- A world can hold many zones; the game mode selects one by its ID and every client follows.
- Script queries give the signed distance to the boundary for other systems, such as spawn placement.

REQUIREMENTS
Arma Reforger, Tasty Wax, Localized Low Gravity and TornadoAndEarthquake (https://reforger.armaplatform.com/workshop/69E70AC1B8CCA0CB-TornadoAndEarthquake).

The source repository is private.

CREDITS
Vehicle static uses NASA's Stardust: Passing Comet Tempel 1 recording, edited into a loop.
https://www.nasa.gov/historical-sounds/
https://www.nasa.gov/nasa-brand-center/images-and-media/

Tornadoes use TornadoAndEarthquake by Zwanidinho (Arma Public License). Rainbow Veil restyles its funnel particle emitters and adapts its audio graphs for the sound presets.
https://reforger.armaplatform.com/workshop/69E70AC1B8CCA0CB-TornadoAndEarthquake
https://www.bohemia.net/community/licenses/arma-public-license

LICENSE
Community Code License
