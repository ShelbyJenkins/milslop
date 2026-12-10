Currently only usable for ocean and river currents, and private usage or if you are hosting on a windows server. A BI ticket was opening reporting the problem: windows and linux ocean waves are generated differently so if you go beyond sea state 3 on a linux server you'd have a really bad time. It should be an easy fix so I hope they'll fix it soon. 

The other issue is that it's impossible to smoothly transition the sea states visually. Each change in their physical geometry results in a visual jump of the surface. It might not be a huge issue, but it definetly breaks immersion. This mod covers it up by using a quick lighting and thunder effect that hides the player's vision. 

Oh, and big waves look bad on the shore. The game is setup for small waves to break on the beach. Large waves have a problem.

Ocean currents are also unidirectional. There is nothing I could easily do to implement a current map to account for in game underwater terrain - at least not generically. It would be possible of course if you wanted to do it for your terrain specifically. 

I mean, you also might just want to use this for the beachball and the beachball generator so you have something to kick around when you get bored waiting for your friends to get dressed at the armory.

SEA STATES
- Ten sea states, WMO codes 0 (calm) to 9 (phenomenal), each a pair of tuned ocean materials with a measured wave height.
- Three sea controller prefabs. Weather Drives Sea sets the sea state and wave direction from the world's wind. Independent, Weather Direction runs a schedule while waves travel with the world's wind. Independent runs the schedule alone. None of them changes the world's weather.
- A transition passes through every state in between. The sea changes only under a brief white flash, with lightning and thunder just before it, once per half metre of wave height, so nobody watches the ocean jump.
- Every player sees the same sea, and a player who joins late sees the current sea at once.

CURRENT
- Ocean current pushes boats, vehicles, floating props and actively swimming players and AI. By default it follows the world's wind at 2% of its speed. Turn that off for a fixed current of any speed and direction.
- Each body drifts by its own water drag, so a beach ball reaches the current's speed sooner than a heavy sphere.
- A river controller adds current to a native river. It follows the river through its bends and can run faster where the river falls more steeply.

FLOATING PROPS
- A beach ball and a heavy float sphere, both placeable in Game Master.
- Walk into a beach ball on land to push it, or press Fire with empty hands to hit it.
- A beach ball generator, placed in World Editor, launches beach balls like a particle emitter.
- Floating props and amphibious vehicles rise and fall smoothly on every client, without the small steps of native network movement. This also applies to buoyant vehicles from other mods.

FOR SCENARIO MAKERS (WORKBENCH)
- Place one sea controller per ocean and pick a starting state, an automatic cycle and transition times.
- Server script can change the state, hand the sea to the weather and back, and set the current.
- Actions under Plugins > Nobody's Sea switch and preview sea states, preview transitions and wave direction, edit a state's materials and calibrate its wave height.
- An open-ocean test world includes a wave height display, a transition panel and a height ruler. An Everon river world has a river current playground.
- Experimental: an opt-in component that replaces native movement corrections on a buoyant, client-driven vehicle.

GOOD TO KNOW
Nobody's Sea replaces the base game's island ocean simulation material with a 256x256 grid over a 1111 m patch, so its sea states can blend from it. Every world with the base game's default ocean, Everon included, shows the changed ocean even without a sea controller.

REQUIREMENTS
Arma Reforger only. No other mods are needed.

The GitHub source link is omitted because the repository is private.

LICENSE
Community Code License
