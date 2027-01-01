"""Shared shapes for the foundry yard: noise, rock carved from a field, masonry, timber, tubes, and the one place that says where the cliffs stand.

Metres, Unreal axes (X ahead from the gate to the furnace, Y right, Z up), origin in the middle of the court. Files are in centimetres.
Runs in Blender's Python, or in any Python with numpy for the parts that do not cast rays.
"""
import math, os, sys
import numpy as np
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); ART = os.path.join(ROOT, 'assets', 'foundry'); WORK = os.path.join(ART, 'work'); sys.path.insert(0, HERE)
import reach_build as R, foundry_topology as topology
R.MESH, R.TEX = os.path.join(ART, 'mesh'), os.path.join(ART, 'tex')
for d in (R.MESH, R.TEX, WORK): os.makedirs(d, exist_ok=True)
smooth, unit, lerp = R.smooth, R.unit, R.lerp
def mix(a, b, t): return np.asarray(a) + (np.asarray(b) - np.asarray(a)) * (np.asarray(t)[..., None] if np.ndim(t) else t)
def cells(g, n, count):
    """Tiling Worley like reach_build.cells, from a jittered grid: nearest and second nearest distance, and whose it is."""
    m = int(math.sqrt(count)); q = g.random((m, m, 2)); y, x = np.mgrid[0:n, 0:n] + .5; s = n / m; i, j = (x / s).astype(int), (y / s).astype(int); d1 = np.full((n, n), 1e9); d2 = d1.copy(); who = np.zeros((n, n), int)
    for a in range(-2, 3):
        for b in range(-2, 3):
            u, v = i + a, j + b; o = q[v % m, u % m]; d = np.hypot((u + o[..., 0]) * s - x, (v + o[..., 1]) * s - y); c = d < d1; d2 = np.where(c, d1, np.minimum(d2, d)); who = np.where(c, (v % m) * m + u % m, who); d1 = np.where(c, d, d1)
    return d1, d2, who
UP = np.array((0, 0, 1.))
COURT = 29.     # flat, clear radius
STAGE = 2.1     # height of the furnace platform

# ------------------------------------------------------------------------------------------- noise
PERM = np.random.default_rng(91).permutation(256); PERM = np.concatenate([PERM, PERM]).astype(np.int32); RND = np.random.default_rng(92).random(256).astype('f4')
def vn3(p):
    """Smooth value noise, 0..1, at points (..., 3)."""
    i = np.floor(p).astype(np.int32); f = (p - i).astype('f4'); f = f * f * (3 - 2 * f); i &= 255; x, y, z = i[..., 0], i[..., 1], i[..., 2]; out = 0
    for a in (0, 1):
        px = PERM[(x + a) & 255]; wx = f[..., 0] if a else 1 - f[..., 0]
        for b in (0, 1):
            py = PERM[(px + y + b) & 255]; wy = f[..., 1] if b else 1 - f[..., 1]
            for c in (0, 1): out = out + RND[PERM[(py + z + c) & 255]] * wx * wy * (f[..., 2] if c else 1 - f[..., 2])
    return out
def fbm3(p, oct=4, gain=.5):
    out, amp, tot = 0, 1., 0
    for k in range(oct): out = out + amp * vn3(p); tot += amp; amp *= gain; p = p * 2.03 + (17.3, 5.9, 11.1)
    return out / tot
def at(x, y, z, k): return np.stack([np.asarray(x, 'f4') * k[0], np.asarray(y, 'f4') * k[1], np.broadcast_to(np.asarray(z, 'f4') * k[2], np.shape(x))], -1)
def cells2(x, y, size, seed):
    """Jittered cells in plan: a random number for the nearest, and how far inside its edge we are."""
    x, y = x / size, y / size; i, j = np.floor(x).astype(np.int32), np.floor(y).astype(np.int32); d1 = np.full(np.shape(x), 9., 'f4'); d2 = d1.copy(); who = np.zeros(np.shape(x), np.int32)
    for a in (-1, 0, 1):
        for b in (-1, 0, 1):
            h = PERM[(PERM[(i + a + seed) & 255] + j + b) & 255]; d = np.hypot(i + a + RND[h] - x, j + b + RND[(h * 7 + 13) & 255] - y); c = d < d1; d2 = np.where(c, d1, np.minimum(d2, d)); who = np.where(c, h, who); d1 = np.where(c, d, d1)
    return RND[(who * 3 + 5) & 255], (d2 - d1) * size

# ------------------------------------------------------------------------------------------- where the rock stands
_g = np.random.default_rng(23); _n = 60; THICK = np.where(np.arange(_n) % 2 == 0, _g.uniform(2.3, 6.2, _n), _g.uniform(.45, 1.5, _n)); EDGE = np.cumsum(np.concatenate([[-7.], THICK])); HARD = np.arange(_n) % 2 == 0
RECESS = np.where(HARD, _g.uniform(-.25, .3, _n), _g.uniform(.5, 1.25, _n)); STEP = np.cumsum(np.where(HARD, _g.uniform(.15, 1.0, _n) + (_g.random(_n) > .8) * 1.6, 0))
def level(x, y, z):
    """Height within the beds: they dip a little and are never quite flat."""
    return z + .035 * x - .028 * y + 1.3 * (vn3(at(x, y, 0 * x, (.021, .021, 0))) - .5)
def capsule(x, y, a, b, ra, rb): dx, dy = b[0] - a[0], b[1] - a[1]; t = np.clip(((x - a[0]) * dx + (y - a[1]) * dy) / (dx * dx + dy * dy), 0, 1); return np.hypot(x - a[0] - t * dx, y - a[1] - t * dy) - lerp(ra, rb, t)
def smin(a, b, k): h = np.clip(.5 + .5 * (b - a) / k, 0, 1); return lerp(b, a, h) - k * h * (1 - h)
def cleft(x, y): return np.minimum(capsule(x, y, (-28, 0), (-43, 2.5), 2.9, 2.5), capsule(x, y, (-43, 2.5), (-66, -12), 2.5, 1.6))
def open_space(x, y):
    """Negative where the canyon is open, in metres to its wall."""
    w = at(x, y, 0 * x, (1 / 15, 1 / 15, 0)); wx, wy = x + 7 * (fbm3(w, 3) - .5), y + 7 * (fbm3(w + 31.7, 3) - .5)
    bx, by = np.abs(wx - 42) - 15, np.abs(wy) - 23; bay = np.hypot(np.maximum(bx, 0), np.maximum(by, 0)) + np.minimum(np.maximum(bx, by), 0) - 6
    d = smin(np.hypot(wx, wy) - 34.2, bay, 6); d = smin(d, capsule(wx, wy, (20, -26), (150, -120), 15, 88), 7)
    for s in (-1, 1): d = np.maximum(d, 4.9 - np.hypot(x + 35.2, y - s * 6.9)) # the shoulders the gate's stones lean on
    return np.minimum(d, cleft(x, y))
# bearing, height of the wall's brow, height of what stands behind it. The west side hides the back of the Reach's ranges; the south-west lets the sun in.
CROWN = np.array([(-180, 27, 116), (-168, 21, 104), (-150, 13, 82), (-138, 9, 36), (-118, 7.5, 12), (-95, 7, 11), (-70, 6, 9), (-40, 6, 8), (-14, 8, 10), (0, 14, 17), (16, 20, 24), (34, 27, 33), (55, 31, 40), (85, 33, 46), (112, 34, 62), (132, 33, 98), (150, 32, 116), (180, 27, 116)], float)
TURN = np.arange(-180, 181.); _w = np.exp(-(np.arange(-15, 16) / 5.) ** 2); _w /= _w.sum(); BROW, BACK = (np.convolve(np.pad(np.interp(TURN, CROWN[:, 0], CROWN[:, i])[:-1], 15, 'wrap'), _w, 'valid') for i in (1, 2)); BROW, BACK = np.append(BROW, BROW[0]), np.append(BACK, BACK[0]) # rounded, or the wall folds where the table turns
def crown(x, y, q):
    b = np.degrees(np.arctan2(y, x)); lo, hi = np.interp(b, TURN, BROW), np.interp(b, TURN, BACK); n = fbm3(at(x, y, 0 * x, (1 / 13, 1 / 13, 0)) + 7.7, 3) - .5
    who, _ = cells2(x + 3 * n, y, 9.5, 4); tall = smooth(45, 100, hi); t = np.clip((q - 9 + tall * (9 * n + 7 * (who - .5))) / (24 - 8 * tall), 0, 1); steps = (np.floor(t * 3) + smooth(.55, 1, t * 3 % 1)) / 3; return lerp(lo, hi, np.minimum(steps, 1)) * (1 + (.42 * n + .16 * (who - .5)) * (1 - .5 * tall))
def rock(x, y, z, far=False):
    """Positive inside the rock, roughly in metres."""
    x, y, z = (np.asarray(a, 'f4') for a in (x, y, z)); r = np.hypot(x, y)
    if far: q = far_plan(x, y); top = far_crown(x, y, q)
    else: q = open_space(x, y); top = crown(x, y, q)
    l = level(x, y, z); i = np.clip(np.searchsorted(EDGE, l) - 1, 0, _n - 1); lo, hi = EDGE[i], EDGE[i + 1]; k = 1.6 if far else 1.; edge = np.minimum(l - lo, hi - l)
    who, seam = cells2(x + .9 * np.sin(z * .35), y + .9 * np.cos(z * .31), 3.4 * k, i // 6 * 17); big, bs = cells2(x, y, 9.7 * k, 40)
    d = q - STEP[i] * (.42 if far else .62) - RECESS[i] * k - .30 * np.exp(-edge / .22) * HARD[i] + (1.5 * (who - .5) + 2.6 * (big - .5)) * k - .5 * k * np.exp(-seam / .42) - 1.15 * k * np.exp(-(bs / 1.1) ** 2); d = d * .8
    near = (np.abs(d) < 3.5) & (z < top + 3)
    if near.any(): X, Y, Z = x[near], y[near], z[near]; d[near] += (1.5 * (fbm3(at(X, Y, Z, (.28, .28, .20)), 4) - .5) + .30 * (fbm3(at(X, Y, Z, (1.3, 1.3, 3.1)) + 3.3, 2) - .5)) * k
    f = np.minimum(d, (top - z) * .8)
    if not far: f = np.minimum(f, r - 30.5); f = np.minimum(f, np.where(z < 9 + 2.5 * np.sin(x * .9), cleft(x, y) + .35 * np.sin(z * 1.7 + x), 9)); f = np.maximum(f, np.minimum(np.minimum(x + 41.5 + 1.5 * np.sin(z) + y * .2, 5 - z + 2 * np.sin(y * 2)), np.minimum(-34.2 - x - z * .55 - .5 * np.sin(y * 3 + z), 9 - np.abs(y - 1)))) # the fall of rock that blocks the way out
    return f.astype('f4')
# lone buttes and the far rim: x, y, radius, height
BUTTES = [(92, -56, 9.5, 33), (101, -46, 5, 24), (126, -92, 16, 47), (141, -78, 9, 36), (74, -98, 8, 22), (152, -34, 13, 40), (134, -22, 5, 31), (48, -118, 15, 27), (10, -124, 22, 24), (-46, -112, 20, 22), (118, 42, 20, 42), (150, 12, 9, 33), (78, -140, 20, 34), (163, -62, 8, 48), (112, -122, 7, 30)]
def far_plan(x, y):
    w = at(x, y, 0 * x, (1 / 26, 1 / 26, 0)); wx, wy = x + 15 * (fbm3(w, 3) - .5), y + 15 * (fbm3(w + 31.7, 3) - .5); q = np.hypot(wx, wy) - 170
    for a, b, r, h in BUTTES: q = np.maximum(q, r * 1.12 - np.hypot(wx - a, wy - b))
    return q
def far_crown(x, y, q):
    top = 27 + 30 * (fbm3(at(x, y, 0 * x, (1 / 44, 1 / 44, 0)) + 3.1, 3)) * smooth(168, 180, np.hypot(x, y)); best = np.full(np.shape(x), 1e9, 'f4')
    for a, b, r, h in BUTTES: d = np.hypot(x - a, y - b) / r; top = np.where((d < best) & (d < 2), h, top); best = np.minimum(best, d)
    who, _ = cells2(x, y, 8, 9); return top * (1 + .16 * (who - .5)) * (1 - .05 * smooth(0, 1, -q / 5))
def land(x, y):
    """Height of the ground. Exactly level inside the court and on the way in."""
    x, y = (np.asarray(a, 'f4') for a in (x, y)); r = np.hypot(x, y); q = open_space(x, y); n = fbm3(at(x, y, 0 * x, (1 / 19, 1 / 19, 0)) + 9.1, 4)
    h = smooth(30, 110, r) * (1.5 + 9 * n) + 2.3 * smooth(-5.5, 1.5, q) * (.4 + 1.2 * vn3(at(x, y, 0 * x, (.23, .23, 0)))) + 5.5 * smooth(-15, 3, far_plan(x, y)) * smooth(60, 80, r)
    return h * smooth(29.4, 36, r) * smooth(.3, 3, cleft(x, y))

# ------------------------------------------------------------------------------------------- carving
def carve(f, lo, hi, cell, block=72):
    """Surface nets over a box, one block at a time, sharing one grid so there are no cracks. Returns points and triangles wound outwards."""
    n = np.ceil((np.array(hi) - lo) / cell).astype(int); out = []
    for bx in range(0, n[0], block):
        for by in range(0, n[1], block):
            i, j, k = np.arange(bx, min(bx + block, n[0]) + 2), np.arange(by, min(by + block, n[1]) + 2), np.arange(0, n[2] + 2); X, Y, Z = np.meshgrid(lo[0] + i * cell, lo[1] + j * cell, lo[2] + k * cell, indexing='ij'); G = f(X, Y, Z)
            out_x, out_y = (i <= 0) | (i >= n[0]), (j <= 0) | (j >= n[1]); G[out_x] = np.minimum(G[out_x], -.5); G[:, out_y] = np.minimum(G[:, out_y], -.5) # the mass has a back, so the sun cannot shine through it
            S = G > 0
            if S.all() or not S.any(): continue
            c = [S[a:G.shape[0] - 1 + a, b:G.shape[1] - 1 + b, e:G.shape[2] - 1 + e] for a in (0, 1) for b in (0, 1) for e in (0, 1)]; cnt = sum(x.astype(np.int8) for x in c); act = (cnt > 0) & (cnt < 8); I = np.argwhere(act); num = np.full(act.shape, -1); num[act] = np.arange(len(I)); acc = np.zeros((len(I), 3)); w = np.zeros(len(I))
            corner = [(a, b, e) for a in (0, 1) for b in (0, 1) for e in (0, 1)]
            for p in range(8):
                for q in range(p + 1, 8):
                    A, B = np.array(corner[p]), np.array(corner[q])
                    if abs(A - B).sum() != 1: continue
                    ga, gb = G[tuple((I + A).T)], G[tuple((I + B).T)]; x = (ga > 0) != (gb > 0); t = np.where(x, ga / np.where(x, ga - gb, 1), 0); acc += np.where(x[:, None], A + t[:, None] * (B - A), 0); w += x
            V = lo + (I + acc / w[:, None] + (i[0], j[0], k[0])) * cell; T = []
            for ax in range(3): # every grid edge that crosses the surface gets the four cells round it. Blocks own the edges that start inside them
                u, v = (ax + 1) % 3, (ax + 2) % 3; s0 = [slice(None)] * 3; s1 = [slice(None)] * 3; s0[ax] = slice(0, -1); s1[ax] = slice(1, None); cross = S[tuple(s0)] != S[tuple(s1)]; E = np.argwhere(cross); E = E[(E[:, u] >= 1) & (E[:, v] >= 1) & (E[:, u] < act.shape[u]) & (E[:, v] < act.shape[v])]
                lim = (len(i) - 2, len(j) - 2); E = E[(E[:, 0] < lim[0] + (0 if ax == 0 else 1)) & (E[:, 1] < lim[1] + (0 if ax == 1 else 1))]
                if not len(E): continue
                du, dv = np.eye(3, dtype=int)[u], np.eye(3, dtype=int)[v]; q = np.stack([num[tuple((E - a * du - b * dv).T)] for a, b in ((1, 1), (0, 1), (0, 0), (1, 0))], 1); flip = ~S[tuple(E.T)]; q[flip] = q[flip][:, ::-1]; ok = (q >= 0).all(1); q = q[ok]; T += [q[:, [0, 1, 2]], q[:, [0, 2, 3]]]
            if T: T = np.concatenate(T); u_, T = np.unique(T, return_inverse=True); out.append((V[u_], T.reshape(-1, 3)))
    return out
def normals(p, t):
    f = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]]); return unit(np.stack([sum(np.bincount(t[:, i], f[:, k], len(p)) for i in range(3)) for k in range(3)], -1))
def weld(parts, tol=1e-3):
    P = np.concatenate([p for p, _ in parts]); o = np.cumsum([0] + [len(p) for p, _ in parts[:-1]]); T = np.concatenate([t + k for (_, t), k in zip(parts, o)]); _, first, inv = np.unique(np.round(P / tol).astype(np.int64), axis=0, return_index=True, return_inverse=True); return P[first], inv.ravel()[T]

# ------------------------------------------------------------------------------------------- colour. sRGB, as painted
TERRA, SALMON, CREAM, MAROON, VARNISH, SAND, OCHRE = (np.array(c) for c in ((.630, .385, .280), (.735, .515, .390), (.820, .710, .570), (.450, .255, .205), (.265, .185, .165), (.750, .590, .440), (.780, .600, .330)))
_b = np.random.default_rng(31); BED = np.array([(TERRA, SALMON, TERRA * .93, SALMON * .96, CREAM, TERRA * (1, .92, .9))[int(_b.choice(6, p=(.28, .24, .2, .12, .05, .11)))] if h else (MAROON, MAROON * 1.15, CREAM * .95)[int(_b.choice(3, p=(.5, .28, .22)))] for h in HARD])
def paint_rock(p, n, shade, far=False):
    """Bed by bed, with thin laminae, desert varnish running down the hard faces and dust lying on anything flat."""
    x, y, z = p.T; l = level(x, y, z) + .5 * (vn3(at(x, y, z, (.25, .25, .25))) - .5); i = np.clip(np.searchsorted(EDGE, l) - 1, 0, _n - 1); c = BED[i] * (.93 + .16 * RND[(np.floor(l / .62).astype(int) * 7 + i * 31) & 255][:, None]) * (.95 + .10 * vn3(at(x, y, l, (.05, .05, 4.))))[:, None]
    lam = smooth(.64, .8, vn3(at(x, y, l, (.03, .03, 1.5)) + 9)); c = mix(c, CREAM, .38 * lam * HARD[i]); steep = smooth(.55, .15, np.abs(n[:, 2])); run = vn3(at(x, y, z, (.85, .85, .045)) + 4) * .6 + vn3(at(x, y, z, (2.3, 2.3, .09))) * .4
    c = mix(c, VARNISH, steep * HARD[i] * smooth(.53, .80, run) * smooth(.35, .6, fbm3(at(x, y, z, (.07, .07, .05)), 3)) * .78); c = mix(c, SAND, smooth(.55, .86, n[:, 2]) * (.55 + .35 * vn3(at(x, y, z, (.3, .3, .3))))); c = mix(c, SAND * .92, smooth(3.2, .2, z - (0 if far else 1)) * .35)
    return np.clip(c * (.34 + .66 * shade)[:, None], 0, 1)

# ------------------------------------------------------------------------------------------- building
class Kit(R.Mesh):
    """Parts in metres. Colours are finished sRGB albedo; alpha is patina on copper and nothing elsewhere."""
    def put(s, mat, p, n, uv, c, t, a=0.):
        p = np.asarray(p, float); c = np.broadcast_to(np.asarray(c, float), (len(p), 3)); s.add(mat, p, n, uv, np.concatenate([c, np.broadcast_to(np.asarray(a, float).reshape(-1, 1), (len(p), 1))], 1), t)
    def write(s, name, rays=0, reach=3., floor=None, keep=.34):
        """Turns every triangle outwards, adds ray-cast shade, and saves in centimetres."""
        out = []
        for m, p, n, uv, c, t in s.parts:
            f = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]]); bad = (f * n[t].sum(1)).sum(1) < 0; t = np.where(bad[:, None], t[:, ::-1], t); out.append((m, p, n, uv, c, t))
        s.parts = out
        if rays:
            hold = [q[4] for q in s.parts]; s.parts = [(m, p * 100, n, uv, np.ones((len(p), 4)), t) for m, p, n, uv, c, t in s.parts]; R.occlusion(s, rays, reach * 100, None if floor is None else floor * 100)
            s.parts = [(m, p, n, uv, np.concatenate([c[:, :3] * (keep + (1 - keep) * np.clip((a[:, :1] - .12) / .88, 0, 1) ** 1.1), c[:, 3:]], 1), t) for (m, p, n, uv, a, t), c in zip(s.parts, hold)]
        else: s.parts = [(m, p * 100, n, uv, c, t) for m, p, n, uv, c, t in s.parts]
        s.save(name); topology.repair_file(os.path.join(topology.MESH, name + '.lod0.reach')); return s
    # ---- masonry
    def stones(s, H, paint, chamfer=.05, jitter=.018, chip=.3, seed=1, lean=0., mat='stone', pack=None):
        """pack is the block axis that points out of the wall: dust and lime then fill the joints behind the faces, so nothing shows through."""
        g = np.random.default_rng(seed); m = R.Mesh(); H = np.asarray(H, float).reshape(-1, 8, 3)
        if not len(H): return
        if pack is not None:
            Q = H.reshape(-1, 2, 2, 2, 3); mid = Q.mean((1, 2, 3), keepdims=True); d = Q - mid; k = []
            for a in range(3): e = np.take(Q, 1, a + 1).mean((1, 2)) - np.take(Q, 0, a + 1).mean((1, 2)); L = np.linalg.norm(e, axis=1, keepdims=True); k.append((e / L, (-.17 if a == pack else .03), np.array([-1., 1]).reshape([2 if b == a else 1 for b in range(3)])))
            for e, grow, sg in k: d = d + e[:, None, None, None] * grow * sg[None, ..., None]
            for face in (0, 1): # only the two faces of the wall can be seen
                F = np.take(mid + d, face, pack + 1).reshape(-1, 4, 3); e = k[pack][0] * (2 * face - 1); p = F.reshape(-1, 3); i = np.arange(len(F))[:, None] * 4; n = np.repeat(e, 4, 0); c = mix(np.broadcast_to(SAND * .50, p.shape), MAROON * .7, .3 + .5 * vn3(p * .7)); s.put(mat, p, n, p[:, [1, 2]] * .25, c, np.concatenate([i + (0, 1, 3), i + (0, 3, 2)]))
        tone = np.clip(g.normal(.5, .2, len(H)), 0, 1); R.blocks(m, H * 100, chamfer * 100, tone, lambda P: np.zeros(P.shape[:2]), g, jitter=jitter * 100, chip=chip, lean=lean)
        for _, p, n, uv, c, t in m.parts: s.put(mat, p / 100, n, uv * .5, paint(p / 100, n, c[:, 2]), t)
    # ---- timber: a to b, width along side, depth along the third axis
    def beam(s, a, b, w, d, side=UP, col=(.50, .36, .25), g=None, wb=None, mat='timber', sag=0., alpha=0.):
        a, b = np.asarray(a, float), np.asarray(b, float); L = np.linalg.norm(b - a); ax = (b - a) / L; sd = np.asarray(side, float); sd = unit(sd - ax * (sd @ ax)); th = np.cross(ax, sd); k = max(1, int(L / 1.6)) if sag else 1; g = g or np.random.default_rng(int(abs(a.sum() * 97 + b.sum() * 31)) % 9999); wb = wb or w; col = np.asarray(col) * g.uniform(.84, 1.12); off = g.random(2)
        ring = [(-1, -1), (1, -1), (1, 1), (-1, 1)]; q = []
        for i in range(k + 1):
            f = i / k; c = a + ax * L * f - UP * sag * 4 * f * (1 - f); ww = lerp(w, wb, f); q.append([c + sd * x * ww / 2 + th * y * d / 2 for x, y in ring])
        q = np.array(q); ch = min(w, d) * .13
        for e in range(4): # four faces with a bevel between them
            A, B = ring[e], ring[(e + 1) % 4]; u = unit(np.array(B, float) - A); nn = unit(sd * (A[0] + B[0]) + th * (A[1] + B[1])); off3 = (sd * u[0] + th * u[1]) * ch; W = w if A[0] != B[0] else d
            p = np.concatenate([q[:, e] + off3, q[:, (e + 1) % 4] - off3]); v = np.linspace(0, L, k + 1) / 3; uv = np.stack([np.concatenate([np.zeros(k + 1), np.full(k + 1, W / 1.5)]) + off[0] + e * .31, np.concatenate([v, v]) + off[1]], 1); t = [x for i in range(k) for x in ((i, i + 1, k + 2 + i), (i, k + 2 + i, k + 1 + i))]
            s.put(mat, p, nn, uv, col, t, alpha); nx = (e + 1) % 4; C = ring[(e + 2) % 4]; u2 = unit(np.array(C, float) - B); o2 = (sd * u2[0] + th * u2[1]) * ch; n2 = unit(nn + unit(sd * (B[0] + C[0]) + th * (B[1] + C[1]))); p = np.concatenate([q[:, nx] - off3, q[:, nx] + o2]); uv2 = uv.copy(); uv2[:, 0] = np.concatenate([np.zeros(k + 1), np.full(k + 1, ch)]) + off[0]; s.put(mat, p, n2, uv2, col * 1.16, t, alpha)
        for i, sg in ((0, -1), (k, 1)): s.put(mat, q[i], ax * sg, np.array([(0, 0), (w, 0), (w, d), (0, d)]) * .12 + off, col * .8, [(0, 1, 2), (0, 2, 3)], alpha)
    # ---- anything round that follows a line
    def tube(s, path, rad, mat, col, sides=18, a=0., cap=True, dent=0., uvk=2., wob=None, seed=3):
        P = np.asarray(path, float); n = len(P); T = unit(np.gradient(P, axis=0)); r = np.broadcast_to(np.asarray(rad, float), (n,)); u = np.cross(T[0], UP if abs(T[0][2]) < .9 else (1, 0, 0)); u = unit(u); U = [u]
        for i in range(1, n): u = u - T[i] * (u @ T[i]); u = unit(u); U.append(u)
        U = np.array(U); W = np.cross(T, U); an = np.linspace(0, 2 * np.pi, sides + 1); ca, sa = np.cos(an), np.sin(an); D = U[:, None] * ca[None, :, None] + W[:, None] * sa[None, :, None]; rr = np.repeat(r[:, None], sides + 1, 1)
        if dent: rr = rr * (1 + dent * (fbm3((P[:, None] + D * r[:, None, None]) * 1.1 + seed, 3) - .5))
        V = P[:, None] + D * rr[..., None]; L = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(P, axis=0), axis=1))]); uv = np.stack(np.broadcast_arrays(an[None] / (2 * np.pi) * max(1, round(2 * np.pi * r.mean() / uvk)), (L / uvk)[:, None]), -1)
        i = np.arange(n * (sides + 1)).reshape(n, -1); q = np.stack([i[:-1, :-1], i[:-1, 1:], i[1:, 1:], i[1:, :-1]], -1).reshape(-1, 4); dr = np.gradient(r, np.maximum(L, 1e-6)) if n > 2 and L[-1] > 0 else np.zeros(n); N = unit(D - T[:, None] * np.clip(dr, -3, 3)[:, None, None]); c = col(V.reshape(-1, 3)) if callable(col) else col; al = a(V.reshape(-1, 3), N.reshape(-1, 3)) if callable(a) else a
        s.put(mat, V.reshape(-1, 3), N.reshape(-1, 3), uv.reshape(-1, 2), c, np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]]), al)
        for e, sg in ((0, -1), (n - 1, 1)) if cap else ():
            if r[e] > 1e-3: p = np.concatenate([[P[e]], V[e, :-1]]); s.put(mat, p, T[e] * sg, p[:, :2] * .5, (np.asarray(col) if not callable(col) else col(p)) * .8, [(0, 1 + k, 1 + (k + 1) % sides) for k in range(sides)], a(p, np.broadcast_to(T[e] * sg, p.shape)) if callable(a) else a)
def bend(pts, r, step=.35):
    """A pipe's line: straight runs joined by round elbows."""
    P = [np.asarray(p, float) for p in pts]; out = [P[0]]
    for a, b, c in zip(P[:-2], P[1:-1], P[2:]):
        d0, d1 = unit(a - b), unit(c - b); k = min(r, np.linalg.norm(a - b) * .48, np.linalg.norm(c - b) * .48); s, e = b + d0 * k, b + d1 * k
        for t in np.linspace(0, 1, 9): out.append((1 - t) ** 2 * s + 2 * t * (1 - t) * b + t * t * e)
    out.append(P[-1]); fine = [out[0]]
    for a, b in zip(out[:-1], out[1:]):
        k = max(1, int(np.linalg.norm(b - a) / max(step, .9))); fine += [a + (b - a) * (i + 1) / k for i in range(k)]
    keep = [fine[0]]; [keep.append(p) for p in fine[1:] if np.linalg.norm(p - keep[-1]) > 1e-3]; return np.array(keep)
