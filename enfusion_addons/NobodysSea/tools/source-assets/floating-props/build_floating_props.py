"""Author Nobody's Sea's original 0.8 m floating spheres in a fresh Blender process.

blender --background --factory-startup --python build_floating_props.py -- --port 5864
Use Open-NS-AssetWorkbench.ps1 first. Enfusion Blender Tools exports and compiles
the FBX, including the spherical collider. No imported model or texture is used.
"""
from __future__ import annotations

import argparse
import math
import os
from pathlib import Path
import re
import sys
import time
import uuid

import addon_utils
import bpy
from mathutils import Vector

HERE = Path(__file__).resolve().parent
ADDON = HERE.parents[2] / "addon"
RADIUS = 0.4
PALETTE = {
    "NS_VinylWhite": ((0.88, 0.91, 0.85), 0.34),
    "NS_VinylRed": ((0.66, 0.025, 0.025), 0.34),
    "NS_VinylBlue": ((0.025, 0.21, 0.66), 0.34),
    "NS_VinylYellow": ((0.95, 0.64, 0.015), 0.34),
    "NS_BuoyOrange": ((0.85, 0.16, 0.018), 0.65),
    "NS_BuoyCharcoal": ((0.035, 0.045, 0.052), 0.76),
    "NS_BuoyIvory": ((0.79, 0.79, 0.66), 0.65),
}


def reference(path):
    return re.search(r'Name "([^"]+)"', Path(str(path) + ".meta").read_text()).group(1)


def register(path):
    from enfusion import workbench
    from EnfusionBlenderTools.ebt import ebt_utils
    response = workbench.call_function(ebt_utils.get_workbench_connection_info(), "RegisterResource", {"path": [str(path)]})
    if response.get("ErrorCode") != "Ok":
        raise RuntimeError(response)
    return reference(path)


def setup_ebt(args):
    scripts = bpy.context.preferences.filepaths.script_directories.new()
    scripts.directory = str(args.ebt_addons.parent)
    bpy.utils.refresh_script_paths()
    addon_utils.modules(refresh=True)
    sys.path.insert(0, str(args.ebt_addons))
    # EBT's test switch skips its optional UI/VHACD package installer.
    # This generator only needs analytic sphere collision and the FBX exporter.
    os.environ["EBT_TEST"] = "1"
    addon_utils.enable("EnfusionBlenderTools", default_set=True)
    bpy.context.preferences.addons["EnfusionBlenderTools"].preferences.port = args.port
    from enfusion import workbench
    from EnfusionBlenderTools.ebt import ebt_utils
    loaded = workbench.call_function(ebt_utils.get_workbench_connection_info(), "GetLoadedProjects", {})
    if loaded.get("Loaded Projects") != ["ArmaReforger", "NobodysSea"]:
        raise RuntimeError(f"Expected isolated Nobody's Sea Workbench on {args.port}: {loaded}")


def make_materials():
    target = ADDON / "Assets/Props/FloatingSpheres/Data"
    target.mkdir(parents=True, exist_ok=True)
    result = {}
    for name, (rgb, roughness) in PALETTE.items():
        path = target / f"{name}.emat"
        path.write_text("MatPBRBasic {\n Color " + " ".join(map(str, rgb)) + f" 1\n RoughnessScale {roughness}\n MetalnessScale 0\n AlphaMul 1\n}}\n")
        resource = register(path)
        mat = bpy.data.materials.new(name)
        mat.diffuse_color = (*rgb, 1)
        mat.use_nodes = True
        shader = mat.node_tree.nodes.get("Principled BSDF")
        shader.inputs["Base Color"].default_value = (*rgb, 1)
        shader.inputs["Roughness"].default_value = roughness
        mat.ebt_resource_name = resource
        mat.ebt_enfusion_shader_type = "MatPBRBasic"
        result[name] = mat
    return result


def make_contact_material(name, restitution):
    target = ADDON / "Common/Materials/FloatingSpheres"
    target.mkdir(parents=True, exist_ok=True)
    physical = target / f"{name}.physmat"
    physical.write_text(f"PhysicsMaterial {{\n Friction 0.6\n Restitution {restitution}\n}}\n")
    physical_ref = register(physical)
    game = target / f"{name}.gamemat"
    game.write_text(f'GameMaterial {{\n "Physics material" "{physical_ref}"\n}}\n')
    return register(game)


def sphere(stem, level, heavy, materials):
    segments, rings = ((48, 24), (24, 12), (12, 6))[level]
    bpy.ops.mesh.primitive_uv_sphere_add(segments=segments, ring_count=rings, radius=RADIUS)
    obj = bpy.context.object
    obj.name = f"{stem}_LOD{level}"
    names = list(PALETTE)[4:] if heavy else list(PALETTE)[:4]
    for name in names:
        obj.data.materials.append(materials[name])
    for face in obj.data.polygons:
        face.use_smooth = True
        centre = sum((obj.data.vertices[i].co for i in face.vertices), Vector()) / len(face.vertices)
        if heavy:
            # Two narrow painted latitude marks make rotation visible while
            # preserving a perfectly spherical, unadorned silhouette.
            face.material_index = 1 if abs(centre.z) < 0.052 else (2 if 0.15 < centre.z < 0.22 else 0)
        else:
            panel = int(((math.atan2(centre.y, centre.x) + math.tau) % math.tau) / (math.tau / 6))
            face.material_index = (1, 0, 2, 0, 3, 0)[panel]
            if abs(centre.z) > 0.392:
                face.material_index = 0
    if not heavy:
        # Subtle welded panel seams, authored directly in the original mesh.
        for vertex in obj.data.vertices:
            longitude = math.atan2(vertex.co.y, vertex.co.x)
            if abs(math.sin(longitude * 3)) < 0.001:
                vertex.co *= 0.998
    obj.data.update()
    return obj


def select_only(objects):
    bpy.ops.object.select_all(action="DESELECT")
    for obj in objects:
        obj.hide_set(False)
        obj.select_set(True)
    bpy.context.view_layer.objects.active = objects[0]


def collider(stem, game_ref):
    from EnfusionBlenderTools.core.collider_cache import ColliderSetupCache
    ColliderSetupCache.build_game_mats_cache()
    key = next(k for k, v in ColliderSetupCache._gamemat_enum_key_to_material_name.items()
               if v.endswith(game_ref[1:17]))
    bpy.ops.object.select_all(action="DESELECT")
    bpy.ops.mesh.primitive_uv_sphere_add(segments=12, ring_count=12, radius=RADIUS)
    bpy.ops.ebt.collider_usp(exists=True, name=stem, game_material_item=key, layer_preset_item="PropFireView")
    obj = bpy.context.object
    obj.hide_render = True
    obj.display_type = "WIRE"
    return obj


def export_asset(stem, heavy, materials, game_ref):
    scene = bpy.context.scene
    scene.unit_settings.system = "METRIC"
    scene.unit_settings.scale_length = 1
    collection = bpy.data.collections.new(stem)
    scene.collection.children.link(collection)
    objects = [sphere(stem, level, heavy, materials) for level in range(3)]
    objects.append(collider(stem, game_ref))
    for obj in objects:
        for previous in list(obj.users_collection):
            previous.objects.unlink(obj)
        collection.objects.link(obj)
    select_only(objects)
    fbx = ADDON / f"Assets/Props/FloatingSpheres/{stem}.fbx"
    meta = fbx.with_suffix(".xob.meta")
    if not meta.exists():
        # Explicit model type avoids Workbench's model/animation question.
        guid, common = (uuid.uuid4().hex[:16].upper() for _ in range(2))
        meta.write_text(f'MetaFileClass {{\n Name "{{{guid}}}Assets/Props/FloatingSpheres/{stem}.xob"\n Configurations {{\n  FBXResourceClass PC {{\n   Common TXOCommonClass "{{{common}}}" : "{{0877E7C4BB2B2C9A}}Configs/System/ResourceTypes/PC/MeshObjectCommon.conf" {{}}\n  }}\n' + ''.join(f'  FBXResourceClass {p} : PC {{}}\n' for p in ("XBOX_ONE", "XBOX_SERIES", "PS4", "PS5", "HEADLESS")) + ' }\n}\n')
    started = time.time()
    result = bpy.ops.ebt.export_fbx(filepath=str(fbx), use_selection=True,
        validation_level="CRITICAL", update_surface_materials=False,
        force_guid_usage=False, export_as_single_simple_collider=False, global_scale=1)
    xob = fbx.with_suffix(".xob")
    deadline = time.monotonic() + 45
    while (not xob.exists() or xob.stat().st_mtime < started) and time.monotonic() < deadline:
        time.sleep(0.5)
    if result != {"FINISHED"} or not xob.exists() or xob.stat().st_mtime < started:
        raise RuntimeError(f"Model did not compile: {fbx}: {result}")
    for obj in objects[1:]:
        obj.hide_render = True
        obj.hide_set(True)
    objects[0].select_set(True)
    bpy.context.view_layer.objects.active = objects[0]
    scene["authoring_note"] = "Original Nobody's Sea geometry. Diameter 0.8 m. Origin at sphere centre. LODs 0/1/2 and USP collision."
    print(f"MODEL {stem}: {reference(fbx.with_suffix('.xob'))}")
    return objects


def preview(objects, output):
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    scene.cycles.samples = 40
    scene.render.resolution_x = 1400
    scene.render.resolution_y = 850
    scene.render.resolution_percentage = 100
    scene.world.color = (0.24, 0.24, 0.24)
    scene.view_settings.view_transform = "AgX"
    for i, group in enumerate(objects):
        group[0].location = ((i - 0.5) * 1.06, 0, RADIUS)
        group[0].rotation_euler = (0.12, -0.12 if i == 0 else 0, 0.35)
    bpy.ops.mesh.primitive_plane_add(size=200)
    floor = bpy.context.object
    floor.name = "Review_Backdrop"
    mat = bpy.data.materials.new("Review_Backdrop")
    mat.diffuse_color = (0.11, 0.14, 0.17, 1)
    floor.data.materials.append(mat)
    for position, power, size in (((-3, -4, 6), 700, 4), ((3, 1, 4), 850, 3), ((0, 4, 2), 400, 3)):
        bpy.ops.object.light_add(type="AREA", location=position)
        lamp = bpy.context.object
        lamp.data.energy, lamp.data.shape, lamp.data.size = power, "DISK", size
        lamp.rotation_euler = (Vector((0, 0, 0.4)) - lamp.location).to_track_quat("-Z", "Y").to_euler()
    bpy.ops.object.camera_add(location=(1.3, -3.3, 1.9))
    camera = bpy.context.object
    camera.rotation_euler = (Vector((0, 0, 0.42)) - camera.location).to_track_quat("-Z", "Y").to_euler()
    camera.data.type = "ORTHO"
    camera.data.ortho_scale = 2.45
    scene.camera = camera
    if output:
        output.parent.mkdir(parents=True, exist_ok=True)
        scene.render.filepath = str(output)
        bpy.ops.render.render(write_still=True)
    # Original transparent Game Master thumbnails, rendered from our models.
    floor.hide_render = True
    scene.render.film_transparent = True
    scene.render.resolution_x = scene.render.resolution_y = 256
    scene.render.image_settings.file_format = "TARGA"
    scene.render.image_settings.color_mode = "RGBA"
    camera.data.ortho_scale = 1.05
    target = ADDON / "UI/Textures/FloatingSpheres"
    target.mkdir(parents=True, exist_ok=True)
    for index, group in enumerate(objects):
        for other in objects:
            other[0].hide_render = other is not group
        group[0].location = (0, 0, RADIUS)
        icon = target / (group[0].name.replace("_LOD0", "") + ".tga")
        scene.render.filepath = str(icon)
        bpy.ops.render.render(write_still=True)
        from enfusion import workbench
        from EnfusionBlenderTools.ebt import ebt_utils
        response = workbench.call_function(ebt_utils.get_workbench_connection_info(), "RegisterResource", {"path": [str(icon)]})
        if response.get("ErrorCode") != "Ok":
            raise RuntimeError(response)


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("--port", type=int, default=5864)
    parser.add_argument("--ebt-addons", type=Path, default=Path("D:/SteamLibrary/steamapps/common/Arma Reforger Tools/Blender/scripts/addons"))
    parser.add_argument("--preview", type=Path)
    args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else [])
    if not bpy.app.background or bpy.data.filepath:
        raise RuntimeError("Run in a fresh background Blender process, without an existing blend file.")
    setup_ebt(args)
    for obj in list(bpy.data.objects):
        bpy.data.objects.remove(obj, do_unlink=True)
    materials = make_materials()
    light_contact = make_contact_material("NS_Inflatable", 0.65)
    heavy_contact = make_contact_material("NS_BallastShell", 0.1)
    assets = []
    for stem, heavy, contact in (("NS_BeachBall", False, light_contact), ("NS_HeavyFloatSphere", True, heavy_contact)):
        assets.append(export_asset(stem, heavy, materials, contact))
    # EBT's collider display shader links its tool library. Replace only this
    # editor-only display material after export to keep the source portable.
    for group in assets:
        shape = group[-1]
        previous = shape.data.materials[0]
        name = previous.name
        shape.data.materials.clear()
        previous.use_fake_user = False
        if previous.users == 0:
            bpy.data.materials.remove(previous)
        display = bpy.data.materials.new(name)
        display.diffuse_color = (0.2, 0.5, 0.2, 1)
        shape.data.materials.append(display)
    # Separate scenes keep each editable model, LODs, and collision at zero.
    bpy.context.scene.name = "NS_BeachBall"
    heavy_collection = bpy.data.collections["NS_HeavyFloatSphere"]
    bpy.context.scene.collection.children.unlink(heavy_collection)
    heavy_scene = bpy.data.scenes.new("NS_HeavyFloatSphere")
    heavy_scene.collection.children.link(heavy_collection)
    heavy_scene.unit_settings.system = "METRIC"
    select_only([assets[0][0]])
    bpy.data.orphans_purge(do_recursive=True)
    for library in list(bpy.data.libraries):
        bpy.data.libraries.remove(library)
    if bpy.data.libraries:
        raise RuntimeError("The editable source still references an external library")
    bpy.context.preferences.filepaths.save_version = 0
    bpy.ops.wm.save_as_mainfile(filepath=str(HERE / "NS_FloatingSpheres.blend"))
    bpy.context.scene.collection.children.link(heavy_collection)
    preview(assets, args.preview)


if __name__ == "__main__":
    main()
