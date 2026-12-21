# the game's walk file as a start: its skeleton, then a new action that stands and waves with the right hand
import bpy, sys, math
from mathutils import Vector, Matrix
src,out=sys.argv[sys.argv.index('--')+1:][:2]
bpy.ops.wm.read_factory_settings(use_empty=True); sc=bpy.context.scene; sc.render.fps=30
bpy.ops.import_scene.gltf(filepath=src)
arm=[o for o in bpy.data.objects if o.type=='ARMATURE'][0]
arm.animation_data.action=None
for a in list(bpy.data.actions): bpy.data.actions.remove(a)
for pb in arm.pose.bones: pb.rotation_mode='QUATERNION'; pb.rotation_quaternion=(1,0,0,0); pb.location=(0,0,0)
bpy.context.view_layer.update()
def aim(name, direction, frame):
    pb=arm.pose.bones[name]; bpy.context.view_layer.update()
    head=arm.matrix_world@pb.head; tail=arm.matrix_world@pb.tail
    cur=(tail-head).normalized(); q=cur.rotation_difference(Vector(direction).normalized())
    M=arm.matrix_world.inverted()@Matrix.Translation(head)@q.to_matrix().to_4x4()@Matrix.Translation(-head)@arm.matrix_world@pb.matrix
    pb.matrix=M; bpy.context.view_layer.update(); pb.keyframe_insert('rotation_quaternion',frame=frame)
for pb in arm.pose.bones: pb.keyframe_insert('rotation_quaternion',frame=0); pb.keyframe_insert('location',frame=0)
for f in range(0,61,5):
    for pb in arm.pose.bones: pb.rotation_quaternion=(1,0,0,0)
    up=min(1,f/15)
    # Blender's space: z up; the character's right is -x
    aim('Bip01 R UpperArm',(-0.8*(1-up)-0.5*up,0,-1*(1-up)+0.6*up),f)
    s=math.sin(f/60*2*math.pi*3)*up
    aim('Bip01 R Forearm',(-0.3+0.5*s,-0.15,1),f)
    for pb in arm.pose.bones:
        if pb.name not in('Bip01 R UpperArm','Bip01 R Forearm'): pb.keyframe_insert('rotation_quaternion',frame=f)
sc.frame_start,sc.frame_end=0,60
arm.animation_data.action.name='x4kit test wave'
bpy.ops.export_scene.gltf(filepath=out,export_format='GLB')
