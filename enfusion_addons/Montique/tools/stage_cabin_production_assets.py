"""Stage the finished Montique cabin into isolated, export-ready assets.

This is an offline Blender export.  It reads the canonical editable cabin,
joins only fixed furnishings into the visual hull, keeps animated fittings as
separate FBXs, and builds a matching collision candidate.  It deliberately
does not write the live ``Assets/`` FBXs, any XOB, prefab, or game material.
Every material slot is remapped to an existing Montique game material, and
FBX bitmap payloads are stripped for portable paths.

Run with Blender 5.2 in a fresh background process.  The output directory must
remain outside ``Assets/`` so a machine without Workbench cannot accidentally
pretend that the staged candidates were compiled or integrated.
"""

from __future__ import annotations

import argparse
import datetime
import hashlib
import math
from pathlib import Path
import random
import sys
from typing import Any, Iterable

import bmesh
import bpy
from mathutils import Matrix, Vector
import numpy


TOOLS = Path(__file__).resolve().parent
PROJECT = TOOLS.parent
CONVERTED = TOOLS / "source-assets/Converted"
SOURCE = CONVERTED / "Montique-cabin-remodel.blend"
DEFAULT_OUTPUT = CONVERTED / "ProductionStaging"
LIVE_ASSETS = PROJECT / "Assets"
PRODUCTION_STAGE_VERSION = 5
FIXED_FBX_HEADER_TIME = datetime.datetime(1989, 1, 1, 0, 0, 0)

# Exterior finishes split out of the Paint01 and Paint02 atlases. They have no
# Blender material of their own; the FBXs need only their names.
EXTERIOR_FINISHES = (
    "Montique_DeckWood", "Montique_AftDeck", "Montique_CabinPaint", "Montique_Extinguisher",
)
# The aft work deck's finish samples its own UV map.
AFT_DECK_MATERIAL = "Montique_AftWorkDeck_UVReady"
AFT_DECK_UV = "MTQ_AftDeck_UV"
# Game materials assigned to the live hull and its light parts.
HULL_MATERIALS = {
    "MTQ_DepthDigitBlank",
    "Montique_Paint01", "Montique_Paint02", "Montique_Glass",
    "Montique_Flare", "Montique_Clan", "Montique_Interior",
    "Montique_CabinFloor", "Montique_DashBody", "Montique_DashWood",
    "Montique_DashMetal", "Montique_HelmMetal", "Montique_DashGauge", "Montique_GaugeFace",
    "Montique_CabinCeiling", "Montique_SeatVinyl", "Montique_LampLens",
    "Montique_NavLensGreen", "Montique_NavLensRed", "Montique_SourceChartPrint", "Montique_ChartLampBulb",
    *EXTERIOR_FINISHES,
}
COLLISION_ONLY_MATERIALS = {
    "wood_50mm_3B84577B924A202E",
    "metal_3mm_EDB153DC99889624",
    "glass_2mm_min_8D1F0255D835F302",
}

sys.path.insert(0, str(TOOLS))
from build_collision import (  # noqa: E402
    ARMA_SOURCE,
    append_object,
    import_staged_hull,
    make_bounds_anchor,
    make_convex,
    make_doorway_fire_view,
    make_engine_collider,
    make_shell,
    make_stair_supports,
    make_trimesh,
    source_hull_components,
    trim_door_leaf_collider,
    WALL_NAME,
)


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


def compact_materials(obj: bpy.types.Object) -> None:
    mesh = obj.data
    old_materials = list(mesh.materials)
    used = sorted({poly.material_index for poly in mesh.polygons})
    replacement = {old: new for new, old in enumerate(used)}
    old_indices = [poly.material_index for poly in mesh.polygons]
    mesh.materials.clear()
    for old in used:
        mesh.materials.append(old_materials[old])
    for poly, old in zip(mesh.polygons, old_indices):
        poly.material_index = replacement[old]


HULL_GAME = "Montique_Hull_GameMaterials.fbx"
DOOR_GAME = "Montique_Door_GameMaterials.fbx"
WHEEL_GAME = "Montique_Wheel_GameMaterials.fbx"
HATCH = "Montique_CompanionwayHatch.fbx"
HATCH_FOLD = "Montique_CompanionwayHatchFold.fbx"
COLLISION = "Montique_Collision.fbx"
PROPELLER_GAME = "Montique_Propeller_GameMaterials.fbx"
RUDDER_GAME = "Montique_Rudder_GameMaterials.fbx"
PENNANT = "Montique_Pennant.fbx"
PENNANT_LODS = tuple(f"Montique_Pennant_LOD{lod}" for lod in range(3))
WINDOW_DIRECTORY = "Windows"

# Every pane is a breakable entity, so no hull or door LOD keeps its glass.
# The instrument lenses are not windows and stay in the hull.
WINDOW_GLASS_MATERIALS = {
    "Montique_Glass",
    "Montique_CabinMarineGlass",
    "Montique_SlidingWindowMarineGlass",
}
WINDOW_PANES = (
    "AftPort", "PortAft", "PortMiddle", "PortForward",
    "StarboardAft", "StarboardMiddle", "StarboardForward",
    "WindshieldPort", "WindshieldStarboard",
    "PortholePortAft", "PortholePortForward",
    "PortholeStarboardAft", "PortholeStarboardForward",
)
DOOR_WINDOW_PANE = "Door"
# The base-game vehicle windows' fire-geometry preset and game material. Their
# colliders are trimeshes too: rounds never meet an eight-vertex UCX pane.
WINDOW_COLLIDER_USAGE = "FireGeo"
WINDOW_COLLIDER_MATERIAL = "glass_2mm_min_8D1F0255D835F302"
WINDOW_COLLIDER_HALF_THICKNESS = 0.002

# Each lit lens leaves the hull for a part on its light circuit, so it glows
# only while that circuit is on. The parts take lenses by source material.
LIGHT_DIRECTORY = "Lights"
LIGHT_PARTS = {
    "Montique_NavLenses": {"Montique_NavLensRed", "Montique_NavLensGreen"},
    "Montique_AnchorLightLens": {"Montique_NavLensWhite"},
    "Montique_DomeLenses": {"Montique_DomeOpalDiffuser", "Montique_LampLens"},
    "Montique_GaugeFaces": {"Montique_StudyBacklitGauge"},
}

NAVIGATION_FIXTURES_LOD0 = (
    "Montique_NavLight_ForwardPort_LOD0",
    "Montique_NavLight_ForwardStarboard_LOD0",
    "Montique_NavLight_Stern_LOD0",
)
# The searchlight wall bracket and roof pole on the wheelhouse roof have no
# collision.
SPOTLIGHT_MOUNTS_LOD0 = (
    "Montique_WheelhouseRoof_SpotlightBracket_LOD0",
    "Montique_WheelhouseRoof_SpotlightPole_LOD0",
)

# Named selections are inherited from the Arma 2 sample MLOD. The pivot lines
# are the same source's Memory-LOD selections, transformed by the 180-degree
# forward rotation applied to the visual LODs. Midpoints provide stable local
# origins.
RUNNING_GEAR = {
    "propeller": {
        "selection": "vrtule",
        "object_prefix": "Montique_Propeller_LOD",
        "output": PROPELLER_GAME,
        "axis_points_blender": (
            (0.0, -5.794500, -0.481211),
            (-0.000001, -5.547630, -0.460861),
        ),
        "shaft_along_x": True,
    },
    "rudder": {
        "selection": "kormidlo",
        "object_prefix": "Montique_Rudder_LOD",
        "output": RUDDER_GAME,
        "axis_points_blender": (
            (0.0, -6.372147, -0.839037),
            (0.0, -6.372147, -0.040182),
        ),
    },
}

V7_DETAIL_MARKER = "montique_cabin_detail_refinement"
STEERING_COLUMN_NAME = "Montique_SteeringColumn_V7"
THROTTLE_HOUSING_NAME = "Montique_HelmThrottleHousing_V7"
HELM_PANEL_DETAIL_NAMES = (
    "Montique_HelmPanelEdge_aft_SourceOnly",
    "Montique_HelmPanelEdge_forward_SourceOnly",
    "Montique_HelmPanelEdge_port_SourceOnly",
    "Montique_HelmPanelEdge_starboard_SourceOnly",
    "Montique_HelmPanelFastener_01_SourceOnly",
    "Montique_HelmPanelFastener_02_SourceOnly",
    "Montique_HelmPanelFastener_03_SourceOnly",
    "Montique_HelmPanelFastener_04_SourceOnly",
)
LEGACY_COUCH_PULL_NAMES = (
    "Corner couch aft inboard flush pull",
    "Corner couch aft port flush pull",
    "Corner couch port aft flush pull",
    "Corner couch port forward flush pull",
)
HATCH_HINGES = (
    "Montique hatch hinge",
    "Montique hatch fold hinge",
)
HATCH_LEAVES = (
    "Montique hatch port leaf",
    "Montique hatch starboard leaf",
)
HATCH_COLLIDER_MATERIAL = "metal_3mm_EDB153DC99889624"
FIXED_FRAME_PROPERTY = "montique_source_fixed_window_frame"

# Every non-runtime material in the canonical source must be listed here.  A
# missing entry is an error rather than an implicit Blender-name guess.
GAME_MATERIAL_REMAP = {
    "MTQ_Surface_main-dash-shell-lod0__Montique_DashBody": "Montique_DashBody",
    "MTQ_Surface_main-dash-shell-lod0__Montique_DashWood": "Montique_DashWood",
    "MTQ_Surface_wheel-lod0__Montique_WheelHubMetal": "Montique_DashMetal",
    "MTQ_Surface_wheel-lod0__Montique_WheelWood": "Montique_WheelWood",
    "Montique_AftWorkDeck_UVReady": "Montique_AftDeck",
    "Montique_CabinAnodizedAluminum": "Montique_DashMetal",
    "Montique_CabinBrushedStainless": "Montique_DashMetal",
    "Montique_CabinExteriorPaintPBR": "Montique_CabinPaint",
    "Montique_CabinFloor_TrafficWear": "Montique_CabinFloor",
    "Montique_CabinMarineGlass": "Montique_Glass",
    "Montique_CabinMoldedRubber": "Montique_DashMetal",
    "Montique_CabinRoofPaintPBR": "Montique_CabinPaint",
    "Montique_ChairShell": "Montique_DashMetal",
    "Montique_ChartLampMetal": "Montique_DashMetal",
    "Montique_ChartLampReflector": "Montique_ChartLampBulb",
    "Montique_ChartLampShade": "Montique_DashMetal",
    "Montique_ChartStationWalnut": "Montique_DashWood",
    "Montique_CouchPullAgedBrass": "Montique_DashMetal",
    "Montique_CouchSmokedWalnut": "Montique_DashWood",
    "Montique_DomeHousingChrome": "Montique_DashMetal",
    "Montique_DomeOpalDiffuser": "Montique_LampLens",
    "Montique_DoorInnerPaint": "Montique_Paint02",
    "Montique_ExteriorDeckWood": "Montique_DeckWood",
    "Montique_ExteriorDeckWood_DistantColor": "Montique_DeckWood",
    "Montique_ExtinguisherPaint_SourceOnly": "Montique_Extinguisher",
    "Montique_HelmPanelEdgeTrim": "Montique_DashMetal",
    "Montique_HelmPanelSatinAlloy": "Montique_HelmMetal",
    "Montique_HelmV7_AmberBakelite": "Montique_DashWood",
    "Montique_HelmV7_DarkMolded": "Montique_DashMetal",
    "Montique_HelmV7_SatinNickel": "Montique_DashMetal",
    "Montique_HelmV7_SwitchPlate": "Montique_DashMetal",
    "Montique_LatchPlate": "Montique_DashMetal",
    "Montique_LatchRecess": "Montique_DashMetal",
    "Montique_LatchSteel": "Montique_DashMetal",
    "Montique_SeatSeam": "Montique_SeatVinyl",
    "Montique_NavGasket": "Montique_DashMetal",
    "Montique_NavHousing": "Montique_DashMetal",
    "Montique_NavLensWhite": "Montique_LampLens",
    "Montique_SeatThread": "Montique_SeatVinyl",
    "Montique_SlidingWindowAnodizedAluminum": "Montique_DashMetal",
    "Montique_SlidingWindowMarineGlass": "Montique_Glass",
    "Montique_SounderCase": "Montique_DashMetal",
    "Montique_SounderDigit": "Montique_DashGauge",
    "Montique_SounderScreen": "MTQ_DepthDigitBlank",
    "Montique_SpotlightMountSteel": "Montique_Interior",
    "Montique_SteeringColumnSatinAlloy": "Montique_HelmMetal",
    "Montique_StudyBacklitGauge": "Montique_GaugeFace",
    "Montique_StudyDialGasket": "Montique_DashMetal",
    "Montique_StudyDialRetainer": "Montique_DashMetal",
    "Montique_StudyInstrumentGlass": "Montique_Glass",
    "Montique_StudyNeedleBrass": "Montique_DashMetal",
    "Montique_V8_CouchSmokedWalnut": "Montique_DashWood",
    "Montique_V8_SeatVinyl": "Montique_SeatVinyl",
    "Montique_WheelHubMetal": "Montique_DashMetal",
    "Montique_WindowGasket": "Montique_DashMetal",
    "MTQ Companionway brushed nosing": "Montique_DashMetal",
    "MTQ Companionway painted steel": "Montique_Interior",
    "MTQ couch dark teal piping": "Montique_SeatVinyl",
    "MTQ couch recessed wood": "Montique_DashWood",
    "MTQ couch rubbed vinyl seam": "Montique_SeatVinyl",
}


def _args() -> argparse.Namespace:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--output-dir", type=Path, default=DEFAULT_OUTPUT)
    return parser.parse_args(sys.argv[sys.argv.index("--") + 1:]
                             if "--" in sys.argv else [])


def _validate_output_dir(output: Path) -> Path:
    output = output.resolve()
    assets = LIVE_ASSETS.resolve()
    if output == assets or assets in output.parents:
        raise ValueError(
            f"Production staging must stay outside live Assets/: {output}")
    if output == SOURCE.parent.resolve():
        raise ValueError("Use a dedicated staging subdirectory, not Converted itself")
    output.mkdir(parents=True, exist_ok=True)
    return output


def _load_canonical_source() -> None:
    if not SOURCE.is_file():
        raise FileNotFoundError(SOURCE)
    bpy.ops.wm.read_factory_settings(use_empty=True)
    with bpy.data.libraries.load(str(SOURCE), link=False) as (source, target):
        target.objects = list(source.objects)
    for obj in target.objects:
        if obj is not None:
            bpy.context.scene.collection.objects.link(obj)
    bpy.context.scene.frame_set(1)
    bpy.context.view_layer.update()
    hull = bpy.data.objects.get("Montique_LOD0")
    if hull is None or not hull.get("montique_companionway_opening_source_only"):
        raise RuntimeError("Canonical source lacks the accepted companionway cut")
    required = {*HATCH_HINGES, *PENNANT_LODS}
    missing = required - set(bpy.data.objects.keys())
    if missing:
        raise RuntimeError(f"Canonical source lacks production components: {sorted(missing)}")


def _copy_world_mesh(obj: bpy.types.Object, lod: int) -> bpy.types.Object:
    # Use the evaluated object so accepted source modifiers (notably the v7
    # throttle-housing bevel) survive the fixed-hull join.
    depsgraph = bpy.context.evaluated_depsgraph_get()
    evaluated = obj.evaluated_get(depsgraph)
    mesh = bpy.data.meshes.new_from_object(evaluated, depsgraph=depsgraph)
    transform = obj.matrix_world.copy()
    mesh.transform(transform)
    if transform.determinant() < 0:
        mesh.flip_normals()
    mesh.update()
    copy = bpy.data.objects.new(f"MTQ_Production_{obj.name}_LOD{lod}", mesh)
    bpy.context.scene.collection.objects.link(copy)
    return copy

def _selection_face_ids(obj: bpy.types.Object, selection: str) -> set[int]:
    group = obj.vertex_groups.get(selection)
    if group is None:
        return set()
    vertices = {
        vertex.index for vertex in obj.data.vertices
        if any(member.group == group.index and member.weight > 0.5
               for member in vertex.groups)
    }
    return {
        face.index for face in obj.data.polygons
        if all(vertex in vertices for vertex in face.vertices)
    }


def _prepare_running_gear() -> dict[str, list[bpy.types.Object]]:
    """Split named Arma propeller/rudder selections out of hull LOD0-2."""
    result = {identifier: [] for identifier in RUNNING_GEAR}
    for lod in range(3):
        hull = bpy.data.objects[f"Montique_LOD{lod}"]
        selected_by_id: dict[str, set[int]] = {}
        for identifier, contract in RUNNING_GEAR.items():
            selected = _selection_face_ids(hull, contract["selection"])
            selected_by_id[identifier] = selected

            part = hull.copy()
            part.data = hull.data.copy()
            bpy.context.scene.collection.objects.link(part)
            retain_faces(part, selected, keep=True)
            compact_materials(part)
            axis_start, axis_end = map(Vector, contract["axis_points_blender"])
            pivot = (axis_start + axis_end) * 0.5
            part.data.transform(Matrix.Translation(-pivot))
            if contract.get("shaft_along_x"):
                # CBM_PropellerComponent spins its part about local +X pointing
                # ahead; the boat slot's angles turn it back onto the shaft.
                ahead = (axis_end - axis_start).normalized()
                tilt = math.atan2(ahead.z, ahead.y)
                part.data.transform(Matrix.Rotation(tilt, 4, "Y")
                                    @ Matrix.Rotation(-math.pi / 2, 4, "Z"))
            part.data.update()
            part.name = f"{contract['object_prefix']}{lod}"
            part.location = (0, 0, 0)
            part.rotation_mode = "XYZ"
            part.rotation_euler = (0, 0, 0)
            part.scale = (1, 1, 1)
            part.animation_data_clear()
            for key in list(part.keys()):
                del part[key]
            part["montique_production_stage_version"] = PRODUCTION_STAGE_VERSION
            part["montique_source_named_selection"] = contract["selection"]
            part["montique_source_lod"] = lod
            result[identifier].append(part)

        retain_faces(hull, set().union(*selected_by_id.values()), keep=False)
        hull.data.update()
    return result


def _is_fixed_companionway(obj: bpy.types.Object, lod: int) -> bool:
    if (obj.type != "MESH" or not obj.get("montique_companionway_study_only")
            or obj.get("montique_corner_couch")
            or obj.get("companionway_moving_door_part")):
        return False
    visual_lod = obj.get("montique_visual_lod")
    if visual_lod is not None and lod != int(visual_lod):
        return False
    lod_max = obj.get("montique_fixed_visual_lod_max")
    if lod_max is not None and lod > int(lod_max):
        return False
    if lod == 0:
        return True
    if lod == 1:
        return not obj.get("montique_companionway_finish_only")
    if lod == 2:
        return bool(obj.get("companionway_collision_candidate"))
    return False


def _is_v9_fixed_detail(obj: bpy.types.Object, lod: int) -> bool:
    return (
        obj.type == "MESH"
        and lod == 0
        and (obj.get(V7_DETAIL_MARKER) is True
             or obj.name in {STEERING_COLUMN_NAME, THROTTLE_HOUSING_NAME,
                             *HELM_PANEL_DETAIL_NAMES})
    )


def _static_additions(lod: int) -> list[bpy.types.Object]:
    couch = [obj for obj in bpy.data.objects if obj.type == "MESH"
             and obj.get("montique_corner_couch")
             and obj.get("montique_visual_lod") == lod
             and obj.name not in LEGACY_COUCH_PULL_NAMES]
    companionway = [obj for obj in bpy.data.objects
                    if _is_fixed_companionway(obj, lod)]
    navigation = [obj for obj in bpy.data.objects if obj.type == "MESH"
                  and obj.get("montique_navigation_light_fixture")
                  and obj.get("montique_visual_lod") == lod]
    fixed_window_frames = [
        obj for obj in bpy.data.objects
        if obj.type == "MESH"
        and obj.get(FIXED_FRAME_PROPERTY) is True
        and obj.get("montique_visual_lod") == lod
    ]
    spotlight_mounts = [obj for obj in bpy.data.objects if obj.type == "MESH"
                        and obj.get("montique_spotlight_mount")
                        and obj.get("montique_visual_lod") == lod]
    additions = (couch + companionway + navigation + fixed_window_frames
                 + spotlight_mounts)
    if lod == 0:
        additions += [obj for obj in bpy.data.objects if obj.type == "MESH"
                      and obj.name.startswith("Montique_InstrumentStudy_")
                      and obj.name not in {"Montique_InstrumentStudy_FuelNeedle",
                                           "Montique_InstrumentStudy_RpmNeedle"}]
        additions += [obj for obj in bpy.data.objects
                      if _is_v9_fixed_detail(obj, lod)]
    return sorted(set(additions), key=lambda obj: obj.name)


def _join_static_hull() -> list[bpy.types.Object]:
    hulls = [bpy.data.objects[f"Montique_LOD{lod}"] for lod in range(5)]
    for lod, hull in enumerate(hulls):
        source_parts = _static_additions(lod)
        additions = [_copy_world_mesh(part, lod) for part in source_parts]
        if additions:
            bpy.ops.object.select_all(action="DESELECT")
            hull.hide_set(False)
            hull.select_set(True)
            for addition in additions:
                addition.hide_set(False)
                addition.select_set(True)
            bpy.context.view_layer.objects.active = hull
            bpy.ops.object.join()
        compact_materials(hull)
        hull["montique_production_stage_version"] = PRODUCTION_STAGE_VERSION
        hull["montique_production_static_additions"] = len(source_parts)
    return hulls


def _prepare_exterior_finishes(hulls: list[bpy.types.Object]) -> None:
    """Add the split exterior finishes and move the aft work deck's own UV map
    into the first UV set, which its game material samples."""
    for name in EXTERIOR_FINISHES:
        if bpy.data.materials.new(name).name != name:
            raise RuntimeError(f"Canonical source already has a material named {name}")
    for hull in hulls:
        mesh = hull.data
        slots = {index for index, material in enumerate(mesh.materials)
                 if material.name == AFT_DECK_MATERIAL}
        if not slots:
            continue
        source = mesh.uv_layers[AFT_DECK_UV].data
        target = mesh.uv_layers[0].data
        for poly in mesh.polygons:
            if poly.material_index in slots:
                for loop in poly.loop_indices:
                    target[loop].uv = source[loop].uv


def _runtime_material(name: str) -> str:
    if (name in HULL_MATERIALS or name == "Montique_WheelWood"
            or name in COLLISION_ONLY_MATERIALS):
        return name
    result = GAME_MATERIAL_REMAP.get(name)
    if result is None:
        raise RuntimeError(f"No explicit game-material fallback for {name}")
    if result not in HULL_MATERIALS and result != "Montique_WheelWood":
        raise RuntimeError(f"Material fallback is not a current game material: {name} -> {result}")
    return result


def _remap_materials(objects: Iterable[bpy.types.Object]) -> None:
    for obj in objects:
        if obj.type != "MESH":
            continue
        for index, material in enumerate(obj.data.materials):
            if material is None:
                raise RuntimeError(f"{obj.name} has an empty material slot")
            target = _runtime_material(material.name)
            replacement = bpy.data.materials.get(target)
            if replacement is None:
                raise RuntimeError(f"Canonical source lacks fallback material {target}")
            obj.data.materials[index] = replacement
        compact_materials(obj)


def _detach_images() -> list[tuple[bpy.types.ShaderNodeTexImage, bpy.types.Image]]:
    images = [(node, node.image) for material in bpy.data.materials
              if material.use_nodes for node in material.node_tree.nodes
              if node.type == "TEX_IMAGE" and node.image]
    for node, _image in images:
        node.image = None
    return images


def _export_fbx(path: Path, objects: Iterable[bpy.types.Object], *,
                animation: bool = False, include_empties: bool = False,
                frame_range: tuple[int, int] | None = None) -> None:
    if bpy.data.filepath:
        raise RuntimeError("FBX export must precede saving any local .blend")
    if path.suffix.lower() == ".xob":
        raise ValueError("This offline stager never writes XOBs")
    objects = list(objects)
    if not objects:
        raise RuntimeError(f"No objects selected for {path.name}")
    bpy.ops.object.select_all(action="DESELECT")
    for obj in objects:
        obj.hide_set(False)
        obj.select_set(True)
    bpy.context.view_layer.objects.active = objects[0]
    path.parent.mkdir(parents=True, exist_ok=True)
    old_range = (bpy.context.scene.frame_start, bpy.context.scene.frame_end)
    if frame_range:
        bpy.context.scene.frame_start, bpy.context.scene.frame_end = frame_range
    images = _detach_images()
    # Blender otherwise writes the wall clock into CreationTimeStamp and uses
    # Python's process-randomized hash() for FBX object IDs. Keep the bundled
    # exporter untouched on disk and patch only this process for the call.
    import io_scene_fbx.export_fbx_bin as export_fbx_bin
    import io_scene_fbx.fbx_utils as fbx_utils
    original_header = export_fbx_bin.fbx_header_elements
    original_key_to_uuid = fbx_utils._key_to_uuid

    def fixed_header(root: Any, scene_data: Any, time: Any = None) -> Any:
        return original_header(root, scene_data, FIXED_FBX_HEADER_TIME)

    def stable_key_to_uuid(uuids: dict[Any, Any], key: Any) -> Any:
        if isinstance(key, int) and 0 <= key < 2**63:
            value = key
        else:
            digest = hashlib.sha256(repr(key).encode("utf-8")).digest()
            value = int.from_bytes(digest[:8], "big") & ((1 << 63) - 1)
            if value == 0:
                value = 1
        while value in uuids:
            value = 1 if value == (1 << 63) - 1 else value + 1
        return fbx_utils.UUID(value)

    export_fbx_bin.fbx_header_elements = fixed_header
    fbx_utils._key_to_uuid = stable_key_to_uuid
    try:
        bpy.ops.export_scene.fbx(
            filepath=str(path), use_selection=True,
            object_types={"MESH", "EMPTY"} if include_empties else {"MESH"},
            path_mode="STRIP", add_leaf_bones=False, use_custom_props=True,
            use_mesh_modifiers=True, bake_anim=animation,
            bake_anim_use_all_actions=False, bake_anim_use_nla_strips=False,
            bake_anim_force_startend_keying=True, bake_anim_step=1.0,
            bake_anim_simplify_factor=0.0,
        )
    finally:
        export_fbx_bin.fbx_header_elements = original_header
        for node, image in images:
            node.image = image
        fbx_utils._key_to_uuid = original_key_to_uuid
        bpy.context.scene.frame_start, bpy.context.scene.frame_end = old_range


def _prepare_outer_door() -> list[bpy.types.Object]:
    doors = [bpy.data.objects[f"Montique_Door_LOD{lod}"] for lod in range(4)]
    pivot = doors[0].location.copy()
    if any((door.location - pivot).length > 1e-5 for door in doors):
        raise RuntimeError("Outer door LOD pivots disagree")
    for door in doors:
        door.location = (0, 0, 0)
        door.rotation_mode = "XYZ"
        door.rotation_euler = (0, 0, 0)
        # Preserve the accepted 1/30/60 hinge action.
        door["montique_production_stage_version"] = PRODUCTION_STAGE_VERSION
    return doors


def _prepare_wheel() -> list[bpy.types.Object]:
    wheels = [bpy.data.objects[f"Montique_Wheel_LOD{lod}"] for lod in range(4)]
    pivot = wheels[0].location.copy()
    scale = list(wheels[0].scale)
    if any((wheel.location - pivot).length > 1e-5 for wheel in wheels):
        raise RuntimeError("Wheel LOD pivots disagree")
    if any(any(abs(wheel.scale[axis] - scale[axis]) > 1e-5 for axis in range(3))
           for wheel in wheels):
        raise RuntimeError("Wheel LOD scales disagree")
    scale_matrix = Matrix.Diagonal((*scale, 1.0))
    for wheel in wheels:
        # Bake the accepted 0.72 ergonomics scale into local vertices.  XOB
        # import then sees an identity node transform and a pivot at the origin.
        wheel.data.transform(scale_matrix)
        wheel.data.update()
        wheel.scale = (1, 1, 1)
        wheel.location = (0, 0, 0)
        wheel.rotation_mode = "XYZ"
        wheel.rotation_euler = (0, 0, 0)
        # Preserve the accepted 90/120/150 steering action.
        wheel["montique_production_stage_version"] = PRODUCTION_STAGE_VERSION
    return wheels


def _prepare_hatch() -> list[bpy.types.Object]:
    """The companionway hatch's port leaf, its collider over the whole closed
    opening, and its fold leaf, each about its own hinge and turned so that the
    hinge, the boat's fore-and-aft axis, is the part's up axis, about which a
    door turns.  The leaves are authored at their hinges, closed at frame 1."""
    turn = Matrix.Rotation(math.pi / 2, 4, "X")
    leaves = [bpy.data.objects[name] for name in HATCH_LEAVES]
    parts = []
    for leaf, name in zip(leaves, ("Montique_CompanionwayHatch_LOD0",
                                   "Montique_CompanionwayHatchFold_LOD0")):
        mesh = leaf.data.copy()
        mesh.transform(turn)
        part = bpy.data.objects.new(name, mesh)
        bpy.context.scene.collection.objects.link(part)
        parts.append(part)
    fold = bpy.data.objects[HATCH_HINGES[1]].location.x
    port = [vertex.co for vertex in leaves[0].data.vertices]
    folded = [vertex.co for vertex in leaves[1].data.vertices]
    low = Vector((min(v.x for v in port), min(v.y for v in port + folded),
                  min(v.z for v in port + folded)))
    high = Vector((fold + max(v.x for v in folded), max(v.y for v in port + folded), 0.0))
    bm = bmesh.new()
    bmesh.ops.create_cube(bm, size=1.0)
    for vertex in bm.verts:
        vertex.co = Vector([low[axis] + (vertex.co[axis] + 0.5) * (high[axis] - low[axis])
                            for axis in range(3)])
    mesh = bpy.data.meshes.new("UCX_MontiqueHatch")
    bm.to_mesh(mesh)
    bm.free()
    mesh.transform(turn)
    mesh.materials.append(bpy.data.materials.get(HATCH_COLLIDER_MATERIAL)
                          or bpy.data.materials.new(HATCH_COLLIDER_MATERIAL))
    collider = bpy.data.objects.new("UCX_MontiqueHatch", mesh)
    bpy.context.scene.collection.objects.link(collider)
    collider["usage"] = "VehicleSimple"
    for obj in [*parts, collider]:
        obj["montique_production_stage_version"] = PRODUCTION_STAGE_VERSION
    return [*parts, collider]


def _fire_face(name: str, points: list[tuple[float, float, float]],
               quads: list[tuple[int, ...]]) -> bpy.types.Object:
    """A FireGeo sheet of the cabin-wall game material, facing local -Y, the
    outside of the closed door and hatch. Only projectiles and traces meet it."""
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata(points, [], quads)
    for poly in mesh.polygons:
        if poly.normal.y > 0:
            poly.flip()
    mesh.materials.append(bpy.data.materials.get(WALL_NAME)
                          or bpy.data.materials.new(WALL_NAME))
    if mesh.validate(verbose=False):
        raise RuntimeError(f"{name} built an invalid mesh")
    mesh.update()
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    obj["usage"] = "FireGeo"
    return obj


def _leaf_fire_face(name: str, leaf: bpy.types.Object) -> bpy.types.Object:
    """A sheet over a hatch leaf at its mid-thickness."""
    coords = [vertex.co for vertex in leaf.data.vertices]
    x0, x1 = min(c.x for c in coords), max(c.x for c in coords)
    z0, z1 = min(c.z for c in coords), max(c.z for c in coords)
    y = (min(c.y for c in coords) + max(c.y for c in coords)) / 2
    return _fire_face(name, [(x0, y, z0), (x1, y, z0), (x1, y, z1), (x0, y, z1)],
                      [(0, 1, 2, 3)])


def _door_fire_face(door: bpy.types.Object, pane: bpy.types.Object) -> bpy.types.Object:
    """A sheet over the door leaf in its mid-plane, open at the window, whose
    pane has a fire collider of its own."""
    leaf = [vertex.co for vertex in door.data.vertices]
    window = [vertex.co for vertex in pane.data.vertices]
    x0, x1 = min(c.x for c in leaf), min(max(c.x for c in leaf), 0.0)
    z0, z1 = min(c.z for c in leaf), max(c.z for c in leaf)
    wx0, wx1 = min(c.x for c in window), max(c.x for c in window)
    wz0, wz1 = min(c.z for c in window), max(c.z for c in window)
    assert x0 < wx0 < wx1 < x1 and z0 < wz0 < wz1 < z1, (x0, x1, z0, z1, wx0, wx1, wz0, wz1)
    points = [(x0, 0.0, z0), (x1, 0.0, z0), (x1, 0.0, z1), (x0, 0.0, z1),
              (wx0, 0.0, wz0), (wx1, 0.0, wz0), (wx1, 0.0, wz1), (wx0, 0.0, wz1)]
    return _fire_face("UTM_MontiqueDoorFire", points,
                      [(0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7)])


def _window_pane(center: Vector, normal: Vector) -> str:
    x, y, z = center
    side = "Port" if x < 0 else "Starboard"
    if abs(y + 1.925) < 0.01:
        return "AftPort"
    if normal.z > 0.4:
        return f"Windshield{side}"
    if z < 1.75 and y > 1.8:
        return f"Porthole{side}" + ("Aft" if y < 2.6 else "Forward")
    if abs(x) > 1.7:
        return side + ("Aft" if y < -0.85 else "Middle" if y < 0.05 else "Forward")
    raise RuntimeError(f"Glass face at {tuple(center)} is in no known window")


def _window_face_ids(obj: bpy.types.Object) -> set[int]:
    mesh = obj.data
    return {poly.index for poly in mesh.polygons
            if mesh.materials[poly.material_index].name in WINDOW_GLASS_MATERIALS}


def _extract_pane(source: bpy.types.Object, face_ids: set[int],
                  name: str) -> bpy.types.Object:
    bpy.context.view_layer.update()
    if any(abs(a - b) > 1e-6 for row, identity in zip(source.matrix_world, Matrix.Identity(4))
           for a, b in zip(row, identity)):
        raise RuntimeError(f"{source.name} is not at the model origin")
    pane = bpy.data.objects.new(f"Montique_Window_{name}_LOD0", source.data.copy())
    bpy.context.scene.collection.objects.link(pane)
    retain_faces(pane, face_ids, keep=True)
    compact_materials(pane)
    uv_layers = pane.data.uv_layers
    for layer in list(uv_layers)[1:]:
        uv_layers.remove(layer)
    pane["montique_production_stage_version"] = PRODUCTION_STAGE_VERSION
    return pane


def _split_windows(hulls: list[bpy.types.Object],
                   doors: list[bpy.types.Object]) -> list[bpy.types.Object]:
    """Move every window pane out of the visual LODs into its own mesh.

    Hull panes keep model coordinates; the door pane keeps the door's.
    """
    mesh = hulls[0].data
    by_pane: dict[str, set[int]] = {name: set() for name in WINDOW_PANES}
    for index in _window_face_ids(hulls[0]):
        poly = mesh.polygons[index]
        by_pane[_window_pane(poly.center, poly.normal)].add(index)
    by_pane[DOOR_WINDOW_PANE] = _window_face_ids(doors[0])
    empty = [name for name, faces in by_pane.items() if not faces]
    if empty:
        raise RuntimeError(f"Window panes without glass: {empty}")
    panes = [_extract_pane(doors[0] if name == DOOR_WINDOW_PANE else hulls[0],
                           faces, name)
             for name, faces in by_pane.items()]
    for obj in [*hulls, *doors]:
        glass = _window_face_ids(obj)
        if glass:
            retain_faces(obj, glass, keep=False)
            compact_materials(obj)
    return panes


def _light_face_ids(obj: bpy.types.Object) -> dict[str, set[int]]:
    mesh = obj.data
    by_part: dict[str, set[int]] = {name: set() for name in LIGHT_PARTS}
    for poly in mesh.polygons:
        material = mesh.materials[poly.material_index].name
        for name, materials in LIGHT_PARTS.items():
            if material in materials:
                by_part[name].add(poly.index)
    return by_part


def _split_lights(hulls: list[bpy.types.Object]) -> dict[str, list[bpy.types.Object]]:
    """Move every lit lens out of the visual LODs into its light part's LODs.

    The parts keep model coordinates.
    """
    parts: dict[str, list[bpy.types.Object]] = {name: [] for name in LIGHT_PARTS}
    for lod, hull in enumerate(hulls):
        by_part = _light_face_ids(hull)
        for name, faces in by_part.items():
            if not faces:
                continue
            if len(parts[name]) != lod:
                raise RuntimeError(f"{name} has no lens in LOD{len(parts[name])}")
            part = bpy.data.objects.new(f"{name}_LOD{lod}", hull.data.copy())
            bpy.context.scene.collection.objects.link(part)
            retain_faces(part, faces, keep=True)
            compact_materials(part)
            for layer in list(part.data.uv_layers)[1:]:
                part.data.uv_layers.remove(layer)
            part["montique_production_stage_version"] = PRODUCTION_STAGE_VERSION
            parts[name].append(part)
        lit = set().union(*by_part.values())
        if lit:
            retain_faces(hull, lit, keep=False)
            compact_materials(hull)
    empty = [name for name, lods in parts.items() if not lods]
    if empty:
        raise RuntimeError(f"Light parts without lenses: {empty}")
    return parts


def _pane_frame(pane: bpy.types.Object) -> tuple[Any, ...]:
    """Return the pane's plane, its convex outline in that plane, and the
    affine fit of its UVs, which every derived vertex reuses."""
    mesh = pane.data
    reference = max(mesh.polygons, key=lambda poly: poly.area).normal
    front = [poly for poly in mesh.polygons if poly.normal.dot(reference) > 0]
    two_sided = len(front) != len(mesh.polygons)
    normal = sum((poly.normal * poly.area for poly in front), Vector()).normalized()
    across = Vector((0, 0, 1)).cross(normal)
    u = across.normalized() if across.length > 1e-3 else Vector((1, 0, 0))
    v = normal.cross(u)
    vertices = sorted({index for poly in front for index in poly.vertices})
    origin = sum((mesh.vertices[i].co for i in vertices), Vector()) / len(vertices)
    points = sorted({(round((mesh.vertices[i].co - origin).dot(u), 5),
                      round((mesh.vertices[i].co - origin).dot(v), 5))
                     for i in vertices})

    def cross(o: tuple, a: tuple, b: tuple) -> float:
        return (a[0] - o[0]) * (b[1] - o[1]) - (a[1] - o[1]) * (b[0] - o[0])

    lower: list[tuple[float, float]] = []
    upper: list[tuple[float, float]] = []
    for point in points:
        while len(lower) >= 2 and cross(lower[-2], lower[-1], point) <= 0:
            lower.pop()
        lower.append(point)
    for point in reversed(points):
        while len(upper) >= 2 and cross(upper[-2], upper[-1], point) <= 0:
            upper.pop()
        upper.append(point)
    outline = [Vector(point) for point in lower[:-1] + upper[:-1]]
    # Drop the millimetre steps where adjoining glass faces meet the frame.
    simplified = True
    while simplified and len(outline) > 3:
        simplified = False
        for i, point in enumerate(outline):
            before, after = outline[i - 1], outline[(i + 1) % len(outline)]
            turn = (point - before).angle(after - point, 0.0)
            if (point - before).length < 0.003 or turn < math.radians(2):
                del outline[i]
                simplified = True
                break

    uv = mesh.uv_layers[0].data
    rows = []
    targets = []
    for poly in front:
        for loop in poly.loop_indices:
            offset = mesh.vertices[mesh.loops[loop].vertex_index].co - origin
            rows.append((offset.dot(u), offset.dot(v), 1.0))
            targets.append(tuple(uv[loop].uv))
    uv_map = numpy.linalg.lstsq(numpy.array(rows), numpy.array(targets), rcond=None)[0]
    return origin, u, v, normal, outline, two_sided, uv_map


def _pane_mesh(name: str, material: bpy.types.Material, points: list[Vector],
               triangles: list[tuple[int, int, int]], frame: tuple[Any, ...],
               *, two_sided: bool) -> bpy.types.Object:
    uv_map = frame[6]
    faces = list(triangles)
    vertices = list(points)
    if two_sided:
        first = len(vertices)
        vertices += points
        faces += [(first + a, first + c, first + b) for a, b, c in triangles]
    mesh = bpy.data.meshes.new(name)
    mesh.from_pydata([point[:] for point in vertices], [], faces)
    layer = mesh.uv_layers.new(name="UVMap")
    origin, u, v = frame[:3]
    for loop in mesh.loops:
        offset = mesh.vertices[loop.vertex_index].co - origin
        layer.data[loop.index].uv = tuple(
            numpy.array((offset.dot(u), offset.dot(v), 1.0)) @ uv_map)
    mesh.materials.append(material)
    if mesh.validate(verbose=False):
        raise RuntimeError(f"{name} built an invalid mesh")
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    obj["montique_production_stage_version"] = PRODUCTION_STAGE_VERSION
    return obj


def _shattered_pane(pane: bpy.types.Object) -> bpy.types.Object:
    """Build the wreck: a jagged band of glass left along the frame.

    Each outline edge owns the wedge between its corner bisectors, so shards
    from different edges never overlap and none reaches far into the pane.
    """
    frame = _pane_frame(pane)
    origin, u, v, _normal, outline, two_sided, _uv = frame
    rng = random.Random(pane.name)
    centre = sum(outline, Vector((0, 0))) / len(outline)
    count = len(outline)

    def inward(i: int) -> Vector:
        edge = (outline[(i + 1) % count] - outline[i]).normalized()
        return Vector((-edge.y, edge.x))

    def reach(i: int) -> float:
        return 0.4 * (centre - outline[i]).dot(inward(i))

    half_angles = [
        (outline[i - 1] - outline[i]).angle(outline[(i + 1) % count] - outline[i]) / 2
        for i in range(count)]
    rim: list[Vector] = []
    tips: list[Vector] = []
    for i in range(count):
        start, end = outline[i], outline[(i + 1) % count]
        length = (end - start).length
        if count <= 8:
            corner = rng.uniform(0.015, 0.08)
        else:
            # A porthole's short edges get no samples, so its corners
            # alternate to keep the rim jagged.
            corner = rng.uniform(0.012, 0.03) if i % 2 else rng.uniform(0.002, 0.006)
        corner = min(corner, reach(i), reach(i - 1))
        bisector = (inward(i) + inward(i - 1)).normalized()
        rim.append(start)
        tips.append(start + bisector * corner / math.sin(half_angles[i]))
        segments = max(1, round(length / rng.uniform(0.035, 0.065)))
        for j in range(1, segments):
            along = length * (j + rng.uniform(-0.3, 0.3)) / segments
            if j % 2:
                height = (rng.uniform(0.08, 0.14) if rng.random() < 0.12
                          else rng.uniform(0.02, 0.07))
            else:
                height = rng.uniform(0.004, 0.018)
            height = min(height, reach(i),
                         0.95 * along * math.tan(half_angles[i]),
                         0.95 * (length - along) * math.tan(half_angles[(i + 1) % count]))
            point = start + (end - start) * (along / length)
            rim.append(point)
            tips.append(point + inward(i) * height)

    def area(a: Vector, b: Vector, c: Vector) -> float:
        return (b - a).cross(c - a) / 2

    size = len(rim)
    triangles = []
    for i in range(size):
        j = (i + 1) % size
        r0, r1, t0, t1 = i, j, size + i, size + j
        flat = {r0: rim[i], r1: rim[j], t0: tips[i], t1: tips[j]}
        for pair in (((r0, r1, t1), (r0, t1, t0)), ((r0, r1, t0), (r1, t1, t0))):
            if all(area(*(flat[k] for k in tri)) > 1e-9 for tri in pair):
                triangles += pair
                break
        else:
            triangles += [tri for tri in ((r0, r1, t1), (r0, t1, t0))
                          if area(*(flat[k] for k in tri)) > 1e-9]
    points = [origin + u * p.x + v * p.y for p in rim + tips]
    return _pane_mesh(pane.name.replace("_LOD0", "_dst_LOD0"),
                      pane.data.materials[0], points, triangles, frame,
                      two_sided=two_sided)


def _pane_collider(pane: bpy.types.Object) -> bpy.types.Object:
    origin, u, v, normal, outline, _two_sided, _uv = _pane_frame(pane)
    bm = bmesh.new()
    for point in outline:
        for side in (-1, 1):
            bm.verts.new(origin + u * point.x + v * point.y
                         + normal * side * WINDOW_COLLIDER_HALF_THICKNESS)
    bmesh.ops.convex_hull(bm, input=list(bm.verts))
    name = "UTM_" + pane.name.removesuffix("_LOD0")
    mesh = bpy.data.meshes.new(name)
    bm.to_mesh(mesh)
    bm.free()
    material = (bpy.data.materials.get(WINDOW_COLLIDER_MATERIAL)
                or bpy.data.materials.new(WINDOW_COLLIDER_MATERIAL))
    mesh.materials.append(material)
    obj = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(obj)
    obj["usage"] = WINDOW_COLLIDER_USAGE
    return obj


def _polygon_key(
        mesh: bpy.types.Mesh, polygon: bpy.types.MeshPolygon,
        transform: Matrix | None = None) -> tuple[tuple[float, float, float], ...]:
    matrix = transform or Matrix.Identity(4)
    return tuple(sorted(
        tuple(round(value, 5) for value in matrix @ mesh.vertices[index].co)
        for index in polygon.vertices))


def _object_polygon_keys(obj: bpy.types.Object) -> set[tuple[Any, ...]]:
    # Lit lenses are in the light parts, not the staged hull.
    lenses = set().union(*LIGHT_PARTS.values())
    return {
        _polygon_key(obj.data, polygon, obj.matrix_world)
        for polygon in obj.data.polygons
        if obj.data.materials[polygon.material_index].name not in lenses}


def _visual_only_lod0_face_keys() -> dict[str, set[tuple[Any, ...]]]:
    result = {}
    for name in (*NAVIGATION_FIXTURES_LOD0, *SPOTLIGHT_MOUNTS_LOD0):
        obj = bpy.data.objects.get(name)
        if obj is None or obj.type != "MESH":
            raise RuntimeError(f"Canonical source lacks visual-only mesh {name}")
        result[name] = _object_polygon_keys(obj)
    return result


def _exclude_visual_only_collision_faces(
        visual: bpy.types.Object,
        visual_only_keys: dict[str, set[tuple[Any, ...]]]) -> None:
    """Remove exact staged LOD0 visual-only geometry before collision selection."""
    visual_keys: dict[tuple[Any, ...], list[int]] = {}
    for polygon in visual.data.polygons:
        key = _polygon_key(visual.data, polygon)
        visual_keys.setdefault(key, []).append(polygon.index)

    excluded = set()
    for name, keys in visual_only_keys.items():
        missing = keys - set(visual_keys)
        if missing:
            raise RuntimeError(
                f"Visual-only geometry absent from collision input: {name} "
                f"missing={len(missing)}")
        ambiguous = [key for key in keys if len(visual_keys[key]) != 1]
        if ambiguous:
            raise RuntimeError(
                f"Visual-only geometry is ambiguous in collision input: "
                f"{name} keys={len(ambiguous)}")
        excluded.update(visual_keys[key][0] for key in keys)
    retain_faces(visual, excluded, keep=False)


def _stage_collision(
        visual_fbx: Path, collision_fbx: Path,
        visual_only_keys: dict[str, set[tuple[Any, ...]]]) -> None:
    bpy.ops.wm.read_factory_settings(use_empty=True)
    visual = import_staged_hull(visual_fbx)
    _exclude_visual_only_collision_faces(visual, visual_only_keys)
    geometry = append_object(ARMA_SOURCE, "Geometry")
    utm = make_trimesh(visual)
    keels = [make_convex(f"UCX_keel_{name}", points)
             for name, points in zip(("aft", "mid", "bow"),
                                     source_hull_components(geometry))]
    stair_supports = make_stair_supports()
    engine = make_engine_collider()
    anchor = make_bounds_anchor()
    shell = make_shell(visual)
    bpy.data.objects.remove(visual, do_unlink=True)
    bpy.data.objects.remove(geometry, do_unlink=True)
    bpy.data.orphans_purge(do_recursive=True)
    _export_fbx(collision_fbx, [anchor, utm, *keels, *stair_supports, engine,
                                *make_doorway_fire_view(), shell])


def _export_gauge_needle(output: Path) -> None:
    """Level the authored needle and point it along +Y (Enfusion +Z)."""
    source = bpy.data.objects["Montique_InstrumentStudy_FuelNeedle"]
    needle = source.copy()
    needle.data = source.data.copy()
    bpy.context.scene.collection.objects.link(needle)
    level = Matrix.Rotation(-math.radians(23.9625), 3, "X") @ source.matrix_world.to_3x3()
    tip = max((level @ vertex.co for vertex in source.data.vertices),
              key=lambda v: v.x * v.x + v.y * v.y)
    needle.data.transform((Matrix.Rotation(math.atan2(tip.x, tip.y), 3, "Z") @ level).to_4x4())
    needle.matrix_world = Matrix.Identity(4)
    needle.name = "Montique_GaugeNeedle_LOD0"
    _remap_materials([needle])
    _export_fbx(output / "Montique_GaugeNeedle.fbx", [needle])
    bpy.data.objects.remove(needle, do_unlink=True)


def main() -> None:
    args = _args()
    output = _validate_output_dir(args.output_dir)
    _load_canonical_source()
    _export_gauge_needle(output)
    running_gear = _prepare_running_gear()

    hulls = _join_static_hull()
    doors = _prepare_outer_door()
    panes = _split_windows(hulls, doors)
    lights = _split_lights(hulls)
    _prepare_exterior_finishes(hulls)
    _remap_materials(hulls)
    hull_game_path = output / HULL_GAME
    _export_fbx(hull_game_path, hulls)
    for name, parts in lights.items():
        _remap_materials(parts)
        _export_fbx(output / LIGHT_DIRECTORY / f"{name}.fbx", parts)

    door_collider = bpy.data.objects["UCX_MontiqueDoor"]
    trim_door_leaf_collider(door_collider)
    _remap_materials([*doors, door_collider])
    door_pane = bpy.data.objects[f"Montique_Window_{DOOR_WINDOW_PANE}_LOD0"]
    _export_fbx(output / DOOR_GAME,
                [*doors, door_collider, _door_fire_face(doors[0], door_pane)],
                animation=True, frame_range=(1, 60))

    wheels = _prepare_wheel()
    _remap_materials(wheels)
    _export_fbx(output / WHEEL_GAME, wheels, animation=True,
                frame_range=(90, 150))

    for identifier, contract in RUNNING_GEAR.items():
        objects = running_gear[identifier]
        _remap_materials(objects)
        _export_fbx(output / contract["output"], objects)

    # The pennant's mesh is authored about the pole axis; its slot places it.
    pennant = [bpy.data.objects[name] for name in PENNANT_LODS]
    for obj in pennant:
        obj.location = (0, 0, 0)
        obj["montique_production_stage_version"] = PRODUCTION_STAGE_VERSION
    _remap_materials(pennant)
    _export_fbx(output / PENNANT, pennant)

    hatch, fold, hatch_collider = _prepare_hatch()
    _remap_materials([hatch, fold, hatch_collider])
    _export_fbx(output / HATCH, [hatch, hatch_collider,
                                 _leaf_fire_face("UTM_MontiqueHatchFire", hatch)])
    _export_fbx(output / HATCH_FOLD, [fold, _leaf_fire_face("UTM_MontiqueHatchFoldFire", fold)])

    for pane in panes:
        wreck = _shattered_pane(pane)
        collider = _pane_collider(pane)
        _remap_materials([pane, wreck, collider])
        name = pane.name.removesuffix("_LOD0")
        _export_fbx(output / WINDOW_DIRECTORY / f"{name}.fbx", [pane, collider])
        _export_fbx(output / WINDOW_DIRECTORY / f"{name}_dst.fbx", [wreck])

    _stage_collision(hull_game_path, output / COLLISION,
                     _visual_only_lod0_face_keys())


if __name__ == "__main__":
    main()
