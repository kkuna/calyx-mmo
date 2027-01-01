"""Builds the Scrap-Hound's shock cell, one rigid part that bolts to the pelvis below the tail. Needs numpy (Blender's Python).
  PY scripts/cell_build.py     -> assets/hound/cell/cell.bin and cell.json
Same build space and file layout as hound_build.py: centimetres, +X nose, +Y left, +Z up, mirrored to Unreal on writing.
The coil lies across the hound so that its windings face a player standing behind."""
import json, math, os, sys
import numpy as np
sys.dont_write_bytecode = True; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from hound_build import Part, lathe, tube, coil, smooth, bolt, frame   # turned parts, pipes and helices of the hound itself

ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')); OUT = os.path.join(ROOT, 'assets', 'hound', 'cell')
REST = np.array([-90.0, 0.0, 93.0])                    # where the centre of the coil stands in actor space, Unreal axes
BODY_REST, BODY_PITCH = np.array([-9.0, 0.0, 97.0]), -4.0   # RestX, RestZ and the standing pitch in FHoundRig


def prism(part, mat, outline, y0, y1, bevel=.18):
    """Flat plate across Y from a convex outline in X and Z, with hard faces and a small chamfer that catches light."""
    o = np.array(outline, float); area = sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(o, np.roll(o, -1, 0))); o = o if area < 0 else o[::-1]   # so that the sides face outwards
    c = o.mean(0); r = np.linalg.norm(o - c, axis=1)[:, None]; inner = c + (o - c) * (1 - bevel / r); n = len(o); b = min(bevel, (y1 - y0) * .3)
    rings = [(inner, y0), (o, y0 + b), (o, y1 - b), (inner, y1)]; P3 = lambda q, y: np.stack([q[:, 0], np.full(len(q), y), q[:, 1]], 1)
    for (qa, ya), (qb, yb) in zip(rings[:-1], rings[1:]):
        A, B = P3(qa, ya), P3(qb, yb)
        for i in range(n):
            j = (i + 1) % n; quad = np.array([A[i], A[j], B[j], B[i]]); nn = np.cross(quad[1] - quad[0], quad[3] - quad[0]); nn /= np.linalg.norm(nn)
            part.add(mat, quad, np.tile(nn, (4, 1)), quad[:, [0, 2]] / 20, [[0, 1, 2], [0, 2, 3]])
    for y, s in ((y0, -1), (y1, 1)):
        q = P3(inner, y); t = np.array([[0, i, i + 1] for i in range(1, n - 1)]); cr = np.cross(q[t[0][1]] - q[0], q[t[0][2]] - q[0])[1]
        part.add(mat, q, np.tile([0, s, 0], (n, 1)), q[:, [0, 2]] / 20, t if cr * s > 0 else t[:, ::-1])


def ngon(r, n=8, turn=.5, sx=1.0, sz=1.0): return [(math.cos((i + turn) * 2 * math.pi / n) * r * sx, math.sin((i + turn) * 2 * math.pi / n) * r * sz) for i in range(n)]


def core(part, r, half, sides=36, rows=6):
    """The lit rod. U runs along it from 0 to 1 and V once around, which the glow material reads."""
    a = np.linspace(0, 2 * math.pi, sides + 1); y = np.linspace(-half, half, rows + 1); p, n, uv, t = [], [], [], []
    for i, h in enumerate(y):
        ring = np.stack([np.sin(a), np.zeros(sides + 1), np.cos(a)], 1); p.append(ring * r + [0, h, 0]); n.append(ring); uv.append(np.stack([np.full(sides + 1, i / rows), a / (2 * math.pi)], 1))
    k = sides + 1
    for i in range(rows):
        for j in range(sides): q = i * k + j; t += [[q, q + k, q + k + 1], [q, q + k + 1, q + 1]]
    p, n, t = np.concatenate(p), np.concatenate(n), np.array(t); f = np.cross(p[t[0][1]] - p[t[0][0]], p[t[0][2]] - p[t[0][0]])
    part.add('Cell', p, n, np.concatenate(uv), t if f @ n[t[0][0]] > 0 else t[:, ::-1])


def sleeve():
    """One painted armour sleeve of the tail, taken from the hound's own export so that it keeps the original texture."""
    A = os.path.join(ROOT, 'assets', 'hound', 'export'); man = json.load(open(os.path.join(A, 'hound_parts.json'))); s = next(s for s in man['parts']['Tail2']['sections'] if s['material'] == 'Hound')
    with open(os.path.join(A, 'hound_parts.bin'), 'rb') as f: f.seek(s['offset']); v = np.frombuffer(f.read(s['vertices'] * 32), '<f4').reshape(-1, 8).astype(float); t = np.frombuffer(f.read(s['triangles'] * 12), '<u4').reshape(-1, 3).astype(int)
    return v[:, :3] * [1, -1, 1], v[:, 3:6] * [1, -1, 1], v[:, 6:8], t


def build():
    q, SLEEVE = Part('Cell', (0, 0, 0)), sleeve()
    core(q, 6.5, 9.4)
    tube(q, 'Copper', coil((0, -8.9, 0), (0, 8.9, 0), 7.3, .7, 5.6, 28), .7, 10)                       # the winding stands clear of the rod
    for a in (52, 100, 260, 308):                                                                      # tie rods, none across the rear face
        x, z = math.cos(math.radians(a)) * 9.0, math.sin(math.radians(a)) * 9.0; tube(q, 'Dark', [(x, -9.6, z), (x, -3, z), (x, 3, z), (x, 9.6, z)], .75, 10)
    for s in (1, -1):
        span = lambda a, b: (min(s * a, s * b), max(s * a, s * b))
        prism(q, 'Steel', ngon(10.6), *span(9.2, 10.7), .35)                                            # contact plate
        for k in range(8): a = (k + .5) * math.pi / 4; bolt(q, (math.cos(a) * 8.9, s * 10.7, math.sin(a) * 8.9), (0, s, 0), .55)
        lathe(q, 'Dark', (0, s * 10.6, 0), (0, s, 0), [(0, 7.0), (4.4, 7.0), (4.4, 0)], 32)
        for h, r in ((11.5, 9.9), (12.7, 9.6)): prism(q, 'Steel' if h > 12 else 'Dark', ngon(r), *span(h, h + .6), .2)                    # cooling fins
        v, n, uv, t = SLEEVE; c = (v.min(0) + v.max(0)) / 2; h = v.max(0) - v.min(0); K = np.array([5.0 / h[0], 18.0 / h[1], 18.0 / h[2]]); nn = n / K; nn /= np.linalg.norm(nn, axis=1)[:, None]
        turn = np.array([[0, s, 0], [-s, 0, 0], [0, 0, 1.0]]); q.add('Hound', ((v - c) * K) @ turn.T + [0, s * 15.0, 0], nn @ turn.T, uv, t)             # painted end cap, open side out
        prism(q, 'Dark', ngon(8.5), *span(13.4, 14.2), .2)                                              # closes the cap behind the terminal
        lathe(q, 'Copper', (0, s * 15.2, 0), (0, s, 0), [(0, 4.2), (.8, 4.2), (1.1, 3.9), (1.1, 2.2), (2.4, 2.0), (2.7, 1.6), (2.7, 0)], 24)          # terminal
        prism(q, 'Dark', [(3, -6.5), (3, 6.5), (11, 8.5), (19, 7.5), (19, -6.0), (11, -7.5)], *span(7.9, 9.25), .3)                                  # bracket into the pelvis
        for x, z in ((12.2, 4.6), (12.2, -4.2)): bolt(q, (x, s * 9.2, z), (0, s, 0), .8)
        tube(q, 'Copper', smooth([(0, s * 16.9, 0), (1.5, s * 17.6, 1.4), (6.5, s * 17.2, 4.6), (13, s * 14, 6.2), (20, s * 9, 6.5)], 8), .95, 10)     # leads
    lathe(q, 'Dark', (19, 0, 0), (-1, 0, 0), [(0, 0), (0, 7.5), (8.5, 7.5), (9.4, 6.6), (9.4, 0)], 32)                                            # plug behind the coil
    return q


def write(q):
    os.makedirs(OUT, exist_ok=True); a = math.radians(-BODY_PITCH); d = REST - BODY_REST
    mount = [d[0] * math.cos(a) - d[2] * math.sin(a), 0.0, d[0] * math.sin(a) + d[2] * math.cos(a)]   # undo the standing pitch: the body's own axes
    blob, secs, lo, hi = bytearray(), [], np.full(3, 1e9), np.full(3, -1e9)
    for mat, (p, n, uv, t) in q.arrays().items():
        area = np.linalg.norm(np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]]), axis=1); t = t[area > 1e-7]; p, n = p * [1, -1, 1], n * [1, -1, 1]; n = n / np.linalg.norm(n, axis=1)[:, None]
        secs.append(dict(material=mat, vertices=len(p), triangles=len(t), offset=len(blob))); blob += np.concatenate([p, n, uv], 1).astype('<f4').tobytes() + t.astype('<u4').tobytes(); lo, hi = np.minimum(lo, p.min(0)), np.maximum(hi, p.max(0))
    e = dict(pivot=[0, 0, 0], sections=secs, min=lo.round(2).tolist(), max=hi.round(2).tolist(), triangles=sum(s['triangles'] for s in secs))
    open(os.path.join(OUT, 'cell.bin'), 'wb').write(blob); json.dump(dict(units='cm', axes='+X nose, +Y right, +Z up (Unreal)', rest=REST.tolist(), mount=[round(v, 2) for v in mount], triangles=e['triangles'], parts=dict(Cell=e)), open(os.path.join(OUT, 'cell.json'), 'w'), indent=1)
    print('CELL', e['triangles'], 'triangles', [(s['material'], s['triangles']) for s in secs], 'box', e['min'], e['max'], 'mount on the body', np.round(mount, 2))


if __name__ == '__main__': write(build())
