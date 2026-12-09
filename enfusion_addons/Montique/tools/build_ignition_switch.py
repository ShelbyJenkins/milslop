"""Build the dash ignition switch FBX for Workbench.

Run headless with Blender 5.2.1:
``blender -b --factory-startup --python build_ignition_switch.py [-- --output-dir DIR]``

The switch is modelled here, with no source blend. A brass bezel 32 mm
across stands 5 mm proud of the dash. Its black face carries raised OFF, I,
II and START marks. The key sits at OFF and reaches 36 mm aft of the bezel.
Its head is 26 mm long, 22 mm tall and 2.5 mm thick. A 5 mm port/starboard
bore through the head takes the ring of Core's key float. The origin is the
lock centre on the dash face, and the key points along -Y (Enfusion -Z).

The bezel and key use the brass of Core's key float fittings, so the switch
adds no texture. The face uses the dash's black and the marks its cream gauge
colour.
"""

from __future__ import annotations

import argparse
import math
from pathlib import Path
import sys

import bmesh
import bpy
from mathutils import Matrix, Vector

TOOLS = Path(__file__).resolve().parent
DEFAULT_OUTPUT = TOOLS.parent / "addon/Assets/Vehicles/Boats/Montique/Ignition"
STEM = "Montique_IgnitionSwitch"
BRASS, BLACK, MARKS = 0, 1, 2
MATERIALS = ["CBM_KeyFloat_Fittings", "Montique_DashMetal", "Montique_DashGauge"]
# The fittings maps are one solid colour, so any UVs inside them will do.
BRASS_UV = Vector((0.5, 0.5))
BRASS_UV_HALF = 0.25
MM = 0.001
SEGMENTS = 32
# Bezel, face and lock cylinder in one revolved profile of (radius, y) in mm.
PROFILE = [
    (16.0, 0.0, BRASS), (16.0, -1.0, BRASS), (15.6, -2.8, BRASS),
    (14.6, -4.2, BRASS), (13.2, -4.9, BRASS), (12.0, -5.0, BRASS),
    (11.0, -4.7, BRASS), (10.6, -4.1, BRASS), (10.6, -3.8, BLACK),
    (7.4, -3.8, BRASS), (7.4, -4.3, BRASS), (6.9, -4.5, BRASS), (0.0, -4.5, None),
]
FACE_Y = -3.8
BLADE = (1.2, 3.5, -4.5, -16.0)  # half thickness, half height, y from, y to
HEAD_HALF_THICKNESS = 1.25
REACH = 41.0  # the key's end, the model's farthest point from the origin
# The bore sits low and aft so the float's top, 10 mm below the ring's top,
# hangs clear of the head.
BORE = (-35.0, -3.5)
BORE_RADIUS = 2.5
# The float's origin is the top of its ring's centreline; the 2 mm wire's top
# hangs 0.3 mm under the top of the bore.
RING_TOP = (0.0, BORE[1] + BORE_RADIUS - 0.3 - 1.0, BORE[0])

sys.path.insert(0, str(TOOLS))
from stage_cabin_production_assets import _export_fbx  # noqa: E402


def clock(angle: float, radius: float) -> tuple[float, float]:
    """(x, z) at a clockwise angle from 12 o'clock as seen from aft."""
    return radius * math.sin(angle), radius * math.cos(angle)


def revolve(bm: bmesh.types.BMesh) -> None:
    rings = []
    for radius, y, _material in PROFILE:
        if radius == 0:
            rings.append([bm.verts.new((0, y * MM, 0))])
            continue
        ring = []
        for index in range(SEGMENTS):
            x, z = clock(2 * math.pi * index / SEGMENTS, radius)
            ring.append(bm.verts.new((x * MM, y * MM, z * MM)))
        rings.append(ring)
    for step, (outer, inner) in enumerate(zip(rings, rings[1:])):
        material = PROFILE[step][2]
        for index in range(SEGMENTS):
            following = (index + 1) % SEGMENTS
            if len(inner) == 1:
                face = bm.faces.new((outer[index], inner[0], outer[following]))
            else:
                face = bm.faces.new((outer[index], inner[index], inner[following], outer[following]))
            face.material_index = material
            face.smooth = material == BRASS


def prism(bm: bmesh.types.BMesh, outline: list[tuple[float, float]], y0: float, y1: float,
          material: int, cap_y0: bool = True) -> None:
    """Extrude an (x, z) outline in mm between y0 and y1, capping the y1 end."""
    near = [bm.verts.new((x * MM, y0 * MM, z * MM)) for x, z in outline]
    far = [bm.verts.new((x * MM, y1 * MM, z * MM)) for x, z in outline]
    faces = [bm.faces.new(far)]
    if cap_y0:
        faces.append(bm.faces.new(near))
    for index in range(len(outline)):
        following = (index + 1) % len(outline)
        faces.append(bm.faces.new((near[index], near[following], far[following], far[index])))
    for face in faces:
        face.material_index = material
    bmesh.ops.recalc_face_normals(bm, faces=faces)
    faces[0].normal_update()
    if not cap_y0 and faces[0].normal.y * (y1 - y0) < 0:
        # recalc cannot orient an open shell; its cap must face away from y0.
        bmesh.ops.reverse_faces(bm, faces=faces)


def mark(bm: bmesh.types.BMesh, angle: float, outline: list[tuple[float, float]]) -> None:
    """A raised cream mark; outline is (tangential, radial) mm from the face centre."""
    radial = Vector(clock(angle, 1))
    tangent = Vector((radial.y, -radial.x))
    points = [tuple(tangent * t + radial * r) for t, r in outline]
    prism(bm, points, FACE_Y, FACE_Y - 0.3, MARKS, cap_y0=False)


def build_marks(bm: bmesh.types.BMesh) -> None:
    dot = [(0.75 * math.cos(a), 9.2 + 0.75 * math.sin(a))
           for a in (2 * math.pi * i / 8 for i in range(8))]
    mark(bm, 0, dot)
    bar = [(-0.3, 8.2), (0.3, 8.2), (0.3, 10.2), (-0.3, 10.2)]
    mark(bm, math.radians(40), bar)
    for offset in (-0.55, 0.55):
        mark(bm, math.radians(80), [(t + offset, r) for t, r in bar])
    mark(bm, math.radians(120), [(-0.8, 8.3), (-0.8, 10.1), (1.8, 9.2)])


def build_keyway(bm: bmesh.types.BMesh) -> None:
    """A dark frame around the blade where it enters the lock cylinder."""
    y = -4.6 * MM
    corners = [(-1.8, -4.4), (1.8, -4.4), (1.8, 4.4), (-1.8, 4.4)]
    inner = [(-1.2, -3.5), (1.2, -3.5), (1.2, 3.5), (-1.2, 3.5)]
    outer_verts = [bm.verts.new((x * MM, y, z * MM)) for x, z in corners]
    inner_verts = [bm.verts.new((x * MM, y, z * MM)) for x, z in inner]
    for index in range(4):
        following = (index + 1) % 4
        face = bm.faces.new((outer_verts[index], outer_verts[following],
                             inner_verts[following], inner_verts[index]))
        face.material_index = BLACK
        face.normal_update()
        if face.normal.y > 0:
            face.normal_flip()


def build_blade(bm: bmesh.types.BMesh) -> None:
    half_x, half_z, y0, y1 = BLADE
    outline = [(-half_x, -half_z), (half_x, -half_z), (half_x, half_z), (-half_x, half_z)]
    prism(bm, outline, y0, y1, BRASS)


def head_outline() -> list[tuple[float, float]]:
    """The head's (y, z) outline in mm: a concave neck off the blade, then an
    oblong with rounded aft corners."""
    quarter = [math.radians(90 * index / 4) for index in range(5)]
    neck = [(-15.0 - 4.0 * math.sin(a), 3.5 + 7.5 * (1 - math.cos(a))) for a in quarter]
    upper_corner = [(-35.0 - 6.0 * math.sin(a), 5.0 + 6.0 * math.cos(a)) for a in quarter]
    lower_corner = [(-41.0 + 6.0 * (1 - math.cos(a)), -5.0 - 6.0 * math.sin(a)) for a in quarter]
    return neck + upper_corner + lower_corner + [(y, -z) for y, z in reversed(neck)]


def build_head(bm: bmesh.types.BMesh) -> None:
    curve = bpy.data.curves.new("IgnitionKeyHead", "CURVE")
    curve.dimensions = "2D"
    curve.fill_mode = "BOTH"
    curve.extrude = HEAD_HALF_THICKNESS * MM
    curve.resolution_u = 1
    hole = [(BORE[0] + BORE_RADIUS * math.cos(a), BORE[1] + BORE_RADIUS * math.sin(a))
            for a in (2 * math.pi * i / 12 for i in range(12))]
    for loop in (head_outline(), hole):
        spline = curve.splines.new("POLY")
        spline.points.add(len(loop) - 1)
        for point, (y, z) in zip(spline.points, loop):
            point.co = (y * MM, z * MM, 0, 1)
        spline.use_cyclic_u = True
    obj = bpy.data.objects.new("IgnitionKeyHead", curve)
    bpy.context.scene.collection.objects.link(obj)
    depsgraph = bpy.context.evaluated_depsgraph_get()
    mesh = bpy.data.meshes.new_from_object(obj.evaluated_get(depsgraph), depsgraph=depsgraph)
    # Curve (X, Y, Z) is model (y, z, x): the head stands vertical, bored along x.
    mesh.transform(Matrix(((0, 0, 1, 0), (1, 0, 0, 0), (0, 1, 0, 0), (0, 0, 0, 1))))
    head = bmesh.new()
    head.from_mesh(mesh)
    bmesh.ops.remove_doubles(head, verts=head.verts, dist=1e-6)
    bmesh.ops.recalc_face_normals(head, faces=head.faces)
    for face in head.faces:
        face.material_index = BRASS
        face.smooth = True
    head.to_mesh(mesh)
    head.free()
    bm.from_mesh(mesh)
    bpy.data.objects.remove(obj)
    bpy.data.curves.remove(curve)
    bpy.data.meshes.remove(mesh)


def map_uvs(mesh: bpy.types.Mesh) -> None:
    """Box-project every face around the centre of the fittings maps."""
    # The curve conversion brings its own UV layer; keep only this one.
    for old in list(mesh.uv_layers):
        mesh.uv_layers.remove(old)
    layer = mesh.uv_layers.new(name="UVMap")
    scale = BRASS_UV_HALF / (REACH * MM)
    for polygon in mesh.polygons:
        axis = max(range(3), key=lambda i: abs(polygon.normal[i]))
        first, second = [i for i in range(3) if i != axis]
        for loop_index in polygon.loop_indices:
            co = mesh.vertices[mesh.loops[loop_index].vertex_index].co
            layer.data[loop_index].uv = BRASS_UV + Vector((co[first], co[second])) * scale


def main() -> None:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output-dir", type=Path, default=DEFAULT_OUTPUT)
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else [])
    output = args.output_dir.resolve()

    bpy.ops.wm.read_factory_settings(use_empty=True)
    bm = bmesh.new()
    revolve(bm)
    build_marks(bm)
    build_keyway(bm)
    build_blade(bm)
    build_head(bm)
    mesh = bpy.data.meshes.new(f"{STEM}_LOD0")
    bm.to_mesh(mesh)
    bm.free()
    for name in MATERIALS:
        mesh.materials.append(bpy.data.materials.new(name))
    mesh.set_sharp_from_angle(angle=math.radians(40))
    map_uvs(mesh)
    obj = bpy.data.objects.new(f"{STEM}_LOD0", mesh)
    bpy.context.scene.collection.objects.link(obj)
    _export_fbx(output / f"{STEM}.fbx", [obj])

    print(f"{obj.name}: {len(mesh.polygons)} faces")
    print("Key float slot offset from the lock centre (Enfusion m):",
          tuple(round(value * MM, 4) for value in RING_TOP))


if __name__ == "__main__":
    main()
