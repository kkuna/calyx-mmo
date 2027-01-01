"""Builds the Seeker's kinetic shield, its forearm bracket and her quiver as rigid pieces for Unreal.

node --import tsx unreal/assets/armory/export.mts                                    the source parts, from the repository's root
blender -b --factory-startup --python scripts/armory_build.py -- [sheets] [mesh]     detail sheets, every piece in three levels of detail
The plates, hinges and folding order are the browser game's. This script rounds them, bakes shade and wear, and fits the bracket to this
Seeker's sleeve. Same input, same bytes: nothing here is random without a seed.

Pieces are written in the frame of the joint that moves them, in centimetres and already in Unreal's axes:
  Plate, Leaf*, Tip*   +X out of the shield's face, +Z up. Leaves are modelled folded and turn about Z at the hinges in armory.json.
  Bracket              +X out of the back of the forearm, +Z towards the elbow, origin on the bone line.
  Strut                a sprung post along +X from 0 to STRUT. The component stretches it from the bracket to the plate.
  Grip                 an upright bar at the origin on two posts along +X to GRIP, stretched from her fist to the plate the same way.
  Quiver               SM_Quiver's own frame: +X away from her back, +Z the mouth.
"""
import sys; from pathlib import Path; sys.path.insert(0, str(Path(__file__).parent))
import hashlib, struct
from seeker_common import *
from outfit_build import load_body, tree_of, write4
from fitting_build import Fit, refine, quads, proud, lookup, smooth, SOURCE as FITTING
ART = ROOT / 'assets/armory'; SOURCE, MESH, TEX, QA = (ART / n for n in ('source', 'mesh', 'tex', 'qa'))
SHIELD = 86.    # centimetres to one metre of the browser's shield: 41 cm tall and 47 cm wide when open
TILE = .06      # metres of surface to one repeat of the detail sheets
SLOTS = 64      # palette places in the second UV set
STRUT = 3.      # modelled length of the post
GRIP = 12.      # modelled length of the bar's posts
SEAT = 17.      # the bracket's distance from the elbow along the forearm, in centimetres
RIM = 6.8       # how far the bracket's socket stands from the bone line
PIECES = ('Plate', 'LeafL', 'LeafR', 'TipL', 'TipR', 'Bracket', 'Strut', 'Grip', 'Quiver')
# How far each leaf swings from folded to open, in degrees about the shield's up. The browser's LEAVES, mirrored by the change of axes.
SWING = dict(LeafR=183., LeafL=-198., TipR=-178., TipL=164.)
swap = lambda v: np.stack([v[..., 2], v[..., 0], v[..., 1]], -1)   # across, up, out  to  out, across, up
turn = lambda a: np.array([[np.cos(a), -np.sin(a), 0], [np.sin(a), np.cos(a), 0], [0, 0, 1.]])

def load():
    s = json.loads((SOURCE / 'parts.json').read_text()); s['index'] = {x['name']: i for i, x in enumerate(s['surfaces'])}
    s['hinge'] = {n: (h['parent'], swap(np.array(h['at'], float)) * SHIELD) for n, h in s['hinges'].items()}; return s

def finish(V, F, U, M, crease, fill, fine, piece, size):
    """Rounds one part. loose is when the point lights, wear is how far it stands proud."""
    V, F, U, M, ex, hard = refine(V, F, U, M, crease, np.stack([fill, proud(V, F)], 1), fine); return dict(V=V, F=F, U=U, M=M, fill=ex[:, 0], wear=ex[:, 1], hard=hard, piece=piece, size=size)
def browser(src, fine):
    out = []
    for p in src['parts']:
        V = swap(np.array(p['pos']).reshape(-1, 3)) * (100. if p['piece'] == 'Quiver' else SHIELD); tri = np.array(p['tri']).reshape(-1, 3); size = float(np.linalg.norm(np.ptp(V, 0))); keep = [i for i, t in enumerate(tri) if np.linalg.norm(np.cross(V[t[1]] - V[t[0]], V[t[2]] - V[t[0]])) > 1e-7]
        F, U, M = quads(tri[keep], np.array(p['uv']).reshape(-1, 3, 2)[keep], np.array(p['mat'])[keep]); out.append(finish(V, F, U, M, max(p['crease'], 62) if p['crease'] > 30 else 35, np.array(p['fill']), fine and p['fine'] and len(tri) > 90 and size > 7.5, p['piece'], size))
    return out

# ---------------------------------------------------------------- the forearm bracket
def grid(G, N, thick, mat, edge, closed, crease, fine, piece, lip=1.5):
    """A plate from rows of points, solid, with a raised border. Columns wrap when it goes all the way round."""
    r, c = G.shape[:2]; lift = np.ones((r, c)); lift[[1, -2]] = lip; lift[[0, -1]] = .75
    if not closed: lift[1:-1, [1, -2]] = lip; lift[:, [0, -1]] = .75
    top = G + N * (thick * lift)[..., None]; V = np.vstack([top.reshape(-1, 3), G.reshape(-1, 3)]); k = r * c; at_ = lambda i, j: i * c + j % c; F, U, M = [], [], []; n = c if closed else c - 1
    u = np.cumsum(np.pad(np.linalg.norm(np.diff(G[r // 2], axis=0), axis=1), (1, 0))) / 100; u = np.append(u, 2 * u[-1] - u[-2]); v = np.cumsum(np.pad(np.linalg.norm(np.diff(G[:, c // 2], axis=0), axis=1), (1, 0))) / 100
    for i in range(r - 1):
        for j in range(n):
            q = [(i, j), (i, j + 1), (i + 1, j + 1), (i + 1, j)]; m = edge if i in (0, r - 2) or (not closed and j in (0, n - 1)) else mat
            F.append(tuple(at_(*x) for x in q)); F.append(tuple(k + at_(*x) for x in q[::-1])); uv = [(u[x[1]], v[x[0]]) for x in q]; U += [uv, uv[::-1]]; M += [m, m]
    rims = [[(0, j) for j in range(n + 1)], [(r - 1, j) for j in range(n, -1, -1)]] + ([] if closed else [[(i, c - 1) for i in range(r)], [(i, 0) for i in range(r - 1, -1, -1)]])
    for line in rims:
        for a, b in zip(line, line[1:]): F.append((at_(*b), at_(*a), k + at_(*a), k + at_(*b))); U.append([(0, 0), (.01, 0), (.01, .004), (0, .004)]); M.append(edge)
    F = [f if np.cross(top[0, 1] - top[0, 0], top[1, 0] - top[0, 0]) @ N[0, 0] > 0 else f[::-1] for f in F]; return finish(V, F, U, M, crease, np.zeros(len(V)), fine, piece, 9.)
def turned(profile, mat, sides, piece, off=(0, 0, 0), crease=40):
    """Lathed along +X: (x, radius) from the back to the front."""
    a = np.arange(sides) * 2 * np.pi / sides; P = np.array([[(x, np.cos(t) * r, np.sin(t) * r) for t in a] for x, r in profile]) + off; V = np.vstack([P.reshape(-1, 3), P[0].mean(0), P[-1].mean(0)]); n = len(profile); at_ = lambda i, j: i * sides + j % sides
    F = [(at_(i, j), at_(i, j + 1), at_(i + 1, j + 1), at_(i + 1, j)) for i in range(n - 1) for j in range(sides)]; U = [[(j / sides * .05, i * .004), ((j + 1) / sides * .05, i * .004), ((j + 1) / sides * .05, (i + 1) * .004), (j / sides * .05, (i + 1) * .004)] for i in range(n - 1) for j in range(sides)]
    F += [(len(V) - 2, at_(0, j + 1), at_(0, j)) for j in range(sides)] + [(len(V) - 1, at_(n - 1, j), at_(n - 1, j + 1)) for j in range(sides)]; U += [[(0, 0), (.01, 0), (0, .01)]] * (2 * sides); F = [f[::-1] for f in F] if np.cross(P[0, 1] - P[0, 0], P[1, 0] - P[0, 0]) @ (P[0, 0] - P[0].mean(0)) < 0 else F
    return finish(V, F, U, [mat] * len(F), crease, np.zeros(len(V)), False, piece, 2 * max(r for _, r in profile))
def coil(piece, mat, radius, wire, turns, length, rows=44, sides=6):
    """The post's spring. Stretching the strut opens it as a real one would."""
    t = np.linspace(0, 1, rows + 1); a = t * turns * 2 * np.pi; C = np.stack([wire + t * (length - 2 * wire), np.cos(a) * radius, np.sin(a) * radius], 1); T = np.gradient(C, axis=0); T /= np.linalg.norm(T, axis=1, keepdims=True); R = C * (0, 1 / radius, 1 / radius); S = np.cross(T, R); b = np.arange(sides) * 2 * np.pi / sides
    P = C[:, None] + wire * (np.cos(b)[None, :, None] * R[:, None] + np.sin(b)[None, :, None] * S[:, None]); V = P.reshape(-1, 3); at_ = lambda i, j: i * sides + j % sides; F = [(at_(i, j), at_(i + 1, j), at_(i + 1, j + 1), at_(i, j + 1)) for i in range(rows) for j in range(sides)]
    f = V[list(F[0])]; F = F if np.cross(f[1] - f[0], f[2] - f[0]) @ (f.mean(0) - C[0]) > 0 else [q[::-1] for q in F]; return finish(V, F, [[(0, 0), (.004, 0), (.004, .002), (0, .002)]] * len(F), [mat] * len(F), 75, np.zeros(len(V)), False, piece, 2.)
def mount(fit):
    """The bracket's frame on the bind pose, in scene space: columns are out, across, up (towards the elbow), then the origin on the bone line."""
    e, ax, A, back, L = fit.axes('l'); M = np.eye(4); M[:3, 0], M[:3, 1], M[:3, 2], M[:3, 3] = A, np.cross(-ax, A), -ax, e + ax * SEAT; return M, L
def bracket(src, fit, fine):
    m = src['index']; M, _ = mount(fit); e, ax, A, back, L = fit.axes('l'); I = np.linalg.inv(M)
    def on(k, deg, lift):
        k, deg = np.broadcast_arrays(np.asarray(k, float), np.asarray(deg, float)); a = np.radians(deg); r = lookup(fit.sleeve['l'], k.ravel() - 2, deg.ravel() / 10, True).reshape(k.shape) + lift; return (e + ax * k[..., None] + (A * np.cos(a)[..., None] + back * np.sin(a)[..., None]) * r[..., None]) @ I[:3, :3].T + I[:3, 3], (A * np.cos(a)[..., None] + back * np.sin(a)[..., None]) @ I[:3, :3].T
    out = []; C = 20 if fine else 14
    for k in (SEAT - 4., SEAT + 4.):
        kk, dd = np.meshgrid(k + np.array((-1.1, -.85, 0, .85, 1.1)), np.arange(C) * 360 / C, indexing='ij'); out.append(grid(*on(kk, dd, .16), .2, m['leather'], m['leatherDark'], True, 70, fine, 'Bracket'))
        for d in (112, 248): P, N = on(k, d, .42); out.append(frame_at(turned([(0, .95), (.22, .95), (.34, .7)], m['brass'], 4, 'Bracket', crease=30), P, N))
    kk, dd = np.meshgrid(SEAT + np.array((-5.4, -5., -3., 0, 3., 5., 5.4)), np.array((-56, -51, -34, -17, 0, 17, 34, 51, 56.)), indexing='ij'); dd = dd * (1 - .022 * (kk - SEAT) ** 2 / 2); out.append(grid(*on(kk, dd, .5), .34, m['verdigris'], m['brass'], False, 70, fine, 'Bracket'))
    for k in (-4., 4.):
        for d in (-31, 31): P, N = on(SEAT + k, d, .84); out.append(frame_at(turned([(0, .42), (.2, .36), (.3, .12)], m['steelDark'], 8, 'Bracket'), P, N))
    top = float(on(SEAT, 0, .7)[0][0]); out.append(turned([(top - .3, 2.1), (top + .25, 2.1), (top + .5, 1.8), (RIM, 1.5), (RIM + .1, 1.3), (RIM - .2, 1.05)], m['brass'], 18, 'Bracket')); out.append(turned([(top, 2.45), (top + .22, 2.45), (top + .3, 2.3)], m['oxbloodHide'], 18, 'Bracket')); return out
def frame_at(p, P, N): z = np.array((0, 0, 1.)); y = np.cross(z, N); y /= np.linalg.norm(y); R = np.stack([N, y, np.cross(N, y)], 1); p['V'] = p['V'] @ R.T + P; return p
def strut(src, fine):
    m = src['index']; return [turned([(-.35, .75), (0, 1.0), (.2, .62), (STRUT - .2, .62), (STRUT, 1.0), (STRUT + .3, .8)], m['steelDark'], 14 if fine else 8, 'Strut'), coil('Strut', m['copper'], .88, .2, 3.5, STRUT, 44 if fine else 24, 6 if fine else 4)]
def grip(src, fine):
    m = src['index']; n = 10 if fine else 6; up = np.array(((0, 0, -1.), (0, 1, 0), (1, 0, 0))); out = []
    for z in (-5.2, 5.2): out.append(turned([(-.5, .55), (.4, .62), (1.2, .42), (GRIP - 1.2, .42), (GRIP - .3, .85), (GRIP, .85)], m['brass'], n, 'Grip', (0, 0, z)))
    for p in (turned([(-6.1, .5), (-5.8, .8), (-4.4, .8), (4.4, .8), (5.8, .8), (6.1, .5)], m['steelDark'], n, 'Grip'), turned([(-4.3, .9), *((-4.1 + k * .68, 1.12 if k % 2 else .96) for k in range(13)), (4.3, .9)], m['leather'], n + 2, 'Grip', crease=75)): p['V'] = p['V'] @ up.T; p['size'] = 11.; out.append(p)
    return out

# ---------------------------------------------------------------- joining, shade and detail levels
def join(parts):
    V, F, U, M, L, E, H, n = [], [], [], [], [], [], [], 0
    for p in parts: V.append(p['V']); F += [tuple(int(i) + n for i in f) for f in p['F']]; U += p['U']; M += p['M']; L.append(p['fill']); E.append(p['wear']); H += [(a + n, b + n) for a, b in p['hard']]; n += len(p['V'])
    return dict(V=np.vstack(V), F=F, U=U, M=M, fill=np.concatenate(L), wear=np.concatenate(E), hard=H)
def stand(src, name, amount=1.):
    """A shield piece's place relative to the middle plate. amount 0 is folded, 1 is open."""
    if name not in src['hinge']: return np.eye(3), np.zeros(3)
    parent, at_ = src['hinge'][name]; R, T = stand(src, parent, amount); return R @ turn(np.radians(SWING[name] * amount)), T + R @ at_
def shade(V, F, N, trees, rays=32, far=4.):
    k = np.arange(rays) + .5; z = np.sqrt(1 - k / rays); r = np.sqrt(k / rays); t = k * 2.399963; D = np.stack([r * np.cos(t), r * np.sin(t), z], 1); out = np.ones(len(V))
    for i, (p, n) in enumerate(zip(V, N)):
        a = np.cross(n, (1, 0, 0) if abs(n[0]) < .8 else (0, 1, 0)); a /= max(np.linalg.norm(a), 1e-9); o = Vector(p + n * .03); hit = 0.
        for q in D @ np.stack([a, np.cross(n, a), n]): h = min((x[3] for x in (b.ray_cast(o, Vector(q), far) for b in trees) if x[3] is not None), default=None); hit += 0 if h is None else 1 - h / far
        out[i] = 1 - hit / rays
    return np.clip(out, 0, 1) ** 1.25
def fan(F): return [(f[0], f[i], f[i + 1]) for f in F for i in range(1, len(f) - 1)]
def BVH(V, F): from mathutils.bvhtree import BVHTree; return BVHTree.FromPolygons(V.tolist(), fan(F))
def object_(name, d, ao):
    me = bpy.data.meshes.new(name); me.from_pydata(d['V'].tolist(), [], d['F']); o = bpy.data.objects.new(name, me); bpy.context.scene.collection.objects.link(o); me.polygons.foreach_set('use_smooth', [True] * len(me.polygons)); hard = {tuple(sorted(e)) for e in d['hard']}; me.attributes.new('sharp_edge', 'BOOLEAN', 'EDGE').data.foreach_set('value', [tuple(sorted(e.vertices)) in hard for e in me.edges]); me.update()
    loops = [v for f in d['F'] for v in f]; idx = np.repeat(d['M'], [len(f) for f in d['F']]); uv = np.array([q for f in d['U'] for q in f]) / TILE
    for n, a in (('Detail', uv), ('Palette', np.stack([(idx + .5) / SLOTS, d['fill'][loops]], 1)), ('Shade', np.stack([ao[loops], d['wear'][loops]], 1))): me.uv_layers.new(name=n).data.foreach_set('uv', a.astype(np.float32).ravel())
    return o
def apply(o, kind, **props): bpy.ops.object.select_all(action='DESELECT'); o.select_set(True); bpy.context.view_layer.objects.active = o; m = o.modifiers.new('m', kind); [setattr(m, k, v) for k, v in props.items()]; bpy.ops.object.modifier_apply(modifier='m')
def corners(o):
    """Flat arrays ready for Unreal: one vertex for every different corner. Y turns over, which also turns the winding, as the importers here expect."""
    me = o.data; n = len(me.loops); idx, nrm = np.empty(n, np.int32), np.empty(n * 3, np.float32); me.loops.foreach_get('vertex_index', idx); me.corner_normals.foreach_get('vector', nrm); P = points(me)[idx]; U = []
    for l in me.uv_layers: u = np.empty(n * 2, np.float32); l.data.foreach_get('uv', u); U.append(u.reshape(-1, 2))
    U = np.hstack(U); U[:, 2] = (np.clip(np.floor(U[:, 2] * SLOTS), 0, SLOTS - 1) + .5) / SLOTS; U[:, 3:] = np.clip(U[:, 3:], 0, 1)  # thinning a mesh pushes masks past their ends
    A = np.hstack([P * (1, -1, 1), nrm.reshape(-1, 3) * (1, -1, 1), U]).astype(np.float32).round(5) + 0.; A, back = np.unique(A, axis=0, return_inverse=True); T = back.reshape(-1, 3); area = np.linalg.norm(np.cross(A[T[:, 1], :3] - A[T[:, 0], :3], A[T[:, 2], :3] - A[T[:, 0], :3]), axis=1); return A, T[area > 1e-6]

def sheets():
    """Periodic detail, six centimetres to a repeat. Detail: R fibre, G worked metal, B leather pores, A broad mottle. Slope: R fibre across, G and B metal, A leather."""
    N = 1024; rng = np.random.default_rng(23); fy, fx = np.meshgrid(np.fft.fftfreq(N) * N, np.fft.fftfreq(N) * N, indexing='ij')
    def band(sx, sy, lo=0.): s = np.fft.fft2(rng.standard_normal((N, N))) * np.exp(-(fx / sx) ** 2 - (fy / sy) ** 2) * (1 - np.exp(-(fx ** 2 + fy ** 2) / max(lo, 1e-3) ** 2)); a = np.fft.ifft2(s).real; return a / a.std()
    squash = lambda a: .5 + .5 * np.tanh(a * .75); enc = lambda a, k: np.clip(.5 + a * k, 0, 1); gx, gy = lambda a: np.roll(a, -1, 1) - np.roll(a, 1, 1), lambda a: np.roll(a, -1, 0) - np.roll(a, 1, 0)
    fibre = band(150, 3, 8) * .7 + band(46, 2, 4) * .6; line = np.abs(band(3, 220, 1)); scratch = np.clip(line - 2.1, 0, 1.2) * np.clip(band(5, 5, 1), 0, 2); metal = band(22, 22, 7) * .55 + band(130, 130, 60) * .3 - scratch * .8
    p = rng.random((1500, 2)) * N; near = np.full((2, N, N), 1e9, np.float32); yy, xx = np.mgrid[0:N, 0:N].astype(np.float32)
    for q in p:  # cell borders make the pores and creases of worked hide
        y0, x0 = int(q[0]), int(q[1]); w = 64; ys, xs = np.arange(y0 - w, y0 + w) % N, np.arange(x0 - w, x0 + w) % N; d = np.hypot(*(np.meshgrid(np.arange(y0 - w, y0 + w) - q[0], np.arange(x0 - w, x0 + w) - q[1], indexing='ij'))).astype(np.float32); s = np.ix_(ys, xs); a, b = near[0][s], near[1][s]; near[1][s] = np.where(d < a, a, np.minimum(b, d)); near[0][s] = np.minimum(a, d)
    hide = smooth(0, 7, near[1] - near[0]) * 1.6 - .8 + band(90, 90, 30) * .25; mottle = band(5, 5, 1) * .8 + band(20, 20, 7) * .45
    TEX.mkdir(parents=True, exist_ok=True); write4(TEX / 'T_Armory_Detail.png', np.dstack([squash(fibre), squash(metal), squash(hide), squash(mottle)])); write4(TEX / 'T_Armory_Slope.png', np.dstack([enc(-gx(fibre), .35), enc(-gx(metal), .8), enc(-gy(metal), .8), enc(-gx(hide) - gy(hide), .9)]))
def palette_rows(src):
    """One column for each surface. Rows from the top: colour as its square root; metal, roughness, glow; how much fibre, metal and hide it shows; how readily it rubs bare, greens, and shows twisted cord."""
    A = np.zeros((4, SLOTS, 4)); A[..., 3] = 1
    for i, s in enumerate(src['surfaces']):
        k = s['kind']; shell_ = s['name'].startswith('verdigris'); glass = s['name'] == 'conduit'; A[0, i, :3] = np.sqrt([s['r'], s['g'], s['b']]); A[1, i, :3] = s['metal'], s['rough'], s['glow'] / 4
        A[2, i, :3] = (k in (2, 4, 6)) * (.9 if k != 6 else .55), (k == 3) * 1., (k == 1) * 1.; A[3, i, :3] = (k == 3) * (.9 if shell_ else 1) + (k == 1) * .12, (k == 3) * (.35 if shell_ else .8 if s['name'] in ('brass', 'copper') else 0), k == 7
    return A

def levels(src, fit):
    """Parts for each level of detail. The second drops what cannot be seen at seven metres, the third is thinned by Blender later."""
    near = browser(src, True) + bracket(src, fit, True) + strut(src, True) + grip(src, True); far = browser(src, False) + bracket(src, fit, False) + strut(src, False) + grip(src, False); return near, [p for p in far if p['size'] > (2.1 if p['piece'] == 'Quiver' else 1.9) and len(p['F']) > 7]
def main(a):
    src = load()
    if 'sheets' in a: reset(); sheets(); write4(TEX / 'T_Armory_Palette.png', palette_rows(src)[::-1])
    if 'mesh' not in a: return
    body = load_body(); fit = Fit(body, json.loads((FITTING / 'parts.json').read_text())); near, far = levels(src, fit); M, L = mount(fit); MESH.mkdir(parents=True, exist_ok=True); U = M.copy(); U[1] *= -1
    table = dict(units='cm, Unreal axes', tile=TILE, slots=SLOTS, strut=STRUT, grip=GRIP, rim=RIM, forearm=round(float(L), 3), seat=SEAT, mount=dict(at=U[:3, 3].round(3).tolist(), out=U[:3, 0].round(4).tolist(), up=U[:3, 2].round(4).tolist()), hinges={n: dict(parent=p, at=(h * (1, -1, 1)).round(4).tolist(), swing=-SWING[n]) for n, (p, h) in src['hinge'].items()}, pieces={}); digest = hashlib.sha256()
    for level, parts in enumerate((near, far)):
        joined = {n: join([p for p in parts if p['piece'] == n]) for n in PIECES}
        placed = {n: (lambda RT: d['V'] @ RT[0].T + RT[1])(stand(src, n)) for n, d in joined.items() if n in ('Plate', *SWING)}  # the open shield shades itself
        for n, d in joined.items():
            V = placed.get(n, d['V']); reset(); me = bpy.data.meshes.new('t'); me.from_pydata(V.tolist(), [], d['F']); N = np.empty(len(me.vertices) * 3, np.float32); me.vertex_normals.foreach_get('vector', N); trees = [BVH(placed[q], joined[q]['F']) for q in placed] if n in placed else [BVH(V, d['F'])]; ao = shade(V, d['F'], N.reshape(-1, 3), trees)
            o = object_(n, d, ao); apply(o, 'TRIANGULATE')
            for lod in ((0,) if level == 0 else (1, 2)):
                if lod == 2: apply(o, 'DECIMATE', ratio=.3 if n in ('Quiver', 'Plate') else .36); apply(o, 'TRIANGULATE')
                A, T = corners(o); blob = struct.pack('<4sII', b'ARM1', len(A), len(T)) + A.astype('<f4').tobytes() + T.astype('<u4').tobytes(); (MESH / f'{n}.lod{lod}.arm').write_bytes(blob); digest.update(blob); table['pieces'].setdefault(n, []).append(dict(triangles=len(T), vertices=len(A), min=A[:, :3].min(0).round(2).tolist(), max=A[:, :3].max(0).round(2).tolist()))
    table['sha256'] = digest.hexdigest(); (MESH / 'armory.json').write_text(json.dumps(table, indent=1))
    for n, q in table['pieces'].items(): print(f'{n:8}', [x['triangles'] for x in q], q[0]['min'], q[0]['max'])
    print('shield', [sum(table['pieces'][n][i]['triangles'] for n in PIECES[:-1]) for i in range(3)], 'mount', table['mount'], table['sha256'][:12])
if __name__ == '__main__': main(args() or ['sheets', 'mesh'])
