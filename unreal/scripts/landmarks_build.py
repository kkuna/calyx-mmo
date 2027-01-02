"""Builds the Reach's landmarks: the Broken Overpass and the Aqueduct Gate. Everything is made here from numbers; no outside inputs.

blender --background --factory-startup --python-exit-code 1 --python scripts/landmarks_build.py -- [tex overpass gate road table] [draft]

Without names it does all of it. The first three do not depend on each other, so they can run side by side, each with its own name; then table. Output: assets/landmarks/mesh/*.reach, assets/landmarks/tex/*.png, and the table of what stands where,
Calyx/Source/Calyx/LandmarkTable.inl, and where no tree may grow, in ReachPlanting.inl. With `draft` the table goes to assets/landmarks/work only. landmarks_preview.py draws the result,
landmarks_import.py brings it into Unreal and CalyxLandmarks.cpp puts it there. See design/landmarks.md.

Each landmark has one frame: X along its own direction, Y to the right of that, Z up from the ground at its spot. All in centimetres.
What is drawn and what is solid come from the same calls below, so they cannot drift apart.
"""
import json, math, os, random, struct, sys, time
import numpy as np
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); ART = os.path.join(ROOT, 'assets', 'landmarks'); WORK = os.path.join(ART, 'work'); sys.path.insert(0, HERE)
import reach_build as R
import camp_build as T
import old_road_build
R.MESH, R.TEX = os.path.join(ART, 'mesh'), os.path.join(ART, 'tex')
for d in (R.MESH, R.TEX, WORK): os.makedirs(d, exist_ok=True)
GROUND = os.path.join(ROOT, 'Calyx', 'Content', 'Hunt', 'Valley', 'Valley.ground'); TABLE = os.path.join(ROOT, 'Calyx', 'Source', 'Calyx', 'LandmarkTable.inl')
smooth, unit, lerp, mix = R.smooth, R.unit, R.lerp, R.mix; turn, by, dim, WHITE = T.turn, T.by, T.dim, T.WHITE

# ---------------------------------------------------------------- the land, exactly as CalyxValley.h reads it
_raw = open(GROUND, 'rb').read(); _cols, _rows = struct.unpack_from('<2i', _raw, 4); _z = np.frombuffer(_raw, '<u2', _cols * _rows, 12).reshape(_rows, _cols) - 4000.
def land(x, y):
    u, v = (np.asarray(x, float) + 45000) / 200, (np.asarray(y, float) + 86000) / 200; i, j = np.clip(u.astype(int), 0, _cols - 2), np.clip(v.astype(int), 0, _rows - 2); u, v = u - i, v - j
    a, b, c, d = _z[j, i], _z[j + 1, i + 1], _z[j, i + 1], _z[j + 1, i]; return np.where(u > v, a + u * (c - a) + v * (b - c), a + v * (d - a) + u * (b - d))

class Site:
    """A landmark's frame, the same as FSite in CalyxValley.cpp: metres east and north, and a direction east and north."""
    def __init__(s, name, e, n, de, dn):
        s.name = name; s.at = np.array((e * 100., -n * 100.)); k = math.hypot(de, dn); s.X = np.array((de / k, -dn / k)); s.Y = np.array((-s.X[1], s.X[0])); s.yaw = math.degrees(math.atan2(s.X[1], s.X[0])); s.base = float(land(*s.at)); s.show, s.solid, s.clear, s.looks = [], [], [], []
    def under(s, x, y): x, y = np.asarray(x, float), np.asarray(y, float); return land(s.at[0] + s.X[0] * x + s.Y[0] * y, s.at[1] + s.X[1] * x + s.Y[1] * y) - s.base
    def put(s, mesh, x, y, z=None, yaw=0., pitch=0., roll=0., scale=1.):
        """Draws a mesh. Without z it stands on the ground."""
        if z is None: z = float(s.under(x, y))
        k = (scale,) * 3 if np.isscalar(scale) else tuple(scale); s.show.append((mesh, float(x), float(y), float(z), float(pitch), float(yaw), float(roll), *map(float, k)))
    def box(s, at, half, yaw=0., pitch=0., roll=0., step=True, camera=True): s.solid.append(('box', *map(float, at), float(pitch), float(yaw), float(roll), *map(float, half), bool(step), bool(camera)))
    def free(s, x, y, radius): s.clear.append((float(x), float(y), float(radius)))  # no trees here
    def look(s, east, south, *tops):
        """A place on a road, in the world's own centimetres, from where these points of the landmark must stay in view."""
        d = np.array((east, south), float) - s.at; eye = (float(d @ s.X), float(d @ s.Y), float(land(east, south)) - s.base + 230.); s.looks += [(*eye, *map(float, t)) for t in tops]
    def blocks(s, x, y, z, radius, height):
        """True for a tree, given in the world, that grows where no tree may or stands between a road and the landmark."""
        d = np.array((x, y)) - s.at; x, y, z = d @ s.X, d @ s.Y, z - s.base
        if any((x - a) ** 2 + (y - b) ** 2 < q * q for a, b, q in s.clear): return True
        for a, b, c, e, f, h in s.looks:
            k = math.hypot(e - a, f - b); u = ((x - a) * (e - a) + (y - b) * (f - b)) / k / k
            if 0 < u < 1 and abs((x - a) * (f - b) - (y - b) * (e - a)) / k < radius + 80 and z + height > c + (h - c) * u: return True
        return False
    def post(s, x, y, lo, hi, radius): s.solid.append(('post', float(x), float(y), (lo + hi) / 2., 0., 0., 0., float(radius), float(radius), (hi - lo) / 2., False, False))

OVER, GATE = Site('Overpass', -225, 75, .78, .63), Site('Gate', 290, -22, 55, -13); ROAD = Site('Road', -225, 75, .78, .63)  # the old road shares the overpass's frame: see old_road_build.py

# ---------------------------------------------------------------- tools
class Kit(T.Craft):
    """Sunreach's toolbox for iron, wood and cloth, in a landmark's own frame."""
    def __init__(s, seed, site=None): s.x = s.y = s.yaw = 0; s.base = 0; s.R0 = turn(); s.parts = {}; s.dice = random.Random(seed); s.damp = .3; s.site = site; s.put()
    def under(s, x, y): return float(s.site.under(x, y)) if s.site else -1e9
    def into(s, m, parts=None):
        for k, (p, n, uv, c, t) in s.parts.items():
            if t and (parts is None or k in parts): m.add(k, p, n, uv, c, t)
        return m
def nz(p, f, seed):
    """Summed sines at odd angles, about -1 to 1. The same point always gives the same value, so shared edges never open."""
    h = np.random.default_rng(seed); w = unit(h.normal(size=(12, 3))) * h.uniform(.6, 1.6, (12, 1)) / f; return np.sin(p @ w.T + h.uniform(0, 6.28, 12)).sum(1) / 3.4
def tear(y, z, deep, seed): p = np.stack([np.zeros_like(y), y, z], -1); return deep * np.clip(.5 + .42 * nz(p, 75, seed) + .2 * nz(p, 24, seed + 1) + .07 * nz(p, 9, seed + 2), .05, 1.3)
def lines(h, res):
    long = 2. * h
    if long < 40: return np.linspace(-h, h, 5)
    return np.concatenate([[-h, -h + 4, -h + 12], np.linspace(-h + 12, h - 12, max(2, math.ceil((long - 24) / res) + 1))[1:-1], [h - 12, h - 4, h]])
def cast(m, half, at=(0, 0, 0), rot=None, seed=1, res=34, edge=2.5, chip=11, torn=(0, 0), tone=.5, moss=.35, stain=0., warp=None, rough=.7, mat='concrete'):
    """A cast concrete block: a box whose edges have weathered and chipped. torn is how far each X end has broken back."""
    h = np.array(half, float); rot = np.array(rot or turn()); at = np.array(at, float); L = [lines(x, res) for x in h]; Ps, Ts, Ax, o = [], [], [], 0
    for a in range(3):
        b, c = (a + 1) % 3, (a + 2) % 3; U, V = np.meshgrid(L[b], L[c], indexing='ij'); nu, nv = U.shape; i = np.arange(nu * nv).reshape(nu, nv); q = [i[:-1, :-1].ravel(), i[1:, :-1].ravel(), i[1:, 1:].ravel(), i[:-1, 1:].ravel()]; t = np.concatenate([np.stack([q[0], q[1], q[2]], 1), np.stack([q[0], q[2], q[3]], 1)])
        for s in (-1, 1): p = np.zeros((nu * nv, 3)); p[:, a] = s * h[a]; p[:, b] = U.ravel(); p[:, c] = V.ravel(); Ps.append(p); Ts.append((t if s > 0 else t[:, ::-1]) + o); Ax.append(np.full(len(p), a)); o += len(p)
    p0, t, ax = np.concatenate(Ps), np.concatenate(Ts), np.concatenate(Ax); far = p0 + seed * 311.7
    r = np.minimum(edge * (.7 + .5 * np.abs(nz(far, 60, 3))) + chip * smooth(.45, 1.15, nz(far, 42, 4) + .35 * nz(far, 15, 5)), h.min() * .7)[:, None]; c = np.clip(p0, -(h - r), h - r); d = p0 - c; p = c + r * d / np.maximum(np.linalg.norm(d, axis=1, keepdims=True), 1e-6)
    p = p + rough * np.stack([nz(far, 34, 6), nz(far, 34, 7), nz(far, 34, 8)], -1); worn = np.zeros(len(p))
    for s, deep in zip((-1, 1), torn):
        if deep: w = smooth(h[0] - 1.9 * deep, h[0], s * p0[:, 0]); p[:, 0] -= s * tear(p0[:, 1], p0[:, 2], deep, seed + (s > 0) * 10) * w; worn = np.maximum(worn, smooth(.35, 1, w)); p[:, 1:] += (w * .05 * deep)[:, None] * np.stack([nz(far, 20, 9), nz(far, 20, 10)], -1)
    if warp: p = warp(p)
    fn = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]]); _, inv = np.unique(np.round(p0, 2), axis=0, return_inverse=True); inv = inv.ravel(); acc = np.zeros((inv.max() + 1, 3)); [np.add.at(acc, inv[t[:, k]], fn) for k in range(3)]; n = unit(acc[inv])
    uv = p[:, :2].copy()
    for a in range(3): k = ax == a; uv[k] = p[k][:, [(0, 1), (0, 2), (0, 1)][a] if a else (1, 2)]
    w = n @ rot; col = np.ones((len(p), 4)); col[:, 1] = np.clip(moss * (.75 + .4 * nz(far, 120, 11)) * (.45 + .75 * np.clip(w[:, 2], 0, 1)), 0, 1); col[:, 2] = np.clip(tone + .07 * nz(far, 90, 12) - .12 * worn, 0, 1); col[:, 3] = np.clip(stain * (.5 + .5 * nz(far, 50, 13)) + .75 * worn * (.5 + .5 * nz(far, 22, 14)), 0, 1)
    m.add(mat, p @ rot + at, w, uv / 300 + np.array((seed * .37, seed * .21)) % 1, col, t)
IRON, OLD, PAINT = (.62, .36, .24), (.50, .30, .20), (.74, .72, .66)  # rusted steel, older steel, what is left of the galvanising
def bars(k, x, ys, z, way, long=(45, 120), droop=.35):
    """Reinforcement sticking out of a break."""
    for y in ys:
        L = k.roll(*long); a, b = k.roll(-.45, .45), k.roll(-.2, droop + .2); k.tube('iron', [(x - way * 25, y, z), (x + way * L * .35, y + a * L * .12, z - b * L * .10), (x + way * L * .72, y + a * L * .42, z - b * L * .42), (x + way * L * .93, y + a * L * .75, z - b * L * .9)], [1.5], 5, dim(IRON, k.roll(.7, 1.2)))

# ---------------------------------------------------------------- textures the game has none of: poured concrete and cracked asphalt
def cells(g, n, count):
    """R.cells for thousands of points: each one only looks at its own surroundings."""
    p = g.random((count, 2)) * n; d1 = np.full((n, n), 1e9); d2 = d1.copy(); who = np.zeros((n, n), int); r = int(3.2 * n / math.sqrt(count)) + 2; o = np.arange(-r, r + 1)
    for i, (a, b) in enumerate(p):
        ia, ib = int(a), int(b); at = np.ix_((ib + o) % n, (ia + o) % n); d = np.hypot((ia + o + .5 - a)[None], (ib + o + .5 - b)[:, None]); q1, q2 = d1[at], d2[at]; c = d < q1; d2[at] = np.where(c, q1, np.minimum(q2, d)); d1[at] = np.where(c, d, q1); w = who[at]; w[c] = i; who[at] = w
    return d1, d2, who
def tex():
    N = 1024; g = np.random.default_rng(71); y, x = np.mgrid[0:N, 0:N]  # concrete, 1 tile = 3 m: boards of the formwork, pour lines, blow holes, chalky runs
    big, mid, fine = R.fractal(g, N, 110), R.fractal(g, N, 30), R.fractal(g, N, 4, 3); board = y * 12 / N; row = np.floor(board).astype(int) % 12; f = board % 1; tone = g.uniform(-1, 1, 12)[row]; seam = smooth(.035, .0, np.minimum(f, 1 - f)); grain = np.transpose(R.fft_noise(g, N, 2.2, 1) * 0 + np.transpose(R.fft_noise(g, N, 2.4, 22)))
    d1, d2, who = cells(g, N, 900); hole = smooth(6, 1.5, d1 + 2 * fine) * (g.random(900)[who] > .55); run = np.transpose(np.transpose(R.fft_noise(g, N, 6, 1)) * 0) + R.fft_noise(g, N, 9, .09)
    h = .5 * mid + .35 * fine + .28 * grain + .35 * tone - 1.5 * seam - 2.4 * hole
    c = mix((.545, .535, .505), (.44, .435, .415), smooth(-1.3, 1.5, big + .4 * tone)); c = mix(c, (.63, .62, .585), smooth(.5, 2.0, mid) * .5); c = mix(c, (.36, .355, .335), np.clip(.55 * seam + .8 * hole, 0, 1)); c = mix(c, (.335, .33, .30), smooth(.5, 2.1, run + .5 * big) * .55); c = mix(c, (.68, .675, .645), smooth(1.1, 2.3, -run + .3 * mid) * .5)
    c *= (1 + .045 * fine + .025 * grain)[..., None]; R.png('T_LandmarkConcrete_D', c, np.clip(.86 - .05 * mid + .08 * hole, 0, 1)); R.png('T_LandmarkConcrete_N', R.normal_map(h, .5))
    g = np.random.default_rng(72)  # asphalt, 1 tile = 4 m: stones in tar, alligator cracks in patches, two long splits, old tar seams
    big, mid, fine = R.fractal(g, N, 130), R.fractal(g, N, 24), R.fractal(g, N, 2.2, 2); wob = 9 * R.fractal(g, N, 40, 3); a1, a2, _ = R.cells(g, N, 34); b1, b2, _ = cells(g, N, 420); zone = smooth(.5, 1.5, big); wx, wy = (np.rint(k * R.fractal(g, N, f, 4)).astype(int) for k, f in ((17, 70), (17, 70))); bend = lambda a: a[(y + wy) % N, (x + wx) % N]  # cracks wander; they never run straight from corner to corner
    split = smooth(4.2, .8, bend(a2 - a1) + .5 * np.abs(wob)) * smooth(-.5, .5, np.roll(big, 300, 1) + .4 * mid); crazy = smooth(2.6, .5, bend(b2 - b1)) * zone; crack = np.clip(split + .6 * crazy, 0, 1); s1, _, who = cells(g, N, 5200); stone = smooth(4.6, 2, s1) * (g.random(5200)[who] > .45)
    h = .25 * mid + .3 * fine + .9 * stone - 3.2 * crack; c = mix((.225, .222, .215), (.30, .295, .28), smooth(-1.4, 1.5, big + .5 * mid)); c = mix(c, np.stack([.36 + .14 * g.random(5200)[who]] * 3, -1) * (1, .98, .93), stone * .55); c = mix(c, (.115, .11, .10), np.clip(crack, 0, 1) * .85); c = mix(c, (.33, .29, .22), smooth(.9, 2.2, -mid + .4 * big) * .35)
    c *= (1 + .05 * fine)[..., None]; R.png('T_LandmarkAsphalt_D', c, crack); R.png('T_LandmarkAsphalt_N', R.normal_map(h, .55))  # alpha is the cracks: weeds and moss start there

# ---------------------------------------------------------------- the overpass
DECK, WIDE, DEEP = 1020., 550., 166.                       # the road surface over the High road, half the width, and down to the girders' feet
PIER_TOP = DECK - DEEP - 10
def asphalt(m, L, torn, seed):
    """The road surface. Strips own their edges, so the lines keep a clean side; the shader wears them away. Alpha is paint."""
    cuts = sorted({-502., 502., -434., -422., 422., 434., -8., 8., *np.linspace(-422, -8, 12), *np.linspace(8, 422, 12), -468., 468.}); xs = np.linspace(-L / 2 + 3, L / 2 - 3, max(8, round(L / 26))); far = seed * 977.
    for y0, y1 in zip(cuts[:-1], cuts[1:]):
        X, Y = np.meshgrid(xs, (y0, y1), indexing='ij'); X = X.copy(); mid = (y0 + y1) / 2
        for s, deep in zip((-1, 1), torn):
            if deep: w = smooth(L / 2 - 2.6 * deep, L / 2, s * X); X -= s * w * (tear(Y.ravel(), np.full(Y.size, -6.), deep, seed + (s > 0) * 10) + 14 + 22 * np.abs(nz(np.stack([Y.ravel() * 0, Y.ravel(), Y.ravel() * 0], -1), 30, seed + 5))).reshape(Y.shape)
        q = np.stack([X.ravel() + far, Y.ravel(), 0 * X.ravel()], -1); hole = smooth(1.05, 1.5, nz(q, 62, 21)); z = 1.4 * nz(q, 130, 22) + .5 * nz(q, 30, 23) - 5 * hole; p = np.stack([X.ravel(), Y.ravel(), z], -1); nx = len(xs)
        for e in (0, 1): lip = p[[0, 1]] if e == 0 else p[[-2, -1]]; lip = lip.copy(); lip[:, 2] -= 9; p = np.concatenate([lip, p]) if e == 0 else np.concatenate([p, lip])
        line = mid in (-428., 428.) or (abs(mid) < 1 and True); dash = np.where((p[:, 0] + far) % 750 < 300, 1., 0.) if abs(mid) < 1 else np.ones(len(p)); wear = np.clip(.72 + .45 * nz(np.stack([p[:, 0] + far, p[:, 1], 0 * p[:, 0]], -1), 150, 24), 0, 1)
        col = np.ones((len(p), 4)); col[:, 1] = np.clip((.14 + .62 * smooth(360, 500, abs(mid))) * np.clip(.8 + .75 * nz(np.stack([p[:, 0] + far, p[:, 1], 0 * p[:, 0]], -1), 85, 26), .1, 1.5) + .3 * np.concatenate([[0, 0], hole, [0, 0]]), 0, 1); col[:, 2] = np.clip(.5 + .1 * nz(np.stack([p[:, 0] + far, p[:, 1], 0 * p[:, 0]], -1), 200, 25), 0, 1); col[:, 3] = dash * wear if line else 0
        i = np.arange(nx + 1) * 2; n = np.tile((0, 0, 1.), (len(p), 1)); m.add('asphalt', p, n, p[:, :2] / 400 + seed * .13, col, np.concatenate([np.stack([i, i + 2, i + 3], 1), np.stack([i, i + 3, i + 1], 1)]))
def deck(name, L, torn=(0, 0), seed=1, girders=True, kerbs=(1, 1), rays=12):
    """One length of bridge deck. Its origin is the middle of the road surface."""
    m, k = R.Mesh(), Kit(seed); cast(m, (L / 2, WIDE, 16), (0, 0, -22), seed=seed, torn=torn, moss=.75, tone=.52, stain=.12); asphalt(m, L, torn, seed)
    for s in (-1, 1):
        if kerbs[s > 0]: cast(m, (L / 2, 24, 15), (0, s * 526, 7), seed=seed + 2 + s, torn=tuple(x * 1.15 for x in torn), moss=.62, tone=.60, chip=8)
    G = (-390, -130, 130, 390)
    if girders:
        for j, y in enumerate(G): t = tuple(x * (1.25 + .5 * ((j * 7 + seed) % 3)) for x in torn); cast(m, (L / 2 - 6, 24, 58), (0, y, -92), seed=seed + 20 + j, torn=t, moss=.25, tone=.44, stain=.2); cast(m, (L / 2 - 6, 35, 9), (0, y, -157), seed=seed + 20 + j, torn=t, moss=.25, tone=.44, stain=.3, chip=7)
        for x in ([-L / 2 + 50] if not torn[0] else []) + ([0] if L > 1500 else []) + ([L / 2 - 50] if not torn[1] else []): cast(m, (13, 385, 42), (x, 0, -84), seed=seed + 31, moss=.2, tone=.42, chip=5)
    for s, deep in zip((-1, 1), torn):
        if not deep: k.block('iron', (s * (L / 2 - 7), 0, -1.2), (6, 500, 2.4), OLD, .5); continue
        x = s * (L / 2 - deep * .55); bars(k, x, [-510 + 1020 * i / 19 + k.roll(-9, 9) for i in range(20)], -15, s); bars(k, x, [-490 + 980 * i / 13 + k.roll(-15, 15) for i in range(14)], -31, s, (30, 90), .8)
        for y in G if girders else (): bars(k, s * (L / 2 - deep * 1.1), [y - 18, y, y + 18], -155, s, (60, 160), .5); bars(k, s * (L / 2 - deep * 1.1), [y - 9, y + 9], -60, s, (40, 100), .6)
    k.into(m); R.occlusion(m, rays, 170); m.save(name)
def flare(p): p = p.copy(); low = np.clip(-p[:, 2] / 78 * .5 + .5, 0, 1); p[:, 2] += low * 96 * smooth(215, 480, np.abs(p[:, 1])) ** 1.3; return p
def column(m, x, y, top, long, seed, torn=0, half=76, lean=(0, 0)): cast(m, (long / 2, half, half), (x, y, top - long / 2), turn(0, 90 + lean[0], lean[1]), seed, 46, 15, 16, (0, torn), .5, .55, .18)
def piers():
    m, k = R.Mesh(), Kit(3); cast(m, (86, 480, 78), (0, 0, -78), seed=40, warp=flare, moss=.6, stain=.35, tone=.5, edge=5, chip=16)  # two square columns under a flared crosshead
    for s in (-1, 1): column(m, 0, s * 270, -60, 1900, 42 + s)
    for y in (-390, -130, 130, 390): k.block('iron', (0, y, 5), (28, 26, 5), OLD, 1)
    k.into(m); R.occlusion(m, 12, 200); m.save('SM_OverpassPier')
    m, k = R.Mesh(), Kit(4)  # what is left of the pier the fallen span folded over. It stands on the ground
    for s, hi in ((-1, 560), (1, 395)): column(m, 0, s * 270, hi, hi + 320, 46 + s, 130); bars(k, 0, [], 0, 1); [k.tube('iron', [(a, s * 270 + b, hi - 150), (a * 1.05, s * 270 + b, hi - 30), (a * 1.5 + k.roll(-25, 25), s * 270 + b * 1.4 + k.roll(-25, 25), hi + k.roll(0, 55))], [1.6], 5, dim(IRON, k.roll(.7, 1.1))) for a in (-52, 0, 52) for b in (-52, 52)]
    k.into(m); R.occlusion(m, 14, 200, 0); m.save('SM_OverpassStump')
MAST = (-4350, -980)
CHUNKS = dict(A=(195, 125), B=(125, 95))
def debris():
    for n, (a, b) in CHUNKS.items():  # broken pieces of the deck. Origin in the middle of the slab
        m, k = R.Mesh(), Kit(ord(n)); cast(m, (a, b, 19), seed=ord(n), res=22, torn=(a * .3, a * .36), moss=.52, chip=20, stain=.15); bars(k, a * .78, [-b * .8 + b * 1.6 * i / 6 for i in range(7)], 2, 1, (30, 80)); bars(k, -a * .8, [-b * .7 + b * 1.4 * i / 5 for i in range(6)], -6, -1, (25, 70)); k.into(m); R.occlusion(m, 18, 110); m.save('SM_OverpassSlab' + n)
    m, k = R.Mesh(), Kit(9); cast(m, (210, 24, 58), (0, 0, 9), seed=61, torn=(95, 120), res=24, moss=.7, stain=.2); cast(m, (210, 35, 9), (0, 0, -56), seed=61, torn=(95, 120), res=24, moss=.5, stain=.3); bars(k, 130, (-18, 0, 18), -54, 1, (60, 140)); bars(k, -140, (-18, 0, 18), -54, -1, (50, 110)); k.into(m); R.occlusion(m, 18, 110); m.save('SM_OverpassGirder')
    m, k = R.Mesh(), Kit(10); g = np.random.default_rng(62)  # a heap, biggest pieces lowest
    for i in range(38):
        r = 300 * math.sqrt(g.random()); a = g.random() * 6.283; z = max(0, 125 * (1 - r / 300)) * g.random() ** .5; s = g.uniform(.5, 1.15) * (1.25 - .5 * z / 125); cast(m, (g.uniform(40, 84) * s, g.uniform(28, 56) * s, g.uniform(12, 22) * s), (math.cos(a) * r, math.sin(a) * r * .8, z + 6), turn(g.uniform(0, 360), g.uniform(-24, 24), g.uniform(-24, 24)), 100 + i, 30, 3, 13, (12, 16), g.uniform(.36, .62), .75)
    for i in range(12): a = i * .52; r = 90 + 130 * g.random(); k.tube('iron', [(math.cos(a) * r, math.sin(a) * r * .8, 60), (math.cos(a) * r * 1.1, math.sin(a) * r, 130), (math.cos(a) * r * 1.35, math.sin(a) * r * 1.2, 150 + 50 * g.random())], [1.5], 5, IRON)
    k.into(m); R.occlusion(m, 14, 130, 0); m.save('SM_OverpassHeap')
    def foot(p): p = p.copy(); t = (p[:, 2] + 42) / 84; p[:, 1] *= np.interp(t, (0, .18, .42, 1), (1, .98, .50, .34)); return p
    m, k = R.Mesh(), Kit(11); cast(m, (150, 32, 42), (0, 0, 42), seed=63, res=18, edge=3, chip=12, warp=foot, moss=.6, tone=.62, stain=.1); [k.tube('iron', [(s * 148, 0, 30), (s * 163, 0, 32), (s * 163, 0, 52), (s * 148, 0, 54)], [1.6], 6, IRON) for s in (-1, 1)]; k.into(m); R.occlusion(m, 18, 90, 0); m.save('SM_OverpassBarrier')
def steel():
    wave = [(0, -16), (3.4, -13), (4.2, -9), (1.0, -3), (1.0, 3), (4.2, 9), (3.4, 13), (0, 16)]
    for n, bent in (('Rail', 0), ('RailBent', 1)):  # four metres of guard rail. It stands on the kerb, and the road is on its +Y side
        k = Kit(12 + bent); way = lambda t: (200 * (2 * t - 1) * (1 - .05 * bent), -34 * bent * math.sin(t * 2.6) ** 2 - 30 * bent * smooth(.6, 1, t), 61 - bent * 52 * smooth(.45, 1, t) + bent * 6 * math.sin(t * 9))
        for o in (1, -1): k.grid('frame', [[((lambda q: (q[0], q[1] + 7 + b * 1.15 + o * .35, q[2] + z))(way(i / 16)), (0, o, 0), (i * .19, .788 + .064 * j / 7), dim(mix3(PAINT, IRON, .5 + .5 * math.sin(i * 1.7 + j * .6 + 9 * bent)), .9), None) for i in range(17)] for j, (b, z) in enumerate(wave)])
        for i, x in enumerate((-150, -50, 50, 150)): t = (x + 200) / 400; q = way(t); lean = q[1] * .8; k.pole('iron', (x, 0, -6), (x + bent * 9 * (i - 1), lean, q[2] + 17), 4.4, 4.1, 6, OLD); k.block('iron', (x, 0, 1), (9, 9, 1.6), OLD, .5)
        old_road_build.rusty(sys.modules[__name__], k, 'SM_Overpass' + n, .4, 14, 0)
    k = Kit(14); k.block('iron', (0, 0, 2), (17, 17, 3), OLD, 1); k.tube('enamel', [(0, 0, 0), (0, 0, 220), (0, 0, 640), (0, 10, 760), (0, 52, 838), (0, 120, 868), (0, 190, 872)], [10.5, 10, 7.6, 7, 6.2, 5.4, 4.8], 10, mix3(PAINT, IRON, .42)); k.lathe('iron', [(14, 0), (14, 34), (11, 46)], 10, IRON)  # a lamp post, dead for longer than anybody remembers. The arm points along +Y
    k.block('enamel', (0, 222, 868), (15, 42, 6), dim(PAINT, .8), 3); k.block('iron', (0, 228, 861), (11, 30, 3), dim(IRON, .4), 1); k.pole('iron', (0, 198, 860), (4, 204, 812), .7)
    old_road_build.rusty(sys.modules[__name__], k, 'SM_OverpassLamp', .55, 14, 0)
    k = Kit(16); H = 3000; lean = lambda z: (z * .035 + 60 * (z / H) ** 2, z * .012)  # the tall mast that lit the whole junction: it stands over the trees, and is what a Seeker sees from far off
    for i in range(6): a, b = H * i / 6, H * (i + 1) / 6; k.pole('iron', (*lean(a), a), (*lean(b), b), 31 - 2.9 * i, 31 - 2.9 * (i + 1), 14, mix3(PAINT, IRON, k.roll(.25, .7))); k.lathe('iron', [(33.5 - 2.9 * i, -7), (33.5 - 2.9 * i, 7)], 14, OLD, (*lean(a + 8), a + 8))
    k.lathe('iron', [(64, -30), (64, 10), (36, 12), (34, 60)], 14, OLD); x, y = lean(H); ring = lambda r, z, n=24: [(x + r * math.cos(t), y + r * math.sin(t), H + z + .13 * r * math.cos(t)) for t in np.linspace(0, 2 * math.pi, n + 1)]
    for r, z, w in ((165, -40, 6.5), (165, 48, 4.5), (70, -40, 5)): k.tube('iron', ring(r, z), [w], 7, OLD)
    for i in range(8):
        t = 2 * math.pi * (i + .5) / 8; c, d = math.cos(t), math.sin(t); k.pole('iron', (x + 12 * c, y + 12 * d, H - 20), (x + 165 * c, y + 165 * d, H - 40 + 21 * c), 5, 4, 7, OLD); k.pole('iron', (x + 165 * c, y + 165 * d, H - 40 + 21 * c), (x + 165 * c, y + 165 * d, H + 48 + 21 * c), 3, None, 6, OLD)
        if i in (2, 5): k.tube('iron', [(x + 165 * c, y + 165 * d, H - 40), (x + 172 * c, y + 172 * d, H - 110), (x + 168 * c, y + 168 * d, H - 230)], [1.6], 5, IRON); continue
        k.block('enamel', (x + 205 * c, y + 205 * d, H - 52 + 26 * c), (46, 37, 17), dim(PAINT, k.roll(.6, .95)), 4, turn(math.degrees(t), -32 - 30 * (i == 7)))
    old_road_build.rusty(sys.modules[__name__], k, 'SM_OverpassMast', .6, 14, 0)
    k = Kit(15); SEA = (.20, .33, .31); CHALK = (.78, .76, .68)  # a road sign as wide as the High road, in a script nobody reads now. It faces +Y; origin in its middle
    for i in range(6): k.block('enamel', (-290 + 116 * i, 0, 0), (57.4, 1.6, 104 - (i == 5) * 22), dim(SEA, k.roll(.8, 1.15)), .6)
    for z in (-98, 98): k.block('iron', (0, 1, z), (350, 3, 4), OLD, .8)
    for x in (-350, 350): k.block('iron', (x, 1, 0), (4, 3, 100), OLD, .8)
    for x in (-220, 0, 220): k.block('iron', (x, -12, 10), (6, 9, 112), OLD, .8)
    flat = lambda x, z, a, b, r=0: k.block('enamel', (x, 2.4, z), (a, 1, b), dim(CHALK, k.roll(.72, 1)), .2, turn(0, r))
    flat(-255, -12, 7, 58); flat(-281, 33, 7, 40, -42); flat(-229, 33, 7, 40, 42)                       # an arrow, straight on
    for z, row in ((40, (34, 12, 22, 40, 12, 28)), (-34, (20, 30, 12, 44, 18))):
        x = -150
        for w in row: flat(x + w / 2, z, w / 2, 6); flat(x + w / 2, z + (22 if w % 4 else -22), w / 2, 6); flat(x + 6, z, 6, 24) if w > 20 else None; x += w + 16
    m = k.into(R.Mesh()); R.occlusion(m, 12, 60); m.save('SM_OverpassSign')
def mix3(a, b, t): return tuple(x + (y - x) * min(max(t, 0), 1) for x, y in zip(a, b))

def overpass(build):
    S = OVER; g = np.random.default_rng(5)
    A0, A1, AL = (1205., DECK), 22.8, 1844.; B0, B1, BL = (2890., 300.), 31.0, 1880.; H0, H1, HL = (-3835., DECK - 14), 33.0, 860.       # the fallen span in two lengths, and the piece that hangs at the other end: top edge, slope, length
    if build:
        deck('SM_OverpassSpan', 2400, seed=1); deck('SM_OverpassStub', 270, (150, 0), 2); deck('SM_OverpassFallA', AL, (0, 90), 3); deck('SM_OverpassFallB', BL, (110, 60), 4); deck('SM_OverpassHang', HL, (70, 110), 5, False); piers(); debris(); steel()
    def slope(at, fall, s, side=0, up=0, way=1): a = math.radians(fall); return at[0] + way * (math.cos(a) * s + math.sin(a) * up), side, at[1] - math.sin(a) * s + math.cos(a) * up
    # ---- what still stands: two spans on three piers, end to end across the High road
    for x, yaw in ((-2400, 0), (0, 180)): S.put('SM_OverpassSpan', x, 0, DECK, yaw); S.box((x, 0, DECK - 83), (1200, WIDE, 83)); [S.box((x, s * 526, DECK + 11), (1200, 24, 11)) for s in (-1, 1)]
    S.put('SM_OverpassStub', -3735, 0, DECK); S.box((-3690, 0, DECK - 83), (90, WIDE, 83))
    for x in (-3600, -1200, 1200):
        S.put('SM_OverpassPier', x, 0, PIER_TOP, 180 * (x == 1200)); S.box((x, 0, PIER_TOP - 40), (86, 480, 40))
        for s in (-1, 1): S.box((x, s * 270, PIER_TOP - 980), (76, 76, 940))
    # ---- the span that fell: it broke its back over a pier, and a Seeker walks up it
    for mesh, at, fall, L, tilt in (('SM_OverpassFallA', A0, A1, AL, 0), ('SM_OverpassFallB', B0, B1, BL, 1.5)): S.put(mesh, *slope(at, fall, L / 2), pitch=-fall, roll=tilt); S.box(slope(at, fall, L / 2, 0, -83), (L / 2 - 20, WIDE, 83), pitch=-fall, roll=tilt)
    S.put('SM_OverpassStump', 2990, 0); [S.box((2990, s * 270, float(S.under(2990, s * 270)) + hi / 2 - 100), (76, 76, hi / 2 + 60)) for s, hi in ((-1, 470), (1, 320))]
    # ---- the end that hangs by its bars. From its lip it is a jump down on to the heap
    S.put('SM_OverpassHang', *slope(H0, H1, HL / 2, way=-1), yaw=180, pitch=-H1, roll=-2); S.box(slope(H0, H1, HL / 2 - 20, 0, -19, -1), (HL / 2 - 40, WIDE - 15, 19), yaw=180, pitch=-H1, roll=-2)
    S.put('SM_OverpassHeap', -4950, 60, yaw=20); gz = float(S.under(-4950, 60)); S.box((-4950, 60, gz), (210, 170, 52), 20); S.box((-4950, 60, gz + 30), (110, 90, 68), 20)
    # ---- the old road went on both ways. One pier each side says so
    S.put('SM_OverpassPier', -6150, 40, PIER_TOP - 60, 4, -4, 3); [S.box((-6150, 40 + s * 270, PIER_TOP - 1040), (82, 82, 940), 4, -4, 3) for s in (-1, 1)]; S.box((-6150, 40, PIER_TOP - 100), (86, 480, 40), 4, -4, 3)
    S.put('SM_OverpassPier', 6150, 0, PIER_TOP - 30, 180, 0, -2); [S.box((6150, s * 270, PIER_TOP - 1010), (80, 80, 940), 0, 0, 2) for s in (-1, 1)]; S.box((6150, 0, PIER_TOP - 70), (86, 480, 40), 0, 0, 2)
    # ---- guard rails: + whole, b bent, a space is a gap. Each letter is four metres
    for s, row in ((1, 'b++ b++b +b '), (-1, '+ ++ b +++b+')):
        for i, c in enumerate(row):
            x = -3400 + 400 * i
            if c != ' ': S.put('SM_OverpassRail' + 'Bent' * (c == 'b'), x, s * 530, DECK + 22, 180 * (s > 0), roll=0); S.box((x, s * 530, DECK + 60), (200, 9, 38), step=False, camera=False)
    for at, fall, rails in ((A0, A1, ((230, 1, 0), (640, 1, 0), (1450, 1, 1), (230, -1, 0), (1040, -1, 1))), (B0, B1, ((700, -1, 1), (1100, 1, 1)))):
        for d, s, bent in rails: S.put('SM_OverpassRail' + 'Bent' * bent, *slope(at, fall, d, s * 530, 20), yaw=180 * (s > 0), pitch=fall if s > 0 else -fall); S.box(slope(at, fall, d, s * 530, 58), (200, 9, 38), pitch=-fall, step=False, camera=False)
    # ---- lamp posts, all leaning their own way, and the sign that looks down the High road
    for x, s, pitch, roll in ((-2950, 1, -5, 4), (-1750, -1, 9, -3), (-520, 1, -12, 2), (760, -1, 5, 5)): S.put('SM_OverpassLamp', x, s * 528, DECK + 20, 180 * (s > 0), pitch * (1 if s < 0 else -1), roll); a = math.radians(pitch); S.box((x - math.sin(a) * 200, s * 528, DECK + 20 + 200 * math.cos(a)), (11, 11, 200), 0, pitch, 0, False, False)
    x, y = MAST; z = float(S.under(x, y)); S.put('SM_OverpassMast', x, y, z, 200); S.post(x - 12, y - 4, z - 40, z + 760, 36)
    S.put('SM_OverpassLamp', 1750, 980, float(S.under(1750, 980)) + 14, 12, -88, 0)
    S.put('SM_OverpassSign', 60, 574, DECK - 62, 0, -3.5); S.put('SM_OverpassSign', -60, -574, DECK - 70, 180, 2)
    # ---- cover at the foot: broken deck and road barriers, none nearer than 9 m to where the pack rests
    def lie(mesh, x, y, yaw, pitch, roll, up, half, **k): z = float(S.under(x, y)) + up; S.put(mesh, x, y, z, yaw, pitch, roll); S.box((x, y, z), half, yaw, pitch, roll, **k)
    lie('SM_OverpassSlabA', -2180, -380, 64, 27, 4, 66, (165, 118, 17)); lie('SM_OverpassSlabB', -2030, -150, 20, 4, -6, 14, (100, 88, 17)); lie('SM_OverpassSlabA', 2150, 860, -38, -24, 5, 62, (165, 118, 17)); lie('SM_OverpassGirder', 1830, -930, 24, 5, 7, 52, (150, 30, 62)); lie('SM_OverpassSlabB', 3300, -800, 80, 14, 20, 30, (100, 88, 17)); lie('SM_OverpassGirder', -4480, -1250, -52, -4, -12, 48, (150, 30, 62)); lie('SM_OverpassSlabB', -4700, 560, 130, 18, 5, 34, (100, 88, 17))
    S.put('SM_OverpassHeap', 2960, 30, yaw=75, scale=.95); gz = float(S.under(2960, 30)); S.box((2960, 30, gz), (210, 160, 60), 75)
    for x, y, yaw in ((-2750, 520, 8), (-2420, 590, 17), (-4150, -2050, -35), (-3880, -2270, -42), (1900, 250, 84)):
        z = float(S.under(x, y)) - 5; S.put('SM_OverpassBarrier', x, y, z, yaw); S.box((x, y, z + 12), (150, 31, 14), yaw); S.box((x, y, z + 46), (150, 15, 38), yaw)
    # ---- what the valley did with it. Plants use the game's own meshes; nothing tall stands in the middle of the deck
    def top(x):  # height of whatever a plant on the old road grows from, and False past its ends
        if -3800 < x < 1200: return DECK
        if 1230 < x < 2850: return A0[1] - math.tan(math.radians(A1)) * (x - A0[0])
        if 2990 < x < 4150: return B0[1] - math.tan(math.radians(B1)) * (x - B0[0])
    for i in range(2600):
        x, y = g.uniform(-3800, 4150), g.uniform(-545, 545); t = top(x)
        if t is None: continue
        q = np.array([[x, y, 0.]]); edge = smooth(330, 480, abs(y)); joint = max(smooth(60, 10, abs(x - j)) for j in (-3600, -1200, 1200)); patch = smooth(.35, 1.1, float(nz(q, 260, 31)[0]))
        if g.random() > max(.95 * edge, .85 * joint, .55 * patch, .035, .7 * smooth(3500, 4150, x)): continue
        k = g.random(); tall = .55 + .55 * g.random(); kind = 'GrassSeed' if k < .26 * (edge + .3) else 'GrassA' if k < .55 else 'GrassShort' if k < .82 else 'Clover' if k < .93 else 'Fern' if edge > .5 else 'GrassShort'
        S.put('SM_Reach' + kind, x, y, t + (20 if abs(y) > 502 else -2), g.uniform(0, 360), scale=(1.1, 1.1, tall))
    for x, y, mesh, k in ((-3260, 330, 'OakB', .21), (-2510, -400, 'PineB', .24), (-980, 420, 'PineA', .15), (-140, -440, 'PineB', .16), (1010, 430, 'OakA', .17), (-1830, 440, 'Bush', .8), (-3650, -430, 'Bush', .95), (-1290, -470, 'Bush', .7), (520, 470, 'Bush', .6), (1180, -430, 'Bush', .75), (1950, -450, 'Bush', .8), (2780, 420, 'Bush', .9), (3620, -380, 'Bush', .85)): S.put('SM_Reach' + mesh, x, y, top(x) - 6, g.uniform(0, 360), scale=k)
    for x, y, k in ((-5200, -250, 1.1), (-4700, 330, .8), (3180, 330, .9), (2700, -300, .8), (4300, 690, 1.0), (4350, -640, .9), (-6020, 420, 1.0), (6020, -430, .9)): S.put('SM_ReachBush', x, y, yaw=g.uniform(0, 360), scale=k)
    for s in (-1, 1):
        for x in np.arange(-3700, 1150, 330) + 120 * s:
            if (abs(x) < 480 and g.random() < .8) or g.random() < .22: continue
            S.put('SM_ReachIvyHang', x + g.uniform(-60, 60), s * 548, DECK + 16, 180 * (s > 0), scale=(1.0 + .5 * g.random(), 1, .7 + .9 * g.random()))
        for d in (350, 800, 1300): x, _, z = slope(A0, A1, d, 0, 12); S.put('SM_ReachIvyHang', x, s * 548, z, 180 * (s > 0), scale=(1.1, 1, .7 + .5 * g.random()))
    for y in (-420, -200, 30, 260, 440): x, _, z = slope(H0, H1, HL - 90, 0, 8, -1); S.put('SM_ReachIvyHang', x - 14, y, z, -90, scale=(.9, 1, .6 + .7 * g.random()))
    for x in (-6150, -3600, -1200, 1200, 6150):
        for s in (-1, 1):
            gz = float(S.under(x, s * 270))
            for yaw, dx, dy in ((0, 0, -78), (180, 0, 78), (-90, -78, 0), (90, 78, 0)):
                if g.random() < .45: S.put('SM_ReachIvyWall', x + dx, s * 270 + dy, gz - 15, yaw, scale=(.46, 1, .7 + .75 * g.random()))
    for x, y in ((-6150, 300), (-6150, -350), (6150, 250), (6150, -300)): S.put('SM_ReachIvyHang', x - 90, y, PIER_TOP - 30, -90, scale=(.9, 1, 1.0))
    # ---- no trees through the deck, round the break, or between the fighting floor and the roads
    for x in np.arange(-4200, 4300, 600): S.free(x, 0, 950)
    for x, y, d in ((-4950, 60, 900), (-5600, 700, 700), (-6150, 40, 800), (6150, 0, 800), (4700, 300, 900), (*MAST, 500), (-3150, -870, 1500), (-2900, 1300, 900)): S.free(x, y, d)
    # the deck comes into view where the land first lets it: 138 m off on the High road, 136 m off on the Meadow path. Then it stays there
    for at in ((-10700, -300), (-12610, -893), (-14501, -1541), (-16738, -2648), (-22932, 6055), (-23714, 4779), (-24153, 2842), (-24019, 349)): S.look(*at, (-2400, 0, 1060), (-1200, 0, 1060), (0, 0, 1060), (1100, 0, 1060))

# ---------------------------------------------------------------- the gate
PLANE, SPAN, TIER = 550., 1010., 1700.                     # how far past its spot it stands, half the way through, and the height of the lower arches
BAY = 1100.; OUTER = 1720.                                 # one arch of the old aqueduct, and the far side of each great pier
BLOCKS = []                                                # the big stones of the fallen arch: where, how large, how turned
def great(name, seed, side):
    """One of the two great piers, with the start of the broken arch. X is to the right of the way through, as in lower() and upper()."""
    R0, W, Z = SPAN, 112, 480; X = lambda z: 0 if z - Z >= R0 + W else (R0 + W if z <= Z else math.sqrt((R0 + W) ** 2 - (z - Z) ** 2))
    tip = (lambda z: 0 if z < 1330 else -530 - 20 * smooth(1330, 1420, z) - 330 * smooth(1420, 1690, z)) if side < 0 else (lambda z: 0 if z < 1060 else -850 - 60 * smooth(1060, 1140, z) - 400 * smooth(1140, 1690, z)); j = R.jag(seed, tip)
    keep = lambda x, z: np.where(np.asarray(z) < 500, True, j(np.asarray(x) * -side, z)); s = R.Masonry(seed, keep, .012, .62); far = lambda f: ((lambda z: -OUTER), (lambda z: -f(z))) if side < 0 else ((lambda z: f(z)), (lambda z: OUTER)); pier = far(lambda z: R0)
    batter = lambda z: 250 + 34 * smooth(480, -100, z); s.rows(*pier, -560, 60, batter, 60, 28, 118); s.rows(*pier, 60, Z - 40, batter, 54, 0, 100); s.course(*pier, Z - 40, Z, 250, 20, 116)
    s.rows(*far(X), Z, Z + R0 + W, 238, 52, 0, 100); s.rows(*far(lambda z: 0), Z + R0 + W, TIER - 86, 238, 50) if Z + R0 + W < TIER - 110 else None; s.course(*far(lambda z: 0), TIER - 86, TIER - 44, 220, 16, 120); s.course(*far(lambda z: 0), TIER - 44, TIER, 220, 34, 130)
    rib = ((lambda z: side * (R0 + 365) - 165), (lambda z: side * (R0 + 365) + 165)); s.rows(*rib, -560, 1120, lambda z: 338 + 20 * smooth(300, -100, z), 56, 0, 110); s.rows(*rib, 1120, 1210, 300, 45, 0, 100)  # a buttress up the middle of each face
    s.ring(0, Z, R0, W, 238, 31, 9, (lambda a: a < 1.06) if side < 0 else (lambda a: a > math.pi - .67)); return s.finish(name, rays=12)
def stones():
    """Stones from the crown of the arch, as they fell: one behind each great pier, the rest in front, all off the road."""
    g = np.random.default_rng(83); R_ = []
    for x, y, a, b, c, yaw, pitch, roll, up in ((862, 1048, 92, 62, 56, 84, 8, 3, .35), (872, -1062, 90, 60, 55, 96, -6, -4, .35), (-20, 1210, 78, 52, 46, 15, 5, 9, .6), (-165, 1345, 84, 58, 52, 70, -12, 6, .65), (95, 1120, 66, 50, 40, -20, 9, -8, .7), (30, -1230, 94, 62, 56, -35, 7, 4, .6), (-150, -1370, 76, 56, 50, 40, -11, 8, .5), (85, -1085, 70, 54, 40, 12, 4, 9, .65), (-60, -1420, 80, 58, 48, 65, 9, 14, .5)):
        R_.append((x, y, float(GATE.under(x, y)) + c * up, a, b, c, yaw, pitch, roll))
    BLOCKS[:] = R_; return R_
def gate(build):
    S = GATE; g = np.random.default_rng(8); z0 = float(S.under(PLANE, 0)); fallen = stones()
    if build:
        great('SM_GateNorth', 81, -1); great('SM_GateSouth', 82, 1); m = R.Mesh()
        for i, (x, y, z, a, b, c, yaw, pitch, roll) in enumerate(fallen): R.blocks(m, [(R.CORNER * 2 - 1) * np.array((a, b, c)) @ np.array(turn(yaw, pitch, roll)) + (x, y, z)], 5, g.normal(.52, .1), lambda P: np.full(P.shape[:2], .75), g, jitter=3, chip=.5)
        R.occlusion(m, 20, 130); m.save('SM_GateStones'); camp()
    # ---- the two great piers and the broken arch between them, then the old aqueduct's own arches into the hill on both sides
    lay = lambda mesh, y, z, back=False: S.put(mesh, PLANE, y, z0 + z, 270 if back else 90)
    lay('SM_GateNorth', 0, 0); lay('SM_GateSouth', 0, 0); bay = lambda i: OUTER + BAY * (i + .5)
    for i in range(4): lay('SM_ReachLowerA' if i % 2 else 'SM_ReachLowerB', -bay(i), 0, i % 2 == 0); lay('SM_ReachLowerB' if i % 2 else 'SM_ReachLowerA', bay(i), 0, i % 2 == 1); lay('SM_ReachUpperB' if i % 2 else 'SM_ReachUpperA', -bay(i), TIER, i % 2 == 1)
    lay('SM_ReachUpperBroken', -bay(-1), TIER); lay('SM_ReachUpperBroken', bay(0), TIER, True); [lay('SM_ReachUpperA' if i % 2 else 'SM_ReachUpperB', bay(i), TIER, i == 2) for i in (1, 2, 3)]
    for s in (-1, 1):
        mid = (SPAN + OUTER) / 2; S.box((PLANE, s * mid, z0 + 570), (262, (OUTER - SPAN) / 2, 1130)); S.box((PLANE, s * (SPAN + 365), z0 + 325), (346, 165, 885))
        S.box((PLANE, s * (SPAN + 365), z0 - 250), (366, 372, 310)); S.box((PLANE, s * (800 if s < 0 else 950), z0 + (1520 if s < 0 else 1400)), (225, 210 if s < 0 else 60, 180 if s < 0 else 300))  # the plinth, and what hangs over the way
        for i in range(4):
            y = s * bay(i)
            for e in (-472, 472): S.box((PLANE, y + e, z0 + 240), (236, 80, 660))
            S.box((PLANE, y, z0 + 1535), (206, 552, 165))
    S.put('SM_GateStones', 0, 0, 0)
    for x, y, z, a, b, c, yaw, pitch, roll in fallen: S.box((x, y, z), (a - 3, b - 3, c - 2), yaw, pitch, roll)
    for x, y, yaw, k in ((-40, 1500, 40, .9), (150, -1500, 200, .8)): S.put('SM_ReachRubble', x, y, float(S.under(x, y)) - 20, yaw, scale=k); S.solid.append(('hull', x, y, float(S.under(x, y)) - 20, 0., yaw, 0., k, k, k, True, True))
    # ---- what people left in front of it
    S.put('SM_GateCamp', 0, 0, 0); S.put('SM_GateCloth', 0, 0, 0)
    for x, y in POLES: z = float(S.under(x, y)); S.post(x, y, z - 20, z + 560, 13)
    x, y = CAIRN; z = float(S.under(x, y)); S.post(x, y, z - 60, z + 150, 62); x, y, yaw = WRECK; S.box((x, y, float(S.under(x, y)) + 55), (150, 62, 62), yaw)
    # ---- green on the Reach's side only: this is where the water stopped
    face = PLANE - 245; g = np.random.default_rng(8)  # its own draw, so the plants stay put whether or not the stones were cut in the same run
    for s in (-1, 1):
        for y in np.arange(1060, 5300, 310):
            if g.random() < .2: continue
            if s > 0 and y < 1330: continue
            S.put('SM_ReachIvyHang', PLANE - 232, s * y, z0 + TIER + 8, -90, scale=(1.1 + .5 * g.random(), 1, .8 + .8 * g.random()))
        for y in np.arange(1480 if s < 0 else 2530, 5300, 340):
            if g.random() < .3: continue
            S.put('SM_ReachIvyHang', PLANE - 166, s * y, z0 + TIER + 792, -90, scale=(1.1 + .4 * g.random(), 1, .8 + .7 * g.random()))
        for y, k, tall in ((1090, .5, 1.1), (1640, .55, 1.5), (2210, .7, 1.1), (3280, .9, .9), (4400, .9, .7)): S.put('SM_ReachIvyWall', PLANE - 262 + 26 * (y > 1700), s * y, float(S.under(PLANE - 262, s * y)) - 20, -90, scale=(k, 1, tall * (1.2 if s < 0 else .9)))
        S.put('SM_ReachIvyWall', PLANE - 352, s * (SPAN + 330), float(S.under(PLANE - 352, s * 1340)) - 20, -90, scale=(.62, 1, .5))  # kept under the long cloth
    for x, y, k in ((120, 1120, .9), (200, -1120, 1.0), (60, 1690, 1.1), (90, 2350, 1.0), (150, -1750, .9)): S.put('SM_ReachBush', x, y, yaw=g.uniform(0, 360), scale=k)
    for i in range(150):  # fern and seed heads at the foot of the stones, on the same side
        y = g.choice((-1, 1)) * g.uniform(1030, 2900); x = PLANE - 280 - 70 * (abs(abs(y) - 1375) < 190) - abs(g.normal(0, 70)); k = g.random(); S.put('SM_Reach' + ('Fern' if k < .4 else 'GrassSeed' if k < .7 else 'GrassA'), x, y, yaw=g.uniform(0, 360), scale=(1.1, 1.1, .7 + .5 * g.random()))

    # ---- no trees in front of the stones: the way in has to be seen from the bend
    for side in (-1, 1):
        for x, y, d in ((PLANE, 1400, 900), (PLANE, 2700, 800), (PLANE, 4000, 700), (-500, 1500, 1000), (-1700, 1500, 1000), (-3000, 1350, 900), (-4300, 1250, 800), (-5600, 1100, 700)): S.free(x, side * y, d)
    for at in ((-3200, -7200), (-8400, -2800)): S.look(*at, (PLANE, -1150, 1690), (PLANE, -2100, 2450), (PLANE, 1500, 1690), (PLANE, 2500, 2450))  # from 340 m and 380 m away

POLES = ((-1400, -560), (-1400, 560)); CAIRN = (-1530, -800); WRECK = (1420, 560, 35)
def shell(k, c, rot, size, span=(200, 110), tint=(.86, .84, .78), thick=1.3):
    """A bent plate off a machine: a piece of a stretched ball with a lip."""
    R0, T0 = k.R, k.T; k.R, k.T = rot, c; rows = []
    for j in range(7):
        b = math.radians(-span[1] / 2 + span[1] * j / 6); rows.append([(math.cos(b) * math.cos(a) * size[0], math.cos(b) * math.sin(a) * size[1], math.sin(b) * size[2], a, b) for a in (math.radians(-span[0] / 2 + span[0] * i / 12) for i in range(13))])
    for o, q in ((1, 1.), (-1, 1 - thick / min(size))): k.grid('frame', [[((x * q, y * q, z * q), (o * x / size[0], o * y / size[1], o * z / size[2]), (a * .8, .79 + .06 * (b + 1) / 2), dim(mix3(tint, IRON, .15 + .5 * (j in (0, 6)) + .3 * (i in (0, 12))) if o > 0 else dim(IRON, .5), 1), None) for i, (x, y, z, a, b) in enumerate(row)] for j, row in enumerate(rows)])
    k.R, k.T = R0, T0
def camp():
    k = Kit(21, GATE); SANDY, RED, TEAL, CREAM, GOLD = T.SAND, T.RUST, T.LAKE, T.CREAM, T.GOLD
    for x, y in POLES:  # two whole trunks with copper caps, like the town's own gates
        s = 1 if y > 0 else -1; z = k.under(x, y); k.put(); T.courses(k, [(x + 30, y - 30), (x + 30, y + 30), (x - 30, y + 30), (x - 30, y - 30), (x + 30, y - 30)], z - 30, z + 34, 18, SANDY, 32, (30, 40)); k.pole('grey', (x, y, z - 20), (x + 3, y, z + 560), 11, 8, 12, dim(WHITE, .9), 2); k.lathe('copper', [(9, 0), (10, 8), (5, 18), (7, 26), (.05, 62)], 12, WHITE, (x + 3, y, z + 552))
        for h in (110, 150, 470, 520): k.coil((x + 1, y, z + h), (0, 0, 1), 11.4, 5, 1.2)
        k.pole('warm', (x, y - s * 12, z + 500), (x, y + s * 96, z + 508), 4, 3.2, 8, dim(WHITE, .85)); k.pole('warm', (x, y + s * 4, z + 430), (x, y + s * 62, z + 502), 3, 2.6, 7, dim(WHITE, .8))
        T.banner(k, (x - 1, y + s * 56, z + 502), 180, 66, 300, RED if y < 0 else TEAL, [(-22, 22, -60 - 44 * i, -72 - 44 * i, CREAM) for i in range(3)] + [(-4, 4, -52, -176, CREAM)])  # three bars through a line: the town's own sign for turn back
        T.mark(k, (x - 14, y, z + 250), T.axes((0, 1, 0), (-1, 0, 0)), 20)
    (ax, ay), (bx, by_) = POLES; za, zb = k.under(ax, ay) + 535, k.under(bx, by_) + 535; line = [(ax + 3, lerp(ay, by_, t), lerp(za, zb, t) - 105 * 4 * t * (1 - t)) for t in np.linspace(0, 1, 25)]; k.tube('rope', line, [1.5], 5, WHITE, False)
    for i in range(1, 24):  # a line of rags over the road, high enough for a cart
        x, y, z = line[i]; c = (RED, CREAM, GOLD, TEAL, RED)[i % 5]; w, h = 15 + 4 * (i % 3), 34 + 9 * (i * 7 % 4); k.grid('sway', [[((x + .6, y + a * w * (1 - .8 * t), z - 1 - h * t), (-1, 0, 0), (.702 + .056 * (a + 1) / 2, .715 + .17 * t), (*dim(c, .95), .5 * t), None) for a in (-1, 0, 1)] for t in (0, .5, 1)])
    for s, col in ((-1, TEAL), (1, RED)):  # long cloths down the front of the great piers, to be seen from the last bend
        y0 = s * (SPAN + 365); x = PLANE - 366; z = float(GATE.under(PLANE, 0)) + 1075; k.pole('grey', (x, y0 - 175, z), (x, y0 + 175, z + 4), 5, 4.4, 8, dim(WHITE, .85), 2); [k.pole('iron', (x + 24, y0 + e, z), (x - 4, y0 + e, z), 2.2, None, 6, IRON) for e in (-140, 140)]
        for i in (-1, 0, 1): long = 560 - 70 * abs(i) + 30 * i; c = col if i else CREAM; T.banner(k, (x - 7, y0 + i * 102, z - 4), 180, 92, long, c, [(-46, 46, -long * .62, -long * .66, GOLD), (-46, 46, -long * .70, -long * .71, CREAM if i else col)] + ([(-24, 24, -150 - 58 * j, -166 - 58 * j, col) for j in range(3)] + [(-5, 5, -138, -300, col)] if not i else []))
    g = np.random.default_rng(22); m = R.Mesh(); H = []; x0, y0 = CAIRN; z = k.under(x0, y0) - 12; tones = []  # the cairn: a flat stone for everybody who turned back
    for r in range(9):
        wide = 78 * (1 - r / 10.5); n = max(1, round(wide / 15)); h = g.uniform(8, 11)
        for i in range(n): a = 2 * math.pi * (i + .5 * (r % 2)) / n; d = wide * (.62 if n > 1 else 0); q = (wide * (.52 if n > 1 else .9), wide * (.40 if n > 1 else .7), h * g.uniform(.85, 1.05)); H.append((R.CORNER * 2 - 1) * q @ np.array(turn(math.degrees(a) + 90 + g.uniform(-14, 14), g.uniform(-4, 4), g.uniform(-4, 4))) + (x0 + math.cos(a) * d, y0 + math.sin(a) * d, z + h)); tones.append(g.normal(.55, .12))
        z += 2 * h - 1.5
    R.blocks(m, H, 4, tones, lambda P: np.full(P.shape[:2], .35), g, 'gate', jitter=1.6, chip=.4); k.put(); k.pole('warm', (x0, y0, z - 30), (x0 + 6, y0 - 4, z + 74), 2.4, 1.8, 7, dim(WHITE, .85)); T.banner(k, (x0 + 5, y0 - 2, z + 70), 190, 24, 46, RED, (), CREAM); shell(k, (x0 - 74, y0 + 16, z - 128), turn(170, 62, 10), (34, 30, 42), (150, 100))
    def heap(x, y, yaw, big):  # what the guards did to somebody else's machine, or somebody to theirs
        z = k.under(x, y); q = turn(yaw); at = lambda a, b, c: (x + q[0][0] * a + q[1][0] * b, y + q[0][1] * a + q[1][1] * b, z + c)
        shell(k, at(0, 0, 12 * big), turn(yaw, -12, 18), (92 * big, 46 * big, 40 * big), (210, 120)); shell(k, at(88 * big, 40 * big, 4), turn(yaw + 70, 20, -60), (48 * big, 34 * big, 26 * big), (170, 110), (.78, .44, .20)); shell(k, at(-96 * big, -38 * big, 3), turn(yaw - 40, -8, 74), (52 * big, 30 * big, 24 * big), (160, 120))
        for i in range(5): a = -70 * big + 32 * big * i; k.tube('copper', [at(a, math.cos(t) * 36 * big, 8 + math.sin(t) * 44 * big) for t in np.linspace(.1, 2.4 + .1 * i, 8)], [2.6 * big], 6, dim(WHITE, .8))
        k.tube('iron', [at(-110 * big, 0, 10), at(-30 * big, 6, 30 * big), at(60 * big, 2, 26 * big), at(128 * big, -10, 6)], [5.5 * big, 7 * big, 6 * big, 4 * big], 8, dim(WHITE, .8)); k.tube('iron', [at(40 * big, -30 * big, 10), at(76 * big, -66 * big, 46 * big), at(120 * big, -88 * big, 4)], [5 * big, 4 * big, 3 * big], 7, dim(WHITE, .8)); k.lathe('copper', [(.05, -5 * big), (10 * big, -4 * big), (10 * big, 4 * big), (.05, 5 * big)], 10, WHITE, at(76 * big, -66 * big, 46 * big), turn(yaw, 0, 90))
    heap(*WRECK, 1.35); heap(-1120, 940, 120, .75); heap(-700, -1010, 250, .8)
    k.put(); k.into(m, ('frame', 'cloth', 'stone')); R.occlusion(m, 12, 90); m.save('SM_GateCamp'); m = k.into(R.Mesh(), ('sway',)); m.save('SM_GateCloth')

# ---------------------------------------------------------------- the table
SITES = (OVER, GATE, ROAD)
def table(draft):
    names = list(dict.fromkeys(r[0] for s in SITES for r in s.show)); f = lambda v: ('%.3f' % v).rstrip('0').rstrip('.') if abs(v) > 5e-4 else '0'
    json.dump(dict(sites=[dict(name=s.name, at=list(s.at), yaw=s.yaw, base=s.base, show=s.show, solid=s.solid, clear=s.clear, looks=s.looks) for s in SITES]), open(os.path.join(WORK, 'layout.json'), 'w'))
    o = ['// Written by scripts/landmarks_build.py. Edit the script, not the numbers. Centimetres and degrees in each landmark\'s own frame.', 'const TCHAR* const Meshes[] = {'] + ['\tTEXT("%s"),' % n for n in names] + ['};']
    for s in SITES:
        o += ['// where its frame stands: X, Y, yaw', 'const FVector %sSpot(%.3f, %.3f, %.6f);' % (s.name, *s.at, s.yaw), '// mesh, X, Y, Z, pitch, yaw, roll, scale', 'const FPiece %sPieces[] = {' % s.name] + ['\t{ %d, %s },' % (names.index(r[0]), ', '.join(f(v) + ('.f' if '.' not in f(v) else 'f') for v in r[1:])) for r in s.show] + ['};', '// shape, X, Y, Z, pitch, yaw, roll, half size, step up, stops the camera', 'const FBlock %sBlocks[] = {' % s.name]
        o += ['\t{ EReachShape::%s, %s, %s, %s },' % (dict(box='Box', post='Trunk', hull='Hull')[r[0]], ', '.join(f(v) + ('.f' if '.' not in f(v) else 'f') for v in r[1:10]), *('true' if b else 'false' for b in r[10:])) for r in s.solid] + ['};']
    open(os.path.join(WORK, 'LandmarkTable.inl') if draft else TABLE, 'w', encoding='utf-8', newline='\n').write('\n'.join(o) + '\n'); print('table: ' + ', '.join('%s %d drawn, %d solid' % (s.name, len(s.show), len(s.solid)) for s in SITES))

def trees():
    """Tells the planting rules, in the world's own centimetres, where the landmarks want no tree."""
    path = os.path.join(ROOT, 'Calyx', 'Source', 'Calyx', 'ReachPlanting.inl'); text = open(path, encoding='utf-8').read(); a, b = '\t// >>> landmarks, written by scripts/landmarks_build.py\n', '\t// <<< landmarks\n'; assert text.count(a) == text.count(b) == 2
    world = lambda s, x, y, z=None: [*(s.at + s.X * x + s.Y * y)] + ([] if z is None else [s.base + z]); row = lambda v: '{ %s }' % ', '.join('%d' % round(x) for x in v)
    lists = ([row(world(s, x, y) + [q]) for s in (OVER, GATE) for x, y, q in s.clear], [row(world(s, *l[:3]) + world(s, *l[3:])) for s in (OVER, GATE) for l in s.looks]); out = text.split(a); done = out[0]
    for rows, rest in zip(lists, out[1:]): done += a + ''.join('\t' + ', '.join(rows[i:i + 4]) + ',\n' for i in range(0, len(rows), 4)) + b + rest.split(b, 1)[1]
    open(path, 'w', encoding='utf-8', newline='\n').write(done); print('trees: %d circles, %d views' % tuple(map(len, lists)))

if __name__ == '__main__':
    args = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []; draft = 'draft' in args; args = [a for a in args if a != 'draft'] or ['tex', 'overpass', 'gate', 'road', 'table']
    if 'tex' in args: tex()
    overpass('overpass' in args); gate('gate' in args)
    old_road_build.road(sys.modules[__name__], 'road' in args)
    if 'table' in args: table(draft); draft or trees()
    print('LANDMARKS BUILD COMPLETE', *args, '%.0fs' % (time.time() - R.T0))
