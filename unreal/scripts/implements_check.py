"""Checks the maul, sling and staff without Unreal, from the exported files alone, and draws small previews on the processor.

"C:/Program Files/Blender Foundation/Blender 5.3/5.3/python/bin/python.exe" scripts/implements_check.py [files] [shader] [import] [fit [Maul ...]] [look [sheet ...]]
  files  reads every mesh back: counts, box, winding, masks, joints, sheets, and the numbers in the C++ beside the JSON
  shader runs the material's own HLSL as arithmetic and compares it with the previews, and compiles it if the Windows SDK's fxc is here
  import runs implements_import.py against a stand-in for Unreal's Python, keeping the engine's rule of two faces to an edge
  fit    what a stowed weapon comes near in play-like poses, and whether both hands close on the shaft
  look   sheets from SHOTS into assets/implements/qa
Run one at a time. Each stays under 500 MB.
"""
import re, sys; from pathlib import Path; sys.path.insert(0, str(Path(__file__).parent))
from functools import lru_cache
from implements_kit import *
import wardrobe_check as wc
wc.read_png = read_png
from wardrobe_kit import J, NAMES, REF, chain, load_body, read_fbx, skin, spin, sprinkle
INFO = json.loads((MESH / 'implements.json').read_text())['pieces']; FL = np.diag((1., -1, 1, 1)); A = ROOT / 'assets'
CODE = next((p for p in (ROOT / 'Calyx/Source/Calyx/SeekerImplementsComponent.cpp', ROOT / 'cache/implements-work/Source/Calyx/SeekerImplementsComponent.cpp') if p.is_file()), None)

# ---------------------------------------------------------------- bodies, in Unreal's mesh space: +X her left, +Y ahead, +Z up
REST = [FL @ wk.frame(b) @ FL for b in REF]; UNDER = {}
def under(n): return UNDER.setdefault(n, [J[m] for m in NAMES if n in chain(m)])
def frame_of(at, X_, Z_): x = unit(X_); z = np.array(Z_, float); z = unit(z - x * (z @ x)); M = np.eye(4); M[:3, 0], M[:3, 1], M[:3, 2], M[:3, 3] = x, np.cross(z, x), z, at; return M
def bones(turns): return [FL @ m @ FL @ r for m, r in zip(wk.pose(turns), REST)]
def skins(W): return np.stack([FL @ w @ np.linalg.inv(r) @ FL for w, r in zip(W, REST)])  # bind to posed, in scene space, as the wardrobe tools want it
def turn(W, names, R, pivot):
    T = np.eye(4); T[:3, :3] = R; T[:3, 3] = pivot - R @ pivot
    for j in {j for n in names for j in under(n)}: W[j] = T @ W[j]
def between(a, b): a, b = unit(a), unit(b); ax = np.cross(a, b); s = np.linalg.norm(ax); return spin(ax, np.degrees(np.arctan2(s, a @ b))) if s > 1e-7 else np.eye(3)
GRIP = np.array((-8.5, 3., 0)); FIST = (63, 134, 181)
def hand(W, side, palm, thumb, fingers, pole, close=True):
    """CalyxAnim's Reach and Close: the fist's middle on palm, thumb and fingers along the directions given. Returns how far short the arm falls."""
    right = side == 'r'; k = 1. if right else -1.; z = unit(thumb) * k; x = -np.array(fingers, float) * k; x = unit(x - z * (x @ z)); R = np.stack([x, np.cross(z, x), z], 1); at = lambda n: W[J[f'{n}_{side}']][:3, 3].copy(); S, E, H = at('upperarm'), at('lowerarm'), at('hand'); goal = np.asarray(palm, float) - R @ (GRIP * k); a, b = np.linalg.norm(E - S), np.linalg.norm(H - E); d = goal - S; far = np.linalg.norm(d); L = min(far, .995 * (a + b)); d = unit(d); p = np.array(pole, float); p = unit(p - d * (p @ d)); q = (a * a - b * b + L * L) / (2 * L); E2 = S + d * q + p * np.sqrt(max(a * a - q * q, 0)); H2 = S + d * L
    turn(W, [f'upperarm_{side}'], between(E - S, E2 - S), S); H = at('hand'); turn(W, [f'lowerarm_{side}'], between(H - E2, H2 - E2), E2); now = W[J[f'hand_{side}']][:3, :3]; D = R @ np.linalg.inv(now); turn(W, [f'hand_{side}'], D, H2)
    axis = unit(H2 - E2); w = np.cross((1., .3, .2), axis); w = unit(w); v = D @ w; roll = np.degrees(np.arctan2(np.cross(w, v) @ axis, w @ v)); [turn(W, [n + side], spin(axis, roll * part), W[J[n + side]][:3, 3].copy()) for n, part in (('lowerarm_twist_02_', .34), ('lowerarm_twist_01_', .69))]
    along, inward, th = R @ (-k, 0, 0), R @ (0, k, 0), R @ (0, 0, k)
    if close:
        for f in ('index', 'middle', 'ring', 'pinky', 'thumb'):
            for j in range(3):
                if f == 'thumb' and j == 0: continue
                n = [f'{f}_0{i + 1}_{side}' for i in range(3)]; here = W[J[n[j]]][:3, 3].copy(); before = W[J[n[2]]][:3, 3] - W[J[n[1]]][:3, 3]; now = W[J[n[j + 1]]][:3, 3] - here if j < 2 else W[J[n[2]]][:3, 0] * (-1 if W[J[n[1]]][:3, 0] @ before < 0 else 1); now = unit(now); c = np.radians(FIST[j]); want = (along * .75 + inward * .6 + th * .25 if j == 1 else along * .95 + inward * .15 - th * .2) if f == 'thumb' else along * np.cos(c) + inward * np.sin(c) + th * (now @ th) * .5; turn(W, [n[j]], between(now, want), here)
    return max(0., far - L)
# Two-handed stances for the previews. They are suggestions to whoever animates: right palm, shaft, the blow's direction (fingers), left hand's place along the shaft.
STANCE = dict(
    Maul=dict(palm=(-6, 25, 97), dir=(.45, -.12, .88), fingers=(.1, 1, -.1), left=35, spine=-16, poles=((-60, -30, -60), (60, -20, -45))),
    Slam=dict(palm=(0, 38, 96), dir=(.05, .97, -.16), fingers=(0, -.16, -1), left=14, spine=-4, lean=20, poles=((-70, -10, -50), (60, -10, -70))),  # the upper hand has slid down the shaft to the lower one
    Sling=dict(palm=(-19, 16, 106), dir=(.06, .78, .62), fingers=(.05, .6, -.78), left=35, spine=-12, poles=((-60, -40, -50), (50, -10, -80))),
    Mender=dict(palm=(-30, 22, 100), dir=(.05, .1, 1), fingers=(.1, 1, 0), left=None, spine=0, poles=((-50, -50, -40), (60, -40, -40))))
def stance(name):
    s = STANCE[name]; W = bones([*wc.RELAXED, ('spine_01', (1, 0, 0), s.get('lean', 0)), ('spine_03', (1, 0, 0), s.get('lean', 0)), ('neck_01', (1, 0, 0), -s.get('lean', 0) * 1.3), ('spine_03', (0, 0, 1), -s['spine'])]); d = unit(s['dir']); short = [hand(W, 'r', s['palm'], d, s['fingers'], s['poles'][0])]
    if s['left']: short.append(hand(W, 'l', np.array(s['palm']) + d * s['left'], d, s['fingers'], s['poles'][1]))
    return W, frame_of(s['palm'], d, -np.array(s['fingers'], float)), short
def hung(W, name, how): m = INFO[name]['stow'][how]; b = J['spine_05']; return W[b] @ np.linalg.inv(REST[b]) @ frame_of(m['at'], m['x'], m['z'])
def quiver(W): b = J['spine_03']; return W[b] @ np.linalg.inv(REST[b]) @ frame_of((-7, -15, 112), (0, -1, 0), (-.45, 0, .9))
def armory(name, lod=0): b = (A / f'armory/mesh/{name}.lod{lod}.arm').read_bytes(); nv, nt = struct.unpack_from('<II', b, 4); return np.frombuffer(b, '<f4', nv * 12, 12).reshape(nv, 12).astype(float), np.frombuffer(b, '<u4', nt * 3, 12 + nv * 48).reshape(nt, 3).astype(int)

# ---------------------------------------------------------------- files
def files():
    ok = True
    def say(good, text): nonlocal ok; ok &= bool(good); print('ok   ' if good else 'FAIL ', text)
    say(list(INFO) == ['Maul', 'Sling', 'Mender'], 'three weapons')
    for n, m in INFO.items():
        for lod, want in enumerate(m['levels']):
            V, F = read(n, lod); P, N = V[:, :3], V[:, 3:6]; fn = np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]]); wound = (-(unit(fn) * N[F].mean(1)).sum(1) > 0).mean(); col = V[:, 8] * SLOTS; used = np.unique(np.floor(col).astype(int)); J_ = V[:, 12:]; kinds = set(np.unique(J_[:, 0])); allow = dict(Maul={0., 1.}, Sling={0., 2.}, Mender={0., 3.})[n]; T = J_[F, 0]
            tests = dict(count=len(F) == want['triangles'] and len(V) == want['vertices'] and F.max() < len(V), box=np.allclose([P.min(0), P.max(0)], [want['min'], want['max']], atol=.02), finite=np.isfinite(V).all(), normals=np.abs(np.linalg.norm(N, axis=1) - 1).max() < .01, winding=wound > .995, masks=V[:, 9:12].min() > -.001 and V[:, 9:12].max() < 1.001, palette=np.abs(col - np.floor(col) - .5).max() < .02 and used.max() < len(SURFACES), joints=kinds == allow and (T == T[:, :1]).all(), sliver=np.linalg.norm(fn, axis=1).min() > 1e-7); bad = [k for k, v in tests.items() if not v]; say(not bad, f'{n} level {lod}: {len(F)} triangles, {len(used)} surfaces, {100 * wound:.2f}% wound with their normals {bad or ""}')
        r = [x['triangles'] for x in m['levels']]; say(r[0] < 20000 and r[1] < .5 * r[0] and r[2] < .2 * r[0], f'{n} sheds detail {r}'); V, F = read(n); near = (np.abs(V[:, 0]) < 7) & (np.hypot(V[:, 1], V[:, 2]) < 4); R = np.hypot(V[near, 1], V[near, 2]).max(); say(abs(R - m['radius']) < .25 and R < 2.3, f'{n} fills the fist: {R:.2f} cm')
        a = V[:, 0] - 0; L = np.hypot(V[:, 1], V[:, 2]); lo, _, hi = m['left']; k = (a > lo - 3.5) & (a < hi + 3.5); say(L[k].max() < 2.45, f'{n} is clear for the other hand from {lo} to {hi} cm: at most {L[k].max():.2f} cm thick'); say(abs(V[:, 0].min() - m['butt']) < .15, f'{n} stands on its butt at {m["butt"]}')
        for mv in (0., .5, 1.): P, N = moved(V[:, :3], V[:, 3:6], V[:, 12:], mv, m['pivot']); box = np.array([P.min(0), P.max(0)]); rest = np.array([m['levels'][0]['min'], m['levels'][0]['max']]); grow = max(0, (rest[0] - box[0]).max(), (box[1] - rest[1]).max()); say(grow < 1.3 and np.allclose(np.linalg.norm(N, axis=1), 1, atol=.01), f'{n} moved {mv}: {grow:.2f} cm outside its bounds')
    for n, size in (('Palette', (SLOTS, 4)), ('Craft', (1024, 1024))): b = (TEX / f'T_Implements_{n}.png').read_bytes(); w, h, depth, kind = struct.unpack('>IIBB', b[16:26]); say((w, h) == size and depth == 8 and kind == 6, f'T_Implements_{n} {w} x {h}, four channels')
    if CODE:
        t = CODE.read_text(encoding='utf-8'); num = lambda s: [float(x) for x in re.findall(r'-?\d+\.?\d*', re.sub(r'(?<=\d)f\b', '', s))]
        for n, m in INFO.items():
            row = re.search(r'\{ TEXT\("' + n + r'"\),(.*?)\n', t); got = num(row.group(1)) if row else []; want = [v for how in ('clear', 'quiver') for k in ('at', 'x', 'z') for v in m['stow'][how][k]] + [m['butt'], *m['left'], *m['strike'], *m['glow']]; say(len(got) >= len(want) and np.allclose(got[:len(want)], want, atol=.002), f'{CODE.name} knows the {n}')
    print('IMPLEMENTS FILES', 'OK' if ok else 'FAILED'); return ok

# ---------------------------------------------------------------- shader
class Vec(np.ndarray):
    """Rows of HLSL values: (n, width), with swizzles."""
    def __getattr__(s, k):
        if k and set(k) <= set('xyzwrgba') and len(k) < 5: return s[:, ['xyzwrgba'.index(c) % 4 for c in k]]
        raise AttributeError(k)
def hlsl_run(name, **ins):
    """One piece of implements_shader.py, line by line, as numpy."""
    import implements_shader as sh
    width, pins = sh.CODES[name]; n = len(next(iter(ins.values()))); V = lambda x: np.asarray(x, float).view(Vec); col = lambda x: x if np.ndim(x) == 2 else np.full((n, 1), float(x)); many = lambda *a: V(np.concatenate([np.broadcast_to(col(x), (n, np.shape(col(x))[1])) for x in a], 1)); env = {'__builtins__': {}, 'lerp': lambda a, b, t: a + (b - a) * t, 'saturate': lambda x: np.clip(x, 0, 1), 'clamp': np.clip, 'min': np.minimum, 'max': np.maximum, 'step': lambda a, b: (b >= a) * 1., 'sin': np.sin, 'cos': np.cos, 'exp': np.exp, 'abs': np.abs, 'pow': np.power, 'smoothstep': lambda a, b, x: smooth(a, b, x), 'dot': lambda a, b: (a * b).sum(1, keepdims=True), 'normalize': lambda a: a / np.linalg.norm(a, axis=1, keepdims=True), 'float2': many, 'float3': many}
    for k, w in pins.items(): x = np.asarray(ins[k], float); x = x[:, None] if x.ndim == 1 else x; assert x.shape[1] == w, (name, k, x.shape); env[k] = V(x)
    for line in getattr(sh, name).strip().split('\n'):
        line = re.sub(r'^float[234]? ', '', line.rstrip(';'))
        if line.startswith('return '): out = np.asarray(eval(line[7:], env)); assert out.shape == (n, width), (name, out.shape); return out
        exec(line, env)
def shader():
    import implements_shader as sh, shutil, subprocess, tempfile
    ok = True; rng = np.random.default_rng(7); N = 25000
    def say(good, text): nonlocal ok; ok &= bool(good); print('ok   ' if good else 'FAIL ', text)
    pal = palette(); det, slo = (wk.read_png(A / f'armory/tex/T_Armory_{k}.png', 1024) for k in ('Detail', 'Slope')); cra = wk.read_png(TEX / 'T_Implements_Craft.png', 1024); V = np.concatenate([read(n)[0] for n in INFO]); V = V[rng.choice(len(V), N, False)]
    at, L, W = V[:, 6:8] + rng.random((N, 2)), V[:, 8:10], np.clip(V[:, 10:12] + rng.normal(0, .1, (N, 2)), 0, 1); Nrm = unit(rng.normal(size=(N, 3))); eye = np.array((40., -90, 130)); P0 = rng.normal(size=(N, 3)) * 30; i = (L[:, 0] * SLOTS).astype(int); T, P, K, B = (pal[r, i] for r in range(4)); D, S, C = (wk.texel(t, at) for t in (det, slo, cra)); one = lambda x: np.full(N, float(x)); R = hlsl_run('RUB', W=W, B=B, D=D); G = hlsl_run('GREEN', B=B, R=R, W=W, D=D); I = dict(T=T, P=P, K=K, B=B, D=D, S=S, C=C, W=W, L=L, U=at, R=R, G=G); take = lambda name, **m: hlsl_run(name, **{k: m.get(k, I.get(k)) for k in sh.CODES[name][1]})
    for charge, pulse, live in ((0, 0, 0), (.4, 0, 1), (1, .5, 1), (.7, .9, .3)):
        c, rough, metal, glow, ao, sl = surface(charge, pulse, live, eye)(dict(Detail=at, Material=L, Shade=W, Out=Nrm, At=P0), None); bump = take('BUMP'); far = dict(colour=np.abs(take('COLOUR') - c).max(), rough=np.abs(take('ROUGH')[:, 0] - rough).max(), metal=np.abs(take('METAL')[:, 0] - metal).max(), glow=np.abs(take('GLOW', N=Nrm, V=unit(eye - P0), Charge=one(charge), Pulse=one(pulse), Live=one(live), Glow=one(4)) - glow).max(), slope=np.abs(bump[:, :2] / bump[:, 2:] * (1, -1) - sl).max()); say(max(far.values()) < 1e-6, f'material at charge {charge}, pulse {pulse}, live {live}: furthest from the previews ' + ', '.join(f'{k} {v:.0e}' for k, v in far.items()))
    say(INFO['Mender']['pivot'] == sh.PIVOT, 'the fan turns about the same line')
    for n, m in INFO.items():
        Q = read(n)[0]
        for mv in (0., .37, 1.): p, nn = moved(Q[:, :3], Q[:, 3:6], Q[:, 12:], mv, m['pivot']); J2, mm = Q[:, 12:14], np.full(len(Q), mv); e = max(np.abs(Q[:, :3] + hlsl_run('MOVE', A=Q[:, :3], J=J2, Move=mm) - p).max(), np.abs(hlsl_run('TURN', A=Q[:, 3:6], J=J2, Move=mm) - nn).max()); say(e < 1e-5, f'{n} moves as drawn at {mv}: {e:.0e}')
    kits = sorted(Path('C:/Program Files (x86)/Windows Kits/10/bin').glob('10.*/x64/fxc.exe')); fxc = shutil.which('fxc') or (str(kits[-1]) if kits else None)
    if fxc:
        ty = lambda w: f'float{w}' if w > 1 else 'float'; text = ''.join(f'{ty(w)} F{n}({", ".join(f"{ty(x)} {k}" for k, x in pins.items())}) {{\n{getattr(sh, n)}\n}}\n' for n, (w, pins) in sh.CODES.items()); k = 0; sums = []
        for n, (w, pins) in sh.CODES.items(): args = []; [args.append(f'V[{k + q}]' + '.xyzw'[:x + 1]) for q, x in enumerate(pins.values())]; k += len(pins); sums.append(f'r += F{n}({", ".join(args)}){".x" if w > 1 else ""};')
        with tempfile.TemporaryDirectory() as d: f = Path(d) / 'x.hlsl'; f.write_text(f'cbuffer X {{ float4 V[{k}]; }};\n{text}float4 main() : SV_Target {{ float r = 0;\n' + '\n'.join(sums) + '\nreturn r; }\n'); r = subprocess.run([fxc, '/nologo', '/T', 'ps_5_0', '/E', 'main', str(f)], capture_output=True, text=True); errs = [x for x in (r.stdout + r.stderr).splitlines() if 'error' in x or 'warning' in x]; say(r.returncode == 0 and not errs, f'fxc compiles all {len(sh.CODES)} pieces {errs[:4] or ""}')
    print('IMPLEMENTS SHADER', 'OK' if ok else 'FAILED'); return ok

# ---------------------------------------------------------------- import, against a stand-in
def importing():
    """Runs the import script for real, with Unreal's Python replaced by a recorder. It proves the script's own logic, not the engine's answers."""
    import types, runpy; made, wires, log = {}, [], []; ENUMS = dict(TextureCompressionSettings='TC_BC7 TC_EDITOR_ICON', TextureGroup='TEXTUREGROUP_CHARACTER_SPECULAR TEXTUREGROUP_CHARACTER_NORMAL_MAP TEXTUREGROUP_PIXELS2D', TextureMipGenSettings='TMGS_NO_MIPMAPS', TextureFilter='TF_NEAREST', PositionIncludedOffsets='INCLUDE_OFFSETS EXCLUDE_OFFSETS', MaterialVectorCoordTransformSource='TRANSFORMSOURCE_TANGENT TRANSFORMSOURCE_LOCAL', MaterialVectorCoordTransform='TRANSFORM_LOCAL TRANSFORM_WORLD')
    class Thing:
        def __init__(s, *a, **k): s.p = dict(k)
        def set_editor_property(s, k, v): s.p[k] = v
        def get_editor_property(s, k): return s.p.get(k)
    class Any:
        def __init__(s, n): s._n = n
        def __getattr__(s, k): return f'{s._n}.{k}'
    class Dyn:
        def __init__(s): s.V, s.F, s.uvs = [], [], 0
        def get_triangle_count(s): return len(s.F)
    class Mesh(Thing):
        def get_bounds(s): P = s.P; r = types.SimpleNamespace(sphere_radius=float(np.linalg.norm(P - (P.min(0) + P.max(0)) / 2, axis=1).max())); return r
        def get_bounding_box(s): f = lambda v: types.SimpleNamespace(x=v[0], y=v[1], z=v[2]); return types.SimpleNamespace(min=f(s.P.min(0)), max=f(s.P.max(0)))
        def get_num_triangles(s, i): return s.lods[i].get_triangle_count()
    def append(dm, b, _):
        edge, seen = {}, set()
        for t in b.p['triangles']:
            key = tuple(sorted(t)); es = [tuple(sorted(e)) for e in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0]))]
            if key in seen or len(set(t)) < 3 or any(edge.get(e, 0) > 1 for e in es): continue
            seen.add(key); dm.F.append(t)
            for e in es: edge[e] = edge.get(e, 0) + 1
        assert all(len(b.p[k]) == len(b.p['vertices']) for k in ('normals', 'uv0', 'uv1', 'uv2', 'uv3')); dm.V = b.p['vertices']; dm.uvs = 4
    def new_mesh(lods, path, opt): m = Mesh(); m.lods = lods; m.P = np.array(lods[0].V); m.red = [Thing(percent_triangles=.5 ** i, percent_vertices=1.) for i in range(3)]; m.bld = [Thing() for _ in range(3)]; made[path] = m
    def node(m, kind, x, y): e = kind(); m.nodes.append(e); return e
    def wire(a, out, b, pin): wires.append((a, out, b, pin)); return True
    def asset(name, folder, *_): m = Thing(); m.nodes = []; m.outs = {}; made[f'{folder}/{name}'] = m; return m
    def brought(tasks): [made.__setitem__(t.p['destination_path'] + '/' + t.p['destination_name'], Thing(file=t.p['filename'])) for t in tasks]
    u = types.ModuleType('unreal'); made.update({'/Game/Hunt/Armory/Textures/T_Armory_Detail': Thing(), '/Game/Hunt/Armory/Textures/T_Armory_Slope': Thing()}); u.Vector = lambda *a: a; u.Vector2D = lambda *a: a; u.IntVector = lambda *a: a; u.DynamicMesh = Dyn; u.log = log.append; u.load_asset = made.get; [setattr(u, k, type(k, (), {n: n for n in v.split()})) for k, v in ENUMS.items()]; [setattr(u, k, Any(k)) for k in ('MaterialProperty', 'MaterialSamplerType', 'CustomMaterialOutputType', 'MaterialShadingModel')]
    u.EditorAssetLibrary = types.SimpleNamespace(does_asset_exist=lambda p: p in made, delete_asset=lambda p: bool(made.pop(p)), save_loaded_asset=lambda *a: True); u.MaterialEditingLibrary = types.SimpleNamespace(create_material_expression=node, connect_material_expressions=wire, connect_material_property=lambda a, o, p: made['/Game/Hunt/Implements/Materials/M_Implements'].outs.setdefault(p, a) is a, recompile_material=lambda m: [], delete_all_material_expressions=lambda m: (m.nodes.clear(), m.outs.clear()), get_material_expression_input_names=lambda e: ['UVs'])
    u.AssetToolsHelpers = types.SimpleNamespace(get_asset_tools=lambda: types.SimpleNamespace(create_asset=asset, import_asset_tasks=brought)); u.GeometryScript_MeshEdits = types.SimpleNamespace(append_buffers_to_mesh=append); u.GeometryScript_NewAssetUtils = types.SimpleNamespace(create_new_static_mesh_asset_from_mesh_lods=new_mesh); u.StaticMeshEditorSubsystem = 0; u.get_editor_subsystem = lambda _: types.SimpleNamespace(get_lod_reduction_settings=lambda m, i: m.red[i], set_lod_reduction_settings=lambda *a: None, get_lod_build_settings=lambda m, i: m.bld[i], set_lod_build_settings=lambda *a: None, set_lod_screen_sizes=lambda m, s: m.p.__setitem__('sizes', s) or True, get_lod_count=lambda m: len(m.lods), get_num_uv_channels=lambda m, i: m.lods[i].uvs); u.__getattr__ = lambda k: u.__dict__.setdefault(k, type(k, (Thing,), {})); sys.modules['unreal'] = u
    try:
        for again in (0, 1): wires.clear(); runpy.run_path(str(ROOT / 'scripts/implements_import.py'), run_name='import')
    finally: del sys.modules['unreal']
    m = made['/Game/Hunt/Implements/Materials/M_Implements']; loose = [e for e in m.nodes if not any(e is w[0] for w in wires) and not any(e is x for x in m.outs.values())]; named = [e for e in m.nodes if 'primitive_data_index' in e.p]; good = 'IMPLEMENTS IMPORT OK' in log[-1] and not loose and len(m.outs) == 7 and sorted(e.p['primitive_data_index'] for e in named) == [0, 1, 2, 3, 4] and len([p for p in made if '/Implements/' in p]) == 6; [print('    ', x) for x in log[-4:]]; print('ok   ' if good else 'FAIL ', f'{len(m.nodes)} nodes, {len(wires)} wires, {len(m.outs)} outputs, {len(loose)} left loose, twice over'); print('IMPLEMENTS IMPORT SCRIPT', 'OK' if good else 'FAILED'); return good

# ---------------------------------------------------------------- fit
POSES = {n: wc.POSES[n] for n in ('relaxed', 'bow', 'run', 'crouch')}; POSES['look up'] = [*wc.RELAXED, ('neck_01', (1, 0, 0), -14), ('head', (1, 0, 0), -24)]
WORN = dict(body=None, hair='kin/import/SKM_KinHair_Puff_LOD1', plait='kin/import/SKM_KinHair_Plait_LOD1', drape='outfit/import/SKM_SeekerDrape', mantle='seeker/import/SKM_SeekerMantle', coat='wardrobe/import/SKM_WeaverCoat_LOD1', epaulettes='wardrobe/import/SKM_WeaverEpaulettes_LOD1', cuirass='wardrobe/import/SKM_FoundryCuirass_LOD1', spaulders='wardrobe/import/SKM_FoundrySpaulders_LOD1', visor='wardrobe/import/SKM_ForgeVisor_LOD1', charm='wardrobe/import/SKM_ReedCharm_LOD1')
def thin(P, cell): return P[np.unique(np.floor(P / cell).astype(int), axis=0, return_index=True)[1]]
@lru_cache(None)
def around():
    """For each pose: the bones, and points on everything she may wear, behind her, in Unreal's mesh space. One garment is open at a time."""
    out = {p: (bones(t), {}) for p, t in POSES.items()}
    for n, f in WORN.items():
        d = load_body() if f is None else read_fbx(A / f'{f}.fbx')
        for p, (W, near) in out.items(): M = skins(W); q = skin(d['P'], d['W'], M) if f is None else wc.posed(d, M, p)[0]; q = q * (1, -1, 1); k = (q[:, 1] < 6) & (q[:, 2] > 18); near[n] = thin(sprinkle(q, d['F'][k[d['F']].any(1)], .9)[0], .8).astype(np.float32)
        wk._read_fbx.cache_clear()
    V, F = armory('Quiver', 1)
    for W, near in out.values(): T = quiver(W); near['quiver'] = thin(sprinkle(V[:, :3] @ T[:3, :3].T + T[:3, 3], F, .8)[0], .7).astype(np.float32)
    return out
@lru_cache(None)
def hull(name): V, F = read(name, 1); P, _ = moved(V[:, :3], V[:, 3:6], V[:, 12:], 0., INFO[name]['pivot']); return thin(sprinkle(P, F, 1.)[0], 1.2)
def gap(P, Q):
    lo, hi = P.min(0) - 12, P.max(0) + 12; Q = Q[((Q > lo) & (Q < hi)).all(1)]; P = P.astype(np.float32)
    return 12. if not len(Q) else float(np.sqrt(max(0, min((((P ** 2).sum(1)[:, None] + (q ** 2).sum(1)[None] - 2 * P @ q.T).min()) for q in np.array_split(Q, max(1, len(Q) // 700))))))
def sunk(P, body):
    """How deep the weapon is in her clothes: points ahead of the back's surface, seen from behind."""
    grid = {}; cells = np.floor(body[:, [0, 2]] / 2).astype(int); key = cells[:, 0] * 1000 + cells[:, 1]; o = np.argsort(body[:, 1]); [grid.setdefault(k, y) for k, y in zip(key[o].tolist(), body[o, 1].tolist())]; c = np.floor(P[:, [0, 2]] / 2).astype(int); return max([0.] + [y - grid[k] for k, y in zip((c[:, 0] * 1000 + c[:, 1]).tolist(), P[:, 1].tolist()) if k in grid])
def fit(names):
    for name in names:
        for how in ('clear', 'quiver'):
            worst = {}; deep = 0
            for p in POSES:
                W, near = around()[p]; T = hung(W, name, how); P = hull(name) @ T[:3, :3].T + T[:3, 3]; deep = max(deep, sunk(P, near['body']))
                for k, Q in near.items():
                    if k == 'quiver' and how == 'clear': continue
                    g = gap(P, Q); worst[k] = min(worst.get(k, (99, '')), (g, p))
            print(f'{name:7}{how:7} sunk {deep:.1f} | ' + ', '.join(f'{k} {g:.1f} ({p})' for k, (g, p) in sorted(worst.items(), key=lambda x: x[1][0])), flush=True)
    for name in STANCE:
        weapon = name if name in INFO else 'Maul'; W, T, short = stance(name); print(f'{name:7} hands fall short by {[round(float(x), 1) for x in short]} cm')
        for s in 'rl'[:len(short)]: R = W[J[f'hand_{s}']]; k = 1 if s == 'r' else -1; palm = R[:3, :3] @ (GRIP * k) + R[:3, 3]; q = np.linalg.inv(T) @ np.append(palm, 1); print(f'         {"right" if s == "r" else "left"} fist {q[0]:.1f} cm along the shaft, {np.hypot(q[1], q[2]):.2f} cm off its middle')

# ---------------------------------------------------------------- pictures
DYE = 0
@lru_cache(1)
def dressed(outfit):
    """Her clothes as the wardrobe draws them: body, and the files of an outfit code. One outfit is open at a time."""
    wk._read_fbx.cache_clear(); b = load_body(); T = b['P'][b['F']]; n = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]); v = np.zeros_like(b['P']); [np.add.at(v, b['F'][:, k], n) for k in range(3)]; b.update(N=unit(v)[b['F']], slots=['body'], UV={'UV': b['UV']}, S=b['S'] * 0); return [b] + [read_fbx(A / d / 'import' / f'{f}.fbx') for d, f in wc.pieces(outfit)]
def plain(rgb, rough=.6): return lambda uv, s: (np.full((len(s), 3), rgb), np.full(len(s), rough), np.zeros(len(s)), 0, np.ones(len(s)), None)
def other(V, F, T, look): P = (V[:, :3] @ T[:3, :3].T + T[:3, 3]) * (1, -1, 1); N = (V[:, 3:6] @ T[:3, :3].T) * (1, -1, 1); return dict(P=P, F=F, N=N[F], UV=dict(Detail=V[F][..., 6:8], Palette=V[F][..., 8:10], Shade=V[F][..., 10:12]), S=np.zeros(len(F), int), look=look)
def armory_look():
    pal = wk.read_png(A / 'armory/tex/T_Armory_Palette.png', 64)
    def look(uv, s): i = np.clip((uv['Palette'][:, 0] * 64).astype(int), 0, 63); c = pal[0, i, :3] ** 2; return c * (.35 + .65 * uv['Shade'][:, :1]), pal[1, i, 1], pal[1, i, 0], c * pal[1, i, 2:3] * 3, uv['Shade'][:, 0], None
    return look
def person(W, outfit, pose_=''): M = skins(W); dye = wc.dyes(wc.LOOKS)[DYE]; out = []; [out.append(dict(P=(q := wc.posed(d, M, pose_))[0], F=d['F'], N=q[1], UV=d['UV'], S=d['S'], look=wc.several(d['slots'], dye))) for d in dressed(outfit)]; return out
def eye_at(aim, dist, az, el): a, e = np.radians(az), np.radians(el); return np.array(aim, float) + np.array((np.sin(a) * np.cos(e), -np.cos(a) * np.cos(e), np.sin(e))) * dist
def upright(): M = np.eye(4); M[:3, :3] = np.stack([(0, 0, 1.), (1., 0, 0), (0, 1., 0)], 1); return M
def alone(name, aim, dist, az, el=8, move=None, lod=0, charge=.4, pulse=0., size=(420, 420), lens=1.9): eye = eye_at(aim, dist, az, el); move = (1. if name == 'Mender' else 0.) if move is None else move; return wk.picture([drawable(name, lod, upright(), move, INFO[name]['pivot'], surface(charge, pulse, 1., eye))], eye, aim, lens, *size)
def held(name, aim, dist, az, el=6, move=None, outfit='00000', size=(520, 420), lod=0, stance_=None, lens=1.55, charge=.5):
    W, T, _ = stance(stance_ or name); eye = eye_at(aim, dist, az, el); move = (1. if name == 'Mender' else 0.) if move is None else move; return wk.picture(person(W, outfit) + [drawable(name, lod, T, move, INFO[name]['pivot'], surface(charge, 0, 1, eye))], eye, aim, lens, *size)
def back(name, how, aim, dist, az, el=8, pose_='relaxed', outfit='00000', size=(520, 420), lod=0, lens=1.55):
    W = bones(POSES[pose_]); eye = eye_at(aim, dist, az, el); parts = person(W, outfit, pose_) + [drawable(name, lod, hung(W, name, how), 0., INFO[name]['pivot'], surface(0., 0, 0., eye))]; parts += [other(*armory('Quiver', lod), quiver(W), armory_look())] if how == 'quiver' else []; return wk.picture(parts, eye, aim, lens, *size)
HEAD = dict(Maul=(0, 0, 86), Sling=(0, 0, 74), Mender=(0, 0, 64))
SHOTS = {f'{n.lower()}_head': (lambda n=n: [[alone(n, HEAD[n], 105, a, 10) for a in (35, 90, 150)], [alone(n, HEAD[n], 105, a, e) for a, e in ((-60, -18), (200, 35))] + [alone(n, HEAD[n], 105, 60, 10, dict(Maul=1.1, Sling=.12, Mender=.0)[n], charge=1., pulse=.5)]]) for n in INFO}
SHOTS.update(
    whole=lambda: [[alone(n, (0, 0, 31 if n == 'Maul' else 5), 260, a, 4, size=(560, 240), lens=1.25) for n in INFO for a in (0, 62)]],
    hold=lambda: [[held(n, (0, 0, 104), 330, a) for n in INFO] for a in (28, 190)],
    slam=lambda: [[held('Maul', (0, -55, 92), 400, a, 8, 1.1, stance_='Slam', charge=1.) for a in (40, 120, 200)]],
    stow=lambda: [[back(n, 'clear', (0, 8, 112), 250, a) for n in INFO] for a in (180, 250)],
    bowmates=lambda: [[back(n, 'quiver', (0, 8, 112), 250, a) for n in INFO] for a in (180, 128)],
    outfits=lambda: [[back('Maul', 'clear', (0, 8, 112), 250, 195, outfit='22222'), back('Sling', 'clear', (0, 8, 112), 250, 195, outfit='11111'), back('Mender', 'quiver', (0, 8, 112), 250, 165, 8, 'run', '02000')]],
    far=lambda: [[held(n, (0, 0, 100), 900, 205, size=(300, 260), lod=1, lens=2.9) for n in INFO], [held(n, (0, 0, 100), 1900, 205, size=(300, 260), lod=2, lens=6.1) for n in INFO]])
if __name__ == '__main__':
    a = sys.argv[1:] or ['files', 'shader', 'import', 'fit']; good = True; word = [x for x in a if x not in ('files', 'shader', 'import', 'fit', 'look')]
    if 'files' in a: good &= files()
    if 'shader' in a: good &= shader()
    if 'import' in a: good &= importing()
    if 'fit' in a: fit([x for x in word if x in INFO] or list(INFO))
    if 'look' in a:
        for n in [x for x in word if x in SHOTS] or SHOTS: sheet(QA / f'{n}.png', SHOTS[n]()); print(n, flush=True)
    sys.exit(not good)
