"""Build Montique's separate walk/fire-view, hull-shell and keel collision FBX.

Run in an empty Blender 5.2 scene with ``--background --factory-startup --python``.
The production hull combines the visual FBX with the painted topsides in its
sibling collision FBX. ``--visual-fbx`` also accepts the cabin movement fixture.
The original Arma Geometry supplies the keel.

The vehicle root draws the painted topsides and owns the colliders.
"""

from __future__ import annotations

import argparse
from collections import Counter
from contextlib import contextmanager
from pathlib import Path
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree

PROJECT = Path(__file__).resolve().parents[1] / "addon"
CONVERTED = Path(__file__).resolve().parent / "source-assets/Converted"
ARMA_SOURCE = CONVERTED / "Montique-source.blend"
HULL_FBX = PROJECT / "Assets/Vehicles/Boats/Montique/Montique.fbx"
ASSET = PROJECT / "Assets/Vehicles/Boats/Montique/Montique_Collision"
FBX = ASSET.with_suffix(".fbx")

# Blender coordinates are X across, Y toward the bow, Z up. The source Arma
# Geometry LOD faces the opposite way; its X/Y are rotated 180 degrees below.
KEEL_TOP = 0.45
CABIN_SOLE_Z = 0.643
LOWER_FLOOR_Z = -0.08
CAP_Z = 1.858
APRON_CONNECT_Y = 0.05
# Step-down from the cabin sole into the lower cabin: four rises, aft to forward.
STEP_DOWN_X = (-1.30, 0.18)
STEP_DOWN_EDGES = (0.17, 0.37, 0.57, 0.77)
# Exit flight on the centreline from the lower cabin floor up to the foredeck
# hatch: eight rises.
FLIGHT_X = (-0.42, 0.42)
FLIGHT_EDGES = tuple(round(3.18 + 0.16 * step, 3) for step in range(8))
# Lower cabin floor supports inside the hull: (x0, x1, aft y, forward y).
# Aft of the trimmed dash front (y 1.37) the floor stops at the dash's port face.
LOWER_FLOOR_BOXES = ((-1.18, 0.18, 0.77, 1.37), (-1.10, 1.10, 1.37, 2.15),
                     (-0.93, 0.93, 2.15, 2.75), (-0.76, 0.76, 2.75, 3.35),
                     (-0.56, 0.56, 3.35, 3.95), (-0.41, 0.41, 3.95, 4.312))
# Ballistic materials, in UTM_hull's slot order: wood, the hull's outer skin, and the
# cabin walls' lining, which also stands for the wall where it is the only face.
WOOD_NAME = "Montique_Wood_ADE1A1DE00006802"
SKIN_NAME = "Montique_HullSkin_ADE1A1DE00006800"
WALL_NAME = "Montique_CabinWall_ADE1A1DE00006801"
UTM_HULL_MATERIALS = (WOOD_NAME, SKIN_NAME, WALL_NAME)
CABIN_LINING = {"Montique_Interior", "Montique_CabinCeiling", "Montique_DashMetal"}
KEEL_NAME = "CBM_Keel_ADE1A1DE00000015"
ANCHOR_NAME = "CBM_BoundsAnchor"
ENGINE_NAME = "engine_0B9EB7B9C8DCC6A5"
# Engine hit geometry below the wheelhouse sole hatch (x0, x1, y0, y1, z0, z1),
# bound to the boat's Engine_01 hit zone.
ENGINE_BOX = (-0.45, 0.45, -1.6, -0.1, -0.55, 0.35)
# The aft doorway's visible frame stands 0.884 m wide, between jambs at x 0.211
# and 1.095 under a head at z 2.509, in the wall from y -1.966 to -1.848. The
# character's 0.75 m capsule, upright while the boat rolls, cleared it only to
# about 6 degrees of roll. UTM_hull's jambs stand 12 cm outside the frame's, as
# far as the capsule reaches past the body, so walking clears 1.124 m; the
# UBX_FV_Door* boxes keep fire and view on the frame.
DOOR_FRAME_X = (0.211, 1.095)
DOOR_FRAME_HEAD_Z = 2.509
DOORWAY_X = (0.091, 1.215)
DOORWAY_Y = (-1.966, -1.848)
DOORWAY_Z = (0.637, 2.535)
# The open door leaf's collider faces the doorway with its cabin side, so that
# side is trimmed to this depth in the leaf.
DOOR_LEAF_COLLIDER_INNER_Y = -0.01
# UTM_shell keeps connected pieces of outward-facing hull paint that reach
# below this height: the skin and its keel appendages, not fenders or cleats.
SHELL_REACH_Z = 0.0
# Faces pointing further up than this are decks, not hull skin.
SHELL_MAX_NZ = 0.75
# The name boards are decals a few millimetres proud of the skin.
SHELL_DECAL = "Montique_Clan"
# Exterior finishes split out of the Paint01 and Paint02 atlases select
# collision faces as those atlases do.
PAINT_FINISHES = {
    "Montique_Paint": "Montique_Paint01",
    "Montique_DeckWood": "Montique_Paint01",
    "Montique_AftDeck": "Montique_Paint02",
    "Montique_CabinPaint": "Montique_Paint02",
    "Montique_Extinguisher": "Montique_Paint02",
}
BOUNDS_MIN = (-2.405, -7.076, -0.862)
BOUNDS_MAX = (2.403, 7.124, 1.858)


def append_object(path: Path, name: str) -> bpy.types.Object:
    with bpy.data.libraries.load(str(path), link=False) as (source, target):
        if name not in source.objects:
            raise RuntimeError(f"{name} is absent from {path}")
        target.objects = [name]
    obj = target.objects[0]
    bpy.context.scene.collection.objects.link(obj)
    return obj


def import_staged_hull(path: Path, name: str = "Montique_LOD0") -> bpy.types.Object:
    """Keep the named mesh with its FBX object transform baked in."""
    if not path.is_file():
        raise RuntimeError(f"Staged visual FBX is missing: {path}")
    before = set(bpy.data.objects)
    bpy.ops.import_scene.fbx(filepath=str(path))
    imported = [obj for obj in bpy.data.objects if obj not in before]
    matches = [obj for obj in imported if obj.name == name]
    if len(matches) != 1 or matches[0].type != "MESH":
        raise RuntimeError(f"Expected one mesh {name} in {path}: "
                           f"{[(obj.name, obj.type) for obj in imported]}")
    visual = matches[0]
    transform = visual.matrix_world.copy()
    if abs(transform.determinant()) < 1e-8:
        raise RuntimeError("Staged Montique_LOD0 has a degenerate transform")
    visual.data.transform(transform)
    if transform.determinant() < 0:
        visual.data.flip_normals()
    visual.parent = None
    visual.matrix_world = Matrix.Identity(4)
    visual.data.update()
    for obj in imported:
        if obj is not visual:
            bpy.data.objects.remove(obj, do_unlink=True)
    print("COLLISION_VISUAL_SOURCE", path.name,
          len(visual.data.polygons), "LOD0 faces")
    return visual


def game_material(name: str) -> bpy.types.Material:
    return bpy.data.materials.get(name) or bpy.data.materials.new(name)


def paint_faces(obj: bpy.types.Object) -> set[int]:
    slot = obj.data.materials.find("Montique_Paint")
    return {face.index for face in obj.data.polygons if face.material_index == slot}


def retain_faces(obj: bpy.types.Object, face_ids: set[int], *, keep: bool) -> None:
    bm = bmesh.new()
    bm.from_mesh(obj.data)
    bm.faces.ensure_lookup_table()
    remove = [face for face in bm.faces if (face.index in face_ids) != keep]
    bmesh.ops.delete(bm, geom=remove, context="FACES")
    for vertex in list(bm.verts):
        if not vertex.link_faces:
            bm.verts.remove(vertex)
    bm.to_mesh(obj.data)
    bm.free()
    obj.data.update()


@contextmanager
def preserve_hull_normals(mesh: bpy.types.Mesh):
    # Keep the continuous hull shading across the two render meshes.
    normals = mesh.attributes.new("hull_corner_normal", "FLOAT_VECTOR", "CORNER")
    name = normals.name
    for corner, normal in zip(normals.data, mesh.corner_normals):
        corner.vector = normal.vector
    try:
        yield
    finally:
        normals = mesh.attributes[name]
        mesh.normals_split_custom_set([corner.vector for corner in normals.data])
        mesh.attributes.remove(normals)


def join_paint(target: bpy.types.Object, source: bpy.types.Object, faces: set[int]) -> None:
    with preserve_hull_normals(source.data):
        retain_faces(source, faces, keep=True)
    material = source.data.materials["Montique_Paint"]
    source.data.materials.clear()
    source.data.materials.append(material)
    for layer in list(source.data.uv_layers)[1:]:
        source.data.uv_layers.remove(layer)
    source.data.uv_layers[0].name = target.data.uv_layers[0].name
    bpy.ops.object.select_all(action="DESELECT")
    target.select_set(True)
    source.select_set(True)
    bpy.context.view_layer.objects.active = target
    bpy.ops.object.join()


def restore_painted_shell(visual: bpy.types.Object, root_fbx: Path) -> None:
    root = import_staged_hull(root_fbx, "Montique_Collision_LOD0")
    faces = paint_faces(root)
    if not faces:
        raise ValueError(f"Missing Montique_Paint in {root_fbx}")
    join_paint(visual, root, faces)
    # make_shell follows connected faces. Restore the seam split across the two FBXs.
    with preserve_hull_normals(visual.data):
        bm = bmesh.new()
        bm.from_mesh(visual.data)
        slot = visual.data.materials.find("Montique_Paint")
        hull = {v for face in bm.faces if face.material_index != slot for v in face.verts}
        seam = {v for v in bm.verts if v not in hull and v.is_boundary}
        pairs = bmesh.ops.find_doubles(bm, verts=list(hull | seam), keep_verts=list(hull), dist=1e-5)
        bmesh.ops.weld_verts(bm, targetmap=pairs["targetmap"])
        bm.to_mesh(visual.data)
        bm.free()
        visual.data.update()


def _in_stairs(x: float, y: float, z: float) -> bool:
    """Inside the step-down or exit-flight footprint, where a synthetic strip walks."""
    return ((STEP_DOWN_X[0] - 0.02 < x < STEP_DOWN_X[1] + 0.02 and
             STEP_DOWN_EDGES[0] - 0.02 < y < STEP_DOWN_EDGES[-1] + 0.02 and
             z < CABIN_SOLE_Z + 0.02) or
            (FLIGHT_X[0] - 0.02 < x < FLIGHT_X[1] + 0.02 and
             FLIGHT_EDGES[0] - 0.02 < y < FLIGHT_EDGES[-1] + 0.03 and
             z < CAP_Z + 0.01))


def collision_faces(hull: bpy.types.Object) -> dict[int, str]:
    """Keep broad physical surfaces; do not collide with glass or detail."""
    selected: dict[int, str] = {}
    mesh = hull.data
    movement_fixture = bool(hull.get("montique_companionway_opening_source_only"))
    tailored_chair = bool(hull.get("montique_source_helm_chair_finish"))
    for poly in mesh.polygons:
        material = mesh.materials[poly.material_index].name
        material = PAINT_FINISHES.get(material, material)
        x, y, z = poly.center
        nz = poly.normal.z
        wood = False
        metal = False
        stairs = movement_fixture and _in_stairs(x, y, z)
        heights = [mesh.vertices[v].co.z for v in poly.vertices]
        # The connected walking strips in make_trimesh() carry both stairs.
        # The visible treads and their metal nosings would add duplicate step
        # lips that catch a character capsule before its feet reach them.
        # The lower cabin floor runs under the flight and stays.
        if (stairs and material in {"Montique_DashMetal", "Montique_CabinFloor"}
                and max(heights) > LOWER_FLOOR_Z + 0.01):
            continue
        if material == "Montique_Interior":
            # The liner was gridded around every side and forward aperture,
            # and around the open aft doorway. In particular, no glass face
            # enters the fire/view mesh. On the stairs, drop the visible
            # risers but keep the stringer sides, the flight's soffit and the
            # forward bulkhead behind it.
            metal = not (stairs and abs(poly.normal.x) < 0.5 and poly.normal.z > -0.5
                         and max(heights) - min(heights) < 0.25)
        elif material == "Montique_CabinFloor":
            wood = True
        elif material == "Montique_CabinCeiling":
            metal = True  # Cabin ceiling and the lower cabin under the foredeck.
        elif material == "Montique_SeatVinyl" and poly.area > 0.005:
            # All three couch passengers occupy the new soft cushions and
            # lean against the backs. Keep the older captain-chair collision,
            # but do not turn couch upholstery into a hard body collider.
            # V9 moves the entire couch 0.292 m aft, from a minimum Y near
            # -1.55 m to -1.842 m. Keep the same roughly 5 cm selection guard
            # around the relocated assembly so its aft cushion/back faces do
            # not re-enter UTM_hull as torso-height collision.
            soft_couch = (
                movement_fixture and x < -0.38 and -1.90 < y < 0.10 and
                0.90 < z < 1.60
            )
            wood = not soft_couch
        elif material == "Montique_DashWood" and poly.area > 0.005:
            wood = True  # Settee locker, dash shell, and chart ledge.
        elif material == "Montique_DashMetal" and (
            (0.5 < x < 1.4 and -0.9 < y < 0.15 and 0.6 < z < 1.5) or
            (tailored_chair and 0.60 < x < 1.30 and -0.65 < y < -0.30
             and 1.5 <= z < 2.2)
        ):
            # The tailored source chair's rear shell is remapped to DashMetal
            # for the movement FBX. Keep it physical along with the pedestal,
            # without admitting other decorative metal into the walk mesh.
            metal = True
        elif y < -1.85 and 0.4 < z < 0.9 and nz > 0.75 and poly.area > 0.005:
            wood = True  # Open aft work deck.
        elif (material == "Montique_Paint01" and y < -1.85 and 1.1 < z < 1.3
              and nz > 0.9 and poly.area > 0.01):
            wood = True  # Raised side and stern decks around the aft work deck.
        elif (material == "Montique_Paint01" and z > 2.8 and -1.58 < y < 0.64
              and abs(x) < 1.44 and (abs(x) > 1.24 or y > 0.25)):
            wood = True  # The plank screen's walls on the cabin roof.
        elif y > 1.4 and 1.05 < z < 2.25 and nz > 0.6 and poly.area > 0.01:
            wood = True  # Foredeck, including the raised central hatch cover.
        elif -1.95 < y < 1.05 and 2.68 < z < 2.82 and nz > 0.9 and poly.area > 0.01:
            metal = True  # Cabin roof / upper platform base.
        elif (
            (material == "Montique_Paint01" or
             (material == "Montique_Paint02" and -2.10 < y < 2.32))
            and z < 1.55 and abs(nz) < 0.72 and poly.area > 0.003
            and (abs(x) > 1.55 or y < -5.5 or y > 4.0)
        ):
            # Collision follows the outside shell, not its cosmetic paint
            # fallback. V9 cabin PBR correctly maps to Paint02 inside this
            # measured cabin span while the older hull remains Paint01.
            metal = True  # Outside hull and bulwark, clear of cabin openings.
        elif (
            material == "Montique_Paint02" and y < -2.2
            and 0.4 < z < 1.7 and abs(nz) < 0.75
            and abs(x) > 1.1 and poly.area > 0.02
        ):
            metal = True  # Aft cockpit side walls; cabin doorway is forward.
        elif (material == "Montique_Paint02" and -6.30 < y < -6.17
              and 0.55 < z < 1.45 and abs(x) < 1.3):
            metal = True  # Low wall between the aft work deck and the stern deck.
        if wood or metal:
            selected[poly.index] = (WOOD_NAME if wood else
                                    WALL_NAME if material in CABIN_LINING else SKIN_NAME)
    counts = Counter(selected.values())
    print("UTM_SOURCE_FACES", len(selected), dict(counts))
    assert counts[WOOD_NAME] > 100 and counts[SKIN_NAME] > 300 and counts[WALL_NAME] > 300
    return selected


def _clip_x(polygon: list[tuple], x: float, below: bool) -> list[tuple]:
    """The part of a polygon on one side of the plane at x."""
    kept = []
    for index, point in enumerate(polygon):
        previous = polygon[index - 1]
        inside = point[0] <= x if below else point[0] >= x
        previous_inside = previous[0] <= x if below else previous[0] >= x
        if inside != previous_inside:
            t = (x - previous[0]) / (point[0] - previous[0])
            kept.append(tuple(a + t * (b - a) for a, b in zip(previous, point)))
        if inside:
            kept.append(tuple(point))
    return kept


def open_doorway(points: list[tuple], faces: list[tuple],
                 materials: list[int]) -> tuple[list[tuple], list[int]]:
    """Cut UTM_hull's doorway back to DOORWAY_X and line the cut.

    Within the wall's thickness and the opening's height, every face but a
    floor keeps only its parts outside DOORWAY_X, which drops the lining's
    jambs, head and door stops and cuts the wall faces back. New jambs at
    DOORWAY_X and a head at the lining's height close the cut. New corners are
    appended to points."""
    (x0, x1), (y0, y1), (z0, z1) = DOORWAY_X, DOORWAY_Y, DOORWAY_Z
    tolerance = 1e-3

    def in_wall(point: tuple) -> bool:
        return (y0 - tolerance <= point[1] <= y1 + tolerance
                and z0 - tolerance <= point[2] <= z1 + tolerance)

    def add(polygon: list[tuple], indices: dict[tuple, int], material: int) -> None:
        for point in polygon:
            if point not in indices:
                indices[point] = len(points)
                points.append(point)
        for b, c in zip(polygon[1:], polygon[2:]):
            if (Vector(b) - Vector(polygon[0])).cross(Vector(c) - Vector(polygon[0])).length > 1e-6:
                new_faces.append((indices[polygon[0]], indices[b], indices[c]))
                new_materials.append(material)

    new_faces, new_materials = [], []
    cut = 0
    for face, material in zip(faces, materials):
        corners = [tuple(points[index]) for index in face]
        normal = (Vector(corners[1]) - Vector(corners[0])).cross(
            Vector(corners[2]) - Vector(corners[0]))
        xs = [corner[0] for corner in corners]
        if (not all(in_wall(corner) for corner in corners) or normal.normalized().z > 0.5
                or max(xs) <= x0 + tolerance or min(xs) >= x1 - tolerance):
            new_faces.append(face)
            new_materials.append(material)
            continue
        cut += 1
        indices = dict(zip(corners, face))
        add(_clip_x(corners, x0, True), indices, material)
        add(_clip_x(corners, x1, False), indices, material)
    lining = UTM_HULL_MATERIALS.index(WALL_NAME)
    for quad in (((x0, y0, z0), (x0, y1, z0), (x0, y1, z1), (x0, y0, z1)),
                 ((x1, y0, z0), (x1, y0, z1), (x1, y1, z1), (x1, y1, z0)),
                 ((x0, y0, z1), (x0, y1, z1), (x1, y1, z1), (x1, y0, z1))):
        add(list(quad), {}, lining)
    print("UTM_hull doorway: cut", cut, "faces back to x", DOORWAY_X,
          "walk width", round(x1 - x0, 3), "m")
    assert cut >= 8, cut
    return new_faces, new_materials


def make_doorway_fire_view() -> list[bpy.types.Object]:
    """Fire and view geometry on the doorway frame that UTM_hull's walk cut leaves."""
    (x0, x1), (y0, y1), (z0, z1) = DOORWAY_X, DOORWAY_Y, DOORWAY_Z
    return [
        make_box("UBX_FV_DoorLatchJamb", (x0, DOOR_FRAME_X[0], y0, y1, z0, z1),
                 WALL_NAME, "FireView"),
        make_box("UBX_FV_DoorHingeJamb", (DOOR_FRAME_X[1], x1, y0, y1, z0, z1),
                 WALL_NAME, "FireView"),
        make_box("UBX_FV_DoorHead", (x0, x1, y0, y1, DOOR_FRAME_HEAD_Z, z1),
                 WALL_NAME, "FireView"),
    ]


def trim_door_leaf_collider(collider: bpy.types.Object) -> None:
    """Trim the door leaf's box collider, in the leaf's frame, to DOOR_LEAF_COLLIDER_INNER_Y."""
    mesh = collider.data
    for vertex in mesh.vertices:
        vertex.co.y = min(vertex.co.y, DOOR_LEAF_COLLIDER_INNER_Y)
    mesh.update()
    ys = sorted({round(vertex.co.y, 4) for vertex in mesh.vertices})
    assert len(mesh.vertices) == 8 and len(ys) == 2 and ys[1] - ys[0] > 0.02, ys
    print(collider.name, "trimmed to y", ys)


def make_trimesh(hull: bpy.types.Object) -> bpy.types.Object:
    selected = collision_faces(hull)
    source = hull.data
    source.calc_loop_triangles()
    used_vertices = sorted({v for tri in source.loop_triangles
                            if tri.polygon_index in selected for v in tri.vertices})
    remap = {old: new for new, old in enumerate(used_vertices)}
    faces = []
    materials = []
    for tri in source.loop_triangles:
        material = selected.get(tri.polygon_index)
        if material is None:
            continue
        faces.append(tuple(remap[v] for v in tri.vertices))
        materials.append(UTM_HULL_MATERIALS.index(material))
    # The source aft work deck stops about 5 cm behind the cabin floor. Bridge
    # that narrow open threshold with a short, walkable rise so a character's
    # foot trace cannot fall between the two otherwise aligned surfaces.
    # This stays below the open doorway and does not close any window or door.
    bridge_first = len(used_vertices)
    bridge = ((0.15, -1.89, 0.605), (1.15, -1.89, 0.605),
              (1.15, -1.80, 0.643), (0.15, -1.80, 0.643))
    faces.extend(((bridge_first, bridge_first + 1, bridge_first + 2),
                  (bridge_first, bridge_first + 2, bridge_first + 3)))
    materials.extend((0, 0))
    stair_vertices = []
    if hull.get("montique_companionway_opening_source_only"):
        # One connected walking strip per stair: the step-down from the cabin
        # sole to the lower cabin floor, and the exit flight from that floor
        # up to the foredeck hatch. Each overlaps the floor it joins.
        first = len(used_vertices) + len(bridge)
        vertex_by_point = {}

        def stair_vertex(x: float, y: float, z: float) -> int:
            point = (x, y, z)
            if point not in vertex_by_point:
                vertex_by_point[point] = first + len(stair_vertices)
                stair_vertices.append(point)
            return vertex_by_point[point]

        def strip(profile: list[tuple[float, float]], xs: tuple[float, ...]) -> None:
            for (y0, z0), (y1, z1) in zip(profile, profile[1:]):
                for x0, x1 in zip(xs, xs[1:]):
                    a = stair_vertex(x0, y0, z0)
                    b = stair_vertex(x1, y0, z0)
                    c = stair_vertex(x1, y1, z1)
                    d = stair_vertex(x0, y1, z1)
                    faces.extend(((a, b, c), (a, c, d)))
                    materials.extend((0, 0))

        step = (CABIN_SOLE_Z - LOWER_FLOOR_Z) / len(STEP_DOWN_EDGES)
        profile = [(APRON_CONNECT_Y, CABIN_SOLE_Z)]
        for index, edge in enumerate(STEP_DOWN_EDGES):
            top = CABIN_SOLE_Z - step * index
            profile += [(edge, top), (edge, top - step)]
        profile.append((STEP_DOWN_EDGES[-1] + 0.20, LOWER_FLOOR_Z))
        strip(profile, STEP_DOWN_X)
        rise = (CAP_Z - LOWER_FLOOR_Z) / len(FLIGHT_EDGES)
        profile = [(FLIGHT_EDGES[0] - 0.15, LOWER_FLOOR_Z)]
        for index, edge in enumerate(FLIGHT_EDGES):
            low = LOWER_FLOOR_Z + rise * index
            profile += [(edge, low), (edge, low + rise)]
        profile.append((FLIGHT_EDGES[-1] + 0.15, CAP_Z))
        strip(profile, FLIGHT_X)
    chair_vertices = []
    if hull.get("montique_helm_chair_cushion_detail_revision") == 1:
        # The visible cushion is intentionally finely tessellated, so its
        # polygons fall below collision_faces()' broad-surface threshold.
        # Keep collision coarse while matching the exact reviewed contact plane.
        first = len(used_vertices) + len(bridge) + len(stair_vertices)
        chair_vertices = [
            (0.69, -0.33, 1.570),
            (1.21, -0.33, 1.570),
            (1.21, 0.13, 1.570),
            (0.69, 0.13, 1.570),
        ]
        faces.extend(((first, first + 1, first + 2),
                      (first, first + 2, first + 3)))
        materials.extend((0, 0))
    points = ([source.vertices[i].co[:] for i in used_vertices] +
              list(bridge) + stair_vertices + chair_vertices)
    faces, materials = open_doorway(points, faces, materials)
    mesh = bpy.data.meshes.new("UTM_hull")
    mesh.from_pydata(points, [], faces)
    for name in UTM_HULL_MATERIALS:
        mesh.materials.append(game_material(name))
    for poly, index in zip(mesh.polygons, materials):
        poly.material_index = index
    assert not mesh.validate(verbose=False)
    mesh.update()
    obj = bpy.data.objects.new("UTM_hull", mesh)
    bpy.context.scene.collection.objects.link(obj)
    obj["usage"] = "BuildingFireView"
    obj["montique_helm_chair_contact_proxy"] = bool(chair_vertices)
    print("UTM_hull", len(mesh.vertices), "vertices", len(mesh.polygons), "triangles")
    return obj


def _faces_outward(bvh: BVHTree, poly: bpy.types.MeshPolygon) -> bool:
    """A ray leaves the face outward, level or downward without meeting the model."""
    normal = poly.normal
    start = poly.center + normal * 0.003
    for direction in (normal, Vector((normal.x, normal.y, 0.0)),
                      Vector((normal.x, normal.y, min(normal.z, 0.0) - 0.5))):
        if (direction.length > 0.2 and
                bvh.ray_cast(start, direction.normalized(), 30.0)[0] is None):
            return True
    return False


def make_shell(hull: bpy.types.Object) -> bpy.types.Object:
    """Build UTM_shell, the outside hull skin, as fire geometry only.

    UTM_hull leaves out the hull bottom. The hull water effects find the hull's
    edge at the waterline with a FireGeometry trace, and the CBM tools measure
    the hull from one collider, so both need the whole outside skin. The shell
    keeps the Paint01/Paint02 faces that are not decks and that face outward,
    in connected pieces that reach below SHELL_REACH_Z: the skin up to the
    bulwark top, the keel bar, the stern post and the shaft deadwood.
    """
    source = hull.data
    names = [source.materials[poly.material_index].name for poly in source.polygons]
    names = [PAINT_FINISHES.get(name, name) for name in names]
    bvh = BVHTree.FromPolygons(
        [vertex.co for vertex in source.vertices],
        [tuple(poly.vertices) for poly, name in zip(source.polygons, names)
         if name != SHELL_DECAL])
    outward = {poly.index for poly, name in zip(source.polygons, names)
               if name in {"Montique_Paint01", "Montique_Paint02"}
               and poly.normal.z <= SHELL_MAX_NZ and _faces_outward(bvh, poly)}
    faces_at: dict[int, list[int]] = {}
    for index in sorted(outward):
        for vertex in source.polygons[index].vertices:
            faces_at.setdefault(vertex, []).append(index)
    selected: set[int] = set()
    unseen = set(outward)
    while unseen:
        start = min(unseen)
        unseen.remove(start)
        piece = [start]
        pending = [start]
        while pending:
            for vertex in source.polygons[pending.pop()].vertices:
                for other in faces_at[vertex]:
                    if other in unseen:
                        unseen.remove(other)
                        piece.append(other)
                        pending.append(other)
        if min(source.vertices[v].co.z for index in piece
               for v in source.polygons[index].vertices) < SHELL_REACH_Z:
            selected.update(piece)
    source.calc_loop_triangles()
    triangles = [tuple(tri.vertices) for tri in source.loop_triangles
                 if tri.polygon_index in selected]
    used = sorted({v for tri in triangles for v in tri})
    remap = {old: new for new, old in enumerate(used)}
    mesh = bpy.data.meshes.new("UTM_shell")
    mesh.from_pydata([source.vertices[i].co[:] for i in used], [],
                     [tuple(remap[v] for v in tri) for tri in triangles])
    mesh.materials.append(game_material(SKIN_NAME))
    assert not mesh.validate(verbose=False)
    mesh.update()
    obj = bpy.data.objects.new("UTM_shell", mesh)
    bpy.context.scene.collection.objects.link(obj)
    obj["usage"] = "FireGeo"
    coords = [vertex.co for vertex in mesh.vertices]
    print("UTM_shell", len(selected), "source faces", len(mesh.vertices), "vertices",
          len(mesh.polygons), "triangles",
          "Z", round(min(v.z for v in coords), 3), round(max(v.z for v in coords), 3))
    # The compiled trimesh stores 16-bit vertex and triangle counts.
    assert len(mesh.vertices) < 65536 and len(mesh.polygons) < 65536
    assert min(v.z for v in coords) <= BOUNDS_MIN[2] + 0.01
    return obj


def source_hull_components(geometry: bpy.types.Object) -> list[list[Vector]]:
    mesh = geometry.data
    neighbours: dict[int, set[int]] = {i: set() for i in range(len(mesh.vertices))}
    for edge in mesh.edges:
        a, b = edge.vertices
        neighbours[a].add(b)
        neighbours[b].add(a)
    unseen = set(neighbours)
    components: list[list[Vector]] = []
    while unseen:
        start = unseen.pop()
        members = {start}
        pending = [start]
        while pending:
            current = pending.pop()
            for other in neighbours[current] & unseen:
                unseen.remove(other)
                members.add(other)
                pending.append(other)
        if len(members) < 12 or min(mesh.vertices[i].co.z for i in members) > -0.8:
            continue
        points = [Vector((-mesh.vertices[i].co.x, -mesh.vertices[i].co.y,
                          mesh.vertices[i].co.z)) for i in members]
        # Clip the original coarse Arma hull to below the cabin floor. Every
        # crossing edge contributes a top-plane point to the closed convex
        # result; this avoids the original solid cabin/blocking deck volumes.
        for edge in mesh.edges:
            a, b = edge.vertices
            if a not in members or b not in members:
                continue
            pa = Vector((-mesh.vertices[a].co.x, -mesh.vertices[a].co.y,
                         mesh.vertices[a].co.z))
            pb = Vector((-mesh.vertices[b].co.x, -mesh.vertices[b].co.y,
                         mesh.vertices[b].co.z))
            if (pa.z < KEEL_TOP) != (pb.z < KEEL_TOP):
                t = (KEEL_TOP - pa.z) / (pb.z - pa.z)
                points.append(pa.lerp(pb, t))
        points = [point for point in points if point.z <= KEEL_TOP + 1e-5]
        components.append(points)
    components.sort(key=lambda points: sum(point.y for point in points) / len(points))
    assert len(components) == 3, f"Expected three Arma hull segments, got {len(components)}"
    return components


def make_convex(name: str, points: list[Vector]) -> bpy.types.Object:
    bm = bmesh.new()
    for point in points:
        bm.verts.new(point)
    bm.verts.ensure_lookup_table()
    bmesh.ops.remove_doubles(bm, verts=list(bm.verts), dist=0.001)
    bmesh.ops.convex_hull(bm, input=list(bm.verts), use_existing_faces=False)
    for vert in list(bm.verts):
        if not vert.link_faces:
            bm.verts.remove(vert)
    bmesh.ops.recalc_face_normals(bm, faces=list(bm.faces))
    assert bm.faces and all(len(edge.link_faces) == 2 for edge in bm.edges), name
    assert bm.calc_volume(signed=True) > 0, name
    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()
    mesh.materials.append(game_material(KEEL_NAME))
    mesh.update()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    obj["usage"] = "VehicleSimple"
    coords = [vert.co for vert in mesh.vertices]
    print(name, len(coords), "vertices", len(mesh.polygons), "faces",
          "Y", round(min(v.y for v in coords), 3), round(max(v.y for v in coords), 3),
          "Z", round(min(v.z for v in coords), 3), round(max(v.z for v in coords), 3))
    assert max(v.z for v in coords) <= KEEL_TOP + 1e-4
    return obj


def make_box(name: str, bounds: tuple[float, ...], material: str,
             usage: str) -> bpy.types.Object:
    x0, x1, y0, y1, z0, z1 = bounds
    vertices = ((x0, y0, z0), (x1, y0, z0), (x1, y1, z0), (x0, y1, z0),
                (x0, y0, z1), (x1, y0, z1), (x1, y1, z1), (x0, y1, z1))
    faces = ((0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4),
             (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7))
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(vertices, [], faces)
    mesh.materials.append(game_material(material))
    assert not mesh.validate(verbose=False)
    mesh.update()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    obj["usage"] = usage
    print(name, "bounds", (x0, x1, y0, y1, z0, z1), "usage", usage)
    return obj


def make_stair_support_box(name: str, bounds: tuple[float, ...]) -> bpy.types.Object:
    """Build a closed convex physical landing under a visible walking surface."""
    obj = make_box(name, bounds, WOOD_NAME, "VehicleComplex")
    obj["montique_movement_fixture_only"] = True
    return obj


def make_engine_collider() -> bpy.types.Object:
    return make_box("UBX_FG_Engine_01", ENGINE_BOX, ENGINE_NAME, "FireGeo")


def make_stair_supports() -> list[bpy.types.Object]:
    """Give a moving boat convex support at each visible walking height.

    UTM_hull is the connected fire/view walking strip. These closed boxes
    supply dynamic-vehicle contact without replacing the short rises with an
    invisible slope. Every box stays inside the hull.
    """
    supports = []
    step = (CABIN_SOLE_Z - LOWER_FLOOR_Z) / len(STEP_DOWN_EDGES)
    for index, (start, end) in enumerate(zip(STEP_DOWN_EDGES, STEP_DOWN_EDGES[1:]), start=1):
        top = CABIN_SOLE_Z - step * index
        supports.append(make_stair_support_box(
            f"UBX_step_down_{index:02d}",
            (*STEP_DOWN_X, start, end, max(-0.05, top - 0.35), top)))
    for index, (x0, x1, start, end) in enumerate(LOWER_FLOOR_BOXES, start=1):
        supports.append(make_stair_support_box(
            f"UBX_lower_floor_{index:02d}",
            (x0, x1, start, end, LOWER_FLOOR_Z - 0.04, LOWER_FLOOR_Z)))
    rise = (CAP_Z - LOWER_FLOOR_Z) / len(FLIGHT_EDGES)
    for index, (start, end) in enumerate(zip(FLIGHT_EDGES, FLIGHT_EDGES[1:]), start=1):
        top = LOWER_FLOOR_Z + rise * index
        supports.append(make_stair_support_box(
            f"UBX_flight_{index:02d}",
            (*FLIGHT_X, start, end, max(LOWER_FLOOR_Z, top - 0.35), top)))
    return supports


def make_bounds_anchor() -> bpy.types.Object:
    vertices = []
    faces = []
    d = 0.001
    for x in (BOUNDS_MIN[0], BOUNDS_MAX[0]):
        for y in (BOUNDS_MIN[1], BOUNDS_MAX[1]):
            for z in (BOUNDS_MIN[2], BOUNDS_MAX[2]):
                first = len(vertices)
                dx = d if x < 0 else -d
                dz = d if z < 0 else -d
                vertices.extend(((x, y, z), (x + dx, y, z), (x, y, z + dz)))
                faces.append((first, first + 1, first + 2))
    mesh = bpy.data.meshes.new("Montique_Collision_LOD0")
    mesh.from_pydata(vertices, [], faces)
    mesh.materials.append(game_material(ANCHOR_NAME))
    mesh.uv_layers.new(name="UVMap")
    mesh.update()
    obj = bpy.data.objects.new("Montique_Collision_LOD0", mesh)
    bpy.context.scene.collection.objects.link(obj)
    return obj


def collision_objects(visual: bpy.types.Object) -> list[bpy.types.Object]:
    geometry = append_object(ARMA_SOURCE, "Geometry")
    utm = make_trimesh(visual)
    keels = [make_convex(f"UCX_keel_{name}", points)
             for name, points in zip(("aft", "mid", "bow"), source_hull_components(geometry))]
    stair_supports = (make_stair_supports()
                      if visual.get("montique_companionway_opening_source_only") else [])
    engine = make_engine_collider()
    anchor = make_bounds_anchor()
    shell = make_shell(visual)
    if faces := paint_faces(visual):
        join_paint(anchor, visual, faces)
    else:
        bpy.data.objects.remove(visual, do_unlink=True)
    bpy.data.objects.remove(geometry, do_unlink=True)
    return [anchor, utm, *keels, *stair_supports, engine, *make_doorway_fire_view(), shell]


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--visual-fbx", type=Path, default=HULL_FBX)
    parser.add_argument("--output-fbx", type=Path, default=FBX)
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:]
                             if "--" in sys.argv else [])
    visual_fbx = args.visual_fbx.resolve()
    output_fbx = args.output_fbx.resolve()
    assert not bpy.data.filepath, "Start from a fresh unsaved Blender scene"
    bpy.ops.wm.read_factory_settings(use_empty=True)
    visual = import_staged_hull(visual_fbx)
    if visual.get("montique_production_stage_version"):
        sys.path.insert(0, str(Path(__file__).resolve().parent))
        from stage_cabin_production_assets import exclude_visual_only_collision_faces
        if not paint_faces(visual):
            restore_painted_shell(visual, visual_fbx.with_name(FBX.name))
        exclude_visual_only_collision_faces(visual)
    objects = collision_objects(visual)
    bpy.ops.object.select_all(action="DESELECT")
    for obj in objects:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = objects[0]
    output_fbx.parent.mkdir(parents=True, exist_ok=True)
    bpy.ops.export_scene.fbx(filepath=str(output_fbx), use_selection=True,
                             object_types={"MESH"}, path_mode="STRIP",
                             add_leaf_bones=False, use_custom_props=True)
    print("Saved", output_fbx)


if __name__ == "__main__":
    main()
