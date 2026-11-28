"""Render the Game Master image of every prefab Montique lists and set it on the prefab.

    blender --background --factory-startup --python build_gm_previews.py -- --port <Workbench Net API port>

Run with this add-on open in Workbench whenever a colourway is added or its
paint changes. Each prefab Configs/Editor/PlaceableEntities/Montique.conf lists
gets UI/Textures/EditorPreviews/Vehicles/Boats/Montique/<prefab>.tga: the
canonical model as its scene shows it, with the topsides in the prefab's paint.
"""

from __future__ import annotations

from pathlib import Path
import re
import sys

import bpy
import numpy as np
from mathutils import Vector


TOOLS = Path(__file__).resolve().parent
PROJECT = TOOLS.parent
sys.path.insert(0, str(TOOLS))
from build_collision import BOUNDS_MAX, BOUNDS_MIN  # noqa: E402
from generate_exterior_textures import SOURCE  # noqa: E402

LISTING = PROJECT / "Configs/Editor/PlaceableEntities/Montique.conf"
PREVIEWS = "UI/Textures/EditorPreviews/Vehicles/Boats/Montique"
# The game draws neither the clan signs nor the masthead flare.
UNDRAWN = ("Montique_Clan", "Montique_Flare")
# The topsides take the boat's paint: the white band between the sheer and boot
# stripes of Paint01's hull-side and transom pieces, which fill the atlas above
# SIDE_V and the TRANSOM_UV rectangle (u0, v0, u1, v1).
SIDE_V = 0.75
TRANSOM_UV = (0.48, 0.53, 0.73, 0.64)
LUMINANCE = np.array((0.2126, 0.7152, 0.0722))
# Faces pointing further up than this are decks.
PAINT_MAX_NZ = 0.75


def listed_prefabs() -> list[Path]:
    return [PROJECT / path for path in re.findall(r'"\{[0-9A-F]{16}\}(Prefabs/[^"]+\.et)"',
                                                   LISTING.read_text(encoding="utf-8"))]


def paint_colour(prefab: Path) -> list[float]:
    """The paint the prefab sets, or the nearest Montique prefab it inherits."""
    text = prefab.read_text(encoding="utf-8")
    if match := re.search(r"m_PaintColor ([\d.]+) ([\d.]+) ([\d.]+)", text):
        return [float(value) for value in match.groups()]
    parent = re.match(r'\w+ : "\{[0-9A-F]{16}\}(Prefabs/Vehicles/Boats/Montique/[^"]+)"', text)
    return paint_colour(PROJECT / parent.group(1))


def runs(flags: np.ndarray) -> list[tuple[int, int]]:
    """Start and exclusive end of each run of set flags."""
    edges = np.flatnonzero(np.diff(np.concatenate(([0], flags, [0])).astype(np.int8)))
    return list(zip(edges[::2], edges[1::2]))


def topside_rows(red: np.ndarray, white: np.ndarray, dark: np.ndarray,
                 empty: np.ndarray) -> tuple[int, int] | None:
    """The topside rows of one column of a piece, top first: the first mostly
    white gap under the sheer stripe, ending at the boot stripe or the piece's edge."""
    stripes = [run for run in runs(red) if run[1] - run[0] >= 3]
    for (_, start), (end, _) in zip(stripes, stripes[1:] + [(len(red), 0)]):
        edge = next((first for first, last in runs(empty[start:end]) if last - first >= 4), None)
        if edge is not None:
            end = start + edge
        while end > start and dark[end - 1]:
            end -= 1
        while start < end and dark[start]:
            start += 1
        if end - start >= 3 and white[start:end].mean() >= 0.2:
            return start, end
        if end - start > 6:
            # Only a speck splitting the sheer stripe is passed over.
            return None
    return None


def paint_layers(paint01: np.ndarray) -> tuple[np.ndarray, np.ndarray]:
    """The topsides' coverage of the Paint01 atlas and their shading under the paint."""
    srgb = paint01[:, :, :3].astype(np.float64)
    linear = np.where(srgb <= 0.04045, srgb / 12.92, ((srgb + 0.055) / 1.055) ** 2.4)
    height, width = srgb.shape[:2]
    luma = srgb @ LUMINANCE
    red = ((srgb[:, :, 0] > 0.12) & (srgb[:, :, 1] < 0.35 * srgb[:, :, 0])
           & (srgb[:, :, 2] < 0.35 * srgb[:, :, 0]))
    white = (luma > 0.4) & (srgb.max(2) - srgb.min(2) < 0.3 * srgb.max(2))
    pieces = np.zeros((height, width), bool)
    pieces[int(SIDE_V * height):] = True
    u0, v0, u1, v1 = TRANSOM_UV
    pieces[int(v0 * height):int(v1 * height), int(u0 * width):int(u1 * width)] = True
    # Scan each piece's columns from the top; pixel rows run up the image.
    red, white, dark, empty, pieces = (array[::-1] for array in (red, white, luma < 0.25, luma < 0.04, pieces))
    topside = np.zeros((height, width), bool)
    for x in range(width):
        for start, end in runs(pieces[:, x]):
            rows = topside_rows(red[start:end, x], white[start:end, x], dark[start:end, x], empty[start:end, x])
            if rows:
                topside[start + rows[0]:start + rows[1], x] = True
    # A seam or drip across a stripe hides that column's stripe; the band runs on either side.
    columns = np.arange(width)
    before = np.maximum.accumulate(np.where(topside, columns, -1), axis=1)
    after = np.minimum.accumulate(np.where(topside, columns, width)[:, ::-1], axis=1)[:, ::-1]
    topside |= (before >= 0) & (after < width) & (after - before <= 32)
    # Take in the anti-aliased texels at the pieces' edges, up to the stripes.
    grow = pieces & ~red & ~empty
    for _ in range(2):
        near = topside.copy()
        near[1:] |= topside[:-1]
        near[:-1] |= topside[1:]
        near[:, 1:] |= topside[:, :-1]
        near[:, :-1] |= topside[:, 1:]
        topside |= near & grow
    topside = topside[::-1]

    luminance = linear @ LUMINANCE
    reference = np.percentile(luminance[topside], 90)
    shade = np.clip(luminance / reference, 0.0, 1.0)
    # Off the topsides the shade only reaches the mask's filtered edge.
    shade[~topside] = np.median(shade[topside])
    return topside, shade


def paint_face_ids(obj: bpy.types.Object) -> set[int]:
    """The Paint01 faces on the hull-side and transom pieces within the
    collision model's bounds, which the game paints, in model coordinates."""
    mesh = obj.data
    uv = mesh.uv_layers[0].data
    u0, v0, u1, v1 = TRANSOM_UV
    faces = set()
    for poly in mesh.polygons:
        if (mesh.materials[poly.material_index].name != "Montique_Paint01"
                or poly.normal.z > PAINT_MAX_NZ):
            continue
        u = (sum(uv[loop].uv.x for loop in poly.loop_indices) / poly.loop_total) % 1.0
        v = sum(uv[loop].uv.y for loop in poly.loop_indices) / poly.loop_total
        if not (v >= SIDE_V or (u0 <= u <= u1 and v0 <= v <= v1)):
            continue
        if all(BOUNDS_MIN[axis] - 1e-4 <= mesh.vertices[vertex].co[axis] <= BOUNDS_MAX[axis] + 1e-4
               for vertex in poly.vertices for axis in range(3)):
            faces.add(poly.index)
    return faces


def paint_material(hull: bpy.types.Object) -> bpy.types.ShaderNodeRGB:
    """Paint01 with the topsides in the returned colour node, as Montique_Paint.emat draws them."""
    material = bpy.data.materials["Montique_Paint01"].copy()
    nodes, links = material.node_tree.nodes, material.node_tree.links
    shader = next(node for node in nodes if node.type == 'BSDF_PRINCIPLED')
    atlas = next(node for node in nodes if node.type == 'TEX_IMAGE')
    width, height = atlas.image.size
    topside, shade = paint_layers(np.array(atlas.image.pixels[:], np.float32).reshape(height, width, 4))
    layers = []
    for name, values in (("Topside", topside.astype(np.float32)), ("Shade", shade.astype(np.float32))):
        image = bpy.data.images.new(name, width, height, float_buffer=True)
        image.colorspace_settings.name = "Non-Color"
        image.pixels.foreach_set(np.dstack((values, values, values, np.ones_like(values))).ravel())
        layers.append(nodes.new("ShaderNodeTexImage"))
        layers[-1].image = image
    paint = nodes.new("ShaderNodeRGB")
    shaded = nodes.new("ShaderNodeMix")
    shaded.data_type, shaded.blend_type = 'RGBA', 'MULTIPLY'
    shaded.inputs["Factor"].default_value = 1
    links.new(layers[1].outputs["Color"], shaded.inputs[6])
    links.new(paint.outputs[0], shaded.inputs[7])
    painted = nodes.new("ShaderNodeMix")
    painted.data_type = 'RGBA'
    links.new(layers[0].outputs["Color"], painted.inputs["Factor"])
    links.new(atlas.outputs["Color"], painted.inputs[6])
    links.new(shaded.outputs[2], painted.inputs[7])
    links.new(painted.outputs[2], shader.inputs["Base Color"])

    hull.data.materials.append(material)
    faces = paint_face_ids(hull)
    for face in faces:
        hull.data.polygons[face].material_index = len(hull.data.materials) - 1
    print(f"PAINT {len(faces)} faces")
    return paint


def stage(objects: list[bpy.types.Object]) -> None:
    scene = bpy.context.scene
    scene.render.engine = 'BLENDER_EEVEE'
    scene.eevee.taa_render_samples = 64
    scene.render.film_transparent = True
    scene.render.resolution_x, scene.render.resolution_y = 800, 600
    scene.render.resolution_percentage = 100
    scene.render.image_settings.file_format = 'TARGA'
    scene.render.image_settings.color_mode = 'RGBA'
    scene.view_settings.view_transform = 'Standard'
    scene.view_settings.look = 'None'
    scene.view_settings.exposure = 0
    scene.view_settings.gamma = 1
    scene.world = bpy.data.worlds.new("Preview")
    scene.world.use_nodes = True
    background = next(node for node in scene.world.node_tree.nodes if node.type == 'BACKGROUND')
    background.inputs["Color"].default_value = (0.8, 0.82, 0.85, 1)
    sun = bpy.data.objects.new("Sun", bpy.data.lights.new("Sun", 'SUN'))
    sun.data.energy = 3
    sun.rotation_euler = Vector((-0.6, 0.8, 1.2)).to_track_quat('Z', 'Y').to_euler()
    scene.collection.objects.link(sun)
    # From the port bow and above, as vanilla's vehicle cards.
    camera = bpy.data.objects.new("Camera", bpy.data.cameras.new("Camera"))
    camera.data.lens = 70
    view = Vector((-1.0, 1.25, 0.6)).normalized()
    camera.rotation_euler = (-view).to_track_quat('-Z', 'Y').to_euler()
    scene.collection.objects.link(camera)
    scene.camera = camera
    depsgraph = bpy.context.evaluated_depsgraph_get()
    points = []
    for obj in objects:
        evaluated = obj.evaluated_get(depsgraph)
        points += [coordinate for vertex in evaluated.to_mesh().vertices
                   for coordinate in evaluated.matrix_world @ vertex.co]
        evaluated.to_mesh_clear()
    camera.location = camera.camera_fit_coords(depsgraph, points)[0]
    camera.data.lens *= 0.94


def set_image(prefab: Path, image: str) -> None:
    """Put the image in the prefab's Game Master info, after its name."""
    text = prefab.read_bytes().decode("utf-8")
    newline = "\r\n" if "\r\n" in text else "\n"
    start = text.index("m_UIInfo SCR_EditableVehicleUIInfo")
    end = text.index(f"{newline}   }}", start) + len(newline)
    lines = [line for line in text[start:end].split(newline) if not line.startswith('    m_Image "')]
    name = next(index for index, line in enumerate(lines) if line.startswith('    Name "'))
    lines.insert(name + 1, f'    m_Image "{image}"')
    prefab.write_bytes((text[:start] + newline.join(lines) + text[end:]).encode("utf-8"))


def register(port: int, renders: list[tuple[Path, Path]]) -> None:
    import workbench_api

    for prefab, tga in renders:
        # Registers a new image and rebuilds the texture of every image, new or not.
        result = workbench_api.call("ExportTextureResource",
                                    {"sourcePath": str(tga), "destinationPath": str(tga)}, port=port)
        if result.get("ErrorCode") != "Ok" or result.get("status") != 0:
            raise RuntimeError(f"{tga.name}: {result}")
        meta = tga.with_suffix(".edds.meta").read_text(encoding="utf-8")
        guid = re.search(r'Name "(\{[0-9A-F]{16}\})', meta).group(1)
        set_image(prefab, f"{guid}{PREVIEWS}/{tga.stem}.edds")
        print(f"PREVIEW {prefab.name} {guid}")


def main() -> None:
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    bpy.ops.wm.open_mainfile(filepath=str(SOURCE))
    scene = bpy.context.scene
    for obj in scene.objects:
        obj.hide_render = not obj.visible_get() or obj.type == 'LIGHT'
    for name in UNDRAWN:
        nodes = bpy.data.materials[name].node_tree.nodes
        nodes.clear()
        nodes.new("ShaderNodeOutputMaterial")
        bpy.data.materials[name].node_tree.links.new(
            nodes.new("ShaderNodeBsdfTransparent").outputs[0], nodes["Material Output"].inputs["Surface"])
    paint = paint_material(bpy.data.objects["Montique_LOD0"])
    stage([obj for obj in scene.objects if obj.type == 'MESH' and not obj.hide_render])
    out = PROJECT / PREVIEWS
    out.mkdir(parents=True, exist_ok=True)
    renders = []
    for prefab in listed_prefabs():
        paint.outputs[0].default_value = (*paint_colour(prefab), 1)
        tga = out / f"{prefab.stem}.tga"
        scene.render.filepath = str(tga)
        bpy.ops.render.render(write_still=True)
        renders.append((prefab, tga))
    if "--port" in args:
        register(int(args[args.index("--port") + 1]), renders)


if __name__ == "__main__":
    main()
