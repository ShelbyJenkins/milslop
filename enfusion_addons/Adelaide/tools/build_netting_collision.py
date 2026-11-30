"""Build a walkable Adelaide deck-net collider from the fence's collision geometry.

Supply the source geometry as JSON in the fence's model frame. The boat's
NettingCollision slot applies the same transform as Fence.

    blender --background --python build_netting_collision.py -- <fence-colliders.json> <out.fbx> <out.blend> --export --port 5775
"""

import itertools
import json
import os
import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parents[2] / "CatalinaBoatMixer/tools"))
from build_collision_scene import drive_paths, to_blender

SOURCE_NAME = "UTM_cornerNet01"
COLLIDER_NAME = "UTM_deck_netting"
MODEL_NAME = "CBM_HMASAdelaide_NettingCollision"
ANCHOR_MATERIAL = "{ADE1A1DE00000010}Assets/Vehicles/Boats/Core/CBM_BoundsAnchor.emat"


def source_collider(path):
    data = json.loads(pathlib.Path(path).read_text(encoding="utf-8"))
    colliders = data["colliders"]
    assert len(colliders) == 1 and colliders[0]["name"] == SOURCE_NAME, [c["name"] for c in colliders]
    source = colliders[0]
    assert source["preset"] == "FireView", source["preset"]
    assert source["materials"] == [
        "{1950188BB10D20EA}Common/Materials/Game/Metal/metal_5mm.gamemat"
    ], source["materials"]
    assert len(source["tri_mat"]) == len(source["tris"])
    assert min(min(triangle) for triangle in source["tris"]) >= 0
    assert max(max(triangle) for triangle in source["tris"]) < len(source["verts"])
    return data, source


def build(data, source, fbx_path, blend_path, export, port):
    import bpy
    from EnfusionBlenderTools.core.materials.material_io import create_game_material

    for obj in list(bpy.data.objects):
        bpy.data.objects.remove(obj, do_unlink=True)

    mesh = bpy.data.meshes.new(COLLIDER_NAME)
    mesh.from_pydata([to_blender(point) for point in source["verts"]], [], source["tris"])
    mesh.validate(verbose=False)
    mesh.update()
    obj = bpy.data.objects.new(COLLIDER_NAME, mesh)
    bpy.context.scene.collection.objects.link(obj)
    material = source["materials"][0]
    stem = os.path.splitext(os.path.basename(material))[0]
    mesh.materials.append(create_game_material(stem, f"{stem}_{material[1:17]}"))
    obj["usage"] = "BuildingFireView"

    # EBT needs a visible LOD. These eight 1 mm triangles preserve the source
    # model's bounds without drawing a second fence over the Workshop mesh.
    anchor = bpy.data.materials.new("CBM_BoundsAnchor")
    anchor.use_nodes = True
    anchor.ebt_resource_name = ANCHOR_MATERIAL
    anchor.ebt_enfusion_shader_type = "MatPBRBasic"
    vertices, faces = [], []
    minimum, maximum = data["bbox_min"], data["bbox_max"]
    for sx, sy, sz in itertools.product((0, 1), repeat=3):
        x = maximum[0] if sx else minimum[0]
        y = maximum[1] if sy else minimum[1]
        z = maximum[2] if sz else minimum[2]
        base = len(vertices)
        vertices.extend(to_blender(point) for point in (
            (x, y, z),
            (x + (-0.001 if sx else 0.001), y, z),
            (x, y + (-0.001 if sy else 0.001), z),
        ))
        faces.append((base, base + 1, base + 2))
    lod = bpy.data.meshes.new(f"{MODEL_NAME}_LOD0")
    lod.from_pydata(vertices, [], faces)
    lod.materials.append(anchor)
    lod.uv_layers.new(name="UVMap")
    bpy.context.scene.collection.objects.link(bpy.data.objects.new(lod.name, lod))

    for item in bpy.data.objects:
        item.hide_set(False)
        item.hide_viewport = False
        item.select_set(True)
    bpy.context.view_layer.objects.active = obj

    if export:
        output = pathlib.Path(fbx_path).resolve()
        data_dir = output.parent / "Data"
        before = {p.name: p.read_bytes() for p in data_dir.glob("*.emat")}
        if port is not None:
            bpy.context.preferences.addons["EnfusionBlenderTools"].preferences.port = port
        result = bpy.ops.ebt.export_fbx(
            filepath=str(output), use_selection=False, validation_level="CRITICAL",
            update_surface_materials=False, force_guid_usage=False,
            export_as_single_simple_collider=False, global_scale=1.0,
        )
        assert result == {"FINISHED"}, result
        assert not drive_paths(str(output)), "FBX contains a local drive path"
        after = {p.name: p.read_bytes() for p in data_dir.glob("*.emat")}
        assert after == before, "FBX export created or changed a local .emat"
    bpy.ops.wm.save_as_mainfile(filepath=str(pathlib.Path(blend_path).resolve()))


def main():
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:]
    data, source = source_collider(args[0])
    print(f"{SOURCE_NAME}: {len(source['verts'])} vertices, {len(source['tris'])} triangles")
    if "--check" in args:
        return
    port = int(args[args.index("--port") + 1]) if "--port" in args else None
    build(data, source, args[1], args[2], "--export" in args, port)


if __name__ == "__main__":
    main()
