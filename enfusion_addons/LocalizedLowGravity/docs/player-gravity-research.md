# Native character gravity

An upright character is not a free dynamic rigid body, but its native airborne
movement does respond to the world's gravity vector. The distinction is
**global gravity versus independently adjustable character gravity**, not
characters having no gravity. The ragdoll component's gravity setting is not
an upright-locomotion multiplier.

## Workshop inspection

Three published low-gravity mods were downloaded and read. All depend only on
the base game; their scripts and relevant world, prefab, and configuration
files were inspected without executing their scenarios or adding them as
project dependencies.

- [Luna](https://reforger.armaplatform.com/workshop/6677132F50C8BBBD-Luna),
  version 1.0.2: `Luna_World_Layers/default.layer`, line 11, enables
  `OverridePhysicsSettings`; line 12 sets `PhysicsGravity 0 -1 0` on
  `GenericWorldEntity world`. No character scripts are shipped. Two ice-plane
  prefabs also disable their own rigid-body gravity; that is unrelated to
  character movement.
- [Idylla](https://reforger.armaplatform.com/workshop/68A373458B98CCC1-Idylla),
  version 0.0.8: `Worlds/idylla_Layers/default.layer`, lines 19 and 20, uses
  the same world override with `PhysicsGravity 0 -0.81 0`. No character
  movement scripts are shipped. Its FIA character prefab changes loadout/UI
  configuration, not character gravity.
- [LowGravityMod](https://reforger.armaplatform.com/workshop/685710656DC06FCD-LowGravityMod),
  version 1.0.0: the sole packed file is
  `Scripts/Game/GameMode/LowGravity.c`. It extends `SCR_BaseGameMode.EOnInit`,
  calls the inherited initialization, and sets world gravity to `0 -2.02 0`
  through `PhysicsWorld.SetGravity`.

None supplies a per-character gravity multiplier, a localized zone, a
look-controlled gravity system or a replacement floating command. All three
achieve their advertised low gravity by changing the world setting. Values are
accelerations in metres per second squared, not gravity multipliers.

Third-party assets and scripts are not vendored into this add-on. Metadata
reports APL for all three; inspection is not a decision to incorporate or
redistribute their content.

## What can be reused conceptually

Bohemia documents [PhysicsWorld.SetGravity](https://community.bistudio.com/wikidata/external-data/arma-reforger/EnfusionScriptAPIPublic/interfacePhysicsWorld.html)
as a global change. Its entity argument selects the world; passing a character
does not make the operation character-local. It therefore cannot directly
represent two players looking in opposite directions or one player outside
the authored sphere. Changing it separately on network peers is not a safe
substitute for per-entity gravity.

The public [character animation-physics API](https://community.bistudio.com/wikidata/external-data/arma-reforger/ArmaReforgerScriptAPIPublic/interfaceBaseAnimPhysComponent.html)
exposes a gravity enable switch. The inspected controller/fall interfaces
expose jump initiation, velocity reads and landing operations, but no verified
runtime per-character gravity scalar or vector setter was found. Jump speed
is an initial condition, not continuous gravitational acceleration.

Before resuming zone-controlled character flight, establish a character-local
mechanism that preserves native walking, jumping, weapons and compartment
transitions. These three mods confirm the global path but do not establish
that local mechanism. The scripted floating command and automatic character
experiments have been removed from the addon; they are not current options.
The independent native character-tuning world remains available.

## Native engine comparison

Findings from the retired global-gravity fixture, not a current runnable test
and not a feature of the localized field. Unpossessed airborne and grounded
riflemen and a dynamic crate were observed through five global-gravity phases
on a dedicated server with no connected player.

An airborne character's vertical velocity after roughly two seconds was -19.95 m/s at normal -9.81 Y
gravity, -4.04 at -2.02, -1.97 at -1, and -1.62 at -0.81. At upward +2.45
gravity, it rose from Y=30 to approximately Y=34.86 with vertical velocity
4.82 m/s. Every airborne checkpoint reported native falling, no scripted
command and no ragdoll. The character initially on the ground stayed there,
including under upward gravity. The crate also responded to the world setting.

This supports native airborne response to global gravity and nothing else: not
a per-character setter, grounded lift-off, player weapons or jumping, animation
quality, zone isolation, or multiplayer. Startup timing and native damping make
the figures unusable as precision acceleration calibrations.

The retired scripted-character route failed the user's input review, including
firing and jumping outside a zone. Later diagnostic changes did not establish
an accepted floating-player implementation. Keep that failure separate from
the native global-gravity findings above.
