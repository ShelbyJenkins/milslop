"""Export configured parts of a boat's source model as a separate Enfusion model.

    blender --background --python build_part_model.py -- <boat.json> <model.fbx> <name> [--export] [--port 5775]

part_models.<name> selects parts. They retain boat-relative placement and must appear in
visual.remove_parts to prevent duplicate rendering. The script applies hull levelling.

Export requires the owning add-on open in Workbench with Net API enabled. The model is
written beside the visual model with a fixed GUID; exports reject local paths and changed
materials. Without --export, the script builds and reports the parts.
"""
import json
import pathlib
import sys

import bpy

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from build_collision_scene import Levelling, cut_model_parts, drive_paths, fmt, to_enfusion
from cbm_resources import owning_addon


def main():
    args = sys.argv[sys.argv.index("--") + 1:]
    config = json.load(open(args[0], encoding="utf-8"))
    addon = owning_addon(config, args[0])
    model_fbx, name = args[1], args[2]
    export = "--export" in args
    visual, spec = config["visual"], config["part_models"][name]
    missing = [part for part in spec["parts"] if part not in visual.get("remove_parts", [])]
    assert not missing, f"visual.remove_parts lacks {missing}, which {name} carries, so they would be drawn twice"
    levelling = Levelling.from_collision(config["collision"])
    if "--port" in args:
        bpy.context.preferences.addons["EnfusionBlenderTools"].preferences.port = int(args[args.index("--port") + 1])

    for obj in list(bpy.data.objects):
        bpy.data.objects.remove(obj, do_unlink=True)
    part = cut_model_parts(config, spec["parts"], model_fbx, levelling, addon)
    part.name = f"{name}_LOD0"
    points = [to_enfusion(v.co) for v in part.data.vertices]
    low, high = [min(p[i] for p in points) for i in range(3)], [max(p[i] for p in points) for i in range(3)]
    print(f"PARTS {part.name}: {spec['parts']}, {len(part.data.polygons)} faces, {fmt(low)}..{fmt(high)}, "
          f"materials {[slot.material.ebt_resource_name for slot in part.material_slots]}")
    if not export:
        return

    folder = addon / visual["folder"]
    fbx = folder / f"{name}.fbx"
    meta = folder / f"{name}.xob.meta"
    if not meta.exists():
        from blender_import_model import write_xob_meta

        write_xob_meta(meta, f"{{{spec['guid']}}}{visual['folder']}/{name}.xob", spec["common_id"])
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
