# Gives a static four-legged creature model a skeleton and skin weights, with Blender (as the `bpy` module).
#   python rig_quad.py in.glb out.glb joints.json            rig it
#   python rig_quad.py in.glb check.png --look [turn]         only draw the side view with a grid, to read the joints off
# The generated model comes from a side-view picture, so it stands across the view with its head toward +x. It is first
# turned so the head points to +z (the engine's front), set 1 unit tall with its feet at y = -0.5 and centred.
# joints.json: places in that side view as [z, y]: rump, chest (the two ends of the trunk), neck, skull, nose,
# shoulder, fknee, ffoot (front leg), hip, hknee, hfoot (hind leg), tail, tailtip. Optional "turn": degrees to turn
# the model about the upright axis instead of the usual 90 (when it came out facing another way), "maxedge": faces with a
# longer edge are removed (stray slivers), "legx": half the
# distance between the left and right legs (found on the mesh when left out).
# The engine reads the same fifteen bone names as for two-legged figures: pelvis = trunk, torso = neck, head = head,
# upperarm/forearm = front legs, thigh/shin = hind legs, hand.L = tail; fingers.L, hand.R, fingers.R carry nothing.
import bpy, sys, json, math, bmesh
from mathutils import Vector, Matrix
look = '--look' in sys.argv
if look:
    i = sys.argv.index('--look')
    src, dst = sys.argv[i - 2], sys.argv[i - 1]
    cfg = {'turn': float(sys.argv[i + 1])} if len(sys.argv) > i + 1 else {}
else:
    src, dst, cfg = sys.argv[-3], sys.argv[-2], json.load(open(sys.argv[-1]))
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.gltf(filepath=src, merge_vertices=True)
ob = [o for o in bpy.data.objects if o.type == 'MESH'][0]
bpy.context.view_layer.objects.active = ob
ob.select_set(True)
bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
# Blender space: x, y to the back, z up. Head from +x to -y (the engine's +z).
ob.data.transform(Matrix.Rotation(math.radians(-cfg.get('turn', 90.0)), 4, 'Z'))
vs = ob.data.vertices
lo = Vector((min(v.co.x for v in vs), min(v.co.y for v in vs), min(v.co.z for v in vs)))
hi = Vector((max(v.co.x for v in vs), max(v.co.y for v in vs), max(v.co.z for v in vs)))
k = 1.0 / (hi.z - lo.z)
ob.data.transform(Matrix.Translation((0, 0, -0.5)) @ Matrix.Scale(k, 4) @ Matrix.Translation((-(lo.x + hi.x) / 2, -(lo.y + hi.y) / 2, -lo.z)))
ob.data.update()
if cfg.get('maxedge'):          # stray slivers the generator left: faces with an edge longer than this go
    bm = bmesh.new(); bm.from_mesh(ob.data)
    bad = [f for f in bm.faces if max(e.calc_length() for e in f.edges) > cfg['maxedge']]
    bmesh.ops.delete(bm, geom=bad, context='FACES')
    bmesh.ops.delete(bm, geom=[v for v in bm.verts if not v.link_faces], context='VERTS')
    bm.to_mesh(ob.data); bm.free(); ob.data.update()
    print('RIG removed', len(bad), 'long faces')
co = [v.co.copy() for v in ob.data.vertices]

if look:
    from PIL import Image, ImageDraw
    zs = [-c.y for c in co]
    z0, z1 = math.floor(min(zs) * 10) / 10 - 0.1, math.ceil(max(zs) * 10) / 10 + 0.1
    px = 520
    W, H = int((z1 - z0) * px), int(1.2 * px)
    im = Image.new('RGB', (W, H), 'white'); d = ImageDraw.Draw(im)
    P = lambda z, y: ((z - z0) * px, (0.6 - y) * px)
    for p in ob.data.polygons:
        d.polygon([P(-co[i].y, co[i].z) for i in p.vertices], fill=(150, 150, 150))
    g = z0
    while g <= z1 + 1e-6:
        d.line([P(g, -0.6), P(g, 0.6)], fill=(170, 190, 255)); d.text((P(g, 0.6)[0] + 2, 2), '%.1f' % g, fill=(0, 0, 200)); g += 0.1
    for j in range(-5, 6):
        y = j / 10; d.line([P(z0, y), P(z1, y)], fill=(170, 190, 255)); d.text((2, P(z0, y)[1] + 2), '%.1f' % y, fill=(0, 0, 200))
    im.save(dst)
    # the same from above, to see how far apart the legs stand
    print('LOOK length', round(min(zs), 3), round(max(zs), 3), 'half width', round(max(abs(c.x) for c in co), 3),
          'feet half apart', round(sum(abs(c.x) for c in co if c.z < -0.4) / max(1, sum(1 for c in co if c.z < -0.4)), 3))
    raise SystemExit(0)

legx = cfg.get('legx') or sum(abs(c.x) for c in co if c.z < -0.4) / max(1, sum(1 for c in co if c.z < -0.4))
def at(name, x=0.0):
    z, y = cfg[name]
    return Vector((x, -z, y))
arm = bpy.data.armatures.new('Skeleton')
rig = bpy.data.objects.new('Skeleton', arm)
bpy.context.collection.objects.link(rig)
bpy.context.view_layer.objects.active = rig
bpy.ops.object.mode_set(mode='EDIT')
def bone(name, a, b, parent=None):
    e = arm.edit_bones.new(name); e.head = a; e.tail = b
    if parent: e.parent = arm.edit_bones[parent]
    return e
bone('pelvis', at('rump'), at('chest'))
bone('torso', at('neck'), at('skull'), 'pelvis')
bone('head', at('skull'), at('nose'), 'torso')
bone('hand.L', at('tail'), at('tailtip'), 'pelvis')
for s, n in ((1, 'L'), (-1, 'R')):
    bone('upperarm.' + n, at('shoulder', s * legx), at('fknee', s * legx), 'pelvis')
    bone('forearm.' + n, at('fknee', s * legx), at('ffoot', s * legx), 'upperarm.' + n)
    bone('thigh.' + n, at('hip', s * legx), at('hknee', s * legx), 'pelvis')
    bone('shin.' + n, at('hknee', s * legx), at('hfoot', s * legx), 'thigh.' + n)
bpy.ops.object.mode_set(mode='OBJECT')
def stand_in(size):
    bpy.ops.object.select_all(action='DESELECT')
    ob.select_set(True); bpy.context.view_layer.objects.active = ob
    bpy.ops.object.duplicate()
    px = bpy.context.view_layer.objects.active
    px.data.remesh_voxel_size = size
    bpy.ops.object.voxel_remesh()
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
        zs = [v.co.z for v in part]; ys = [v.co.y for v in part]
        return (max(zs) - min(zs)) * (max(ys) - min(ys))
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
for size in (0.008, 0.011, 0.014, 0.006, 0.018):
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
# the three bone names the engine expects and a four-legged body has no use for
bpy.ops.object.select_all(action='DESELECT')
rig.select_set(True); bpy.context.view_layer.objects.active = rig
bpy.ops.object.mode_set(mode='EDIT')
c = at('chest')
bone('fingers.L', at('tailtip'), at('tailtip') + Vector((0, 0.02, 0)), 'hand.L')
bone('hand.R', c, c + Vector((0, 0, 0.02)), 'pelvis')
bone('fingers.R', c + Vector((0, 0, 0.02)), c + Vector((0, 0, 0.04)), 'hand.R')
bpy.ops.object.mode_set(mode='OBJECT')
for n in ('fingers.L', 'hand.R', 'fingers.R'): ob.vertex_groups.new(name=n)
ob.parent = rig
am = ob.modifiers.new('Skeleton', 'ARMATURE'); am.object = rig
bpy.ops.object.select_all(action='DESELECT')
ob.select_set(True); bpy.context.view_layer.objects.active = ob
bpy.ops.object.vertex_group_limit_total(group_select_mode='ALL', limit=4)
bpy.ops.object.vertex_group_normalize_all(group_select_mode='ALL', lock_active=False)
print('RIG vertices', len(ob.data.vertices), 'without weights', sum(1 for v in ob.data.vertices if not v.groups), 'legx', round(legx, 3))
bpy.ops.export_scene.gltf(filepath=dst, export_format='GLB', export_image_format='JPEG', export_jpeg_quality=90,
                          export_yup=True, export_skins=True, export_animations=False, export_apply=False)
print('RIG wrote', dst)
