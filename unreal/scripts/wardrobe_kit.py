"""Shared pieces for the wardrobe scripts. Plain numpy, run with Blender's own Python and without Blender:

"C:/Program Files/Blender Foundation/Blender 5.3/5.3/python/bin/python.exe" scripts/wardrobe_build.py

Scene space is the other Seeker scripts': centimetres, +X her left, facing -Y, Z up. Unreal turns Y over on import.
"""
from functools import lru_cache
import json, os, struct, sys, types, zlib
from pathlib import Path
import numpy as np
sys.dont_write_bytecode = True
ROOT = Path(__file__).resolve().parents[1]
ART = ROOT / 'assets/wardrobe'; OUT, WORK, QA = ART / 'import', ART / 'work', ART / 'qa'
REF = json.loads((ROOT / 'assets/seeker/source/manny_refpose.json').read_text())
NAMES = [b['name'] for b in REF]; J = {n: i for i, n in enumerate(NAMES)}

def smooth(a, b, x): t = np.clip((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)
def mix(a, b, t): return a + (b - a) * t
def unit(v): v = np.asarray(v, float); return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-12)
def at(name): x, y, z = REF[J[name]]['t']; return np.array((x, -y, z))

# ---------------------------------------------------------------- FBX, through Blender's two stand-alone modules
def _fbx():
    if 'io_scene_fbx' not in sys.modules:
        base = Path(os.environ.get('CALYX_FBX', Path(sys.executable).parents[2] / 'scripts/addons_core/io_scene_fbx'))
        if not (base / 'encode_bin.py').is_file(): raise SystemExit("Run this with Blender 5.3's own Python, or point CALYX_FBX at its io_scene_fbx folder.")
        m = types.ModuleType('io_scene_fbx'); m.__path__ = [str(base)]; sys.modules['io_scene_fbx'] = m
    from io_scene_fbx import encode_bin, parse_fbx
    return encode_bin, parse_fbx
def sub(e, name): return [c for c in e.elems if c.id == name]
def read_fbx(path): return dict(_read_fbx(str(path)))  # previews ask for the same files again and again
@lru_cache(24)
def _read_fbx(path):
    """Points, triangles, loop UVs by set, loop normals, face slots and weights of the one mesh in a file."""
    root, _ = _fbx()[1].parse(str(path)); ob = sub(root, b'Objects')[0]; g = sub(ob, b'Geometry')[0]; one = lambda e, n: np.array(sub(e, n)[0].props[0])
    P = one(g, b'Vertices').reshape(-1, 3); I = one(g, b'PolygonVertexIndex'); ends = np.nonzero(I < 0)[0]; I = np.where(I < 0, -I - 1, I)
    if not (np.diff(np.append(-1, ends)) == 3).all(): raise ValueError(f'{path}: not all triangles')
    F = I.reshape(-1, 3); UV = {}
    for u in sub(g, b'LayerElementUV'): UV[sub(u, b'Name')[0].props[0].decode()] = one(u, b'UV').reshape(-1, 2)[one(u, b'UVIndex')].reshape(-1, 3, 2)
    n = sub(g, b'LayerElementNormal')[0]; N = one(n, b'Normals').reshape(-1, 3); k = sub(n, b'NormalsIndex'); N = N[np.array(k[0].props[0])] if k else N; N = (N[I] if len(N) == len(P) else N).reshape(-1, 3, 3)
    m = one(sub(g, b'LayerElementMaterial')[0], b'Materials'); S = np.full(len(F), m[0]) if len(m) == 1 else m; W = np.zeros((len(P), len(NAMES)), np.float32); binds = {}
    for d in sub(ob, b'Deformer'):
        if d.props[2] != b'Cluster': continue
        bone = d.props[1].split(b'\0')[0].decode(); binds[bone] = one(d, b'TransformLink').reshape(4, 4).T
        if sub(d, b'Indexes'): W[one(d, b'Indexes'), J[bone]] = one(d, b'Weights')
    return dict(P=P, F=F, UV=UV, N=N, S=S, W=W, binds=binds, slots=[x.props[1].split(b'\0')[0].decode() for x in sub(ob, b'Material')])

def write_fbx(path, name, d):
    """Puts a mesh into the spool guards' own file, so skeleton, axes and units are exactly the ones Unreal has already accepted."""
    enc, par = _fbx(); root, ver = par.parse(str(ROOT / 'assets/fitting/import/SKM_SpoolGuards_LOD1.fbx')); add = {'I': 'add_int32', 'L': 'add_int64', 'D': 'add_float64', 'F': 'add_float32', 'S': 'add_string', 'R': 'add_bytes', 'Y': 'add_int16', 'C': 'add_char', 'B': 'add_bool', 'd': 'add_float64_array', 'i': 'add_int32_array', 'l': 'add_int64_array', 'f': 'add_float32_array'}
    old = b'SKM_SpoolGuards_LOD1'; slots = d['slots']; verts, faces = d['P'], d['F']
    def elem(tag, *props, kids=()):
        e = enc.FBXElem(tag)
        for kind, v in props: getattr(e, add[kind])(v)
        e.elems.extend(kids); return e
    def copy(e, keep=lambda c: True):
        n = enc.FBXElem(e.id)
        for kind, v in zip(bytes(e.props_type).decode(), e.props):
            if isinstance(v, bytes): v = v.replace(old, name.encode())
            getattr(n, add[kind])(v)
        for c in e.elems:
            if keep(c): n.elems.append(copy(c, keep))
        return n
    def layer(tag, k, title, direct, *data): return elem(tag, ('I', k), kids=[elem(b'Version', ('I', 101)), elem(b'Name', ('S', title)), elem(b'MappingInformationType', ('S', b'ByPolygonVertex')), elem(b'ReferenceInformationType', ('S', b'Direct' if direct else b'IndexToDirect')), *data])
    poly = faces.astype(np.int32).copy(); poly[:, 2] = -poly[:, 2] - 1; ob = sub(root, b'Objects')[0]; g = sub(ob, b'Geometry')[0]; uvs = list(d['UV'].items())
    e = np.sort(np.stack([faces, np.roll(faces, -1, 1)], 2).reshape(-1, 2), 1); _, first = np.unique(e, axis=0, return_index=True)
    geo = [elem(b'Properties70'), elem(b'GeometryVersion', ('I', 124)), elem(b'Vertices', ('d', verts.astype(np.float64).ravel())), elem(b'PolygonVertexIndex', ('i', poly.ravel())), elem(b'Edges', ('i', np.sort(first).astype(np.int32))),
        elem(b'LayerElementSmoothing', ('I', 0), kids=[elem(b'Version', ('I', 102)), elem(b'Name', ('S', b'')), elem(b'MappingInformationType', ('S', b'ByPolygon')), elem(b'ReferenceInformationType', ('S', b'Direct')), elem(b'Smoothing', ('i', np.ones(len(faces), np.int32)))]),
        layer(b'LayerElementNormal', 0, b'', True, elem(b'Normals', ('d', d['N'].astype(np.float64).ravel())))]
    for k, (title, uv) in enumerate(uvs): q, i = np.unique(uv.reshape(-1, 2).astype(np.float32), axis=0, return_inverse=True); geo.append(layer(b'LayerElementUV', k, title.encode(), False, elem(b'UV', ('d', q.astype(np.float64).ravel())), elem(b'UVIndex', ('i', i.astype(np.int32).ravel()))))
    geo.append(elem(b'LayerElementMaterial', ('I', 0), kids=[elem(b'Version', ('I', 101)), elem(b'Name', ('S', b'')), elem(b'MappingInformationType', ('S', b'ByPolygon')), elem(b'ReferenceInformationType', ('S', b'IndexToDirect')), elem(b'Materials', ('i', d['S'].astype(np.int32)))]))
    part = lambda t, k: elem(b'LayerElement', kids=[elem(b'Type', ('S', t)), elem(b'TypedIndex', ('I', k))])
    for k in range(len(uvs)): geo.append(elem(b'Layer', ('I', k), kids=[elem(b'Version', ('I', 100)), *([part(b'LayerElementNormal', 0), part(b'LayerElementSmoothing', 0), part(b'LayerElementMaterial', 0)] if k == 0 else []), part(b'LayerElementUV', k)]))
    mat = sub(ob, b'Material')[0]; ids = [mat.props[0] + k for k in range(len(slots))]; mesh_id = next(m.props[0] for m in sub(ob, b'Model') if m.props[2] == b'Mesh'); objects = enc.FBXElem(b'Objects')
    for c in ob.elems:
        if c is g: objects.elems.append(elem(b'Geometry', *zip('LSS', (g.props[0], g.props[1].replace(old, name.encode()), g.props[2])), kids=geo))
        elif c is mat:
            for k, s in enumerate(slots): n = elem(b'Material', ('L', ids[k]), ('S', s.encode() + b'\0\x01Material'), ('S', b'')); n.elems.extend(copy(mat).elems); objects.elems.append(n)
        elif c.id == b'Deformer' and c.props[2] == b'Cluster':
            n = copy(c, lambda q: q.id not in (b'Indexes', b'Weights')); w = d['W'][:, J[c.props[1].split(b'\0')[0].decode()]]; i = np.nonzero(w > 0)[0]
            if len(i): n.elems[2:2] = [elem(b'Indexes', ('i', i.astype(np.int32))), elem(b'Weights', ('d', w[i].astype(np.float64)))]
            objects.elems.append(n)
        else: objects.elems.append(copy(c))
    top = enc.FBXElem(b'')
    for c in root.elems:
        if c.id == b'Objects': top.elems.append(objects)
        elif c.id == b'Connections':
            n = enc.FBXElem(c.id)
            for q in c.elems:
                if q.props[1] == mat.props[0]: n.elems += [elem(b'C', ('S', b'OO'), ('L', i), ('L', mesh_id)) for i in ids]
                else: n.elems.append(copy(q))
            top.elems.append(n)
        elif c.id == b'Definitions':
            n = copy(c)
            for q in n.elems:
                if q.id == b'ObjectType' and b'Material' in q.props[0]: q.elems[0] = elem(b'Count', ('I', len(slots)))
            n.elems[1] = elem(b'Count', ('I', 274 + len(slots))); top.elems.append(n)
        else: top.elems.append(copy(c))
    path.parent.mkdir(parents=True, exist_ok=True); enc.write(str(path), top, ver)

# ---------------------------------------------------------------- pictures
def write_png(path, A):
    """A is rows from the top, 0 to 1, three or four channels."""
    B = (np.clip(A, 0, 1) * 255 + .5).astype(np.uint8); h, w, c = B.shape; path.parent.mkdir(parents=True, exist_ok=True); raw = np.zeros((h, 1 + w * c), np.uint8); flat = B.reshape(h, -1); up = flat.copy(); up[1:] -= flat[:-1]; raw[:, 0] = 2; raw[:, 1:] = up
    chunk = lambda t, b: struct.pack('>I', len(b)) + t + b + struct.pack('>I', zlib.crc32(t + b)); path.write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, {3: 2, 4: 6}[c], 0, 0, 0)) + chunk(b'IDAT', zlib.compress(raw.tobytes(), 6)) + chunk(b'IEND', b''))
@lru_cache(10)
def read_png(path, width):
    """Previews only. ffmpeg does the unpacking and shrinking, and the result is kept in work/."""
    import subprocess; path = Path(path); kept = WORK / f'{path.stem}.{width}.npy'
    if not kept.is_file() or kept.stat().st_mtime < path.stat().st_mtime:
        raw = subprocess.run(['ffmpeg', '-v', 'error', '-i', str(path), '-vf', f'scale={width}:-1:flags=area', '-f', 'rawvideo', '-pix_fmt', 'rgba', '-'], capture_output=True, check=True).stdout; WORK.mkdir(parents=True, exist_ok=True); np.save(kept, np.frombuffer(raw, np.uint8).reshape(-1, width, 4))
    return np.load(kept).astype(np.float32) / 255

# ---------------------------------------------------------------- measuring
def load_body():
    d = np.load(ROOT / 'assets/outfit/source/body.npz'); W = np.zeros((len(d['P']), len(NAMES)), np.float32); np.put_along_axis(W, d['J'].astype(int), d['W'] / 255., 1); return dict(P=d['P'].astype(float), F=d['F'], W=W / W.sum(1, keepdims=True), UV=d['UV'].astype(float), S=d['S'])
def sprinkle(P, F, gap=.35):
    """Points spread over triangles so that none is further than about gap from its neighbours."""
    T = P[F]; side = np.max(np.linalg.norm(T - np.roll(T, 1, 1), axis=2), 1); n = np.clip(np.ceil(side / gap), 1, 60).astype(int); out = [P]; own = [np.full(len(P), -1)]
    for k in np.unique(n):
        i, j = np.meshgrid(np.arange(k + 1), np.arange(k + 1), indexing='ij'); q = i + j <= k; a, b = i[q] / k, j[q] / k; t = T[n == k]; out.append((t[:, None, 0] * (1 - a - b)[None, :, None] + t[:, None, 1] * a[None, :, None] + t[:, None, 2] * b[None, :, None]).reshape(-1, 3)); own.append(np.repeat(np.nonzero(n == k)[0], q.sum()))
    return np.vstack(out), np.concatenate(own)
def blur(R, sy, sx, wrap):
    for axis, s, w in ((0, sy, False), (1, sx, wrap)):
        if s <= 0: continue
        k = np.arange(-int(3 * s) - 1, int(3 * s) + 2); g = np.exp(-(k / s) ** 2 / 2); g /= g.sum(); R = sum(c * (np.roll(R, i, axis) if w else np.take(R, np.clip(np.arange(R.shape[axis]) - i, 0, R.shape[axis] - 1), axis)) for i, c in zip(k, g))
    return R
def widest(R, dy, dx, wrap=True):
    out = R
    for i in range(-dy, dy + 1):
        S = np.take(R, np.clip(np.arange(len(R)) + i, 0, len(R) - 1), 0)
        for j in range(-dx, dx + 1): out = np.fmax(out, np.roll(S, j, 1) if wrap else np.take(S, np.clip(np.arange(R.shape[1]) + j, 0, R.shape[1] - 1), 1))
    return out
class Near:
    """Nearest points through a hash of cells."""
    def __init__(s, P, cell=2.): s.P, s.c = P, cell; s.lo = P.min(0) - cell; s.n = np.ceil((P.max(0) - s.lo) / cell).astype(int) + 2; k = s.key(np.floor((P - s.lo) / cell).astype(int)); s.order = np.argsort(k, kind='stable'); s.start = np.searchsorted(k[s.order], np.arange(s.n.prod() + 1))
    def key(s, c): return (c[..., 0] * s.n[1] + c[..., 1]) * s.n[2] + c[..., 2]
    def find(s, q, k=8, far=8):
        """Indices and distances of the k nearest to one point."""
        c = np.floor((q - s.lo) / s.c).astype(int)
        for r in range(1, far):
            a, b = np.clip(c - r, 0, s.n - 1), np.clip(c + r, 0, s.n - 1); g = [s.order[s.start[s.key(np.array((x, y, a[2])))]:s.start[s.key(np.array((x, y, b[2]))) + 1]] for x in range(a[0], b[0] + 1) for y in range(a[1], b[1] + 1)]; i = np.concatenate(g) if g else np.zeros(0, int)
            if len(i) < k: continue
            d = np.linalg.norm(s.P[i] - q, axis=1); o = np.argsort(d)[:k]
            if d[o[-1]] <= r * s.c or r == far - 1: return i[o], d[o]
        d = np.linalg.norm(s.P - q, axis=1); o = np.argsort(d)[:k]; return o, d[o]

# ---------------------------------------------------------------- posing
def frame(b): x, y, z, w = b['q']; R = np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)], [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]]); M = np.eye(4); M[:3, :3], M[:3, 3] = R, b['t']; L = np.diag((1., -1, 1, 1)); return L @ M @ L
def chain(n):
    out = [n]
    while REF[J[n]]['parent'] >= 0: n = NAMES[REF[J[n]]['parent']]; out.append(n)
    return out
def spin(axis, deg): a = unit(axis); c, s = np.cos(np.radians(deg)), np.sin(np.radians(deg)); K = np.array([[0, -a[2], a[1]], [a[2], 0, -a[0]], [-a[1], a[0], 0]]); return np.eye(3) * c + s * K + (1 - c) * np.outer(a, a)
def pose(turns):
    """Bind-to-posed matrices for every bone, from turns about world axes."""
    R = [frame(b) for b in REF]; M = [r.copy() for r in R]
    for n, axis, deg in turns:
        h = M[J[n]][:3, 3].copy(); T = np.eye(4); T[:3, :3] = spin(axis, deg); T[:3, 3] = h - T[:3, :3] @ h
        for m in NAMES:
            if n in chain(m): M[J[m]] = T @ M[J[m]]
    return np.stack([m @ np.linalg.inv(r) for m, r in zip(M, R)])
def skin(P, W, M, N=None):
    T = np.tensordot(W, M, (1, 0)); q = np.einsum('vij,vj->vi', T[:, :3, :3], P) + T[:, :3, 3]; return q if N is None else (q, T[:, :3, :3])
def four(W): W = np.array(W, float); np.put_along_axis(W, np.argsort(-W, 1)[:, 4:], 0, 1); W[W < .01] = 0; W /= W.sum(1, keepdims=True); q = np.round(W * 255) / 255; return q / q.sum(1, keepdims=True)

# ---------------------------------------------------------------- occlusion, through a grid of filled cells
def occlusion(P, N, solids, far=7., cell=.45, rays=26):
    """How open each point is to the sky of its own hemisphere, 0 to 1."""
    lo = P.min(0) - far - 1; n = np.ceil((P.max(0) + far + 1 - lo) / cell).astype(int); grid = np.zeros(n, bool)
    for V, F in solids: q = np.floor((sprinkle(V, F, cell * .8)[0] - lo) / cell).astype(int); q = q[((q >= 0) & (q < n)).all(1)]; grid[q[:, 0], q[:, 1], q[:, 2]] = True
    k = np.arange(rays) + .5; z = np.sqrt(1 - k / rays); r = np.sqrt(k / rays); t = k * 2.399963; D = np.stack([r * np.cos(t), r * np.sin(t), z], 1); A = unit(np.cross(N, np.where(np.abs(N[:, :1]) < .8, (1., 0, 0), (0, 1., 0)))); B = np.cross(N, A); hit = np.zeros(len(P)); steps = np.arange(1.9 * cell, far, cell * .9)
    for d in D:
        w = A * d[0] + B * d[1] + N * d[2]; free = np.ones(len(P), bool)
        for s in steps: q = np.floor((P + N * cell * .35 + w * s - lo) / cell).astype(int); h = free & grid[q[:, 0], q[:, 1], q[:, 2]]; hit[h] += 1 - s / far; free &= ~h
    return np.clip(1 - hit / rays * 1.15, 0, 1) ** 1.2

# ---------------------------------------------------------------- a small picture-maker on the processor
def raster(P2, Z, F, h, w):
    """Nearest triangle and its weights for every pixel. P2 in pixels, smaller Z is nearer."""
    depth = np.full(h * w, np.inf); who = np.full(h * w, -1); bary = np.zeros((h * w, 2), np.float32); T = P2[F]; area = (T[:, 1, 0] - T[:, 0, 0]) * (T[:, 2, 1] - T[:, 0, 1]) - (T[:, 2, 0] - T[:, 0, 0]) * (T[:, 1, 1] - T[:, 0, 1]); lo = np.floor(T.min(1)).astype(int); hi = np.ceil(T.max(1)).astype(int); ok = (np.abs(area) > 1e-9) & (hi[:, 0] >= 0) & (hi[:, 1] >= 0) & (lo[:, 0] < w) & (lo[:, 1] < h) & np.isfinite(T).all((1, 2)) & (Z[F].min(1) > 1); size = np.maximum(hi - lo, 1).max(1); z3 = Z[F]
    for k in (2, 4, 8, 16, 32, 64, 128, 256, 1024):
        f = np.nonzero(ok & (size <= k) & (size > k // 2 if k > 2 else True) if k < 1024 else ok & (size > 256))[0]; oy, ox = np.mgrid[0:k + 1, 0:k + 1]; ox, oy = ox.ravel(), oy.ravel(); step = max(1, 1500000 // len(ox))
        for s in range(0, len(f), step):
            i = f[s:s + step]; x, y = lo[i, 0, None] + ox, lo[i, 1, None] + oy; t = T[i]; px, py = x + .5, y + .5; b1 = ((px - t[:, 0, 0, None]) * (t[:, 2, 1] - t[:, 0, 1])[:, None] - (py - t[:, 0, 1, None]) * (t[:, 2, 0] - t[:, 0, 0])[:, None]) / area[i, None]; b2 = ((py - t[:, 0, 1, None]) * (t[:, 1, 0] - t[:, 0, 0])[:, None] - (px - t[:, 0, 0, None]) * (t[:, 1, 1] - t[:, 0, 1])[:, None]) / area[i, None]
            m = (b1 >= -1e-4) & (b2 >= -1e-4) & (b1 + b2 <= 1.0001) & (x >= 0) & (x < w) & (y >= 0) & (y < h)
            if not m.any(): continue
            r, c = np.nonzero(m); b1, b2 = b1[m], b2[m]; z = z3[i[r], 0] * (1 - b1 - b2) + z3[i[r], 1] * b1 + z3[i[r], 2] * b2; p = (y[m] * w + x[m]); o = np.lexsort((z, p)); p, z = p[o], z[o]; first = np.append(True, p[1:] != p[:-1]); p, z, o = p[first], z[first], o[first]; near = z < depth[p]; p, z, o = p[near], z[near], o[near]; depth[p] = z; who[p] = i[r[o]]; bary[p, 0], bary[p, 1] = b1[o], b2[o]
    return depth, who, bary
def texel(T, uv, wrap=True):
    """Bilinear. V runs up, as in the files Unreal reads."""
    h, w = T.shape[:2]; x, y = uv[:, 0] * w - .5, (1 - uv[:, 1]) * h - .5; i, j = np.floor(y).astype(int), np.floor(x).astype(int); fy, fx = (y - i)[:, None], (x - j)[:, None]; g = lambda a, b: T[a % h, b % w]; return (g(i, j) * (1 - fx) + g(i, j + 1) * fx) * (1 - fy) + (g(i + 1, j) * (1 - fx) + g(i + 1, j + 1) * fx) * fy
def picture(parts, eye, aim, lens, h, w, sun=(-.55, -.5, .75), twice=2):
    """parts: dicts of P, F, N (by loop) and look(uv by set, face) giving colour, roughness, metal, glow and a tangent-free bump-free surface. Sun, sky and the sun's shadow."""
    H, L = h * twice, w * twice; d = unit(np.subtract(aim, eye)); r = unit(np.cross(d, (0, 0, 1))); u = np.cross(r, d); f = H * lens; P = np.vstack([p['P'] for p in parts]); off = np.cumsum([0] + [len(p['P']) for p in parts]); F = np.vstack([p['F'] + o for p, o in zip(parts, off)]); fo = np.cumsum([0] + [len(p['F']) for p in parts]); q = P - eye; z = q @ d; safe = np.maximum(z, 1e-3); D, who, B = raster(np.stack([L / 2 + q @ r / safe * f, H / 2 - q @ u / safe * f], 1), z, F, H, L); s = unit(np.array(sun)[0] * r * 1. + np.array((0, 0, sun[2])) - np.array(sun)[1] * np.append(unit(-d[:2]), 0))
    a = unit(np.cross(s, (.2, .9, .1))); b = np.cross(s, a); lo = np.array([(P @ a).min(), (P @ b).min()]); size = max(np.ptp(P @ a), np.ptp(P @ b)) + 2; n = 1100; S = lambda p: np.stack([(p @ a - lo[0] + 1) / size * n, (p @ b - lo[1] + 1) / size * n], 1); far = (P @ s).max() + 5; sd, _, _ = raster(S(P), far - P @ s, F, n, n); sd = sd.reshape(n, n)
    img = np.zeros((H * L, 3)); yy = np.repeat(np.arange(H), L) / H; img[:] = mix(np.array((.42, .47, .52)), np.array((.30, .33, .36)), yy[:, None]); seen = np.nonzero(who >= 0)[0]; face = who[seen]; w3 = np.stack([1 - B[seen].sum(1), B[seen, 0], B[seen, 1]], 1); zi = 1 / np.maximum(z[F[face]], 1e-3); w3 = w3 * zi; w3 /= w3.sum(1, keepdims=True); pos = (P[F[face]] * w3[..., None]).sum(1); eyev = unit(eye - pos)
    for k, p in enumerate(parts):
        m = (face >= fo[k]) & (face < fo[k + 1])
        if not m.any(): continue
        g, ww, x = face[m] - fo[k], w3[m], pos[m]; N = unit((p['N'][g] * ww[..., None]).sum(1)); v = eyev[m]; uv = {n: (t[g] * ww[..., None]).sum(1) for n, t in p['UV'].items()}; c, rough, metal, glow, ao, slope = p['look'](uv, p['S'][g])
        if slope is not None:
            t = p['UV'][next(iter(p['UV']))][g]; e1, e2 = p['P'][p['F'][g][:, 1]] - p['P'][p['F'][g][:, 0]], p['P'][p['F'][g][:, 2]] - p['P'][p['F'][g][:, 0]]; d1, d2 = t[:, 1] - t[:, 0], t[:, 2] - t[:, 0]; det = d1[:, 0] * d2[:, 1] - d2[:, 0] * d1[:, 1]; det = np.where(np.abs(det) < 1e-12, 1e-12, det)[:, None]; Tn = unit((e1 * d2[:, 1:] - e2 * d1[:, 1:]) / det); Bn = unit((e2 * d1[:, :1] - e1 * d2[:, :1]) / det); N = unit(N + Tn * slope[:, :1] + Bn * slope[:, 1:2])
        N = np.where(((N * v).sum(1) < 0)[:, None], -N, N); nl = np.clip(N @ s, 0, 1); hv = unit(v + s); nh = np.clip((N * hv).sum(1), 0, 1); nv = np.clip((N * v).sum(1), .05, 1); al = np.clip(rough, .12, 1) ** 2; dd = al ** 2 / (np.pi * (nh ** 2 * (al ** 2 - 1) + 1) ** 2); gg = .25 / np.maximum(mix(al, 1, nl) * mix(al, 1, nv), .05); f0 = mix(.04, c, metal[:, None]); fr = f0 + (1 - f0) * ((1 - nv) ** 5)[:, None] * (1 - rough[:, None]) ; lit = 0
        for dx, dy in ((0, 0), (1.3, .4), (-.9, 1.1), (.3, -1.4)): qq = S(x) + (dx, dy); iy, ix = np.clip(qq[:, 1].astype(int), 0, n - 1), np.clip(qq[:, 0].astype(int), 0, n - 1); lit = lit + (far - x @ s < sd[iy, ix] + .55 + .9 * (1 - nl)) / 4
        refl = 2 * (N * v).sum(1, keepdims=True) * N - v; sky = lambda n_: mix(np.array((.20, .19, .16)), np.array((.62, .72, .86)), smooth(-.5, .8, n_[:, 2:])); amb = sky(N) * ao[:, None]; diff = c * (1 - metal[:, None]); horizon = .35 + .65 * smooth(-.25, .15, refl[:, 2:]); img[seen[m]] = diff * (amb * .95 + 2.6 * np.array((1, .92, .78)) * (nl * lit)[:, None]) + 2.6 * np.array((1, .92, .78)) * f0 * np.minimum(dd * gg, 6)[:, None] * (nl * lit)[:, None] + fr * sky(refl) * horizon * (1.15 - .5 * rough[:, None]) * ao[:, None] + glow
    img = img.reshape(H, L, 3).reshape(h, twice, w, twice, 3).mean((1, 3)) * .92; x = np.maximum(0, img - .004); return (x * (6.2 * x + .5)) / (x * (6.2 * x + 1.7) + .06)  # a filmic curve that already includes display gamma
