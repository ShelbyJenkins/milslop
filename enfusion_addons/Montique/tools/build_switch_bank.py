"""Export the helm switch bank from its source blend for Workbench.

Run headless with Blender 5.2.1:
``blender -b --factory-startup --python build_switch_bank.py [-- --output-dir DIR]``

Rockers 1-7 work, from the left, the bow anchor, navigation lights, anchor
light, wall and roof spotlights, cabin lights and deck light. Each is its own
single-LOD model at frame 1, its OFF rest, with its origin on its pivot and
material ``MTQ_HelmSwitchRocker``, so the boat can light and tilt it. The
plate's LOD0 is the plate at frame 1, and its LOD1 is the source's LOD1 without
its rockers. Every model keeps the source's ``MTQ_SwitchBank7_UV`` atlas, and the plate's one material is
``MTQ_HelmSwitchBank7``. The plate, nylon and screw-slot materials multiply
the atlas by a tint, so the BCR map's color is baked from all eight source
materials. Its alpha is the roughness (green) of the metallic-roughness map,
and the NMO map carries a flat normal, that map's metalness (blue) and no
occlusion. The rockers' translucency is not kept.

A rocker model's .xob.meta is written once, before Workbench first imports
it, to pin its GUID and assign ``MTQ_HelmSwitchRocker.emat``.
"""

from __future__ import annotations

import argparse
from pathlib import Path
import sys

import bmesh
import bpy
from mathutils import Matrix
import numpy as np

TOOLS = Path(__file__).resolve().parent
SOURCE = TOOLS / "source-assets/SwitchBank7/Montique_HelmSwitchBank7_Textured.blend"
FOLDER = "Assets/Vehicles/Boats/Montique/SwitchBank"
DEFAULT_OUTPUT = TOOLS.parent / "addon" / FOLDER
STEM = "Montique_HelmSwitchBank7"
MATERIAL = "MTQ_HelmSwitchBank7"
ROCKER_MATERIAL = "MTQ_HelmSwitchRocker"
ROCKER_EMAT = f"{{D2EC98F8B14DAC29}}{FOLDER}/Data/{ROCKER_MATERIAL}.emat"
ATLAS_UV = "MTQ_SwitchBank7_UV"
PLATE = "Montique_HelmSwitchBank7_Static"
ROCKERS = [f"MTQ_SwitchBank7_Rocker_0{i}" for i in range(1, 8)]
# Source rocker: model stem, then the XOB GUID, material-assign ID and
# common-settings ID its meta pins.
WORKING_ROCKERS = {
    ROCKERS[0]: ("Montique_HelmSwitchRocker_01", "6655232D984E10A4", "2B55946733A9A584", "2CAE9C16D7375DFC"),
    ROCKERS[1]: ("Montique_HelmSwitchRocker_02", "3A61F41845E7D05B", "3C75FA1B9BD40BA3", "2A6B6A0FAAFA898D"),
    ROCKERS[2]: ("Montique_HelmSwitchRocker_03", "486D64E2238FAC64", "0860E87250E36495", "0DD4F32293F9DD1E"),
    ROCKERS[3]: ("Montique_HelmSwitchRocker_04", "D112B037C8115A7F", "A09C80E53CAD7404", "9D251DA6C8911620"),
    ROCKERS[4]: ("Montique_HelmSwitchRocker_05", "BF5F8BB99AE29824", "8462AC82E1DE58E6", "A42E4F527AF68D4C"),
    ROCKERS[5]: ("Montique_HelmSwitchRocker_06", "ADE1A1DE00006220", "ADE1A1DE00006222", "ADE1A1DE00006224"),
    ROCKERS[6]: ("Montique_HelmSwitchRocker_07", "ADE1A1DE00006221", "ADE1A1DE00006223", "ADE1A1DE00006225"),
}
# The source LOD1 is one mesh. Its rockers are its red faces.
LOD1_ROCKER_MATERIAL = "Montique_SwitchBank7_RedPolycarbonate"
SIZE = 2048

sys.path.insert(0, str(TOOLS))
from stage_cabin_production_assets import _export_fbx  # noqa: E402


def bake_base_color() -> np.ndarray:
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.device = "CPU"
    scene.cycles.samples = 1
    target = bpy.data.images.new("SwitchBankBaseColor", SIZE, SIZE)
    for material in bpy.data.materials:
        nodes, links = material.node_tree.nodes, material.node_tree.links
        principled = next(node for node in nodes if node.type == "BSDF_PRINCIPLED")
        emission = nodes.new("ShaderNodeEmission")
        links.new(principled.inputs["Base Color"].links[0].from_socket, emission.inputs["Color"])
        output = next(node for node in nodes if node.type == "OUTPUT_MATERIAL")
        links.new(emission.outputs["Emission"], output.inputs["Surface"])
        image_node = nodes.new("ShaderNodeTexImage")
        image_node.image = target
        nodes.active = image_node
    bpy.ops.object.select_all(action="DESELECT")
    for name in [PLATE] + ROCKERS:
        obj = bpy.data.objects[name]
        obj.data.uv_layers.active = obj.data.uv_layers[ATLAS_UV]
        obj.select_set(True)
    bpy.context.view_layer.objects.active = bpy.data.objects[PLATE]
    bpy.ops.object.bake(type="EMIT", margin=16, use_clear=True)
    return np.array(target.pixels[:], dtype=np.float32).reshape(SIZE, SIZE, 4)


def save_tiff(path: Path, pixels: np.ndarray, colorspace: str) -> None:
    image = bpy.data.images.new(path.stem, SIZE, SIZE, alpha=True)
    image.colorspace_settings.name = colorspace
    image.pixels[:] = pixels.ravel()
    image.filepath_raw = str(path)
    image.file_format = "TIFF"
    image.save()


def game_mesh(names: list[str], name: str, material: bpy.types.Material) -> bpy.types.Object:
    depsgraph = bpy.context.evaluated_depsgraph_get()
    parts = []
    for part in names:
        source = bpy.data.objects[part]
        mesh = bpy.data.meshes.new_from_object(source.evaluated_get(depsgraph), depsgraph=depsgraph)
        mesh.transform(source.matrix_world)
        obj = bpy.data.objects.new(f"{name}_{len(parts)}", mesh)
        bpy.context.scene.collection.objects.link(obj)
        parts.append(obj)
    for part in names:
        bpy.data.objects.remove(bpy.data.objects[part])
    bpy.ops.object.select_all(action="DESELECT")
    for obj in parts:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = parts[0]
    if len(parts) > 1:
        bpy.ops.object.join()
    obj = parts[0]
    obj.name = name
    mesh = obj.data
    for layer in [layer for layer in mesh.uv_layers if layer.name != ATLAS_UV]:
        mesh.uv_layers.remove(layer)
    mesh.uv_layers[0].name = "UVMap"
    mesh.materials.clear()
    mesh.materials.append(material)
    for polygon in mesh.polygons:
        polygon.material_index = 0
    return obj


def remove_rockers(lod1: bpy.types.Object) -> None:
    """Delete the rockers from the source LOD1, so they are not drawn twice."""
    mesh = lod1.data
    red = mesh.materials.find(LOD1_ROCKER_MATERIAL)
    bm = bmesh.new()
    bm.from_mesh(mesh)
    rockers = [face for face in bm.faces if face.material_index == red]
    # The seven rockers are alike.
    if not rockers or len(rockers) % 7:
        raise RuntimeError(f"LOD1 has {len(rockers)} rocker faces")
    bmesh.ops.delete(bm, geom=rockers, context="FACES")
    bm.to_mesh(mesh)
    bm.free()
    mesh.update()


def write_rocker_meta(path: Path, guid: str, assign_id: str, common_id: str) -> None:
    lines = [
        "MetaFileClass {",
        f' Name "{{{guid}}}{FOLDER}/{path.name.removesuffix(".meta")}"',
        " Configurations {",
        "  FBXResourceClass PC {",
        "   MaterialAssigns {",
        f'    MaterialAssignClass "{{{assign_id}}}" {{',
        f'     SourceMaterial "{ROCKER_MATERIAL}"',
        f'     AssignedMaterial "{ROCKER_EMAT}"',
        "    }",
        "   }",
        f'   Common TXOCommonClass "{{{common_id}}}" : '
        '"{0877E7C4BB2B2C9A}Configs/System/ResourceTypes/PC/MeshObjectCommon.conf" {',
        "   }",
        "  }",
    ]
    for platform in ("XBOX_ONE", "XBOX_SERIES", "PS4", "PS5", "HEADLESS"):
        lines += [f"  FBXResourceClass {platform} : PC {{", "  }"]
    lines += [" }", "}"]
    with path.open("w", encoding="utf-8", newline="\n") as meta:
        meta.write("\n".join(lines) + "\n")


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output-dir", type=Path, default=DEFAULT_OUTPUT)
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else [])
    output = args.output_dir.resolve()
    (output / "Data").mkdir(parents=True, exist_ok=True)

    bpy.ops.wm.read_factory_settings(use_empty=True)
    with bpy.data.libraries.load(str(SOURCE), link=False) as (source, target):
        target.objects = list(source.objects)
    for obj in target.objects:
        bpy.context.scene.collection.objects.link(obj)
    bpy.context.scene.frame_set(1)

    color = bake_base_color()
    metallic_roughness = bpy.data.images["MTQ_HelmSwitchBank7_Atlas_MetallicRoughness"]
    if tuple(metallic_roughness.size) != (SIZE, SIZE):
        raise RuntimeError(f"Unexpected metallic-roughness size {tuple(metallic_roughness.size)}")
    mr = np.array(metallic_roughness.pixels[:], dtype=np.float32).reshape(SIZE, SIZE, 4)
    bcr = np.dstack((color[:, :, :3], mr[:, :, 1]))
    nmo = np.dstack((np.full((SIZE, SIZE), 128 / 255), np.full((SIZE, SIZE), 128 / 255),
                     mr[:, :, 2], np.ones((SIZE, SIZE))))
    save_tiff(output / f"Data/{MATERIAL}_BCR.tif", bcr, "sRGB")
    save_tiff(output / f"Data/{MATERIAL}_NMO.tif", nmo, "Non-Color")

    # The rockers go first: the plate's export removes their parent.
    rocker_material = bpy.data.materials.new(ROCKER_MATERIAL)
    for name, (stem, guid, assign_id, common_id) in WORKING_ROCKERS.items():
        pivot = bpy.data.objects[name].matrix_world.translation.copy()
        rocker = game_mesh([name], f"{stem}_LOD0", rocker_material)
        rocker.data.transform(Matrix.Translation(-pivot))
        meta = output / f"{stem}.xob.meta"
        if not meta.exists():
            write_rocker_meta(meta, guid, assign_id, common_id)
        _export_fbx(output / f"{stem}.fbx", [rocker])
        print(f"{rocker.name}: {len(rocker.data.polygons)} faces, pivot "
              f"({pivot.x:.4f}, {pivot.z:.4f}, {pivot.y:.4f}) m from the plate origin, Enfusion XYZ")

    material = bpy.data.materials.new(MATERIAL)
    lod1 = bpy.data.objects[f"{STEM}_LOD1"]
    remove_rockers(lod1)
    lods = [game_mesh([PLATE], f"{STEM}_LOD0", material),
            game_mesh([lod1.name], f"{STEM}_LOD1", material)]
    _export_fbx(output / f"{STEM}.fbx", lods)
    for lod in lods:
        print(f"{lod.name}: {len(lod.data.polygons)} faces")


if __name__ == "__main__":
    main()
