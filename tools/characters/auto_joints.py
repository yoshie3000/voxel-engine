# Guess where a standing figure's joints are, from its mesh alone, for rig.py.
#   python auto_joints.py in.glb out_joints.json
# The model is 1 tall, centred, y up, +z front, arms held away from the body. The guesses are read off the front
# silhouette: crotch, armpits, neck and hands. Check the result on a picture (pose.py) before trusting it.
import bpy, sys, json
import numpy as np

args = [a for a in sys.argv if a.endswith(('.glb', '.json', '.png'))]
src, dst = args[0], args[1]
png = args[2] if len(args) > 2 else None
bpy.ops.wm.read_factory_settings(use_empty=True)
bpy.ops.import_scene.gltf(filepath=src)
P, F = [], []
for o in bpy.context.scene.objects:
    if o.type == 'MESH':
        m = o.matrix_world
        base = len(P)
        for v in o.data.vertices:
            w = m @ v.co
            P.append((w.x, w.z, -w.y))          # Blender z up -> the model's y up, z front
        o.data.calc_loop_triangles()
        for t in o.data.loop_triangles: F.append([base + i for i in t.vertices])
P = np.array(P); F = np.array(F)
x, y = P[:, 0], P[:, 1]
lo, hi = y.min(), y.max()
H = hi - lo
# the front silhouette as a picture, R pixels to the model's height
R = 400
px = lambda v: (v + 0.6 * H) / H * R
py = lambda v: (v - lo) / H * (R - 1)
W = int(1.2 * R)
mask = np.zeros((R, W), bool)
for f in F:
    ax, ay, bx, by, cx, cy = px(x[f[0]]), py(y[f[0]]), px(x[f[1]]), py(y[f[1]]), px(x[f[2]]), py(y[f[2]])
    x0, x1 = int(max(0, np.floor(min(ax, bx, cx)))), int(min(W - 1, np.ceil(max(ax, bx, cx))))
    y0, y1 = int(max(0, np.floor(min(ay, by, cy)))), int(min(R - 1, np.ceil(max(ay, by, cy))))
    if x1 < x0 or y1 < y0: continue
    gx, gy = np.meshgrid(np.arange(x0, x1 + 1), np.arange(y0, y1 + 1))
    d = (by - cy) * (ax - cx) + (cx - bx) * (ay - cy)
    if abs(d) < 1e-9: continue
    u = ((by - cy) * (gx - cx) + (cx - bx) * (gy - cy)) / d
    v = ((cy - ay) * (gx - cx) + (ax - cx) * (gy - cy)) / d
    mask[y0:y1 + 1, x0:x1 + 1] |= (u >= -0.02) & (v >= -0.02) & (u + v <= 1.02)
N = R
def runs(yy):
    """the stretches of a row that are filled, as (left, right) pairs in model units"""
    r = mask[int(round(py(yy)))]
    out, a = [], None
    for i in range(W):
        if r[i] and a is None: a = i
        if not r[i] and a is not None:
            if i - a >= 2: out.append((a / R * H - 0.6 * H, i / R * H - 0.6 * H))
            a = None
    return out
def row(yy): return yy
ys = np.linspace(lo, hi, N)
# crotch: going up from the knees, the first row where the middle is filled
crotch = None
for yy in ys:
    if yy < lo + 0.2 * H: continue
    if yy > lo + 0.62 * H: break
    if any(a < 0 < b for a, b in runs(yy)): crotch = yy; break
if crotch is None or crotch < lo + 0.24 * H: crotch = lo + 0.44 * H       # a robe to the ground: take the usual proportion
# hands: the points farthest out to the side, below the shoulders
side = np.abs(x)
far = side > 0.93 * side[y < lo + 0.8 * H].max()
far &= y < lo + 0.8 * H
hand = [float(side[far].mean()), float(y[far].mean())]
tip_x = side[far].max()
# the lowest point of each hand region matters more for hanging arms: take the middle of the outer fifth of the arm
# armpit: going up from the waist, the last row where the body's middle run is separate from an arm run
armpit, chest_w = None, None
for yy in ys:
    if yy < crotch + 0.04 * H: continue
    if yy > lo + 0.86 * H: break
    rr = runs(yy)
    mid = [r for r in rr if r[0] < 0 < r[1]]
    out = [r for r in rr if r[0] > 0.03 * H and r[0] > (mid[0][1] if mid else 0)]
    if mid and out: armpit, chest_w = yy, mid[0][1]
    elif armpit is not None and yy > armpit + 0.02 * H: break       # the arm has joined the body
if armpit is None: armpit, chest_w = lo + 0.72 * H, 0.13 * H
# neck: the narrowest row of the middle run above the armpits
neck, best = armpit + 0.07 * H, 1e9
for yy in ys:
    if yy < armpit + 0.04 * H or yy > min(armpit + 0.2 * H, hi - 0.1 * H): continue
    mid = [r for r in runs(yy) if r[0] < 0 < r[1]]
    if mid and mid[0][1] - mid[0][0] < best - 0.004 * H: best, neck = mid[0][1] - mid[0][0], yy
shoulder = [float(chest_w + 0.03 * H), float(min(armpit + 0.08 * H, neck - 0.02 * H))]
# feet: where the lowest tenth of the model stands
low = y < lo + 0.06 * H
foot_x = float(np.abs(x[low]).mean()) if low.any() else 0.08
leg = [r for r in runs(crotch - 0.05 * H) if r[1] > 0.01]
hip_x = float((max(leg[0][0], 0) + leg[0][1]) / 2) if leg and crotch > lo + 0.25 * H and leg[0][0] > -0.02 else foot_x * 0.85
hip_x = min(max(hip_x, 0.04), 0.16)
J = {
    "pelvis": [0, round(float(crotch + 0.035 * H), 3)],
    "waist": [0, round(float(crotch + 0.4 * (armpit - crotch)), 3)],
    "neck": [0, round(float(neck), 3)],
    "crown": [0, round(float(hi - 0.03 * H), 3)],
    "shoulder": [round(shoulder[0], 3), round(shoulder[1], 3)],
    "elbow": [round(0.5 * (shoulder[0] + hand[0]) + 0.004, 3), round(0.5 * (shoulder[1] + hand[1]) + 0.01, 3)],
    "hand": [round(hand[0] - 0.02 * H, 3), round(hand[1] + 0.02 * H, 3)],
    "hip": [round(hip_x, 3), round(float(crotch + 0.035 * H), 3)],
    "knee": [round(0.5 * (hip_x + foot_x), 3), round(float(0.5 * (crotch + 0.035 * H + lo) + 0.02 * H), 3)],
    "foot": [round(foot_x, 3), round(float(lo + 0.02 * H), 3)],
}
json.dump(J, open(dst, "w"))
print("JOINTS", json.dumps(J))

if png:        # the silhouette with the guesses on it and a grid every 0.1, to check and correct by eye
    from PIL import Image, ImageDraw
    im = Image.fromarray((np.where(mask[::-1], 150, 255)).astype(np.uint8)).convert("RGB").resize((W * 2, R * 2))
    dr = ImageDraw.Draw(im)
    sx = lambda v: px(v) * 2
    sy = lambda v: (R - 1 - py(v)) * 2
    for k in range(-5, 6):
        g = k * 0.1
        dr.line([(sx(g), 0), (sx(g), R * 2)], fill=(200, 220, 255)); dr.line([(0, sy(g)), (W * 2, sy(g))], fill=(200, 220, 255))
        dr.text((2, sy(g) - 10), "%.1f" % g, fill=(0, 0, 200)); dr.text((sx(g) + 2, 2), "%.1f" % g, fill=(0, 0, 200))
    for n, (jx, jy) in J.items():
        for sgn in ((1, -1) if jx else (1,)):
            dr.ellipse([sx(sgn * jx) - 5, sy(jy) - 5, sx(sgn * jx) + 5, sy(jy) + 5], fill=(230, 30, 30))
        dr.text((sx(jx) + 7, sy(jy) - 6), n, fill=(0, 0, 0))
    im.save(png)
