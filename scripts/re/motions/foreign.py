# blender --background --python foreign.py -- walk.glb out.glb : the walk on a rig with Mixamo's names, T-pose, other sizes and bone axes
import bpy, sys, math
from mathutils import Vector, Matrix, Quaternion
src,out=sys.argv[sys.argv.index('--')+1:][:2]
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.context.scene.render.fps=30
bpy.ops.import_scene.gltf(filepath=src)
game=[o for o in bpy.data.objects if o.type=='ARMATURE'][0]
sc=bpy.context.scene
act=game.animation_data.action
f0,f1=[int(round(x)) for x in act.frame_range]
print('frames',f0,f1)
def rest(n): return game.matrix_world@game.data.bones[n].matrix_local
G='Bip01 '
K=1.25   # larger
# joints of the new rig at rest (Blender space: z up, character faces -y, its left is +x), metres * K
hip=1.0
J={ 'Hips':(0,0,1.02),'Spine':(0,0,1.12),'Spine1':(0,0,1.25),'Spine2':(0,0,1.38),'Neck':(0,0.01,1.53),'Head':(0,0,1.62),'HeadTop_End':(0,0,1.80)}
for s,x in (('Left',1),('Right',-1)):
    J.update({s+'Shoulder':(0.05*x,0,1.48),s+'Arm':(0.17*x,0,1.47),s+'ForeArm':(0.50*x,0,1.47),s+'Hand':(0.80*x,0,1.47),s+'HandMiddle1':(0.90*x,0,1.47),s+'HandMiddle2':(0.94*x,0,1.47),s+'HandIndex1':(0.90*x,-0.03,1.47),s+'HandPinky1':(0.88*x,0.05,1.47),
      s+'UpLeg':(0.09*x,0,0.95),s+'Leg':(0.09*x,0,0.47),s+'Foot':(0.09*x,0.01,0.10),s+'ToeBase':(0.09*x,-0.12,0.02),s+'Toe_End':(0.09*x,-0.19,0.02)})
P={'Hips':None,'Spine':'Hips','Spine1':'Spine','Spine2':'Spine1','Neck':'Spine2','Head':'Neck','HeadTop_End':'Head'}
for s in('Left','Right'):
    P.update({s+'Shoulder':'Spine2',s+'Arm':s+'Shoulder',s+'ForeArm':s+'Arm',s+'Hand':s+'ForeArm',s+'HandMiddle1':s+'Hand',s+'HandMiddle2':s+'HandMiddle1',s+'HandIndex1':s+'Hand',s+'HandPinky1':s+'Hand',s+'UpLeg':'Hips',s+'Leg':s+'UpLeg',s+'Foot':s+'Leg',s+'ToeBase':s+'Foot',s+'Toe_End':s+'ToeBase'})
GAME={'Hips':'Pelvis','Spine':'Spine','Spine1':'Spine1','Spine2':'Spine2','Neck':'Neck','Head':'Head'}
for s,g in(('Left','L '),('Right','R ')):
    GAME.update({s+'Shoulder':g+'Clavicle',s+'Arm':g+'UpperArm',s+'ForeArm':g+'Forearm',s+'Hand':g+'Hand',s+'HandMiddle1':g+'Finger2',s+'HandIndex1':g+'Finger1',s+'HandPinky1':g+'Finger4',s+'UpLeg':g+'Thigh',s+'Leg':g+'Calf',s+'Foot':g+'Foot',s+'ToeBase':g+'Toe0'})
AIM={'Arm':'ForeArm','ForeArm':'Hand','Hand':'HandMiddle1','UpLeg':'Leg','Leg':'Foot','HandMiddle1':'HandMiddle2'}
ad=bpy.data.armatures.new('Armature');arm=bpy.data.objects.new('Armature',ad);sc.collection.objects.link(arm)
bpy.context.view_layer.objects.active=arm;arm.select_set(True)
bpy.ops.object.mode_set(mode='EDIT')
child={}
for n,p in P.items():
    if p and p not in child: child[p]=n
for n in P:
    b=ad.edit_bones.new('mixamorig:'+n);b.head=Vector(J[n])*K
    c=child.get(n);b.tail=Vector(J[c])*K if c else b.head+Vector((0,0,0.05))
    if P[n]: b.parent=ad.edit_bones['mixamorig:'+P[n]]
bpy.ops.object.mode_set(mode='OBJECT')
R0={n:ad.bones['mixamorig:'+n].matrix_local.to_quaternion() for n in P}
g0={n:rest(G+GAME[n]).to_quaternion() for n in GAME}
gp={n:rest(G+GAME[n]).to_translation() for n in GAME}
def align(n):
    # game's rest direction -> T-pose direction
    for s in('Left','Right'):
        if n.startswith(s):
            t=n[len(s):]
            if t in AIM and s+AIM[t] in GAME:
                a=(gp[s+AIM[t]]-gp[n]).normalized();b=(Vector(J[s+AIM[t]])-Vector(J[n])).normalized()
                return a.rotation_difference(b)
            if t.startswith('Hand'): return align(s+'ForeArm') if t!='HandMiddle1' else align(s+'ForeArm')
    return Quaternion()
A={n:align(n) for n in GAME}
legK=K*0.85/ (gp['LeftUpLeg']-gp['LeftFoot']).length
for pb in arm.pose.bones: pb.rotation_mode='QUATERNION'
order=list(P)
for f in range(f0,f1+1):
    sc.frame_set(f);dg=bpy.context.evaluated_depsgraph_get();ge=game.evaluated_get(dg)
    glob={}
    for n in order:
        if n in GAME:
            q=(game.matrix_world@ge.pose.bones[G+GAME[n]].matrix).to_quaternion()
            d=q@g0[n].inverted()
            glob[n]=d@A[n].inverted()@R0[n]
        else: glob[n]=glob[P[n]]@(R0[P[n]].inverted()@R0[n])
        pb=arm.pose.bones['mixamorig:'+n]
        if P[n]: base=glob[P[n]]@(R0[P[n]].inverted()@R0[n])
        else: base=R0[n]
        pb.rotation_quaternion=base.inverted()@glob[n]
        pb.keyframe_insert('rotation_quaternion',frame=f)
    hipg=(game.matrix_world@ge.pose.bones[G+'Pelvis'].matrix).to_translation()-gp['Hips']
    pb=arm.pose.bones['mixamorig:Hips'];pb.location=R0['Hips'].inverted()@(hipg*legK);pb.keyframe_insert('location',frame=f)
arm.animation_data.action.name='mixamo.com'
# a body so that it is a model
me=bpy.data.meshes.new('b');me.from_pydata([(0,0,1),(0.1,0,1),(0,0,1.1)],[],[(0,1,2)]);mo=bpy.data.objects.new('Beta',me);sc.collection.objects.link(mo);vg=mo.vertex_groups.new(name='mixamorig:Hips');vg.add([0,1,2],1,'ADD');mo.parent=arm;md=mo.modifiers.new('a','ARMATURE');md.object=arm
sc.frame_start,sc.frame_end=f0,f1
for o in list(bpy.data.objects):
    if o not in(arm,mo): bpy.data.objects.remove(o)
for a in list(bpy.data.actions):
    if a.name!='mixamo.com': bpy.data.actions.remove(a)
bpy.ops.export_scene.gltf(filepath=out,export_format='GLB')
print('wrote',out)
