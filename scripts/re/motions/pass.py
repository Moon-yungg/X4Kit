import bpy,sys
src,out=sys.argv[sys.argv.index('--')+1:][:2]
bpy.ops.wm.read_factory_settings(use_empty=True); bpy.context.scene.render.fps=30
bpy.ops.import_scene.gltf(filepath=src); print('ACTIONS',[a.name for a in bpy.data.actions])
bpy.ops.export_scene.gltf(filepath=out,export_format='GLB')
