Implementing this was a mistake on my part. I had no idea how much work it would be. The game has very simple frameworks for vehicles floating in water, and it was an insane amount of work to make it feel almost kinda authentic.

Anyways, see the Montique implementation for a small boat implementation or the Adelaide for a large boat. The tuning scripts aren't a waste of time, but they're also more of a starting point. If you're going to do it yourself, I wouldn't use them. They're useful an agent to get started for you.

Also, the navigation scripting tools are slow in the workbench. Sorry, but estimating routes and timing is just expensive and slow. It's still quicker than doing it by testing manually!

# Catalina Boat Mixer

Catalina Boat Mixer gives boat add-ons helm controls, propulsion, buoyancy, flooding, anchors and water effects.

## Helm and propulsion

- Press Space to switch between Direct controls and Helm Hold. Helm Hold retains throttle and rudder after the controls are released. The third-person HUD shows the mode and both settings.
- The next captain inherits the helm settings. Stopping the engine resets them.
- Outboard and pod motors drive the hull. Propellers spin with engine revs and stop before reversing thrust.
- Scenario authors can enable infinite fuel.

## Flooding and damage

- Damaged compartments fill with water, changing how a boat sits and lists. A wrench repair lets them drain.
- A flooded engine room or submerged intake drowns the engine. Restart it once it dries.
- Destroyed boats sink and settle as wrecks.

## Crew, decks and anchors

- Crew can stand, spawn and use doors on moving decks. Flight decks carry vehicles and helicopters.
- AI can board through authored doors. A Motor Pool pilot can follow a boat route.
- Boats can emit bow spray, wakes, foam and propeller wash.
- Fluke, claw and stockless anchors use Physics Moorings. The HUD shows lowered anchors and broken lines.

## Requirements

Arma Reforger, Nobody's Sea, Physics Moorings, Motor Pool and VoroDeploy. For a driveable example, see Montique.

## Credits

The small anchor chain loop is adapted from chain movement by castlegardener. The large anchor loop is adapted from anchor raising, uploaded to Pixabay by freesound_community.

## License

Community Code License.
<!-- Add the public terms URL here before publishing. -->
