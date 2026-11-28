I needed this for a very specific reason: making enclosed player areas. However, you should be able to use it for more creative things. For example, excluding players from a certain area of the map. One thing we might want for things like MOB protection is a faction based identification which would be trivial to add if you're interested in adding it.

THE WALL
- Draw a polygon or a circle in Workbench and give it a Zone ID. Polygon corners can be rounded.
- An inner curtain players can walk through, and an outer wall at the edge of the Outer Bounds (100 m by default) that blocks characters and vehicles. Anyone who gets past the outer wall dies, and vehicles beyond it are destroyed with their crews.
- Every wall shares one flat top above the highest ground, and extra see-through walls can be added between them.
- Optional rainbow plasma and smoke along the walls through Tasty Wax, glints, a ground line along the exact boundary, a shadow over the band between the walls and darker lighting inside it.

STRAIGHT WALLS
- An open wall that spans the whole map, so no one can go around its ends.
- It can travel to a destination at a set speed or over a set time, with speed ramps, once the scenario starts it.

OUTSIDE THE BOUNDARY
Each effect is optional and strengthens with distance:
- Color fringing and darkening vision.
- Shorter radio range.
- Bleeding.
- Vehicles slowed and damaged, with a crackle of static and a glowing corona.

TORNADOES
Funnels from TornadoAndEarthquake spawn outside the inner wall and never pass the outer wall. A zone can keep them out of the play area or let them in.

FOR SCENARIO MAKERS (WORKBENCH)
- Every setting is on the zone's Settings child in Workbench, inherited from shared defaults. Each zone and each match can override any of them.
- A world can hold many zones; the game mode selects one by its ID and every client follows.
- Script queries give the signed distance to the boundary for other systems, such as spawn placement.
- Includes an authoring world and test worlds.

REQUIREMENTS
Arma Reforger, Tasty Wax, Localized Low Gravity and TornadoAndEarthquake (https://reforger.armaplatform.com/workshop/69E70AC1B8CCA0CB-TornadoAndEarthquake).



CREDITS
Vehicle static uses NASA's Stardust: Passing Comet Tempel 1 recording, edited into a loop.
https://www.nasa.gov/historical-sounds/
https://www.nasa.gov/nasa-brand-center/images-and-media/

Tornadoes and their sound presets use TornadoAndEarthquake by Zwanidinho (Arma Public License).
https://reforger.armaplatform.com/workshop/69E70AC1B8CCA0CB-TornadoAndEarthquake
https://www.bohemia.net/community/licenses/arma-public-license

LICENSE
Community Code License
<!-- Add the public terms URL here before publishing. -->
