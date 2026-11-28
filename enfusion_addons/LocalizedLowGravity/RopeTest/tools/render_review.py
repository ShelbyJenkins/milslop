"""Render review sheets for the mooring hardware.

    blender --background --python render_review.py -- <blenddir> <outdir> [asset ...]

Six framed views per asset plus a scale lineup, because triangle counts and
bounding boxes hide exactly the defects that matter: a filled eye, a horn that
does not mirror, an origin sitting inside the metal.

The red marker in every view is the entity origin, which is the rope exit and
therefore the prefab root.
"""

import bpy
import math
import os
import sys

from mathutils import Vector

RES = 620
CLAY = (0.60, 0.61, 0.63, 1.0)
ACCENT = (0.90, 0.16, 0.16, 1.0)
COLLIDER = (0.20, 0.62, 0.95, 1.0)
HOST = (0.36, 0.30, 0.26, 1.0)

VIEWS = {                     # elevation from +Z, azimuth around it
    "front": (90.0, 0.0),
    "rear": (90.0, 180.0),    # a fixture's working face is its +Y side
    "side": (90.0, 90.0),
    "top": (2.0, 0.0),
    "hero": (62.0, 34.0),
    "hero_b": (62.0, 214.0),
}

# How far each asset is authored to sit into the surface it is placed on.
EMBED = {"TraditionalAnchor_01": 0.075, "AnchorPlate_01": 0.012}


def scene_setup():
    sc = bpy.context.scene
    sc.render.engine = "BLENDER_WORKBENCH"
    sc.render.resolution_x = sc.render.resolution_y = RES
    sc.render.film_transparent = False
    # The build blends are saved mid-bake and carry TIFF output settings; without
    # this every review view lands as a .tif next to the .png names in the log.
    sc.render.image_settings.file_format = "PNG"
    sc.render.image_settings.color_mode = "RGB"
    sh = sc.display.shading
    sh.light = "STUDIO"
    sh.studio_light = "Default"
    sh.show_cavity = True
    sh.cavity_type = "BOTH"
    sh.curvature_ridge_factor = 1.0
    sh.curvature_valley_factor = 1.0
    sh.color_type = "OBJECT"
    sh.show_shadows = True
    sh.show_object_outline = True
    sh.background_type = "VIEWPORT"
    sh.background_color = (0.13, 0.14, 0.16)
    if sc.world is None:                    # the build blends are saved empty
        sc.world = bpy.data.worlds.new("W")
    sc.world.color = (0.13, 0.14, 0.16)
    return sc


def add_marker(size, name="OriginMarker"):
    """A small cross at the world origin: the rope exit / prefab root."""
    parts = []
    for axis in range(3):
        bpy.ops.mesh.primitive_cube_add(size=1.0, location=(0, 0, 0))
        ob = bpy.context.object
        s = [size * 0.05] * 3
        s[axis] = size * 0.55
        ob.scale = s
        ob.color = ACCENT
        ob.name = "%s_%d" % (name, axis)
        parts.append(ob)
    bpy.ops.mesh.primitive_uv_sphere_add(radius=size * 0.09, location=(0, 0, 0))
    bpy.context.object.color = ACCENT
    parts.append(bpy.context.object)
    return parts


def wire_copy(src, color):
    ob = src.copy()
    ob.data = src.data.copy()
    ob.name = src.name + "_WIRE"
    bpy.context.scene.collection.objects.link(ob)
    m = ob.modifiers.new("Wire", "WIREFRAME")
    m.thickness = max(0.0015, max(src.dimensions) * 0.006)
    m.use_replace = True
    ob.color = color
    return ob


def place_camera(sc, target, radius, elev, azim, ortho=True):
    cam = sc.camera
    if cam is None:
        cd = bpy.data.cameras.new("Cam")
        cam = bpy.data.objects.new("Cam", cd)
        sc.collection.objects.link(cam)
        sc.camera = cam
    cam.data.type = "ORTHO" if ortho else "PERSP"
    cam.data.ortho_scale = radius * 2.25
    e, a = math.radians(elev), math.radians(azim)
    d = radius * 8.0
    cam.location = Vector(target) + Vector((d * math.sin(e) * math.sin(a),
                                            -d * math.sin(e) * math.cos(a),
                                            d * math.cos(e)))
    cam.rotation_euler = (Vector(target) - cam.location).to_track_quat("-Z", "Y").to_euler()


def render_to(sc, path):
    # Absolute: a relative render path is resolved against the process working
    # directory, and nothing lands where the caller asked.
    sc.render.filepath = os.path.abspath(path)
    bpy.ops.render.render(write_still=True)
    print("  rendered", os.path.basename(path))


def bounds(obs):
    lo = Vector((1e9, 1e9, 1e9))
    hi = Vector((-1e9, -1e9, -1e9))
    for ob in obs:
        for c in ob.bound_box:
            w = ob.matrix_world @ Vector(c)
            lo = Vector(map(min, lo, w))
            hi = Vector(map(max, hi, w))
    return lo, hi


def review_asset(blend, outdir, key):
    bpy.ops.wm.open_mainfile(filepath=blend)
    sc = scene_setup()
    lods = sorted([o for o in bpy.data.objects if o.name.startswith(key + "_LOD")],
                  key=lambda o: o.name)
    cols = [o for o in bpy.data.objects if o.name.startswith("UCX_")]
    for ob in bpy.data.objects:
        ob.hide_render = False
        ob.color = CLAY
    for ob in cols:
        ob.hide_render = True
        ob.color = COLLIDER

    lo, hi = bounds(lods[:1])
    # Frame on the diagonal, not the largest axis, so a three-quarter view of a
    # wide flat object is not cropped.
    radius = (hi - lo).length * 0.5
    target = (lo + hi) * 0.5
    marker = add_marker(max(hi - lo) * 0.35)
    for ob in lods[1:]:
        ob.hide_render = True

    d = os.path.join(outdir, key)
    os.makedirs(d, exist_ok=True)
    for name, (elev, azim) in VIEWS.items():
        place_camera(sc, target, radius, elev, azim)
        render_to(sc, os.path.join(d, "%s.png" % name))

    # The baked albedo on the hero angle. Clay shading is the right default for
    # judging form, but it cannot show whether a texture arrived at all -- which
    # is the difference between a fitting that reads as painted steel and one
    # that renders flat white.
    if lods[0].data.materials and lods[0].data.uv_layers:
        sc.display.shading.color_type = "TEXTURE"
        place_camera(sc, target, radius, *VIEWS["hero"])
        render_to(sc, os.path.join(d, "textured.png"))
        sc.display.shading.color_type = "OBJECT"

    # Wireframe over the hero angle: catches fused eyes and stray internal faces.
    for m in marker:
        m.hide_render = True
    lods[0].hide_render = True
    w = wire_copy(lods[0], (0.15, 0.16, 0.18, 1.0))
    place_camera(sc, target, radius, *VIEWS["hero"])
    render_to(sc, os.path.join(d, "wire.png"))
    bpy.data.objects.remove(w, do_unlink=True)

    # Colliders in blue over a ghosted body.
    lods[0].hide_render = False
    if cols:
        for c in cols:
            c.hide_render = False
            wc = wire_copy(c, COLLIDER)
            wc.color = COLLIDER
            c.hide_render = True
    place_camera(sc, target, radius, *VIEWS["hero"])
    render_to(sc, os.path.join(d, "collision.png"))

    # Lowest LOD, so a silhouette collapse is visible before it ships.
    for ob in lods:
        ob.hide_render = True
    for ob in bpy.data.objects:
        if ob.name.endswith("_WIRE"):
            bpy.data.objects.remove(ob, do_unlink=True)
    lods[-1].hide_render = False
    place_camera(sc, target, radius, *VIEWS["hero"])
    render_to(sc, os.path.join(d, "lowlod.png"))
    return dict(tris=[len(o.data.polygons) for o in lods],
                dims=[round(x, 3) for x in (hi - lo)])


def lineup(blends, outdir):
    """All four at true relative scale, fixtures on their hosts, on one ground."""
    bpy.ops.wm.read_factory_settings(use_empty=True)
    sc = scene_setup()
    layout = [
        ("PadEye_01", -0.75, "wall"),
        ("Cleat_01", -0.25, "deck"),
        ("AnchorPlate_01", 0.35, "ground"),
        ("TraditionalAnchor_01", 1.25, "ground"),
    ]
    layout = [row for row in layout if row[0] in blends]
    if not layout:
        return
    for key, x, host in layout:
        blend = blends[key]
        with bpy.data.libraries.load(blend, link=False) as (src, dst):
            dst.objects = [n for n in src.objects if n == key + "_LOD0"]
        ob = dst.objects[0]
        sc.collection.objects.link(ob)
        ob.color = CLAY
        lo, hi = bounds([ob])
        if host == "ground":
            ob.location = (x, 0.0, -lo.z - EMBED.get(key, 0.0))
        elif host == "deck":
            ob.location = (x, 0.0, 0.30 - lo.z)
            bpy.ops.mesh.primitive_cube_add(size=1.0, location=(x, 0.0, 0.15))
            bpy.context.object.scale = (0.42, 0.42, 0.30)
            bpy.context.object.color = HOST
        else:
            # The padeye's arch projects +Y. The lineup camera sits on -Y, so
            # the fixture is turned to face it and its host wall goes behind.
            ob.location = (x, 0.0, 0.42)
            ob.rotation_euler = (0.0, 0.0, math.pi)
            bpy.ops.mesh.primitive_cube_add(size=1.0, location=(x, 0.135, 0.30))
            bpy.context.object.scale = (0.42, 0.11, 0.60)
            bpy.context.object.color = HOST

    bpy.ops.mesh.primitive_plane_add(size=6.0, location=(0, 0, 0))
    bpy.context.object.color = (0.30, 0.31, 0.33, 1.0)
    place_camera(sc, (0.25, 0.0, 0.35), 1.35, 74.0, 26.0)
    sc.render.resolution_x = RES * 2
    sc.render.resolution_y = RES
    render_to(sc, os.path.join(outdir, "lineup.png"))


def main():
    argv = sys.argv[sys.argv.index("--") + 1:]
    blenddir, outdir = argv[0], argv[1]
    keys = argv[2:] or ["PadEye_01", "AnchorPlate_01", "Cleat_01",
                        "TraditionalAnchor_01"]
    os.makedirs(outdir, exist_ok=True)
    blends = {k: os.path.join(blenddir, "%s.blend" % k) for k in keys}
    for k in keys:
        print(k)
        info = review_asset(blends[k], outdir, k)
        print("  ", info)
    lineup(blends, outdir)
    print("RENDER_DONE")


if __name__ == "__main__":
    main()
