"""Offline checks of the bellows yard. No rendering and no engine.

<Blender>/5.3/python/bin/python.exe scripts/foundry_check.py        about 20 s

Files against the C++ tables, a level and empty court, solids against what is drawn, and whether any of the Emerald Reach shows over the walls.
"""
import json, math, os, re, struct, sys
import numpy as np
sys.dont_write_bytecode = True; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import foundry_topology as topology
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); ART = os.path.join(ROOT, 'assets', 'foundry'); bad = []; LOOSE = ('RockA', 'RockB', 'RockC', 'Spill', 'Weed', 'Straw', 'Bloom', 'Cushion', 'Yucca')
def expect(ok, text): print(('ok   ' if ok else 'FAIL ') + text); None if ok else bad.append(text)
def read(path):
    d = open(path, 'rb').read(); m, k = struct.unpack_from('<4sI', d); assert m == b'RCH1'; o = 8; P, N, C, T = [], [], [], []; base = 0
    for _ in range(k): _, nv, nt = struct.unpack_from('<16sII', d, o); o += 24; P.append(np.frombuffer(d, '<f4', nv * 3, o).reshape(-1, 3).astype(float)); N.append(np.frombuffer(d, '<f4', nv * 3, o + nv * 12).reshape(-1, 3)); C.append(np.frombuffer(d, '<f4', nv * 4, o + nv * 32).reshape(-1, 4)); T.append(np.frombuffer(d, '<u4', nt * 3, o + nv * 48).reshape(-1, 3).astype(int) + base); base += nv; o += nv * 48 + nt * 12
    return tuple(map(np.concatenate, (P, N, C, T)))
def rotate(v, yaw, pitch, roll):
    """Unreal's FRotator: roll about X, pitch about Y, yaw about Z."""
    (sy, cy), (sp, cp), (sr, cr) = ((math.sin(math.radians(a)), math.cos(math.radians(a))) for a in (yaw, pitch, roll)); return v @ np.array([[cp * cy, cp * sy, sp], [sr * sp * cy - cr * sy, sr * sp * sy + cr * cy, -sr * cp], [-(cr * sp * cy + sr * sy), cy * sr - cr * sp * sy, cr * cp]])
# ------------------------------------------------------------------ files and tables
cpp = os.path.join(ROOT, 'Calyx', 'Source', 'Calyx', 'FoundryYard.cpp'); s = open(cpp, encoding='utf-8').read(); files = sorted(f for f in os.listdir(os.path.join(ART, 'mesh')) if f.endswith('.reach')); have = {f.split('.')[0][10:] for f in files}
live = os.path.join(ROOT, 'Calyx', 'Source', 'Calyx', 'FoundryYard.cpp'); print('     reading', os.path.relpath(cpp, ROOT), '' if not os.path.exists(live) or open(live, encoding='utf-8').read() == s else '- NOTE: the copy in Calyx/Source/Calyx differs'); parts = re.findall(r'TEXT\("(\w+)"\)', s[s.index('Parts[] ='):s.index('DrawWithin')]); kinds = re.findall(r'TEXT\("(\w+)"\)', s[s.index('Kinds[] ='):s.index('struct FPiece')]); expect(set(parts) | set(kinds) == have and len(parts) + len(kinds) == len(have), f'{len(have)} meshes, the same ones in C++ {sorted((set(parts) | set(kinds)) ^ have)}'); expect(tuple(kinds) == LOOSE, 'kinds in the order the table was baked')
places, solids = (json.load(open(os.path.join(ART, f))) for f in ('places.json', 'solids.json')); n = s[s.index('// >>> pieces'):s.index('// <<< pieces')].count('{'); k = s[s.index('// >>> solids'):s.index('// <<< solids')].count('{'); expect(n == sum(map(len, places.values())) and k == len(solids) - 1, f'{n} loose pieces and {k} solids baked'); expect(max(abs(v) for r in places.values() for q in r for v in q) < 32767, 'every number fits its type')
M = {f.split('.')[0][10:]: read(os.path.join(ART, 'mesh', f)) for f in files if '.lod0.' in f}; tris = {k: len(v[3]) for k, v in M.items()}; near = sum(v for k, v in tris.items() if k not in LOOSE); loose = sum(tris[k] * len(places[k]) for k in places)
expect(all(np.isfinite(v[0]).all() and (np.abs(np.linalg.norm(v[1], axis=1) - 1) < .01).all() for v in M.values()), 'points finite, normals one long'); expect(near < 1500000, f'{near:,} triangles of scenery in {len(parts)} draws, largest {max(tris.items(), key=lambda q: q[1])}'); print(f'     {loose:,} triangles of loose pieces at the nearest detail; source files {sum(os.path.getsize(os.path.join(ART, "mesh", f)) for f in files) / 1e6:.0f} MB, maps {sum(os.path.getsize(os.path.join(ART, "tex", f)) for f in os.listdir(os.path.join(ART, "tex"))) / 1e6:.0f} MB')
for k, (p, n_, c, t) in M.items(): # wound outwards, as the importer expects
    f = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]]); share = ((f * n_[t].sum(1)).sum(1) < 0).mean()
    if share > .01 and k not in LOOSE: expect(False, f'{k}: {share:.1%} of triangles face inwards')
# ------------------------------------------------------------------ what Unreal would refuse
lost, flat = {}, {}
for f in files:
    for m_, p_, n_, uv_, c_, t_ in topology.read(os.path.join(ART, 'mesh', f)):
        r = topology.refused(t_); lost.update({f[10:-6]: r} if r else {}); z = int(topology.flat_uv(p_, uv_, t_).sum()) if m_ == 'rock' or 'Hall' in f else 0; flat.update({f[10:-6]: z} if z else {})
expect(not lost, f'no edge holds more than two triangles, in all {len(files)} files {lost}'); expect(not flat, f'rock and hall have a tangent everywhere {flat}')
# ------------------------------------------------------------------ the court
p = M['Ground'][0]; r = np.hypot(p[:, 0], p[:, 1]); expect(np.abs(p[r < 2900][:, 2]).max() < .01, 'ground level inside 29 m'); high = []
for k, (p, *_ ) in M.items():
    if k in LOOSE: continue
    r = np.hypot(p[:, 0], p[:, 1]); q = p[((r < 2895) & (p[:, 2] > 2.) & (p[:, 2] < 210)) | (r < 2800) & (p[:, 2] > 2.)]
    if len(q): high.append((k, round(float(q[:, 2].min())), round(float(np.hypot(q[:, 0], q[:, 1]).min()))))
expect(not high, f'nothing built stands in the court {high}'); z = M['Paving'][0][:, 2]; expect(z.max() < 1.9, f'paving and rails at most {z.max():.1f} cm proud'); q = np.array([v for k in ('Weed', 'Straw', 'Bloom', 'Cushion', 'Yucca', 'RockC') for v in places[k]], float); expect(np.hypot(q[:, 0], q[:, 1]).min() > 2600, f'growth stays {np.hypot(q[:, 0], q[:, 1]).min() / 100:.1f} m from the middle')
# ------------------------------------------------------------------ solids against stone: the first thing met at chest height, every two degrees
g = np.random.default_rng(1); pts = []
def sample(p, t):
    a, b, c = p[t[:, 0]], p[t[:, 1]], p[t[:, 2]]; keep = (np.minimum(np.minimum(a[:, 2], b[:, 2]), c[:, 2]) < 175) & (np.maximum(np.maximum(a[:, 2], b[:, 2]), c[:, 2]) > 55) & (np.hypot(*a[:, :2].T) < 4200); a, b, c = a[keep], b[keep], c[keep]; w = np.linalg.norm(np.cross(b - a, c - a), axis=1) / 2; k = np.minimum(np.ceil(w / 60).astype(int), 4000); i = np.repeat(np.arange(len(a)), k); u, v = g.random((2, len(i))); f = u + v > 1; u, v = np.where(f, 1 - u, u), np.where(f, 1 - v, v); q = a[i] + (b - a)[i] * u[:, None] + (c - a)[i] * v[:, None]; pts.append(q[(q[:, 2] > 55) & (q[:, 2] < 175)][:, :2])
for k, (p, _, _, t) in M.items():
    if k in LOOSE or k in ('Cloth', 'Ground'): continue
    sample(p, t)
for k in ('RockA', 'RockB', 'Spill'):
    p, _, _, t = M[k]
    for x, y, z, yaw, pitch, roll, wide, tall in places[k]: sample(rotate(p * (wide / 100, wide / 100, tall / 100), yaw, pitch, roll) + (x, y, z), t)
Q = np.concatenate(pts); R_, B = np.hypot(*Q.T), np.degrees(np.arctan2(Q[:, 1], Q[:, 0])); diff = []
for b in np.arange(-180, 180, 2.):
    d = np.abs((B - b + 180) % 360 - 180) < .45; seen = np.percentile(R_[d], .5) if d.any() else 9e9; ux, uy = math.cos(math.radians(b)), math.sin(math.radians(b)); hit = 9e9
    for o in solids:
        if o['name'] == 'floor' or o['at'][2] - o['half'][2] > 115 or o['at'][2] + o['half'][2] < 115: continue
        c, sn = math.cos(math.radians(o['yaw'])), math.sin(math.radians(o['yaw'])); dx, dy = -o['at'][0], -o['at'][1]; l = (dx * c + dy * sn, -dx * sn + dy * c); v = (ux * c + uy * sn, -ux * sn + uy * c); t0, t1 = 0, 1e9
        for a in (0, 1):
            if abs(v[a]) < 1e-6: t1 = t1 if abs(l[a]) < o['half'][a] else -1; continue
            p0, p1 = sorted(((-o['half'][a] - l[a]) / v[a], (o['half'][a] - l[a]) / v[a])); t0, t1 = max(t0, p0), min(t1, p1)
        if t0 < t1: hit = min(hit, t0)
    diff.append((b, seen, hit))
D = np.array(diff); D = D[np.abs(D[:, 0]) < 177] # the doorway is meant to be walked through, over the sunken foot of the hoop
ahead = D[:, 1] - D[:, 2]; inside = (D[:, 1] < 4000); worst = D[np.argsort(-np.abs(ahead))[:6]]; expect((ahead < 60).all(), f'no solid stands more than {ahead.max():.0f} cm in front of what is drawn'); expect((ahead > -75).all(), f'nobody sinks more than {-ahead.min():.0f} cm into it'); print('     furthest ahead:', [tuple(int(v) for v in w) for w in D[np.argsort(-ahead)[:5]]]); print('     median gap %.0f cm; worst (bearing, drawn, solid):' % np.median(np.abs(ahead)), [tuple(int(v) for v in w) for w in worst])
# ------------------------------------------------------------------ the Reach must not show over the walls
bins = 360; wall = [M[k][0] for k in M if k.startswith(('Cliff', 'High', 'Far'))]; W = np.concatenate(wall)
def horizon(eye, P): v = P - eye; d = np.hypot(v[:, 0], v[:, 1]); e = np.degrees(np.arctan2(v[:, 2], d)); a = ((np.degrees(np.arctan2(v[:, 1], v[:, 0])) % 360) / 360 * bins).astype(int) % bins; out = np.full(bins, -90.); np.maximum.at(out, a, e); return out
vista = os.path.join(ROOT, 'assets', 'vista'); rp, rn, _, rt = read(os.path.join(vista, 'mesh', 'SM_VistaRanges.lod0.reach')); rp = rp - (180000, 0, 0); mid = rp[rt].mean(1); fn = np.cross(rp[rt[:, 1]] - rp[rt[:, 0]], rp[rt[:, 2]] - rp[rt[:, 0]]); fn *= np.sign((fn * rn[rt].sum(1)).sum(1))[:, None]; wood = np.fromfile(os.path.join(vista, 'forest.bin'), '<f4').reshape(-1, 8)[:, :3] + (-180000, 0, 1800); worst = (99, 0, 0); lowest = 99
for x, y in [(0, 0)] + [(q * math.cos(a), q * math.sin(a)) for q in (1500, 2850) for a in np.arange(0, 6.28, .524)]:
    for z in (170, 620): eye = np.array((x, y, z)); h = horizon(eye, W); h = np.minimum(np.minimum(h, np.roll(h, 1)), np.roll(h, -1)); far = np.concatenate([mid[(fn * (mid - eye)).sum(1) < 0], wood]); gap = h - horizon(eye, far); i = int(gap.argmin()); worst = min(worst, (round(float(gap[i]), 1), i, (round(x), round(y), z))); lowest = min(lowest, h.min())
expect(worst[0] > 0, f'the Reach stays hidden from 50 places. Closest call {worst[0]} degrees under the wall, at bearing {worst[1]} from {worst[2]}'); expect(lowest > 2, f'the skyline never drops below {lowest:.1f} degrees, so no edge of the world shows')
print('FOUNDRY CHECK', 'PASSED' if not bad else f'{len(bad)} FAILED'); sys.exit(bool(bad))
