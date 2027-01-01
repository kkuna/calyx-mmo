"""Builds the Seeker's shoulder cape, belt tails, brooch and quiver trim as one follower mesh on Manny's bones.

blender -b --factory-startup --python scripts/outfit_build.py -- [body] [sheets] [mesh]
  body     copies the fitted Seeker out of the earlier trial into assets/outfit/source/body.npz (needed once)
  sheets   paints the woven patterns and the trim swatches
  mesh     fits, weights, checks and exports SKM_SeekerDrape.fbx
Cut and pattern come from apps/client/src/entities/seeker/cloth.ts. Its garments hang beside a lowered arm, so the cape is cut on the
Seeker with her arm lowered and then carried back to Manny's bind pose through the same weights that will move it in play.
"""
import sys; from pathlib import Path; sys.path.insert(0, str(Path(__file__).parent))
from seeker_common import *
from seeker_mantle import octaves, ramp
from seeker_body import write, blur
import outfit_cloth as cloth
from outfit_cloth import smooth, mix, SCALE, WIDE, TALL
from mathutils.bvhtree import BVHTree
from mathutils.kdtree import KDTree
ART = ROOT / 'assets/outfit'; SOURCE, OUT, QA = ART / 'source', ART / 'import', ART / 'qa'
TRIAL = ROOT / 'assets/seeker/work'
if not (TRIAL / 'fitted.blend').is_file():
    TRIAL = ROOT.parent / 'experiments/UnrealHunt/assets/seeker/work'
NAMES = [b['name'] for b in REF]; J = {n: i for i, n in enumerate(NAMES)}
RELAXED = [('upperarm_l', (0, 1, 0), 25.), ('upperarm_r', (0, 1, 0), -25.)]  # turns about world axes, in degrees
TRIM = dict(enamel=(0, 0), brass=(1, 0), bone=(2, 0), steel=(3, 0), glow=(0, 1), cord=(1, 1), leather=(2, 1), lens=(3, 1))

def load_body():
    d = np.load(SOURCE / 'body.npz'); W = np.zeros((len(d['P']), len(NAMES)), np.float32); np.put_along_axis(W, d['J'].astype(int), d['W'] / 255., 1); return d['P'].astype(float), d['F'], W / W.sum(1, keepdims=True), d['UV'], d['S']
def save_body():
    bpy.ops.wm.open_mainfile(filepath=str(TRIAL / 'fitted.blend')); o = bpy.data.objects['SKM_Seeker']; me = o.data; g = {x.index: J[x.name] for x in o.vertex_groups}; n = len(me.vertices); Ji, Wi = np.zeros((n, 4), np.uint8), np.zeros((n, 4), np.uint8)
    for v in me.vertices:
        seen = sorted(((x.weight, g[x.group]) for x in v.groups), reverse=True)[:4]; pad = [b for b in range(5) if b not in [q for _, q in seen]]
        for k in range(4): Wi[v.index, k], Ji[v.index, k] = (round(seen[k][0] * 255), seen[k][1]) if k < len(seen) else (0, pad.pop())
    F = np.array([p.vertices[:] for p in me.polygons], np.int32); uv = np.empty(len(me.loops) * 2, np.float32); me.uv_layers[0].data.foreach_get('uv', uv); SOURCE.mkdir(parents=True, exist_ok=True)
    np.savez_compressed(SOURCE / 'body.npz', P=points(me), F=F, J=Ji, W=Wi, UV=uv.reshape(-1, 3, 2).astype(np.float16), S=np.array([p.material_index for p in me.polygons], np.uint8)); print('body', n, 'vertices')

# ---------------------------------------------------------------- posing
def pose(turns):
    """Bind-to-posed matrices for every bone."""
    R = {n: np.array(frame(BONE[n])) for n in NAMES}; M = {n: R[n].copy() for n in NAMES}
    under = {n: [m for m in NAMES if n in chain(m)] for n in {t[0] for t in turns}}
    for n, axis, deg in turns:
        h = M[n][:3, 3].copy(); T = np.array(Matrix.Translation(h) @ Matrix.Rotation(np.radians(deg), 4, axis) @ Matrix.Translation(-h))
        for m in under[n]: M[m] = T @ M[m]
    return np.stack([M[n] @ np.linalg.inv(R[n]) for n in NAMES])
def chain(n):
    out = [n]
    while BONE[n]['parent'] >= 0: n = REF[BONE[n]['parent']]['name']; out.append(n)
    return out
def skin(P, W, M, back=False):
    T = np.einsum('vb,bij->vij', W, M); T = np.linalg.inv(T) if back else T; return np.einsum('vij,vj->vi', T[:, :3, :3], P) + T[:, :3, 3]
tree_of = lambda P, F: BVHTree.FromPolygons(P.tolist(), F.tolist())
def four(W): W = W.copy(); np.put_along_axis(W, np.argsort(-W, 1)[:, 4:], 0, 1); W[W < .01] = 0; return W / W.sum(1, keepdims=True)

def spline(keys, t):
    """Catmull-Rom through rows of [t, ...values]."""
    K = np.array(keys, float); t = np.asarray(t, float); i = np.clip(np.searchsorted(K[:, 0], t, 'right') - 1, 0, len(K) - 2); g = lambda k: K[np.clip(k, 0, len(K) - 1)]; a, b = g(i), g(i + 1); h = (b[..., :1] - a[..., :1]); s = (t[..., None] - a[..., :1]) / h; m0 = (b - g(i - 1)) / np.maximum(b[..., :1] - g(i - 1)[..., :1], 1e-6) * h; m1 = (g(i + 2) - a) / np.maximum(g(i + 2)[..., :1] - a[..., :1], 1e-6) * h
    return ((2 * s ** 3 - 3 * s ** 2 + 1) * a + (s ** 3 - 2 * s ** 2 + s) * m0 + (-2 * s ** 3 + 3 * s ** 2) * b + (s ** 3 - s ** 2) * m1)[..., 1:]
def hem(corners, u): return np.interp(u, [c[0] for c in corners], [c[1] for c in corners])
def relax(G, n, keep=1):
    for _ in range(n): Q = np.pad(G, ((1, 1), (1, 1), (0, 0)), 'reflect', reflect_type='odd'); S = G * .4 + (Q[:-2, 1:-1] + Q[2:, 1:-1] + Q[1:-1, :-2] + Q[1:-1, 2:]) * .15; S[:keep] = G[:keep]; G = S
    return G
def normals(G, out):
    n = np.cross(np.gradient(G, axis=1), np.gradient(G, axis=0)); n /= np.maximum(np.linalg.norm(n, axis=2, keepdims=True), 1e-9); return n if (n * out).sum() > 0 else -n

# ---------------------------------------------------------------- mesh pieces
class Piece:
    """Vertices in bind pose, faces, loop UVs and weights. uv1 is (sway, phase) for the wind and the swing."""
    def __init__(s): s.V, s.W, s.F, s.U, s.K, s.M = [], [], [], [], [], []; s.n = 0
    def add(s, V, W, F, U, K, mat): s.V.append(V); s.W.append(W); s.F += [[i + s.n for i in f] for f in F]; s.U += U; s.K += [[tuple(K[i]) for i in f] for f in F]; s.M += [mat] * len(F); s.n += len(V)
WEAVE, METAL = 0, 1

def sheet(piece, G, N, W, uv, K, thick, mat=WEAVE):
    """Closed cloth from a grid: an outer face, a lining and a turned hem."""
    r, c = G.shape[:2]; top, bot = G + N * thick / 2, G - N * thick / 2; V = np.vstack([top.reshape(-1, 3), bot.reshape(-1, 3)]); k = r * c; at = lambda i, j: i * c + j; F = []
    facing = np.cross(G[r // 2, c // 2 + 1] - G[r // 2, c // 2], G[r // 2 + 1, c // 2] - G[r // 2, c // 2]) @ N[r // 2, c // 2] > 0
    for i in range(r - 1):
        for j in range(c - 1): q = (at(i, j), at(i, j + 1), at(i + 1, j + 1), at(i + 1, j)); F += [q if facing else q[::-1], tuple(k + x for x in (q[::-1] if facing else q))]
    loop = [at(0, j) for j in range(c)] + [at(i, c - 1) for i in range(1, r)] + [at(r - 1, j) for j in range(c - 2, -1, -1)] + [at(i, 0) for i in range(r - 2, 0, -1)]
    for a, b in zip(loop, loop[1:] + loop[:1]): q = (b, a, k + a, k + b); F.append(q if facing else q[::-1])
    flat = np.vstack([uv.reshape(-1, 2)] * 2); piece.add(V, np.vstack([W.reshape(k, -1)] * 2), F, [[tuple(flat[i]) for i in f] for f in F], np.vstack([K.reshape(-1, 2)] * 2), mat)

def chart(style, G, emblem=None):
    """Flattens a garment: metres across from the middle column and metres down from its pinned edge. Gives the texture's outline too."""
    c = G.shape[1] // 2; T = np.gradient(G, axis=0); T = (T[:, 1:] + T[:, :-1]) / 2; T /= np.linalg.norm(T, axis=2, keepdims=True); D = np.diff(G, axis=1); D = D - T * (D * T).sum(2, keepdims=True)  # a slashed hem slopes, its cloth does not widen
    x = np.cumsum(np.pad(np.linalg.norm(D, axis=2), ((0, 0), (1, 0))), 1); x = (x - x[:, c:c + 1]) / 100; y = np.cumsum(np.pad(np.linalg.norm(np.diff(G, axis=0), axis=2), ((1, 0), (0, 0))), 0) / 100
    edge = [(x[i, 0], y[i, 0], True) for i in range(len(x) - 1)] + [(x[-1, j], y[-1, j], True) for j in range(x.shape[1] - 1)] + [(x[i, -1], y[i, -1], True) for i in range(len(x) - 1, 0, -1)] + [(x[0, j], y[0, j], False) for j in range(x.shape[1] - 1, -1, -1)]
    minX = x.min() - .004; h = y.max() + .004; d = dict(style=style, minX=float(minX), height=float(h), w=int(np.ceil((x.max() + .004 - minX) * SCALE)), h=int(np.ceil(h * SCALE)), outline=[(float(a), float(b), t) for a, b, t in edge], emblem=emblem and (float(np.interp(emblem[0], np.linspace(0, 1, x.shape[1]), x[np.abs(y[:, c] - emblem[1]).argmin()])), *emblem[1:]))
    return d, np.dstack([x, y])
def place(charts):
    """Packs the charts left to right, and a second shelf under the short ones."""
    x = 4; shelf = []
    for c in sorted([c for c in charts if c['style'] != 'strap'], key=lambda c: -c['h']): c['x'], c['y'] = x, 4; x += c['w'] + 10; shelf.append(c)
    low = [c for c in charts if c['style'] == 'strap']; under = min((c for c in shelf if c['w'] > 100), key=lambda c: c['h']); x0 = under['x']
    for c in low: c['x'], c['y'] = x0, under['h'] + 16; x0 += c['w'] + 10
    for c in charts: assert c['x'] + c['w'] <= WIDE and c['y'] + c['h'] <= TALL, (c['style'], c['x'], c['y'], c['w'], c['h'])
def to_uv(c, flat): return np.dstack([(c['x'] + (flat[..., 0] - c['minX']) * SCALE) / WIDE, 1 - (c['y'] + flat[..., 1] * SCALE) / TALL])

# ---------------------------------------------------------------- the cape
# Pinned line and fall of the original shoulder drape, front to back over the left shoulder, in its own metres.
PINS = [(0, -.112, 1.452, -.098), (.25, -.13, 1.472, -.035), (.5, -.122, 1.474, .035), (.75, -.092, 1.468, .088), (1, -.04, 1.456, .112)]
FALL = [(0, -.222, 1.225, -.14), (.25, -.292, 1.15, -.05), (.5, -.292, 1.09, .075), (.75, -.218, 1.055, .165), (1, -.105, 1.095, .172)]
CUT = [(0, .66), (.13, .8), (.17, .72), (.34, .94), (.38, .84), (.5, .9), (.63, 1), (.68, .86), (.84, .98), (.9, .8), (1, .7)]
here = lambda p: np.stack([-p[..., 0], p[..., 2], p[..., 1]], -1) * 100  # old rig to scene space
LIFT = 1.6  # Manny's shoulders sit this much higher

def cape(body, piece, charts):
    P, F, W = body; down = pose(RELAXED); D = skin(P, W, down); tree = tree_of(D, F); kd = KDTree(len(D)); [kd.insert(p, i) for i, p in enumerate(D)]; kd.balance()
    nu, nv = 46, 26; u, v = np.meshgrid(np.linspace(0, 1, nu + 1), np.linspace(0, 1, nv + 1)); cv = v; a, b = here(spline(PINS, u)), here(spline(FALL, u)); a[..., 2] += LIFT; b[..., 2] += LIFT - 2; b[..., 0] += 2.5 * np.sin(np.pi * u)
    out, fall = np.sin(np.minimum(1, cv * 1.12) * np.pi / 2), cv ** 1.45; G = np.dstack([mix(a[..., 0], b[..., 0], out), mix(a[..., 1], b[..., 1], out), mix(a[..., 2], b[..., 2], fall) + 2.7 * np.sin(np.pi * u) * np.exp(-((cv - .26) / .2) ** 2) * smooth(0, .1, cv)])
    # Lay it on her: nothing may sit closer than `gap` to the clothes beneath, measured outward from the line of neck, shoulder and arm.
    sh, el = (down[J['upperarm_l']] @ np.append(at(n), 1))[:3] if (n := 'upperarm_l') else None, (down[J['lowerarm_l']] @ np.append(at('lowerarm_l'), 1))[:3]
    line = np.array([(3, 1.5, 138), (10, 2, 141), sh - (0, 0, 2), el, el + (el - sh)]); gap = .45 + 2.7 * smooth(.3, .9, cv)
    def clear(G, hug):
        for i in range(nv + 1):
            for j in range(nu + 1):
                p = G[i, j]; q = min((line[k] + (line[k + 1] - line[k]) * np.clip((p - line[k]) @ (line[k + 1] - line[k]) / ((line[k + 1] - line[k]) @ (line[k + 1] - line[k])), 0, 1) for k in range(4)), key=lambda q: np.linalg.norm(p - q)); d = (p - q) / max(np.linalg.norm(p - q), 1e-6); h = tree.ray_cast(Vector(q + d * 45), Vector(-d), 45)[0]
                if h is None: continue
                r = (np.array(h) - q) @ d + gap[i, j]; s = (p - q) @ d
                if s < r or i <= hug: G[i, j] = q + d * (r if i <= hug else max(r, s))
        return G
    for _ in range(5): G = relax(clear(G, 1), 3, 0)
    G = clear(G, 1)
    # Only now slash the hem, so the smoothing above cannot round its corners off.
    cv = v * hem(CUT, u); G = np.stack([np.stack([np.interp(cv[:, j], v[:, j], G[:, j, k]) for j in range(nu + 1)], 1) for k in range(3)], 2); N = normals(G, G - line[2]); flat = chart('mantle', G)[1]
    # Pleats open toward the hem and lean slightly across the fall.
    w = 15 * 2 * np.pi; G = G + N * (1.35 * smooth(.04, .32, flat[..., 1]) * (.5 + .5 * np.sin(flat[..., 0] * w + flat[..., 1] * w * .16)))[..., None]; N = normals(G, G - line[2])
    c, flat = chart('mantle', G, (.74, .245, .06)); charts.append(c)
    # On her shoulder it follows what it lies on. Further down it goes with the arm, and its back edge stays with the ribs.
    ride = np.zeros((*u.shape, len(NAMES))); keep = [J[n] for n in NAMES if n.startswith(('spine', 'clavicle_l', 'upperarm_l', 'upperarm_twist'))]
    for i in range(nv + 1):
        for j in range(nu + 1):
            for _, k, d in kd.find_n(Vector(G[i, j]), 8): ride[i, j, keep] += W[k, keep] / (d + .5)
    ride[..., J['spine_05']] += 1e-6; ride /= ride.sum(2, keepdims=True); arm = .9 * smooth(.1, .46, cv) * smooth(1.02, .7, u) * smooth(-.3, .16, u); hang = np.zeros_like(ride); hang[..., J['upperarm_l']] = arm; hang[..., J['clavicle_l']] = (1 - arm) * .45; hang[..., J['spine_05']] = (1 - arm) * .55
    t = smooth(.08, .4, cv)[..., None]; Wc = ride * (1 - t) + hang * t
    for _ in range(4): Q = np.pad(Wc, ((1, 1), (1, 1), (0, 0)), 'edge'); Wc = Wc * .4 + (Q[:-2, 1:-1] + Q[2:, 1:-1] + Q[1:-1, :-2] + Q[1:-1, 2:]) * .15
    Wc = four(Wc.reshape(-1, len(NAMES))).reshape(Wc.shape); T = .36; k = np.dstack([.42 * smooth(.35, 1, cv) ** 1.5 * smooth(1.05, .6, u) + 0, u * 1.3]); tmp = Piece(); sheet(tmp, G, N, Wc, np.zeros((*u.shape, 2)), k, T); V, Wv = tmp.V[0], tmp.W[0]
    return dict(piece=tmp, flat=flat, chart=c, V=V, bind=skin(V, Wv, down, True), W=Wv, grid=G, normal=N, weights=Wc, cv=cv, down=down)

# ---------------------------------------------------------------- belt tails
# style, scene angles (0 her left, 90 straight back), top, length, widening, columns, rows, hem corners, emblem, pleat, leg and its share
TAILS = [('longTail', 56, 92, 117.4, 71, 4.0, 12, 36, [(0, .84), (.2, .9), (.3, .87), (.6, 1), (.7, .93), (1, .8)], (.5, .6, .038), .4, 'thigh_l', .65),
         ('shortTail', 101, 137, 117.4, 56, 3.0, 12, 28, [(0, .8), (.4, 1), (.5, .94), (.8, .98), (1, .84)], None, .4, 'thigh_r', .7),
         ('sash', 149, 163, 117.8, 60, 2.0, 4, 28, [(0, 1), (.5, .93), (1, 1)], None, .15, 'thigh_r', .7),
         ('ribbon', -50, -38, 117.8, 50, 1.4, 4, 24, [(0, .94), (1, 1)], None, .1, 'thigh_l', .92)]
def tail(body, spec, piece, charts):
    style, a0, a1, top, length, widen, nu, nv, cut, emblem, pleat, thigh, leg = spec; P, F, W = body; tree = tree_of(P, F); kd = KDTree(len(P)); [kd.insert(p, i) for i, p in enumerate(P)]; kd.balance(); u, v = np.meshgrid(np.linspace(0, 1, nu + 1), np.linspace(0, 1, nv + 1)); drop = v * hem(cut, u) * length; ang = np.radians(mix(a0, a1, u)); mid = np.radians((a0 + a1) / 2); o = np.array([0, 1.])
    def reach(z, a): h = tree.ray_cast(Vector((np.cos(a) * 32, o[1] + np.sin(a) * 32, z)), Vector((-np.cos(a), -np.sin(a), 0)), 32)[0]; return 0 if h is None else np.hypot(h.x, h.y - o[1])
    # It hangs from the widest thing above it and never folds back in under the coat.
    zs = np.arange(top, top - length - 1, -1.); R = np.array([[reach(z, a) for a in np.linspace(np.radians(a0), np.radians(a1), nu + 1)] for z in zs]); R = np.maximum.accumulate(R, 0); R = np.maximum(R, R.mean(1, keepdims=True) - .3)
    for _ in range(3): R[1:-1] = np.maximum(R[1:-1], (R[:-2] + R[2:]) / 2); Q = np.pad(R, ((0, 0), (1, 1)), 'edge'); R = R * .5 + (Q[:, :-2] + Q[:, 2:]) * .25
    r = np.stack([np.interp(drop[:, j], top - zs, R[:, j]) for j in range(nu + 1)], 1) + .7 + 2.4 * (drop / length) ** 1.2; base = np.array([np.cos(mid), np.sin(mid)]); side = np.array([-base[1], base[0]]); G = np.dstack([np.cos(ang) * r, o[1] + np.sin(ang) * r, top - drop]); s = (u - .5) * widen * (drop / length); G[..., 0] += side[0] * s; G[..., 1] += side[1] * s
    face = np.array([*base, 0]); N = normals(G, face); flat = chart(style, G)[1]; G = G + N * (pleat * smooth(.02, .25, flat[..., 1]) * np.sin(flat[..., 0] * 40 * np.pi + 1))[..., None]; N = normals(G, face); c, flat = chart(style, G, emblem); charts.append(c)

    # Over the coat it moves as the coat does. Free of it, the nearer leg pushes it along.
    ride = np.zeros((*u.shape, len(NAMES))); keep = [J[n] for n in NAMES if n.startswith(('pelvis', 'spine', 'thigh_l', 'thigh_r'))]; hang = np.zeros_like(ride); hang[..., J['pelvis']], hang[..., J[thigh]] = 1 - leg, leg
    for i in range(nv + 1):
        for j in range(nu + 1):
            for _, k_, d in kd.find_n(Vector(G[i, j]), 6): ride[i, j, keep] += W[k_, keep] / (d + .5)
    ride[..., J['pelvis']] += 1e-6; ride /= ride.sum(2, keepdims=True); t = smooth(14, 32, drop)[..., None]; Wt = ride * (1 - t) + hang * t
    for _ in range(6): Q = np.pad(Wt, ((1, 1), (1, 1), (0, 0)), 'edge'); Wt = Wt * .4 + (Q[:-2, 1:-1] + Q[2:, 1:-1] + Q[1:-1, :-2] + Q[1:-1, 2:]) * .15
    Wt = four(Wt.reshape(-1, len(NAMES))).reshape(Wt.shape)
    k = np.dstack([(.12 if a0 < 0 else 1) * np.clip((drop - 20) / (length - 20), 0, 1) ** 1.4,  # the ribbon hangs in front, where trailing would drive it into the thigh
        np.full_like(u, len(charts) * .37) + drop / 90]); tmp = Piece(); sheet(tmp, G, N, Wt, np.zeros((*u.shape, 2)), k, .32); return dict(piece=tmp, flat=flat, chart=c, V=tmp.V[0], bind=tmp.V[0], W=tmp.W[0], grid=G, normal=N, weights=Wt)

# ---------------------------------------------------------------- hard parts
def cell(name, u, v): cx, cy = TRIM[name]; p = .03; return ((cx + p + (1 - 2 * p) * min(max(u, 0), 1)) / 4, (cy + p + (1 - 2 * p) * min(max(v, 0), 1)) / 2)
class Hard:
    """Small metal, bone and enamel pieces in a local frame, all rigid to one set of weights."""
    def __init__(s, piece, frame_, weights): s.p, s.M, s.w = piece, np.array(frame_, float), weights
    def add(s, V, F, U, name):
        V = np.array(V, float) @ s.M[:3, :3].T + s.M[:3, 3]; c = V.mean(0); W = np.zeros((len(V), len(NAMES)))
        for n, x in s.w.items(): W[:, J[n]] = x
        s.p.add(V, W, F, [[cell(name, *U[i]) for i in f] for f in F], np.zeros((len(V), 2)), METAL)
    def turned(s, profile, name, sides=20, at_=(0, 0, 0), squash=1., start=0.):
        """Lathed about local X. profile rows are (out, radius)."""
        n = len(profile); V = [(at_[0] + o, at_[1] + np.cos(a) * r * squash, at_[2] + np.sin(a) * r) for o, r in profile for a in start + np.arange(sides) * 2 * np.pi / sides]; U = [(k / sides * 2 if k / sides < .5 else 2 - k / sides * 2, i / (n - 1)) for i in range(n) for k in range(sides)]
        F = [(i * sides + k, i * sides + (k + 1) % sides, (i + 1) * sides + (k + 1) % sides, (i + 1) * sides + k) for i in range(n - 1) for k in range(sides)] + [tuple((n - 1) * sides + k for k in range(sides))]; s.add(V, F, U, name)
    def tube(s, path, r, name, sides=7, closed=False):
        P = np.array(path, float); n = len(P); T = np.roll(P, -1, 0) - np.roll(P, 1, 0) if closed else np.gradient(P, axis=0); T /= np.linalg.norm(T, axis=1, keepdims=True); A = np.cross(T, (.9, .1, .2)); A /= np.linalg.norm(A, axis=1, keepdims=True); B = np.cross(T, A); V = [P[i] + (A[i] * np.cos(t) + B[i] * np.sin(t)) * r for i in range(n) for t in np.arange(sides) * 2 * np.pi / sides]; U = [(i / max(n - 1, 1), .25 + .5 * abs(k / sides * 2 - 1)) for i in range(n) for k in range(sides)]
        F = [(i * sides + k, i * sides + (k + 1) % sides, (i + 1) % n * sides + (k + 1) % sides, (i + 1) % n * sides + k) for i in range(n if closed else n - 1) for k in range(sides)]
        if not closed: F += [tuple(range(sides))[::-1], tuple((n - 1) * sides + k for k in range(sides))]
        s.add(V, F, U, name)
    def plate(s, grid, thick, name):
        G = np.array(grid, float); r, c = G.shape[:2]; N = normals(G, np.broadcast_to((1., 0, 0), G.shape)); I, K = np.mgrid[0:r, 0:c]; e = np.minimum(np.minimum(I, r - 1 - I), np.minimum(K, c - 1 - K)); V = np.vstack([(G + N * thick * np.where(e == 0, .35, 1.)[..., None]).reshape(-1, 3), (G - N * .1).reshape(-1, 3)]); k = r * c; U = [(j / (c - 1), i / (r - 1)) for i in range(r) for j in range(c)] * 2
        F = [(i * c + j, i * c + j + 1, (i + 1) * c + j + 1, (i + 1) * c + j) for i in range(r - 1) for j in range(c - 1)]; loop = list(range(c)) + [i * c + c - 1 for i in range(1, r)] + [(r - 1) * c + j for j in range(c - 2, -1, -1)] + [i * c for i in range(r - 2, 0, -1)]; F += [(b, a, k + a, k + b) for a, b in zip(loop, loop[1:] + loop[:1])]; s.add(V, F, U, name)

def quiver(piece, charts):
    """Teal enamel case, brass rails, signal boss and stitched strips over the back of SM_Quiver, rigid to the bone that carries it."""
    Z = np.array((-.45, 0, .9)); Z /= np.linalg.norm(Z); X = np.array((0, -1., 0)); Y = np.cross(Z, X); M = np.eye(4); M[:3, 0], M[:3, 1], M[:3, 2], M[:3, 3] = X, Y, Z, (-7, -15, 112); M[1] *= -1  # CalyxCharacter.cpp's placement, in scene space
    h = Hard(piece, M, {'spine_03': 1.}); radius = lambda z: np.interp(z, [-24, -23, 0, 20, 22], [3.5, 4.8, 5.6, 6.2, 6.0]); on = lambda a, z, off: (np.cos(a) * (radius(z) + off), np.sin(a) * (radius(z) * .8 + off), z)
    lo, hi, half = -15.2, 13.2, np.radians(66); h.plate([[on(a, z, .18) for a in np.linspace(-half, half, 15)] for z in np.linspace(lo, hi, 10)], .3, 'enamel')
    for a in (-half, half): h.tube([on(a, z, .32) for z in np.linspace(lo - .3, hi + .3, 10)], .34, 'brass')
    for z in (lo, hi): h.tube([on(a, z, .32) for a in np.linspace(-half, half, 13)], .36, 'brass')
    boss = -7.4
    for z in (boss - 4.3, boss + 4.3): h.tube([on(a, z, .42) for a in np.linspace(-half, half, 13)], .24, 'brass')
    x = radius(boss) + .2; h.turned([(0, 3.5), (.55, 3.5), (.8, 3.2), (.62, 2.75), (.5, 2.5)], 'brass', 24, (x, 0, boss)); h.turned([(.3, 2.55), (.75, 2.35), (.95, 1.9), (.95, 1.75)], 'steel', 24, (x, 0, boss)); h.turned([(.6, 1.8), (1.15, 1.45), (1.35, .8), (1.4, .1)], 'glow', 20, (x, 0, boss)); h.turned([(1.0, 1.25), (1.5, .75), (1.62, .1)], 'lens', 4, (x, 0, boss), .62)
    for k in range(8): t = k * np.pi / 4 + .39; h.turned([(.5, .36), (.9, .3), (1.0, .08)], 'steel' if k % 2 else 'bone', 6, (x, np.cos(t) * 2.98, boss + np.sin(t) * 2.98))
    for z in (3.2, 8.2): h.turned([(.3, .95), (.62, .7), (.7, .1)], 'bone', 4, (radius(z) + .1, 0, z), .55)
    # Two long strips of the wearer's own cloth, stitched down either side.
    for sgn in (-1, 1):
        for z0, z1 in ((boss + 5.1, hi - .9), (lo + .8, boss - 4.9)):
            zs = np.linspace(z0, z1, 9 if z1 - z0 > 8 else 3); G = np.array([[on(sgn * a, z, .52) for a in np.radians((21, 29, 37, 45))[::sgn]] for z in zs[::-1]]); G = G @ M[:3, :3].T + M[:3, 3]; N = normals(G, np.broadcast_to(M[:3, 0], G.shape)); c, flat = chart('strap', G); c['key'] = f'strap{z0:.0f}{sgn}'; charts.append(c); W = np.zeros((*G.shape[:2], len(NAMES))); W[..., J['spine_03']] = 1; tmp = Piece(); sheet(tmp, G, N, W, np.zeros((*G.shape[:2], 2)), np.zeros((*G.shape[:2], 2)), .14); yield dict(piece=tmp, flat=flat, chart=c, V=tmp.V[0], bind=tmp.V[0], W=tmp.W[0])

def brooch(piece, cp):
    """Machine lens in a carved bone ring, where the cape is pinned at her left collarbone."""
    G, N, W = cp['grid'], cp['normal'], cp['weights']; i, j = 3, 3; p, n = G[i, j], N[i, j]; up = np.array((0, 0, 1.)) - n * n[2]; up /= np.linalg.norm(up); M = np.eye(4); M[:3, 0], M[:3, 1], M[:3, 2], M[:3, 3] = n, np.cross(up, n), up, p + n * .25; w = {NAMES[k]: float(W[i, j, k]) for k in np.nonzero(W[i, j])[0]}
    h = Hard(piece, M, w); h.turned([(-.3, 2.5), (.35, 2.6), (.75, 2.35), (.8, 1.75), (.5, 1.45)], 'bone', 10); h.turned([(.3, 1.5), (.7, 1.35), (.8, 1.1)], 'brass', 16); h.turned([(.5, 1.1), (.95, .8), (1.08, .1)], 'glow', 14)
    for k in range(5): t = k * 2 * np.pi / 5 + .3; h.turned([(.6, .3), (.95, .24), (1.02, .05)], 'brass', 6, (0, np.cos(t) * 2.05, np.sin(t) * 2.05))
    return slice(len(piece.V) - 8, None)
def keepers(piece, tails):
    """Brass loops that hold each tail to the belt."""
    for t in tails:
        G, N = t['grid'], t['normal']; wide = G.shape[1] - 1
        for j in ((2, wide - 2) if wide > 6 else (wide // 2,)): p, n = G[1, j], N[1, j]; n = n * (1, 1, 0); n /= np.linalg.norm(n); M = np.eye(4); M[:3, 0], M[:3, 1], M[:3, 2], M[:3, 3] = n, np.cross((0, 0, 1), n), (0, 0, 1), p + n * .2; w = t['weights'][1, j]; h = Hard(piece, M, {NAMES[k]: float(w[k]) for k in np.nonzero(w)[0]}); h.turned([(0, .95), (.35, .9), (.45, .6)], 'brass', 4, start=np.pi / 4); h.turned([(.35, .42), (.6, .32), (.68, .05)], 'enamel', 8)

def trim_sheet():
    """Eight small swatches: enamel worn to brass, brass, bone, steel, glowing lens, cord, leather, bright core. T_Trim_GRM is R glow, G roughness, B metal."""
    N = 1024; rng = np.random.default_rng(11); C, O = np.zeros((N, N, 3)), np.zeros((N, N, 3)); col = lambda a, b, t: np.array(a) * (1 - t[..., None]) + np.array(b) * t[..., None]; q = N // 4
    for name, (cx, cy) in TRIM.items():
        hgt = N // 2; v, u = np.mgrid[0:hgt, 0:q]; u, v = u / q, v / hgt; edge = np.minimum(np.minimum(u, 1 - u) * q, np.minimum(v, 1 - v) * hgt) - 8; big, fine = octaves(rng, hgt, q, (6, 3)), octaves(rng, hgt, q, (48, 24), 3); glow = np.zeros_like(u); m = np.zeros_like(u)
        if name == 'enamel': wear = np.clip(ramp(13, 1, edge + (fine - .5) * 22) + ramp(.66, .74, big) * ramp(.5, .7, fine), 0, 1); c = col((.016, .135, .145), (.03, .215, .215), big); c = c * (1 - wear[..., None]) + np.array((.42, .27, .12)) * wear[..., None]; m = wear; r = .3 + .22 * fine + .1 * wear
        elif name == 'brass': tarn = ramp(.48, .7, big) * ramp(.3, .6, fine); c = col((.45, .27, .09), (.62, .40, .16), fine); c = c * (1 - .65 * tarn[..., None]) + np.array((.10, .2, .16)) * .65 * tarn[..., None]; m = 1 - .7 * tarn; r = .3 + .2 * fine + .3 * tarn
        elif name == 'bone': c = col((.46, .37, .25), (.68, .58, .42), fine * .6 + big * .4); r = .5 + .15 * fine
        elif name == 'steel': c = col((.06, .07, .075), (.16, .175, .18), fine); m = np.ones_like(u) * .85; r = .38 + .2 * big
        elif name == 'glow': c = col((.02, .5, .48), (.05, .8, .74), v); glow += .32 + .2 * v; r = .2 + .05 * fine
        elif name == 'lens': c = col((.55, .95, .9), (.75, 1., .96), fine); glow += 1.; r = np.full_like(u, .2)
        elif name == 'cord': tw = np.sin((u * 6 + v * 40) * 2 * np.pi) * .5 + .5; c = col((.20, .12, .04), (.42, .25, .08), tw); r = .8 + .1 * fine
        else: c = col((.10, .052, .03), (.2, .11, .065), fine); r = .6 + .2 * fine
        s = np.s_[cy * hgt:(cy + 1) * hgt, cx * q:(cx + 1) * q]; C[s] = c; O[s] = np.dstack([glow, r, m])
    C = np.where(C < .0031308, C * 12.92, 1.055 * np.maximum(C, 0) ** (1 / 2.4) - .055); one = np.ones((N, N, 1)); write(OUT / 'T_DrapeTrim_Color.png', np.dstack([C, one])); write(OUT / 'T_DrapeTrim_GRM.png', np.dstack([O, one]))
def write4(path, a):
    """Blender's own writer multiplies colour by alpha, so four-channel masks are saved unassociated."""
    h, w = a.shape[:2]; i = bpy.data.images.new('o', w, h, alpha=True); i.alpha_mode = 'CHANNEL_PACKED'; i.colorspace_settings.name = 'Non-Color'; i.pixels.foreach_set(np.clip(a, 0, 1).astype(np.float32).ravel()); i.filepath_raw = str(path); i.file_format = 'PNG'; i.save(); bpy.data.images.remove(i)

# ---------------------------------------------------------------- assembly
def gather():
    P, F, W, _, _ = load_body(); body = (P, F, W); piece, charts = Piece(), []; cp = cape(body, piece, charts); tails = [tail(body, s, piece, charts) for s in TAILS]; hard = Piece(); straps = list(quiver(hard, charts)); first = len(hard.V); brooch(hard, cp); last = len(hard.V); keepers(hard, tails); place(charts)
    V, Wa, F_, U, K, M, n = [], [], [], [], [], [], 0
    for g in [cp, *tails, *straps]:
        q = g['piece']; uv = to_uv(g['chart'], g['flat']).reshape(-1, 2); uv = np.vstack([uv, uv]); V.append(g['bind']); Wa.append(g['W']); F_ += [[i + n for i in f] for f in q.F]; U += [[tuple(uv[i]) for i in f] for f in q.F]; K += q.K; M += q.M; g['range'] = (n, n + len(g['bind'])); n += len(g['bind'])
    hv = list(hard.V); hw = np.vstack(hard.W)
    for i in range(first, last): hv[i] = skin(hv[i], hard.W[i], cp['down'], True)  # the brooch was seated on the relaxed cape
    V.append(np.vstack(hv)); Wa.append(hw); F_ += [[i + n for i in f] for f in hard.F]; U += hard.U; K += hard.K; M += hard.M
    return dict(V=np.vstack(V), W=four(np.vstack(Wa)), F=F_, U=U, K=K, M=M, charts=charts, parts=dict(zip(['cape', *[t[0] for t in TAILS]], [g['range'] for g in [cp, *tails]])), body=body, hard=n)

def mesh(d):
    reset(); me = bpy.data.meshes.new('SKM_SeekerDrape'); me.from_pydata(d['V'].tolist(), [], d['F']); o = bpy.data.objects.new('SKM_SeekerDrape', me); bpy.context.scene.collection.objects.link(o)
    for name, key in (('UV', 'U'), ('Motion', 'K')): l = me.uv_layers.new(name=name); l.data.foreach_set('uv', np.array([c for f in d[key] for c in f], np.float32).ravel())
    for n in ('M_SeekerDrape', 'M_SeekerDrapeTrim'): me.materials.append(bpy.data.materials.new(n))
    me.polygons.foreach_set('material_index', d['M']); me.update(); bpy.ops.object.select_all(action='DESELECT'); o.select_set(True); bpy.context.view_layer.objects.active = o
    bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.select_all(action='DESELECT'); bpy.ops.object.mode_set(mode='OBJECT')
    me.polygons.foreach_set('select', [m == METAL for m in d['M']]); bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.normals_make_consistent(inside=False); bpy.ops.mesh.select_all(action='SELECT'); bpy.ops.mesh.quads_convert_to_tris(); bpy.ops.object.mode_set(mode='OBJECT'); bpy.ops.object.shade_smooth_by_angle(angle=np.radians(50)); [o.modifiers.remove(x) for x in list(o.modifiers)]
    used = [j for j in range(len(NAMES)) if d['W'][:, j].max() > 0]; set_weights(o, d['W'][:, used], [NAMES[j] for j in used]); rig = armature(); bind(o, rig); OUT.mkdir(parents=True, exist_ok=True); export(OUT / 'SKM_SeekerDrape.fbx', rig, [o]); print('drape', len(me.vertices), 'vertices', len(me.polygons), 'triangles, cloth', sum(p.material_index == 0 for p in me.polygons), 'bones', [NAMES[j] for j in used])

if __name__ == '__main__':
    a = args() or ['sheets', 'mesh']
    if 'body' in a: save_body()
    if 'sheets' in a or 'mesh' in a:
        d = gather()
        for c in d['charts']: print(c['style'], 'chart', c['x'], c['y'], c['w'], c['h'])
    if 'sheets' in a:
        OUT.mkdir(parents=True, exist_ok=True); reset(); A, B, N = cloth.sheets(d['charts']); flip = lambda q: q[::-1]; one = np.ones((TALL, WIDE, 1)); write4(OUT / 'T_Drape_Pattern.png', flip(A)); write(OUT / 'T_Drape_Cloth.png', np.dstack([flip(B), one])); write(OUT / 'T_Drape_Normal.png', np.dstack([flip(N), one])); trim_sheet()
    if 'mesh' in a: mesh(d)
