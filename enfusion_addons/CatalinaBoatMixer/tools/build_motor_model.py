"""Export the outboard motor and optional propeller as separate Enfusion models.

    blender --background --python build_motor_model.py -- <boat.json> <model.fbx> [--export] [--port 5775]

helm.motor selects source parts and the steering pivot. Its propeller model uses the hub
frame with local X along the shaft. Both use the hull's scale and levelling.

Export requires the owning add-on open in Workbench with Net API enabled. Models are
written beside the visual model with fixed GUIDs; exports reject local paths and changed
materials. Without --export, the script builds and reports the parts.
"""
import json
import pathlib
import sys

import bpy
from mathutils import Matrix, Vector

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from build_collision_scene import Levelling, cut_model_part, drive_paths, fmt, norm, propeller_frame, to_blender, to_enfusion
from cbm_resources import owning_addon


def main():
    args = sys.argv[sys.argv.index("--") + 1:]
    config = json.load(open(args[0], encoding="utf-8"))
    addon = owning_addon(config, args[0])
    model_fbx = args[1]
    export = "--export" in args
    visual, motor = config["visual"], config["helm"]["motor"]
    levelling = Levelling.from_collision(config["collision"])
    if "--port" in args:
        bpy.context.preferences.addons["EnfusionBlenderTools"].preferences.port = int(args[args.index("--port") + 1])

    pivot = levelling.point(motor["pivot"])
    models = [("MOTOR", motor, Matrix.Translation(-Vector(to_blender(pivot))), f"about the pivot {fmt(pivot)}")]
    if "propeller" in motor:
        spec = config["parts"][motor["propeller"]["part"]]
        hub = levelling.point(spec["hub"])
        length = norm(spec["shaft"])
        shaft = levelling.direction(tuple(c / length for c in spec["shaft"]))
        models.append(("PROPELLER", motor["propeller"], propeller_frame(hub, shaft).inverted(),
                       f"in the frame of {motor['propeller']['bone']} on the hub {fmt(hub)}, x along {fmt(shaft)}"))

    for label, model, to_model, frame in models:
        for obj in list(bpy.data.objects):
            bpy.data.objects.remove(obj, do_unlink=True)
        for mesh in list(bpy.data.meshes):
            bpy.data.meshes.remove(mesh)
        for material in list(bpy.data.materials):
            bpy.data.materials.remove(material)
        part = cut_model_part(config, model["part"], model_fbx, levelling, addon)
        part.data.transform(to_model)
        part.name = f"{model['model']}_LOD0"
        points = [to_enfusion(v.co) for v in part.data.vertices]
        low, high = [min(p[i] for p in points) for i in range(3)], [max(p[i] for p in points) for i in range(3)]
        print(f"{label} {part.name}: {len(part.data.polygons)} faces, {fmt(low)}..{fmt(high)} {frame}, "
              f"materials {[slot.material.ebt_resource_name for slot in part.material_slots]}")
        if not export:
            continue

        folder = addon / visual["folder"]
        fbx = folder / f"{model['model']}.fbx"
        meta = folder / f"{model['model']}.xob.meta"
        if not meta.exists():
            from blender_import_model import write_xob_meta

            write_xob_meta(meta, f"{{{model['guid']}}}{visual['folder']}/{model['model']}.xob", model["common_id"])
        data_dir = folder / "Data"
        emats_before = {emat.name: emat.read_bytes() for emat in data_dir.glob("*.emat")}
        part.select_set(True)
        bpy.context.view_layer.objects.active = part
        result = bpy.ops.ebt.export_fbx(filepath=str(fbx), use_selection=False, validation_level='CRITICAL',
                                        update_surface_materials=False, force_guid_usage=False,
                                        export_as_single_simple_collider=False, global_scale=1.0)
        print("EXPORT", result, fbx)
        local = drive_paths(str(fbx))
        assert not local, f"{fbx} records local paths {local}"
        emats_after = {emat.name: emat.read_bytes() for emat in data_dir.glob("*.emat")}
        created = sorted(set(emats_after) - set(emats_before))
        changed = sorted(name for name, content in emats_before.items() if emats_after.get(name) != content)
        assert not created and not changed, f"the export created {created} and changed or removed {changed} in {data_dir}"
        print(f"EMAT {data_dir}: {len(emats_after)} .emat files, none created or changed")


if __name__ == "__main__":
    main()
