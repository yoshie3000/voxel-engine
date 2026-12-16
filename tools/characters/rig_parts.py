# Gives a static creature model that is neither two- nor four-legged a simple skeleton, with Blender (as the `bpy` module):
# a chain of bones along its length (snakes, fish) or its height (plants), and bones for what sticks out to the sides
# (wings, the legs of crawling things). The weights are worked out from each vertex's place, no automatic weighting.
#   python rig_parts.py in.glb out.glb parts.json           rig it
#   python rig_parts.py in.glb check.png --look [turn [tilt]]   draw it from above, the side and the front with a grid
# parts.json:
#   "turn": degrees about the upright axis so the head points to +z (a side-view model needs 90), "tilt": degrees about
#           the left-right axis applied before that (0), "roll": degrees about the front-back axis (0)
#   "ground": true sets the lowest point at y = 0 (things that stand), false centres it (things that fly or swim)
#   "axis": "z" or "y", the way the chain runs, "chain": how many bones (1 to 8; 1 = a rigid body)
#   "side": [t0, t1]: vertices further than t0 from the middle (|x|) go over to the side bones, wholly from t1 on
#   "outer": [t2, t3]: the same again for the outer half of a wing (bones forearm.L/R), or
#   "above": y / "below": y: only vertices above or below this height go to the side bones (wings above legs, legs under a shell)
#   "split": z: the side bones are four, front and back on each side, divided at this z (legs that step in turn)
# The model is scaled so its largest extent is 1. The engine reads the fifteen bone names of the two-legged figures:
# the chain from the head end is head, torso, pelvis, thigh.L, shin.L, thigh.R, shin.R, hand.R (each bone's joint
# is the middle of its stretch); the sides are upperarm.L/R and forearm.L/R; the rest carry nothing.
import bpy, sys, json, math
from mathutils import Vector, Matrix
look = '--look' in sys.argv
if look:
    i = sys.argv.index('--look')
    src, dst = sys.argv[i - 2], sys.argv[i - 1]
    cfg = {'turn': float(sys.argv[i + 1]) if len(sys.argv) > i + 1 else 0.0, 'tilt': float(sys.argv[i + 2]) if len(sys.argv) > i + 2 else 0.0}
else:
    src, dst, cfg = sys.argv[-3], sys.argv[-2], json.load(open(sys.argv[-1]))
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.gltf(filepath=src, merge_vertices=True)
ob = [o for o in bpy.data.objects if o.type == 'MESH'][0]
bpy.context.view_layer.objects.active = ob
ob.select_set(True)
bpy.ops.object.transform_apply(location=True, rotation=True, scale=True)
# Blender space: x, y to the back, z up. The engine's z is -y here.
ob.data.transform(Matrix.Rotation(math.radians(-cfg.get('turn', 0.0)), 4, 'Z') @ Matrix.Rotation(math.radians(cfg.get('roll', 0.0)), 4, 'Y')
                  @ Matrix.Rotation(math.radians(cfg.get('tilt', 0.0)), 4, 'X'))
vs = ob.data.vertices
lo = Vector((min(v.co.x for v in vs), min(v.co.y for v in vs), min(v.co.z for v in vs)))
hi = Vector((max(v.co.x for v in vs), max(v.co.y for v in vs), max(v.co.z for v in vs)))
k = 1.0 / max(hi.x - lo.x, hi.y - lo.y, hi.z - lo.z)
ground = cfg.get('ground', True)
ob.data.transform(Matrix.Scale(k, 4) @ Matrix.Translation((-(lo.x + hi.x) / 2, -(lo.y + hi.y) / 2, -lo.z if ground else -(lo.z + hi.z) / 2)))
ob.data.update()
# engine coordinates of every vertex
E = [Vector((v.co.x, v.co.z, -v.co.y)) for v in ob.data.vertices]
elo = Vector((min(c.x for c in E), min(c.y for c in E), min(c.z for c in E)))
ehi = Vector((max(c.x for c in E), max(c.y for c in E), max(c.z for c in E)))

if look:
    import numpy as np
    from PIL import Image, ImageDraw
    # colour of each face from the model's picture, so head and tail can be told apart
    img = None
    for m in ob.data.materials:
        for n in m.node_tree.nodes:
            if n.type == 'TEX_IMAGE' and n.image and img is None: img = n.image
    cols = None
    if img:
        w, h = img.size
        px = np.array(img.pixels[:], dtype=np.float32).reshape(h, w, img.channels)
        uv = ob.data.uv_layers.active.data
        cols = []
        for p in ob.data.polygons:
            u = sum(uv[l].uv.x for l in p.loop_indices) / len(p.loop_indices) % 1.0
            v = sum(uv[l].uv.y for l in p.loop_indices) / len(p.loop_indices) % 1.0
            c = px[min(h - 1, int(v * h)), min(w - 1, int(u * w))]
            cols.append(tuple(int(255 * min(1.0, float(x) ** 0.45)) for x in c[:3]))
    S = 560
    im = Image.new('RGB', (S * 3, S), 'white'); d = ImageDraw.Draw(im)
    views = (('from above: x right, z (front) up', lambda c: (c.x, c.z), lambda c: c.y),
             ('from its left side: z (front) right, y up', lambda c: (c.z, c.y), lambda c: c.x),
             ('from the front: x right (its left), y up', lambda c: (c.x, c.y), lambda c: c.z))
    for n, (title, P, depth) in enumerate(views):
        Q = lambda a, b: (n * S + (a + 0.6) / 1.2 * S, (0.75 - b) / 1.5 * S if n else (0.6 - b) / 1.2 * S)
        order = sorted(range(len(ob.data.polygons)), key=lambda i: depth(E[ob.data.polygons[i].vertices[0]]))
        for i in order:
            p = ob.data.polygons[i]
            d.polygon([Q(*P(E[j])) for j in p.vertices], fill=cols[i] if cols else (150, 150, 150))
        for g in range(-6, 13):
            a = g / 10
            if -0.6 <= a <= 0.6: d.line([Q(a, -9), Q(a, 9)], fill=(170, 190, 255)); d.text((Q(a, 0)[0] + 2, 14), '%.1f' % a, fill=(0, 0, 200))
            d.line([Q(-0.6, a), Q(0.6, a)], fill=(170, 190, 255)); d.text((n * S + 2, Q(0, a)[1] + 2), '%.1f' % a, fill=(0, 0, 200))
        d.text((n * S + 60, 2), title, fill=(200, 0, 0))
    im.save(dst)
    print('LOOK x %.3f %.3f  y %.3f %.3f  z %.3f %.3f' % (elo.x, ehi.x, elo.y, ehi.y, elo.z, ehi.z))
    raise SystemExit(0)

CHAIN = ['head', 'torso', 'pelvis', 'thigh.L', 'shin.L', 'thigh.R', 'shin.R', 'hand.R']
axis = cfg.get('axis', 'z'); n = max(1, min(8, int(cfg.get('chain', 1))))
along = (lambda c: c.z) if axis == 'z' else (lambda c: c.y)
a0, a1 = (ehi.z, elo.z) if axis == 'z' else (ehi.y, elo.y)          # from the head end (front, or top) to the other
mid = [a0 + (a1 - a0) * (i + 0.5) / n for i in range(n)]
side, outer, split = cfg.get('side'), cfg.get('outer'), cfg.get('split')
def ramp(t, a, b): t = max(0.0, min(1.0, (t - a) / max(b - a, 1e-6))); return t * t * (3 - 2 * t)
def centre(sel, default):
    pts = [c for c in E if sel(c)]
    return sum(pts, Vector()) / len(pts) if pts else default
# where each bone turns, in engine space
J = {}
cy = (elo.y + ehi.y) / 2
for i in range(8):
    j = min(i, n - 1)
    J[CHAIN[i]] = Vector((0, cy, mid[j])) if axis == 'z' else Vector((0, mid[j], 0))
if side:
    for s, nm in ((1, 'L'), (-1, 'R')):
        root = centre(lambda c: side[0] * 0.8 < s * c.x < side[1], Vector((s * side[0], cy, 0)))
        if split is not None:
            f = centre(lambda c: side[0] * 0.8 < s * c.x < side[1] and c.z >= split, root)
            b = centre(lambda c: side[0] * 0.8 < s * c.x < side[1] and c.z < split, root)
            J['upperarm.' + nm] = Vector((s * side[0], f.y, f.z)); J['forearm.' + nm] = Vector((s * side[0], b.y, b.z))
        else:
            J['upperarm.' + nm] = Vector((s * side[0], root.y, root.z))
            o = centre(lambda c: outer[0] * 0.9 < s * c.x < outer[1], root) if outer else root
            J['forearm.' + nm] = Vector((s * (outer[0] if outer else side[1]), o.y, o.z))
else:
    for nm in ('L', 'R'): J['upperarm.' + nm] = J['forearm.' + nm] = J['pelvis'].copy()
J['hand.L'] = J['fingers.L'] = J['fingers.R'] = J['pelvis'].copy()

arm = bpy.data.armatures.new('Skeleton')
rig = bpy.data.objects.new('Skeleton', arm)
bpy.context.collection.objects.link(rig)
bpy.context.view_layer.objects.active = rig
bpy.ops.object.mode_set(mode='EDIT')
B = lambda c: Vector((c.x, -c.z, c.y))
for name, c in J.items():
    e = arm.edit_bones.new(name); e.head = B(c); e.tail = B(c) + Vector((0, 0, 0.03))
bpy.ops.object.mode_set(mode='OBJECT')
G = {name: ob.vertex_groups.new(name=name) for name in J}
for vi, c in enumerate(E):
    w = {}
    ws = 0.0
    if side:
        s = 'L' if c.x > 0 else 'R'
        ws = ramp(abs(c.x), side[0], side[1])
        if 'above' in cfg: ws *= ramp(c.y, cfg['above'] - 0.03, cfg['above'] + 0.03)
        if 'below' in cfg: ws *= 1 - ramp(c.y, cfg['below'] - 0.03, cfg['below'] + 0.03)
        if split is not None:
            f = ramp(c.z, split - 0.06, split + 0.06)
            w['upperarm.' + s] = ws * f; w['forearm.' + s] = ws * (1 - f)
        else:
            wo = ramp(abs(c.x), outer[0], outer[1]) if outer else 0.0
            w['upperarm.' + s] = ws * (1 - wo); w['forearm.' + s] = ws * wo
    t = along(c)
    if n == 1: w[CHAIN[0]] = 1 - ws
    else:
        u = (t - mid[0]) / (mid[1] - mid[0])            # in bone stretches from the first middle
        i = max(0, min(n - 2, int(math.floor(u)))); f = max(0.0, min(1.0, u - i))
        w[CHAIN[i]] = w.get(CHAIN[i], 0) + (1 - ws) * (1 - f); w[CHAIN[i + 1]] = w.get(CHAIN[i + 1], 0) + (1 - ws) * f
    for name, x in w.items():
        if x > 1e-4: G[name].add([vi], x, 'REPLACE')
ob.parent = rig
am = ob.modifiers.new('Skeleton', 'ARMATURE'); am.object = rig
bpy.ops.object.select_all(action='DESELECT')
ob.select_set(True); bpy.context.view_layer.objects.active = ob
bpy.ops.object.vertex_group_limit_total(group_select_mode='ALL', limit=4)
bpy.ops.object.vertex_group_normalize_all(group_select_mode='ALL', lock_active=False)
print('RIG vertices', len(ob.data.vertices), 'without weights', sum(1 for v in ob.data.vertices if not v.groups),
      'extent x %.2f y %.2f z %.2f' % (ehi.x - elo.x, ehi.y - elo.y, ehi.z - elo.z))
bpy.ops.export_scene.gltf(filepath=dst, export_format='GLB', export_image_format='JPEG', export_jpeg_quality=90,
                          export_yup=True, export_skins=True, export_animations=False, export_apply=False)
print('RIG wrote', dst)
