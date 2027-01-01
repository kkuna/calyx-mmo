"""Refits the weavers' reed crown and spool guards to the current Seeker and exports them as followers on Manny's bones.

node --import tsx unreal/assets/fitting/export.mts                                         the original parts, from the repository's root
blender -b --factory-startup --python scripts/fitting_build.py -- [sheets] [mesh]          detail textures, both meshes with a far version
Every part keeps the original's own coordinates: bearing and height on the crown's fan, angle and rise round the head band, length, angle and
lift on the forearm. Only the surface beneath changes, from the browser Seeker's wrap and bracers to this Seeker's hair and sleeves.
"""
import sys; from pathlib import Path; sys.path.insert(0, str(Path(__file__).parent))
from seeker_common import *
from seeker_body import write
from outfit_build import load_body, tree_of, NAMES, J, write4
ART = ROOT / 'assets/fitting'; SOURCE, OUT, QA = ART / 'source', ART / 'import', ART / 'qa'
TILE = .06      # metres of surface to one repeat of the detail sheets
SLOTS = 32      # palette places in the second UV set
def smooth(a, b, x): t = np.clip((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)
unit = lambda v: v / np.linalg.norm(v)

def blur2(R, sy, sx, wrap):
    """Gaussian over a grid of rows and angles."""
    for axis, s, w in ((0, sy, False), (1, sx, wrap)):
        if s <= 0: continue
        k = np.arange(-int(3 * s) - 1, int(3 * s) + 2); g = np.exp(-(k / s) ** 2 / 2); g /= g.sum(); Q = np.stack([np.roll(R, i, axis) if w else np.take(R, np.clip(np.arange(R.shape[axis]) - i, 0, R.shape[axis] - 1), axis) for i in k]); R = (Q * g.reshape(-1, 1, 1)).sum(0)
    return R
def widest(R, dy, dx, wrap): return np.max([np.roll(np.take(R, np.clip(np.arange(len(R)) + i, 0, len(R) - 1), 0), j, 1) if wrap else np.take(np.take(R, np.clip(np.arange(len(R)) + i, 0, len(R) - 1), 0), np.clip(np.arange(R.shape[1]) + j, 0, R.shape[1] - 1), 1) for i in range(-dy, dy + 1) for j in range(-dx, dx + 1)], 0)
def lookup(R, y, x, wrap):
    """Bilinear read at fractional row and column."""
    h, w = R.shape; y = np.clip(y, 0, h - 1.001); i = y.astype(int); fy = y - i; x = np.mod(x, w) if wrap else np.clip(x, 0, w - 1.001); j = x.astype(int) % w; fx = x - np.floor(x); k = (j + 1) % w if wrap else j + 1
    return (R[i, j] * (1 - fx) + R[i, k] * fx) * (1 - fy) + (R[i + 1, j] * (1 - fx) + R[i + 1, k] * fx) * fy
def reach(tree, o, d, far): h = tree.ray_cast(Vector(o + d * far), Vector(-d), far)[0]; return np.nan if h is None else float((np.array(h) - o) @ d)

class Fit:
    """Where each original point belongs on the new body. Points come in scene space: centimetres, +X her left, +Y back, +Z up."""
    FAN = np.array((-.3, 1.0, 170.)); BAND = np.array((-.3, -1.5)); FRONT, BACK = 173.6, 174.8
    def __init__(s, body, source):
        s.tree = tree_of(*body[:2]); w = np.array(source['wrap'])[:-1] * 100; s.wrap = np.stack([-w[:, 0], w[:, 2], w[:, 1]], 1); s.arm = source['arm']
        # The crown's foot: hair in the plane of the fan, seen from the middle of the skull, by bearing from her right over the top.
        a = np.radians(np.arange(0, 181, 3.)); R = np.array([[reach(s.tree, np.array((s.FAN[0], y, s.FAN[2])), np.array((-np.cos(t), 0, np.sin(t))), 24) for t in a] for y in (0., 1., 2.)]); s.foot = blur2(np.nanmax(R, 0)[None], 0, 2.2, False)[0]
        # The head band: a nearly level line over the brow and above the tied hair.
        f = np.radians(np.arange(0, 360, 5.)); up = np.linspace(-1.5, 2.5, 9); R = np.array([[reach(s.tree, np.array((*s.BAND, s.level(t) + u)), np.array((np.cos(t), np.sin(t), 0)), 20) for t in f] for u in up]); s.band = blur2(widest(R, 0, 1, True), .6, 1.2, True)
        s.sleeve = {n: s.forearm(n) for n in 'lr'}
    def level(s, t): return s.FRONT + (s.BACK - s.FRONT) * (.5 + .5 * np.sin(t))
    def axes(s, n): e, h = np.array(at('lowerarm_' + n)), np.array(at('hand_' + n)); ax = unit(h - e); A = np.array((1. if n == 'l' else -1., 0, 0)); A = unit(A - ax * (A @ ax)); up = np.cross(ax, A) if n == 'l' else np.cross(A, ax); return e, ax, A, -up, np.linalg.norm(h - e)
    def forearm(s, n):
        e, ax, A, back, L = s.axes(n); R = np.array([[reach(s.tree, e + ax * k, A * np.cos(a) + back * np.sin(a), 12) for a in np.radians(np.arange(0, 360, 10.))] for k in np.arange(2, 26.1, 1)]); return blur2(widest(R, 1, 1, True), 2.2, 2., True)
    def fan(s, P):
        X, Z = P[:, 0], P[:, 2] - 169; lo, hi = np.full(len(P), -6.), np.full(len(P), 40.)
        for _ in range(50): o = (lo + hi) / 2; out = (X / (9.3 + o)) ** 2 + (Z / (11.6 + .97 * o)) ** 2 > 1; lo, hi = np.where(out, o, lo), np.where(out, hi, o)
        a = np.arctan2(Z / (11.6 + .97 * o), -X / (9.3 + o)); lean = lambda q: .2 * q + .009 * q * q; proud = P[:, 1] - 3.1 - lean(o); r = lookup(np.vstack([s.foot] * 2), np.zeros(len(P)), np.degrees(a) / 3, False) + .75
        return np.stack([s.FAN[0] - np.cos(a) * (r + o), s.FAN[1] + lean(o) + proud, s.FAN[2] + np.sin(a) * (r + .97 * o)], 1)
    def ring(s, P):
        c = np.array((0, 1.05)); W = s.wrap[:, :2] - c; wa = np.unwrap(np.arctan2(W[:, 1], W[:, 0])); order = np.argsort(wa); wa, wr, wz = wa[order], np.hypot(*W.T)[order], s.wrap[order, 2]; d = P[:, :2] - c; f = np.arctan2(d[:, 1], d[:, 0]); g = lambda v: np.interp(f, wa, v, period=2 * np.pi); across, lift = P[:, 2] - g(wz), np.hypot(*d.T) - g(wr)
        r = lookup(s.band, (across + 1.5) * 2, np.degrees(f) / 5, True) + lift - 1.72 + .5; return np.stack([s.BAND[0] + np.cos(f) * r, s.BAND[1] + np.sin(f) * r, s.level(f) + across], 1)
    def streamer(s, P):
        start = np.array((7., 5.2, 175.2)); d = P - start; f = np.radians(39); drop = np.clip(start[2] - P[:, 2], 0, 30); r = lookup(s.band, np.array([3.]), np.array([np.degrees(f) / 5]), True)[0]; return np.array((s.BAND[0] + np.cos(f) * r, s.BAND[1] + np.sin(f) * r, 174.6)) + d * (1, .9, .74) + np.array((.3, .1, 0)) + np.array((1., -.1, 0)) * (1.5 * smooth(0, 9, drop))[:, None]
    def guard(s, P, n, old):
        """old is the part in the browser game's metres, already mirrored to her right arm."""
        e, ax, A, back, L = s.axes(n); arm = s.arm; x, y, z = old[:, 0] - arm['x'], old[:, 1], old[:, 2] + .001; span = arm['elbow'] - arm['wrist']; k = (arm['elbow'] - y) * 100 * L / (span * 100); a = np.arctan2(z, x); t = (np.minimum(y, arm['elbow']) - arm['wrist']) / span; rx, rz = (arm['bottom'][i] + (arm['top'][i] - arm['bottom'][i]) * t for i in (0, 1)); lift = (np.hypot(x, z) - 1 / np.hypot(np.cos(a) / rx, np.sin(a) / rz)) * 100
        # The originals stood over plated bracers. Her sleeves already measure their own plates, so that allowance comes off again.
        # The top plate also sits a little lower and closer, out of the crook of the elbow and from under the hem of the cape.
        top = smooth(9, -2.5, k); k = k + 1.9 * top; r = lookup(s.sleeve[n], k - 2, np.degrees(a) / 10, True) + lift - 1.65 * smooth(-.4, .3, np.cos(a - np.radians(24))) + .2 - .55 * top; return e + ax * k[:, None] + (A * np.cos(a)[:, None] + back * np.sin(a)[:, None]) * r[:, None], k

# ---------------------------------------------------------------- finer surfaces
def refine(V, F, UV, mats, crease, extra, halve):
    """Splits every face in four and rounds it by its own normals, leaving the original points and hard edges where they are."""
    F = [tuple(f) for f in F]; T = [np.array([V[i] for i in f]) for f in F]; fn = np.array([np.cross(t[1] - t[0], t[2] - t[0]) + (np.cross(t[2] - t[0], t[3] - t[0]) if len(t) == 4 else 0) for t in T]); area = np.linalg.norm(fn, axis=1); nn = fn / np.maximum(area[:, None], 1e-12); ring = {}; lim = np.cos(np.radians(crease)); edge = {}
    for i, f in enumerate(F):
        for k, v in enumerate(f): ring.setdefault(v, []).append(i); edge.setdefault(tuple(sorted((v, f[(k + 1) % len(f)]))), []).append(i)
    sharp = {e for e, q in edge.items() if len(q) != 2 or nn[q[0]] @ nn[q[1]] < lim}
    if not halve: return V, F, UV, mats, extra, sharp
    def corner(i, v): n = sum(fn[g] for g in ring[v] if nn[g] @ nn[i] >= lim); return n / max(np.linalg.norm(n), 1e-12)
    N = [[corner(i, v) for v in f] for i, f in enumerate(F)]; flat = lambda m, vs, ns: m * .38 + .62 * sum(m - ((m - V[v]) @ n) * n for v, n in zip(vs, ns)) / len(vs); out, at_, new, ex, hard = list(V), {}, [], list(extra), set()
    for e, q in edge.items():
        m = (V[e[0]] + V[e[1]]) / 2; at_[e] = len(out); out.append(sum(flat(m, e, [N[i][F[i].index(v)] for v in e]) for i in q) / len(q)); ex.append((extra[e[0]] + extra[e[1]]) / 2)
        if e in sharp: hard |= {tuple(sorted((e[0], at_[e]))), tuple(sorted((e[1], at_[e])))}
    uv2, m2 = [], []
    for i, f in enumerate(F):
        n = len(f); mid = [at_[tuple(sorted((f[k], f[(k + 1) % n])))] for k in range(n)]; u = [np.array(q) for q in UV[i]]; um = [(u[k] + u[(k + 1) % n]) / 2 for k in range(n)]
        if n == 4: c = len(out); out.append(flat(sum(V[v] for v in f) / 4, f, N[i])); ex.append(sum(extra[v] for v in f) / 4); uc = sum(u) / 4; new += [(f[k], mid[k], c, mid[k - 1]) for k in range(4)]; uv2 += [(u[k], um[k], uc, um[k - 1]) for k in range(4)]; m2 += [mats[i]] * 4
        else: new += [(f[k], mid[k], mid[k - 1]) for k in range(3)] + [tuple(mid)]; uv2 += [(u[k], um[k], um[k - 1]) for k in range(3)] + [tuple(um)]; m2 += [mats[i]] * 4
    return np.array(out), new, uv2, m2, np.array(ex), hard
def quads(tri, uv, mat):
    """The builders write each four-sided cell as two triangles in a row."""
    F, U, M, i = [], [], [], 0; t = tri.reshape(-1, 3); u = uv.reshape(-1, 3, 2)
    while i < len(t):
        if i + 1 < len(t) and mat[i] == mat[i + 1]:
            shared = set(t[i]) & set(t[i + 1]); lone = [k for k in range(3) if t[i][k] not in shared]
            if len(shared) == 2 and len(set(t[i])) == 3 == len(set(t[i + 1])):
                k = lone[0]; j = next(j for j in range(3) if t[i + 1][j] not in shared); F.append((t[i][k], t[i][(k + 1) % 3], t[i + 1][j], t[i][(k + 2) % 3])); U.append((u[i][k], u[i][(k + 1) % 3], u[i + 1][j], u[i][(k + 2) % 3])); M.append(mat[i]); i += 2; continue
        F.append(tuple(t[i])); U.append(tuple(u[i])); M.append(mat[i]); i += 1
    return F, U, M
def proud(V, F):
    """How far each point stands out from its neighbours: where kit is rubbed bare."""
    n, c, w = np.zeros_like(V), np.zeros_like(V), np.zeros(len(V))
    for f in F: t = V[list(f)]; q = np.cross(t[1] - t[0], t[2] - t[0]); a = np.linalg.norm(q); m = t.mean(0); n[list(f)] += q; c[list(f)] += (m - t) / np.maximum(np.linalg.norm(m - t, axis=1, keepdims=True), 1e-9) * a; w[list(f)] += a
    n /= np.maximum(np.linalg.norm(n, axis=1, keepdims=True), 1e-12); return smooth(.14, .55, -(c * n).sum(1) / np.maximum(w, 1e-12))

TURN = np.array([(-5, 1, 0, 0), (1, .8, .2, 0), (4.5, .44, .56, 0), (7.5, .2, .8, 0), (10.5, 0, .86, .14), (13.5, 0, .5, .5), (16.5, 0, .17, .83), (19.5, 0, 0, 1)])  # how her own sleeve shares the forearm's twist, by distance from the elbow
def pieces(source, fit, which, fine):
    """All parts of one fitting, refitted. Each is a dict of arrays ready to join."""
    out = []; guards = which == 'guards'
    for n, p in enumerate(source[which]):
        old = np.array(p['pos']).reshape(-1, 3); tri = np.array(p['tri']).reshape(-1, 3); scene = np.stack([-old[:, 0], old[:, 2], old[:, 1]], 1) * 100; loose = np.array(p['loose'])
        if guards:
            right = old[:, 0].mean() > 0; side = 'r' if right else 'l'; V, k = fit.guard(scene, side, old * (1 if right else -1, 1, 1)); c = k.mean(); c = 2.2 if c < 5.9 else 11.3 if 8.2 < c < 14.6 else 20. if c > 16.6 else c; w = [np.interp(c, TURN[:, 0], TURN[:, j]) for j in (1, 2, 3)]; W = {b + side: float(x) for b, x in zip(('lowerarm_', 'lowerarm_twist_02_', 'lowerarm_twist_01_'), w) if x > .01}; kind = side
        else: kind = 'streamer' if p['streamer'] else 'ring' if 46 <= n <= 50 else 'fan'; V = getattr(fit, kind)(scene); W = {'head': 1.}; loose = loose * (2.2 if p['streamer'] else 1)
        keep = [i for i, t in enumerate(tri) if np.linalg.norm(np.cross(V[t[1]] - V[t[0]], V[t[2]] - V[t[0]])) > 1e-7]; F, U, M = quads(tri[keep], np.array(p['uv']).reshape(-1, 3, 2)[keep], np.array(p['mat'])[keep]); small = p['crease'] <= 30; crease = p['crease'] if not small else 35; ring_ = small and len(tri) == 210; crease = 80 if ring_ else crease if small else max(p['crease'], 75)
        V, F, U, M, ex, hard = refine(V, F, U, M, crease, np.stack([loose, proud(V, F)], 1), fine); out.append(dict(V=V, F=F, U=U, M=M, loose=ex[:, 0], wear=ex[:, 1], hard=hard, W=W, kind=kind, index=n))
    return out

def join(parts, slots):
    V, F, U, M, L, E, H, W, n = [], [], [], [], [], [], [], [], 0
    for p in parts: V.append(p['V']); F += [tuple(int(i) + n for i in f) for f in p['F']]; U += p['U']; M += [slots.index(m) for m in p['M']]; L.append(p['loose']); E.append(p['wear']); H += [(a + n, b + n) for a, b in p['hard']]; W += [p['W']] * len(p['V']); n += len(p['V'])
    return dict(V=np.vstack(V), F=F, U=U, M=M, loose=np.concatenate(L), wear=np.concatenate(E), hard=H, W=W)
def object_(name, d, ao=None):
    me = bpy.data.meshes.new(name); me.from_pydata(d['V'].tolist(), [], d['F']); o = bpy.data.objects.new(name, me); bpy.context.scene.collection.objects.link(o); me.polygons.foreach_set('use_smooth', [True] * len(me.polygons)); hard = {tuple(sorted(e)) for e in d['hard']}; s = me.attributes.new('sharp_edge', 'BOOLEAN', 'EDGE'); s.data.foreach_set('value', [tuple(sorted(e.vertices)) in hard for e in me.edges]); me.update()
    if ao is not None:
        loops = [v for f in d['F'] for v in f]; idx = np.repeat(d['M'], [len(f) for f in d['F']]); uv = np.array([q for f in d['U'] for q in f]) / TILE
        # The importer turns V over, so a value meant for V is stored from one. U: palette, shade. V: give, wear.
        for n, a in (('Detail', uv), ('Palette', np.stack([(idx + .5) / SLOTS, 1 - np.clip(d['loose'][loops] / 2.5, 0, 1)], 1)), ('Shade', np.stack([ao[loops], 1 - d['wear'][loops]], 1))): me.uv_layers.new(name=n).data.foreach_set('uv', a.astype(np.float32).ravel())
    return o
def shade(d, body, rays=28, far=4.):
    """Ambient occlusion by rays, from the piece itself and the wearer beneath."""
    me = bpy.data.meshes.new('t'); me.from_pydata(d['V'].tolist(), [], d['F']); N = np.empty(len(me.vertices) * 3, np.float32); me.vertex_normals.foreach_get('vector', N); N = N.reshape(-1, 3); bpy.data.meshes.remove(me); own = BVH(d['V'].tolist(), d['F']); k = np.arange(rays) + .5; z = np.sqrt(1 - k / rays); r = np.sqrt(k / rays); t = k * 2.399963; D = np.stack([r * np.cos(t), r * np.sin(t), z], 1); out = np.ones(len(N))
    for i, (p, n) in enumerate(zip(d['V'], N)):
        a = np.cross(n, (1, 0, 0) if abs(n[0]) < .8 else (0, 1, 0)); a /= max(np.linalg.norm(a), 1e-9); Q = D @ np.stack([a, np.cross(n, a), n]); o = Vector(p + n * .03); hit = 0.
        for q in Q:
            q = Vector(q); h = own.ray_cast(o, q, far)[3]; h = body.ray_cast(o, q, far)[3] if h is None else h; hit += 0 if h is None else 1 - h / far
        out[i] = 1 - hit / rays
    return np.clip(out, 0, 1) ** 1.25
def BVH(V, F): from mathutils.bvhtree import BVHTree; return BVHTree.FromPolygons(V, [tuple(int(i) for i in f) for f in F])

def slots_of(source): return sorted({m for w in ('crown', 'guards') for p in source[w] for m in p['mat']})
def gather(fine=True): source = json.loads((SOURCE / 'parts.json').read_text()); body = load_body(); fit = Fit(body, source); return source, body, fit, {w: pieces(source, fit, w, fine) for w in ('crown', 'guards')}

def sheets():
    """Periodic detail, one repeat to six centimetres. Detail: R reed fibre, G hammered metal and nap, B cord twist, A broad mottle. Slope: R fibre across, G and B metal, A twist."""
    N = 1024; rng = np.random.default_rng(5); fy, fx = np.meshgrid(np.fft.fftfreq(N) * N, np.fft.fftfreq(N) * N, indexing='ij')
    def band(sx, sy, lo=0., seed=None): s = np.fft.fft2(rng.standard_normal((N, N))) * np.exp(-(fx / sx) ** 2 - (fy / sy) ** 2) * (1 - np.exp(-(fx ** 2 + fy ** 2) / max(lo, 1e-3) ** 2)); a = np.fft.ifft2(s).real; return a / a.std()
    squash = lambda a: .5 + .5 * np.tanh(a * .75); v, u = np.mgrid[0:N, 0:N] / N; fibre = band(150, 3, 8) * .7 + band(46, 2, 4) * .6; metal = band(26, 26, 8) * .6 + band(120, 120, 50) * .35; twist = np.sin((u * 20 + v * 24 + band(5, 5, 1) * .02) * 2 * np.pi); mottle = band(6, 6, 1) * .8 + band(22, 22, 8) * .4; gx, gy = lambda a: (np.roll(a, -1, 1) - np.roll(a, 1, 1)), lambda a: (np.roll(a, -1, 0) - np.roll(a, 1, 0)); enc = lambda a, k: np.clip(.5 + a * k, 0, 1)
    OUT.mkdir(parents=True, exist_ok=True); write4(OUT / 'T_Fitting_Detail.png', np.dstack([squash(fibre), squash(metal), .5 + .5 * twist, squash(mottle)])); write4(OUT / 'T_Fitting_Slope.png', np.dstack([enc(-gx(fibre), .35), enc(-gx(metal), .9), enc(-gy(metal), .9), .5 + .5 * np.cos((u * 20 + v * 24) * 2 * np.pi)]))

def palette(surfaces):
    """One column for each surface. Rows from the top: colour as its square root, then metal, roughness and glow, then which grain it takes: reed, metal, cord, then how readily it rubs to bare copper and greens."""
    A = np.zeros((4, SLOTS, 4)); A[..., 3] = 1
    for i, s in enumerate(surfaces): A[0, i, :3] = np.sqrt([s['r'], s['g'], s['b']]); A[1, i, :3] = s['metal'], s['rough'], s['glow'] / 4; glass = s['name'] == 'enamel'; A[2, i, :3] = {1: .75, 2: .8, 4: 1, 6: 1}.get(s['kind'], 0), (.35 if glass else 1) * (s['kind'] == 3), s['kind'] == 7; A[3, i, :2] = (.16 if glass else 1) * (s['kind'] == 3), (0 if glass else 1) * (s['kind'] == 3)
    write4(OUT / 'T_Fitting_Palette.png', A[::-1])

ASSET = dict(crown='SKM_ReedCrown', guards='SKM_SpoolGuards')
def main(a):
    if 'sheets' in a: reset(); sheets(); source = json.loads((SOURCE / 'parts.json').read_text()); palette([source['surfaces'][m] for m in slots_of(source)])
    if 'mesh' not in a: return
    source, body, fit, fine = gather(); far = {w: pieces(source, fit, w, False) for w in fine}; slots = slots_of(source); OUT.mkdir(parents=True, exist_ok=True); table = dict(tile=TILE, slots=SLOTS, surfaces=[source['surfaces'][m] for m in slots], meshes={})
    for w in fine:
        for suffix, parts in (('', fine[w]), ('_LOD1', far[w])):
            reset(); d = join(parts, slots); o = object_(ASSET[w] + suffix, d, shade(d, fit.tree)); me = o.data; me.materials.append(bpy.data.materials.new('M_Fitting')); bpy.ops.object.select_all(action='DESELECT'); o.select_set(True); bpy.context.view_layer.objects.active = o; m = o.modifiers.new('t', 'TRIANGULATE'); bpy.ops.object.modifier_apply(modifier='t')
            names = sorted({n for q in d['W'] for n in q}); W = np.array([[q.get(n, 0) for n in names] for q in d['W']]); set_weights(o, W, names); rig = armature(); bind(o, rig); export(OUT / f'{ASSET[w]}{suffix}.fbx', rig, [o]); V = points(me); table['meshes'][ASSET[w] + suffix] = dict(triangles=len(me.polygons), box=[V.min(0).round(2).tolist(), V.max(0).round(2).tolist()]); print(ASSET[w] + suffix, len(V), 'vertices', len(me.polygons), 'triangles', V.min(0).round(1), V.max(0).round(1), names)
    (OUT / 'fitting.json').write_text(json.dumps(table, indent=1))
if __name__ == '__main__': main(args() or ['sheets', 'mesh'])
