"""Scatters loose rock and growth round the bellows yard, works out what is solid, and writes both into the C++.

<Blender>/5.3/python/bin/python.exe scripts/foundry_place.py        about 15 s, 300 MB, no rendering

Needs the meshes from foundry_build.py. Writes assets/foundry/places.json and solids.json, and the two baked tables in Calyx/Source/Calyx/FoundryYard.cpp.
"""
import json, math, os, re, struct, sys
import numpy as np
sys.dont_write_bytecode = True; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from foundry_kit import *
import foundry_kit as K, foundry_build as F
CPP = os.path.join(ROOT, 'Calyx', 'Source', 'Calyx', 'FoundryYard.cpp')
KINDS = ('RockA', 'RockB', 'RockC', 'Spill', 'Weed', 'Straw', 'Bloom', 'Cushion', 'Yucca')
def read(name):
    d = open(os.path.join(ART, 'mesh', name + '.lod0.reach'), 'rb').read(); _, k = struct.unpack_from('<4sI', d); o = 8; P, N_ = [], []
    for _ in range(k): _, nv, nt = struct.unpack_from('<16sII', d, o); o += 24; P.append(np.frombuffer(d, '<f4', nv * 3, o).reshape(-1, 3)); N_.append(np.frombuffer(d, '<f4', nv * 3, o + nv * 12).reshape(-1, 3)); o += nv * 48 + nt * 12
    return np.concatenate(P) / 100., np.concatenate(N_)
def deg(x, y): return math.degrees(math.atan2(y, x))
def polar(b, r): return r * math.cos(math.radians(b)), r * math.sin(math.radians(b))
g = np.random.default_rng(17); rows = {k: [] for k in KINDS}; solids = []
def put(kind, x, y, z, yaw=None, size=1., tall=None, pitch=0., roll=0.): rows[kind].append([round(x * 100), round(y * 100), round(z * 100), round(g.uniform(0, 360) if yaw is None else yaw % 360), round(pitch), round(roll), round(size * 100), round((tall or size) * 100)])
def solid(name, at, half, yaw=0., camera=True): solids.append(dict(name=name, at=[round(v * 100) for v in at], half=[max(4, round(v * 100)) for v in half], yaw=round(yaw, 1), camera=camera))

# ------------------------------------------------------------------ built things, from the numbers they were built with
solid('floor', (0, 0, -.5), (37, 37, .5))
for a0, a1 in zip(F.STAGE_CUTS[:-1], F.STAGE_CUTS[1:]): # the platform: one box behind each long kerbstone
    m = (a0 + a1) / 2; r = (F.stage_edge(a0) + F.stage_edge(a1)) / 2 * math.cos(math.radians((a1 - a0) / 2)); w = r * math.tan(math.radians((a1 - a0) / 2)) + .06; solid('stage', (*polar(m, r - .05 + 2.0), 1.02), (2.0, w, 1.05), m)
RUIN = []
for b, r, L, tops, D, _ in F.RUINS: # in lengths of about two metres, each as high as its stones
    n = max(2, round(L / 2)); al = np.array(polar(b + 90, 1)); c = np.array(polar(b, r)); RUIN.append((b, math.degrees(L / 2 / r)))
    for i in range(n): u = (i + .5) / n - .5; h = float(np.interp(u + .5, np.linspace(0, 1, 5), tops)); p = c + al * u * L; solid('ruin', (*p, h / 2 - .1), (D, L / n / 2 + .02, h / 2 + .1), b)
for s, H, lean in ((-1, 5.5, .07), (1, 4.7, .11)): solid('gate', (-30.1, s * (2.95 + lean * H * .35), H / 2), (.60, .74, H / 2)); solid('hoop', (-30.15, s * 1.92, 2.), (.20, .34, 1.9))
a, b = np.array((13.6, 27.9)), np.array((5.6, 30.9)); m = (a + b) / 2; solid('pipe', (*m, 1.15), (np.hypot(*(a - b)) / 2 + .1, 1.22, 1.2), deg(*(b - a)))
for s in (-1, 1): # each bellows as four boxes that step up the fan, and its lifting gear
    o, e = np.array(F.NOZZLE[s]), np.array(F.BROAD[s]); d = (e - o) / np.hypot(*(e - o)); ang = 35 if s < 0 else 20; yaw = deg(*d)
    for f0, f1 in ((.0, .3), (.3, .55), (.55, .78), (.78, 1.)): f = (f0 + f1) / 2; c = o + d * f * F.LONG; top = STAGE + 2.2 + max(.6, (f * F.LONG - 1.1) * math.tan(math.radians(ang))); w = .6 + 3.75 * float(smooth(.02, .74, min(f, .84))) ** .85; solid('bellows', (*c, top / 2 + .3), ((f1 - f0) * F.LONG / 2, w + .2, top / 2 - .3), yaw)
    c = o + d * (F.LONG + 2.8); solid('gear', (*c, 7.), (.9, 2.6, 5.), yaw)
hx = F.HALL[0]; solid('hall', (hx, -18, 9), (2.6, 11, 9)); solid('hall', (hx, 18, 9), (2.6, 11, 9)); solid('hall', (hx + 2.6, 0, 12), (.6, 7.2, 12)); solid('hall', (hx, 0, 22), (2.6, 7.2, 4.6))
for u in (-9.3, 9.3): solid('hall', (hx - 3.9, u, 12), (1.9, 1.6, 12))
for x, y, r, h in ((55, -15, 6.9, 20), (61, 2.5, 6.2, 20), (54.5, 18.5, 7, 15)): solid('kiln', (x, y, h / 2), (r * .9, r * .9, h / 2))

# ------------------------------------------------------------------ rocks that close the court. Each stands just outside it, tall enough that nobody steps over
ROCK = {'RockA': (1.50, 1.18, 1.18), 'RockB': (1.76, 1.28, .74), 'RockC': (.70, .58, .44)}
def boulder(kind, b, r, size, yaw=None, lift_=.30, block=True, tall=None):
    """Turned roughly along the edge. Returns the near face's distance from the middle."""
    lx, ly, lz = (v * size for v in ROCK[kind]); lz = lz * (tall or size) / size; turn = b + 90 + (g.uniform(-22, 22) if yaw is None else yaw); x, y = polar(b, r); z = float(land(np.array([x]), np.array([y]))[0]); cz = z + lz * lift_; put(kind, x, y, cz, turn, size, tall, g.uniform(-5, 5), g.uniform(-5, 5))
    if block: solid('rock', (x, y, cz), (lx * .86, ly * .84, lz * .92), turn)
STAGE_END = 66.
def near(b, a, w): return abs((b - a + 180) % 360 - 180) < w
def busy(b): return abs(b) < STAGE_END - 1 or any(near(b, a, w) for a, w in RUIN) or near(b, 180, 8.2) or 63 < b < 80.5
b = -180.
while b < 180: # a broken line of big strata blocks, no two alike
    if not busy(b): size = g.uniform(1.5, 2.1); kind = 'RockA' if g.random() < .72 else 'RockB'; tall = max(size, 2.25 / (ROCK[kind][2] * 1.2)) if kind == 'RockA' else g.uniform(2.5, 3.); boulder(kind, b, COURT + .75 + ROCK[kind][1] * size * 1.02, size, None, .30, True, tall); b += math.degrees(ROCK[kind][0] * size * 1.45 / 32)
    else: b += .8
for b in (-66.3, 66.4, -77.6, -61.0, -48.6, 59.8, 81.5, 94.5, -91.5, -149.3, -159.2, 171.2, -171.0): boulder('RockA' if g.random() < .6 else 'RockB', b, COURT + 2.5, g.uniform(1.1, 1.5), None, .34, True, g.uniform(1.9, 2.4)) # where a wall stops

# ------------------------------------------------------------------ cliffs, in three bands, found by walking outwards until there is rock
def march(b, z, r0=29.6, r1=52.):
    r = np.arange(r0, r1, .12); ux, uy = polar(b, 1); hit = K.rock(ux * r, uy * r, np.full_like(r, z)) > 0; i = np.argmax(hit); return float(r[i]) if hit.any() else None
def bands():
    for z0, z1, step in ((0., 3.2, 3.), (3.2, 9., 6.), (9., 20., 9.)):
        for b in np.arange(-180, 180, step):
            if abs(b) < 62: continue
            if z0 == 0 and near(b, 180, 9): continue
            hit = [h for h in (march(b + o * step, z0 + (z1 - z0) * f) for o in (-.33, 0, .33) for f in (.35, .7)) if h]
            if len(hit) < 3: continue
            r = float(np.median(hit)); w = r * math.radians(step) / 2 * 1.12; solid('cliff', (*polar(b, r + 2.05), (z0 + z1) / 2), (2., w, (z1 - z0) / 2), b)
bands()
for x in np.arange(-34.9, -30.9, .8): # the walls of the way in, and the fall that blocks it
    for s in (-1, 1):
        y = np.arange(.5, 6, .08); hit = K.rock(np.full_like(y, x), s * y, np.full_like(y, 1.)) > 0
        if hit.any(): d = float(y[np.argmax(hit)]); solid('cleft', (x, s * (d + 1.0), 2.5), (.46, 1., 2.5))
for y in np.arange(-3.6, 3.7, .8):
    x = np.arange(30.5, 42, .08); hit = K.rock(-x, np.full_like(x, y), np.full_like(x, .9)) > 0
    if hit.any(): solid('fall', (-float(x[np.argmax(hit)]) - 1.15, y, 1.6), (1.2, .46, 1.6))

# ------------------------------------------------------------------ is the court closed? Walk a hunter out from the middle in every direction
def closed(radius=.34, cell=.125, ext=40.):
    n = int(2 * ext / cell); ax = (np.arange(n) + .5) * cell - ext; X, Y = np.meshgrid(ax, ax, indexing='ij'); wall_ = np.zeros((n, n), bool)
    for s in solids:
        if s['name'] == 'floor' or s['at'][2] - s['half'][2] > 120 or s['at'][2] + s['half'][2] < 165: continue # out of reach, or low enough to jump
        c, sn = math.cos(math.radians(s['yaw'])), math.sin(math.radians(s['yaw'])); dx, dy = X - s['at'][0] / 100, Y - s['at'][1] / 100; u, v = np.abs(dx * c + dy * sn) - s['half'][0] / 100, np.abs(-dx * sn + dy * c) - s['half'][1] / 100; wall_ |= np.hypot(np.maximum(u, 0), np.maximum(v, 0)) + np.minimum(np.maximum(u, v), 0) < radius
    seen = np.zeros((n, n), bool); seen[n // 2, n // 2] = True
    while True:
        new = seen.copy(); new[1:] |= seen[:-1]; new[:-1] |= seen[1:]; new[:, 1:] |= seen[:, :-1]; new[:, :-1] |= seen[:, 1:]; new &= ~wall_
        for ax_ in (0, 1): # run on along free rows, so the flood crosses the yard in a few sweeps
            for rev in (False, True):
                q = np.flip(new, ax_) if rev else new; w = np.flip(wall_, ax_) if rev else wall_; idx = np.arange(n).reshape((-1, 1) if ax_ == 0 else (1, -1)); last_s = np.maximum.accumulate(np.where(q, idx, -1), ax_); last_w = np.maximum.accumulate(np.where(w, idx, -1), ax_); q = last_s > last_w; new = np.flip(q, ax_) if rev else q
        if (new == seen).all(): return seen, wall_, X, Y
        seen = new
for attempt in range(12):
    seen, wall_, X, Y = closed(); R_ = np.hypot(X, Y); out = seen & (R_ > 35.6) & ~((X < -30) & (np.abs(Y) < 3.6))
    if not out.any(): break
    ring_ = seen & (np.abs(R_ - 31.2) < .12); B = np.degrees(np.arctan2(Y[ring_], X[ring_])); B = B[~(np.abs(np.abs(B) - 180) < 6)]; B = np.unique(np.round(B / 2.5) * 2.5); print('gaps at', B.tolist())
    if not len(B): print('leaks by the gate', np.round([X[out].min(), X[out].max(), Y[out].min(), Y[out].max()], 1)); np.save(os.path.join(WORK, 'seen.npy'), seen); break
    for q in B[:: 2 if len(B) > 3 else 1]: boulder('RockA', q, COURT + 2.1, 1.35, None, .32, True, 2.1)
print('court closed after', attempt, 'rounds; free floor', round(float(seen.sum()) * .125 ** 2), 'm2')
inner = [s for s in solids if s['name'] not in ('floor',)]; low = 99.
for s in inner:
    c, sn = math.cos(math.radians(s['yaw'])), math.sin(math.radians(s['yaw'])); ox, oy = -s['at'][0], -s['at'][1]; u, v = abs(ox * c + oy * sn) - s['half'][0], abs(-ox * sn + oy * c) - s['half'][1]; low = min(low, math.hypot(max(u, 0), max(v, 0)) / 100)
print('nearest solid', round(low, 2), 'm from the middle')

# ------------------------------------------------------------------ loose stone beyond the edge, and spills at the foot of every wall
for _ in range(46): b, r = g.uniform(-180, 180), 33 + 24 * g.random(); x, y = polar(b, r); q = float(open_space(np.array([x]), np.array([y]))[0]); (boulder(('RockA', 'RockB')[int(g.random() > .5)], b, r, g.uniform(.8, 2.4), g.uniform(0, 180), .25, False) if q < -1 and not (abs(b) < 68 and x > 12 and abs(y) < 31) and not near(b, 180, 10) else None)
for _ in range(70): b = g.uniform(-180, 180); r = g.uniform(29.5, 31.2) if abs(b) > 67 else g.uniform(31, 33); z0 = STAGE if abs(b) < 62 else 0; x, y = polar(b, r); put('RockC', x, y, z0 + float(land(np.array([x]), np.array([y]))[0]) * (z0 == 0) + .05, None, g.uniform(.35, 1.1)) if not near(b, 180, 7) else None
for b, r, z, s in ((-46.5, 32.2, STAGE, .8), (-59, 32.8, .1, 1.1), (-66, 32.6, .1, 1.), (69.5, 31.6, .05, .9), (84, 33.4, .2, 1.1), (-80, 33.2, .1, 1.1), (43, 36.5, STAGE, 1.1), (30.5, 41.5, STAGE, 1.3), (-38.2, 46, STAGE, 1.2), (-157.6, 32.6, .1, .8)): put('Spill', *polar(b, r), z, None, s)

# ------------------------------------------------------------------ growth. It keeps to edges, joints and ledges, and leaves the fighting ground bare
def ground_z(x, y): return float(land(np.array([x]), np.array([y]))[0])
def patch(b, r, n, spread, kinds, z=None):
    for _ in range(n):
        x, y = polar(b, r); x += g.normal(0, spread); y += g.normal(0, spread); rr = math.hypot(x, y)
        if rr < 26.6 or (x < -25 and abs(y) < 2.7): continue
        on = z if z is not None else STAGE if abs(deg(x, y)) < 65 and rr > 30.2 and x < 40 else 0
        if z is None and abs(deg(x, y)) < 65 and 29.2 < rr < 30.3: continue
        k = kinds[int(g.integers(len(kinds)))]; put(k, x, y, on + (ground_z(x, y) if on == 0 else 0) - .02, None, g.uniform(.75, 1.35) * (1 if rr > 28.3 else .6))
for _ in range(74): # drifts along the foot of the walls: one kind leads, with a neighbour or two
    b = g.uniform(-180, 180); r = g.uniform(28.2, 29.5) if abs(b) < 66 else g.uniform(28.4, 30.2); lead = ('Weed', 'Straw', 'Bloom', 'Weed', 'Straw', 'Cushion')[int(g.integers(6))]; patch(b, r, int(g.integers(4, 10)), .75, (lead, lead, lead, 'Straw', 'Bloom' if lead == 'Weed' else 'Weed'))
for b, r in ((-27, 28.6), (-39, 28.5), (22.5, 28.7), (41, 28.4), (-62, 28.3), (76, 28.5), (161, 28.2), (-163, 28.2), (-118, 28.6), (104, 28.7)): patch(b, r, 15, .8, ('Bloom', 'Bloom', 'Bloom', 'Cushion', 'Straw')); patch(b + 3.5, r + .3, 10, .8, ('Weed', 'Weed', 'Straw')) # the ones people will notice
for _ in range(30): b = g.uniform(-62, 62); patch(b, g.uniform(31.2, 38), 4, .9, ('Weed', 'Straw', 'Bloom'), STAGE - .03) if abs(b) > 9 else None
for _ in range(900): # open ground beyond, thinning with distance
    b, r = g.uniform(-180, 180), 31 + 62 * g.random() ** 1.5; x, y = polar(b, r)
    if (abs(b) < 66 and x < 66 and abs(y) < 31) or float(open_space(np.array([x]), np.array([y]))[0]) > -.6 or near(b, 180, 12): continue
    if vn3(np.array([x * .09, y * .09, 3.3])) < .44: continue
    k = ('Weed', 'Straw', 'Straw', 'Weed', 'Bloom', 'Yucca')[int(g.integers(6))]; put(k, x, y, ground_z(x, y) - .03, None, g.uniform(.9, 1.7) * (1 + r / 130))
def ledges(name, n, kinds, lo, hi, flat, reach_, size):
    """Roots plants on real level places of a mesh, in clusters."""
    P, N_ = read(name); rr = np.hypot(P[:, 0], P[:, 1]); ok = np.flatnonzero((N_[:, 2] > flat) & (P[:, 2] > lo) & (P[:, 2] < hi) & (rr < reach_) & (rr > 29.8))
    if not len(ok): return
    for i in ok[g.integers(0, len(ok), n)]:
        k = kinds[int(g.integers(len(kinds)))]; close = ok[np.abs(P[ok] - P[i]).sum(1) < 1.6]
        for j in close[g.integers(0, len(close), int(g.integers(1, 5)))]: p = P[j] + (*g.normal(0, .07, 2), 0); put(k, *p[:2], p[2] - .05, None, g.uniform(*size))
for i in (0, 1, 2, 5, 6, 7): ledges(f'SM_FoundryCliff{i}', 34, ('Bloom', 'Bloom', 'Weed', 'Weed', 'Straw', 'Cushion', 'Yucca'), 1.2, 22, .80, 52, (.9, 1.9))
ledges('SM_FoundryRuins', 30, ('Cushion', 'Bloom', 'Straw', 'Weed'), 1.0, 9, .9, 40, (.7, 1.2)); ledges('SM_FoundryHall', 60, ('Cushion', 'Bloom', 'Weed', 'Straw'), 2.6, 30, .92, 60, (.8, 1.6))

# ------------------------------------------------------------------ write it down
total = {k: len(v) for k, v in rows.items()}; print(total, 'solids', len(solids)); json.dump(rows, open(os.path.join(ART, 'places.json'), 'w')); json.dump(solids, open(os.path.join(ART, 'solids.json'), 'w'))
def lines(items, per): return '\n'.join('\t' + ' '.join(items[i:i + per]) for i in range(0, len(items), per))
pieces = lines(['{%s},' % ','.join(map(str, [i] + r)) for i, k in enumerate(KINDS) for r in rows[k]], 9); boxes = lines(['{%s},' % ','.join([*map(str, s['at']), *map(str, s['half']), ('%g' % s['yaw']) + ('.f' if float(s['yaw']).is_integer() else 'f')]) for s in solids if s['name'] != 'floor'], 7)
with open(CPP, encoding='utf-8') as stream:
    s = stream.read()
for tag, body in (('pieces', pieces), ('solids', boxes)):
    s, n = re.subn(r'(// >>> %s[^\n]*\n).*?(\n[ \t]*// <<< %s)' % (tag, tag), lambda m: m.group(1) + body + m.group(2), s, flags=re.S); assert n == 1, (CPP, tag)
with open(CPP, 'w', encoding='utf-8', newline='\n') as stream:
    stream.write(s)
print('baked', os.path.relpath(CPP, ROOT))
