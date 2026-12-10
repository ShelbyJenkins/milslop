Amazing floating docks! They float! They drift! They sink! Bots can navigate them and the FIA can sabatoge them! Wow! Be like Nero and get yours today!

Until the bug that makes larger ocean waves non-viable for multiplayer, these are probably less fun then they should be.

Authoring can be a bit tricky to get them to spawn connected or meeting the shore in a visually appealing way. Especially with everon's shallow beaches. You can connect them to ships (like the adelaide's wet dock), but I didn't implement the connection for them since they do a decent job staying connected via gravity and friction.

Also, the reason the chains are still part of the model (despite doing nothing and being visual only) is because the BI EULA would consider removing them a violation. 

FLOATING DOCKS
- A floating dock with four mooring cables, swimming ladders and a toolbox stocked with a repair wrench.
- Docks join end to end on breakable hinges and ride the waves together. A shore bridge bolts onto a dock and the beach.
- Players and vehicles can cross, and AI navigation follows the docks once they settle.
- Game Master can place docks and the shore bridge.

DAMAGE
- Mooring mounts, bridge bolts and hinge clevises each have their own health. Destroying one releases its cable, bolt or joint.
- A hinge holds while either of its two clevises survives; an overload breaks both.
- A damaged hull takes on water and settles lower. A destroyed dock sinks and is cleaned up as a wreck.
- Docks can start damaged or with chosen moorings already broken.

REPAIR
- With the repair wrench, dismantle a fitting, repair a damaged one, or reset a destroyed one. A reset within reach pulls the bodies back into place.
- Repair a dock's hull at its wall repair point to let the water drain.

FOR SCENARIO MAKERS (WORKBENCH)
- Place docks 50.15 m apart along their forward axis. Hinge markers show green, amber or red alignment, and one action lines up the rest of the chain.
- One configurator sets mooring, hinge and flooding values for every dock, and any dock can override them.
- A demo world on Everon has a four-dock shore chain, its bridge and a separate offshore dock.

REQUIREMENTS
Arma Reforger, Physics Moorings (https://reforger.armaplatform.com/workshop/DFEBE2D19F584025) and Physics Rope (https://reforger.armaplatform.com/workshop/69156B5B321244C9).

The source repository is private.


LICENSE
Community Code License
