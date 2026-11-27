# Baiae Bridge asset sources

These Blender files contain the editable geometry, LODs and packed textures.
Workbench excludes this tools directory from the runtime build.

| Source | Imported FBX location under the add-on's `Assets` |
| --- | --- |
| `BB_BridgeBoltLong_01/BB_BridgeBoltLong_01_textured_final.blend` | `BB_BridgeBoltLong_01` |
| `BB_DockCoupler/BB_DockCoupler_LowProfile_02_T1_Enfusion_LODs.blend` | `BB_DockCoupler_01` |
| `BB_RampPlate/BB_RampPlate.blend` | `BB_RampPlate` |
| `BB_TriangularMooringMountFit/BB_TriangularMooringMountFit_rusted_bridge_steel.blend` | `BB_TriangularMooringMountFit` |

Keep the imported FBXs beside their `.xob` and `.meta` files. Preserve the
existing mesh and material names, including `BR_` names used by import bindings.
The `.meta` files own the resource GUIDs and material assignments.
