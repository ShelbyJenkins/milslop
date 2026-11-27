# Native character tuning

Open [LLG_CharacterTuningTest](../Worlds/Testing/LLG_CharacterTuningTest/LLG_CharacterTuningTest.ent)
for a Workbench scene containing one editable US rifleman on the
flat test terrain. It has no gravity zones, vehicles, props or input-driving
fixtures. Native game-mode, controller, faction, loadout and radio support
entities are present, but do not add playable actors. The retired character
experiments are removed from the addon, and this scene adds no scripts.

## Edit the character you will control

1. Stop Play before editing. Open `LLG_CharacterTuningTest` and find
   `PlayerCharacter` in the editable `default` layer. Double-click its hierarchy
   entry to focus the viewport on it.
2. In Object Properties, use the entity-instance scope to keep changes in this
   world. Select `SCR_CharacterAnimationComponent` and expand its nested
   `SCR_CharacterCommandHandlerComponent`. Inspect its `MoveSettings` and use
   the property filter for `fall`, `jump` or the parameter you are investigating.
   The character controller and ragdoll components are also inherited and
   accessible. Native fall timing is not a ragdoll gravity multiplier.
3. Leave the animation graph and animation instance references alone unless
   intentionally testing a replacement. Editing the shared base-game graph
   would not be a character-instance change.
4. Save the world. In the Play dropdown, turn **Play from camera position off**,
   then start ordinary local Play. The placed controller's `PlayerEntityName`
   targets `PlayerCharacter`; its fallback character prefab is empty. There is
   no automatic loadout spawn to replace the edited actor. Do not rename the
   character without also updating that controller field.
5. Check firing, reloading and jumping at the baseline first. Stop Play, change
   one setting, save, and start a fresh session for each comparison. Do not rely
   on edits during Play being retained or on cached native settings updating live.

The character derives from the local editable
[LLG_TuningPlayer prefab](../Prefabs/Testing/LLG_TuningPlayer.et). Editing that
prefab is another option; it does not override the vanilla US rifleman used
elsewhere. Avoid adding conflicting instance overrides if using prefab-level
settings for your comparisons. Native values have not been retuned in the
supplied prefab.

## Repeatable falls

The actor starts on the floor so ordinary input can be checked first. To start
airborne, move `PlayerCharacter` upward with the vertical gizmo or change its
Y coordinate, save, and restart Play with camera-position spawning still off.
No script moves it back to the ground. Restore its saved ground placement to
compare ordinary jumps. Normal gravity, collision and fall damage remain in
effect; a high drop can injure or kill the actor.

Automatic respawn and the pause-menu Respawn option are disabled for this
single-actor lab. Stop and restart Play after death to restore the saved scene
and the same edited character. This is a local Workbench authoring scene, not
a multiplayer spawning scenario.

The tuning-world validation record is in the private repository under
`EnfusionMods/LocalizedLowGravity/docs/validation.md`.
