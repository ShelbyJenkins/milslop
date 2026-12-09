"""Build authored Blender mounts, animated Fab feather cloth, and a checker texture.

Run in background Blender with the source ZIP after --.
Source: https://www.fab.com/listings/a88bf093-ddfe-44e6-8e5b-3ef0cede7e91
"""

import os
import math
import sys
import tempfile
import zipfile
from pathlib import Path

import bpy
import bmesh
import numpy as np
from mathutils import Matrix, Vector


project = Path(__file__).resolve().parents[1] / 'addon'
source_zip = Path(sys.argv[sys.argv.index('--') + 1])
asset_dir = project / 'Assets/Props/FinishFlags'
data_dir = asset_dir / 'Data'
data_dir.mkdir(parents=True, exist_ok=True)

temporary_root = project.parents[3] / 'tmp'
temporary_root.mkdir(exist_ok=True)
with tempfile.TemporaryDirectory(prefix='ms-finish-flags-', dir=temporary_root) as temp_dir:
    source_blend = Path(temp_dir) / 'flags.blend'
    with zipfile.ZipFile(source_zip) as archive:
        source_blend.write_bytes(archive.read('source/flags.blend'))
    bpy.ops.wm.open_mainfile(filepath=str(source_blend))
    os.chdir(project)

image = bpy.data.images.new('MS_FinishFlag_Checkers_BCR', width=512, height=512, alpha=True)
rows, columns = np.indices((512, 512))
pixels = np.ones((512, 512, 4), dtype=np.float32)
pixels[:, :, :3] = np.where(((rows // 64 + columns // 64) % 2)[:, :, None], 0.94, 0.045)
pixels[:, :, 3] = 0.9
image.pixels.foreach_set(pixels.ravel())
image.filepath_raw = str(data_dir / 'MS_FinishFlag_Checkers_BCR.tif')
image.file_format = 'TIFF'
image.save()

materials = {}
for name, color, metalness, roughness in (
    ('MS_FinishFlag_Metal', (0.18, 0.19, 0.20, 1), 0.7, 0.65),
    ('MS_FinishFlag_Concrete', (0.28, 0.28, 0.28, 1), 0.0, 0.95),
):
    material = bpy.data.materials.new(name)
    material.use_nodes = True
    shader = material.node_tree.nodes['Principled BSDF']
    shader.inputs['Base Color'].default_value = color
    shader.inputs['Metallic'].default_value = metalness
    shader.inputs['Roughness'].default_value = roughness
    materials[name] = material

for variant in ('Rectangular', 'Feather'):
    with bpy.data.libraries.load(str(asset_dir / 'MS_FinishFlag_Mounts.blend')) as (available, loaded):
        loaded.collections = [f'MS_FinishFlag_{variant}_Source']
    source_collection = loaded.collections[0]
    bpy.context.scene.collection.children.link(source_collection)
    export_objects = []
    for lod in (0, 1):
        parts = []
        for source in source_collection.objects:
            if lod == 1:
                if source.type == 'CURVE':
                    source.data.resolution_u = 8
                    source.data.bevel_resolution = 1
                for modifier in source.modifiers:
                    if modifier.type == 'BEVEL':
                        modifier.segments = 1
            bpy.context.view_layer.update()
            evaluated = source.evaluated_get(bpy.context.evaluated_depsgraph_get())
            mesh = bpy.data.meshes.new_from_object(evaluated, preserve_all_data_layers=True, depsgraph=bpy.context.evaluated_depsgraph_get())
            mesh.transform(source.matrix_world)
            topology = bmesh.new()
            topology.from_mesh(mesh)
            if source.type == 'CURVE':
                bmesh.ops.remove_doubles(topology, verts=list(topology.verts), dist=0.000001)
                topology.to_mesh(mesh)
            assert all(edge.is_manifold for edge in topology.edges), source.name
            assert topology.calc_volume(signed=True) > 0, source.name
            topology.free()
            if source.type == 'CURVE':
                for polygon in mesh.polygons:
                    polygon.use_smooth = len(polygon.vertices) == 4
            obj = bpy.data.objects.new(f'{source.name}_export', mesh)
            bpy.context.collection.objects.link(obj)
            obj.data.materials.clear()
            material_name = 'MS_FinishFlag_Metal'
            if source.data.materials[0].name.startswith('MS_FinishFlag_Concrete'):
                material_name = 'MS_FinishFlag_Concrete'
            obj.data.materials.append(materials[material_name])
            if material_name == 'MS_FinishFlag_Metal':
                mesh.update()
                uv_layer = mesh.uv_layers.active or mesh.uv_layers.new(name='UVMap')
                if source.type == 'CURVE':
                    rings = {}
                    for polygon in mesh.polygons:
                        if len(polygon.vertices) == 4:
                            for loop in polygon.loop_indices:
                                ring = round(uv_layer.data[loop].uv.x, 6)
                                rings.setdefault(ring, set()).add(mesh.loops[loop].vertex_index)
                    distances = {}
                    previous_center = None
                    distance = 0.0
                    for ring, vertices in sorted(rings.items()):
                        center = sum((mesh.vertices[index].co for index in vertices), Vector()) / len(vertices)
                        if previous_center is not None:
                            distance += (center - previous_center).length
                        distances[ring] = distance
                        previous_center = center
                for polygon in mesh.polygons:
                    positions = [mesh.vertices[mesh.loops[loop].vertex_index].co for loop in polygon.loop_indices]
                    if source.type == 'CURVE' and len(polygon.vertices) == 4:
                        coordinates = [(uv_layer.data[loop].uv.y * math.tau * source.data.bevel_depth,
                                        distances[round(uv_layer.data[loop].uv.x, 6)]) for loop in polygon.loop_indices]
                    elif source.type == 'MESH' and 'pole' in source.name.lower() and abs(polygon.normal.z) < 0.9:
                        angles = [math.atan2(point.y - source.location.y, point.x - source.location.x) for point in positions]
                        if max(angles) - min(angles) > math.pi:
                            angles = [angle + math.tau if angle < 0 else angle for angle in angles]
                        coordinates = [(angle * source.dimensions.x * 0.5, point.z) for angle, point in zip(angles, positions)]
                    else:
                        normal_axis = max(range(3), key=lambda axis: abs(polygon.normal[axis]))
                        u_axis, v_axis = [axis for axis in range(3) if axis != normal_axis]
                        coordinates = [(point[u_axis], point[v_axis]) for point in positions]
                    for loop, (u, v) in zip(polygon.loop_indices, coordinates):
                        uv_layer.data[loop].uv = (u * 2, v * 2)
            bpy.ops.object.select_all(action='DESELECT')
            obj.select_set(True)
            bpy.context.view_layer.objects.active = obj
            for polygon in obj.data.polygons:
                polygon.material_index = 0
            parts.append(obj)
        bpy.ops.object.select_all(action='DESELECT')
        for obj in parts:
            obj.select_set(True)
        bpy.context.view_layer.objects.active = parts[0]
        bpy.ops.object.join()
        combined = bpy.context.object
        combined.name = f'MS_FinishFlag_{variant}_LOD{lod}'
        combined.data.name = combined.name
        combined.matrix_world.identity()
        combined.data.calc_loop_triangles()
        print(f'{combined.name}: {len(combined.data.loop_triangles)} triangles')
        export_objects.append(combined)
    bpy.ops.object.select_all(action='DESELECT')
    for obj in export_objects:
        obj.select_set(True)
    bpy.context.view_layer.objects.active = export_objects[0]
    bpy.ops.export_scene.fbx(
        filepath=str(asset_dir / f'MS_FinishFlag_{variant}.fbx'),
        use_selection=True, object_types={'MESH'},
        axis_forward='-Z', axis_up='Y',
        apply_scale_options='FBX_SCALE_UNITS', bake_space_transform=True,
        mesh_smooth_type='FACE', use_custom_props=True,
        add_leaf_bones=False, bake_anim=False, path_mode='STRIP',
    )
    for obj in export_objects:
        bpy.data.objects.remove(obj, do_unlink=True)
    for obj in list(source_collection.objects):
        bpy.data.objects.remove(obj, do_unlink=True)
    bpy.data.collections.remove(source_collection)

source = bpy.data.objects['flag3cloth']
pole = bpy.data.objects['flag3']
base = bpy.data.objects['flag3carcas']
floor = min((base.matrix_world @ Vector(corner)).z for corner in base.bound_box)
pivot = Vector((pole.location.x, pole.location.y, floor))
mesh = bpy.data.meshes.new_from_object(source.evaluated_get(bpy.context.evaluated_depsgraph_get()), preserve_all_data_layers=True, depsgraph=bpy.context.evaluated_depsgraph_get())
mesh.transform(Matrix.Translation(-pivot) @ source.matrix_world)
cloth = bpy.data.objects.new('MS_FinishFlag_FeatherCloth_LOD0', mesh)
bpy.context.collection.objects.link(cloth)
mesh.materials.clear()
mesh.materials.append(bpy.data.materials.new('Flag_1_2'))
uvs = np.zeros((len(mesh.vertices), 2))
edge_counts = {}
for polygon in mesh.polygons:
    polygon.material_index = 0
    for loop in polygon.loop_indices:
        uvs[mesh.loops[loop].vertex_index] = mesh.uv_layers.active.data[loop].uv
    for edge in polygon.edge_keys:
        edge_counts[edge] = edge_counts.get(edge, 0) + 1
uvs = (uvs - uvs.min(axis=0)) / np.ptp(uvs, axis=0)
boundary = {index for edge, count in edge_counts.items() if count == 1 for index in edge}
anchors = [index for index in boundary if uvs[index, 0] < 0.001 or (uvs[index, 1] > 0.78 and uvs[index, 0] < 0.999) or uvs[index, 1] > 0.999]
positions = np.array([vertex.co[:] for vertex in mesh.vertices])
anchor_distance = np.linalg.norm(positions[:, None, :] - positions[anchors][None, :, :], axis=2).min(axis=1)
freedom = np.clip(anchor_distance / 0.28, 0, 1)
freedom = freedom * freedom * (3 - 2 * freedom)

armature = bpy.data.armatures.new('MS_FeatherRig')
rig = bpy.data.objects.new('Armature', armature)
bpy.context.collection.objects.link(rig)
bpy.ops.object.select_all(action='DESELECT')
rig.select_set(True)
bpy.context.view_layer.objects.active = rig
bpy.ops.object.mode_set(mode='EDIT')
root_bone = armature.edit_bones.new('i_feather_root')
root_bone.head, root_bone.tail = (0, 0, 0), (0, 0.1, 0)
for row in range(9):
    for column in range(3):
        bone = armature.edit_bones.new(f'i_feather_{row}_{column}')
        bone.head, bone.tail = (0, 0, 0), (0, 0.1, 0)
        bone.parent = root_bone
bpy.ops.object.mode_set(mode='OBJECT')
for bone in armature.bones:
    cloth.vertex_groups.new(name=bone.name)
for index, (u, v) in enumerate(uvs):
    x, y = u * 2, v * 8
    column, row = min(int(x), 1), min(int(y), 7)
    a, b = x - column, y - row
    if a + b <= 1:
        weights = ((row, column, 1-a-b), (row, column+1, a), (row+1, column, b))
    else:
        weights = ((row+1, column+1, a+b-1), (row+1, column, 1-a), (row, column+1, 1-b))
    cloth.vertex_groups['i_feather_root'].add([index], float(1-freedom[index]), 'REPLACE')
    for bone_row, bone_column, weight in weights:
        if weight > 0:
            cloth.vertex_groups[f'i_feather_{bone_row}_{bone_column}'].add([index], float(weight * freedom[index]), 'REPLACE')
skin = cloth.modifiers.new('Feather waving', 'ARMATURE')
skin.object = rig
cloth.parent = rig
lod = cloth.copy()
lod.data = cloth.data.copy()
lod.name = 'MS_FinishFlag_FeatherCloth_LOD1'
bpy.context.collection.objects.link(lod)
bpy.context.view_layer.objects.active = lod
simplify = lod.modifiers.new('Distance geometry', 'DECIMATE')
simplify.ratio = 0.5
bpy.ops.object.modifier_apply(modifier=simplify.name)
bpy.ops.object.select_all(action='DESELECT')
for obj in (rig, cloth, lod):
    obj.select_set(True)
bpy.context.view_layer.objects.active = rig
bpy.ops.export_scene.fbx(
    filepath=str(asset_dir / 'MS_FinishFlag_FeatherCloth.fbx'),
    use_selection=True, object_types={'MESH', 'ARMATURE'},
    axis_forward='-Z', axis_up='Y', apply_scale_options='FBX_SCALE_UNITS',
    mesh_smooth_type='FACE', add_leaf_bones=False, use_armature_deform_only=True,
    bake_anim=False, path_mode='STRIP',
)

animation = ['$animation "" {', ' #version 1.0', ' #fps 30', ' #numFrames 120', ' $node "i_feather_root" {', '  $keys t {', '   $frame 0 120 {', '   }', '  }']
for row in range(9):
    for column in range(3):
        animation.extend([f'  $node "i_feather_{row}_{column}" {{', '   $keys t {'])
        u, v = column / 2, row / 8
        for frame in range(121):
            phase = math.tau * frame / 120
            flutter = u ** 1.4 * (0.13 * math.sin(phase - 3 * math.pi * v + math.pi * u) + 0.035 * math.sin(2 * phase + math.tau * v))
            animation.extend([f'    $frame {frame} {{', f'     #t 0 0 {flutter:.7f}', '    }'])
        animation.extend(['   }', '  }'])
animation.extend([' }', '}'])
(asset_dir / 'MS_FinishFlag_FeatherWave.txa').write_text('\n'.join(animation) + '\n')
print(f'Feather cloth: {len(mesh.vertices)} vertices, {len(anchors)} pinned edge vertices, {len(armature.bones)} bones')
