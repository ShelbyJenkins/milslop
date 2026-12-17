"""Build a boat's keel lines and boxes in its collision FBX: the capsules and boxes that carry it on the ground.

Run in Blender: blender --background --python update_keel_colliders.py -- <boat-config> <collision.fbx>

collision.keel_lines are capsules of a radius from one point to another, each cut into equal pieces no
longer than collision.keel_piece_length: the engine tests a grounded collider against every triangle
under its bounding box, and a long capsule lying across the world's axes has a far larger box than its
pieces. A piece's rounded far end lies inside the next piece, where ground that sinks into the keel on
a hard bump catches on it and jolts the boat, so a line's lift raises each piece's far end clear of the
next piece's underside: write a lifted line from aft to fore.

The engine reports a capsule's ground contacts out to about its own radius beyond its surface and keeps
four per capsule, so a fat capsule on uneven ground loses the contact that carries it to ground that is
merely near: the boat sinks in and is pushed out again. A line with an "arc" is therefore built thin. The
arc is the part of the line's surface the hull shows, in degrees around its axis from straight down,
positive to starboard; capsules of collision.keel_part_radius no longer than collision.keel_part_length
lie along it no more than 45 degrees apart, their outer sides on that surface.

collision.keel_boxes are boxes by centre and size. Coordinates are boat-local Workbench metres.
Every piece takes collision.keel_preset and collision.keel_material, and together they replace the lines
and boxes of an earlier run. collision.boxes are boxes by name, centre, size, preset and material,
built as UBX_box_<name> in place of an earlier run's. Reimport the FBX in Workbench to rebuild its XOB
before running the boat.

A body pushed past a single-skinned side of the hull collider is held on its far side. Each of
collision.side_blocks is the convex hull of what the hull collider encloses within its x, y and z ranges:
the Boolean solver counts the space the hull's faces face away from as inside, so decks, whose walls
face in, stay out. A bottom or top given as two heights runs straight from the aft end's to the fore end's, and a
block with a split [along z, along y] is cut into that many equal parts, so that each hugs a curved hull.
They take collision.side_preset, and the hull's faces within their ranges, but for those facing up,
move to <hull>_side, which only shots and sight meet, so vehicles and characters meet the blocks there.
"""
import json
import math
import re
import sys
from pathlib import Path

import bmesh
import bpy
from mathutils import Vector

KEEL_COLLIDER = r"U(BX|CS)_keel_\w+"
SIDE_COLLIDER = r"UCX_side_\w+"
BOX_COLLIDER = r"UBX_box_\w+"
OWNED = f"{KEEL_COLLIDER}|{SIDE_COLLIDER}|{BOX_COLLIDER}"
SIDE_SKIN_PRESET = "FireView"
# Corner indices of a block's region's faces; a corner's index is 1 for its high x, 2 for its high z, 4 for its top.
REGION_FACES = ((0, 2, 6, 4), (1, 5, 7, 3), (0, 4, 5, 1), (2, 3, 7, 6), (0, 1, 3, 2), (4, 6, 7, 5))
# Workbench welds collider vertices closer than WELD and rejects a collider with a face thinner than about SLIVER.
WELD = 0.1
SLIVER = 0.01
CAPSULE_SEGMENTS = 8
CAPSULE_RINGS = 2
ARC_STEP = 45


def to_blender(point):
    """Enfusion (x, y up, z forward) to Blender (x, y forward, z up)."""
    return Vector((point[0], point[2], point[1]))


def capsule_mesh(name, half_length, radius):
    """A capsule about the origin whose cylinder runs half_length each way along z. Workbench reads a
    capsule's size from its mesh's bounds along the object's own axes, so the mesh stays upright with
    vertices at those bounds and the object's rotation lays it along its line."""
    latitudes = [ring * math.pi / 2 / CAPSULE_RINGS for ring in range(CAPSULE_RINGS)]
    rings = [(-half_length - radius * math.sin(a), radius * math.cos(a)) for a in reversed(latitudes)]
    rings += [(half_length + radius * math.sin(a), radius * math.cos(a)) for a in latitudes]
    verts = [(0, 0, -half_length - radius)]
    for z, ring_radius in rings:
        for step in range(CAPSULE_SEGMENTS):
            turn = step * 2 * math.pi / CAPSULE_SEGMENTS
            verts.append((ring_radius * math.cos(turn), ring_radius * math.sin(turn), z))
    verts.append((0, 0, half_length + radius))
    last = len(verts) - 1
    faces = []
    for step in range(CAPSULE_SEGMENTS):
        following = (step + 1) % CAPSULE_SEGMENTS
        faces.append((0, 1 + following, 1 + step))
        for ring in range(len(rings) - 1):
            low, high = 1 + ring * CAPSULE_SEGMENTS, 1 + (ring + 1) * CAPSULE_SEGMENTS
            faces.append((low + step, low + following, high + following, high + step))
        faces.append((last - CAPSULE_SEGMENTS + step, last - CAPSULE_SEGMENTS + following, last))
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(verts, [], faces)
    mesh.update()
    return mesh


def piece_parts(collision, line, name, start, span):
    """The capsules that stand for one piece of a line: (name, start, span, radius) each."""
    if "arc" not in line:
        return [(name, start, span, line["radius"])]
    radius = collision["keel_part_radius"]
    first, last = line["arc"]
    assert first < last and radius < line["radius"], f"{name}: an arc runs from its lower angle to its higher, on a line fatter than keel_part_radius"
    rows = math.ceil((last - first) / ARC_STEP)
    count = math.ceil(span.length / collision["keel_part_length"])
    parts = []
    for row in range(rows + 1):
        angle = math.radians(first + (last - first) * row / rows)
        out = Vector((math.sin(angle), 0, -math.cos(angle))) * (line["radius"] - radius)
        for part in range(count):
            parts.append((f"{name}_{part + 1}{chr(ord('a') + row)}", start + span * (part / count) + out, span / count, radius))
    return parts


def box_mesh(name, size):
    mesh = bpy.data.meshes.new(name)
    box = bmesh.new()
    bmesh.ops.create_cube(box, size=1)
    bmesh.ops.scale(box, vec=to_blender(size), verts=box.verts)
    box.to_mesh(mesh)
    box.free()
    return mesh


def regions(blocks):
    """(name, corners in Blender coordinates) of each side block's region, or of each part of a split one."""
    for block in blocks:
        (x0, x1), (z0, z1) = block["x"], block["z"]
        (bottom_aft, bottom_fore), (top_aft, top_fore) = (end if isinstance(end, list) else (end, end) for end in block["y"])
        along, up = block.get("split", (1, 1))
        for i in range(along):
            ends = (z0 + (z1 - z0) * i / along, z0 + (z1 - z0) * (i + 1) / along)
            for j in range(up):
                corners = []
                for index in range(8):
                    z = ends[index >> 1 & 1]
                    bottom, top = (aft + (fore - aft) * (z - z0) / (z1 - z0) for aft, fore in ((bottom_aft, bottom_fore), (top_aft, top_fore)))
                    corners.append(to_blender(((x0, x1)[index & 1], bottom + (top - bottom) * (j + (index >> 2)) / up, z)))
                yield (block["name"] if along * up == 1 else f"{block['name']}_{i + 1}{chr(97 + j)}"), corners


def planes(corners):
    """(point, outward normal) of each face of a region."""
    centre = sum(corners, Vector()) / 8
    out = []
    for a, b, c, _ in REGION_FACES:
        normal = (corners[b] - corners[a]).cross(corners[c] - corners[a]).normalized()
        out.append((corners[a], normal if normal.dot(centre - corners[a]) < 0 else -normal))
    return out


def side_block_mesh(hull, name, corners):
    cutter = bpy.data.objects.new("region", bpy.data.meshes.new("region"))
    region_bm = bmesh.new()
    for corner in corners:
        region_bm.verts.new(corner)
    region_bm.verts.ensure_lookup_table()
    for face in REGION_FACES:
        region_bm.faces.new([region_bm.verts[i] for i in face])
    bmesh.ops.recalc_face_normals(region_bm, faces=region_bm.faces)
    region_bm.to_mesh(cutter.data)
    region_bm.free()
    enclosed = bpy.data.objects.new("enclosed", hull.data)
    for obj in (cutter, enclosed):
        bpy.context.scene.collection.objects.link(obj)
    boolean = enclosed.modifiers.new("region", "BOOLEAN")
    boolean.operation, boolean.solver, boolean.object, boolean.use_hole_tolerant = "INTERSECT", "EXACT", cutter, True
    evaluated = enclosed.evaluated_get(bpy.context.evaluated_depsgraph_get())
    points = [v.co.copy() for v in evaluated.to_mesh().vertices]
    evaluated.to_mesh_clear()
    box = cutter.data
    bpy.data.objects.remove(enclosed)
    bpy.data.objects.remove(cutter)
    bpy.data.meshes.remove(box)
    welded = bmesh.new()
    for point in points:
        welded.verts.new(point)
    bmesh.ops.remove_doubles(welded, verts=welded.verts, dist=WELD)
    points = [v.co.copy() for v in welded.verts]
    welded.free()
    while True:
        hull_bm = bmesh.new()
        for point in points:
            hull_bm.verts.new(point)
        result = bmesh.ops.convex_hull(hull_bm, input=hull_bm.verts)
        bmesh.ops.delete(hull_bm, geom=list(set(result["geom_interior"] + result["geom_unused"])), context="VERTS")
        bmesh.ops.triangulate(hull_bm, faces=hull_bm.faces)
        # Workbench finds a convex with a sliver face open, so the point that makes each sliver goes, which
        # only shrinks the hull.
        sliver = next((f for f in hull_bm.faces if 2 * f.calc_area() < SLIVER * max(e.calc_length() for e in f.edges)), None)
        if sliver is None:
            break
        corner = max(sliver.loops, key=lambda loop: loop.calc_angle()).vert.co.copy()
        points = [point for point in points if (point - corner).length > 1e-6]
        hull_bm.free()
    bmesh.ops.recalc_face_normals(hull_bm, faces=hull_bm.faces)
    mesh = bpy.data.meshes.new(name)
    hull_bm.to_mesh(mesh)
    hull_bm.free()
    return mesh


def split_skin(hull, corner_sets):
    """Moves the hull's faces within the regions of corner_sets, cut along them, but for those facing up, to
    <hull>_side."""
    faces = [planes(corners) for corners in corner_sets]
    bm = bmesh.new()
    bm.from_mesh(hull.data)
    for corners, region in zip(corner_sets, faces):
        low = Vector([min(c[i] for c in corners) for i in range(3)])
        high = Vector([max(c[i] for c in corners) for i in range(3)])
        for point, normal in region:
            near = [f for f in bm.faces if all(min(v.co[i] for v in f.verts) <= high[i] and max(v.co[i] for v in f.verts) >= low[i] for i in range(3))]
            bmesh.ops.bisect_plane(bm, geom=near + list({e for f in near for e in f.edges}) + list({v for f in near for v in f.verts}),
                                   dist=1e-4, plane_co=point, plane_no=normal)
    bmesh.ops.dissolve_degenerate(bm, dist=1e-3, edges=bm.edges)
    # Workbench rejects a trimesh with a degenerate face, and such a face holds nothing.
    bmesh.ops.triangulate(bm, faces=bm.faces)
    bmesh.ops.delete(bm, geom=[f for f in bm.faces if f.calc_area() < 1e-5], context="FACES")
    bm.normal_update()
    moved = [f for f in bm.faces if f.normal.z <= 0.7 and any(all((f.calc_center_median() - point).dot(normal) <= 1e-4 for point, normal in region) for region in faces)]
    bm.faces.index_update()
    indices = {f.index for f in moved}
    skin = bm.copy()
    bmesh.ops.delete(skin, geom=[f for f in skin.faces if f.index not in indices], context="FACES")
    bmesh.ops.delete(bm, geom=moved, context="FACES")
    mesh = hull.data.copy()
    mesh.name = f"{hull.name}_side"
    skin.to_mesh(mesh)
    bm.to_mesh(hull.data)
    obj = bpy.data.objects.new(mesh.name, mesh)
    obj["usage"] = SIDE_SKIN_PRESET
    bpy.context.scene.collection.objects.link(obj)
    return len(mesh.polygons)


def main():
    config_path, fbx_path = sys.argv[sys.argv.index("--") + 1:]
    collision = json.loads(Path(config_path).read_text(encoding="utf-8"))["collision"]
    source = Path(fbx_path).resolve(strict=True)

    bpy.ops.object.select_all(action="SELECT")
    bpy.ops.object.delete(use_global=False)
    bpy.ops.import_scene.fbx(filepath=str(source))
    for obj in [obj for obj in bpy.data.objects if re.fullmatch(OWNED, obj.name)]:
        bpy.data.objects.remove(obj, do_unlink=True)
    hull = bpy.data.objects[collision["collider_names"][collision["hull_collider"]]]
    skin = bpy.data.objects.get(f"{hull.name}_side")
    if skin:
        # An earlier run's side skin goes back into the hull before it is cut again.
        for obj in bpy.data.objects:
            obj.select_set(obj in (hull, skin))
        bpy.context.view_layer.objects.active = hull
        bpy.ops.object.join()

    def add(name, mesh, centre, preset, resource=collision["keel_material"]):
        assert re.fullmatch(OWNED, name), f"{name} is not a keel, side or box collider name"
        material_name = f"{Path(resource).stem}_{resource[1:17]}"
        mesh.materials.append(bpy.data.materials.get(material_name) or bpy.data.materials.new(material_name))
        obj = bpy.data.objects.new(name, mesh)
        obj.location = centre
        obj["usage"] = preset
        bpy.context.scene.collection.objects.link(obj)
        return obj

    pieces = 0
    for line in collision["keel_lines"]:
        start, end = to_blender(line["from"]), to_blender(line["to"])
        count = math.ceil((end - start).length / collision["keel_piece_length"])
        step = (end - start) / count
        for piece in range(count):
            lifted = step + Vector((0, 0, line.get("lift", 0)))
            for name, origin, span, radius in piece_parts(collision, line, f"UCS_keel_{line['name']}_{piece + 1}", start + step * piece, lifted):
                capsule = add(name, capsule_mesh(name, span.length / 2, radius), origin + span / 2, collision["keel_preset"])
                capsule.rotation_mode = 'QUATERNION'
                capsule.rotation_quaternion = span.to_track_quat('Z', 'Y')
                pieces += 1
    boxes = collision.get("keel_boxes", [])
    for box in boxes:
        name = f"UBX_keel_{box['name']}"
        add(name, box_mesh(name, box["size"]), to_blender(box["centre"]), collision["keel_preset"])
    for box in collision.get("boxes", []):
        name = f"UBX_box_{box['name']}"
        add(name, box_mesh(name, box["size"]), to_blender(box["centre"]), box["preset"], box["material"])
    corner_sets = []
    for name, corners in regions(collision.get("side_blocks", [])):
        mesh = side_block_mesh(hull, f"UCX_side_{name}", corners)
        if len(mesh.polygons) < 4:
            print(f"CBM_KEEL_COLLIDERS side block {name} encloses nothing")
            continue
        add(f"UCX_side_{name}", mesh, Vector(), collision["side_preset"])
        corner_sets.append(corners)
    skin_faces = split_skin(hull, corner_sets) if corner_sets else 0

    for obj in bpy.data.objects:
        obj.select_set(obj.type in {"MESH", "EMPTY", "ARMATURE"})
    bpy.ops.export_scene.fbx(
        filepath=str(source), use_selection=True,
        object_types={"MESH", "EMPTY", "ARMATURE"}, use_custom_props=True,
        add_leaf_bones=False, bake_anim=False, check_existing=False,
    )

    # Workbench keeps a collider's entry, with its preset and material, until the entry is removed.
    meta = source.with_suffix(".xob.meta")
    entry = rf"    GeometryParam (?:{OWNED}|{hull.name}_side) \{{.*?\n    \}}\n"
    meta.write_text(re.sub(entry, "", meta.read_text(encoding="utf-8"), flags=re.S), encoding="utf-8")
    print(f"CBM_KEEL_COLLIDERS lines={len(collision['keel_lines'])} capsules={pieces} boxes={len(boxes)} side_blocks={len(corner_sets)} side_skin_faces={skin_faces} fbx={source}")


if __name__ == "__main__":
    main()
