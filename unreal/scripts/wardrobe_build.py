"""Cuts, forges and exports the eight new armour pieces as followers on Manny's bones. Needs no Blender process, GPU or network.

"C:/Program Files/Blender Foundation/Blender 5.3/5.3/python/bin/python.exe" scripts/wardrobe_build.py [sheets] [piece ...]
Every garment is laid over a smoothed hull of the Seeker's own clothes and plates, with both of her sides combined, so left and right match.
Reed, cord and copper use the loom pieces' M_Fitting. Forged parts read the hound mantle's painted sheet. Only the woven charts are new.
"""
import sys; from pathlib import Path; sys.path.insert(0, str(Path(__file__).parent))
from wardrobe_kit import *
import outfit_cloth as cloth
WEAVE, LOOM, FORGE = 0, 1, 2
SLOTS = ['M_WardrobeCloth', 'M_Fitting', 'M_WardrobeForged']
REED = dict(ochre=0, copper=1, pale=2, deep=3, enamel=4, ivory=5, petrol=6, dark=7, rush=8, glow=9)   # columns of T_Fitting_Palette
METAL = dict(steel=(0, 0), ceramic=(1, 0), leather=(2, 0), iron=(0, 1), copper=(1, 1), cord=(2, 1))    # cells of T_Mantle_*
PIECES = ['ForgeVisor', 'WeaverCoat', 'WeaverEpaulettes', 'FoundryCuirass', 'FoundrySpaulders', 'BullGauntlets', 'ReedGaiters', 'FurnaceGreaves', 'ReedCharm']
cloth.SCALE, cloth.WIDE, cloth.TALL = 1180, 2048, 2048

# ---------------------------------------------------------------- the wearer
def mirrored(n): return n[:-1] + 'r' if n.endswith('_l') else n[:-1] + 'l' if n.endswith('_r') else n
MIRROR = [J[mirrored(n)] for n in NAMES]
class Seeker:
    def __init__(s):
        b = load_body(); s.body = b; P, own = sprinkle(b['P'], b['F'], .5); v = np.arange(len(b['P'])); first = np.where(own < 0, 0, own); W = np.where((own < 0)[:, None], b['W'][np.minimum(np.arange(len(P)), len(v) - 1)], b['W'][b['F'][first]].mean(1))
        s.P, s.W = np.vstack([P, P * (-1, 1, 1)]), np.vstack([W, W[:, MIRROR]]); s.share = lambda *w: s.W[:, [i for i, n in enumerate(NAMES) if n.startswith(w)]].sum(1); arms = s.share('upperarm', 'lowerarm', 'hand', 'index', 'middle', 'ring', 'pinky', 'thumb'); s.arms, s.legs = arms, s.share('thigh', 'calf', 'foot', 'ball'); s.trunk = (arms < .5) & (s.P[:, 2] > 50)
        keep = ~np.isin(np.arange(len(NAMES)), [i for i, n in enumerate(NAMES) if n.startswith(('upperarm', 'lowerarm', 'hand', 'index', 'middle', 'ring', 'pinky', 'thumb', 'neck', 'head'))]); k = (arms < .3) & (s.P[:, 2] > 82) & (s.P[:, 2] < 150); cells = np.floor(s.P[k] / 1.1).astype(int); k = np.nonzero(k)[0][np.unique(cells, axis=0, return_index=True)[1]]; s.np = s.P[k]; s.nw = s.W[k] * keep; s.nw /= np.maximum(s.nw.sum(1, keepdims=True), 1e-6)
        spine = [J[n] for n in ('pelvis', 'spine_01', 'spine_02', 'spine_03', 'spine_04', 'spine_05')]; z = s.P[k][:, 2]; s.zs = np.arange(84, 150, 1.); g = np.exp(-((z[None] - s.zs[:, None]) / 2.6) ** 2 / 2); R = np.zeros((len(s.zs), len(NAMES))); R[:, spine] = g @ s.W[k][:, spine]; s.rings = R / R.sum(1, keepdims=True)
    def ring(s, z):
        """One set of spine weights for each height, so a plate bends along the spine and never across."""
        i = np.clip(np.asarray(z, float) - s.zs[0], 0, len(s.zs) - 1.001); a = i.astype(int); t = (i - a)[..., None]; return s.rings[a] * (1 - t) + s.rings[a + 1] * t
    def ride(s, G, k=14):
        """Weights of the clothes beneath."""
        Q = np.asarray(G, float).reshape(-1, 3); W = np.zeros((len(Q), len(NAMES)))
        for i in range(0, len(Q), 400): d = np.linalg.norm(Q[i:i + 400, None] - s.np[None], axis=2); j = np.argpartition(d, k, 1)[:, :k]; w = 1 / (np.take_along_axis(d, j, 1) + .8); W[i:i + 400] = np.einsum('qk,qkb->qb', w, s.nw[j]) / w.sum(1, keepdims=True)
        return W.reshape(*np.shape(G)[:-1], -1)
def only(**w): v = np.zeros(len(NAMES)); [v.__setitem__(J[n], x) for n, x in w.items()]; return v / v.sum()

class Hull:
    """How far the clothes reach from an axis, by distance along it and angle round it. The outline is widened and smoothed, never cut."""
    def __init__(s, P, o, axis, x, lo, hi, step=.5, turn=5., far=40., soft=(1.6, 1.3), wide=(2, 1)):
        s.o, s.A = np.array(o, float), unit(axis); s.X = unit(np.array(x, float) - s.A * (np.array(x, float) @ s.A)); s.Y = np.cross(s.A, s.X); s.lo, s.step, s.turn = lo, step, turn; q = P - s.o; k, a, b = q @ s.A, q @ s.X, q @ s.Y; r = np.hypot(a, b); m = (k > lo - step) & (k < hi + step) & (r < far); n, c = int((hi - lo) / step) + 1, int(360 / turn); i = np.clip(np.round((k[m] - lo) / step).astype(int), 0, n - 1); j = np.round(np.degrees(np.arctan2(b[m], a[m])) / turn).astype(int) % c; R = np.full((n, c), -np.inf); np.maximum.at(R, (i, j), r[m]); R[~np.isfinite(R)] = np.nan
        for _ in range(60):
            if not np.isnan(R).any(): break
            R = np.where(np.isnan(R), widest(R, 1, 1), R)
        s.raw = R; s.R = blur(widest(np.nan_to_num(R), *wide), *soft, True)
    def reach(s, k, a):
        R = s.R; y = np.clip((np.asarray(k, float) - s.lo) / s.step, 0, len(R) - 1.001); x = np.mod(np.asarray(a, float) / s.turn, R.shape[1]); i, j = y.astype(int), x.astype(int) % R.shape[1]; fy, fx = y - i, x - np.floor(x); q = (j + 1) % R.shape[1]; return (R[i, j] * (1 - fx) + R[i, q] * fx) * (1 - fy) + (R[i + 1, j] * (1 - fx) + R[i + 1, q] * fx) * fy
    def out(s, a): a = np.radians(a); return s.X * np.cos(a)[..., None] + s.Y * np.sin(a)[..., None]
    def on(s, k, a, off=0.):
        k, a = np.broadcast_arrays(np.asarray(k, float), np.asarray(a, float)); return s.o + s.A * k[..., None] + s.out(a) * (s.reach(k, a) + off)[..., None]

# ---------------------------------------------------------------- making parts
class Make:
    """Collects parts. Every point carries weights, two loose numbers for its material and how rubbed it is."""
    def __init__(s, fine): s.fine = fine; s.P, s.W, s.K, s.F, s.U, s.S, s.C, s.n = [], [], [], [], [], [], [], 0; s.charts = []
    def count(s, n, least=2): return max(least, int(round(n * s.fine)))
    def add(s, P, W, F, U, slot, K=(0, 0), crease=50.):
        """F holds quads or triangles as rows of one width, U the matching corners."""
        P = np.asarray(P, float); F = np.asarray(F); U = np.asarray(U, float); W = np.broadcast_to(W, (len(P), len(NAMES))); K = np.broadcast_to(np.asarray(K, float), (len(P), 2))
        if F.shape[1] == 4: F, U = np.vstack([F[:, [0, 1, 2]], F[:, [0, 2, 3]]]), np.vstack([U[:, [0, 1, 2]], U[:, [0, 2, 3]]])
        T = P[F]; ok = np.linalg.norm(np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]), axis=1) > 1e-6; F, U = F[ok], U[ok]; s.P.append(P); s.W.append(W); s.K.append(K); s.F.append(F + s.n); s.U.append(U); s.S.append(np.full(len(F), slot)); s.C.append(np.full(len(F), np.cos(np.radians(crease)))); s.n += len(P)
    def sheet(s, G, out, W, uv, slot, thick, K=(0, 0), rim=.45, crease=50.):
        """A closed plate or cloth over a grid: face, lining and a turned edge. G is the inner side, out points away from her."""
        G = np.asarray(G, float); r, c = G.shape[:2]; N = unit(np.cross(np.gradient(G, axis=1), np.gradient(G, axis=0))); N = np.where((N * out).sum(-1, keepdims=True) < 0, -N, N); I, Q = np.mgrid[0:r, 0:c]; edge = np.minimum(np.minimum(I, r - 1 - I), np.minimum(Q, c - 1 - Q)) == 0; top = G + N * (thick * np.where(edge, rim, 1.))[..., None]; k = r * c; q = np.arange(k).reshape(r, c); a = np.stack([q[:-1, :-1], q[:-1, 1:], q[1:, 1:], q[1:, :-1]], -1).reshape(-1, 4); m = (r // 2, c // 2); facing = np.cross(top[m[0], min(m[1] + 1, c - 1)] - top[m], top[min(m[0] + 1, r - 1), m[1]] - top[m]) @ (out[m] if np.ndim(out) == 3 else out) if r > 2 and c > 2 else np.cross(top[0, 1] - top[0, 0], top[1, 0] - top[0, 0]) @ (out[0, 0] if np.ndim(out) == 3 else out); a = a if facing > 0 else a[:, ::-1]
        loop = np.concatenate([q[0], q[1:, -1], q[-1, -2::-1], q[-2:0:-1, 0]]); nxt = np.roll(loop, -1); b = np.stack([nxt, loop, k + loop, k + nxt], 1); b = b if facing > 0 else b[:, ::-1]; F = np.vstack([a, k + a[:, ::-1], b]); flat = np.vstack([uv.reshape(-1, 2)] * 2); tile = lambda v: np.vstack([np.broadcast_to(v, (r, c, np.shape(v)[-1])).reshape(k, -1)] * 2); s.add(np.vstack([top.reshape(-1, 3), G.reshape(-1, 3)]), tile(W), F, flat[F], slot, tile(np.asarray(K, float)), crease); return top
    def tube(s, path, rad, W, look, sides=7, closed=False, K=(0, 0), flat=1., up=None, tip=True):
        """look is ('loom', colour) or ('forge', metal). flat squashes the section along up."""
        sides = max(3, int(round(sides * (.62 if s.fine < 1 else 1)))); P = np.asarray(path, float); n = len(P); rad = np.broadcast_to(rad, n); T = np.roll(P, -1, 0) - np.roll(P, 1, 0) if closed else np.gradient(P, axis=0); T = unit(T); A = np.zeros_like(P); ref = np.broadcast_to(np.array((.13, .2, .97)) if up is None else np.asarray(up, float), P.shape); A = unit(ref - T * (ref * T).sum(1, keepdims=True)); B = np.cross(T, A); t = np.arange(sides) * 2 * np.pi / sides; V = P[:, None] + (A[:, None] * (np.cos(t) * flat)[None, :, None] + B[:, None] * np.sin(t)[None, :, None]) * rad[:, None, None]; run = np.append(0, np.cumsum(np.linalg.norm(np.diff(P, axis=0), axis=1)))
        if closed: run = np.append(run, run[-1] + np.linalg.norm(P[0] - P[-1]))
        i, j = np.meshgrid(np.arange(n if closed else n - 1), np.arange(sides), indexing='ij'); i, j = i.ravel(), j.ravel(); i2, j2 = (i + 1) % n, (j + 1) % sides; F = np.stack([i * sides + j, i * sides + j2, i2 * sides + j2, i2 * sides + j], 1); ring = 2 * np.pi * np.mean(rad) / sides
        if look[0] == 'loom': uv = lambda a, b: np.stack([b * ring / 6, run[a] / 6], 1); slot = LOOM
        else: fold = lambda a: np.abs((run[a] / 9 + .5) % 2 - 1) * .84 + .08; uv = lambda a, b: s.cell(look[1], .2 + .6 * np.abs(b / sides * 2 - 1), fold(a)); slot = FORGE
        U = np.stack([uv(i, j), uv(i, j + 1), uv(i + 1, j + 1), uv(i + 1, j)], 1); W = np.broadcast_to(W, (n, len(NAMES))) if np.ndim(W) < 2 or len(W) != n else W; W = np.repeat(W, sides, 0); K = np.broadcast_to(np.asarray(K, float), (n, 2)); K = np.repeat(K, sides, 0)
        if look[0] == 'loom': K = np.stack([K[:, 0], np.full(len(K), REED[look[1]])], 1)
        V = V.reshape(-1, 3)
        if tip and not closed:
            m = len(V); V = np.vstack([V, P[0], P[-1]]); W = np.vstack([W, W[0], W[-1]]); K = np.vstack([K, K[0], K[-1]]); j = np.arange(sides); j2 = (j + 1) % sides; e = (n - 1) * sides; F = np.vstack([F, np.stack([np.full(sides, m), j2, j, j], 1), np.stack([np.full(sides, m + 1), e + j, e + j2, e + j2], 1)]); z = np.zeros(sides, int); U = np.vstack([U, np.stack([uv(z, j)] * 4, 1), np.stack([uv(z + n - 1, j)] * 4, 1)])
        s.add(V, W, F, U, slot, K, 50)
    def cell(s, metal, u, v):
        x, y = METAL[metal]; p = .012
        if metal == 'iron': u, v = .3 + .4 * np.clip(u, 0, 1), .5 + .44 * np.clip(v, 0, 1)  # the clean part of the sheet: stretched over a plate its rust reads as camouflage
        return np.stack([(x + p + (1 - 2 * p) * np.clip(u, 0, 1)) / 3, (y + p + (1 - 2 * p) * np.clip(v, 0, 1)) / 2], -1)
    def turned(s, at_, axis, rows, W, look, sides=14, flat=1., K=(0, 0)):
        """Lathed about an axis. Rows are (out along the axis, radius)."""
        sides = max(5, s.count(sides)); z = unit(axis); a = unit(np.cross(z, (.2, .1, .97) if abs(z[2]) < .9 else (1, 0, 0))); b = np.cross(z, a); t = np.arange(sides) * 2 * np.pi / sides; V = np.vstack([np.asarray(at_) + z * o + (a * np.cos(t)[:, None] + b * np.sin(t)[:, None] * flat) * max(r, .01) for o, r in rows]); n = len(rows); i, j = np.meshgrid(np.arange(n - 1), np.arange(sides), indexing='ij'); i, j = i.ravel(), j.ravel(); j2 = (j + 1) % sides; F = np.stack([i * sides + j, i * sides + j2, (i + 1) * sides + j2, (i + 1) * sides + j], 1); ang = t[:, None]
        R = np.array([r for _, r in rows]); top = max(R.max(), .1); g = np.stack([np.repeat(R / top, sides) * np.cos(np.tile(t, n)), np.repeat(R / top, sides) * np.sin(np.tile(t, n))], 1); uv = g * top / 6 if look[0] == 'loom' else s.cell(look[1], .5 + .3 * g[:, 0], .5 + .2 * g[:, 1]); K = (K[0], REED[look[1]]) if look[0] == 'loom' else K; s.add(V, W, F, uv[F], LOOM if look[0] == 'loom' else FORGE, K, 40)
    def rivet(s, p, n, W, metal='copper', r=.42): s.turned(p, n, [(-.1, r), (r * .45, r * .9), (r * .8, r * .45), (r * .88, 0)], W, ('forge', metal), 8) if s.fine >= 1 else s.turned(p, n, [(-.1, r), (r * .8, r * .5), (r * .88, 0)], W, ('forge', metal), 5)
    def braid(s, path, out, W, look, r=.42, pitch=3.2, strands=3, closed=False):
        """A flat plait of cords along a line on her surface."""
        P = np.asarray(path, float); L = np.append(0, np.cumsum(np.linalg.norm(np.diff(P, axis=0), axis=1))); n = s.count(L[-1] / pitch * 7, 6); k = np.linspace(0, L[-1], n); Q = np.stack([np.interp(k, L, P[:, i]) for i in range(3)], 1); O = unit(np.stack([np.interp(k, L, np.broadcast_to(out, P.shape)[:, i]) for i in range(3)], 1)); Ww = np.asarray(W); Ww = np.stack([np.interp(k, L, Ww[:, i]) for i in range(len(NAMES))], 1) if Ww.ndim == 2 else Ww; S = np.cross(O, unit(np.gradient(Q, axis=0))); turns = round(L[-1] / pitch) if closed else L[-1] / pitch; f = k / L[-1] * turns * 2 * np.pi
        for j in range(strands): p = f + j * 2 * np.pi / strands; s.tube(Q + S * (np.sin(p) * r * 1.45)[:, None] + O * (r * .9 + np.cos(2 * p) * r * .42)[:, None], r, Ww, look if isinstance(look, tuple) else look[j], 5, flat=.9, up=O)

def flatten(G):
    """Centimetre-true cloth coordinates in metres: across from the middle column and down from the first row, as outfit_build.py does it."""
    c = G.shape[1] // 2; T = np.gradient(G, axis=0); T = unit((T[:, 1:] + T[:, :-1]) / 2); D = np.diff(G, axis=1); D = D - T * (D * T).sum(2, keepdims=True); x = np.cumsum(np.pad(np.linalg.norm(D, axis=2), ((0, 0), (1, 0))), 1); return np.dstack([(x - x[:, c:c + 1]) / 100, np.cumsum(np.pad(np.linalg.norm(np.diff(G, axis=0), axis=2), ((1, 0), (0, 0))), 0) / 100])
def chart(name, style, G, emblem=None, trim=(1, 1, 1, 0)):
    """One cloth chart. trim says which edges are bound: left, bottom, right, top. Near and far versions share the near one's place."""
    f = flatten(G); x, y = f[..., 0], f[..., 1]; r, c = x.shape; e = [(x[i, 0], y[i, 0], trim[0]) for i in range(r - 1)] + [(x[-1, j], y[-1, j], trim[1]) for j in range(c - 1)] + [(x[i, -1], y[i, -1], trim[2]) for i in range(r - 1, 0, -1)] + [(x[0, j], y[0, j], trim[3]) for j in range(c - 1, 0, -1)]; lo, hi, top = x.min() - .004, x.max() + .004, y.min() - .002; e = [(float(a), float(b - top), bool(t)) for a, b, t in e]
    return dict(name=name, style=style, minX=float(lo), top=float(top), height=float(y.max() - top + .004), w=int(np.ceil((hi - lo) * cloth.SCALE)), h=int(np.ceil((y.max() - top + .004) * cloth.SCALE)), outline=e, emblem=emblem), f
def pack(charts):
    """Shelves, tallest first."""
    x = y = 4; shelf = 0
    for c in sorted(charts, key=lambda c: (-c['h'], c['name'])):
        if x + c['w'] + 4 > cloth.WIDE: x, y, shelf = 4, y + shelf + 8, 0
        c['x'], c['y'] = x, y; x += c['w'] + 8; shelf = max(shelf, c['h'])
        if y + c['h'] > cloth.TALL: raise SystemExit(f"The woven sheet is full at {c['name']}: {y + c['h']} rows")
    return y + shelf
LAYOUT = ART / 'source/charts.json'
class Cloth:
    """Places woven grids on the shared sheet, and notes each chart while the sheet itself is being planned."""
    def __init__(s, plan): s.plan = plan; s.charts = {} if plan else json.loads(LAYOUT.read_text())
    def uv(s, name, style, G, emblem=None, trim=(1, 1, 1, 0)):
        c, f = chart(name, style, G, emblem, trim)
        if s.plan: s.charts.setdefault(name, c); return np.zeros_like(f)
        c0 = s.charts[name]; return np.dstack([(c0['x'] + (np.clip(f[..., 0], c0['minX'], c0['minX'] + c0['w'] / cloth.SCALE) - c0['minX']) * cloth.SCALE) / cloth.WIDE, 1 - (c0['y'] + np.clip(f[..., 1] - c0['top'], 0, c0['height']) * cloth.SCALE) / cloth.TALL])

def grid(lo, hi, rows, cols): return np.meshgrid(np.linspace(0, 1, cols), np.linspace(0, 1, rows))
def across(W, n): return np.repeat(np.asarray(W)[:, None], n, 1)

# ---------------------------------------------------------------- finishing
def corners(P, F, C):
    """A normal for every corner, smooth across gentle folds and sharp across hard ones."""
    n = np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]]); u = unit(n); loops = F.ravel(); face = np.repeat(np.arange(len(F)), 3); o = np.argsort(loops, kind='stable'); start = np.searchsorted(loops[o], np.arange(len(P) + 1)); deg = np.diff(start); N = np.zeros((len(loops), 3))
    for d in np.unique(deg[deg > 0]): v = np.nonzero(deg == d)[0]; L = o[start[v][:, None] + np.arange(d)]; f = face[L]; near = np.einsum('vix,vjx->vij', u[f], u[f]) >= C[f][:, :, None]; N[L] = np.einsum('vij,vjx->vix', near, n[f])
    return unit(N).reshape(-1, 3, 3), n
def rubbed(P, F, n):
    """How far each point stands out from its neighbours."""
    a = np.linalg.norm(n, axis=1); m = P[F].mean(1); w, c, N = np.zeros(len(P)), np.zeros_like(P), np.zeros_like(P)
    for k in range(3): np.add.at(w, F[:, k], a); np.add.at(c, F[:, k], unit(m - P[F[:, k]]) * a[:, None]); np.add.at(N, F[:, k], n)
    return smooth(.14, .55, -(c * unit(N)).sum(1) / np.maximum(w, 1e-9))
_seeker = None
def make(name, fine, woven):
    """A finished piece: points, weights, corner normals and the three UV sets its materials read."""
    global _seeker; import wardrobe_pieces as wp; _seeker = _seeker or Seeker(); s = wp.Shop(_seeker, woven, fine); wp.MAKERS[name](s); m = s.m
    if woven.plan: return None
    P, W, K, F, U, S, C = (np.concatenate(x) for x in (m.P, m.W, m.K, m.F, m.U, m.S, m.C)); N, n = corners(P, F, C); vn = np.zeros_like(P)
    for k in range(3): np.add.at(vn, F[:, k], n)
    b = _seeker.body; near = (b['P'] > P.min(0) - 9).all(1) & (b['P'] < P.max(0) + 9).all(1); open_ = occlusion(P, unit(vn), [(P, F), (b['P'], b['F'][near[b['F']].any(1)])], rays=26 if fine >= 1 else 14); wear = rubbed(P, F, n); slot = np.zeros(len(P), int); slot[F.ravel()] = np.repeat(S, 3); q = S == WEAVE; first = np.where(slot == WEAVE, K[:, 1] % 1, np.where(slot == LOOM, (K[:, 1] + .5) / 32, K[:, 0])); second = np.where(slot == WEAVE, K[:, 0], np.where(slot == LOOM, K[:, 0] / 2.5, K[:, 1])); used = sorted(set(S.tolist()))
    # The importer turns V over, so a value meant for V is stored from one.
    return dict(P=P, F=F, W=four(W), N=N, S=np.searchsorted(used, S), slots=[SLOTS[i] for i in used], UV=dict(Detail=U, Material=np.stack([first, 1 - np.clip(second, 0, 1)], 1)[F], Shade=np.stack([open_, 1 - wear], 1)[F]))
def work(name):
    woven = Cloth(False); said = {}
    for suffix, fine in (('', 1.), ('_LOD1', .5)): d = make(name, fine, woven); write_fbx(OUT / f'SKM_{name}{suffix}.fbx', f'SKM_{name}{suffix}', d); said[f'SKM_{name}{suffix}'] = dict(triangles=len(d['F']), box=[d['P'].min(0).round(2).tolist(), d['P'].max(0).round(2).tolist()], slots=d['slots'])
    return said
def measure(name): woven = Cloth(True); make(name, 1., woven); return woven.charts
def plan():
    """Measures every woven chart once at full detail and lays them out. Pieces read the places back, so both versions share them."""
    charts = {}
    for c in map(measure, [n for n in PIECES if n != 'FoundrySpaulders' and n != 'WeaverEpaulettes'] + ['FoundrySpaulders', 'WeaverEpaulettes']): charts.update(c)
    woven = Cloth(True); woven.charts = charts; rows = pack(list(charts.values())); LAYOUT.parent.mkdir(parents=True, exist_ok=True); LAYOUT.write_text(json.dumps(woven.charts)); print(len(woven.charts), 'charts,', rows, 'of', cloth.TALL, 'rows')
def ink(c): A, B, H = cloth.paint(c); return A.astype(np.float32), B.astype(np.float32), H.astype(np.float32)
def paint():
    """outfit_cloth.sheets for these charts, one at a time to keep memory low."""
    charts = list(json.loads(LAYOUT.read_text()).values()); T, L = cloth.TALL, cloth.WIDE; A, B, H = np.zeros((T, L, 4), np.float32), np.zeros((T, L, 3), np.float32), np.zeros((T, L), np.float32); A[..., 3] = .5; B[..., 2] = .9
    for c, (a, b, h) in zip(charts, map(ink, charts)): q = np.s_[c['y']:c['y'] + c['h'], c['x']:c['x'] + c['w']]; A[q], B[q], H[q] = a, b, h
    gx, gy = np.gradient(H, axis=1) * 1.3, np.gradient(H, axis=0) * 1.3; l = np.sqrt(gx * gx + gy * gy + 1); [write_png(OUT / f'T_Wardrobe_{n}.png', x) for n, x in (('Pattern', A), ('Weave', B), ('Normal', np.dstack([.5 - gx / l / 2, .5 - gy / l / 2, .5 + .5 / l])))]
if __name__ == '__main__':
    a = sys.argv[1:]; todo = [n for n in PIECES if n in a] or ([] if a else PIECES)
    if 'sheets' in a or not a: plan(); paint()
    if todo:
        file = OUT / 'wardrobe.json'; table = json.loads(file.read_text()) if file.is_file() else dict(meshes={})
        for said in map(work, todo): table['meshes'].update(said); print('\n'.join(f"{k}: {v['triangles']} triangles, {v['box']}" for k, v in said.items()))
        file.write_text(json.dumps(table, indent=1))
