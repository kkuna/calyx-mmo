"""Checks the wardrobe without Unreal or Blender, and draws small previews on the processor.

"C:/Program Files/Blender Foundation/Blender 5.3/5.3/python/bin/python.exe" scripts/wardrobe_check.py [files] [fit [pose ...]] [look <sheet> ...]
  files  reads every exported file back: bones, bind pose, weights, UV sets, slots, triangles, place
  fit    distances to body, mantle and slung gear in play-like poses
  look   draws a sheet from SHOTS into assets/wardrobe/qa. An outfit is five digits: head, chest, gloves, legs, back
"""
import re, sys; from pathlib import Path; sys.path.insert(0, str(Path(__file__).parent))
from wardrobe_kit import *
SX, SY, SZ = (1, 0, 0), (0, 1, 0), (0, 0, 1)
RELAXED = [('upperarm_l', SY, 25.), ('upperarm_r', SY, -25.)]
POSES = dict(bind=[], relaxed=RELAXED,  # the same poses as outfit_check.py
    bow=[('spine_03', SZ, 25), ('upperarm_l', SY, -38), ('upperarm_l', SZ, -62), ('upperarm_r', SY, 30), ('upperarm_r', SZ, 50), ('lowerarm_r', SZ, 80)],
    run=[('pelvis', SX, 9), *RELAXED, ('thigh_l', SX, -55), ('calf_l', SX, 75), ('thigh_r', SX, 26), ('calf_r', SX, 40), ('upperarm_l', SX, 38), ('lowerarm_l', SX, -70), ('upperarm_r', SX, -38), ('lowerarm_r', SX, -70)],
    crouch=[('pelvis', SX, 14), *RELAXED, ('thigh_l', SX, -80), ('calf_l', SX, 95), ('thigh_r', SX, -35), ('calf_r', SX, 80)])
TRAIL = dict(run=(0, 17, 4))  # the component's Swing at a run
WORN = [(None, 'ForgeVisor'), ('WeaverCoat', 'FoundryCuirass'), (None, 'BullGauntlets'), ('ReedGaiters', 'FurnaceGreaves'), ('ReedCharm', None)]
def pieces(code):
    """File names for an outfit, as SeekerWardrobe.cpp chooses them."""
    h, c, g, l, b = (int(x) for x in code); out = [('fitting', 'SKM_ReedCrown')] if h == 1 else []
    for n, t in zip((h, c, g, l, b), WORN):
        if n and t[n - 1]: out.append(('wardrobe', 'SKM_' + t[n - 1]))
    if c and b != 2: out.append(('wardrobe', ('SKM_WeaverEpaulettes', 'SKM_FoundrySpaulders')[c - 1]))
    if g == 1: out.append(('fitting', 'SKM_SpoolGuards'))
    if b == 2: out.append(('seeker', 'SKM_SeekerMantle'))
    if not c: out.append(('outfit', 'SKM_SeekerDrape'))
    return out
HEX = lambda h: np.array([(c / 12.92 if c < .04045 else ((c + .055) / 1.055) ** 2.4) for c in (((h >> s) & 255) / 255 for s in (16, 8, 0))])
def dyes(path): return [(r[0], *[int(x, 16) for x in r[1:6]], int(r[6])) for r in re.findall(r'\{\s*TEXT\("([^"]+)"\),\s*0x(\w+),\s*0x(\w+),\s*0x(\w+),\s*0x(\w+),\s*0x(\w+),\s*(\d)\s*\}', path.read_text(encoding='utf-8'))]
LOOKS = ROOT / 'Calyx/Source/Calyx/SeekerAppearanceComponent.cpp'
A = ROOT / 'assets'
def temper(t): k = np.array([0, .3, .55, .78, 1.]); c = np.array([(1, 1, 1), (1.9, 1.25, .5), (1.25, .55, .55), (.62, .5, 1.25), (.5, .95, 1.7)]); return np.stack([np.interp(t, k, c[:, i]) for i in range(3)], 1)
def material(slot, dye):
    """The recipes of wardrobe_import.py, fitting_import.py and outfit_import.py."""
    if slot in ('M_WardrobeCloth', 'M_SeekerDrape'):
        d, n = ('wardrobe', 'T_Wardrobe_{}.png') if slot == 'M_WardrobeCloth' else ('outfit', 'T_Drape_{}.png'); p, q, t = (read_png(A / d / 'import' / n.format(k), 2048) for k in ('Pattern', 'Weave' if d == 'wardrobe' else 'Cloth', 'Normal')); wool, second, shade, trim, paint = (HEX(h) for h in dye[1:6])
        def look(uv, s):
            u = uv['Detail' if 'Detail' in uv else 'UV']; a, b, m = texel(p, u), texel(q, u), texel(t, u); ao = uv['Shade'][:, 0] if 'Shade' in uv else np.ones(len(u)); c = np.broadcast_to(wool, (len(u), 3)); fig = b[:, dye[6] - 1:dye[6]] if dye[6] else 0
            for col, k in ((second, fig), (shade, a[:, 2:3]), (trim, a[:, :1]), (paint, a[:, 1:2])): c = mix(c, col, k)
            return c * a[:, 3:4] * 2 * (.4 + .6 * ao)[:, None], b[:, 2], np.zeros(len(u)), 0, ao, (m[:, :2] - .5) * (2, -2)
        return look
    if slot == 'M_Fitting':
        pal = read_png(A / 'fitting/import/T_Fitting_Palette.png', 32); det, slo = read_png(A / 'fitting/import/T_Fitting_Detail.png', 1024), read_png(A / 'fitting/import/T_Fitting_Slope.png', 1024)
        def look(uv, s):
            i = np.clip((uv['Palette' if 'Palette' in uv else 'Material'][:, 0] * 32).astype(int), 0, 31); T, mrg, g, bare = (pal[r, i] for r in range(4)); D, S = texel(det, uv['Detail']), texel(slo, uv['Detail']); ao, wear = uv['Shade'][:, 0], 1 - uv['Shade'][:, 1]; rub = np.minimum(wear * bare[:, 0] * (.35 + D[:, 1]) * 1.1, 1); green = bare[:, 1] * (1 - rub) * np.clip((D[:, 3] * .7 + (1 - ao) * .8 - .62) * 2.2, 0, .6); c = T[:, :3] ** 2
            for k, lo, hi in ((0, .62, 1.2), (1, .72, 1.2), (2, .5, 1.25)): c = c * (1 + g[:, k] * (mix(lo, hi, D[:, k]) - 1))[:, None]
            c = mix(mix(c * (.8 + .4 * D[:, 3:4]), np.array((.72, .42, .24)), rub[:, None]), np.array((.05, .16, .13)), green[:, None]); sl = np.stack([(S[:, 0] - .5) * 2.4 * g[:, 0] + (S[:, 1] - .5) * .45 * g[:, 1] + (S[:, 3] * 2 - 1) * -.51 * g[:, 2], (.5 - S[:, 2]) * .45 * g[:, 1] + (S[:, 3] * 2 - 1) * .62 * g[:, 2]], 1) * (1, -1); return c * (.35 + .65 * ao)[:, None], np.clip(mrg[:, 1] + .3 * green + (.5 - D[:, 1]) * g[:, 1] * .24, 0, 1), np.clip((mrg[:, 0] + .3 * rub) * (1 - green), 0, 1), T[:, :3] ** 2 * mrg[:, 2:3] * 6, ao, sl
        return look
    if slot in ('M_WardrobeForged', 'M_SeekerMantle'):
        C, O, B = (read_png(A / 'seeker/import' / f'T_Mantle_{k}.png', 1024) for k in ('BaseColor', 'ORM', 'Normal'))
        def look(uv, s):
            u = uv['Detail' if 'Detail' in uv else 'UV']; c, o, m = np.maximum(texel(C, u)[:, :3], 0) ** 2.2, texel(O, u), texel(B, u); n = len(u); ao, wear, heat, glow = (np.ones(n), np.zeros(n), np.zeros(n), np.zeros(n)) if 'Shade' not in uv else (uv['Shade'][:, 0], 1 - uv['Shade'][:, 1], uv['Material'][:, 0], 1 - uv['Material'][:, 1]); bare = wear * o[:, 2] * .8; c = mix(c * ((1 + .4 * o[:, 2:3]) if 'Shade' in uv else 1) * (1 + (temper(heat) - 1) * o[:, 2:3]), c * .45 + np.array((.34, .31, .27)), bare[:, None]); return c * (.3 + .7 * ao)[:, None], np.clip(o[:, 1] - .12 * bare, 0, 1), o[:, 2], np.array((1., .27, .045)) * (glow * 2.6)[:, None], ao * o[:, 0], (m[:, :2] - .5) * (1.6, -1.6)
        return look
    if slot == 'M_SeekerDrapeTrim':
        C, O = read_png(A / 'outfit/import/T_DrapeTrim_Color.png', 1024), read_png(A / 'outfit/import/T_DrapeTrim_GRM.png', 1024)
        def look(uv, s): c, o = texel(C, uv['UV'])[:, :3] ** 2.2, texel(O, uv['UV']); return c, o[:, 1], o[:, 2], c * o[:, :1] * 3, np.ones(len(c)), None
        return look
    C = read_png(A / 'seeker/import/T_Seeker_BaseColor.png', 2048)[..., :3] ** 2.2; return lambda uv, s: (texel(C, uv['UV']), np.full(len(s), .72), np.zeros(len(s)), 0, np.ones(len(s)), None)
def several(slots, dye):
    made = [material(s, dye) for s in slots]
    if len(made) == 1: return made[0]
    def look(uv, s):
        n = len(s); out = [np.zeros((n, 3)), np.zeros(n), np.zeros(n), np.zeros((n, 3)), np.ones(n), np.zeros((n, 2))]
        for i, f in enumerate(made):
            m = s == i
            if m.any():
                for o, v in zip(out, f({k: u[m] for k, u in uv.items()}, s[m])):
                    if v is not None: o[m] = v
        return out
    return look
def gear(M, held):
    """Quiver, bow and spear as simple tubes, from outfit_check.py."""
    V, F = [], []
    def tube(path, r, fx, fy, place, sides=12): b = sum(len(v) for v in V); P = np.array(path, float); r = np.broadcast_to(r, len(P)); a = np.arange(sides) * 2 * np.pi / sides; ax = np.abs(P[-1] - P[0]).argmax(); o = [k for k in range(3) if k != ax]; Q = np.repeat(P, sides, 0); Q[:, o[0]] += (np.cos(a)[None] * r[:, None] * fx).ravel(); Q[:, o[1]] += (np.sin(a)[None] * r[:, None] * fy).ravel(); V.append(Q @ place[:3, :3].T + place[:3, 3]); F.extend([t for i in range(len(P) - 1) for k in range(sides) for a_, b_, c, d in [(b + i * sides + k, b + i * sides + (k + 1) % sides, b + (i + 1) * sides + (k + 1) % sides, b + (i + 1) * sides + k)] for t in ((a_, b_, c), (a_, c, d))])
    def spot(p, x, z, bone): x, z = unit(x), np.array(z, float); z = unit(z - x * (z @ x)); T = np.eye(4); T[:3, 0], T[:3, 1], T[:3, 2], T[:3, 3] = x, np.cross(z, x), z, p; T[1] *= -1; return M[J[bone]] @ T
    q = spot((-7, -15, 112), (0, -1, 0), (-.45, 0, .9), 'spine_03'); tube([(0, 0, z) for z in (-24, -23, 0, 20, 22)], [3.5, 4.8, 5.6, 6.2, 6.], 1, .8, q); [tube([(x, y, 10), (x * 1.15, y * 1.15, 36)], .5, 1, 1, q, 6) for x, y in ((2.9, 0), (1.4, 2.9), (-1.4, 2.9), (-2.9, 0), (-1.4, -2.9), (1.4, -2.9))]
    limb = lambda z: (lambda t: (-1.5 + 5.5 * np.sin(t * np.pi * .8) - 21 * t ** 3 + 46.8 * max(0, t - .88), 0, z))(abs(z) / 70)
    if held != 'bow': z = np.linspace(-70, 70, 41); tube([limb(k) for k in z], [2.1 - 1.35 * abs(k) / 70 for k in z], .62, 1, spot((-2, -22, 122), (0, -1, 0), (.5, 0, .86), 'spine_05'), 10)
    else: tube([(x, 0, 0) for x in np.linspace(-78, 150, 40)], 1.5, 1, 1, spot((16, -19, 92), (-.42, 0, .9), (0, -1, 0), 'spine_05'), 10)
    return np.vstack(V), np.array(F)
def posed(d, M, name):
    q, R = skin(d['P'], d['W'], M, 1); N = np.einsum('fij,fj->fi', R[d['F'].ravel()], d['N'].reshape(-1, 3)).reshape(-1, 3, 3)
    if name in TRAIL:
        sway = np.zeros(len(q)); cl = [i for i, s in enumerate(d['slots']) if s in ('M_WardrobeCloth', 'M_SeekerDrape')]; f = np.isin(d['S'], cl); u = d['UV'].get('Material', d['UV'].get('Motion'))
        if u is not None and f.any(): sway[d['F'][f].ravel()] = (1 - u[f][..., 1] if 'Material' in d['UV'] else u[f][..., 0]).ravel()
        q = q + sway[:, None] * np.array(TRAIL[name])
    return q, N
def scene(code, dye, pose_, held, hair, far):
    M = pose(POSES[pose_]); b = load_body(); n = np.cross(b['P'][b['F'][:, 1]] - b['P'][b['F'][:, 0]], b['P'][b['F'][:, 2]] - b['P'][b['F'][:, 0]]); v = np.zeros_like(b['P']); [np.add.at(v, b['F'][:, k], n) for k in range(3)]; b.update(N=unit(v)[b['F']], slots=['body'], UV={'UV': b['UV']}, S=b['S'] * 0)
    if hair: body = read_fbx(A / 'kin/import/SKM_KinBody_LOD1.fbx'); body.update(slots=['body'], S=body['S'] * 0, UV={'UV': body['UV']['UV']}); h = read_fbx(A / 'kin/import/SKM_KinHead_Long_LOD1.fbx'); h.update(slots=['body'], S=h['S'] * 0); k = read_fbx(A / f'kin/import/SKM_KinHair_{hair}_LOD1.fbx'); k.update(slots=['hair'], S=k['S'] * 0); all_ = [body, h, k]
    else: all_ = [b]
    for d, f in pieces(code): p = A / d / 'import' / f'{f}{"_LOD1" if far and d in ("wardrobe", "fitting") else ""}.fbx'; all_ += [read_fbx(p)] if p.is_file() else []
    out = []
    for d in all_: q, N = posed(d, M, pose_); look = (lambda uv, s: (np.full((len(s), 3), (.035, .022, .016)), np.full(len(s), .6), np.zeros(len(s)), 0, np.ones(len(s)), None)) if d['slots'] == ['hair'] else several(d['slots'], dye); out.append(dict(P=q, F=d['F'], N=N, UV=d['UV'], S=d['S'], look=look))
    if held: V, F = gear(M, held); n = unit(np.cross(V[F[:, 1]] - V[F[:, 0]], V[F[:, 2]] - V[F[:, 0]])); out.append(dict(P=V, F=F, N=np.repeat(n[:, None], 3, 1), UV={'UV': np.zeros((len(F), 3, 2))}, S=np.zeros(len(F), int), look=lambda uv, s: (np.full((len(s), 3), (.11, .06, .035)), np.full(len(s), .7), np.zeros(len(s)), 0, np.ones(len(s)), None)))
    return out
def draw(job):
    code, dye, pose_, held, hair, aim, dist, az, el, size, far = job; a, e = np.radians(az), np.radians(el); aim = np.array(aim, float); eye = aim + np.array((np.sin(a) * np.cos(e), -np.cos(a) * np.cos(e), np.sin(e))) * dist; return picture(scene(code, dyes(LOOKS)[dye], pose_, held, hair, far), eye, aim, 1.55, *size)
S_ = (640, 400)
def shot(code, az, dye=0, pose_='relaxed', held='spear', hair=None, aim=(0, 0, 92), dist=330, el=6, size=S_, far=False): return (code, dye, pose_, held, hair, aim, dist, az, el, size, far)
SHOTS = dict(
    weaver=[shot('11111', a) for a in (180, 150, 20, -40)], foundry=[shot('22222', a, 1) for a in (180, 150, 20, -40)], foundry_bare=[shot('22220', a, 1, held=None) for a in (180, 150, 20, -40)], weaver_bare=[shot('01010', a, held=None) for a in (180, 130, 0, -40)],
    chest=[shot('01000', 180, aim=(0, 0, 118), dist=150, held=None), shot('01000', 25, aim=(0, 0, 118), dist=150, held=None), shot('02000', 180, 1, aim=(0, 0, 118), dist=150, held=None), shot('02000', 25, 1, aim=(0, 0, 118), dist=150, held=None)],
    head=[shot('20000', a, 1, hair=h, aim=(0, 0, 171), dist=90, held=None) for a, h in ((180, None), (20, None), (145, 'Puff'), (90, 'Plait'))], limbs=[shot('00210', -60, 2, aim=(-36, -4, 108), dist=85, held=None), shot('00210', 170, 2, aim=(36, -4, 108), dist=85, held=None), shot('00210', 180, 2, aim=(0, 0, 35), dist=120, held=None), shot('00210', 35, 2, aim=(0, 0, 35), dist=120, held=None)],
    greaves=[shot('00020', a, 3, aim=(0, 0, 45), dist=150, held=None) for a in (180, 20, 90, -130)], back=[shot('00001', 180, 4, aim=(0, 0, 122), dist=140), shot('01001', 180, 4, aim=(0, 0, 122), dist=140), shot('02001', 205, 4, aim=(0, 0, 122), dist=140), shot('00001', 15, 4, aim=(0, 0, 130), dist=130)],
    stride=[shot('02020', 30, 1, 'run', held=None, aim=(0, 0, 75), dist=220), shot('02020', 70, 1, 'crouch', held=None, aim=(0, 0, 70), dist=220), shot('01010', 30, 0, 'run', held=None, aim=(0, 0, 75), dist=220), shot('01010', 70, 0, 'crouch', held=None, aim=(0, 0, 70), dist=220)],
    move=[shot('11111', 200, 2, 'run'), shot('22220', 200, 5, 'run'), shot('12221', 160, 6, 'bow', 'bow'), shot('21112', 215, 7, 'crouch')], mixed=[shot('21212', 165, 2, hair='Coil'), shot('12121', 165, 3, hair='Plait'), shot('12112', 20, 4, hair='Crop'), shot('21221', 20, 6, hair='Puff')], far=[shot(c, 180, d, dist=900, size=(400, 260), far=True, aim=(0, 0, 95)) for c, d in (('11111', 0), ('22220', 1), ('22222', 2), ('00000', 3))])

def files(name):
    table = json.loads((A / 'wardrobe/import/wardrobe.json').read_text())['meshes'][name]; d = read_fbx(A / f'wardrobe/import/{name}.fbx'); ref = read_fbx(A / 'fitting/import/SKM_SpoolGuards_LOD1.fbx')['binds']; W = d['W']; off = max(np.abs(d['binds'][n] - ref[n]).max() for n in ref); e = np.sort(np.stack([d['F'], np.roll(d['F'], -1, 1)], 2).reshape(-1, 2), 1); _, c = np.unique(e, axis=0, return_counts=True); uv = d['UV']; faults = []; T = d['P'][d['F']]; n = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]); turned = ((unit(n)[:, None] * d['N']).sum(2) < -.2).any(1).mean()
    for bad, said in ((len(d['binds']) != 89, 'bones'), (off > 1e-4, 'bind pose'), (np.abs(W.sum(1) - 1).max() > .01, 'weights'), ((W > 0).sum(1).max() > 4, 'more than four bones'), (list(uv) != ['Detail', 'Material', 'Shade'], 'UV sets'), (len(d['F']) != table['triangles'], 'triangles'), (np.abs(np.array([d['P'].min(0), d['P'].max(0)]) - table['box']).max() > .02, 'box'), (d['slots'] != table['slots'] or set(d['S']) != set(range(len(d['slots']))), 'slots'), (not all(np.isfinite(x).all() for x in (d['P'], d['N'], *uv.values())), 'numbers'), (max(np.abs(x).max() for x in (uv['Material'], uv['Shade'])) > 1.0001, 'data range'), (turned > .001, f'normals against faces {turned:.4f}')):
        if bad: faults.append(said)
    return f"{'FAIL ' + ', '.join(faults) if faults else 'ok  '} {name}: {len(d['P'])} points, {len(d['F'])} triangles, {len(d['slots'])} slots", bool(faults)
def nearest(cloud, q):
    """Index of and distance to the closest point of a cloud, for each q. Small batches, so it stays light on memory."""
    c = np.asarray(cloud, np.float32); cc = (c * c).sum(1); J_ = np.concatenate([(cc - 2 * (b @ c.T)).argmin(1) for b in np.array_split(np.asarray(q, np.float32), max(1, len(q) * len(c) // 12000000))]); return J_, np.linalg.norm(cloud[J_] - q, axis=1)
def fit(pose_):
    M = pose(POSES[pose_]); b = load_body(); V = skin(b['P'], b['W'], M); T = V[b['F']]; cloud = T.mean(1); n = unit(np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0])); d = read_fbx(A / 'seeker/import/SKM_SeekerMantle.fbx'); near = [sprinkle(*gear(M, h), .8)[0] for h in ('spear', 'bow')] + [sprinkle(skin(d['P'], d['W'], M), d['F'], .8)[0]]; out = [f'-- {pose_}']; rng = np.random.default_rng(1)
    for f in ('ForgeVisor', 'WeaverCoat', 'WeaverEpaulettes', 'FoundryCuirass', 'FoundrySpaulders', 'BullGauntlets', 'ReedGaiters', 'FurnaceGreaves', 'ReedCharm'):
        d = read_fbx(A / f'wardrobe/import/SKM_{f}_LOD1.fbx'); q, _ = posed(d, M, pose_); q = q[rng.permutation(len(q))[:1500]]; i, x = nearest(cloud, q); x = np.where(((q - cloud[i]) * n[i]).sum(1) >= 0, x, -x); g = [nearest(c, q)[1].min() for c in near]  # negative beneath the clothes
        out.append(f'   {f:17} {100 * (x < -.4).mean():5.1f}% under the clothes, deepest {max(0, -x.min()):4.1f}, {100 * (x < -2).mean():4.1f}% by over 2 | slung bow {g[0]:4.1f}, slung spear {g[1]:4.1f}, mantle {g[2]:4.1f} cm')
    return '\n'.join(out)
if __name__ == '__main__':
    a = sys.argv[1:] or ['files', 'fit']; bad = False  # one process, one thing at a time: other local jobs need the memory
    if 'files' in a:
        for n in json.loads((A / 'wardrobe/import/wardrobe.json').read_text())['meshes']: said, fault = files(n); print(said, flush=True); bad |= fault
    if 'fit' in a:
        for n in [p for p in POSES if p in a] or POSES: print(fit(n), flush=True)
    if 'look' in a:
        for n in a[a.index('look') + 1:] or SHOTS: write_png(QA / f'{n}.png', np.hstack([draw(j) for j in SHOTS[n]])); print(n, flush=True)
    sys.exit(bad)
