# Gives a static character model a skeleton and skin weights, with Blender (as the `bpy` module or `blender -b --python`).
#   python rig.py in.glb out.glb joints.json
# joints.json: {"name": [x, y] or [x, y, z], ...} in the model's own space (y up, z to the front, +x the figure's left);
# where z is left out it is taken from the middle of the mesh at that place. Names: pelvis, waist, neck, crown,
# shoulder, elbow, hand, hip, knee, foot (the last six for the left side; the right side is mirrored).
import bpy, sys, json, bmesh
from mathutils import Vector
src, dst, cfg = sys.argv[-3], sys.argv[-2], json.load(open(sys.argv[-1]))
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.gltf(filepath=src, merge_vertices=True)
ob = [o for o in bpy.data.objects if o.type == 'MESH'][0]
bpy.context.view_layer.objects.active = ob
ob.select_set(True)
bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
co = [v.co.copy() for v in ob.data.vertices]          # Blender space: x, y to the back, z up

def at(name, side=1):
    j = cfg[name]
    x, y = j[0] * side, j[1]
    if len(j) > 2: return Vector((x, -j[2], y))
    near = [c.y for c in co if abs(c.x - x) < 0.035 and abs(c.z - y) < 0.035]
    if not near: near = [c.y for c in co if abs(c.z - y) < 0.05]
    return Vector((x, (min(near) + max(near)) * 0.5, y))

arm = bpy.data.armatures.new('Skeleton')
rig = bpy.data.objects.new('Skeleton', arm)
bpy.context.collection.objects.link(rig)
bpy.context.view_layer.objects.active = rig
bpy.ops.object.mode_set(mode='EDIT')
def bone(name, a, b, parent=None):
    e = arm.edit_bones.new(name); e.head = a; e.tail = b
    if parent: e.parent = arm.edit_bones[parent]
    return e
bone('pelvis', at('pelvis'), at('waist'))
bone('torso', at('waist'), at('neck'), 'pelvis')
bone('head', at('neck'), at('crown'), 'torso')
for s, n in ((1, 'L'), (-1, 'R')):
    bone('upperarm.' + n, at('shoulder', s), at('elbow', s), 'torso')
    bone('forearm.' + n, at('elbow', s), at('hand', s), 'upperarm.' + n)
    bone('thigh.' + n, at('hip', s), at('knee', s), 'pelvis')
    bone('shin.' + n, at('knee', s), at('foot', s), 'thigh.' + n)
bpy.ops.object.mode_set(mode='OBJECT')
# Generated meshes are made of many shells that cross each other, on which Blender's automatic weights fail. So the
# weights are found on a stand-in with one closed skin (a voxel remesh) and carried over to the real mesh.
bpy.ops.object.select_all(action='DESELECT')
ob.select_set(True); bpy.context.view_layer.objects.active = ob
bpy.ops.object.duplicate()
proxy = bpy.context.view_layer.objects.active
proxy.data.remesh_voxel_size = 0.007
bpy.ops.object.voxel_remesh()
bpy.ops.object.select_all(action='DESELECT')
proxy.select_set(True); rig.select_set(True)
bpy.context.view_layer.objects.active = rig
bpy.ops.object.parent_set(type='ARMATURE_AUTO')
unw = sum(1 for v in proxy.data.vertices if not v.groups)
print('RIG stand-in vertices', len(proxy.data.vertices), 'without weights', unw)
if unw == len(proxy.data.vertices): raise SystemExit('RIG failed: no weights')
bpy.ops.object.select_all(action='DESELECT')
proxy.select_set(True); bpy.context.view_layer.objects.active = proxy
bpy.ops.object.mode_set(mode='WEIGHT_PAINT')
bpy.ops.object.vertex_group_smooth(group_select_mode='ALL', factor=0.5, repeat=3)
bpy.ops.object.mode_set(mode='OBJECT')
for g in proxy.vertex_groups: ob.vertex_groups.new(name=g.name)
m = ob.modifiers.new('carry', 'DATA_TRANSFER')
m.object = proxy; m.use_vert_data = True; m.data_types_verts = {'VGROUP_WEIGHTS'}; m.vert_mapping = 'POLYINTERP_NEAREST'
bpy.ops.object.select_all(action='DESELECT')
ob.select_set(True); bpy.context.view_layer.objects.active = ob
bpy.ops.object.modifier_apply(modifier='carry')
bpy.data.objects.remove(proxy)
ob.parent = rig
am = ob.modifiers.new('Skeleton', 'ARMATURE'); am.object = rig
bpy.ops.object.vertex_group_limit_total(group_select_mode='ALL', limit=4)
bpy.ops.object.vertex_group_normalize_all(group_select_mode='ALL', lock_active=False)
print('RIG vertices', len(ob.data.vertices), 'without weights', sum(1 for v in ob.data.vertices if not v.groups))
bpy.ops.export_scene.gltf(filepath=dst, export_format='GLB', export_image_format='JPEG', export_jpeg_quality=90,
                          export_yup=True, export_skins=True, export_animations=False, export_apply=False)
print('RIG wrote', dst)
