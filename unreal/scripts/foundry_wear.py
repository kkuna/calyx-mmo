"""Second pass over the yard's masonry, made from the finished meshes. Nothing solid moves.

<Blender>/5.3/python/bin/python.exe scripts/foundry_wear.py [--from <mesh folder>] [--to <mesh folder>]        a few seconds, no Blender

Paving: slabs sink at their rims, so dust closes over them along a broken line instead of a ruled one.
Lute:   what is left of the clay the founders smeared over the brick, on the hall, the stacks and the stage, and earth blown against the stage.
Run again after foundry_build.py hall or ruins. Paving that is already worn is left alone.
"""
import math, os, sys
import numpy as np
sys.dont_write_bytecode = True; HERE = os.path.dirname(os.path.abspath(__file__)); LIVE = os.path.join(os.getcwd(), 'scripts'); sys.path[:0] = [HERE, LIVE]
import foundry_kit as K, foundry_topology as T
fbm3, vn3, smooth, mix, at = K.fbm3, K.vn3, K.smooth, K.mix, K.at
def arg(k, d): return sys.argv[sys.argv.index(k) + 1] if k in sys.argv else d
SRC = arg('--from', T.MESH); DST = arg('--to', T.MESH); f4 = lambda a: np.asarray(a, 'f4'); CLAY, STAIN, EARTH = (np.array(c) for c in ((.800, .640, .465), (.620, .415, .290), (.655, .485, .360)))
def load(n): return T.read(os.path.join(SRC, 'SM_Foundry%s.lod0.reach' % n))
def save(n, secs):
    out = []
    for m, p, nn, uv, c, t in secs: # wound outwards, as every mesh here
        f = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]]); ok = np.linalg.norm(f, axis=1) > 1e-3; t, f = t[ok], f[ok]; turn = (f * nn[t].sum(1)).sum(1) < 0; t = np.where(turn[:, None], t[:, ::-1], t); u, t = np.unique(t, return_inverse=True); out.append([m, f4(p[u]), f4(nn[u]), f4(uv[u]), f4(np.clip(c[u], 0, 1)), t.reshape(-1, 3)])
    out, _ = T.repair(out, True); T.write(os.path.join(DST, 'SM_Foundry%s.lod0.reach' % n), out); print(n, {s[0]: len(s[5]) for s in out}, 'refused', sum(T.refused(s[5]) for s in out)); return out
# ------------------------------------------------------------------------------------------- paving
def groups(p, t):
    """Which slab each point belongs to. Corners of one slab share a position, slabs never touch."""
    _, w = np.unique(np.round(p, 2), axis=0, return_inverse=True); w = w.ravel(); q = w[t]; lab = np.arange(w.max() + 1)
    while True:
        m = lab[q].min(1); new = lab.copy(); np.minimum.at(new, q.ravel(), np.repeat(m, 3)); new = new[new]
        if (new == lab).all(): return lab[w]
        lab = new
def paving():
    secs = load('Paving'); i = next(k for k, s in enumerate(secs) if s[0] == 'stone'); m, p, n, uv, c, t = secs[i]
    if c[:, 3].max() > .5: print('Paving is already worn'); return save('Paving', secs) if SRC != DST else None
    p, n, uv, c = (np.array(a, float) for a in (p, n, uv, c)); g = groups(p, t); flat = (n[t][:, :, 2] > .97).all(1); rest = t[~flat]; top = t[flat]; A = np.concatenate([p, n, uv, c], 1); rim = {}
    for s in np.unique(g[top[:, 0]]): # the outline of each slab's upper face
        q = top[g[top[:, 0]] == s]; _, w = np.unique(np.round(p[q.ravel()], 2), axis=0, return_inverse=True); w = w.reshape(-1, 3); e = np.concatenate([q[:, [0, 1]], q[:, [1, 2]], q[:, [2, 0]]]); k = np.sort(np.concatenate([w[:, [0, 1]], w[:, [1, 2]], w[:, [2, 0]]]), 1); _, inv, cnt = np.unique(k, axis=0, return_inverse=True, return_counts=True); rim[s] = p[e[cnt[inv.ravel()] == 1]][:, :, :2]
    for _ in range(3): # each face in four, three times: points about 15 cm apart
        k = np.sort(np.concatenate([top[:, [0, 1]], top[:, [1, 2]], top[:, [2, 0]]]), 1); u, inv = np.unique(k, axis=0, return_inverse=True); M = inv.reshape(3, -1).T + len(A); A = np.concatenate([A, A[u].mean(1)]); g = np.concatenate([g, g[u[:, 0]]]); a, b, d = top.T; x, y, z = M.T; top = np.concatenate([np.stack(v, 1) for v in ((a, x, z), (x, b, y), (z, y, d), (x, y, z))])
    p = A[:, :3]; r = np.random.default_rng(77); d = np.full(len(p), 1e9)
    for s, seg in rim.items():
        j = np.where(g == s)[0]; a, v = seg[:, 0], seg[:, 1] - seg[:, 0]; w = p[j, None, :2] - a; h = np.clip((w * v).sum(2) / np.maximum((v * v).sum(1), 1e-6), 0, 1); d[j] = np.linalg.norm(w - h[..., None] * v, axis=2).min(1)
    x, y = p[:, 0] / 100, p[:, 1] / 100; o = 0 * x; broad = fbm3(at(x, y, o, (.55, .55, 0)) + 3.3, 3); fine = fbm3(at(x, y, o, (3.1, 3.1, 0)) + 8.8, 3); keep = dict(zip(rim, r.random(len(rim)))); lone = np.array([keep.get(s, 1.) for s in g])
    reach = 30 * smooth(.44, .72, broad) + 20 * fine + 12 * smooth(.40, 0, lone) - 9; sink = smooth(1., .15, d / np.maximum(reach, .5)) * (reach > .5); hole = smooth(.66, .76, .55 * broad + .45 * fine); z = p[:, 2]; near = z > -6; z[near] -= (2.6 * np.maximum(sink, hole))[near]
    dust = np.clip(np.maximum(sink, hole) * .8 + .35 * smooth(.45, .7, broad), 0, 1); A[:, 8:11] = mix(A[:, 8:11], EARTH * (.90 + .2 * fine)[:, None], dust * .75); A[:, 11] = 1. # alpha 1 marks it as worn
    secs[i] = [m, p, A[:, 3:6], A[:, 6:8], A[:, 8:12], np.concatenate([rest, top])]; return save('Paving', secs)
# ------------------------------------------------------------------------------------------- clay
def box(a, k):
    """Mean over a square, ignoring holes."""
    w = np.isfinite(a).astype(float); v = np.where(w > 0, a, 0.)
    for ax in (0, 1):
        for q in range(2):
            b = [v, w][q]; s = np.cumsum(np.pad(b, [(k + 1, k) if i == ax else (0, 0) for i in (0, 1)]), ax); n = b.shape[ax]; b = np.take(s, np.arange(2 * k + 1, 2 * k + 1 + n), ax) - np.take(s, np.arange(n), ax)
            if q: w = b
            else: v = b
    return np.where(w > 1e-6, v / np.maximum(w, 1e-6), np.nan)
def far(a, k, f):
    out = a.copy()
    for ax in (0, 1):
        src = out.copy()
        for s in range(-k, k + 1): out = f(out, np.roll(src, s, ax))
    return out
def scan(secs, map_, nu, nv, want):
    """Looks at the wall from outside: how far each cell stands out and how dark it is baked. Copper is found too, so clay keeps off it."""
    res = {}; g = np.random.default_rng(4)
    for m, p, n, uv, c, t in secs:
        if m not in want: continue
        a, b, d = (p[t[:, i]].astype(float) / 100 for i in range(3)); ar = np.linalg.norm(np.cross(b - a, d - a), axis=1) / 2; lum = c[:, :3].mean(1)[t].mean(1); u, v, h = map_((a + b + d) / 3); ok = (u > -3) & (u < nu + 3) & (v > -3) & (v < nv + 3); a, b, d, ar, lum = a[ok], b[ok], d[ok], ar[ok], lum[ok]; k = np.ceil(ar / CELL ** 2 * 5).astype(int); i = np.repeat(np.arange(len(a)), k); s, q = g.random((2, len(i))); f = s + q > 1; s, q = np.where(f, 1 - s, s), np.where(f, 1 - q, q); u, v, h = map_(a[i] + (b - a)[i] * s[:, None] + (d - a)[i] * q[:, None]); u, v = np.floor(u).astype(int), np.floor(v).astype(int); ok = (u >= 0) & (u < nu) & (v >= 0) & (v < nv); H = np.full((nu, nv), -1e9); np.maximum.at(H, (u[ok], v[ok]), h[ok]); L = np.zeros((nu, nv)); w = np.zeros((nu, nv)); np.add.at(L, (u[ok], v[ok]), lum[i][ok]); np.add.at(w, (u[ok], v[ok]), 1); res[m] = H, L / np.maximum(w, 1)
    return res
CELL = .16
def clay(secs, map_, back, nu, nv, seed, share, soot=None):
    """A skin over the flat parts of a wall, where noise says it survived. back(u, v, h) is the inverse of map_."""
    S = scan(secs, map_, nu, nv, ('stone', 'copper')); H, L = S['stone']; Hc = S.get('copper', (np.full_like(H, -1e9),))[0]; seen = H > -1e8; E = far(np.where(seen, H, -1e9), 1, np.maximum); lo = far(np.where(E < -1e8, -1e9, E), 2, np.minimum); hi = far(E, 2, np.maximum); flat = (hi - lo < .17) & (E > -1e8); metal = far((Hc > E - .5).astype(float), 1, np.maximum) > 0; E = box(np.where(E > -1e8, E, np.nan), 1)
    U, V = np.meshgrid(np.arange(nu) + .5, np.arange(nv) + .5, indexing='ij'); P = back(U, V, np.nan_to_num(E)); x, y, z = (P[..., i].ravel() for i in range(3)); N = lambda s, o, k=4: fbm3(at(x, y, z, s) + o + seed, k).reshape(nu, nv)
    f = .62 * N((.17, .17, .20), 2.1) + .30 * N((.75, .75, .62), 5.7) + .08 * N((3., 3., 3.), 9.3, 2); ok = flat & ~metal & np.isfinite(E); cut = np.quantile(f[ok], 1 - share); f = (f - cut) / .05; open_ = box(np.where(ok, 1., 0.), 3); f = np.where(ok, np.minimum(f, (open_ - .62 - 1.1 * (N((2.1, 2.1, 2.1), 7.7, 3) - .42)) * 5), -1); body = smooth(0, .8, f); edge = smooth(.0, .30, f); ripple = N((1.3, 1.3, 1.3), 4.4, 3)
    h = np.nan_to_num(E) + .018 + .034 * body * (.5 + ripple) - .085 * (1 - edge); Q = back(U, V, h); idx = np.arange(nu * nv).reshape(nu, nv); live = f > 0; quad = live[:-1, :-1] & live[1:, :-1] & live[1:, 1:] & live[:-1, 1:]; a, b, c, d = idx[:-1, :-1][quad], idx[1:, :-1][quad], idx[1:, 1:][quad], idx[:-1, 1:][quad]; t = np.concatenate([np.stack([a, b, c], 1), np.stack([a, c, d], 1)]); q = Q.reshape(-1, 3); out = back(U, V, h + 1.).reshape(-1, 3) - q
    fc = np.cross(q[t[:, 1]] - q[t[:, 0]], q[t[:, 2]] - q[t[:, 0]]); t = np.where(((fc * out[t[:, 0]]).sum(1) < 0)[:, None], t[:, ::-1], t); nn = K.normals(q, t); nn = np.where(np.isfinite(nn), nn, out)
    L = box(np.where(seen, L, np.nan), 6); shade = np.clip(np.nan_to_num(L) / np.nanquantile(L, .75), .45, 1.06).ravel(); run = (vn3(at(x, y, z, (1.5, 1.5, .09)) + 2 + seed) * .6 + vn3(at(x, y, z, (4.2, 4.2, .16)) + 6) * .4); col = mix(CLAY, STAIN, smooth(.44, .76, run) * .75); col = mix(col, STAIN * .9, (1 - smooth(0, .7, f)).ravel() * .4); col = mix(col, CLAY * 1.10, smooth(.55, .75, ripple).ravel() * .35)
    if soot is not None: col = mix(col, (.20, .165, .15), soot(q) * .35)
    col = col * shade[:, None]; return q * 100, nn, np.stack([U.ravel(), V.ravel()], 1) * CELL / 4, np.concatenate([col, np.zeros((len(q), 1))], 1), t
def lute():
    global CELL
    hall = load('Hall'); parts = []
    # the front of the hall, seen along +X
    fire = lambda q: np.clip(smooth(9.5, 5.5, np.hypot(q[:, 1], (q[:, 2] - 9.4) * .62)), 0, 1)
    parts.append(clay(hall, lambda p: ((p[:, 1] + 30) / CELL, (p[:, 2] - 2.2) / CELL, np.where((p[:, 0] > 34) & (p[:, 0] < 43), -p[:, 0], -1e9)), lambda u, v, h: np.stack([-h, u * CELL - 30, v * CELL + 2.2], -1), 375, 175, 1., .27, fire))
    # the face of the stage, all round the court
    R = 29.9; w0 = math.radians(61); parts.append(clay(hall, lambda p: ((np.arctan2(p[:, 1], p[:, 0]) + w0) * R / CELL, p[:, 2] / CELL, np.where(np.hypot(p[:, 0], p[:, 1]) < 32, -np.hypot(p[:, 0], p[:, 1]), -1e9)), lambda u, v, h: np.stack([-h * np.cos(u * CELL / R - w0), -h * np.sin(u * CELL / R - w0), v * CELL], -1), int(2 * w0 * R / CELL), 10, 4., .24))
    CELL = .23; kilns = load('Kilns') # the stacks, on the side that faces the court
    for k, (cx, cy, r, top) in enumerate(((55, -15, 6.9, 43), (61, 2.5, 6.2, 39), (54.5, 18.5, 7.0, 30))):
        a0, a1 = math.radians(95), math.radians(265); ang = lambda p: np.arctan2(p[:, 1] - cy, p[:, 0] - cx) % (2 * np.pi); near = lambda p: np.hypot(p[:, 0] - cx, p[:, 1] - cy)
        parts.append(clay(kilns, lambda p: ((ang(p) - a0) * r / CELL, (p[:, 2] - 5) / CELL, np.where(near(p) < r + 2.5, near(p), -1e9)), lambda u, v, h: np.stack([cx + h * np.cos(a0 + u * CELL / r), cy + h * np.sin(a0 + u * CELL / r), v * CELL + 5], -1), int((a1 - a0) * r / CELL), int((top - 6) / CELL), 10. + k, .25, lambda q: smooth(top * .72, top, q[:, 2]) * .9))
    off = np.cumsum([0] + [len(p[0]) for p in parts]); stone = ['stone', *(np.concatenate([p[i] for p in parts]) for i in range(4)), np.concatenate([p[4] + o for p, o in zip(parts, off)])]
    # earth against the stage. It begins outside the court, which stays level
    a = np.linspace(-w0, w0, 331); s = np.linspace(0, 1, 7); A, S = np.meshgrid(a, s, indexing='ij'); x, y = np.cos(A) * R, np.sin(A) * R; n1 = fbm3(at(x.ravel(), y.ravel(), 0 * x.ravel(), (.33, .33, 0)) + 7, 4).reshape(A.shape); n2 = fbm3(at(x.ravel(), y.ravel(), 0 * x.ravel(), (1.9, 1.9, 0)) + 1, 3).reshape(A.shape); face = 29.75 + .25 * np.cos(3 * A) + 1.2 * smooth(54, 66, np.abs(np.degrees(A))); tall = .44 * smooth(.40, .68, n1) * (.7 + .6 * n2); wide = .15 + 1.05 * tall; r = np.maximum(face + .30 - (wide + .30) * (1 - S), 29.02); z = -.02 + tall * S ** 1.5 * (.85 + .3 * n2); q = np.stack([np.cos(A) * r, np.sin(A) * r, z], -1).reshape(-1, 3)
    i = np.arange(len(q)).reshape(A.shape); i0, i1, i2, i3 = i[:-1, :-1].ravel(), i[1:, :-1].ravel(), i[1:, 1:].ravel(), i[:-1, 1:].ravel(); t = np.concatenate([np.stack([i0, i1, i2], 1), np.stack([i0, i2, i3], 1)]); t = t[q[t][:, :, 2].max(1) > .004]; nn = K.normals(q, t); nn[~np.isfinite(nn).all(1)] = (0, 0, 1); nn *= np.sign(nn[:, 2:] + 1e-9); col = EARTH * (.84 + .28 * n2.reshape(-1, 1)) * (1 - .22 * smooth(.6, 1, S.reshape(-1, 1)))
    ground = ['ground', q * 100, nn, q[:, :2] / 3, np.concatenate([col, 0 * col[:, :1]], 1), t]; return save('Lute', [stone, ground])
if __name__ == '__main__': paving(); lute(); print('FOUNDRY WEAR DONE')
