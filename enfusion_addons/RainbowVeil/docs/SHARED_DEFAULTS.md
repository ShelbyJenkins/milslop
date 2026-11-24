# Shared defaults and feature authoring

`RV_Authoring` is the default preview and authoring world. Shared settings live
in `Prefabs/Authoring/RV_DefaultSettings.et`; shared feature installation lives
in `Prefabs/Runtime/RV_DefaultRuntime.et`. Consumers reference these resources
through prefab inheritance, so an updated RV addon supplies new defaults and
features without copying the authoring world's layer.

## Authoring structure

```text
Game mode
  RV_PlayZoneComponent
  RV_RuntimeComponent

Zone polygon or circle
  RV_ZoneConfigurationComponent (Zone ID)
  Settings (RV_ZoneSettingsEntity, inherits RV_DefaultSettings.et)
    RV_ZoneRulesSettingsComponent
    RV_CurtainSettingsComponent (Boundary)
    RV_EnvironmentSettingsComponent
    RV_DebugSettingsComponent (Ground Line)

Matchup (the consumer selects this entity for one match)
  Settings (RV_ZoneSettingsEntity, also inherits RV_DefaultSettings.et)
    RV_ZoneRulesSettingsComponent
    RV_CurtainSettingsComponent (Boundary)
    RV_EnvironmentSettingsComponent
    RV_DebugSettingsComponent (Ground Line)
```

Select **Settings** under the zone. The entity has no settings of its own; its
grouped components hold them. **Rules** contains bleed, vehicle damage and
feedback, radio range, vision darkening and chromatic aberration. **Curtain**
contains boundary (Corner Roundness, Outer Bounds), general, inner and outer
wall controls. **Environment** contains smoke, glints, environment probes and
the roof shadow caster. **Debug** contains the ground line. Each feature keeps
its own enable flag and category.

The **Rules**, **Curtain** and **Environment** components each have their own
master in **General**: **Rules Enabled**, **Curtain Enabled** and
**Environment Enabled**. Masters inherit per property
through shared defaults, arena and matchup just like other controls. Turning a
master off preserves all individual feature values; turning it back on resumes
the features that are individually enabled. Rules use the logical boundary even
without physical walls. Curtain controls only wall meshes, collision and object
occluders. Environment can use the calculated paths and heights with curtains
off. The ground line, on the Debug component, has no master and stays
independent of all three masters.

Inner names the play-area side; outer names the side away from the play area.
These names also apply to a straight wall, which uses the same Settings prefab.
Its root's `RV_StraightWallConfigurationComponent` owns Inside Side, RGB Cycle
Distance and Extend To Skybox, and its path and point entities own movement
([straight-wall authoring](STRAIGHT_WALL.md#authoring)).

The polygon retains its Vector Tool geometry and Zone ID. **Corner Roundness**
lives on the Settings child's **Curtain** component under **Boundary** and
follows the same inheritance as other settings. It shapes the common wall,
the outer wall and the gameplay boundary.

Arena and matchup authors use the same Settings prefab and controls. The
`AL_Matchup_TimedTeamDeathmatch.et` starter includes its Settings child. For a
custom matchup, drag `RV_DefaultSettings.et` beneath it and change only the
values that differ. No separate override prefab is needed.
Existing grouped components directly on zones or matchups remain supported;
their authored values take precedence over that host's Settings child.

Both parent and child have native `Hierarchy` components. The Settings prefab
member has a stable entity ID so downstream prefab and world overrides address
the inherited member. Keep that ID when editing resource text; the label
`Settings` is only an editor name.

Nested setting blocks follow the same rule. `RV_DefaultSettings.et` owns
separate **RGB Plasma** and **RGB Smoke** blocks. A Settings child inherits one
only while its block carries the prefab block's ID. A block with any other ID
replaces the prefab's block: fields it leaves unset take script defaults, and
later prefab edits never reach it. Workbench keeps the ID when a field is
edited in the panel. When editing resource text, copy the ID from the prefab
for either block. **Regular Smoke** is an add/remove array, shipped with two
entries migrated from the former Sky and Inner fields. A populated override
array replaces that whole inherited
list, following the Extra Walls pattern.

A change that removes, renames or re-parents a prefab's nested block updates or
deletes the matching blocks in every inheriting world and prefab in the same
change. A new nested setting gets its block in `RV_DefaultSettings.et` in the
change that adds it, so worlds that edit it patch that block instead of
creating their own.

## Resolution and overrides

Resolution proceeds in this order:

1. The Settings child's native prefab chain: RV defaults, any consumer prefab,
   and the arena instance's saved overrides.
2. Explicitly authored properties on settings components directly on the zone.
3. Explicitly authored properties on the selected matchup's Settings child,
   stopping before `RV_DefaultSettings.et` in its prefab ancestry.
4. Explicitly authored properties on settings components placed directly on
   that host.

Shared prefab values are applied through the arena once. An untouched matchup
Settings child is neutral, even when the shared prefab explicitly enables a
feature that the arena disables. Edits in matchup-specific prefab layers still
count as overrides. All RainbowVeil fields on the reused Settings child's
grouped components can override their arena counterparts.

An override that changes **Minimum Clearance Above Highest Terrain** inherits
the arena's materials, enable flags and other authored properties in that same
component; wall thickness is fixed (0.01 m for the inner wall, set by shape for
the outer wall) and cannot be overridden. Named smoke subgroups also merge their
individual fields. Selecting another host starts from fresh arena settings;
clearing the override restores the arena.

The authored-property state is the override mask. An explicit Off, zero, or
empty resource value is an override even when it happens to equal a script
default. Restore a property to its prefab/default state in Workbench to resume
inheritance. Disabled features retain their tuning for later use. Resource
getters may still apply their documented built-in fallback for an empty path.

Inheritance is per property: **shared defaults → arena → matchup**. Changing
one value on a grouped override does not claim the other values in that group.
Reset the property's override in Workbench to inherit again. If a matchup
prefab also authors that property, resetting an instance restores the matchup
prefab's value; reset it at that authoring level to follow the arena instead.

Workbench's native property panel displays its prefab inheritance, so an
untouched matchup field can display the shared prefab value while runtime
inherits a different arena value. The arena-to-matchup relationship is resolved
by RainbowVeil; it is not another native prefab ancestor. Resetting clears the
authored override even when the resulting inspector value differs from the
effective arena value.

### Extra Walls and Everon

**Extra Walls** has no replacement control. A populated list on a polygon or
playlist override replaces the inherited list; to drop inherited walls on an
override, author them disabled. Native prefab arrays still concatenate, so keep
the list at one authoring level.

The shared Settings prefab owns the extra-wall entries used by the authoring
preview. An arena or matchup inherits them as prefab array members: authoring
more extra walls there adds to them rather than replacing them. Disable an
inherited entry to drop it for one arena.

A Mil Slop arena's Settings child is an `RV_DefaultSettings.et` instance.
Keep shared tuning in the RV prefab; existing arena and matchup overrides still
take precedence until reset.

## Change and publish a default

1. Open `tools/Open-World-RV_Authoring.cmd` and select
   `RV_AuthoringZone > Settings`.
2. To edit shared defaults while staying in the world, change the Object
   Properties inheritance dropdown from **Entity instance** to
   **RV_DefaultSettings.et**. Edit the grouped components (Rules, Curtain,
   Environment or Debug) and save the world; Workbench saves the modified
   prefab too.
3. To try values locally first, leave the dropdown at **Entity instance** and
   restart Play to review them. Use **Apply value to prefab** from a property's
   context menu to promote a chosen value to **RV_DefaultSettings.et**. **Apply
   to prefab** promotes the instance's changes together. Save the world after
   applying changes. Restore promoted local overrides so the preview follows
   later defaults, keeping intentional arena-specific settings local.
   Saving an instance edit alone changes only this preview. To apply a complete
   shared preset to existing arenas, also reset the corresponding arena and
   matchup Settings overrides; those saved values otherwise take precedence.
4. Review an untouched starter, an arena with one override, and an explicitly
   disabled feature. Select an override and clear it. Restart Play after
   editing startup settings; an accepted zone or override selection publishes
   the normal runtime revision.
5. Save and distribute the changed RV addon resources with the normal build or
   source update. Consumers must load that updated dependency. Unsaved editor
   values do not propagate to another world or an already running session.

Geometry, IDs, scenario selection and geometry-specific probe bakes stay local.
Do not promote a probe asset fitted to one arena into shared defaults.

The shared prefab turns **Roof Shadow Caster Enabled** on, which builds the
shadow roof only, and sets both edge offsets to 2 m: the inner edge sits 2 m
outward of the authored play-zone boundary and the outer edge 2 m outward of
the outer wall. Its material stays at the script default. The script default is
off, so settings that do not inherit this prefab build no caster. An arena that
needs no caster turns it off with its own enable flag, as Everon's Saint-Pierre
arena layer does.

Workbench's [prefab editing guide](https://community.bohemia.net/wiki/Arma_Reforger:Prefabs_Basics#Editing_entity_prefab_properties)
describes both inheritance-tree editing and applying instance values to a
prefab. An existing local override can mask a shared change in the preview.

## Add a feature once

Consumers install `RV_RuntimeComponent` beside `RV_PlayZoneComponent` on the
game mode. It creates one local `RV_RuntimeEntity` from the shared runtime
prefab on each machine during world initialization. Early creation preserves
native probe volume collection. It starts the hosted rules when the game mode
starts and deletes the host when the game mode is deleted.

Consumers that call a feature's match lifecycle methods must first resolve its
owner with `RV_RuntimeComponent.ResolveFeatureOwner(gameMode)`, then find the
component on that entity. For example, Everon uses this for the curtain's
match-root binding and teardown. A direct lookup on the game mode misses the
shared instance.
Changes to this ownership or a consumer's lifecycle adapter must pass
[Everon's runtime regression gate](https://github.com/ShelbyJenkins/mil-slop/blob/main/EnfusionMods/MilSlopEveron/docs/RUNTIME_VALIDATION.md),
which exercises the actual consumer lookup and a complete host handoff.

To add a new RV feature:

1. Add its controls to the appropriate settings group (Rules, Curtain,
   Environment or Debug), preserving the `RV_SettingsComponent`
   authored-property convention and the typed resolved settings/getter
   contract. Choose the shared enable default deliberately.
2. Add its runtime component to `RV_DefaultRuntime.et`. Rules derive from
   `RV_RuntimeRuleComponent` and receive `OnGameModeStart`; no per-consumer
   adapter list needs updating. A consumer extending the runtime should inherit
   this prefab instead of copying it.
3. Read the selected configuration through `RV_BoundaryRuntime`, respect the
   provider revision lifecycle, and own cleanup and authority gates. Each
   machine has a local host; server rules still run only on the server and
   camera/visual rules run only for the local client.
4. Review the feature in `RV_Authoring` and a consumer. Features that create
   visual geometry must not introduce physics or navigation side effects.
   Existing explicitly configured outer-wall collision is a separate channel.

The shipped installation contains curtain, marker and TastyWax-backed smoke
presentation plus the six existing rule adapters. This change does not add a
new gameplay rule or alter their sampling/authority algorithms.

## Compatibility

A fixture with settings directly on a zone and no Settings child still
materializes those components as its base configuration; this is supported.

**Rules only ever start from the shared runtime.** `RV_RuntimeComponent` is the
single installation seam, so a rule component placed directly on a game mode is
never activated. Presentation components may still be authored on a zone entity,
and those stay dormant when a runtime hub is also installed so a channel is not
rendered twice. Adding settings alone does not install runtime behavior.

Current native observations and untested deployment cases are recorded in
[validation](validation.md#rv-shared-defaults-001--shared-authoring-and-runtime).
