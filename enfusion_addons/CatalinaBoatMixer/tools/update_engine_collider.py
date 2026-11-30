"""Add or reposition a native engine FireGeo box in any CBM boat collision FBX.

Run in Blender: blender --background --python update_engine_collider.py --
  <collision.fbx> --name UBX_FG_Engine_01 --center X Y Z --size X Y Z
  [--angles PITCH YAW ROLL]

Coordinates are boat-local Workbench metres. Use a separate box for each engine,
inside its machinery geometry, and bind its name to a Core CBM_EngineHitZone.conf
instance with the matching compartment slot. This does not resize flooding regions.
Reimport the FBX in Workbench to rebuild its XOB before running the boat.
"""

import argparse
import math
import re
import sys
from pathlib import Path

import bpy


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("fbx", type=Path)
    parser.add_argument("--name", default="UBX_FG_Engine_01")
    parser.add_argument("--center", nargs=3, type=float, required=True)
    parser.add_argument("--size", nargs=3, type=float, required=True)
    parser.add_argument("--angles", nargs=3, type=float, default=[0, 0, 0], help="Workbench pitch, yaw and roll in degrees, matching the machinery region")
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:])
    if not re.fullmatch(r"UBX_FG_Engine_[A-Za-z0-9_]+", args.name):
        parser.error("--name must start with UBX_FG_Engine_ and contain only letters, digits or underscores")
    if min(args.size) <= 0:
        parser.error("--size must contain positive dimensions")
    if any(not math.isfinite(value) for value in args.center + args.size + args.angles):
        parser.error("coordinates, dimensions and angles must be finite")
    source = args.fbx.resolve(strict=True)
    meta = source.with_suffix(".xob.meta")
    metadata = meta.read_text(encoding="utf-8")
    if "   GeometryParams {" not in metadata:
        parser.error("the model metadata must already contain GeometryParams")

    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.delete(use_global=False)
    bpy.ops.import_scene.fbx(filepath=str(source))
    old = bpy.data.objects.get(args.name)
    if old:
        bpy.data.objects.remove(old, do_unlink=True)
    x, y, z = args.center
    width, height, length = args.size
    bpy.ops.mesh.primitive_cube_add(size=1, location=(x, z, y))
    box = bpy.context.object
    box.name = args.name
    box.dimensions = (width, length, height)
    from mathutils import Matrix
    sys.path.insert(0, str(Path(__file__).resolve().parent))
    from measure_hull import angles_to_matrix
    rotation = angles_to_matrix(args.angles)
    frame = (0, 2, 1)
    box.rotation_euler = Matrix([[rotation[i][j] for j in frame] for i in frame]).to_euler()
    box["usage"] = "FireGeo"
    material_name = "engine_0B9EB7B9C8DCC6A5"
    material = bpy.data.materials.get(material_name) or bpy.data.materials.new(material_name)
    box.data.materials.append(material)
    bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)
    for obj in bpy.data.objects:
        obj.select_set(obj.type in {"MESH", "EMPTY", "ARMATURE"})
    bpy.context.view_layer.objects.active = box
    bpy.ops.export_scene.fbx(
        filepath=str(source), use_selection=True,
        object_types={"MESH", "EMPTY", "ARMATURE"}, use_custom_props=True,
        add_leaf_bones=False, bake_anim=False, check_existing=False,
    )

    # Keep the native import preset and penetration material explicit in the resource.
    geometry = f'''    GeometryParam {args.name} {{
     LayerPreset "FireGeo"
     SurfaceProperties {{
      "{{0B9EB7B9C8DCC6A5}}Common/Materials/Game/VehicleParts/engine.gamemat"
     }}
     Mass 0
     Margin 0
    }}'''
    pattern = r"    GeometryParam " + re.escape(args.name) + r" \{.*?\n    \}"
    if re.search(pattern, metadata, flags=re.S):
        metadata = re.sub(pattern, lambda _: geometry, metadata, flags=re.S)
    else:
        metadata = metadata.replace("   GeometryParams {", "   GeometryParams {\n" + geometry, 1)
    meta.write_text(metadata, encoding="utf-8")
    print(f"CBM_ENGINE_COLLIDER name={args.name} center={args.center} size={args.size} angles={args.angles} fbx={source}")


if __name__ == "__main__":
    main()
