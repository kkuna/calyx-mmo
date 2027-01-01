"""Makes the yard's meshes safe for Unreal, without moving, recolouring or reshading anything you can see.

<Blender>/5.3/python/bin/python.exe scripts/foundry_topology.py [--dry] [Cliff0 Hall ...]        a few seconds, about 150 MB

Unreal's mesh type holds two triangles to an edge and refuses the third, which leaves a hole. Carving rock makes such edges wherever two lumps touch along a line.
Here the lumps are parted: each keeps its own copy of the shared points, in the same place. Triangles without any area in their UVs have no tangent, so they get some.
A mesh that needs neither is left alone, byte for byte. foundry_build.py runs this on everything it saves, foundry_check.py tests the result.
"""
import math, os, struct, sys
import numpy as np
MESH = os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), 'assets', 'foundry', 'mesh')
def read(path):
    d = open(path, 'rb').read(); magic, k = struct.unpack_from('<4sI', d); assert magic == b'RCH1', path; o = 8; out = []
    for _ in range(k):
        m, nv, nt = struct.unpack_from('<16sII', d, o); o += 24; a = []
        for w in (3, 3, 2, 4): a.append(np.frombuffer(d, '<f4', nv * w, o).reshape(-1, w)); o += nv * w * 4
        out.append([m.rstrip(b'\0').decode(), *a, np.frombuffer(d, '<u4', nt * 3, o).reshape(-1, 3).astype(np.int64)]); o += nt * 12
    assert o == len(d), path; return out
def write(path, secs):
    with open(path + '.new', 'wb') as f:
        f.write(struct.pack('<4sI', b'RCH1', len(secs)))
        for m, p, n, uv, c, t in secs:
            f.write(struct.pack('<16sII', m.encode(), len(p), len(t)))
            for x in (p, n, uv, c): f.write(np.ascontiguousarray(x, '<f4').tobytes())
            f.write(np.ascontiguousarray(t, '<u4').tobytes())
    os.replace(path + '.new', path)
def edges(t):
    """One number for each side of each triangle, the same from both sides."""
    e = np.sort(np.stack([t, np.roll(t, -1, 1)], -1), -1); return (e[..., 0] << 32) + e[..., 1]
def refused(t):
    """How many triangles Unreal would leave out, added in this order."""
    E = edges(t); u, inv, n = np.unique(E.ravel(), return_inverse=True, return_counts=True); same = (t[:, 0] == t[:, 1]) | (t[:, 1] == t[:, 2]) | (t[:, 2] == t[:, 0]); risky = (n[inv.ravel()] > 2).reshape(-1, 3); use = {}; lost = int(same.sum())
    for i in np.where(risky.any(1) & ~same)[0]:
        k = [int(e) for e, r in zip(E[i], risky[i]) if r]
        if any(use.get(e, 0) > 1 for e in k): lost += 1; continue
        for e in k: use[e] = use.get(e, 0) + 1
    return lost
def flat_uv(p, uv, t, least=.004):
    """Triangles whose picture has less than this share of their own area, at 4 m to a sheet."""
    a, b, c = (p[t[:, i]].astype(float) for i in range(3)); u, v, w = (uv[t[:, i]].astype(float) for i in range(3)); area = np.linalg.norm(np.cross(b - a, c - a), axis=1) / 160000; v, w = v - u, w - u; return np.abs(v[:, 0] * w[:, 1] - v[:, 1] * w[:, 0]) < least * area
def part(p, t):
    """Parts surfaces that meet along an edge. Returns triangles and, for each new point, the old one it copies."""
    s = np.sort(t, 1); _, inv, n = np.unique(s, axis=0, return_inverse=True, return_counts=True); drop = np.zeros(len(t), bool)
    for g in np.where(n > 1)[0]: # one triangle twice: back to back they are a skin without thickness, and go; the same way round, one stays
        i = np.where(inv.ravel() == g)[0]; turn = [int(np.argmin(t[j])) for j in i]; way = np.array([t[j][(k + 1) % 3] < t[j][(k + 2) % 3] for j, k in zip(i, turn)]); a, b = i[way], i[~way]; k = min(len(a), len(b)); drop[a[:k]] = drop[b[:k]] = True; drop[a[k + 1:]] = drop[b[k + 1:]] = True
    t = t[~drop].copy(); copies = list(range(len(p))); forced = 0
    for turn in range(8):
        E = edges(t); u, inv, n = np.unique(E.ravel(), return_inverse=True, return_counts=True); bad = np.where(n > 2)[0]
        if not len(bad): break
        own = np.argsort(inv.ravel(), kind='stable') // 3; start = np.concatenate([[0], np.cumsum(n)]); faces = lambda e: own[start[e]:start[e + 1]]; pair = {}
        for e in bad: # partners are the two faces with rock between them
            a, b = int(u[e] >> 32), int(u[e] & 0xffffffff); A, B = (p[copies[v]].astype(float) for v in (a, b)); ax = (B - A) / max(np.linalg.norm(B - A), 1e-9); x = np.cross(ax, (1, 0, 0) if abs(ax[0]) < .7 else (0, 1, 0)); x /= np.linalg.norm(x); y = np.cross(ax, x); L = []
            for f in faces(e): q = next(v for v in t[f] if v not in (a, b)); d = p[copies[q]] - A; ang = math.atan2(d @ y, d @ x); P = p[[copies[v] for v in t[f]]].astype(float); N = np.cross(P[1] - P[0], P[2] - P[0]); L.append((ang, int(f), float(N @ (-math.sin(ang) * x + math.cos(ang) * y)) < 0))
            L.sort(); left = [q[1] for q in L]
            for i in range(len(L)):
                j = (i + 1) % len(L)
                if L[i][2] and not L[j][2] and L[i][1] in left and L[j][1] in left and i != j: pair.setdefault(int(u[e]), []).append((L[i][1], L[j][1])); left.remove(L[i][1]); left.remove(L[j][1])
            pair.setdefault(int(u[e]), []).extend(zip(left[::2], left[1::2]))
        ends = np.unique(np.concatenate([u[bad] >> 32, u[bad] & 0xffffffff])); at = np.where(np.isin(t, ends)); around = {}
        for f, v in zip(at[0], t[at]): around.setdefault(int(v), []).append(int(f))
        new = t.copy(); split = 0
        for v, F in around.items(): # faces round a point stay together as far as you can walk between them
            up = {f: f for f in F}
            def root(f):
                while up[f] != f: f = up[f]
                return f
            by = {}
            for f in F:
                for e in E[f]:
                    if v in (int(e) >> 32, int(e) & 0xffffffff): by.setdefault(int(e), []).append(f)
            for e, q in by.items():
                for f, g in (pair.get(e) or ([(q[0], q[1])] if len(q) == 2 else [])): up[root(f)] = root(g)
            heads = sorted({root(f) for f in F})
            for h in heads[1:]:
                copies.append(copies[v]); split += 1
                for f in F:
                    if root(f) == h: new[f][t[f] == v] = len(copies) - 1
        if not split: # a sheet that closes on itself at both ends: cut one pair free
            for e in bad:
                f = pair[int(u[e])][0]; a, b = int(u[e] >> 32), int(u[e] & 0xffffffff)
                if any((new[i] != t[i]).any() for i in faces(e)): continue
                for v in (a, b): copies.append(copies[v]); [new[i].__setitem__(t[i] == v, len(copies) - 1) for i in f]
                forced += 1
        t = new
    return t, np.array(copies), int(drop.sum()), forced
def project(p, t, uv, rock):
    """Gives a picture to triangles without one. Rock is textured by position, so there the UVs only carry the tangent and all of them may change."""
    if rock: uv = np.stack([p[:, 0] + .37 * p[:, 2], p[:, 1] + .61 * p[:, 2]], 1).astype('f4') / 400
    bad = flat_uv(p, uv, t); i = np.where(bad)[0]
    if not len(i): return t, np.arange(len(p)), uv
    a, b, c = (p[t[i, k]].astype(float) for k in range(3)); ax = np.abs(np.cross(b - a, c - a)).argmax(1); key = t[i] * 3 + ax[:, None]; k, inv = np.unique(key, return_inverse=True); t = t.copy(); t[i] = inv.reshape(-1, 3) + len(p); src = np.concatenate([np.arange(len(p)), k // 3]); q = p[k // 3]; ax = k % 3
    more = np.stack([np.where(ax == 0, q[:, 1], q[:, 0]), np.where(ax == 2, q[:, 1], q[:, 2])], 1) / 400; return t, src, np.concatenate([uv, more]).astype('f4')
def sound(secs): return all(refused(s[5]) == 0 for s in secs)
def repair(secs, tangents=False):
    """Returns the sections, and what was done. tangents: also give a picture to every triangle that has none."""
    out, did = [], {}
    for m, p, n, uv, c, t in secs:
        r = refused(t); z = int(flat_uv(p, uv, t).sum()) if m != 'plant' else 0
        if r: nt = len(t); t, src, drop, forced = part(p, t); p, n, uv, c = p[src], n[src], uv[src], c[src]; did[m] = dict(refused=r, points=len(p) - len(np.unique(src)), dropped=drop, forced=forced)
        if z and (r or tangents): t, src, uv = project(p, t, uv, m == 'rock'); p, n, c = p[src], n[src], c[src]; did.setdefault(m, {}).update(flat_uv=z, left=int(flat_uv(p, uv, t).sum()))
        if m in did: u, t = np.unique(t, return_inverse=True); t = t.reshape(-1, 3); p, n, uv, c = p[u], n[u], uv[u], c[u]
        out.append([m, p, n, uv, c, t])
    return out, did
TANGENTS = ('Hall',) # Unreal reported bad tangents here although nothing was refused
def repair_file(path, dry=False):
    name = os.path.basename(path)[10:].split('.')[0]; secs, did = repair(read(path), name in TANGENTS)
    if did and not dry: write(path, secs)
    return did
if __name__ == '__main__':
    want = [a for a in sys.argv[1:] if not a.startswith('--')]
    for f in sorted(os.listdir(MESH)):
        if f.endswith('.reach') and (not want or f[10:].split('.')[0] in want):
            did = repair_file(os.path.join(MESH, f), '--dry' in sys.argv)
            if did: print(f'{f[:-6]:26}', did, flush=True)
    print('FOUNDRY TOPOLOGY DONE')
