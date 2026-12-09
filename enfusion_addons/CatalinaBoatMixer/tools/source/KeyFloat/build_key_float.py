"""Build the boat-key float mesh, textures, FBX and editable Blender scene.

Pass -- --render-previews to also render the inspection PNGs.
"""
import argparse
import math
import sys
from pathlib import Path
import bpy
import bmesh
from mathutils import Matrix, Vector

parser = argparse.ArgumentParser(description=__doc__)
parser.add_argument("--render-previews", action="store_true")
args = parser.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else [])

SOURCE = Path(__file__).resolve().parent
ASSET = SOURCE.parents[2] / "addon/Assets/Vehicles/Boats/Core/KeyFloat"
TEXTURES = SOURCE / "Textures"
ASSET.mkdir(parents=True, exist_ok=True)
TEXTURES.mkdir(parents=True, exist_ok=True)
bpy.ops.object.select_all(action="SELECT")
bpy.ops.object.delete(use_global=False)

def solid_image(name, color, non_color=False):
    image = bpy.data.images.new(name, 64, 64)
    image.generated_color = (*color, 1)
    if non_color:
        image.colorspace_settings.name = "Non-Color"
    image.filepath_raw = str(TEXTURES / f"{name}.png")
    image.file_format = "PNG"
    image.save()
    return image

def srgb_to_linear(channel):
    return channel / 12.92 if channel <= 0.04045 else ((channel + 0.055) / 1.055) ** 2.4

def material(name, base, roughness, metallic, emission=0, texture_base=None):
    # The float uses a neutral source map so Enfusion can tint it in the emat.
    # Its Blender shader multiplies that map by the intended preview color.
    base_img = solid_image(f"KeyFloat_{name}_BaseColor",
                           base if texture_base is None else texture_base)
    rough_img = solid_image(f"KeyFloat_{name}_Roughness", (roughness,)*3, True)
    metal_img = solid_image(f"KeyFloat_{name}_Metallic", (metallic,)*3, True)
    solid_image(f"KeyFloat_{name}_Normal", (0.5, 0.5, 1), True)
    mat = bpy.data.materials.new(name)
    mat.diffuse_color = (*base, 1)
    mat.use_nodes = True
    nodes = mat.node_tree.nodes
    bsdf = nodes.get("Principled BSDF")
    bsdf.inputs["Roughness"].default_value = roughness
    bsdf.inputs["Metallic"].default_value = metallic
    bsdf.inputs["Emission Color"].default_value = (*base, 1)
    bsdf.inputs["Emission Strength"].default_value = emission
    for img, socket in ((base_img, "Base Color"), (rough_img, "Roughness"), (metal_img, "Metallic")):
        node = nodes.new("ShaderNodeTexImage")
        node.image = img
        if socket == "Base Color" and texture_base is not None:
            tint = nodes.new("ShaderNodeMixRGB")
            tint.blend_type = "MULTIPLY"
            tint.inputs[0].default_value = 1
            # Texture samples arrive as linear values after sRGB decoding.
            # Match that conversion so the preview retains its old appearance.
            tint.inputs[1].default_value = (*(srgb_to_linear(v) for v in base), 1)
            mat.node_tree.links.new(node.outputs["Color"], tint.inputs[2])
            mat.node_tree.links.new(tint.outputs[0], bsdf.inputs[socket])
        else:
            mat.node_tree.links.new(node.outputs["Color"], bsdf.inputs[socket])
    return mat

# The user's phosphorescent foam tint, given as sRGB #d2fdb7. Keep the
# rendered material glow modest; the separate prefab light controls the light
# cast onto the dash and is deliberately unaffected by this material setting.
float_color = (210/255, 253/255, 183/255)
float_mat = material("Float", float_color, 0.40, 0.0, 0.025,
                     texture_base=(1, 1, 1))
metal_mat = material("Fittings", (0.68, 0.52, 0.24), 0.28, 0.78)
letter_mat = material("Lettering", (0.025, 0.035, 0.025), 0.85, 0.0)
parts = []
def remember(obj, mat, smooth=True):
    obj.data.materials.clear()
    obj.data.materials.append(mat)
    for poly in obj.data.polygons:
        poly.use_smooth = smooth
    parts.append(obj)
    return obj

# 3 7/8 x 1 1/2 x 7/8 inches. The working geometry is built with its
# front at Blender -Y, then the complete assembly is yawed +90 degrees at
# export. This makes the front face point toward the starboard captain seat.
length, width, thick = 0.098425, 0.0381, 0.022225
radius, bevel = width/2, 0.0032
top, bottom = -0.010, -0.010 - length
center_z = (top + bottom)/2
straight_half = length/2 - radius
top_arc_z, bottom_arc_z = center_z + straight_half, center_z - straight_half
def outline(r):
    points = []
    for i in range(25):
        a = math.pi*i/24
        points.append((r*math.cos(a), top_arc_z + r*math.sin(a)))
    for i in range(1, 25):
        a = math.pi + math.pi*i/24
        points.append((r*math.cos(a), bottom_arc_z + r*math.sin(a)))
    return points

# Quarter-circle bevel between flat broad faces and the full capsule outline.
rings = []
for i in range(7):
    a = math.pi*i/12
    rings.append((-thick/2 + bevel*(1-math.cos(a)),
                  radius-bevel + bevel*math.sin(a)))
rings.append((thick/2-bevel, radius))
for i in range(1,7):
    a = math.pi*i/12
    rings.append((thick/2-bevel + bevel*math.sin(a),
                  radius-bevel + bevel*math.cos(a)))
n = len(outline(radius))
verts = [(x,y,z) for y,r in rings for x,z in outline(r)]
faces = [tuple(range(n-1,-1,-1))]
for k in range(len(rings)-1):
    for j in range(n):
        a = k*n+j
        b = k*n+(j+1)%n
        faces.append((a,b,b+n,a+n))
faces.append(tuple(range((len(rings)-1)*n,len(rings)*n)))
mesh = bpy.data.meshes.new("MoldedCapsuleMesh")
mesh.from_pydata(verts, [], faces)
mesh.update()
body = bpy.data.objects.new("MoldedCapsule", mesh)
bpy.context.collection.objects.link(body)
bpy.context.view_layer.objects.active = body

# A planar metal ring sized to cross the entire 22.225 mm
# thickness. Center the bored hole between the ring's lowest point and
# its height where it crosses each broad face.
loop_radius=0.0175
loop_tilt=math.radians(8)
wire_radius=0.0010
hole_radius=0.0052
cross_plane_y=(thick/2)/math.cos(loop_tilt)
lower_at_face=-loop_radius-math.sqrt(loop_radius**2-cross_plane_y**2)
hole_z=(-2*loop_radius+lower_at_face)/2
bpy.ops.mesh.primitive_cylinder_add(vertices=64,radius=hole_radius,depth=thick+0.01,
                                    location=(0,0,hole_z),rotation=(math.pi/2,0,0))
cutter = bpy.context.object
bpy.context.view_layer.objects.active = body
mod = body.modifiers.new("ChainHole","BOOLEAN")
mod.object, mod.operation, mod.solver = cutter, "DIFFERENCE", "EXACT"
bpy.ops.object.modifier_apply(modifier=mod.name)
bpy.data.objects.remove(cutter,do_unlink=True)
bm = bmesh.new()
bm.from_mesh(body.data)
bmesh.ops.recalc_face_normals(bm,faces=bm.faces)
bm.to_mesh(body.data)
bm.free()
remember(body,float_mat)
# Boolean tessellation must not interpolate broad planar face normals into
# the rounded rim. That interpolation makes false ridges through the printing.
for polygon in body.data.polygons:
    polygon.use_smooth = abs(polygon.normal.y) < 0.985

def torus(name, major, minor, location, mat):
    bpy.ops.mesh.primitive_torus_add(major_segments=48,minor_segments=8,
                                    location=location,major_radius=major,
                                    minor_radius=minor,rotation=(math.pi/2,0,0))
    obj=bpy.context.object
    obj.name=name
    return remember(obj,mat)
torus("HoleLipFront",0.00585,0.00055,(0,-thick/2-0.00005,hole_z),float_mat)
torus("HoleLipBack",0.00585,0.00055,(0,thick/2+0.00005,hole_z),float_mat)

# One true circular ring in a single plane, nearly perpendicular to the
# broad faces. Its lower arc enters the front eyelet and exits the back.
# Its upper arc crosses over the float top. The wire is one closed mesh,
# with no bent spur, separate shank, chain or second loop.
def ring_path(a):
    return Vector((loop_radius*math.sin(a)*math.sin(loop_tilt),
                   loop_radius*math.sin(a)*math.cos(loop_tilt),
                   -loop_radius+loop_radius*math.cos(a)))

minimum_clearance=hole_radius
for i in range(4096):
    point=ring_path(2*math.pi*i/4096)
    if point.z < top+wire_radius and abs(point.y) <= thick/2+wire_radius:
        radial=math.hypot(point.x,point.z-hole_z)
        minimum_clearance=min(minimum_clearance,hole_radius-radial-wire_radius)
assert minimum_clearance > 0.0004, f"Ring intersects foam: {minimum_clearance}"
print("RING_HOLE_MIN_CLEARANCE_M",minimum_clearance)
loop_verts,loop_faces=[],[]
loops,sides=128,12
plane_normal=Vector((math.cos(loop_tilt),-math.sin(loop_tilt),0))
for i in range(loops):
    a=2*math.pi*i/loops
    locus=ring_path(a)
    tangent=(ring_path(a+0.0001)-ring_path(a-0.0001)).normalized()
    # Fixed normal of the YZ-like ring plane prevents the tube section from
    # collapsing at the top/bottom, where its tangent is parallel to Y.
    side=plane_normal
    across=tangent.cross(side).normalized()
    for j in range(sides):
        b=2*math.pi*j/sides
        p=locus+wire_radius*(math.cos(b)*side+math.sin(b)*across)
        loop_verts.append(tuple(p))
for i in range(loops):
    for j in range(sides):
        a=i*sides+j
        b=((i+1)%loops)*sides+j
        loop_faces.append((a,b,((i+1)%loops)*sides+(j+1)%sides,i*sides+(j+1)%sides))
loop_mesh=bpy.data.meshes.new("PlanarCircularKeyRingMesh")
loop_mesh.from_pydata(loop_verts,[],loop_faces)
loop_mesh.update()
ring_bm=bmesh.new()
ring_bm.from_mesh(loop_mesh)
ring_boundary_edges=sum(1 for edge in ring_bm.edges if edge.is_boundary)
ring_bm.free()
assert ring_boundary_edges == 0, f"Ring mesh has {ring_boundary_edges} open edges"
print("RING_BOUNDARY_EDGES",ring_boundary_edges)
loop=bpy.data.objects.new("PlanarCircularKeyRing",loop_mesh)
bpy.context.collection.objects.link(loop)
remember(loop,metal_mat)

# A quiet italic lead-in and a stronger serif name make a small memorial
# lockup; both use the exact wording and capitalization supplied by the user.
# Convert the fonts to mesh so neither font file is packed or distributed.
font_italic_path=Path("C:/Windows/Fonts/georgiai.ttf")
font_bold_path=Path("C:/Windows/Fonts/georgiab.ttf")
font_italic=bpy.data.fonts.load(str(font_italic_path)) if font_italic_path.exists() else None
font_bold=bpy.data.fonts.load(str(font_bold_path)) if font_bold_path.exists() else None
front_basis=Matrix(((1,0,0),(0,0,-1),(0,1,0)))
back_basis=Matrix(((-1,0,0),(0,0,1),(0,1,0)))
def label(line,name,face,z,max_width,size,font,tracking=1.0):
    curve=bpy.data.curves.new(name,"FONT")
    curve.body=line
    curve.align_x="CENTER"
    curve.align_y="CENTER"
    curve.size=size
    curve.extrude=0.00004
    curve.resolution_u=3
    curve.bevel_resolution=0
    curve.space_character=tracking
    if font: curve.font=font
    obj=bpy.data.objects.new(name,curve)
    bpy.context.collection.objects.link(obj)
    obj.rotation_euler=(front_basis if face=="front" else back_basis).to_euler()
    obj.location=(0,(-1 if face=="front" else 1)*(thick/2+0.00013),z)
    bpy.context.view_layer.update()
    if obj.dimensions.x>max_width:
        curve.size*=max_width/obj.dimensions.x
        bpy.context.view_layer.update()
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active=obj
    bpy.ops.object.convert(target="MESH")
    obj=bpy.context.object
    remember(obj,letter_mat,False)
    print("TEXT",face,repr(line),"WIDTH",obj.dimensions.x)
label("I miss","FrontLeadIn","front",-0.0600,0.027,0.0080,font_italic,1.10)
label("Roscoe","FrontName","front",-0.0740,0.029,0.0118,font_bold)
label("still the","BackLeadIn","back",-0.0600,0.027,0.0079,font_italic,1.10)
label("best cat","BackName","back",-0.0740,0.029,0.0113,font_bold)

# Keep the UVs and material slots when exporting lower-detail copies.
def make_lods(body):
    lods = []
    for level, ratio in ((1, 0.35), (2, 0.16)):
        lod = body.copy()
        lod.data = body.data.copy()
        lod.name = f"CBM_KeyFloat_LOD{level}"
        bpy.context.collection.objects.link(lod)
        if level == 2:
            lettering = lod.data.materials.find("Lettering")
            mesh = bmesh.new()
            mesh.from_mesh(lod.data)
            bmesh.ops.delete(mesh, geom=[face for face in mesh.faces
                                        if face.material_index == lettering], context="FACES")
            mesh.to_mesh(lod.data)
            mesh.free()
        decimate = lod.modifiers.new("Simplify", "DECIMATE")
        decimate.ratio = ratio
        decimate.use_collapse_triangulate = True
        lods.append(lod)
    return lods


for obj in parts:
    bpy.ops.object.select_all(action="DESELECT")
    obj.select_set(True)
    bpy.context.view_layer.objects.active=obj
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.smart_project(island_margin=0.01)
    bpy.ops.object.mode_set(mode="OBJECT")
bpy.ops.object.select_all(action="DESELECT")
for obj in parts: obj.select_set(True)
bpy.context.view_layer.objects.active=body
bpy.ops.object.join()
body.name="CBM_KeyFloat_LOD0"
# The ignition key's silver head has a port/starboard bore. Rotate the whole
# authored assembly together: float, its actual bored hole, inscriptions and
# the closed metal ring all remain threaded. This moves the ring plane from
# fore/aft to port/starboard, while the front inscription faces +X (captain).
# Rotating just the ring would pull it out of the foam's hole.
assembly_yaw = Matrix.Rotation(math.pi/2, 4, "Z")
for vertex in body.data.vertices:
    vertex.co = assembly_yaw @ vertex.co
body.data.update()
print("ASSEMBLY_YAW_DEGREES", 90, "FRONT_NORMAL", (1, 0, 0))
corners=[body.matrix_world@Vector(c) for c in body.bound_box]
lower=[min(p[i] for p in corners) for i in range(3)]
upper=[max(p[i] for p in corners) for i in range(3)]
print("MATERIALS",[m.name for m in body.data.materials])
print("BOUNDS",lower,upper,"FACES",len(body.data.polygons))
print("BODY",length,width,thick,"CENTER_Z",center_z,"HOLE_Z",hole_z)
lods = make_lods(body)
for lod in lods:
    lod.select_set(True)
bpy.ops.export_scene.fbx(filepath=str(ASSET/"CBM_KeyFloat.fbx"),
                         use_selection=True,object_types={"MESH"},
                         apply_unit_scale=True,add_leaf_bones=False,
                         path_mode="COPY",embed_textures=False)
for lod in lods:
    bpy.data.objects.remove(lod, do_unlink=True)

world=bpy.data.worlds.new("Preview World")
bpy.context.scene.world=world
world.use_nodes=True
world.node_tree.nodes.get("Background").inputs["Color"].default_value=(0.8,0.86,0.9,1)
world.node_tree.nodes.get("Background").inputs["Strength"].default_value=0.7
def area(name,position,energy,size):
    light=bpy.data.lights.new(name,"AREA")
    light.energy,light.size=energy,size
    obj=bpy.data.objects.new(name,light)
    bpy.context.collection.objects.link(obj)
    obj.location=position
    obj.rotation_euler=(Vector((0,0,-0.055))-obj.location).to_track_quat("-Z","Y").to_euler()
area("Key Light",(-0.16,-0.13,0.11),2.5,0.12)
area("Fill Light",(0.11,0.13,0.07),2.0,0.14)
camera_data=bpy.data.cameras.new("Preview Camera")
camera=bpy.data.objects.new("Preview Camera",camera_data)
bpy.context.collection.objects.link(camera)
camera_data.type="ORTHO"
camera_data.ortho_scale=0.130
camera_data.clip_start=0.001
bpy.context.scene.camera=camera
scene=bpy.context.scene
scene.render.engine="CYCLES"
scene.cycles.samples=24
scene.render.resolution_x=1024
scene.render.resolution_y=1024
scene.render.resolution_percentage=100
scene.render.film_transparent=True
scene.render.image_settings.file_format="PNG"
def render_face(face,path,render=True):
    camera.location=((0.20,0.025,0.015) if face=="front" else (-0.20,-0.025,0.015))
    camera.rotation_euler=(Vector((0,0,-0.055))-camera.location).to_track_quat("-Z","Y").to_euler()
    scene.render.filepath=str(SOURCE/path)
    if render:
        bpy.ops.render.render(write_still=True)
render_face("front","CBM_KeyFloat_Model_Preview.png",args.render_previews)
bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=str(SOURCE/"CBM_KeyFloat.blend"))
if args.render_previews:
    render_face("back","CBM_KeyFloat_Back_Preview.png")
    camera_data.ortho_scale=0.070
    camera.location=(0.055,0.080,0.012)
    camera.rotation_euler=(Vector((0,0,-0.023))-camera.location).to_track_quat("-Z","Y").to_euler()
    scene.render.filepath=str(SOURCE/"CBM_KeyFloat_Attachment_Detail.png")
    bpy.ops.render.render(write_still=True)
    camera.location=(0.0,0.100,0.010)
    camera.rotation_euler=(Vector((0,0,-0.023))-camera.location).to_track_quat("-Z","Y").to_euler()
    scene.render.filepath=str(SOURCE/"CBM_KeyFloat_Side_Preview.png")
    bpy.ops.render.render(write_still=True)
