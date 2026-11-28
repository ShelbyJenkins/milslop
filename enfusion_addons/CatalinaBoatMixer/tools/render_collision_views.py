"""Headless Blender: render the collision scene build_collision_scene.py saves, for review.

    blender --background <scene.blend> --python render_collision_views.py -- <Boat> <out_dir> [--waterline name=y ...] [--bow-azimuth degrees]

<Boat> names the boat's config, tools/boats/<Boat>.json. The waterline views, waterline_<name>.png,
show the hull collider in grey with the sea at each waterline, seen from low off the starboard bow
--bow-azimuth degrees from the bow, 36 unless given, to hold against a photograph of the real
vessel. The sea lies at real_ship.model.keel_y plus each end of real_ship.draught_m, and
--waterline adds a height, such as the equilibrium a trials report measured.

The keel views, keel_<view>.png, show the keel colliders in red on the grey hull collider, the
other colliders and the bounds anchors removed: the side, and the keel colliders alone, from port,
both orthographic over the whole length; the bow and the stern from below; and an orthographic view
from ahead across the keel. Cameras and the sea are placed from the bounds anchors, so every
rebuild renders at the same angles. Enfusion (x, y up, z forward) maps to Blender (x, z, y).
"""
import bpy
import json
import math
import sys
from pathlib import Path
from mathutils import Vector

ARGS = sys.argv[sys.argv.index('--') + 1:]
BOAT = json.loads((Path(__file__).resolve().parent / "boats" / f"{ARGS[0]}.json").read_text(encoding="utf-8"))
OUT = Path(ARGS[1])
BOW_AZIMUTH = float(ARGS[ARGS.index('--bow-azimuth') + 1]) if '--bow-azimuth' in ARGS else 36.0

COLLISION = BOAT["collision"]
REAL = BOAT["real_ship"]
DRAUGHTS = REAL["draught_m"]["value"] if isinstance(REAL["draught_m"]["value"], list) else [REAL["draught_m"]["value"]]
WATERLINES = {f"draught_{draught:g}": REAL["model"]["keel_y"] + draught for draught in DRAUGHTS}
for i, arg in enumerate(ARGS):
    if arg == '--waterline':
        name, _, height = ARGS[i + 1].partition('=')
        WATERLINES[name] = float(height)

HULL = bpy.data.objects[COLLISION["collider_names"][COLLISION["hull_collider"]]]
ANCHORS = bpy.data.objects[f"{COLLISION['model']}_LOD0"]
# Enfusion extents from the anchors: x across, y up, z along.
X_MIN, X_MAX = min(v.co.x for v in ANCHORS.data.vertices), max(v.co.x for v in ANCHORS.data.vertices)
Z_MIN, Z_MAX = min(v.co.y for v in ANCHORS.data.vertices), max(v.co.y for v in ANCHORS.data.vertices)
Y_MIN, Y_MAX = min(v.co.z for v in ANCHORS.data.vertices), max(v.co.z for v in ANCHORS.data.vertices)
LENGTH = Z_MAX - Z_MIN
MID_Z = (Z_MIN + Z_MAX) / 2

scene = bpy.context.scene
scene.render.engine = 'BLENDER_WORKBENCH'
scene.display.shading.light = 'STUDIO'
scene.display.shading.color_type = 'MATERIAL'
scene.display.shading.show_shadows = False
scene.world = scene.world or bpy.data.worlds.new("sky")


def material(name, rgba):
    m = bpy.data.materials.new(name)
    m.diffuse_color = rgba
    return m


def paint(obj, mat):
    obj.data.materials.clear()
    obj.data.materials.append(mat)
    for poly in obj.data.polygons:
        poly.material_index = 0


keels = [obj for obj in bpy.data.objects if obj.name.startswith(("UCX_", "UCS_keel_", "UBX_keel_"))]
for obj in list(bpy.data.objects):
    if obj != HULL and obj not in keels:
        bpy.data.objects.remove(obj, do_unlink=True)
paint(HULL, material("hull", (0.62, 0.64, 0.66, 1)))
red = material("keel", (0.9, 0.15, 0.1, 1))
for obj in keels:
    paint(obj, red)

bpy.ops.mesh.primitive_plane_add(size=10 * LENGTH, location=(0, MID_Z, 0))
sea = bpy.context.active_object
sea.data.materials.append(material("sea", (0.08, 0.22, 0.35, 1)))

camera_data = bpy.data.cameras.new("camera")
camera_data.clip_end = 20 * LENGTH
camera = bpy.data.objects.new("camera", camera_data)
scene.collection.objects.link(camera)
scene.camera = camera


def shot(name, location, target, lens=None, ortho=None, hull=True):
    """Renders from a Blender-frame location toward a target, in perspective through a lens of
    lens mm or orthographic over ortho metres."""
    HULL.hide_render = not hull
    camera.location = Vector(location)
    camera.rotation_euler = (Vector(target) - camera.location).to_track_quat('-Z', 'Y').to_euler()
    camera_data.type = 'ORTHO' if ortho else 'PERSP'
    if ortho:
        camera_data.ortho_scale = ortho
    else:
        camera_data.lens = lens
    scene.render.filepath = str(OUT / f"{name}.png")
    bpy.ops.render.render(write_still=True)
    print("RENDERED", scene.render.filepath)


scene.render.resolution_x, scene.render.resolution_y = 1600, 1000
scene.display.shading.show_cavity = True
scene.world.color = (0.55, 0.7, 0.9)
for obj in keels:
    obj.hide_render = True
distance, azimuth = 1.25 * LENGTH, math.radians(BOW_AZIMUTH)
for name, height in WATERLINES.items():
    sea.location.z = height
    shot(f"waterline_{name}", (distance * math.sin(azimuth), MID_Z + distance * math.cos(azimuth), height + 0.02 * LENGTH),
         (0, MID_Z, height + 0.25 * (Y_MAX - height)), lens=45)

scene.render.resolution_x, scene.render.resolution_y = 2000, 700
scene.display.shading.show_cavity = False
scene.world.color = (0.8, 0.85, 0.9)
sea.hide_render = True
for obj in keels:
    obj.hide_render = False
side = ((X_MIN - LENGTH, MID_Z, (Y_MIN + Y_MAX) / 2), (0, MID_Z, (Y_MIN + Y_MAX) / 2))
shot("keel_side", *side, ortho=1.1 * LENGTH)
shot("keel_side_keel_only", *side, ortho=1.1 * LENGTH, hull=False)
below, aim = Y_MIN - 0.07 * LENGTH, Y_MIN + 0.013 * LENGTH
shot("keel_bow_below", (-0.26 * LENGTH, Z_MAX - 0.015 * LENGTH, below), (0, Z_MAX - 0.17 * LENGTH, aim), lens=35)
shot("keel_stern_below", (-0.26 * LENGTH, Z_MIN - 0.06 * LENGTH, below), (0, Z_MIN + 0.157 * LENGTH, aim), lens=35)
keel_middle = (Y_MIN + (COLLISION["shell"]["top_y"] if "shell" in COLLISION else COLLISION["keel_top_y"])) / 2
shot("keel_front_section", (0, Z_MAX + LENGTH, keel_middle), (0, MID_Z, keel_middle), ortho=1.25 * (X_MAX - X_MIN))
