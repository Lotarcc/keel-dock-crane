"""Moves every moving part of the crane model through its whole range and reports what it runs into.
blender -b --factory-startup -P tools/clips.py"""
import math, os, sys
from collections import Counter
from mathutils import Matrix, Vector
from mathutils.bvhtree import BVHTree
root = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); parts, name, mat, vs = {}, None, None, []
for l in open(os.path.join(root, 'model/crane.obj')):
    w = l.split()
    if not w: continue
    if w[0] == 'o': name = w[1]; parts[name] = {'f': [], 'm': [], 'p': Vector()}
    elif w[0] == '#pivot': parts[name]['p'] = Vector(map(float, w[1:]))
    elif w[0] == 'usemtl': mat = w[1]
    elif w[0] == 'v': vs.append(Vector(map(float, w[1:])))
    elif w[0] == 'f': parts[name]['f'].append([int(q.split('/')[0]) - 1 for q in w[1:]]); parts[name]['m'].append(mat)
def tree(n, m=Matrix()): p = parts[n]; f = p['f']; idx = sorted({i for t in f for i in t}); at = {i: k for k, i in enumerate(idx)}; return BVHTree.FromPolygons([m @ vs[i] for i in idx], [[at[i] for i in t] for t in f], epsilon=0)
T = Matrix.Translation; R = lambda deg, ax: Matrix.Rotation(math.radians(deg), 4, ax); P = lambda n: T(parts[n]['p']); s = lambda t: (lambda t: t * t * (3 - 2 * t))(min(1, max(0, t)))
still = {n: tree(n, P(n)) for n in ('cab', 'door', 'seat', 'locker', 'stick_l', 'stick_r', 'wiper', 'btn_grab', 'btn_park', 'btn_horn', 'btn_speed', 'btn_stop')}
moves = {  # as in show() and seat_at() of the mod
    'seat': [T(parts['seat']['p'] - Vector((48 * s(o / .65), 0, 0))) @ R(40 * s((o - .4) / .6), 'Z') for o in [i / 20 for i in range(21)]],
    'locker': [P('locker') @ R(-82 * i / 12, 'Z') for i in range(13)],
    'door': [T(parts['door']['p'] + Vector((92 * s((d - .12) / .88), 9 * s(d / .2), 0))) for d in [i / 20 for i in range(21)]],
    'wiper': [P('wiper') @ Matrix.Rotation(math.radians(a), 4, Vector((1, 0, -29.6 / 210)).normalized()) for a in range(-58, 59, 4)],
    'stick_l': [P('stick_l') @ R(-17 * a, 'Y') @ R(17 * b, 'X') for a in (-1, 0, 1) for b in (-1, 0, 1)], 'stick_r': [P('stick_r') @ R(-17 * a, 'Y') @ R(17 * b, 'X') for a in (-1, 0, 1) for b in (-1, 0, 1)]}
for n, ms in moves.items():
    for o, t in still.items():
        if o == n: continue
        hits = Counter(); poses = []
        for i, m in enumerate(ms):
            h = tree(n, m).overlap(t)
            if h: poses.append(i)
            hits.update((parts[n]['m'][a], parts[o]['m'][b], tuple(round(c / 10) * 10 for c in (sum((vs[k] for k in parts[o]['f'][b]), Vector()) / 3 + parts[o]['p']))) for a, b in h)
        if hits: print(f'{n} meets {o} in poses {poses[0]}..{poses[-1]} of {len(ms) - 1}:', ', '.join(f'{a} x {b} at {c}' for (a, b, c), _ in hits.most_common(6)))
print('checked')
