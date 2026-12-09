IDK if this will be useful for anyone outside my use case. Seems like choosing spawn behavior should be a solved problem and it largerly is. Trick is making it easy to author and generic enough to be reused across different scenarios and types of things being spawned. This mod has nothing you can use as a standalone. Not in the gamemaster and not even in the workbench. It requires integration into something like my `motorpool` addon for spawning vehicles or `milslop-core` for spawning infantry.

VoroDeploy gives Arma Reforger game modes a server-side service for placing players, AI, and vehicles. It picks a position and facing within an authored arena, checks terrain and obstacles, and hands the result back to the mode to create the actor.

In Workbench, place Prefabs/Authoring/VDEP_SpawnArena_Template.et. Draw the arena outline and use its child regions, exclusions, and exact pads to set where actors can appear. Queue teammates together for inward-facing groups and spread large waves across frames.

VoroDeploy requires only Arma Reforger. A game mode must integrate the service in script.

The source repository is private.

Licensed under the Community Code License.
