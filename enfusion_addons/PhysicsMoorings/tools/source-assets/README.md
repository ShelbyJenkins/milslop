# Physics Moorings asset sources

Blender masters hold editable S3 socket/cable geometry and LODs; S3 textures
are packed. Cleat and PadEye have packed Blender masters; VineGrip uses its imported FBX as
its editable source.
Workbench excludes this tools directory from the runtime build.

- `Cleat_01/Cleat_01.blend` retains the authored horn/post/foot control mesh, clean bake source, three LODs and original colliders. LOD budgets are 800/250/80 triangles; packed 1024-pixel textures retain the original finish with normals baked from the clean surface.
- `PadEye_01/PadEye_01.blend` retains the authored plate/bolt/bail control geometry, the dense bake source and three LODs. LOD budgets are 800/300/130 triangles; packed 1024-pixel textures carry the original galvanised finish with normals and occlusion baked from the clean surface.
- `PM_CableSocket_S3/PM_CableSocket_S3.blend` exports P/N variants to
  the add-on's `Assets/Mooring/PM_CableSocket_S3/`.
- `PM_MooringCableSegment_01/PM_MooringCableSegment_01.blend` exports to
  the add-on's `Assets/Rope/PM_MooringCableSegment_01/`.
- `PM_MooringCableFiller_01/PM_MooringCableFiller_01.blend` exports to
  the add-on's `Assets/Rope/PM_MooringCableFiller_01/`.

The retained FBXs are beside their built models under
`Assets/Mooring/`: `Cleat_01/`, `PadEye_01/` and
`VineGrip_01/`. Workbench builds the 512 px BCR and NMO maps from the PNGs in
`Textures/`.

Keep imported FBXs beside their `.xob`/`.meta` files. Preserve mesh/material names,
including S3 `BR_` import labels. Meta files own resource GUIDs and material assignments.

The S3 exit is 0.75 m along local +X; set Mouth Distance accordingly. The receiving
mount owns articulation and Lift Keys. See [cable authoring](../../docs/cables.md#sockets-and-cable-visuals).
[NOTICE](../../NOTICE.md) owns attribution and permissions.
