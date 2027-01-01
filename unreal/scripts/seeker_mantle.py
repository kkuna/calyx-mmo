"""Builds the jaw-spring mantle straight onto the fitted Seeker. Run seeker_body.py fit first.

blender -b --factory-startup --python scripts/seeker_mantle.py            mesh and textures
The dropped jaw gives two leaf-spring packs, a torsion coil, its tooth rail and a few slabs of ceramic casing. Leather, copper clamps
and teal cord hold them to a yoke. All parts share one generated material sheet, so nothing needs baking.
"""
import sys; from pathlib import Path; sys.path.insert(0, str(Path(__file__).parent))
from seeker_common import *
from seeker_body import write, ramp, blur
from mathutils.bvhtree import BVHTree
from mathutils.kdtree import KDTree
N = 2048; CELL = dict(steel=(0, 0), ceramic=(1, 0), leather=(2, 0), iron=(0, 1), copper=(1, 1), cord=(2, 1))  # thirds across, halves up

# ---------------------------------------------------------------- material sheet
def field(rng, h, w, cells):
    """Smooth random field, tileable enough for a worn surface."""
    g = rng.random((cells[0] + 1, cells[1] + 1)); y = np.linspace(0, cells[0], h, endpoint=False); x = np.linspace(0, cells[1], w, endpoint=False); i, j = y.astype(int), x.astype(int); fy, fx = y - i, x - j; fy = (fy * fy * (3 - 2 * fy))[:, None]; fx = fx * fx * (3 - 2 * fx)
    return (g[i][:, j] * (1 - fx) + g[i][:, j + 1] * fx) * (1 - fy) + (g[i + 1][:, j] * (1 - fx) + g[i + 1][:, j + 1] * fx) * fy
def octaves(rng, h, w, base, n=5): return sum(field(rng, h, w, (base[0] * 2 ** k, base[1] * 2 ** k)) * .5 ** k for k in range(n)) / sum(.5 ** k for k in range(n))
def sheet():
    rng = np.random.default_rng(7); C = np.zeros((N, N, 4), np.float32); O = np.ones((N, N, 4), np.float32); H = np.zeros((N, N), np.float32)
    for name, (cx, cy) in CELL.items():
        x0, x1, y0, y1 = cx * N // 3, (cx + 1) * N // 3, cy * N // 2, (cy + 1) * N // 2; h, w = y1 - y0, x1 - x0; v, u = np.mgrid[0:h, 0:w]; u, v = u / w, v / h; edge = np.minimum(np.minimum(u, 1 - u) * w, np.minimum(v, 1 - v) * h) - 14
        big, fine = octaves(rng, h, w, (5, 4)), octaves(rng, h, w, (40, 30), 3); col = lambda a, b, t: np.array(a) * (1 - t[..., None]) + np.array(b) * t[..., None]; ht = fine * .15
        if name in ('steel', 'iron'):
            brushed = octaves(rng, h, w, (90, 3), 3); rust = ramp(.56, .72, big) * ramp(.35, .6, fine); wear = ramp(16, 2, edge + (fine - .5) * 26); dark = name == 'iron'
            c = col((.20, .21, .215) if not dark else (.085, .09, .095), (.33, .34, .345) if not dark else (.15, .155, .16), brushed); c = c * (1 - rust[..., None]) + np.array((.27, .125, .055)) * (.6 + fine[..., None] * .8) * rust[..., None]; c = c * (1 - wear[..., None]) + np.array((.58, .57, .54)) * wear[..., None]
            m = np.clip(1 - rust * .9, 0, 1); r = .36 + .2 * brushed + .4 * rust - .1 * wear; ht = brushed * .25 - rust * .35 + fine * .1
        elif name == 'copper':
            pat = ramp(.5, .66, big) * ramp(.3, .6, fine); wear = ramp(18, 2, edge + (fine - .5) * 30); c = col((.42, .19, .10), (.60, .31, .17), fine); c = c * (1 - pat[..., None] * .8) + np.array((.14, .34, .29)) * pat[..., None] * .8; c = c + wear[..., None] * np.array((.2, .13, .07)); m = 1 - pat * .85; r = .34 + .42 * pat - .08 * wear; ht = fine * .25 + pat * .15
        elif name == 'ceramic':
            # Glaze, hairline cracks, and chipped edges that show the iron-stained body beneath.
            chip = ramp(6, -3, edge - (big - .36) * 62 - (fine - .5) * 26); pts = rng.random((26, 2)); d = np.sort(np.stack([np.hypot((u - p[0]) * w / h, v - p[1]) + (fine - .5) * .05 for p in pts]), 0); crack = ramp(.0062, .0015, d[1] - d[0]) * ramp(.42, .55, big)
            c = col((.66, .62, .53), (.80, .77, .69), big); stain = ramp(40, 4, edge + (big - .5) * 60); c = c * (1 - .28 * stain[..., None] * np.array((.5, .8, 1.15))); c = c * (1 - chip[..., None]) + col((.30, .20, .13), (.46, .35, .25), fine) * chip[..., None]; c = c * (1 - .72 * crack[..., None]); m = np.zeros_like(u); r = .27 + .12 * fine + .5 * chip + .3 * crack; ht = -chip * 1.6 - crack * 1.1 + big * .2
            for px, py in ((.1, .1), (.9, .1), (.1, .9), (.9, .9)): q = np.hypot((u - px) * w / h, v - py); hole = ramp(.022, .016, q); c = c * (1 - .93 * hole[..., None]); ht = ht - hole * 2
        elif name == 'leather':
            grain = np.abs(octaves(rng, h, w, (60, 42), 3) - .5) * 2; scuff = ramp(.55, .75, big) * .5 + ramp(20, 3, edge + (fine - .5) * 24) * .6; c = col((.105, .058, .035), (.19, .105, .062), big) * (.72 + .5 * grain[..., None]); c = c * (1 - scuff[..., None] * .55) + np.array((.34, .22, .145)) * scuff[..., None] * .55; m = np.zeros_like(u); r = .62 + .2 * grain - .12 * scuff; ht = grain * .55
            s = (np.abs(edge - 30) < 4) & (((u * w + v * h) % 30) < 19); c[s] = (.46, .36, .22); ht = ht + s * .8 - ((np.abs(edge - 30) < 8) & ~s) * .3
        else:
            twist = np.sin((u * 9 + v * 46) * 2 * np.pi) * .5 + .5; c = col((.03, .115, .115), (.07, .29, .275), twist * .7 + fine * .3) * (.75 + .5 * big[..., None]); m = np.zeros_like(u); r = .8 + .1 * fine; ht = twist * 1.1
        C[y0:y1, x0:x1, :3] = c; O[y0:y1, x0:x1, 1] = np.clip(r, .08, 1); O[y0:y1, x0:x1, 2] = np.clip(m, 0, 1); O[y0:y1, x0:x1, 0] = np.clip(1 + np.minimum(ht, 0) * .35, .4, 1); H[y0:y1, x0:x1] = ht
    H = blur(H, 1); gx, gy = (np.roll(H, -1, 1) - np.roll(H, 1, 1)) * 2.2, (np.roll(H, -1, 0) - np.roll(H, 1, 0)) * 2.2; L = np.sqrt(gx ** 2 + gy ** 2 + 1); n = np.ones((N, N, 4), np.float32); n[..., 0] = .5 - gx / L / 2; n[..., 1] = .5 + gy / L / 2; n[..., 2] = .5 + .5 / L  # green already points down, as Unreal wants
    srgb = np.where(C[..., :3] < .0031308, C[..., :3] * 12.92, 1.055 * np.maximum(C[..., :3], 0) ** (1 / 2.4) - .055); C[..., :3] = C[..., :3] * .25 + srgb * .75; C[..., 3] = 1
    write(OUT / 'T_Mantle_BaseColor.png', C); write(OUT / 'T_Mantle_ORM.png', O); write(OUT / 'T_Mantle_Normal.png', n)

# ---------------------------------------------------------------- shapes
class Parts:
    def __init__(s): s.V, s.F, s.U, s.W = [], [], [], []
    def add(s, V, quads, uv, mat, weight):
        """weight is a dict of bones or a function of a point. uv runs 0..1 over the material's cell."""
        b = len(s.V); s.V += [tuple(v) for v in V]; cx, cy = CELL[mat]; pad = .012; s.W += [weight(Vector(v)) if callable(weight) else weight for v in V]
        for q in quads: s.F.append([b + i for i in q]); s.U.append([((cx + pad + (1 - 2 * pad) * min(max(uv[i][0], 0), 1)) / 3, (cy + pad + (1 - 2 * pad) * min(max(uv[i][1], 0), 1)) / 2) for i in q])
    def slab(s, P, thick, mat, weight, flip=False, rim=.0):
        """Closed plate from a grid of points. Thickness runs along the grid's normals, edges roll over."""
        P = np.array(P, float); r, c = P.shape[:2]; du, dv = np.gradient(P, axis=1), np.gradient(P, axis=0); n = np.cross(du, dv); n /= np.maximum(np.linalg.norm(n, axis=2, keepdims=True), 1e-9); n = -n if flip else n
        I, J = np.mgrid[0:r, 0:c]; e = np.minimum(np.minimum(I, r - 1 - I), np.minimum(J, c - 1 - J)); round_ = np.where(e == 0, .45, 1.)[..., None]; top = P + n * thick * round_; bot = P - n * 0; V = np.vstack([top.reshape(-1, 3), bot.reshape(-1, 3)]); uv = np.stack([J / (c - 1), I / (r - 1)], 2).reshape(-1, 2); uv = np.vstack([uv, uv]); k = r * c; q = []
        for i in range(r - 1):
            for j in range(c - 1): a, b_, c_, d = i * c + j, i * c + j + 1, (i + 1) * c + j + 1, (i + 1) * c + j; q.append((a, b_, c_, d)); q.append((k + d, k + c_, k + b_, k + a))
        loop = [j for j in range(c)] + [i * c + c - 1 for i in range(1, r)] + [(r - 1) * c + j for j in range(c - 2, -1, -1)] + [i * c for i in range(r - 2, 0, -1)]
        for a, b_ in zip(loop, loop[1:] + loop[:1]): q.append((b_, a, k + a, k + b_))
        if flip: q = [t[::-1] for t in q]
        s.add(V, q, uv, mat, weight)
    def tube(s, path, radius, mat, weight, sides=8, closed=False, cap=True, repeat=6., squash=None):
        P = np.array(path, float); n = len(P); rad = np.broadcast_to(radius, n) if np.ndim(radius) == 0 else np.array(radius); T = np.gradient(P, axis=0) if not closed else np.roll(P, -1, 0) - np.roll(P, 1, 0); T /= np.maximum(np.linalg.norm(T, axis=1, keepdims=True), 1e-9); up = np.array([.13, .2, .97]); A = np.cross(T[0], up); A /= np.linalg.norm(A); V, uv = [], []; run = np.append(0, np.cumsum(np.linalg.norm(np.diff(P, axis=0), axis=1)))
        for i in range(n):
            A = A - T[i] * (A @ T[i]); A /= np.linalg.norm(A); B = np.cross(T[i], A)
            for k in range(sides): t = 2 * np.pi * k / sides; V.append(P[i] + (A * np.cos(t) + B * np.sin(t)) * rad[i]); z = run[i] / repeat % 2; uv.append((k / sides, z if z <= 1 else 2 - z))
        q = [(i * sides + k, i * sides + (k + 1) % sides, ((i + 1) % n) * sides + (k + 1) % sides, ((i + 1) % n) * sides + k) for i in range(n if closed else n - 1) for k in range(sides)]
        if cap and not closed: q += [tuple(range(sides))[::-1], tuple((n - 1) * sides + k for k in range(sides))]
        s.add(V, q, uv, mat, weight)
    def mesh(s, name):
        me = bpy.data.meshes.new(name); me.from_pydata(s.V, [], s.F); l = me.uv_layers.new(name='UV'); l.data.foreach_set('uv', np.array([c for f in s.U for c in f], np.float32).ravel()); me.update(); return me

def build():
    bpy.ops.wm.open_mainfile(filepath=str(WORK / 'fitted.blend')); body = bpy.data.objects['SKM_Seeker']; bm = body.data; P = points(bm); tree = BVHTree.FromPolygons(P.tolist(), [f.vertices[:] for f in bm.polygons]); kd = KDTree(len(P)); [kd.insert(p, i) for i, p in enumerate(P)]; kd.balance(); gname = {g.index: g.name for g in body.vertex_groups}
    trunk = ('spine', 'clavicle', 'neck_01'); m = Parts()
    def cloth(p):
        """The yoke and straps move with whatever they lie on."""
        w = {}
        for _, i, d in kd.find_n(p, 10):
            for g in bm.vertices[i].groups:
                n = gname[g.group]; n = n if n.startswith(trunk) or n.startswith('upperarm') else 'spine_05'; w[n] = w.get(n, 0) + g.weight / (d + .5)
        return w
    def skin(o, d, far=60): h = tree.ray_cast(Vector(o), Vector(d).normalized(), far); return h[0]
    def smooth(G, n=5):
        G = np.array(G, float)
        for _ in range(n): Q = np.pad(G, ((1, 1), (1, 1), (0, 0)), 'edge'); G = G * .4 + (Q[:-2, 1:-1] + Q[2:, 1:-1] + Q[1:-1, :-2] + Q[1:-1, 2:]) * .15
        return G
    def over(x, th, off):
        """Body surface over the shoulder at x. Angle 0 is straight up, 90 straight back."""
        c = Vector((x, 1.0, 136)); d = Vector((0, np.sin(np.radians(th)), np.cos(np.radians(th)))); h = skin(c + d * 32, -d); return (h if h else c + d * 12) + d * off
    # Yoke: one leather sheet across the shoulder blades with a tongue over each shoulder.
    cols = np.linspace(-18, 18, 41); G = [[over(x, a + (82 - 8 * abs(x) / 18 - a) * t, .55) for x in cols for a in [56 - 84 * ramp(8.5, 13.5, abs(x))]] for t in np.linspace(0, 1, 18)]; m.slab(smooth(G), .5, 'leather', cloth, flip=True)
    # Chest strap, meeting at an iron ring.
    for s in (1, -1):
        line = [(15.2, 145), (14.6, 141), (12.8, 137.3), (9.5, 134.4), (5.5, 132.6), (1.6, 131.8)]; fine = [np.array([np.interp(t, range(6), [q[k] for q in line]) for k in (0, 1)]) for t in np.linspace(0, 5, 26)]; G = []
        for i, q in enumerate(fine):
            t = fine[min(i + 1, 25)] - fine[max(i - 1, 0)]; t /= np.linalg.norm(t); nrm = np.array([-t[1], t[0]]); row = []
            for k in (-1.35, -.5, .5, 1.35): x, z = q + nrm * k; h = skin((s * x, -40, z), (0, 1, 0)); row.append((s * x, (h.y if h else -12) - .5, z))
            G.append(row)
        m.slab(smooth(G, 4), .4, 'leather', cloth, flip=s > 0)
    y = skin((0, -40, 131.8), (0, 1, 0)).y - .9; m.tube([(1.9 * np.cos(a), y, 131.8 + 1.9 * np.sin(a)) for a in np.linspace(0, 2 * np.pi, 28, endpoint=False)], .32, 'copper', cloth, 8, closed=True)
    # Torsion coil on its axle, across the top of the back and clear of the slung weapons.
    spine = {'spine_05': 1.}; hz = 144.2; hy = max((skin((x, 50, hz + dz), (0, -1, 0)).y for x in (-8, -4, 4, 8) for dz in (-2, 0, 2))) + 2.5; hub = Vector((0, hy, hz)); print('coil stands', round(hy + 2.35, 1), 'cm behind the spine line')
    turns = 12; t = np.linspace(0, 1, turns * 14 + 1); m.tube([(-7.4 + 14.8 * a, hy + 1.85 * np.cos(a * turns * 2 * np.pi), hz + 1.85 * np.sin(a * turns * 2 * np.pi)) for a in t], .46, 'steel', spine, 8); m.tube([(x, hy, hz) for x in np.linspace(-9.6, 9.6, 9)], .95, 'iron', spine, 12)
    for x in (-8.7, 8.7): m.tube([(x + d, hy, hz) for d in (-.95, -.8, -.5, .5, .8, .95)], [1.7, 2.25, 2.45, 2.45, 2.25, 1.7], 'copper', spine, 20)
    for x in (-5.2, 5.2): m.slab([[(x + k, hy - 2.3 + d, hz - 4.2 + 6.6 * v) for k in (-1, 0, 1)] for v in np.linspace(0, 1, 5) for d in [.35 * np.sin(v * np.pi)]], .4, 'copper', spine, flip=True)
    for s, big in ((1, 1.), (-1, .8)): shoulder(m, s, big, hub, skin)
    me = m.mesh('SKM_SeekerMantle'); o = bpy.data.objects.new('SKM_SeekerMantle', me); bpy.context.scene.collection.objects.link(o)
    names = sorted({n for w in m.W for n in w}); W = np.zeros((len(m.V), len(names)), np.float32)
    for i, w in enumerate(m.W):
        for n, v in w.items(): W[i, names.index(n)] = v
    bpy.ops.object.select_all(action='DESELECT'); o.select_set(True); bpy.context.view_layer.objects.active = o; bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.select_all(action='SELECT'); bpy.ops.mesh.normals_make_consistent(inside=False); bpy.ops.mesh.quads_convert_to_tris(); bpy.ops.object.mode_set(mode='OBJECT'); bpy.ops.object.shade_smooth_by_angle(angle=np.radians(48)); [o.modifiers.remove(x) for x in list(o.modifiers)]
    set_weights(o, W, names); me.materials.append(bpy.data.materials.new('M_SeekerMantle')); rig = bpy.data.objects['Armature']; bind(o, rig); print('mantle triangles', len(me.polygons), 'box', points(me).min(0).round(1), points(me).max(0).round(1)); export(OUT / 'SKM_SeekerMantle.fbx', rig, [o])
    for x in [body, rig]: bpy.data.objects.remove(x)
    bpy.ops.wm.save_as_mainfile(filepath=str(WORK / 'mantle.blend'))

def shoulder(m, s, big, hub, skin):
    side = '_l' if s > 0 else '_r'; c = Vector((19.5 * s, 2.2, 142.2)); cl, ua = 'clavicle' + side, 'upperarm' + side
    def at_(front, out, r):
        """Around the shoulder joint: `out` tips from the neck side (-) to the arm (+), `front` from back (-) to chest (+)."""
        a, b = np.radians(out), np.radians(front); return c + Vector((s * np.sin(a) * np.cos(b), -np.sin(b), np.cos(a) * np.cos(b))) * r
    plate = {cl: .62, ua: .38}; lame = {cl: .3, ua: .7}
    clear = max((( skin(at_(f, o, 30), c - at_(f, o, 30)) or c) - c).length for f in (-40, -20, 0, 20, 40) for o in (-5, 15, 35, 50)); R = clear + .9; print('shoulder', side, 'body reaches', round(clear, 1))
    # Casing slabs: a broad cap with a lifted lip, and a lame that slides out from beneath it.
    span = 54 * big; cap = [[at_(f * (1 - .14 * t * t), -16 + 64 * t * (.92 + .08 * np.cos(np.radians(f * 1.6))), R + .9 + 1.5 * t ** 6 + .7 * (abs(f) / span) ** 4) for f in np.linspace(-span, span, 21)] for t in np.linspace(0, 1, 15)]; m.slab(cap, .75, 'ceramic', plate, flip=s < 0)
    low = [[at_(f * (1 - .1 * t), 40 + 34 * t, R + .1 + .8 * t ** 4) for f in np.linspace(-span * .84, span * .84, 17)] for t in np.linspace(0, 1, 9)]; m.slab(low, .65, 'ceramic', lame, flip=s < 0)
    if big == 1:
        for f0 in (-1,): low = [[at_(f * (1 - .1 * t), 62 + 27 * t, R - .6 + .8 * t ** 4) for f in np.linspace(-span * .7, span * .7, 15)] for t in np.linspace(0, 1, 8)]; m.slab(low, .6, 'leather', {ua: .85, cl: .15}, flip=s < 0)
    # Leaf springs: the jaw's own, sweeping from the coil over the cap and ending in a rolled eye.
    def leaf(front, start, end, lift, width, r0):
        root = hub + Vector((s * 8.7, -.4, .6)); n = 30; path = []
        for i in range(n):
            t = i / (n - 1); p = at_(front * (1 - .25 * t) - 30 * (1 - t) ** 3, start + (end - start) * t, r0 + lift * np.sin(t * np.pi * .9) + 1.6 * t ** 5); k = ramp(.30, 0, t); path.append(p * (1 - k) + (root + (p - root) * (t / .30)) * k if t < .3 else p)
        path = [np.array(p) for p in path]
        for _ in range(3): path = [path[0]] + [(path[i - 1] + path[i] * 2 + path[i + 1]) / 4 for i in range(1, n - 1)] + [path[-1]]
        return path
    def strip(path, width, thick, mat):
        P = np.array(path); T = np.gradient(P, axis=0); T /= np.linalg.norm(T, axis=1, keepdims=True); out = P - np.array(c); out -= T * (out * T).sum(1, keepdims=True); out /= np.linalg.norm(out, axis=1, keepdims=True); S = np.cross(T, out); w = width * (1 - .3 * np.linspace(0, 1, len(P)) ** 2)
        for i in range(1, len(S)): S[i] = S[i] if S[i] @ S[i - 1] > 0 else -S[i]
        grid = [[P[i] + S[i] * w[i] * k + out[i] * (-.14 * abs(k) ** 2) for k in (-1, -.55, 0, .55, 1)] for i in range(len(P))]; root = Vector(P[0]); far = np.linalg.norm(P[-1] - P[0])
        def wt(p): t = ramp(.12, .5, np.linalg.norm(np.array(p) - P[0]) / far); return {'spine_05': 1 - t, cl: t * .68, ua: t * .32}
        g = np.array(grid); nn = np.cross(np.gradient(g, axis=1), np.gradient(g, axis=0))[len(P) // 2, 2]; m.slab(grid, thick, mat, wt, flip=nn @ out[len(P) // 2] < 0); return P, T, S, out, w, wt
    for front, end, lift, width, layers in ((-15, 70 * big, 2.3, 2.3, 3), (17, 62 * big, 2.0, 1.9, 2 if big == 1 else 1)):
        for k in range(layers):
            p = leaf(front, -52, end - 17 * k, lift, width, R + 2.3 + .62 * k); P, T, S, out, w, wt = strip(p, width, .5, 'steel' if k != 1 else 'iron')
            if k == 0:  # rolled eye and its pin
                e, o, t, q = P[-1], out[-1], T[-1], S[-1]; a = np.linspace(-np.pi / 2, np.pi * 1.25, 15); m.slab([[e + o * (1.0 + .95 * np.sin(b)) + t * .95 * np.cos(b) + q * w[-1] * v for v in (-1, 0, 1)] for b in a], .35, 'steel', wt); m.tube([e + o * 1.0 + q * w[-1] * v for v in np.linspace(-1.35, 1.35, 5)], .48, 'copper', wt, 10)
        # Clamps and cord around the whole pack.
        for i, mat in ((12, 'copper'), (20, 'cord')):
            h = .62 * layers + .5; ring = lambda d, g: [P0 + T0 * d + S0 * a * (w0 + g) + o0 * (b * (h / 2 + g) + h / 2 - .1) for a, b in [(np.sign(np.cos(x)) * abs(np.cos(x)) ** .35, np.sign(np.sin(x)) * abs(np.sin(x)) ** .35) for x in np.linspace(0, 2 * np.pi, 24, endpoint=False)]]; base = np.array(leaf(front, -52, end, lift, width, R + 2.3)); tt = np.gradient(base, axis=0); tt /= np.linalg.norm(tt, axis=1, keepdims=True); P0, T0 = base[i], tt[i]; o0 = P0 - np.array(c); o0 -= T0 * (o0 @ T0); o0 /= np.linalg.norm(o0); S0 = np.cross(T0, o0); w0 = width * (1 - .3 * (i / 29) ** 2)
            for d in ((-.55, 0, .55) if mat == 'copper' else (-1.1, -.55, 0, .55, 1.1)): m.tube(ring(d, .22), .34 if mat == 'copper' else .3, mat, wt, 7, closed=True)
    # Tooth rail: the jaw's tines stand along the cap's outer lip and break up the outline.
    count = 7 if big == 1 else 4; fs = np.linspace(-44, 44, count) * big; rail = [at_(f, 36, R + 2.0 - .5 * (abs(f) / 50) ** 2) for f in np.linspace(-48 * big, 48 * big, 24)]; m.tube(rail, .62, 'iron', plate, 9)
    for i, f in enumerate(fs):
        L = (7.4 if big == 1 else 4.6) * (1 - .32 * abs(f) / 48) * (1 + .1 * (-1) ** i) * (.45 if big == 1 and i == 5 else 1)  # one snapped off in the fight
        b = at_(f, 36, R + 1.7); d = (at_(f * 1.12, 27, R + 10) - b).normalized(); curl = (at_(f, 70, R) - at_(f, 20, R)).normalized(); t = np.linspace(0, 1, 9); snapped = big == 1 and i == 5; m.tube([b + d * L * q - curl * L * .26 * q * q for q in t], (.98 * (1 - t ** 1.6 * (.94 if not snapped else .35)) + .03) * (1 if big == 1 else .85), 'steel', plate, 9); m.tube([b + d * v for v in (-.2, .35, .9)], [1.15, 1.28, 1.05], 'copper', plate, 10)
    # Cord lacing through the cap's corner holes, tying it to the yoke.
    for f in (-.8, .8):
        for o in (-9, 37): p = at_(f * span, o, R + 1.5); u = (at_(f * span + 5, o, R + 1.5) - p).normalized(); v = (p - c).normalized(); m.tube([p + u * 1.5 * np.cos(a) + v * (.95 * np.sin(a) - .1) for a in np.linspace(0, 2 * np.pi, 18, endpoint=False)], .3, 'cord', plate, 7, closed=True)

if __name__ == '__main__':
    OUT.mkdir(parents=True, exist_ok=True); a = args() or ['sheet', 'build']
    if 'sheet' in a: reset(); sheet()
    if 'build' in a: build()
