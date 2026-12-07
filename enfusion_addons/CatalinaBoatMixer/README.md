Implementing this was a mistake on my part. I had no idea how much work it would be. The game has very simple frameworks for vehicles floating in water, and it was an insane amount of work to make it feel almost kinda authentic.

Anyways, see the Montique implementation for a small boat implementation or the Adelaide for a large boat. The tuning scripts aren't a waste of time, but they're also more of a starting point. If you're going to do it yourself, I wouldn't use them. They're useful an agent to get started for you.

Also, the navigation scripting tools are slow in the workbench. Sorry, but estimating routes and timing is just expensive and slow. It's still quicker than doing it by testing manually!

The deck hold that allows vehicles to work on a moving ship (hello, top gun) works. With caveats. See the CBM Adelaide addon for a working example. Wheeled vehicles, airplanes are ground vehicles, and helicopters work. What doesn't work as well is players. Gun fights on the ship aren't going to feel good because the character model is treated as a foot or so behind where the visually are. I couldn't find a solution for that. Also, ragdolls kinda workable, but have some issues. This is actually an engine limitation. There are also other buggy cases where the movement of the ship sometimes gets treated as a collision against the player causing knock, ragdoll, or even death. Finally, AI can move around the ship provided it is not moving. Navmesh rebuilds are expensive performance wise, and are required while the ship is moving.

# Catalina Boat Mixer

A framework for driveable boats. Take a fishing boat out in [Try Montique](../Montique/README.md), helm a landing ship in [Try HMAS Adelaide](../Adelaide/README.md), or fly from **Adelaide Demo Deck**.

## Helm and hull

- **Controls.** Space switches modes. Direct centres on release. Helm Hold keeps throttle (W/S) and rudder (A/D) between captains. Shift for quick changes, Ctrl for fine ones. Release and press again to cross zero. The third-person HUD shows both settings.
- **Propulsion.** Fixed-screw thrust, steerable outboards and opposed pods for pivots at neutral. Props follow engine revs and stop before reversing. Optional unlimited fuel.
- **Handling.** Native buoyancy with optional reserve lift and wave response. Assisted steering and acceleration, drift resistance and coasting rudder. Grounded ships settle and wake under thrust or impact. Swimmers can push or right equipped boats.

## Damage and repairs

- **Flooding.** Water in hull compartments changes list and trim. Submerged breaches admit more water. Flooded engine rooms or submerged intakes stall propulsion. Repair hull or engine at sea with a wrench. Restart after drainage.
- **Wrecks and impacts.** Large hulls take local blast and fire damage. Optional crash damage uses speed relative to the ship. Destruction opens every compartment, breaks anchor lines and sinks the wreck.

## Decks and fittings

- **Flight decks.** Cargo, cars, wheeled aircraft and helicopters ride the deck in multiplayer. Parking holds release as vehicles drive or lift off. Boats can manoeuvre in moving wet docks.
- **Crew.** Spawn aboard, walk the deck, use doors, remove casualties and drop gear. AI can board and walk a stopped ship. Workbench and Game Master snap loads to the deck. Motor Pool pads spawn and restock vehicles on deck or in water.
- **Anchors.** Lower or weigh fluke, claw and stockless anchors singly or together. Winch sounds, dash lights, deployed counts and broken-line warnings.
- **Fittings.** Depth sounder, compass, fuel and RPM gauges, swinging key float, faction flags and paint variants. Navigation lights, day/night circuits and emergency lights on wrecks.
- **Effects.** Bow spray and waves, stern foam, propeller wash and swirl, splashes at wave height, and hull impact sounds and particles.

## Boat and scenario tools

- **Navigation.** Script an empty helm. Direct mode holds throttle per leg. CBM mode brakes, rejoins the route and adapts to damage. Loop routes or resume after a player yields the helm. Workbench previews course and timing.
- **Events.** Start engines, sound horns, lower anchors, set fires, damage, repair or flood by time, position or arrival. Randomise water levels or helm orders. Start damaged, burning or anchored.
- **Hull authoring.** Inherit `CBM_Boat_Base.et`. Measure hulls, build colliders and water-erasing meshes, and fit buoyancy. Sea trials record roll, pitch, speed, stopping and turning in waves. [Technical guide](README-TECHNICAL.md)

Requires Arma Reforger, Nobody's Sea, Physics Moorings, Motor Pool and VoroDeploy.

## Credits

Anchor loops adapt *chain movement* by castlegardener and *anchor raising* uploaded by freesound_community under the Pixabay Content License. [Credits](PROVENANCE.md)

## License

[Community Code License](license.txt) for original work.
<!-- Add the public terms URL here before publishing. -->
