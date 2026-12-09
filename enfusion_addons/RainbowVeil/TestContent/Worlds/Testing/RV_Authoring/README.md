# RainbowVeil authoring and default preview

`RV_Authoring` is the default world for editing and reviewing RainbowVeil
settings, rules, and presentation features. It is the existing
`RV_DefaultPreview` world renamed, with its current geometry and tuning retained.

Open `TestContent/tools/Open-World-RV_Authoring.cmd` from the RainbowVeil addon. It is the
only launcher for this world. The world resource is
`{440DB683223B438F}Worlds/Testing/RV_Authoring/RV_Authoring.ent`.

## Authoring in Workbench

- Select `RV_AuthoringZone > Settings`. The entity has no settings of its own.
  Boundary (Corner Roundness, Outer Bounds) is on its Curtain component and
  Ground Line is on its Debug component, `RV_DebugSettingsComponent`;
  **Rules**, **Curtain** and **Environment** collect the feature controls in
  collapsible categories.
- `RV_AuthoringGameMode` carries the zone provider and `RV_RuntimeComponent`.
  The shared runtime prefab installs all current presentation and rule adapters.
  Enable the feature within its settings category to exercise it.
- Restart Play after changing settings that are read at startup. Enable
  Environment Probe and its debug bounds here to inspect runtime volumes.
- The overhead review camera uses near-vertical full-arena framing and inverted
  vertical turn input so mouse pitch follows the expected direction.

`RV_AuthoringGameMode` also carries `RV_AuthoringNightComponent`. Its Start
At Night checkbox starts Play at 23:30 in this world only; clear it for the
parent world's daytime. Restart Play after changing it.

The world keeps its resource GUID and the Zone ID `default_preview`. Entity
names are editor labels.

## Shared defaults workflow

To edit shared defaults in this world, select the Settings child and change the
Object Properties inheritance dropdown from **Entity instance** to
**RV_DefaultSettings.et**. Save the world to save the prefab changes too.
For a local experiment, keep **Entity instance** selected, review in Play, then
use **Apply value to prefab** for a chosen property or **Apply to prefab** for
the instance's changes. Restore promoted local overrides so the preview follows
later defaults. Arenas and matchups retain their deliberate overrides and
inherit everything else when they load the updated configuration.

The preview's Settings child inherits the shared prefab and carries a few
fixture overrides, among them Rules Enabled and inner-wall particle containment
on, tornadoes off and the glass Extra Walls at 10 m offsets. Promote reviewed
changes to the prefab and reset their instance overrides so this world and new
arenas follow the same defaults. Applying the complete preset to existing
arenas also requires resetting their arena and matchup Settings overrides.

New features are installed once in `Prefabs/Runtime/RV_DefaultRuntime.et`,
with controls in the appropriate shared settings group. Geometry, IDs and
geometry-specific probe assets remain owned by their arenas. See the complete
[shared defaults workflow](../../../../docs/SHARED_DEFAULTS.md), including native
prefab-array behavior.

The shared defaults also turn on the static shadow caster, and this world
authors no Shadow Caster overrides. In Play on a client the closed loop builds
flat, invisible tiles at the wall top, logged as
`RV_CURTAIN event=shadow_caster_tiles` at `-logLevel debug` with Debug Logging on
the runtime curtain component; a dedicated host builds none. Look for the band between the walls shaded up to a thin lit gap at the
inner wall, and no shade inside the play area. The gap comes from the inherited
+2 m inner edge offset, which keeps shade out of the play area. The shadow is a
hard cutout and is not drawn beyond about 150 m from the camera, so review it
from near the band. [Presentation](../../../../docs/PRESENTATION.md) owns the
design.

[RainbowVeil validation](../../../../docs/validation.md) owns the checks.
