"""Checks the kinetic shield and quiver without Unreal, from the exported files alone.

blender -b --factory-startup --python scripts/armory_check.py -- [files] [measure] [look <name>]
  files     reads every .arm back, tests it and compares it with armory.json and the numbers in SeekerArmoryComponent.cpp
  measure   clearances from body, cape, guards, mantle and slung weapons in play-like poses
  look      small previews by Cycles on the processor, in assets/armory/qa: pieces, carry, guard, stow, far
carry() repeats the component's own placement in Unreal's axes. Keep the two alike.
"""
import sys; from pathlib import Path; sys.path.insert(0, str(Path(__file__).parent))
import re, struct
import armory_build as ab
import fitting_build as fb
import outfit_check as oc
from outfit_check import *
MESH, TEX, QA = ab.MESH, ab.TEX, ab.QA
INFO = json.loads((MESH / 'armory.json').read_text()); FL = np.diag((1., -1, 1, 1)); unit = lambda v: v / np.linalg.norm(v); SHIELD_PARTS = ('Plate', 'LeafL', 'LeafR', 'TipL', 'TipR')
DELAY = dict(LeafR=0, LeafL=.06, TipR=.24, TipL=.3)
def read(name, lod=0):
    b = (MESH / f'{name}.lod{lod}.arm').read_bytes(); magic, nv, nt = struct.unpack_from('<4sII', b); assert magic == b'ARM1' and len(b) == 12 + nv * 48 + nt * 12, name; return np.frombuffer(b, '<f4', nv * 12, 12).reshape(nv, 12).astype(float), np.frombuffer(b, '<u4', nt * 3, 12 + nv * 48).reshape(nt, 3).astype(int)

# ---------------------------------------------------------------- poses, in scene space
def about(axis, a): return np.array(Matrix.Rotation(a, 3, Vector(axis)))
def between(a, b): return np.array(Vector(a).rotation_difference(Vector(b)).to_matrix())
def strike(M, palm, face, up, pole):
    """CalyxAnim's left arm: a fist round an upright bar, the back of the hand to the shield's face. Inputs in mesh space."""
    f = lambda v: np.array(v, float) * (1, -1, 1); R = {n: np.array(frame(BONE[n])) for n in NAMES}; at_ = lambda n: (M[J[n]] @ R[n])[:3, 3]; S, E, H = at_('upperarm_l'), at_('lowerarm_l'), at_('hand_l'); a, b = np.linalg.norm(E - S), np.linalg.norm(H - E)
    face, up = unit(np.array(face, float)), np.array(up, float); up = unit(up - face * (up @ face)); fingers = np.cross(up, face); X, Z = fingers, -up; Q = np.stack([X, np.cross(Z, X), Z], 1); goal = f(np.array(palm) - Q @ (8.5, -3, 0))  # mesh space first, then across
    d = goal - S; L = min(np.linalg.norm(d), .995 * (a + b)); d = unit(d); p = f(pole); p = unit(p - d * (p @ d)); x = (a * a - b * b + L * L) / (2 * L); E2 = S + d * x + p * np.sqrt(max(a * a - x * x, 0)); H2 = S + d * L; M = M.copy()
    def spin(bones, T3, pivot):
        T = np.eye(4); T[:3, :3] = T3; T[:3, 3] = pivot - T3 @ pivot
        for n in bones: M[J[n]] = T @ M[J[n]]
    under = lambda r: [n for n in NAMES if r in chain(n)]; spin(under('upperarm_l'), between(E - S, E2 - S), S); H = (M[J['hand_l']] @ R['hand_l'])[:3, 3]; spin(under('lowerarm_l'), between(H - E2, H2 - E2), E2); now = (M[J['hand_l']] @ R['hand_l'])[:3, :3]; spin(under('hand_l'), np.diag((1, -1, 1)) @ Q @ np.diag((1, -1, 1)) @ now.T, H2)
    low = unit(H2 - E2); q = Matrix(((M[J['hand_l']] @ np.linalg.inv(M[J['lowerarm_l']]))[:3, :3]).tolist()).to_quaternion(); roll = 2 * np.arctan2(np.array(q)[1:] @ low, q.w); roll = (roll + np.pi) % (2 * np.pi) - np.pi  # the forearm carries the turn of the hand
    for n, part in (('lowerarm_twist_02_l', .34), ('lowerarm_twist_01_l', .69)): spin(under(n), about(low, roll * part), at_(n))
    along, palm_ = f(X), f(-Q[:, 1])  # the fingers close on the bar, by CalyxAnim's own angles
    for finger in ('index', 'middle', 'ring', 'pinky'):
        for j, bend in enumerate((63, 134, 181)):
            n = f'{finger}_0{j + 1}_l'; now = (M[J[n]] @ R[n])[:3, 0]; before = along if j == 0 else last; now = now if now @ before > 0 else -now; last = along * np.cos(np.radians(bend)) + palm_ * np.sin(np.radians(bend)); spin(under(n), between(now, last), at_(n))
    return M
def heading(yaw, pitch): y, p = np.radians(yaw), np.radians(pitch); f = np.array((-np.sin(y) * np.cos(p), np.cos(y) * np.cos(p), np.sin(p))); return f, np.array((np.sin(y) * np.sin(p), -np.cos(y) * np.sin(p), np.cos(p)))
def battle(chest, palm, yaw, pitch, pole, more=()):
    M = pose([('spine_03', Z_, -chest), ('upperarm_l', Y_, 25.), ('upperarm_r', Y_, -25.), *more]); c = (M[J['spine_05']] @ np.array(frame(BONE['spine_05'])))[:3, 3] * (1, -1, 1); return strike(M, c + (0, -2, 3) + np.array(palm, float), *heading(yaw, pitch), pole)
# CalyxBattlePose.cpp: SpearReady, SpearGuard and the blow of Thrust1. Chest heading, left palm, shield turn and pitch, elbow.
POSE = {n: (lambda t: (lambda: pose(t)))(oc.POSES[n]) for n in ('relaxed', 'run', 'swing', 'bow')}
POSE.update(ready=lambda: battle(20, (-3, 39, -20), -14, 5, (75, -10, -70)), guard=lambda: battle(14, (-9, 40, -4), -3, 7, (80, 0, -65)), thrust=lambda: battle(-24, (30, 8, -27), -62, 5, (65, -60, -50)))

# ---------------------------------------------------------------- the component's placement, in mesh space
def make(at_, X, Z): X, Z = unit(np.array(X, float)), np.array(Z, float); Z = unit(Z - X * (X @ Z)); T = np.eye(4); T[:3, 0], T[:3, 1], T[:3, 2], T[:3, 3] = X, np.cross(Z, X), Z, at_; return T
def source():
    """Constants from the component itself."""
    t = (ROOT / 'Calyx/Source/Calyx/SeekerArmoryComponent.cpp').read_text(); num = lambda s: [float(x.rstrip('f')) for x in re.findall(r'-?\d+\.?\d*f?', s)]
    def vec(name): return np.array(num(re.search(name + r'\(([^)]*)\)', t).group(1)))
    def one(name): return num(re.search(r'\b' + name + r' = (-?[\d.]+)f?', t).group(1))[0]
    hinges = {m[0]: (np.array(num(m[1])), float(m[2].rstrip('f')), float(m[3].rstrip('f'))) for m in re.findall(r'TEXT\("(\w+)"\), \w+, FVector\(([^)]*)\), (-?[\d.]+f?), (-?[\d.]+f?) \}', t)}; return vec, one, hinges
VEC, ONE, HINGE = source(); STOWARC = VEC('StowArc')
def leaf(name, opened):
    at_, swing, delay = HINGE[name]; t = (opened - delay) / .7; s = 0 if t < 0 else 1 + (t - 1) * .35 if t > 1 else t * t * (3 - 2 * t); T = np.eye(4); T[:3, :3] = ab.turn(np.radians(swing * s)); T[:3, 3] = at_; return T
def carry(M, raise_=0., stow=0., opened=0., guards=False):
    """Every piece's transform in mesh space for one pose. M is bind to posed, in scene space."""
    U = lambda n: FL @ (M[J[n]] @ np.array(frame(BONE[n]))) @ FL; bind = lambda n: FL @ np.array(frame(BONE[n])) @ FL; m = U('lowerarm_twist_01_l') @ np.linalg.inv(bind('lowerarm_twist_01_l')) @ make(VEC('MountAt'), VEC('MountOut'), VEC('MountUp')); o, a, p0 = m[:3, 0], -m[:3, 2], m[:3, 3]; h = U('hand_l'); D = ONE('Clear') + (ONE('ClearGuards') if guards else 0) + ONE('Kick') * 4 * opened * (1 - opened)
    back, thumb = h[:3, 1], -h[:3, 2]; ride = unit(o + a * ONE('RideLean')); ang = np.arccos(np.clip(ride @ back, -1, 1)); ax = np.cross(ride, back); n = about(unit(ax), ang * raise_) @ ride if ang > .01 else ride
    s = ONE('RideSlide') + (ONE('RaisedSlide') - ONE('RideSlide')) * raise_; lean = a @ n; c = p0 + a * s + n * (max(ONE('ReachHand') * lean, -ONE('ReachElbow') * lean) - s * lean + D); flat = lambda v, e: unit(v - n * (v @ n)) if np.linalg.norm(v - n * (v @ n)) > .1 else e; w = flat(thumb, np.array((0, 0, 1.))); r = flat(-a, w); phi = np.arctan2(np.cross(r, w) @ n, r @ w); up = about(unit(n), phi * raise_) @ r; arm = make(c, n, up)
    spine = U('spine_05') @ np.linalg.inv(bind('spine_05')); back_ = spine @ make(VEC('StowAt'), (0, -1, 0), VEC('StowUp')); T = arm
    if stow > 0: k = stow * stow * (3 - 2 * stow); T = np.eye(4); T[:3, :3] = np.array(Matrix(arm[:3, :3].tolist()).to_quaternion().slerp(Matrix(back_[:3, :3].tolist()).to_quaternion(), k).to_matrix()); T[:3, 3] = arm[:3, 3] * (1 - k) + back_[:3, 3] * k + np.array(STOWARC) * np.sin(k * np.pi)
    out = dict(Plate=T, Bracket=m)
    for n_ in ('LeafL', 'LeafR', 'TipL', 'TipR'): out[n_] = out[INFO['hinges'][n_]['parent']] @ leaf(n_, opened)
    if stow <= 0:
        sock = p0 + o * INFO['rim']; hub = (T @ (-ONE('HubDepth'), 0, 0, 1))[:3]; d = hub - sock; L = np.linalg.norm(d)
        if L < ONE('LongestStrut'): S = make(sock, d, T[:3, 2]); S[:3, 0] *= L / INFO['strut']; out['Strut'] = S
        palm = (h @ (8.5, -3, 0, 1))[:3]; q = np.linalg.inv(T) @ np.append(palm, 1); k = (-q[0] - .4) / INFO['grip']
        if raise_ > .5: G = np.eye(4); G[:3, 3] = q[:3]; G = T @ G; G[:3, 0] *= np.clip(k, .5, 1.8); out['Grip'] = G; out['_grip'] = k
    sp = U('spine_03') @ np.linalg.inv(bind('spine_03')); out['Quiver'] = sp @ make((-7, -15, 112), (0, -1, 0), (-.45, 0, .9)); return out
def drawn(T, name, lod=0): A, F = read(name, lod); return (A[:, :3] @ T[:3, :3].T + T[:3, 3]) * (1, -1, 1), F, A
def solid(places, names, lod=1):
    V, F, n = [], [], 0
    for k in names:
        if k in places: v, f, _ = drawn(places[k], k, lod); V.append(v); F.append(f + n); n += len(v)
    return np.vstack(V), np.vstack(F)

def files():
    ok = True
    def say(good, text): nonlocal ok; ok &= bool(good); print('ok   ' if good else 'FAIL ', text)
    for n, q in INFO['pieces'].items():
        for lod, want in enumerate(q):
            A, F = read(n, lod); P, N = A[:, :3], A[:, 3:6]; fn = np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]]); with_ = -(fn * N[F].mean(1)).sum(1) > 0; col = A[:, 8] * INFO['slots']
            tests = dict(count=len(F) == want['triangles'] and F.max() < len(A), box=np.allclose(P.min(0), want['min'], atol=.02), finite=np.isfinite(A).all(), normals=abs(np.linalg.norm(N, axis=1) - 1).max() < .01, winding=with_.mean() > (.97 if lod < 2 else .88), masks=A[:, 9:12].min() > -.01 and A[:, 9:12].max() < 1.01, palette=abs(col - np.floor(col) - .5).max() < .02); good = all(tests.values()); why = [k for k, v in tests.items() if not v]
            if lod == 0 or not good: say(good, f'{n} level {lod}: {len(F)} triangles, {with_.mean() * 100:.1f}% wound with their normals {why or ""}')
    m = INFO['mount']; say(np.allclose(VEC('MountAt'), m['at'], atol=.002) and np.allclose(VEC('MountOut'), m['out'], atol=.0002) and np.allclose(VEC('MountUp'), m['up'], atol=.0002), 'the component knows the bracket'); say(all(np.allclose(HINGE[n][0], h['at'], atol=.001) and abs(HINGE[n][1] - h['swing']) < .01 and HINGE[n][2] == DELAY[n] for n, h in INFO['hinges'].items()), 'the component knows the hinges'); say(abs(ONE('StrutLength') - INFO['strut']) + abs(ONE('GripLength') - INFO['grip']) + abs(ONE('SocketOut') - INFO['rim']) < 1e-4, 'the component knows the strut and the bar')
    for n in ('Detail', 'Slope', 'Palette'): i = bpy.data.images.load(str(TEX / f'T_Armory_{n}.png')); say(i.channels == 4 and tuple(i.size) == ((64, 4) if n == 'Palette' else (1024, 1024)), f'T_Armory_{n} {tuple(i.size)}')
    print('ARMORY FILES', 'OK' if ok else 'FAILED')

SHOWN = (('relaxed', 'spear', 0, 0, 0), ('run', 'spear', 0, 0, 0), ('swing', 'spear', 0, 0, 0), ('ready', 'spear', 0, 0, 0), ('thrust', 'spear', 0, 0, 0), ('guard', 'spear', 1, 0, .3), ('guard', 'spear', 1, 0, .5), ('guard', 'spear', 1, 0, .75), ('guard', 'spear', 1, 0, 1), ('relaxed', 'bow', 0, .25, 0), ('relaxed', 'bow', 0, .5, 0), ('relaxed', 'bow', 0, .75, 0), ('relaxed', 'bow', 0, 1, 0), ('run', 'bow', 0, 1, 0), ('swing', 'bow', 0, 1, 0), ('bow', 'bow', 0, 1, 0))
def near(a, V): return min((h[3] for p in V[::3] if (h := a.find_nearest(Vector(p)))[3] is not None))
def measure(d):
    P, F, W = d['body']; src = json.loads((fb.SOURCE / 'parts.json').read_text()); gp = fb.pieces(src, fb.Fit(load_body(), src), 'guards', False); gv = np.vstack([p['V'] for p in gp]); gw = np.vstack([np.repeat([[p['W'].get(n, 0) for n in NAMES]], len(p['V']), 0) for p in gp]); gf, n = [], 0
    for p in gp: gf += [tuple(int(i) + n for i in f) for f in p['F']]; n += len(p['V'])
    mv, mw, mf, _ = mantle(); trim = [f for f, m in zip(d['F'], d['M'])]; a, b = d['parts']['cape']
    for name, held, up, stow, opened in SHOWN:
        M = POSE[name](); cloth = worn(d, M, name); things = dict(body=tree_of(skin(P, W, M), F), cape=BVHTree.FromPolygons(cloth.tolist(), [tuple(f) for f in d['F']]), mantle=BVHTree.FromPolygons(skin(mv, mw, M).tolist(), mf.tolist()), slung=BVHTree.FromPolygons(*(lambda g: (g[0].tolist(), g[1]))(gear(M, held)))); guards = BVHTree.FromPolygons(skin(gv, gw, M).tolist(), gf)
        for worn_guards in (False, True) if not stow else (False,):
            T = carry(M, up, stow, opened, worn_guards); V, f = solid(T, SHIELD_PARTS); t = BVHTree.FromPolygons(V.tolist(), f.tolist()); said = [f'{k} {near(x, V):.1f} cm, {len(t.overlap(x))} cross' for k, x in things.items()] + ([f'guards {near(guards, V):.1f} cm, {len(t.overlap(guards))} cross'] if worn_guards else []); print(f'{name:8}{held:6}{"guards" if worn_guards else "":7}{opened if held == "spear" else stow:<5}', ' | '.join(said), f"| bar stretched {T['_grip']:.2f}" if '_grip' in T else '')
        if t.overlap(things['body']):
            hit = np.array(sorted({j for _, j in t.overlap(things['body'])})); at_ = W[F[hit]].sum((0, 1)); print(f'{"":14} meets', {NAMES[j]: int(100 * at_[j] / at_.sum()) for j in np.argsort(-at_)[:5]})
        q, f = solid(carry(M, up, stow, opened), ('Quiver',)); t = BVHTree.FromPolygons(q.tolist(), f.tolist())
        if name in ('relaxed', 'run', 'bow'): print(f'{"":14} quiver:', ' | '.join(f'{k} {near(x, q):.1f} cm, {len(t.overlap(x))} cross' for k, x in things.items() if k != 'slung'))

# ---------------------------------------------------------------- previews
OSL = '''
shader armory(color D = 0, float DA = 0, color T = 0, color Q = 0, color K = 0, color B = 0, point UV = 0, float AO = 1, float Wear = 0, float Fill = 0, float Charge = 0, float Shield = 0, float Open = 0,
  output color Base = 0, output float Metal = 0, output float Rough = .5, output color Glow = 0) {
  float tw = .5 + .5 * sin(6.28318 * (UV[0] * 20 + UV[1] * 24));
  float rub = min(clamp(Wear, 0, 1) * B[0] * (.35 + D[1]) * 1.25, 1), green = B[1] * (1 - rub) * clamp((DA * .7 + (1 - AO) * .8 - .66) * 2, 0, .55);
  color c = T * T; c *= 1 + K[0] * (mix(.62, 1.2, D[0]) - 1); c *= 1 + K[1] * (mix(.74, 1.2, D[1]) - 1); c *= 1 + K[2] * (mix(.5, 1.24, D[2]) - 1); c *= 1 + B[2] * (mix(.5, 1.25, tw) - 1); c *= .8 + .4 * DA;
  color bare = B[0] < .5 ? c * 2 : mix(c * 2.4 + .05, color(.60, .42, .24), B[1] > .1); c = mix(c, bare, rub); c = mix(c, color(.05, .15, .125), green); float lamp = Q[2] > 0; c *= 1 - .86 * lamp;
  Base = c * (.35 + .65 * AO); Metal = clamp((Q[0] + .5 * rub * (B[0] > .5)) * (1 - green), 0, 1); Rough = clamp(Q[1] - .1 * rub + .3 * green + (.5 - D[1]) * K[1] * .26 + (.5 - D[2]) * K[2] * .2, .12, 1);
  float lit = Fill < .01 ? .5 + .6 * Charge : max(smoothstep(Fill - .035, Fill + .015, Charge * 1.04), .10 * Open); lit += Shield * .7 * (Fill > .01);
  Glow = T * T * Q[2] * lit * lamp; }'''
def osl_material(charge, shield, opened):
    m = bpy.data.materials.new('armory'); m.use_nodes = True; t = m.node_tree; b = next(n for n in t.nodes if n.type == 'BSDF_PRINCIPLED'); code = bpy.data.texts.new('armory.osl'); code.write(OSL); s = t.nodes.new('ShaderNodeScript'); s.mode = 'INTERNAL'; s.script = code; link = t.links.new
    at_ = lambda n: (lambda a: (setattr(a, 'attribute_name', n), a)[1])(t.nodes.new('ShaderNodeAttribute')); d = tex(t, TEX / 'T_Armory_Detail.png'); sl = tex(t, TEX / 'T_Armory_Slope.png'); uv = at_('uv'); link(uv.outputs['Vector'], d.inputs[0]); link(uv.outputs['Vector'], sl.inputs[0]); link(d.outputs[0], s.inputs['D']); link(d.outputs[1], s.inputs['DA']); link(uv.outputs['Vector'], s.inputs['UV'])
    for n in 'TQKB': link(at_(n).outputs['Vector'], s.inputs[n])
    for n in ('AO', 'Wear', 'Fill'): link(at_(n).outputs['Fac'], s.inputs[n])
    for n, v in (('Charge', charge), ('Shield', shield), ('Open', opened)): s.inputs[n].default_value = v
    link(s.outputs['Base'], b.inputs['Base Color']); link(s.outputs['Metal'], b.inputs['Metallic']); link(s.outputs['Rough'], b.inputs['Roughness']); link(s.outputs['Glow'], b.inputs['Emission Color']); b.inputs['Emission Strength'].default_value = 16; h = t.nodes.new('ShaderNodeBump'); h.inputs['Strength'].default_value = .18; h.inputs['Distance'].default_value = .05; link(d.outputs[0], h.inputs['Height']); link(h.outputs[0], b.inputs['Normal']); return m
def place(T, name, mat, lod=0):
    V, F, A = drawn(T, name, lod); N = A[:, 3:6] @ np.linalg.inv(T[:3, :3]) * (1, -1, 1); N /= np.linalg.norm(N, axis=1, keepdims=True); me = bpy.data.meshes.new(name); F = F[:, ::-1] if np.linalg.det(T[:3, :3]) < 0 else F; me.from_pydata(V.tolist(), [], F.tolist()); me.polygons.foreach_set('use_smooth', [True] * len(F)); me.normals_split_custom_set_from_vertices(N.tolist()); rows = ab.palette_rows(ab.load()); col = (A[:, 8] * ab.SLOTS).astype(int)
    for n, r in zip('TQKB', range(4)): me.attributes.new(n, 'FLOAT_VECTOR', 'POINT').data.foreach_set('vector', rows[r, col, :3].astype(np.float32).ravel())
    me.attributes.new('uv', 'FLOAT_VECTOR', 'POINT').data.foreach_set('vector', np.column_stack([A[:, 6:8], np.zeros(len(A))]).astype(np.float32).ravel())
    for n, c in (('Fill', 9), ('AO', 10), ('Wear', 11)): me.attributes.new(n, 'FLOAT', 'POINT').data.foreach_set('value', A[:, c].astype(np.float32))
    me.materials.append(mat); o = bpy.data.objects.new(name, me); bpy.context.scene.collection.objects.link(o); return o
def fixed(M, held, stow):
    """The spear and bow as the component finds them."""
    return gear(M, held)
# pose, held, raise, stowed, open, charge, shield, centre, distance, azimuth, height angle, level of detail
VIEWS = dict(
    pieces=[('only', '', 0, 0, 0, .0, 0, (0, 0, 0), 105, 20, 8, 0), ('only', '', 0, 0, .55, .3, 0, (0, 0, 0), 125, 30, 10, 0), ('only', '', 0, 0, 1, .65, 0, (0, 0, 0), 125, 15, 6, 0), ('only', '', 0, 0, 1, 1, 0, (0, 0, 0), 125, 200, 8, 0)],
    carry=[('relaxed', 'spear', 0, 0, 0, .3, 0, (8, 0, 100), 300, 205, 8, 0), ('relaxed', 'spear', 0, 0, 0, .3, 0, (30, -10, 100), 130, 100, 6, 0), ('ready', 'spear', 0, 0, 0, .3, 0, (4, -10, 105), 300, 25, 6, 0), ('swing', 'spear', 0, 0, 0, .3, 0, (4, 0, 95), 320, 120, 6, 0)],
    guard=[('guard', 'spear', 1, 0, 1, .7, 0, (6, -12, 118), 250, 12, 4, 0), ('guard', 'spear', 1, 0, 1, .7, 0, (6, -12, 112), 300, 196, 10, 0), ('guard', 'spear', 1, 0, 1, 1, 0, (4, -36, 122), 105, 232, 24, 0), ('guard', 'spear', 1, 0, 1, .4, 1, (6, -12, 118), 250, 62, 6, 0)],
    stow=[('relaxed', 'bow', 0, 1, 0, 0, 0, (0, 10, 108), 210, 180, 8, 0), ('relaxed', 'bow', 0, 1, 0, 0, 0, (-4, 10, 125), 110, 200, 14, 0), ('relaxed', 'bow', 0, 1, 0, 0, 0, (0, 10, 112), 190, 262, 6, 0), ('bow', 'bow', 0, 1, 0, 0, 0, (4, 0, 98), 378, 192, 10, 0)],
    far=[('guard', 'spear', 1, 0, 1, .7, 0, (0, 0, 95), 700, 20, 6, 1), ('relaxed', 'bow', 0, 1, 0, 0, 0, (0, 0, 95), 700, 190, 6, 1), ('guard', 'spear', 1, 0, 1, .7, 0, (0, 0, 95), 1500, 20, 6, 2), ('relaxed', 'bow', 0, 1, 0, 0, 0, (0, 0, 95), 1500, 190, 6, 2)])
def look(d, name, size=(520, 560), samples=20):
    reset(); s = bpy.context.scene; s.render.engine = 'CYCLES'; s.cycles.device = 'CPU'; s.cycles.shading_system = True; s.cycles.samples = samples; s.cycles.use_denoising = False; s.cycles.max_bounces = 3; s.render.threads_mode = 'FIXED'; s.render.threads = 6; s.render.resolution_x, s.render.resolution_y = size; s.view_settings.view_transform = 'AgX'; w = bpy.data.worlds.new('W'); s.world = w; w.use_nodes = True; bg = w.node_tree.nodes['Background']; bg.inputs[0].default_value = (.42, .5, .6, 1); bg.inputs[1].default_value = .8
    sun = bpy.data.lights.new('S', 'SUN'); sun.energy = 3.8; sun.color = (1, .9, .75); sun.angle = .05; so = bpy.data.objects.new('S', sun); s.collection.objects.link(so); cam = bpy.data.cameras.new('C'); co = bpy.data.objects.new('C', cam); s.collection.objects.link(co); s.camera = co; cam.clip_end = 4000
    P, F, W, UV, S = load_body(); table = kits(); bm, tm, cm = body_material(), trim_material(), cloth_material(table[0]); wood = shade('gear', lambda t, b: setattr(b.inputs['Base Color'], 'default_value', (.10, .06, .035, 1))); uv = np.array([c for f in d['U'] for c in f]); rows = []
    for pose_, held, up, stow, opened, charge, shield, c, dist, az, el, lod in VIEWS[name]:
        mat = osl_material(charge, shield, opened)
        if pose_ == 'only': T = {'Plate': make((0, 0, 0), (0, 1, 0), (0, 0, 1))}; [T.__setitem__(n, T[INFO['hinges'][n]['parent']] @ leaf(n, opened)) for n in ('LeafL', 'LeafR', 'TipL', 'TipR')]; made = []
        else:
            M = POSE[pose_](); T = carry(M, up, stow, opened); made = [add('body', skin(P, W, M), F, [bm, bm], UV.reshape(-1, 2), S), add('drape', worn(d, M, pose_), d['F'], [cm, tm], uv, d['M'])]; gv, gf = gear(M, held); n = 0; gf = [f for f in gf if min(f) >= 60 + 72 * 0]; loose = sorted({i for f in gf for i in f}); made.append(add('gear', gv, slung(M, held, gf, len(gv)), [wood]))
        made += [place(T[n], n, mat, lod) for n in T if n[0] != '_']; c = Vector(c); a, e = np.radians(az), np.radians(el); cam.lens = 50 if dist < 600 else 150 if dist < 1000 else 320; co.location = c + Vector((np.sin(a) * np.cos(e), -np.cos(a) * np.cos(e), np.sin(e))) * dist; co.rotation_euler = (c - co.location).to_track_quat('-Z', 'Y').to_euler(); so.rotation_euler = (np.radians(50), 0, a + np.radians(-40)); s.render.filepath = str(QA / f'_{name}.png'); bpy.ops.render.render(write_still=True); i = bpy.data.images.load(s.render.filepath); i.colorspace_settings.name = 'Non-Color'; rows.append(np.array(i.pixels[:], np.float32).reshape(size[1], size[0], 4)); bpy.data.images.remove(i); [bpy.data.objects.remove(o) for o in made]
    (QA / f'_{name}.png').unlink(); G = np.vstack([np.hstack(rows[r:r + 2]) for r in range(0, len(rows), 2)][::-1]); i = bpy.data.images.new('s', G.shape[1], G.shape[0]); i.colorspace_settings.name = 'Non-Color'; i.pixels = G.ravel(); i.filepath_raw = str(QA / f'{name}.png'); i.file_format = 'PNG'; i.save()
def slung(M, held, faces, count):
    """gear() begins with the old quiver, 60 points, and its six arrows, 12 each. Those are replaced here."""
    return [f for f in faces if min(f) >= 60 + 6 * 12]
if __name__ == '__main__':
    a = args() or ['files', 'measure']; QA.mkdir(parents=True, exist_ok=True)
    if 'files' in a: files()
    if 'measure' in a or 'look' in a: d = gather()
    if 'measure' in a: measure(d)
    if 'look' in a: look(d, a[a.index('look') + 1])
