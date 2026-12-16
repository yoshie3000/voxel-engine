# Gives a static character model a skeleton and skin weights, with Blender (as the `bpy` module or `blender -b --python`).
#   python rig.py in.glb out.glb joints.json
# The hands get two more bones each (hand, fingers), found on the mesh.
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
def arm_points(s):
    e = at('elbow', s); ax = (at('hand', s) - e).normalized()
    pts = []
    for c in co:
        if c.x * s < e.x * s - 0.03: continue
        d = c - e; t = d.dot(ax)
        if t <= 0 or (d - ax * t).length > 0.13: continue
        pts.append((t, c))
    return ax, pts, max(t for t, _ in pts)
def mid(ax, pts, lo, hi):
    sel = [c for t, c in pts if lo <= t < hi]
    if not sel: return None, 1e9
    m = sum(sel, Vector()) / len(sel)
    r = sorted((c - m - ax * (c - m).dot(ax)).length for c in sel)
    return m, r[int(len(r) * 0.9)]
def wrist_at(s):
    # Beyond the elbow the arm is followed to its end; the wrist is where it is thinnest in the middle stretch.
    ax, pts, far = arm_points(s)
    best = None
    for i in range(12):
        f = 0.38 + 0.035 * i
        m, r = mid(ax, pts, far * f, far * (f + 0.035))
        if m is not None and (best is None or r < best[0]): best = (r, f + 0.0175)
    return best[1]
# a cuff or a bracer can fool one side: both hands use the nearer of the two answers, kept within what arms allow
wrist_f = min(max(min(wrist_at(1), wrist_at(-1)), 0.42), 0.62)
print('RIG wrist at', round(wrist_f, 2), 'of forearm and hand')
def hand_points(s):
    # Wrist, knuckles and finger tips on the mesh; the knuckles lie 45% of the way from the wrist to the tips.
    ax, pts, far = arm_points(s)
    tw = far * wrist_f
    wrist, _ = mid(ax, pts, tw - far * 0.02, tw + far * 0.02)
    knuckle, _ = mid(ax, pts, tw + (far - tw) * 0.38, tw + (far - tw) * 0.52)
    tip, _ = mid(ax, pts, far * 0.93, far * 1.01)
    return wrist, knuckle, tip
for s, n in ((1, 'L'), (-1, 'R')):
    wrist, knuckle, tip = hand_points(s)
    bone('upperarm.' + n, at('shoulder', s), at('elbow', s), 'torso')
    bone('forearm.' + n, at('elbow', s), wrist, 'upperarm.' + n)
    bone('hand.' + n, wrist, knuckle, 'forearm.' + n)
    bone('fingers.' + n, knuckle, tip, 'hand.' + n)
    bone('thigh.' + n, at('hip', s), at('knee', s), 'pelvis')
    bone('shin.' + n, at('knee', s), at('foot', s), 'thigh.' + n)
bpy.ops.object.mode_set(mode='OBJECT')
# Generated meshes are made of many shells that cross each other, on which Blender's automatic weights fail. So the
# weights are found on a stand-in with one closed skin (a voxel remesh) and carried over to the real mesh.
def stand_in(size):
    bpy.ops.object.select_all(action='DESELECT')
    ob.select_set(True); bpy.context.view_layer.objects.active = ob
    bpy.ops.object.duplicate()
    px = bpy.context.view_layer.objects.active
    px.data.remesh_voxel_size = size
    bpy.ops.object.voxel_remesh()
    # hollow places inside the model come out as skins of their own, which no bone can see: only the outer skin is kept
    bm = bmesh.new(); bm.from_mesh(px.data); bm.verts.ensure_lookup_table()
    seen = set(); parts = []
    for v in bm.verts:
        if v.index in seen: continue
        part = [v]; seen.add(v.index); i = 0
        while i < len(part):
            for e in part[i].link_edges:
                o = e.other_vert(part[i])
                if o.index not in seen: seen.add(o.index); part.append(o)
            i += 1
        parts.append(part)
    def extent(part):
        zs = [v.co.z for v in part]; xs = [v.co.x for v in part]
        return (max(zs) - min(zs)) * (max(xs) - min(xs))
    parts.sort(key=extent, reverse=True)
    for part in parts[1:]: bmesh.ops.delete(bm, geom=part, context='VERTS')
    bm.to_mesh(px.data); bm.free()
    bpy.ops.object.select_all(action='DESELECT')
    px.select_set(True); rig.select_set(True)
    bpy.context.view_layer.objects.active = rig
    bpy.ops.object.parent_set(type='ARMATURE_AUTO')
    unw = sum(1 for v in px.data.vertices if not v.groups)
    print('RIG stand-in at', size, 'vertices', len(px.data.vertices), 'skins', len(parts), 'without weights', unw)
    if unw == len(px.data.vertices): bpy.data.objects.remove(px); return None
    return px
proxy = None
for size in (0.007, 0.009, 0.012, 0.005, 0.016):
    proxy = stand_in(size)
    if proxy: break
if not proxy: raise SystemExit('RIG failed: no weights')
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
