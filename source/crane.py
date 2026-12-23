# Builds the crane model.  blender -b --factory-startup -P crane.py -- <output folder> [preview]
# Everything is written in the game's own terms: centimetres, x forward, y right, z up. Each part has its own pivot, listed in the .obj.
# There are no textures of our own: rig.h gives every paint one of the game's materials, and the texture coordinates made here follow the layout of its sheets.
import bpy, bmesh, math, sys, os, random
from mathutils import Vector, Matrix
args = sys.argv[sys.argv.index('--') + 1:]; OUT = args[0]; PREVIEW = 'preview' in args; os.makedirs(OUT, exist_ok=True)
bpy.ops.wm.read_factory_settings(use_empty=True); scene = bpy.context.scene

# ---------------------------------------------------------------- the game's sheets
# Its painted steel shares one sheet of 4 x 4 m. From the top: paint, grooves with scuffed edges, bare metal, more grooves, a row of bolts. It repeats sideways only.
SHEET, PAINT, METAL, SCUFF, STRANDS, BOLTS, BAND = 400, (.015, .605), (.757, .87), (.6290, .6330), (.9572, .9758), (.981, .998), .683   # BAND: the lower edge of the strip of paint under the first groove
CHAIR = {'seat': (.31, .31, .51, .53), 'cushion': (.535, .40, .70, .66)}  # leather and cloth on the sheet of the game's workshop chair
CLEAN = ('rubber', 'label', 'floor', 'cup', 'btn_red', 'btn_green', 'btn_yellow', 'btn_blue', 'btn_white')   # no scuffed edges
GLOW = ['glass', 'glow_lamp', 'glow_cab', 'glow_beacon', 'glow_screen', 'glow_dial']
def material(name):  # only for the preview
    if name in bpy.data.materials: return bpy.data.materials[name]
    m = bpy.data.materials.new(name); m.use_nodes = True; c = {'yellow': (.6, .27, .02), 'red': (.4, .09, .08), 'white': (.5, .5, .48), 'steel': (.35, .35, .35), 'grate': (.2, .2, .2), 'grey': (.13, .14, .15), 'glass': (.5, .6, .62)}.get(name, (.04, .04, .04))
    next(x for x in m.node_tree.nodes if x.type == 'BSDF_PRINCIPLED').inputs['Base Color'].default_value = (*c, 1); return m

# ---------------------------------------------------------------- shapes
parts = {}
class Part:  # y is mirrored on the way into Blender, which is right-handed
    def __init__(s, name, pivot=(0, 0, 0), sheet=SHEET): s.name, s.pivot, s.sheet, s.bm, s.mats, s.shift, s.shapes = name, Vector(pivot), sheet, bmesh.new(), [], Vector(), 0; s.uv = s.bm.loops.layers.uv.new('UVMap'); s.tag = s.bm.faces.layers.int.new('tag'); parts[name] = s   # tag: 0 new, 2 new and a chamfer, 1 done
    def add(s, mat, verts, faces, m=None, smooth=False):
        if mat not in s.mats: s.mats.append(mat)
        vs = [s.bm.verts.new(((q := (m @ Vector(v) if m else Vector(v)) + s.shift - s.pivot).x / 100, -q.y / 100, q.z / 100)) for v in verts]; r = []
        for f in faces:
            try: k = s.bm.faces.new([vs[i] for i in reversed(f)]); k.material_index = s.mats.index(mat); k.smooth = True; r.append(k)
            except ValueError: pass
        return vs, r
    def bevel(s, vs, b, seg=1):
        if b: e = list({e for v in vs for e in v.link_edges if len(e.link_faces) == 2 and e.calc_face_angle(0) > .5}); n = bmesh.ops.bevel(s.bm, geom=e, offset=b / 100, segments=seg, affect='EDGES', profile=.7, clamp_overlap=True)['faces']; [f.__setitem__(s.tag, 2) for f in n]
    def box(s, mat, x, y, z, b=.8, rot=None, about=None, band=False, start=None):
        v = [(x[i & 1], y[i >> 1 & 1], z[i >> 2]) for i in range(8)]; m = None
        if rot: c = Vector(about or ((x[0] + x[1]) / 2, (y[0] + y[1]) / 2, (z[0] + z[1]) / 2)); m = Matrix.Translation(c) @ rot @ Matrix.Translation(-c)
        vs, _ = s.add(mat, v, [(0, 2, 3, 1), (4, 5, 7, 6), (0, 1, 5, 4), (2, 6, 7, 3), (0, 4, 6, 2), (1, 3, 7, 5)], m); s.bevel(vs, min(b, *(abs(a[1] - a[0]) * .3 for a in (x, y, z)))); d = [abs(a[1] - a[0]) for a in (x, y, z)]; L = Vector([(1, 0, 0), (0, 1, 0), (0, 0, 1)][d.index(max(d))]); s.lay(mat, rot.to_3x3() @ L if rot else L, band, start)
    def cyl(s, mat, p, q, r, n=20, r2=None, b=0, caps=True):
        p, q = Vector(p), Vector(q); d = (q - p).normalized(); a = d.orthogonal().normalized(); c = d.cross(a); r2 = r if r2 is None else r2; vs = []
        for o, k in ((p, r), (q, r2)): vs += [o + (a * math.cos(2 * math.pi * i / n) + c * math.sin(2 * math.pi * i / n)) * k for i in range(n)]
        side = [(i, (i + 1) % n, n + (i + 1) % n, n + i) for i in range(n)]; vv, f = s.add(mat, vs, side, None, True)
        s.wrap(mat, p, d, a, c, max(r, r2))
        if caps: s.add(mat, vs, [tuple(reversed(range(n))), tuple(range(n, 2 * n))]); s.lay(mat, a)
    def prism(s, mat, pts, y, b=.6, band=False):  # outline in x,z pushed along y
        n = len(pts); area = sum(pts[i][0] * pts[(i + 1) % n][1] - pts[(i + 1) % n][0] * pts[i][1] for i in range(n)); pts = pts if area > 0 else pts[::-1]
        vs, _ = s.add(mat, [(p[0], y[0], p[1]) for p in pts] + [(p[0], y[1], p[1]) for p in pts], [tuple(range(n)), tuple(reversed(range(n, 2 * n)))] + [(i, n + i, n + (i + 1) % n, (i + 1) % n) for i in range(n)]); s.bevel(vs, b); d = [max(q[0] for q in pts) - min(q[0] for q in pts), abs(y[1] - y[0]), max(q[1] for q in pts) - min(q[1] for q in pts)]; s.lay(mat, Vector([(1, 0, 0), (0, 1, 0), (0, 0, 1)][d.index(max(d))]), band)
    def pipe(s, mat, pts, r, n=8):
        for a, b in zip(pts, pts[1:]): s.cyl(mat, a, b, r, n)
    def sphere(s, mat, c, r, n=14, squash=1):
        vs, fs = [], []; k = n // 2
        for i in range(k + 1):
            for j in range(n): t, u = math.pi * i / k, 2 * math.pi * j / n; vs.append((c[0] + r * math.sin(t) * math.cos(u), c[1] + r * math.sin(t) * math.sin(u), c[2] + r * math.cos(t) * squash))
        for i in range(k):
            for j in range(n): fs.append((i * n + j, (i + 1) * n + j, (i + 1) * n + (j + 1) % n, i * n + (j + 1) % n))
        s.add(mat, vs, fs, None, True); s.lay(mat, Vector((1, 0, 0)))
    def text(s, mat, t, at, size, right, up, depth=.15):  # flat raised lettering; right = the reader's right
        cu = bpy.data.curves.new('t', 'FONT'); cu.body = t; cu.size = size; cu.align_x = 'CENTER'; cu.align_y = 'CENTER'; cu.resolution_u = 2; ob = bpy.data.objects.new('t', cu); scene.collection.objects.link(ob)
        me = ob.evaluated_get(bpy.context.evaluated_depsgraph_get()).to_mesh(); r, u = Vector(right).normalized(), Vector(up).normalized(); n = u.cross(r)  # left-handed axes
        v = [Vector(at) + r * p.co.x + u * p.co.y + n * depth for p in me.vertices]; s.add(mat, v, [tuple(reversed(p.vertices)) for p in me.polygons]); s.lay(mat, r); bpy.data.objects.remove(ob)
    def at(s, v): return Vector((v.co.x * 100, -v.co.y * 100, v.co.z * 100)) + s.pivot
    def new(s): s.shapes += 1; return [f for f in s.bm.faces if f[s.tag] != 1]
    def scale(s, mat, size): # of a sheet, and which strip of it: small bare parts come from the strip of bare metal, 'bolted' is a strip with a row of bolts, best 7 wide
        lo, hi = BOLTS if mat == 'bolted' and size > 3 else METAL if mat in ('steel', 'bolted') and size <= (METAL[1] - METAL[0]) * s.sheet else PAINT; return size / (hi - lo) if lo == BOLTS[0] else max(s.sheet, size / (hi - lo)), lo, hi
    def lay(s, mat, L, band=False, start=None): # flat faces of the newest shape: true to scale, stains running down upright ones, else along L, never the same spot twice
        new = s.new(); [f.normal_update() for f in new]; sides = {}; way = lambda f: tuple(round(k, 1) + 0. for k in f.normal); [sides.setdefault((way(f), f.material_index), []).extend(s.at(l.vert) for l in f.loops) for f in new if f[s.tag] == 0]
        for f in new:
            n = Vector((f.normal.x, -f.normal.y, f.normal.z)); area = sides.get((way(f), f.material_index)); pts = [s.at(l.vert) for l in f.loops]; chamfer = f[s.tag] == 2; f[s.tag] = 1; R = random.Random('%s %d %s' % (s.name, s.shapes, tuple(round(k, 1) + 0. for k in n))); area = pts if chamfer else area; size = lambda d: max(p.dot(d) for p in area) - min(p.dot(d) for p in area)
            if n.length < .5: n = Vector((0, 0, 1))
            if chamfer and mat not in CLEAN and mat not in GLOW and mat not in CHAIR: # the scuffed edge of a groove
                u = max(((pts[i] - pts[i - 1]) for i in range(len(pts))), key=lambda e: e.length).normalized(); v = n.cross(u); lo = min(p.dot(v) for p in pts); w = max(size(v), 1e-6); o = R.random()
                for l, p in zip(f.loops, pts): l[s.uv].uv = (o + p.dot(u) / s.sheet, SCUFF[0] + (p.dot(v) - lo) / w * (SCUFF[1] - SCUFF[0]))
                continue
            flat = abs(n.z) > .6; t = L - n * L.dot(n); t = t.normalized() if t.length > .3 else (max((pts[i] - pts[i - 1] for i in range(len(pts))), key=lambda e: e.length) if flat else n.cross(Vector((0, 0, 1)))).normalized(); v = n.cross(t).normalized()
            if not flat: # upright: v runs down, unless it is taller than the paint on the sheet
                v = (Vector((0, 0, -1)) + n * n.z).normalized(); t = v.cross(n).normalized()
                if (mat == 'bolted' or size(v) > (PAINT[1] - PAINT[0]) * s.sheet) and size(t) < size(v): t, v = v, t
            elif size(v) > size(t): t, v = v, t
            lu, lv = min(p.dot(t) for p in area), min(p.dot(v) for p in area); a, b = size(t), size(v)
            if mat in CHAIR: # one square of leather or cloth
                x0, y0, x1, y1 = CHAIR[mat]; k = max(300, a / (x1 - x0), b / (y1 - y0)); ou, ov = x0 + (x1 - x0 - a / k) * R.random(), y0 + (y1 - y0 - b / k) * R.random()
            else:
                k, lo, hi = s.scale(mat, b); ou, ov = R.random() if start is None else start, lo + (hi - lo - b / k) * R.random()
                if band and not flat and b < (BAND - PAINT[0]) * s.sheet: k = s.sheet; ov = BAND - b / k
            for l, p in zip(f.loops, pts): l[s.uv].uv = (ou + (p.dot(t) - lu) / k, ov + (p.dot(v) - lv) / k)
    def wrap(s, mat, o, d, a, c, r): # the side of a cylinder
        R = None
        for f in s.new():
            R = R or random.Random('%s %d' % (s.name, s.shapes)); f[s.tag] = 1; pts = [s.at(l.vert) - s.shift - o for l in f.loops]; m = sum(pts, Vector()); mid = math.atan2(m.dot(c), m.dot(a)); full = 2 * math.pi * r; k, lo, hi = s.scale(mat, full / 2); long = full > (PAINT[1] - PAINT[0]) * s.sheet; ou, ov = getattr(s, 'spot', None) or (R.random(), R.random()); s.spot = ou, ov; turns = max(1, round(full / s.sheet))
            for l, p in zip(f.loops, pts):
                g = (mid + (math.atan2(p.dot(c), p.dot(a)) - mid + math.pi) % (2 * math.pi) - math.pi + math.pi) / (2 * math.pi); h = p.dot(d)
                if mat == 'wire': l[s.uv].uv = (ou + h / 1e4, STRANDS[0] + (STRANDS[1] - STRANDS[0]) * g)   # stretched to length later, so nothing along it
                elif long: l[s.uv].uv = (ou + g * turns, PAINT[0] + .02 + (h % (s.sheet * .5)) / s.sheet)
                else: l[s.uv].uv = (ou + h / s.sheet + (3e-5 if mid > 0 else 0), lo + (hi - lo - full / 2 / k) * ov + (1 - abs(2 * g - 1)) * full / 2 / k)   # there and back again, so that there is no seam; the bit extra keeps the two halves apart for the normal map
        s.spot = None
    def bolts(s, mat, pts, d, r=1.6, h=1.2):
        for p in pts: s.cyl(mat, p, Vector(p) + Vector(d) * h, r, 6)
R = lambda deg, ax: Matrix.Rotation(math.radians(deg), 4, ax)

# trolley: origin between the two runway beams, z = 0 at their underside. x across the boom, y along it
RAIL = 391.7
t = Part('trolley')
for sx in (-1, 1):
    X = sx * RAIL; t.box('red', (X - 40, X + 40), (-175, 175), (-54, -14), 2)
    for y in (-130, 130):
        for o in (-1, 1): a = X + o * 33; t.box('yellow', (min(a, a + o * 6), max(a, a + o * 6)), (y - 34, y + 34), (-20, 26), 1.2); t.cyl('steel', (a + o * 6, y - 18, 15), (a + o * 9, y - 18, 15), 6, 12); t.cyl('steel', (a + o * 6, y + 18, 15), (a + o * 9, y + 18, 15), 6, 12)
    for e in (-1, 1): t.box('rubber', (X - 14, X + 14), (min(e * 175, e * 189), max(e * 175, e * 189)), (-44, -24), 3); t.box('yellow', (X - 41, X + 41), (min(e * 150, e * 164), max(e * 150, e * 164)), (-55, -13), .5)
for y in (-105, 105):
    t.box('red', (-RAIL, RAIL), (y - 26, y + 26), (-52, -16), 2); t.box('red', (-RAIL, RAIL), (y - 32, y + 32), (-20, -16), .6); t.box('red', (-RAIL, RAIL), (y - 32, y + 32), (-54, -50), .6)
    for x in range(-330, 331, 110):
        if abs(x) > 60: t.box('red', (x - 1.5, x + 1.5), (y - 31, y + 31), (-50, -20), .4)
t.box('red', (-150, 150), (-150, 150), (-58, -44), 2); t.cyl('steel', (0, 0, -58), (0, 0, -70), 118, 48); t.cyl('dark', (0, 0, -66), (0, 0, -76), 128, 48)
t.bolts('steel', [(111 * math.cos(a * math.pi / 12), 111 * math.sin(a * math.pi / 12), -44) for a in range(24)], (0, 0, 1), 2.4, 2)
for s in (-1, 1):  # travel motors, slewing motor, cable box
    t.cyl('grey', (s * 300, s * -20, 2), (s * 300, s * 48, 2), 15, 20); t.cyl('dark', (s * 300, s * 48, 2), (s * 300, s * 58, 2), 12, 16); t.box('grey', (s * 300 - 18, s * 300 + 18), (-22 if s > 0 else -4, 4 if s > 0 else 22), (-16, 18), 1.5); t.cyl('steel', (s * 318, s * -10, 0), (s * 356, s * -10, 0), 4, 10)
    for i in range(6): y = s * (2 + i * 8); t.cyl('grey', (s * 300, y, 2), (s * 300, y + 2, 2), 17, 20)
t.box('grey', (-60, 40), (30, 110), (-44, -8), 2); t.box('dark', (-54, 34), (109, 111), (-40, -12), .3); t.cyl('grey', (90, -60, -44), (90, -60, 10), 17, 20); t.cyl('dark', (90, -60, 10), (90, -60, 16), 13, 16)
t.text('label', 'SWL 12,5 t', (190, -137.4, -35), 24, (-1, 0, 0), (0, 0, 1)); t.text('label', 'SWL 12,5 t', (-190, 137.4, -35), 24, (1, 0, 0), (0, 0, 1))
w = Part('wheel'); w.cyl('steel', (-6, 0, 0), (6, 0, 0), 9, 24); w.cyl('steel', (5, 0, 0), (7.5, 0, 0), 11, 24); w.cyl('dark', (-7, 0, 0), (8, 0, 0), 3, 10)
for i in range(5): a = i * 2 * math.pi / 5; w.cyl('dark', (-6.4, 6 * math.cos(a), 6 * math.sin(a)), (-6, 6 * math.cos(a), 6 * math.sin(a)), 1.6, 8)

# slewing body: origin on the turning axis at the top face of the turntable, arm along +x
b = Part('body'); b.cyl('dark', (0, 0, 0), (0, 0, -14), 124, 48); b.cyl('red', (0, 0, -8), (0, 0, -26), 112, 48)
b.prism('red', [(-228, -20), (110, -20), (110, -60), (70, -140), (-228, -140)], (-84, 84), 3, band=True); b.box('red', (-215, 60), (-88, 88), (-32, -26), 1); b.box('yellow', (-229, 72), (-86, 86), (-146, -138), 1)
for s in (-1, 1):
    y = s * 84; o = lambda d: (min(y, y + s * d), max(y, y + s * d))
    for x in (-205, -120): b.box('dark', (x, x + 70), o(1.5), (-122, -48), .5); [b.box('grey', (x + 4, x + 66), o(4), (z, z + 5), .6, R(-s * 24, 'X')) for z in range(-116, -52, 9)]
    b.box('grey', (-36, 34), o(2), (-126, -44), 1.5); b.box('steel', (24, 28), o(5), (-92, -78), .6); b.bolts('steel', [(x, y, z) for x in (-31, 29) for z in (-121, -49)], (0, s, 0), 1.5, 3)
b.box('dark', (-326, -226), (-112, 112), (-152, -26), 4, band=True); [b.box('bolted', (x - 3.4, x + 3.4), (s * 112 - .6, s * 112 + .6), (-149, -29), .2) for x in (-300, -252) for s in (-1, 1)]; [b.box('bolted', (-327, -325.4), (y - 3.4, y + 3.4), (-131, -47), .2) for y in (-52, 52)]; [b.box('grey', (x - 5, x + 5), (y - 2, y + 2), (-27, -17), 1) for x in (-304, -248) for y in (-70, 70)]; b.box('yellow', (-330, -322), (-114, 114), (-154, -132), 1); b.box('yellow', (-330, -322), (-114, 114), (-46, -24), 1); b.text('label', '8 t', (-331, 0, -89), 40, (0, 1, 0), (0, 0, 1)); b.bolts('steel', [(-326, y, z) for y in (-98, 98) for z in (-122, -56)], (-1, 0, 0), 4, 4)
b.box('yellow', (60, 128), (-52, 52), (-138, -24), 2); b.pipe('dark', [(-100, -70, -146), (-100, -70, -158), (40, -70, -158), (92, -70, -170)], 3.5)
b.cyl('dark', (-120, 0, -140), (-120, 0, -156), 8, 14)                                        # beacon foot
INSIDE = 200   # things seen from close by are laid out twice as fine
bc = Part('beacon', (-120, 0, -156)); bc.cyl('glow_beacon', (-120, 0, -156), (-120, 0, -172), 9, 18, 7.5); bc.cyl('dark', (-120, 0, -172), (-120, 0, -174), 7.5, 18); bc.box('dark', (-128.5, -127), (-6, 6), (-171, -157), .2)

# the arm: three box girders, each sliding inside the one before. Their running flanges are all at the same height, for the carriage
BOTTOM = -133
def girder(p, x0, x1, half, top, mat, flange, stiff):
    z0 = BOTTOM + 3; p.box(mat, (x0, x1), (-half, half), (z0, top), 2.5, band=True); [p.box('steel', (x0, x1), (-flange + i * flange * 2 / 3, -flange + (i + 1) * flange * 2 / 3), (BOTTOM + (3 - stiff) * .25, z0 - (3 - stiff) * .25), .4) for i in range(3)]; n = max(2, round((x1 - x0) / 130)); w = (x1 - x0) / n
    for s in (-1, 1):
        y = s * half; o = lambda d: (min(y, y + s * d), max(y, y + s * d))
        for i in range(n):
            a = x0 + i * w
            if stiff == 3:
                if i: p.box(mat, (a - 2, a + 2), o(5), (z0, top - 2), .6)
                if i != 4:
                    q = [(a + 22, z0 + 18), (a + w - 22, z0 + 18), (a + w - 34, top - 18), (a + 34, top - 18)]; e = [(a + 16.5, z0 + 14), (a + w - 16.5, z0 + 14), (a + w - 30.5, top - 14), (a + 30.5, top - 14)]; p.prism('dark', q, o(.8), .2); [p.prism(mat, [e[j], e[(j + 1) % 4], q[(j + 1) % 4], q[j]], o(2.6), .7) for j in range(4)]
            else: p.box('dark', (a + 24, a + w - 24), o(.5), ((z0 + top) / 2 - 14, (z0 + top) / 2 + 14), .2)
A = Part('arm1'); girder(A, 100, 1260, 42, -36, 'yellow', 58, 3)
A.box('red', (1236, 1264), (-50, 50), (BOTTOM + 3.2, -28), 1.5); A.box('red', (100, 124), (-50, 50), (BOTTOM + 3.2, -28), 1.5); A.pipe('dark', [(110, 47, -44), (1230, 47, -44)], 2.2); A.pipe('dark', [(110, 47, -52), (1230, 47, -52)], 1.6)
for x in range(180, 1200, 130): A.box('steel', (x - 2, x + 2), (42, 50), (-56, -40), .4)
for s in (-1, 1): A.text('dark', 'DEPOT A', (680, s * 43.6, -82), 21, (s, 0, 0), (0, 0, 1))
B = Part('arm2'); girder(B, 150, 1230, 36, -44, 'yellow', 57.6, 2); B.box('red', (1212, 1234), (-41, 41), (BOTTOM + 3.2, -39), 1.2)
C = Part('arm3'); girder(C, 150, 1200, 30, -52, 'yellow', 57.2, 1); C.box('red', (1184, 1206), (-58, 58), (BOTTOM, -47), 1.5); C.box('rubber', (1206, 1216), (-20, 20), (-112, -92), 2)
for s in (-1, 1): C.box('dark', (1190, 1212), (s * 46 - 9, s * 46 + 9), (BOTTOM - 14, BOTTOM - 1), 1.2, R(28, 'Y')); C.box('glow_lamp', (1206.5, 1207.6), (s * 46 - 7, s * 46 + 7), (BOTTOM - 17, BOTTOM - 6), 0, R(28, 'Y'))
C.cyl('glow_beacon', (1195, 0, -47), (1195, 0, -40), 4, 12)

# hoist carriage under the arm: origin at the running flange, centre
c = Part('carriage')
for s in (-1, 1):
    c.box('red', (-58, 58), (min(s * 61, s * 68), max(s * 61, s * 68)), (-34, 14), 1.5)
    for x in (-40, 40): c.cyl('steel', (x, s * 52, 9), (x, s * 61, 9), 5.6, 16); c.cyl('dark', (x, s * 68, 9), (x, s * 71, 9), 4, 10); c.cyl('rubber', (x, s * 40, -6.5), (x, s * 56, -6.5), 5.8, 14)
c.box('red', (-58, 58), (-68, 68), (-32, -14), 2); c.box('yellow', (-60, -52), (-69, 69), (-36, -12), .8); c.box('yellow', (52, 60), (-69, 69), (-36, -12), .8)
for x in (-36, 36):
    for s in (-1, 1): c.box('grey', (x - 13, x + 13), (s * 30 - 7.5, s * 30 - 5), (-54, -32), .8); c.box('grey', (x - 13, x + 13), (s * 30 + 5, s * 30 + 7.5), (-54, -32), .8); c.cyl('steel', (x, s * 30 - 9, -46), (x, s * 30 + 9, -46), 2.4, 10)
sh = Part('sheave'); sh.cyl('steel', (0, -3.6, 0), (0, -1.4, 0), 11.5, 28); sh.cyl('steel', (0, 1.4, 0), (0, 3.6, 0), 11.5, 28); sh.cyl('dark', (0, -1.5, 0), (0, 1.5, 0), 9.4, 28)
for i in range(6): a = i * math.pi / 3; [sh.cyl('dark', (6.4 * math.cos(a), s * 3.5, 6.4 * math.sin(a)), (6.4 * math.cos(a), s * 3.9, 6.4 * math.sin(a)), 1.7, 8) for s in (-1, 1)]
rp = Part('rope'); rp.cyl('wire', (0, 0, 0), (0, 0, -100), 1.5, 8, caps=False)                # stretched to length by the mod

# spreader: origin level with the container roof, between its four corner castings. Those are blocks at x = +-125, y = +-145 with a hole through them along x, 9 above the roof
q = Part('spreader'); q.box('yellow', (-190, 190), (-24, 24), (16, 50), 2.5); q.box('dark', (-186, 186), (-24.6, 24.6), (28, 38), .3)
for x in (-1, 1):
    q.box('rubber', (x * 176 - 10, x * 176 + 10), (-20, 20), (0, 6), 1); q.box('dark', (x * 176 - 12, x * 176 + 12), (-22, 22), (6, 18), 1)
    q.box('yellow', (x * 125 - 20, x * 125 + 20), (-152, 152), (26, 48), 2.5); q.box('dark', (x * 125 - 14, x * 125 + 14), (-128, 128), (18, 27), 1)
    for s in (-1, 1):
        Y = s * 145.3; w = (Y - 7.3, Y + 6.7) if s > 0 else (Y - 6.7, Y + 7.3)
        for e in (-1, 1): X = x * 125 + e * 25; q.box('red', (X - 3, X + 3), w, (2, 49), 1.2); q.cyl('steel', (X - 3.9, Y, 9), (X + 3.9, Y, 9), 5.6, 20)   # the casting fits between these two, the pin goes through all three
        q.cyl('dark', (x * 38, Y, 9), (x * 97, Y, 9), 5.6, 20); q.cyl('steel', (x * 88, Y, 9), (x * 93, Y, 9), 6.3, 20); q.cyl('steel', (x * 38, Y, 9), (x * 42, Y, 9), 6.3, 20)   # its cylinder
        q.pipe('dark', [(x * 45, Y - s * 4, 13), (x * 34, Y - s * 12, 30), (x * 34, s * 100, 44), (x * 34, s * 26, 44)], 1.3)
        q.bolts('steel', [(x * 125 + i * 11, s * j, 48) for i in (-1, 1) for j in (136, 146)], (0, 0, 1))
for s in (-1, 1): q.box('yellow', (-106, 106), (min(s * 139, s * 151), max(s * 139, s * 151)), (17, 30), 1.5)
q.cyl('dark', (0, 0, 49), (0, 0, 55), 44, 36); q.box('red', (-60, 60), (-34, 34), (44, 51), 2)
bl = Part('block'); bl.cyl('steel', (0, 0, 55), (0, 0, 59), 40, 36); bl.box('red', (-52, 52), (-44, 44), (59, 68), 2)   # keeps facing the arm while the spreader turns under it
for x in (-36, 36):
    for s in (-1, 1): bl.box('grey', (x - 13, x + 13), (s * 30 - 7.5, s * 30 - 5), (66, 88), .8); bl.box('grey', (x - 13, x + 13), (s * 30 + 5, s * 30 + 7.5), (66, 88), .8); bl.cyl('steel', (x, s * 30 - 9, 78), (x, s * 30 + 9, 78), 2.4, 10)
for x0, x1, h, z in ((90, 170, 20, 72), (-170, -100, 16, 66)): # hydraulics and electrics
    q.box('grey', (x0, x1), (-h, h), (52, z), 2); q.box('grey', (x0 + 5, x1 - 5), (-h + 4, h - 4), (z - .5, z + 1.4), .6); q.bolts('steel', [(x, y, z) for x in (x0 + 3, x1 - 3) for y in (-h + 3, h - 3)], (0, 0, 1), 1.1, .9); [q.box('dark', (x - 4, x + 4), (-h - 3, h + 3), (49, 52.6), .5) for x in (x0 + 10, x1 - 10)]
    for s in (-1, 1): [q.box('dark', (x, x + 3), (min(s * h, s * h + s * .8), max(s * h, s * h + s * .8)), (55, z - 4), .2) for x in range(x0 + 22, x1 - 20, 6)]
q.pipe('dark', [(90, 8, 58), (58, 8, 50)], 2); q.pipe('dark', [(-100, 8, 58), (-58, 8, 50)], 2)
for s in (-1, 1): q.text('label', 'KEEP CLEAR', (s * 74, s * 25, 33), 9, (s, 0, 0), (0, 0, 1)); q.box('glow_beacon', (s * 180 - 5, s * 180 + 5), (-5, 5), (50, 54), 0)
pn = Part('pin'); pn.cyl('steel', (0, 0, 0), (54, 0, 0), 3, 20); pn.cyl('steel', (54, 0, 0), (58, 0, 0), 3, 20, 1.8)   # slides out towards +x

def grating(p, x, y, z): # a frame, round rods along it and across, as the game's own
    p.box('grate', (x[0], x[1]), (y[0], y[0] + 4), (z - 7, z), .5); p.box('grate', (x[0], x[1]), (y[1] - 4, y[1]), (z - 7, z), .5); p.box('grate', (x[0], x[0] + 4), y, (z - 7, z), .5); p.box('grate', (x[1] - 4, x[1]), y, (z - 7, z), .5)
    n = max(2, round((y[1] - y[0] - 8) / 6)); [p.cyl('steel', (x[0] + 3, q, z - 1.4), (x[1] - 3, q, z - 1.4), 1.25, 6, caps=False) for q in (y[0] + 4 + (i + .5) * (y[1] - y[0] - 8) / n for i in range(n))]
    n = max(1, round((x[1] - x[0]) / 15)); [p.cyl('steel', (x[0] + i * (x[1] - x[0]) / n, y[0] + 3, z - 3.2), (x[0] + i * (x[1] - x[0]) / n, y[1] - 3, z - 3.2), 1.25, 6, caps=False) for i in range(1, n)]
# operator's cab: hangs under the body. Same origin as the body
X0, X1, Y0, Y1, Z0, Z1 = 36, 330, -98, 98, -388, -158; k = Part('cab'); SL = 34   # the windscreen leans out by SL at the top
k.box('white', (X0, X1 - 4), (Y0, Y1), (Z1 - 10, Z1), 2.5); k.box('dark', (X0 + 4, X1 - 12), (Y0 + 5, Y1 - 5), (Z1 - 13, Z1 - 10), .5)
k.box('white', (X0, 236), (Y0, Y1), (Z0, Z0 + 9), 1.5); k.box('floor', (X0 + 5, 236), (Y0 + 5, Y1 - 5), (Z0 + 9, Z0 + 11), .4)                 # floor, and the glass one in front of it
k.box('white', (236, X1 - SL), (Y0, Y0 + 9), (Z0, Z0 + 9), 1.2); k.box('white', (236, X1 - SL), (Y1 - 9, Y1), (Z0, Z0 + 9), 1.2); k.box('white', (X1 - SL - 9, X1 - SL), (Y0, Y1), (Z0, Z0 + 9), 1.2); k.box('white', (236, X1 - SL), (-4, 4), (Z0, Z0 + 8), .8)
k.box('glass', (237, X1 - SL - 9), (Y0 + 9, Y1 - 9), (Z0 + 3, Z0 + 4.6), 0)
for y in (Y0, Y1 - 8): k.prism('white', [(X1 - SL - 9, Z0 + 6), (X1 - SL, Z0 + 6), (X1 - 4, Z1 - 6), (X1 - 13, Z1 - 6)], (y, y + 8), 1.6)            # front posts
k.prism('glass', [(X1 - SL - 5, Z0 + 9), (X1 - SL - 3.6, Z0 + 9), (X1 - 8, Z1 - 11), (X1 - 9.4, Z1 - 11)], (Y0 + 8, Y1 - 8), 0)
k.prism('dark', [(X1 - SL + 3 - 9, Z0 + 56), (X1 - SL + 11 - 4, Z0 + 56), (X1 - SL + 12 - 4, Z0 + 61), (X1 - SL + 4 - 9, Z0 + 61)], (Y0 + 8, Y1 - 8), .5)
k.box('white', (X0, X0 + 7), (Y0, Y1), (Z0 + 6, Z1 - 6), 1, band=True); k.box('grey', (X0 + 7, X0 + 9), (Y0 + 6, Y1 - 6), (Z0 + 10, Z1 - 12), .5)                 # back wall, with panel lines
for y in (-50, 2, 54): k.box('dark', (X0 + 9, X0 + 9.6), (y - .8, y + .8), (Z0 + 12, Z1 - 14), .1)
for z in (-330, -240): k.box('dark', (X0 + 9, X0 + 9.6), (Y0 + 8, Y1 - 8), (z - .8, z + .8), .1)
for y0, y1, door in ((Y0, Y0 + 7, False), (Y1 - 7, Y1, True)):                                 # left side: low wall and window. Right side: the doorway, x 104..196
    k.box('white', (X0, 104 if door else X0 + 12), (y0, y1), (Z0 + 6, Z1 - 6), 1, band=True); k.box('white', (196, 206) if door else (190, 198), (y0, y1), (Z0 + 6, Z1 - 6), 1)
    if door: k.box('white', (100, 200), (y0, y1), (-178, Z1 - 6), 1)
    else: k.box('white', (X0, 200), (y0, y1), (Z0 + 6, -308), 1, band=True); k.box('white', (X0, 200), (y0, y1), (-176, Z1 - 6), 1); k.box('glass', (X0 + 12, 190), (y0 + 2.6, y0 + 4), (-308, -176), 0)
    k.prism('white', [(200, Z0 + 6), (X1 - SL - 4, Z0 + 6), (X1 - SL + 6, -324), (200, -324)], (y0, y1), 1, band=True); k.prism('glass', [(202, -324), (X1 - SL + 4, -324), (X1 - 11, -170), (202, -170)], (y0 + 2.6, y0 + 4), 0); k.box('white', (200, X1 - 10), (y0, y1), (-172, Z1 - 6), 1)
k.box('yellow', (X0 - 1, X1 - SL - 4), (Y0 - 1, Y0 + 1), (-330, -320), .3); k.box('yellow', (206, X1 - SL + 4), (Y1 - 1, Y1 + 1), (-330, -320), .3); k.box('yellow', (X0 - 1, X0 + 1), (Y0, Y1), (-330, -320), .3)
for x in (110, 270):                                                                          # hangers up to the body and arm
    for y in (-66, 66): k.box('red', (x - 9, x + 9), (y - 6, y + 6), (Z1 - 2, -134), 1.5)
k.box('red', (92, 300), (-74, 74), (-146, -136), 1.5); k.box('grey', (150, 230), (-90, -50), (Z1, Z1 + 15), 2); [k.box('dark', (154 + i * 9, 159 + i * 9), (-91, -89), (Z1 + 2, Z1 + 13), .3) for i in range(8)]
grating(k, (100, 206), (98, 180), Z0 + 4.6)  # balcony by the door
k.pipe('yellow', [(100, 178, Z0 + 4), (100, 178, -286), (206, 178, -286), (206, 178, Z0 + 4)], 2.4, 10); k.pipe('yellow', [(100, 178, -334), (206, 178, -334)], 2, 8); k.pipe('yellow', [(100, 178, -286), (100, 100, -286)], 2.4, 10); k.pipe('yellow', [(100, 178, -334), (100, 100, -334)], 2, 8)
for z in (Z0 + 7, Z1 - 14): k.box('bolted', (X0 - .5, X0 + .2), (Y0 + 2, Y1 - 2), (z, z + 6.8), .15)        # bolted strips along the edges of the back and the sides
for y0 in (Y0 + 1, Y1 - 8.8): k.box('bolted', (X0 - .6, X0 + .2), (y0, y0 + 6.8), (Z0 + 14, Z1 - 14.2), .15)
k.box('bolted', (X0 + 2, X1 - SL - 4), (Y0 - .5, Y0 + .2), (Z0 + 7, Z0 + 13.8), .15); k.box('bolted', (206, X1 - SL - 4), (Y1 - .2, Y1 + .5), (Z0 + 7, Z0 + 13.8), .15); k.box('bolted', (X0 + 2, 103), (Y1 - .2, Y1 + .5), (Z0 + 7, Z0 + 13.8), .15)
k.text('dark', 'CRANE', (138, Y0 - .1, -350), 22, (-1, 0, 0), (0, 0, 1))
# inside: seat, consoles, monitor arm, lamp, heater, extinguisher, papers
t = Part('seat', (168, 0, Z0 + 11), INSIDE)   # slides back on its rails and turns to the door
t.cyl('dark', (168, 0, Z0 + 11), (168, 0, -346), 13, 20); t.cyl('dark', (168, 0, Z0 + 11), (168, 0, Z0 + 15), 25, 28); t.box('dark', (140, 200), (-24, 24), (-348, -340), 2); t.box('seat', (138, 204), (-27, 27), (-341, -324), 5); t.box('cushion', (143, 202), (-17, 17), (-326, -322.6), 1.6)
t.box('seat', (126, 142), (-26, 26), (-326, -252), 5, R(-9, 'Y'), (136, 0, -326)); t.box('cushion', (139, 143.6), (-19, 19), (-318, -258), 1.8, R(-9, 'Y'), (136, 0, -326)); t.box('seat', (112, 124), (-15, 15), (-248, -226), 4, R(-9, 'Y')); t.pipe('steel', [(122, -8, -256), (117, -8, -240)], 1.4); t.pipe('steel', [(122, 8, -256), (117, 8, -240)], 1.4)
for s in (-1, 1): t.box('seat', (140, 200), (s * 23 - 6, s * 23 + 6), (-328, -319), 3); t.pipe('dark', [(142, s * 30, -340), (142, s * 34, -308)], 2.4)
for s in (-1, 1): k.box('steel', (72, 212), (s * 15 - 2, s * 15 + 2), (Z0 + 10.5, Z0 + 12.5), .3)
for s in (-1, 1):
    k.box('dark', (150, 232), (s * 44 - 15, s * 44 + 15), (-376, -308), 3); k.box('grey', (148, 236), (s * 44 - 17, s * 44 + 17), (-309, -303), 1.5); k.box('seat', (140, 186), (s * 44 - 9, s * 44 + 9), (-303, -298), 2)
    k.cyl('rubber', (212, s * 44, -303), (212, s * 44, -298), 8.5, 20, 5.5); k.box('steel', (150, 151), (s * 44 - 12, s * 44 + 12), (-370, -314), .2)
k.box('yellow', (225, 235), (32, 56), (-303.4, -302.7), .1)
k.pipe('dark', [(292, 70, Z0 + 9), (282, 70, -316), (262, 60, -296)], 2.6, 10); k.box('dark', (256, 262), (34, 84), (-312, -276), 2, R(16, 'Z')); k.box('glow_screen', (255.2, 256), (37, 81), (-309, -279), 0, R(16, 'Z'), (259, 59, -294))
k.pipe('dark', [(292, -70, Z0 + 9), (284, -70, -330), (268, -66, -316)], 2.4, 10); k.box('dark', (262, 268), (-84, -48), (-328, -300), 2, R(-16, 'Z')); G = lambda x, y, z: Vector((265, -66, z)) + R(-16, 'Z') @ Vector((x - 265, y + 66, 0))   # on the face of the box, turned with it
for y, q in ((-57, -40), (-75, 25)):
    A_ = lambda d, a: (y + d * math.sin(math.radians(a)), -309 + d * math.cos(math.radians(a))); k.cyl('dark', G(262.2, y, -309), G(261.6, y, -309), 7.5, 24); k.cyl('label', G(261.8, y, -309), G(261.3, y, -309), 6.6, 24); [k.cyl('dark', G(261.4, *A_(5.2, a)), G(261.1, *A_(5.2, a)), .5 if a % 60 else .75, 6) for a in range(-120, 121, 30)]
    k.pipe('btn_red', [G(261.1, y, -309), G(261.1, *A_(4.4, q))], .35, 6); k.cyl('dark', G(261.4, y, -309), G(260.7, y, -309), .9, 10)
[k.cyl('glow_dial', G(262.2, -57 - i * 9, -322), G(261.2, -57 - i * 9, -322), 1.5, 10) for i in range(3)]
k.box('dark', (150, 190), (-14, 14), (Z1 - 16, Z1 - 12), 1.2); k.box('glow_cab', (153, 187), (-11, 11), (Z1 - 17, Z1 - 15.6), 0)
k.box('dark', (268, 300), (-20, 20), (Z1 - 22, Z1 - 12), 1.5)                                   # overhead switch box
k.shift = Vector((X0 - 78, 0, 0))                                                               # what stands at the back wall
k.cyl('btn_red', (92, 80, -376), (92, 80, -338), 7, 18); k.cyl('dark', (92, 80, -338), (92, 80, -331), 3, 12); k.pipe('rubber', [(92, 80, -333), (96, 74, -340), (97, 73, -358)], 1.2); k.box('steel', (87, 94), (73, 87), (-352, -349), .3)
k.box('grey', (87, 100), (-20, 20), (-376, -346), 1.5); [k.box('dark', (99.8, 100.6), (-17 + i * 6, -13.5 + i * 6), (-372, -350), .2) for i in range(6)]
k.box('orange', (87, 88.6), (40, 72), (-262, -214), .5); k.box('label', (88.6, 88.9), (43, 69), (-259, -219), .1); [k.box('dark', (88.8, 89.05), (46, 66 - 7 * (i % 3)), (-227 - i * 6, -225.6 - i * 6), .05) for i in range(6)]; k.box('steel', (88.6, 89.8), (51, 61), (-219.5, -215), .3)   # out of the way of the seat
k.box('dark', (87, 122), (-92, -40), (Z0 + 11, -346), 1.5); k.box('dark', (87, 122), (-92, -40), (-292, -289), 1); k.box('dark', (87, 122), (-92, -87.4), (-346, -290), .8); k.box('dark', (87, 122), (-42, -40), (-346, -290), .8); k.box('dark', (87, 89), (-92, -40), (-346, -290), .5)  # cupboard
k.box('dark', (89, 120), (-90, -42), (-320, -318.6), .3); k.cyl('cup', (106, -56, -318.6), (106, -56, -309), 3.8, 18, 4.3); k.box('label', (96, 116), (-86, -72), (-318.6, -314), .6); k.box('btn_blue', (97, 116), (-86, -73), (-314, -311), .5); k.cyl('steel', (104, -66, -346), (104, -66, -328), 4.4, 18); k.cyl('dark', (104, -66, -328), (104, -66, -324), 3.6, 14); k.box('orange', (94, 116), (-90, -78), (-346, -334), 1)
k.box('dark', (100, 116), (-88, -44), (-289, -286), .8); k.shift = Vector()

d = Part('door', (196.5, 94.5, -283))                                                     # slides: a little outwards, then forwards along the side of the cab
d.box('white', (105, 195), (92, 97), (Z0 + 12, -300), 1, band=True); d.box('white', (105, 116), (92, 97), (-302, -179), 1); d.box('white', (184, 195), (92, 97), (-302, -179), 1); d.box('white', (105, 195), (92, 97), (-190, -179), 1); d.box('glass', (115, 185), (93.8, 95.2), (-301, -189), 0)
d.box('yellow', (106, 194), (96.6, 97.6), (-330, -320), .2); d.box('dark', (106, 118), (90, 92.4), (-300, -280), .8); d.box('grey', (112, 188), (91, 92.2), (-372, -308), .8)
for x in (122, 178): d.box('steel', (x - 5, x + 5), (96, 101.8), (-186, -180), .4); d.box('steel', (x - 5, x + 5), (100.7, 101.8), (-186, -166), .3); d.cyl('dark', (x, 98.2, -170), (x, 100.9, -170), 3, 20)   # hangers with rollers, and the rails they run on
k.box('grey', (98, 298), (98, 100.5), (-177, -174), .4); k.box('grey', (98, 298), (98, 100.5), (-166, -163), .4); k.box('grey', (206, 292), (98, 100), (Z0 + 4, Z0 + 8), .4)
h = Part('handle', (111, 90, -290), INSIDE); [h.box('steel', (110, 128), (min(y, y + e * 4), max(y, y + e * 4)), (-291.6, -288.4), .7) for y, e in ((90, -1), (97, 1))]; h.cyl('steel', (111, 86, -290), (111, 101, -290), 2.2, 12)
l = Part('locker', (123 + X0 - 78, -87.5, -318), INSIDE); l.shift = Vector((X0 - 78, 0, 0)); l.box('grey', (122.2, 124.4), (-87.2, -40.5), (-345, -290.5), .8); l.box('steel', (124.4, 127), (-49, -47), (-326, -310), .5); l.text('label', 'CREW', (124.5, -68, -302), 6, (0, -1, 0), (0, 0, 1)); l.box('btn_green', (124.3, 124.6), (-80, -56), (-322, -308), .05)
for n, s in (('stick_l', -1), ('stick_r', 1)):
    j = Part(n, (212, s * 44, -301), INSIDE); j.cyl('dark', (212, s * 44, -301), (211, s * 44, -286), 2, 12); j.cyl('rubber', (212, s * 44, -300), (212, s * 44, -293), 5.6, 28, 2.4); j.cyl('rubber', (211, s * 44, -287), (208.5, s * 44, -269), 3.2, 28, 3.9); j.sphere('rubber', (208.4, s * 44, -268.5), 4, 24, .7); j.box('btn_red' if s > 0 else 'btn_yellow', (209.5, 211.5), (s * 44 - 1.4, s * 44 + 1.4), (-273, -269), .4)
def button(n, mat, x, y, z=-303, r=3.4): p = Part(n, (x, y, z), INSIDE); p.cyl('dark', (x, y, z), (x, y, z + 1.2), r + 1, 28); p.cyl(mat, (x, y, z), (x, y, z + 2.6), r, 28); p.cyl(mat, (x, y, z + 2.6), (x, y, z + 3), r, 28, r - .5)
button('btn_grab', 'btn_green', 194, 50); button('btn_park', 'btn_blue', 194, 38); button('btn_horn', 'btn_yellow', 194, -38); button('btn_speed', 'btn_white', 194, -50)
e = Part('btn_stop', (230, 44, -303), INSIDE); e.cyl('dark', (230, 44, -303), (230, 44, -300.6), 2.6, 16); e.cyl('btn_red', (230, 44, -300.8), (230, 44, -298.6), 4.6, 20, 3.9)
for n, y in (('sw_cab', -11), ('sw_work', 0), ('sw_beacon', 11)): g = Part(n, (284, y, -180), INSIDE); g.box('btn_white', (280, 288), (y - 2.2, y + 2.2), (-182.6, -179.4), .5)
v = Part('wiper', (323, 0, -172), INSIDE); v.cyl('dark', (322, 0, -172), (326, 0, -172), 2.4, 16); ln, k1 = 70, 29.6 / 210; v.pipe('dark', [(324.8, 0, -172), (324.8 - ln * k1, 0, -172 - ln)], .9, 6); v.prism('rubber', [(322.2 - 24 * k1, -196), (324.4 - 24 * k1, -196), (324.4 - (ln + 22) * k1, -172 - ln - 22), (322.2 - (ln + 22) * k1, -172 - ln - 22)], (-.6, .6), 0)   # in front of the glass; at 58 degrees its end stays 12 short of the corner posts

# ---------------------------------------------------------------- the way up: in cab coordinates of the folded crane. The walkway's floor is at z 251, its railing at x 187..203, the top of the end beam at z 211, x 257..339
WI, W1, WM, LX, DECK, LOW = 112, 190, 138, 515, 386, -386      # sides of the landing, middle, ladder, floor of the platform and of the landing
def ladder(p, x, z0, z1, first=10):
    for y in (WM - 30, WM + 30): p.box('yellow', (x - 2, x + 4), (y - 2, y + 2), (z0, z1), .6)
    for i in range(int((z1 - z0 - first - 2) // 30) + 1): p.cyl('steel', (x + 1, WM - 30, z0 + first + i * 30), (x + 1, WM + 30, z0 + first + i * 30), 1.7, 10)
def railing(p, pts, z, h=100, posts=90): # top and middle rail along the points, posts in between
    p.pipe('yellow', [(x, y, z + h) for x, y in pts], 2.4, 10); p.pipe('steel', [(x, y, z + h / 2) for x, y in pts], 1.8, 8)   # bare, as on the game's own railings
    for (x0, y0), (x1, y1) in zip(pts, pts[1:]):
        n = max(1, round(math.hypot(x1 - x0, y1 - y0) / posts)); [p.pipe('yellow', [(x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n, z - 7.5), (x0 + (x1 - x0) * i / n, y0 + (y1 - y0) * i / n, z + h)], 2.2, 10) for i in range(n + 1)]
a = Part('way_top')                                                                            # steps through the railing, the platform over the end beam, the fixed half of the ladder
for i, z in enumerate((285, 319, 352)): grating(a, (111 + 28 * i, 141 + 28 * i), (91, 185), z)
for y in (90, 186): a.prism('yellow', [(104, 250.5), (118, 250.5), (197, 349), (197, 386), (190, 386), (104, 284)], (y - 1.5, y + 1.5), .4); a.box('steel', (102, 122), (y - 4, y + 4), (250, 252), .3)
grating(a, (195, 400), (88, 188), DECK); G = (86, 190)                                          # the girders lie under the edges of the grating and carry the railings
for y in G: a.box('red', (198, 526), (y - 4, y + 4), (DECK - 24, DECK - 7), 1.8, start=.69)   # past a big stain, which would be cut off here
for x in ((394, 406), (521, 530)): a.box('red', x, (82, 194), (DECK - 24, DECK - 7), 1.8)
for y in G:
    for x in (271, 324): # posts on the end beam, bolted down
        a.box('red', (x - 7, x + 7), (y - 5, y + 5), (211, DECK - 24), 1.8); a.box('steel', (x - 13, x + 13), (y - 11, y + 11), (209.5, 213), .5); a.box('steel', (x - 11, x + 11), (y - 6, y + 6), (DECK - 26.5, DECK - 23.5), .4)
        [a.cyl('dark', (x + i * 10, y + j * 8, 212.5), (x + i * 10, y + j * 8, 215.5), 1.6, 6) for i in (-1, 1) for j in (-1, 1)]
    a.pipe('red', [(328, y, 232), (468, y, DECK - 22)], 4, 8); a.box('steel', (330, 333), (y - 7, y + 7), (222, 250), .5); a.box('steel', (452, 482), (y - 6, y + 6), (DECK - 26.5, DECK - 23.5), .4)
for p, q in ((86, 190), (190, 86)): a.pipe('steel', [(324, p, 222), (324, q, DECK - 32)], 1.6, 8)  # crossed stays between the outer posts
railing(a, [(197, 86), (526, 86)], DECK); railing(a, [(197, 190), (526, 190)], DECK); railing(a, [(526, 86), (526, 106)], DECK, posts=30); railing(a, [(526, 170), (526, 190)], DECK, posts=30)
ladder(a, LX, 112, DECK + 156)
for s, y in ((-1, WM - 30), (1, WM + 30)):
    a.box('grey', (LX + 2, LX + 8), (y - 4, y + 4), (DECK - 22, DECK - 9), .4); [a.pipe('yellow', [(LX + 2, y, DECK + h), (526, y + s * 2, DECK + h)], 1.8, 8) for h in (50, 100)]          # held by the cross girder and the railing
    a.box('grey', (LX - 2, LX + 4), (min(y, y + s * 8), max(y, y + s * 8)), (146, 156), .4); a.pipe('red', [(LX + 1, y + s * 7, 151), (420, y + s * 19, DECK - 22)], 2.4, 8)                  # a stay up to the girder
    for z in (118, 160): a.box('grey', (LX - 10, LX - 8), (y - 4, y + 4), (z, z + 7), .3); [a.box('grey', (LX - 10, LX + 6), (min(e, e + f * 1.6), max(e, e + f * 1.6)), (z, z + 7), .3) for e, f in ((y - 2.4, -1), (y + 2.4, 1))]  # guides the sliding half runs in
for y in (114, 188): a.box('dark', (529, 537), (y - 5, y + 5), (DECK - 26, DECK - 8), .8); a.box('dark', (394, 406), (y - 5, y + 5), (DECK - 30, DECK - 23), .8)                            # where the landing's cables come out
a.text('dark', 'CRANE CAB', (300, 81.6, DECK - 20), 9, (1, 0, 0), (0, 0, 1))
b = Part('way_low')                                                                             # the landing by the cab door and the half of the ladder that is pulled up while the crane works
grating(b, (208, 536), (WI, W1), LOW); [b.box('red', (210, 534), (y - 3, y + 3), (LOW - 6, LOW - 1), .4) for y in (WI + 5, W1 - 5)]
railing(b, [(208, W1 - 2), (534, W1 - 2), (534, WI + 2), (332, WI + 2)], LOW, 92); ladder(b, LX - 6, LOW, 176, 28)      # reaches 64 up behind the fixed half, rungs level with its rungs
[b.box('steel', (x - 4, x + 4), (y - 4, y + 4), (LOW + 90, LOW + 97), .8) for x in (400, 532) for y in (WI + 2, W1 - 2)]

# ---------------------------------------------------------------- to objects
objs = {}
for n, p in parts.items():
    me = bpy.data.meshes.new(n); p.bm.to_mesh(me); p.bm.free(); [me.materials.append(material(m)) for m in p.mats]; me.set_sharp_from_angle(angle=math.radians(50)); o = bpy.data.objects.new(n, me); scene.collection.objects.link(o)
    w = o.modifiers.new('round', 'WEIGHTED_NORMAL'); w.keep_sharp = True; w.weight = 100; objs[n] = o; o.data = bpy.data.meshes.new_from_object(o.evaluated_get(bpy.context.evaluated_depsgraph_get())); o.modifiers.clear()   # chamfers shade like rounded edges
print('triangles', sum(len(p.vertices) - 2 for o in objs.values() for p in o.data.polygons))

def screen(o, uv):  # the picture of the monitor fills its glass
    me = o.data
    for p in me.polygons:
        if me.materials[p.material_index].name == 'glow_screen':
            for i in p.loop_indices: q = me.vertices[me.loops[i].vertex_index].co * 100; a = math.radians(16); uv[i][:] = ((q.x - 259) * -math.sin(a) + (-q.y - 59) * math.cos(a)) / 44 + .5, (-279 - q.z) / 30
if not PREVIEW:
    sc = 100; f = open(os.path.join(OUT, 'crane.obj'), 'w', newline='\n'); f.write('# made by source/crane.py. Centimetres, x forward, y right, z up, faces clockwise. "#pivot" is the origin of a part\n'); nv = nt = nn = 1
    for n, o in objs.items():
        me = o.data; me.calc_loop_triangles(); uv = [[u.uv.x, u.uv.y] for u in me.uv_layers[0].data]; cn = me.corner_normals; pv = parts[n].pivot; f.write('o %s\n#pivot %g %g %g\n' % (n, *pv)); f.writelines('v %.2f %.2f %.2f\n' % (v.co.x * sc, -v.co.y * sc, v.co.z * sc) for v in me.vertices); screen(o, uv); f.writelines('vt %.5f %.5f\n' % tuple(u) for u in uv); f.writelines('vn %.3f %.3f %.3f\n' % (c.vector.x, -c.vector.y, c.vector.z) for c in cn)
        by = {}
        for t in me.loop_triangles: name = me.materials[t.material_index].name; by.setdefault('chair' if name in CHAIR else 'steel' if name == 'bolted' else name, []).append(t)
        for m, ts in by.items(): f.write('usemtl %s\n' % m); f.writelines('f ' + ' '.join('%d/%d/%d' % (me.loops[i].vertex_index + nv, i + nt, i + nn) for i in t.loops) + '\n' for t in ts)
        nv += len(me.vertices); nt += len(uv); nn += len(cn)
    f.close()
if PREVIEW:  # quick pictures of the assembled crane, to judge the shapes
    def put(n, at, rz=0, copy=False, rx=0): o = objs[n].copy() if copy else objs[n]; (scene.collection.objects.link(o) if copy else 0); o.location = (at[0] / 100, -at[1] / 100, at[2] / 100); o.rotation_euler = (math.radians(rx), 0, math.radians(-rz)); return o
    put('trolley', (0, 0, 76), 90)
    for n in objs:
        if n not in ('trolley', 'wheel', 'sheave', 'rope', 'pin', 'spreader', 'carriage'): put(n, parts[n].pivot)
    put('arm2', (100, 0, 0)); put('arm3', (200, 0, 0)); put('carriage', (900, 0, BOTTOM)); put('spreader', (900, 0, -480)); put('block', (900, 0, -480))
    for i, (x, s) in enumerate([(x, s) for x in (-1, 1) for s in (-1, 1)]): put('pin', (900 + x * 70, s * 145.3, -471), 0 if x > 0 else 180, i > 0)
    objs['wheel'].hide_render = objs['sheave'].hide_render = objs['rope'].hide_render = True
    scene.render.engine = 'CYCLES'; w = bpy.data.worlds.new('w'); scene.world = w; w.use_nodes = True; bg = next(x for x in w.node_tree.nodes if x.type == 'BACKGROUND'); bg.inputs[0].default_value = (.5, .6, .75, 1); bg.inputs[1].default_value = .7
    su = bpy.data.lights.new('s', 'SUN'); su.energy = 3; so = bpy.data.objects.new('s', su); so.rotation_euler = (.7, .3, .5); scene.collection.objects.link(so); cd = bpy.data.cameras.new('c'); co = bpy.data.objects.new('c', cd); scene.collection.objects.link(co); scene.camera = co; scene.cycles.samples = 40; scene.cycles.use_denoising = True; scene.render.resolution_x, scene.render.resolution_y = 1100, 620
    for i, (p, q, lens) in enumerate([((1500, 900, -300), (400, 0, -180), 32), ((195, 0, -262), (300, 12, -305), 15), ((480, 420, -240), (190, 40, -270), 35), ((1180, 330, -370), (930, 40, -450), 32), ((286, -40, -230), (110, 10, -300), 15), ((-500, -500, -300), (0, 0, -100), 30), ((700, 560, 120), (380, 138, 260), 30), ((640, -40, 200), (512, 138, 140), 34)]):
        P, Q = [Vector((v[0] / 100, -v[1] / 100, v[2] / 100)) for v in (p, q)]; co.location = P; co.rotation_euler = (Q - P).to_track_quat('-Z', 'Y').to_euler(); cd.lens = lens; cd.clip_start = .02; scene.render.filepath = os.path.join(OUT, 'view%d.png' % i); bpy.ops.render.render(write_still=True)
