"""A small ship of X4Kit's own for testing the ship import ("Kestrel": an arrowhead hull, a canopy, two engine pods, two
fins), written as .glb, .fbx and .obj with its pictures. Nothing in it comes from a game or another model.

    blender --background --factory-startup --python scripts/ships/make_test_ship.py -- <out folder> [--moving]

--moving adds what moves (docs/SHIPS.md, "Moving parts of your own"): two wings that fold up, each with an animation of its
own and its origin at the hinge, a flap on the left one, an empty for a gun below the right one; a ramp and a dish without an animation.

Front is -Y and top +Z in Blender, as Blender's exporters expect: the files then face +Z with +Y up (glTF, FBX) and the
import's defaults fit them. About 22 m long, like a fighter.
"""
import math
import os
import sys

import bpy
import bmesh
import mathutils

args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
moving = "--moving" in args
out = next((a for a in args if not a.startswith("--")), ".")
os.makedirs(out, exist_ok=True)
bpy.ops.wm.read_factory_settings(use_empty=True)
scene = bpy.context.scene


def picture(name, size, pixel):
    """an image painted by a function of (u, v) -> (r, g, b, a), saved as PNG beside the models"""
    img = bpy.data.images.new(name, size, size, alpha=True)
    px = []
    for y in range(size):
        for x in range(size):
            px.extend(pixel(x / size, y / size))
    img.pixels = px
    img.filepath_raw = os.path.join(out, name + ".png")
    img.file_format = "PNG"
    img.save()
    return img


def hull_colour(u, v):
    # light grey plates, darker panel lines every 1/8, an orange band and a dark stripe along the middle
    line = min(u * 8 % 1, v * 8 % 1) < 0.03
    band = 0.45 < v < 0.55
    stripe = 0.48 < u < 0.52
    if stripe:
        return (0.08, 0.08, 0.1, 1)
    if band:
        return (0.95, 0.45, 0.08, 1)
    g = 0.42 if line else 0.72
    return (g, g, g * 1.04, 1)


def hull_normal(u, v):
    # the panel lines as grooves (green up the picture, OpenGL style as Blender and glTF use)
    du = 0.5 + (0.35 if u * 8 % 1 < 0.03 else 0) - (0.35 if (u * 8 + 0.03) % 1 < 0.03 else 0)
    dv = 0.5 + (0.35 if v * 8 % 1 < 0.03 else 0) - (0.35 if (v * 8 + 0.03) % 1 < 0.03 else 0)
    return (du, dv, 1, 1)


def material(name, colour, metallic, roughness, base=None, normal=None, emission=None):
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nodes, links = m.node_tree.nodes, m.node_tree.links
    bsdf = nodes["Principled BSDF"]
    bsdf.inputs["Base Color"].default_value = colour
    bsdf.inputs["Metallic"].default_value = metallic
    bsdf.inputs["Roughness"].default_value = roughness
    if base:
        t = nodes.new("ShaderNodeTexImage")
        t.image = base
        links.new(t.outputs["Color"], bsdf.inputs["Base Color"])
    if normal:
        t = nodes.new("ShaderNodeTexImage")
        t.image = normal
        t.image.colorspace_settings.name = "Non-Color"
        n = nodes.new("ShaderNodeNormalMap")
        links.new(t.outputs["Color"], n.inputs["Color"])
        links.new(n.outputs["Normal"], bsdf.inputs["Normal"])
    if emission:
        bsdf.inputs["Emission Color"].default_value = emission
        bsdf.inputs["Emission Strength"].default_value = 3
    return m


hull_pic = picture("kestrel_hull_basecolor", 256, hull_colour)
normal_pic = picture("kestrel_hull_normal", 256, hull_normal)
hull_mat = material("hull", (1, 1, 1, 1), 0.6, 0.45, hull_pic, normal_pic)
glass_mat = material("canopy", (0.05, 0.12, 0.2, 1), 0.0, 0.1)
glow_mat = material("engine_glow", (0.2, 0.6, 1, 1), 0.0, 0.5, emission=(0.2, 0.6, 1, 1))


def add(obj, mat):
    obj.data.materials.append(mat)
    return obj


def uv_project(obj):
    bpy.context.view_layer.objects.active = obj
    obj.select_set(True)
    bpy.ops.object.mode_set(mode="EDIT")
    bpy.ops.mesh.select_all(action="SELECT")
    bpy.ops.uv.smart_project(angle_limit=math.radians(60), island_margin=0.02)
    bpy.ops.object.mode_set(mode="OBJECT")
    obj.select_set(False)


# the hull: an arrowhead, a wedge from a point at the front (-Y) to a broad back, thicker in the middle
mesh = bpy.data.meshes.new("hull")
bm = bmesh.new()
nose = bm.verts.new((0, -12, 0))
back = [bm.verts.new(p) for p in [(-7, 8, 0), (-2, 9, 1.6), (2, 9, 1.6), (7, 8, 0), (2, 9, -1.0), (-2, 9, -1.0)]]
for i in range(len(back)):
    bm.faces.new((nose, back[i], back[(i + 1) % len(back)]))
bm.faces.new(list(reversed(back)))
bmesh.ops.recalc_face_normals(bm, faces=bm.faces)
bmesh.ops.subdivide_edges(bm, edges=bm.edges[:], cuts=2, use_grid_fill=True)
bm.to_mesh(mesh)
bm.free()
hull = add(bpy.data.objects.new("hull", mesh), hull_mat)
scene.collection.objects.link(hull)
uv_project(hull)

bpy.ops.mesh.primitive_uv_sphere_add(segments=24, ring_count=12, radius=1, location=(0, -3.5, 1.3))
canopy = bpy.context.active_object
canopy.name = "canopy"
canopy.scale = (1.1, 2.6, 0.8)
add(canopy, glass_mat)

for side in (-1, 1):
    bpy.ops.mesh.primitive_cylinder_add(vertices=20, radius=1.0, depth=7, location=(side * 4.2, 5.5, 0), rotation=(math.pi / 2, 0, 0))
    pod = bpy.context.active_object
    pod.name = "engine_pod_" + ("left" if side < 0 else "right")
    add(pod, hull_mat)
    uv_project(pod)
    bpy.ops.mesh.primitive_cylinder_add(vertices=20, radius=0.75, depth=0.2, location=(side * 4.2, 9.05, 0), rotation=(math.pi / 2, 0, 0))
    glow = bpy.context.active_object
    glow.name = "engine_glow_" + ("left" if side < 0 else "right")
    add(glow, glow_mat)
    bpy.ops.mesh.primitive_cube_add(size=1, location=(side * 2.2, 7.2, 2.4))
    fin = bpy.context.active_object
    fin.name = "fin_" + ("left" if side < 0 else "right")
    fin.scale = (0.15, 2.4, 1.6)
    fin.rotation_euler = (0, side * math.radians(-18), 0)
    add(fin, hull_mat)
    uv_project(fin)

bpy.ops.object.select_all(action="SELECT")
bpy.ops.object.transform_apply(location=False, rotation=True, scale=True)
for o in bpy.context.selected_objects:
    o.data.update()

if moving:
    scene.render.fps = 30

    def box(name, size, middle, hinge, mat=hull_mat):
        """a box whose origin is at `hinge`, its middle at `middle`"""
        me = bpy.data.meshes.new(name)
        b = bmesh.new()
        bmesh.ops.create_cube(b, size=1)
        for v in b.verts:
            v.co = [v.co[k] * size[k] + middle[k] - hinge[k] for k in range(3)]
        b.to_mesh(me)
        b.free()
        o = add(bpy.data.objects.new(name, me), mat)
        o.location = hinge
        scene.collection.objects.link(o)
        uv_project(o)
        return o

    def turn(o, action, keys):
        """keys: frame -> degrees round x, y, z"""
        for frame, degrees in keys.items():
            o.rotation_euler = [math.radians(d) for d in degrees]
            o.keyframe_insert("rotation_euler", frame=frame)
        o.animation_data.action.name = action

    # (Blender's +x is the ship's left: the model looks along -y)
    left = box("wing_left", (6, 3, 0.3), (9, 4, 0), (6, 4, 0))
    right = box("wing_right", (6, 3, 0.3), (-9, 4, 0), (-6, 4, 0))
    flap = box("flap_left", (4, 1, 0.2), (9, 6, 0), (9, 5.5, 0))
    flap.parent = left
    flap.matrix_parent_inverse = mathutils.Matrix.Translation((-6, -4, 0))
    turn(left, "fold left", {1: (0, 0, 0), 31: (0, -20, 0), 61: (0, -100, 0)})
    turn(right, "fold right", {1: (0, 0, 0), 31: (0, 20, 0), 61: (0, 100, 0)})
    turn(flap, "flap", {1: (0, 0, 0), 46: (60, 0, 0)})
    gun = bpy.data.objects.new("con_primaryweapon_01", None)
    scene.collection.objects.link(gun)
    gun.parent = right
    gun.location = (-3, -1.5, -0.2)
    box("ramp", (1.6, 3, 0.15), (0, 4.5, -1.1), (0, 3, -1.1))
    box("dish", (1.6, 0.4, 0.4), (0, 2, 2.0), (0, 2, 2.0), glow_mat)
    scene.frame_set(1)

base = os.path.join(out, "kestrel")
bpy.ops.export_scene.gltf(filepath=base + ".glb", export_format="GLB")
bpy.ops.export_scene.fbx(filepath=base + ".fbx", path_mode="COPY", embed_textures=True)
bpy.ops.wm.obj_export(filepath=base + ".obj", path_mode="RELATIVE")
print("written", base + ".glb/.fbx/.obj")
