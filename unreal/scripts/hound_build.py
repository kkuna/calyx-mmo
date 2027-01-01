"""Cuts the intact Scrap-Hound into rigid, hinged parts. Run with Blender's Python (numpy) or Blender itself:
  python scripts/hound_build.py            -> assets/hound/work/parts_hi.npz + pivots
Everything is in "hound space": centimetres, +X nose, +Y left, +Z up, floor at 0 (hound_import.py mirrors Y for Unreal)."""
import json, math, os, struct, sys
import numpy as np

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
A = os.path.join(ROOT, 'assets', 'hound'); WORK = os.path.join(A, 'work')
S = 305.0                 # source units to centimetres
YAW = math.radians(1.95)  # the generated spine points slightly off axis
FLOOR = -0.2690           # mean sole height in source units
HEAD_CUT = [(.40, .2130), (.19, .2150), (.14, .2450), (.10, .2620), (-.1, .2680)]   # z, x: everything in front is skull
BODY_CUT = [(.40, .1700), (.20, .1700), (.14, .1850), (.05, .2000), (-.1, .2000)]   # everything behind stays chest
JAW_LINE = [(.2826, .1385), (.3465, .1330), (.3660, .1205), (.4800, .1040), (.6, .1000)]   # x, z: everything below is lower jaw
PLATE = [(-.036, .292), (.143, .285), (.178, .262), (.170, .205), (.146, .191), (.075, .172), (-.002, .155), (-.030, .162)]  # back plate outline, side view
TAIL = (-.2727, -.3590, -.4236)
SPRING = ((.306, .2417), (.4075, .2170), .0232)   # coil axis x,z ends and clearing radius
# Bearings found by circle voting on the mesh: x, y, z, radius
LEGS = {
    'FL': dict(s=1, cut=.050, x=(.02, .32), hip=(.144, .104, .122, .029), top=.178, knee=(.194, .0931, -.026, .026), ankle=(.230, .1113, -.178, .023)),
    'FR': dict(s=-1, cut=.0845, x=(.02, .32), hip=(.134, -.132, .116, .029), top=.172, knee=(.186, -.1285, -.032, .027), ankle=(.226, -.1616, -.182, .024)),
    'BL': dict(s=1, cut=.0455, x=(-.34, -.02), hip=(-.154, .118, .120, .031), top=.195, knee=(-.186, .130, -.034, .023), ankle=(-.172, .1646, -.190, .024)),
    'BR': dict(s=-1, cut=.0245, x=(-.34, -.02), hip=(-.210, -.082, .114, .031), top=.190, knee=(-.274, -.0569, -.038, .022), ankle=(-.240, -.0747, -.194, .023)),
}


def load_glb(path):
    b = open(path, 'rb').read(); n = struct.unpack('<I', b[12:16])[0]; j = json.loads(b[20:20 + n]); blob = b[28 + n:]
    os.makedirs(WORK, exist_ok=True); os.makedirs(os.path.join(A, 'export'), exist_ok=True)
    for im, name in zip(j['images'], ('T_Hound_Color', 'T_Hound_ORM', 'T_Hound_Normal')):
        v = j['bufferViews'][im['bufferView']]
        open(os.path.join(A, 'export', name + ('.png' if 'png' in im['mimeType'] else '.jpg')), 'wb').write(blob[v['byteOffset']:v['byteOffset'] + v['byteLength']])
    types = {5120: np.int8, 5121: np.uint8, 5122: np.int16, 5123: np.uint16, 5125: np.uint32, 5126: np.float32}

    def acc(i):
        a = j['accessors'][i]; v = j['bufferViews'][a['bufferView']]; t = np.dtype(types[a['componentType']]); k = {'SCALAR': 1, 'VEC2': 2, 'VEC3': 3, 'VEC4': 4}[a['type']]
        st = v.get('byteStride', t.itemsize * k); off = v['byteOffset'] + a.get('byteOffset', 0)
        raw = np.lib.stride_tricks.as_strided(np.frombuffer(blob, np.uint8, offset=off), (a['count'], t.itemsize * k), (st, 1))
        o = np.ascontiguousarray(raw).view(t).reshape(-1, k)
        if a.get('normalized'): o = np.maximum(o.astype(np.float32) / np.iinfo(t).max, -1)
        return o
    p = j['meshes'][0]['primitives'][0]; at = p['attributes']
    M = np.eye(4); ident = [n for n in j['nodes'] if 'mesh' in n][0]
    pos = acc(at['POSITION']).astype(np.float64); nor = acc(at['NORMAL']).astype(np.float64)
    pos = pos * np.array(ident.get('scale', [1, 1, 1])) + np.array(ident.get('translation', [0, 0, 0]))
    assert 'rotation' not in ident and 'matrix' not in ident
    uv = acc(at['TEXCOORD_0']).astype(np.float64)
    ext = j['textures'] and (j['materials'][0]['pbrMetallicRoughness']['baseColorTexture'].get('extensions') or {}).get('KHR_texture_transform')
    if ext: uv = uv * np.array(ext.get('scale', [1, 1])) + np.array(ext.get('offset', [0, 0]))
    zup = lambda v: np.stack([v[:, 0], -v[:, 2], v[:, 1]], 1)   # glTF Y up to Z up, same as Blender's importer
    return zup(pos), zup(nor), uv, acc(p['indices']).reshape(-1, 3).astype(np.int64)


def straighten(v, move=True):
    v = np.array(v, float); c, s = math.cos(YAW), math.sin(YAW); o = v.copy()
    o[..., 0], o[..., 1] = c * v[..., 0] - s * v[..., 1], s * v[..., 0] + c * v[..., 1]
    if move: o[..., 1] += .0008
    return o


def cm(v): v = straighten(v); v[..., 2] -= FLOOR; return v * S


def components(T, w, mask):
    """Connected component label for each masked face, over welded vertex ids."""
    f = w[T[mask]]; lab = np.arange(w.max() + 1)
    while True:
        m = np.minimum(np.minimum(lab[f[:, 0]], lab[f[:, 1]]), lab[f[:, 2]]); old = lab.copy()
        for k in range(3): np.minimum.at(lab, f[:, k], m)
        for _ in range(3): lab = lab[lab]
        if (lab == old).all(): break
    out = np.full(len(T), -1); out[mask] = lab[f[:, 0]]; return out


def inside(poly, x, z):
    r = np.zeros(len(x), bool); n = len(poly)
    for i in range(n):
        (x0, z0), (x1, z1) = poly[i], poly[(i + 1) % n]
        if z0 != z1: r ^= ((z0 > z) != (z1 > z)) & (x < (x1 - x0) * (z - z0) / (z1 - z0) + x0)
    return r


def segment():
    P, N, UV, T = load_glb(os.path.join(A, 'source', 'hound.glb'))
    _, w = np.unique(np.round(P * 1e5).astype(np.int64), axis=0, return_inverse=True); w = w.ravel()
    C = P[T].mean(1); x, y, z = C.T; label = np.full(len(T), 'Body', dtype='U12')
    for k, L in LEGS.items():
        m = (y * L['s'] > L['cut']) & (x > L['x'][0]) & (x < np.where(z < -.1, .40 if L['x'][1] > 0 else -.02, L['x'][1])) & (z < L['top']) & ((z < .02) | (np.abs(x - L['hip'][0]) < .092))
        comp = components(T, w, m); foot = m & (z < -.255); ids, n = np.unique(comp[foot], return_counts=True)
        leg = comp == ids[n.argmax()]; print(k, 'faces', leg.sum(), 'box', np.round(C[leg].min(0), 3), np.round(C[leg].max(0), 3))
        kx, _, kz, kr = L['knee']; ax, _, az, ar = L['ankle']
        label[leg] = k + '_Upper'
        label[leg & ((z < kz) | (np.hypot(x - kx, z - kz) < kr * 1.10))] = k + '_Lower'
        label[leg & ((z < az) | (np.hypot(x - ax, z - az) < ar * 1.10))] = k + '_Foot'
    b = label == 'Body'
    head = b & (x > np.interp(z, *np.array(sorted(HEAD_CUT)).T)); gone = b & ~head & (x > np.interp(z, *np.array(sorted(BODY_CUT)).T))
    label[head] = 'Head'; label[gone] = ''
    (x0, z0), (x1, z1), r = SPRING; d = np.array([x1 - x0, z1 - z0]); L2 = d @ d; t = ((x - x0) * d[0] + (z - z0) * d[1]) / L2
    yc = -.0008 - math.tan(YAW) * x
    rad = np.sqrt((x - x0 - t * d[0]) ** 2 + (z - z0 - t * d[1]) ** 2 + (y - yc) ** 2)
    label[head & (t > 0) & (t < 1) & (rad < r)] = ''
    label[(label == 'Head') & (x > JAW_LINE[0][0]) & (z < np.interp(x, *np.array(JAW_LINE).T))] = 'Jaw'
    label[(label == 'Body') & inside(PLATE, x, z)] = 'Plate'
    b = label == 'Body'
    for i, c in enumerate(TAIL): label[b & (x < c)] = f'Tail{i + 1}'
    # drop crumbs: every part keeps only components with a useful number of faces
    for k in np.unique(label):
        if not k: continue
        m = label == k; comp = components(T, w, m); ids, n = np.unique(comp[m], return_counts=True)
        small = np.isin(comp, ids[n < 500]) & m; label[small] = ''; print(f'{k:9s} faces {m.sum():7d} pieces {len(ids):3d} dropped {small.sum():5d} largest {np.sort(n)[::-1][:4]}')
    return P, N, UV, T, w, label



# ------------------------------------------------------------------ hand-built mechanics
# Each section is (positions, normals, uvs, triangles) keyed by material. Triangles wind counter-clockwise seen from outside.
class Part:
    def __init__(self, name, pivot): self.name, self.pivot, self.sec = name, np.array(pivot, float), {}
    def add(self, mat, p, n, uv, t):
        q = self.sec.setdefault(mat, [[], [], [], [], 0])
        q[0].append(np.asarray(p, float)); q[1].append(np.asarray(n, float)); q[2].append(np.asarray(uv, float)); q[3].append(np.asarray(t, int) + q[4]); q[4] += len(p)
    def arrays(self):
        return {m: (np.concatenate(q[0]), np.concatenate(q[1]), np.concatenate(q[2]), np.concatenate(q[3])) for m, q in self.sec.items()}


def frame(d):
    d = np.array(d, float); d /= np.linalg.norm(d); u = np.cross([0, 0, 1] if abs(d[2]) < .9 else [0, 1, 0], d); u /= np.linalg.norm(u); return d, u, np.cross(d, u)


def lathe(part, mat, origin, axis, prof, sides=40):
    """Turned piece: prof is [(distance along the axis, radius)], hard edges between segments."""
    d, u, v = frame(axis); o = np.array(origin, float); a = np.linspace(0, 2 * math.pi, sides + 1); ring = np.cos(a)[:, None] * u + np.sin(a)[:, None] * v
    for (h0, r0), (h1, r1) in zip(prof[:-1], prof[1:]):
        if h0 == h1 and r0 == r1: continue
        L = math.hypot(h1 - h0, r1 - r0); n = ring * ((h1 - h0) / L) - d * ((r1 - r0) / L)
        p = np.concatenate([o + d * h0 + ring * r0, o + d * h1 + ring * r1]); k = sides + 1
        uv = np.concatenate([np.stack([a * r0 / 20, np.full(k, h0 / 20 + r0 / 20)], 1), np.stack([a * r1 / 20, np.full(k, h1 / 20 + r1 / 20 + .01)], 1)])
        i = np.arange(sides); t = []
        if r0 > 1e-6: t.append(np.stack([i, i + 1, i + 1 + k], 1))
        if r1 > 1e-6: t.append(np.stack([i, i + 1 + k, i + k], 1))
        part.add(mat, p, np.concatenate([n, n]), uv, np.concatenate(t))


def tube(part, mat, path, r, sides=14, caps=True):
    path = np.array(path, float); n = len(path); r = np.broadcast_to(np.asarray(r, float), (n,)); tan = np.gradient(path, axis=0); tan /= np.linalg.norm(tan, axis=1)[:, None]
    _, u, _ = frame(tan[0]); a = np.linspace(0, 2 * math.pi, sides + 1); P, N, U = [], [], []; L = 0
    for i in range(n):
        u = u - tan[i] * (u @ tan[i]); u /= np.linalg.norm(u); v = np.cross(tan[i], u); ring = np.cos(a)[:, None] * u + np.sin(a)[:, None] * v
        if i: L += np.linalg.norm(path[i] - path[i - 1])
        P.append(path[i] + ring * r[i]); N.append(ring); U.append(np.stack([a * r[i] / 20, np.full(sides + 1, L / 20)], 1))
    k = sides + 1; t = [[i * k + j, i * k + j + 1, (i + 1) * k + j + 1] for i in range(n - 1) for j in range(sides)] + [[i * k + j, (i + 1) * k + j + 1, (i + 1) * k + j] for i in range(n - 1) for j in range(sides)]
    part.add(mat, np.concatenate(P), np.concatenate(N), np.concatenate(U), t)
    if caps:
        for i, s in ((0, -1), (n - 1, 1)):
            j = np.arange(sides); pts = np.concatenate([P[i], path[i][None]]); t = np.stack([np.full(sides, k), j, j + 1], 1)
            part.add(mat, pts, np.tile(tan[i] * s, (k + 1, 1)), np.zeros((k + 1, 2)) + pts[:, :2] / 20, t if s > 0 else t[:, ::-1])


def coil(a, b, r, wire, turns, steps=22, lead=.0):
    """Helix centre line from a to b with closed ground ends like a real compression spring."""
    a, b = np.array(a, float), np.array(b, float); d, u, v = frame(b - a); L = np.linalg.norm(b - a); n = int(turns * steps); out = []
    for i in range(n + 1):
        t = i / n; w = t * turns * 2 * math.pi
        k = np.interp(t * turns, [0, .8, turns - .8, turns], [0, wire * 1.9, L - wire * 1.9, L])   # dead coils at both ends
        out.append(a + d * k + u * math.cos(w) * r + v * math.sin(w) * r)
    return np.array(out)


def smooth(path, n=24):
    """Catmull-Rom through a few hand-placed points."""
    p = np.array(path, float); p = np.concatenate([[2 * p[0] - p[1]], p, [2 * p[-1] - p[-2]]]); out = []
    for i in range(1, len(p) - 2):
        for t in np.linspace(0, 1, n, endpoint=False): out.append(.5 * ((2 * p[i]) + (p[i + 1] - p[i - 1]) * t + (2 * p[i - 1] - 5 * p[i] + 4 * p[i + 1] - p[i + 2]) * t * t + (3 * p[i] - p[i - 1] - 3 * p[i + 1] + p[i + 2]) * t ** 3))
    return np.array(out + [p[-2]])


def bolt(part, c, axis, r, h=None): h = h or r * .8; lathe(part, 'Steel', c, axis, [(-h, r * 1.5), (h * .25, r * 1.5), (h * .4, r * 1.35), (h * .4, r), (h * 1.1, r * .95), (h * 1.3, r * .7), (h * 1.3, 0)], 6 if r < 2 else 24)


def drum(part, c, half, r, mat='Dark'):
    """Bearing core along Y. Fills the seam where two links meet."""
    c = np.array(c, float); e = min(1.0, half * .2); lathe(part, mat, c, (0, 1, 0), [(-half, 0), (-half, r - e), (-half + e, r), (half - e, r), (half, r - e), (half, 0)], 36)


# ------------------------------------------------------------------ assembly
BUDGET = {'Body': 70000, 'Head': 56000, 'Jaw': 22000, 'Plate': 14000, 'Tail1': 6000, 'Tail2': 4500, 'Tail3': 4500, 'Upper': 24000, 'Lower': 15000, 'Foot': 18000}
U = lambda x, y, z: np.array([x * S, y * S, (z - FLOOR) * S])      # straightened source units to centimetres


def boundary(pos, tris):
    """Open edge loops of a part, over welded positions, as ordered point lists."""
    _, w = np.unique(np.round(pos, 3), axis=0, return_inverse=True); w = w.ravel(); f = w[tris]; first = np.zeros(w.max() + 1, int); first[w] = np.arange(len(w))
    e = np.concatenate([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]]); e = e[e[:, 0] != e[:, 1]]; s = set(map(tuple, e)); nxt = {}
    for a, b in s:
        if (b, a) not in s: nxt.setdefault(b, []).append(a)          # cap runs against the surface's own direction
    loops = []
    while nxt:
        a = next(iter(nxt)); L = [a]
        while nxt.get(L[-1]):
            b = nxt[L[-1]].pop()
            if not nxt[L[-1]]: del nxt[L[-1]]
            if b == L[0]: break
            L.append(b)
            if b not in nxt: break
        if len(L) > 2: loops.append(pos[first[L]])
        else: nxt.pop(a, None)
    return loops


def cap(part, pos, tris, mat='Dark'):
    n = 0
    for L in boundary(pos, tris):
        c = L.mean(0); m = len(L); nrm = np.cross(L - c, np.roll(L, -1, 0) - c).sum(0); k = np.linalg.norm(nrm)
        if k < .05: continue
        i = np.arange(m); part.add(mat, np.concatenate([L, c[None]]), np.tile(nrm / k, (m + 1, 1)), np.concatenate([L, c[None]])[:, :2] / 20, np.stack([np.full(m, m), i, (i + 1) % m], 1)); n += 1
    return n


def build():
    P, N, UV, T, w, label = segment(); P, N = cm(P), straighten(N, False); N /= np.linalg.norm(N, axis=1)[:, None]
    # Straighten ragged cut edges onto the true cut surface.
    masters = {'Front': 'FR', 'Rear': 'BL'}; src = {k: k for k in ('Body', 'Head', 'Jaw', 'Plate', 'Tail1', 'Tail2', 'Tail3')}
    src.update({f'{a}{b}': f'{m}_{b}' for a, m in masters.items() for b in ('Upper', 'Lower', 'Foot')})
    jobs, hi = [], {}
    for name, lab in src.items():
        f = T[label == lab]; u, i = np.unique(f, return_inverse=True); i = i.reshape(-1, 3); p = P[u].copy()
        if name[:5] in ('Front', 'RearU', 'RearL', 'RearF'):
            L = LEGS[lab[:2]]; _, ww = np.unique(np.round(p, 3), axis=0, return_inverse=True); ff = ww.ravel()[i]
            e = np.concatenate([ff[:, [0, 1]], ff[:, [1, 2]], ff[:, [2, 0]]]); key = np.sort(e, 1); uq, cnt = np.unique(key, axis=0, return_counts=True); edge = np.isin(ww.ravel(), np.unique(uq[cnt == 1]))
            for j in ('knee', 'ankle'):
                c = cm(np.array([L[j][:3]]))[0]; r = L[j][3] * 1.10 * S; d = p - c; rr = np.hypot(d[:, 0], d[:, 2]); near = edge & (np.abs(rr - r) < 1.2) & (d[:, 2] > -r * .3 if 'Upper' not in name else True)
                p[near, 0], p[near, 2] = c[0] + d[near, 0] * r / rr[near], c[2] + d[near, 2] * r / rr[near]
            cy = cm(np.array([[L['hip'][0], L['cut'] * L['s'], L['hip'][2]]]))[0][1]; near = edge & (np.abs(p[:, 1] - cy) < 1.0); p[near, 1] = cy
        v = np.concatenate([p, N[u], UV[u]], 1).astype(np.float32); hi[name] = v
        open(os.path.join(WORK, name + '.hi'), 'wb').write(v.tobytes() + i.astype(np.uint32).tobytes())
        jobs.append(dict(name=name, vertices=len(v), indices=i.size, target=BUDGET.get(name) or BUDGET[name.replace('Front', '').replace('Rear', '')]))
    json.dump(jobs, open(os.path.join(WORK, 'simplify.json'), 'w'))
    import subprocess
    print(subprocess.run(['node', os.path.join(A, 'simplify.mjs'), WORK], check=True, capture_output=True, text=True).stdout)

    def atlas(name):
        t = np.fromfile(os.path.join(WORK, name + '.lo'), np.uint32).reshape(-1, 3).astype(int); u, i = np.unique(t, return_inverse=True); v = hi[name][u].astype(float); return v[:, :3], v[:, 3:6], v[:, 6:8], i.reshape(-1, 3)
    parts = {}

    def part(name, pivot, source=None, capped=True):
        q = parts[name] = Part(name, pivot)
        if source: a = atlas(source); q.add('Hound', *a); print(name, 'caps', cap(q, a[0], a[3]) if capped else 0)
        return q

    # Legs: two clean masters, each mirrored to the other side so the hips line up.
    hipx = {'Front': (.139, .119), 'Rear': (-.165, .1185)}
    for end, m in masters.items():
        L = LEGS[m]; J = {j: cm(np.array([L[j][:3]]))[0] for j in ('hip', 'knee', 'ankle')}; off = np.array([hipx[end][0] * S - J['hip'][0], 0, (hipx[end][1] - FLOOR) * S - J['hip'][2]])
        for side, want in (('L', 1), ('R', -1)):
            flip = want != L['s']; M = np.array([1, -1 if flip else 1, 1])
            for seg, piv in (('Upper', 'hip'), ('Lower', 'knee'), ('Foot', 'ankle')):
                v, n, uv, t = atlas(end + seg); v = v * M + off; n = n * M
                if flip: t = t[:, ::-1]
                pv = J[piv] * M + off; pv[1] = {'hip': cm(np.array([[L['hip'][0], L['cut'] * L['s'], 0]]))[0][1] * M[1]}.get(piv, pv[1])
                q = parts[f'{end}{side}_{seg}'] = Part(f'{end}{side}_{seg}', pv); q.add('Hound', v, n, uv, t); cap(q, v, t)
                if seg != 'Upper': drum(q, pv, 5.6 if seg == 'Lower' else 4.6, L[piv][3] * S * .93)
                if seg == 'Upper': lathe(q, 'Dark', pv + [0, want * 2.5, 0], (0, -want, 0), [(0, 0), (0, 10.6), (2.2, 10.6), (2.6, 10.2), (2.6, 0)], 40)

    b = part('Body', U(0, 0, 0) * [1, 1, 0] + [0, 0, U(0, 0, .125)[2]], 'Body')
    for end, (hx, hz) in hipx.items():                         # axles between chest or pelvis and each leg
        for s in (1, -1):
            y = abs(parts[f'{end}L_Upper'].pivot[1]); i0 = 7.0
            lathe(b, 'Steel', (hx * S, s * i0, (hz - FLOOR) * S), (0, s, 0), [(0, 0), (0, 11.6), (1.2, 12.2), (3.0, 12.2), (3.4, 11.6), (3.4, 9.4), (y - i0 - 1.4, 9.4), (y - i0 - 1.4, 10.4), (y - i0 - .2, 10.4), (y - i0 - .2, 0)], 44)
            for k in range(6): a = k * math.pi / 3 + .3; bolt(b, (hx * S + math.cos(a) * 10.6, s * (i0 + 3.3), (hz - FLOOR) * S + math.sin(a) * 10.6), (0, s, 0), .75)
    n0 = U(.176, 0, .147); nd = np.array([math.cos(math.radians(24)), 0, -math.sin(math.radians(24))])
    lathe(b, 'Dark', n0 - nd * 9, nd, [(0, 0), (0, 15.5), (3.5, 17.2), (6.5, 17.2), (7.2, 16.2), (7.2, 14.2), (4.5, 12.8), (4.5, 0)], 48)
    lathe(b, 'Steel', n0 - nd * 9, nd, [(6.4, 17.25), (6.4, 17.9), (8.2, 17.9), (8.8, 17.3), (8.8, 15.2), (7.0, 14.6)], 48)
    for k in range(10): a = k * math.pi / 5; _, uu, vv = frame(nd); bolt(b, n0 - nd * .2 + (uu * math.cos(a) + vv * math.sin(a)) * 16.5, nd, .7)
    # deck and ribs beneath the lifting back plate
    for k, x in enumerate(np.linspace(.012, .135, 6)):
        z0, top = .165 + x * .12, .232 + x * .18; hw = .046 + x * .09
        tube(b, 'Steel' if k % 2 else 'Dark', smooth([U(x, -hw, z0), U(x, -hw * .86, top - .012), U(x, 0, top), U(x, hw * .86, top - .012), U(x, hw, z0)], 8), 1.15, 10)
    lathe(b, 'Dark', U(-.03, 0, .175), U(.16, 0, .208) - U(-.03, 0, .175), [(0, 0), (0, 9), (3, 11.5), (54, 15), (58, 12), (58, 0)], 32)
    for s in (1, -1):
        for o, m in ((.016, 'Copper'), (.027, 'Copper'), (.037, 'Dark')): tube(b, m, smooth([U(-.02, s * o, .222 - o * .6), U(.05, s * (o + .004), .236 - o * .7), U(.11, s * o, .246 - o * .8), U(.155, s * o * .9, .238 - o * .9)], 10), .95, 10)
    ts = U(TAIL[0], 0, .1655)
    parts['Plate_'] = None; del parts['Plate_']
    part('Plate', U(-.022, 0, .178), 'Plate')

    tailz = (.1655, .1700, .1830)
    for i in range(3):
        q = part(f'Tail{i + 1}', U(TAIL[i], 0, tailz[i]), f'Tail{i + 1}'); lathe(q, 'Dark', q.pivot + [3.2, 0, 0], (-1, 0, 0), [(0, 0), (.5, 3.2), (2, 4.9), (4.4, 4.9), (6, 3.4), (6.4, 0)], 24)

    # Neck: flexible gaiter with armour sleeves borrowed from the tail, authored along +X from its base.
    NL = 34.0; q = parts['Neck'] = Part('Neck', n0); pr = [(-3, 0), (-3, 10)]
    for k in range(13): h = -1 + k * (NL + 1) / 13; pr += [(h, 11.6), (h + 1.3, 12.6), (h + 2.0, 11.4)]
    lathe(q, 'Rubber', n0, (1, 0, 0), pr + [(NL + 1, 9), (NL + 1, 0)], 40)
    v, n, uv, t = atlas('Tail2'); c = (v.min(0) + v.max(0)) / 2
    for k, (h, sc) in enumerate(((7.5, 2.15), (20.5, 2.0))):
        K = np.array([.80, sc, sc]); nn = n / K; nn /= np.linalg.norm(nn, axis=1)[:, None]; q.add('Hound', (v - c) * K + n0 + [h, 0, 0], nn, uv, t); cap(q, (v - c) * K + n0 + [h, 0, 0], t)
    for s in (1, -1):
        for o, r in ((0, 1.25), (1, 1.05), (2, .9)):
            a = math.radians(-14 - o * 13); y, z = math.cos(a) * (15.6 - o * .2), math.sin(a) * 15.6
            tube(q, 'Copper', smooth([n0 + [-5, s * y * .82, z * .9], n0 + [5, s * (y + 1.2), z - 1], n0 + [16, s * (y + 2.4), z - 2.2 - o], n0 + [27, s * (y + .8), z - .5], n0 + [NL + 3, s * y * .72, z * .8]], 10), r, 12)
        for h in (4.5, 27): lathe(q, 'Steel', n0 + [h, s * 16.2, -6.5], (1, 0, 0), [(0, 2.6), (0, 3.6), (2.4, 3.6), (2.4, 2.6)], 20)

    h0 = U(.236, 0, .180); q = part('Head', h0, 'Head')
    lathe(q, 'Steel', h0 + [-3.5, 0, 0], (1, 0, 0), [(0, 0), (0, 9.5), (1, 10.5), (5, 13.8), (8, 13.8), (8, 0)], 40)
    jp = U(.3050, 0, .1555); drum(q, jp + [0, 0, 0], 10.5, 4.6, 'Steel')
    sa, sb = U(SPRING[0][0] - .004, 0, SPRING[0][1] + .001), U(SPRING[1][0] + .006, 0, SPRING[1][1] - .0015); sy = np.array([0, -(.0008 + 0), 0])
    sd = (sb - sa) / np.linalg.norm(sb - sa); SL = float(np.linalg.norm(sb - sa))
    lathe(q, 'Dark', sa - sd * 5, sd, [(0, 0), (0, 5.2), (4.2, 7.2), (6.0, 7.2), (6.0, 5.2), (4.8, 5.0), (4.8, 0)], 32)                     # brow cup
    lathe(q, 'Dark', sb + sd * 1.5, -sd, [(0, 0), (0, 6.4), (2.2, 6.4), (2.6, 5.8), (2.6, 2.6), (7.5, 2.4), (7.9, 1.9), (7.9, 0)], 32)      # seat and guide pin
    eyes = [U(.3715, straighten([.3715, y, 0])[1], z) for y, z in ((.0811, .2016), (-.1034, .2034))]

    jaw = part('Jaw', jp, 'Jaw'); drum(jaw, jp, 9.4, 6.2);
    for s in (1, -1):
        bolt(jaw, jp + [0, s * 11.4, 0], (0, s, 0), 3.0, 1.6)
        arm = [jp + [0, s * 10.4, 0], jp + [-1.5, s * 10.8, -4.5], jp + [-2.5, s * 10.6, -9.5]]; tube(jaw, 'Steel', smooth(arm, 6), [3.4] * 12 + [3.0], 12)

    # Both springs run along +X from the brow cup so the game can compress them by scaling X.
    o, e = np.zeros(3), np.array([1.0, 0, 0])
    q = parts['Spring'] = Part('Spring', o); tube(q, 'Spring', coil(e * 1.3, e * (SL - 2.6), 5.35, 1.32, 7.6), 1.32, 16); lathe(q, 'Steel', e * (SL - 2.0), e, [(0, 0), (0, 6.6), (1.2, 6.6), (1.2, 0)], 32)
    q = parts['SpringStub'] = Part('SpringStub', o); c = coil(e * 1.3, e * 9.0, 5.35, 1.32, 2.0); end = c[-1]
    c = np.concatenate([c, smooth([end, end + [1.6, 1.4, 1.8], end + [5, 1.0, 4.4]], 8)[1:]]); tube(q, 'Spring', c, np.append(np.full(len(c) - 1, 1.32), .5), 14)
    q = parts['Eye'] = Part('Eye', eyes[0]); pr = [(0, 4.1)] + [(1.25 * math.sin(a), 4.1 * math.cos(a)) for a in np.linspace(.1, math.pi / 2, 8)]; lathe(q, 'Eye', eyes[0], (1, 0, 0), pr, 36)
    for m in q.sec.values(): m[1] = [np.array([(p - eyes[0] + [3.2, 0, 0]) / np.linalg.norm(p - eyes[0] + [3.2, 0, 0]) for p in a]) for a in m[0]]; m[2] = [np.stack([.5 - (a[:, 1] - eyes[0][1]) / 8.2, .5 - (a[:, 2] - eyes[0][2]) / 8.2], 1) for a in m[0]]
    q = parts['PistonSleeve'] = Part('PistonSleeve', (0, 0, 0)); lathe(q, 'Dark', (0, 0, 0), (1, 0, 0), [(-2.2, 0), (-2.2, 1.8), (-1.6, 2.5), (1.8, 2.5), (2.6, 2.1), (3, 2.1), (19, 2.1), (19, 2.5), (20.5, 2.5), (20.5, 1.2), (20.5, 0)], 24)
    q = parts['PistonRod'] = Part('PistonRod', (0, 0, 0)); lathe(q, 'Steel', (0, 0, 0), (1, 0, 0), [(-2, 0), (-2, 1.6), (-1.4, 2.1), (1.4, 2.1), (2, 1.25), (22, 1.25), (22, 0)], 20)
    q = parts['Spark'] = Part('Spark', (0, 0, 0)); tube(q, 'Spark', [(-.5, 0, 0), (-.35, 0, 0), (.35, 0, 0), (.5, 0, 0)], [.02, .5, .35, .02], 6)

    # ---- write: one little-endian binary plus a manifest. Y is mirrored for Unreal, which also turns the winding.
    blob = bytearray(); man = dict(units='cm', axes='+X nose, +Y right, +Z up (Unreal)', parts={}, eyes=[(e * [1, -1, 1]).round(3).tolist() for e in eyes], springAt=(sa * [1, -1, 1]).round(3).tolist(), springLength=round(SL, 3), springDir=(sd * [1, -1, 1]).round(5).tolist(), neckLength=NL)
    for name, q in parts.items():
        e = man['parts'][name] = dict(pivot=(q.pivot * [1, -1, 1]).round(3).tolist(), sections=[]); lo, hi_ = np.full(3, 1e9), np.full(3, -1e9); tot = 0
        for mat, (p, n, uv, t) in q.arrays().items():
            keep = (t[:, 0] != t[:, 1]) & (t[:, 1] != t[:, 2]) & (t[:, 0] != t[:, 2]); t = t[keep]
            p = (p - q.pivot) * [1, -1, 1]; n = n * [1, -1, 1]; n = n / np.maximum(np.linalg.norm(n, axis=1), 1e-9)[:, None]
            s = dict(material=mat, vertices=len(p), triangles=len(t), offset=len(blob)); blob += np.concatenate([p, n, uv], 1).astype('<f4').tobytes() + t.astype('<u4').tobytes()
            e['sections'].append(s); lo, hi_ = np.minimum(lo, p.min(0)), np.maximum(hi_, p.max(0)); tot += len(t)
        e['min'], e['max'], e['triangles'] = lo.round(2).tolist(), hi_.round(2).tolist(), tot; print(f"{name:14s} {tot:7d} tris pivot {e['pivot']} box {e['min']} {e['max']}")
    man['triangles'] = sum(e['triangles'] for e in man['parts'].values()); open(os.path.join(A, 'export', 'hound_parts.bin'), 'wb').write(blob)
    json.dump(man, open(os.path.join(A, 'export', 'hound_parts.json'), 'w'), indent=1); print('TOTAL', man['triangles'], 'bytes', len(blob))


if __name__ == '__main__':
    build()
