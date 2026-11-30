"""Import Montique's editable Arma 2 P3D into an original Blender scene.

Run with Blender in the background:

    blender --background --factory-startup --python import_source_p3d.py -- \
        SOURCE.p3d ARMA_TOOLBOX_DIRECTORY OUTPUT_DIRECTORY

The toolbox is loaded from the supplied directory for this process only. The
output is an original Blender scene with every imported LOD; the closest
visual LOD is named Montique. Converted PNGs in the output's Textures
directory are packed into the Blender scene for preview. Materials need a
separate conversion from Arma's RVMAT files for Reforger.
"""

from __future__ import annotations

import argparse
from pathlib import Path
import sys

import bmesh
import bpy


MARKER_FACES = (4206, 9565, 11164, 11165, 11166, 11167, 11168, 11169, 11170)


def remove_marker_faces(obj: bpy.types.Object) -> None:
    """Remove nine non-surface triangles that protrude from this source LOD."""
    if len(obj.data.polygons) != 11171:
        raise RuntimeError("Montique source changed; recheck the marker-face selection")
    mesh = obj.data
    bm = bmesh.new()
    bm.from_mesh(mesh)
    bm.faces.ensure_lookup_table()
    bmesh.ops.delete(
        bm, geom=[bm.faces[index] for index in MARKER_FACES], context="FACES"
    )
    bm.to_mesh(mesh)
    bm.free()
    mesh.update()


def apply_preview_textures(texture_dir: Path) -> None:
    for material in bpy.data.materials:
        texture_name = material.name.split(" :: ", 1)[0]
        if not texture_name or texture_name == ".":
            continue
        if texture_name.lower() in {"antiwater_ca.tga", "bis_klan.tga"}:
            material.use_nodes = True
            nodes = material.node_tree.nodes
            nodes.clear()
            output = nodes.new("ShaderNodeOutputMaterial")
            transparent = nodes.new("ShaderNodeBsdfTransparent")
            material.node_tree.links.new(transparent.outputs["BSDF"], output.inputs["Surface"])
            continue
        texture_path = texture_dir / Path(texture_name).with_suffix(".png").name
        if not texture_path.is_file():
            continue
        material.use_nodes = True
        nodes = material.node_tree.nodes
        nodes.clear()
        output = nodes.new("ShaderNodeOutputMaterial")
        shader = nodes.new("ShaderNodeBsdfPrincipled")
        shader.inputs["Roughness"].default_value = 0.75
        image_node = nodes.new("ShaderNodeTexImage")
        image_node.image = bpy.data.images.load(str(texture_path), check_existing=True)
        image_node.image.pack()
        links = material.node_tree.links
        links.new(image_node.outputs["Color"], shader.inputs["Base Color"])
        links.new(image_node.outputs["Alpha"], shader.inputs["Alpha"])
        links.new(shader.outputs["BSDF"], output.inputs["Surface"])


def arguments() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("p3d", type=Path)
    parser.add_argument("toolbox", type=Path)
    parser.add_argument("output", type=Path)
    return parser.parse_args(sys.argv[sys.argv.index("--") + 1 :])


def main() -> None:
    args = arguments()
    source = args.p3d.resolve(strict=True)
    toolbox = args.toolbox.resolve(strict=True)
    output = args.output.resolve()
    output.mkdir(parents=True, exist_ok=True)
    sys.path.insert(0, str(toolbox))

    import ArmaToolbox
    from ArmaToolbox import ArmaTools, MDLImporter

    ArmaToolbox.register()
    # The toolbox's final collection-visibility toggle assumes an interactive
    # viewport and fails in background Blender after all LODs have loaded.
    ArmaTools.allButOneCollection = lambda _context: None
    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.delete(use_global=False)
    result = MDLImporter.importMDL(bpy.context, str(source), False)
    if result != 0:
        raise RuntimeError(f"Arma Toolbox could not import {source}: code {result}")

    meshes = [obj for obj in bpy.data.objects if obj.type == "MESH"]
    if not meshes:
        raise RuntimeError("The source P3D contains no mesh LODs")
    visuals = [
        obj for obj in meshes
        if obj.armaObjProps.lod == "-1.0" and obj.data.polygons
    ]
    if not visuals:
        raise RuntimeError("The source P3D contains no visual resolution LOD")
    visual = min(visuals, key=lambda obj: obj.armaObjProps.lodDistance)
    apply_preview_textures(output / "Textures")

    visual.name = "Montique"
    blend = output / "Montique-source.blend"
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=str(blend))
    print(f"Visual LOD: {visual.name} ({len(visual.data.polygons)} faces)")
    print(f"Saved {blend}")


if __name__ == "__main__":
    main()
