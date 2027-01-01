"""Offline checks for the Scrap-Hound's shock cell. Starts neither Unreal nor its build tool. Takes well under a minute.
    python scripts/cell_check.py
  fit     runs hound_check.py on the current rig, then follows the cell through every pose: clearance, travel and the shooter's line of sight
  import  runs cell_import.py twice against a small stand-in editor and compiles the glow with the real shader compiler
  cpp     compiles ScrapHoundVisualComponent.cpp for syntax against the real engine headers, writing nothing
Leaves the poses in assets/hound/cell/work/frames.json for cell_view.py."""
import glob, json, os, re, subprocess, sys, tempfile, types
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); sys.path.insert(0, HERE)
ART = os.path.join(ROOT, 'assets', 'hound', 'cell'); WORK = os.path.join(ART, 'work'); SOURCE = os.path.join(ROOT, 'Calyx', 'Source', 'Calyx'); CPP = os.path.join(SOURCE, 'ScrapHoundVisualComponent.cpp'); UE = r'C:\Program Files\Epic Games\UE_5.9\Engine'
man = json.load(open(os.path.join(ART, 'cell.json'))); src = open(CPP, encoding='utf-8').read()


def fit():
    import io, contextlib, numpy as np
    os.makedirs(WORK, exist_ok=True); path = os.path.join(HERE, 'hound_check.py'); text = open(path, encoding='utf-8').read(); old = "W = os.path.join(A, 'work')"; assert text.count(old) == 1
    said = io.StringIO(); sys.argv = [path]
    with contextlib.redirect_stdout(said):
        try: exec(compile(text.replace(old, 'W = %r' % WORK), path, 'exec'), {'__file__': path, '__name__': '__main__'})
        except SystemExit as e: code = e.code
    assert not code, said.getvalue()[-2500:]
    at = np.array([float(x) for x in re.search(r'CellMount\(([^)]*)\)', src).group(1).split(',')]); assert np.abs(at - man['mount']).max() < .02, 'CellMount is %s, cell.json says %s' % (at, man['mount'])
    A = os.path.join(ROOT, 'assets', 'hound', 'export'); parts = json.load(open(os.path.join(A, 'hound_parts.json')))['parts']; blob = open(os.path.join(A, 'hound_parts.bin'), 'rb').read(); own = open(os.path.join(ART, 'cell.bin'), 'rb').read()
    V = lambda b, e: np.concatenate([np.frombuffer(b, '<f4', s['vertices'] * 8, s['offset']).reshape(-1, 8)[:, :3] for s in e['sections']]).astype(float)
    def R(q): x, y, z, w = q; return np.array([[1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w)], [2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w)], [2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)]])
    data = json.load(open(os.path.join(WORK, 'frames.json'))); I = {n: i for i, n in enumerate(data['names'])}; cell = V(own, man['parts']['Cell']); coil = cell[cell[:, 0] < 11]
    near = ['Tail1', 'Tail2', 'Tail3'] + ['Rear%s_%s' % (s, p) for s in 'LR' for p in ('Upper', 'Lower')]; verts = {n: V(blob, parts[n])[::5] for n in near}; clip = {}; spots = {}
    for f in data['frames'][::2]:
        b = f['p'][0]; B = R(b[3:7]); c = B @ at + b[:3]; spots.setdefault(f['s'], []).append(c)
        for n, v in verts.items():
            p = f['p'][I[n]]; w = (v @ R(p[3:7]).T + p[:3] - c) @ B; deep = np.minimum(10.2 - np.hypot(w[:, 0], w[:, 2]), 17.6 - np.abs(w[:, 1])).max()   # into the cylinder round the coil
            if deep > clip.get(n, (-99,))[0]: clip[n] = (round(float(deep), 1), f['s'], round(f['t'], 2))
    rest = spots['idle'][0]; assert np.abs(rest - man['rest']).max() < .1, rest
    b = data['frames'][0]['p'][0]; here = coil @ R(b[3:7]).T + rest; mid = (here.min(0) + here.max(0)) / 2
    print('hound_check passes. Rest centre', rest.round(1).tolist(), '| coil box', here.min(0).round(1).tolist(), here.max(0).round(1).tolist())
    for c in (mid, [-90, 0, 105], [-92, 0, 95]): d = np.linalg.norm(here - c, axis=1); print('   sphere round %s: %.1f cm holds all of it, 20 cm holds %.0f%%' % (np.round(c, 1).tolist(), d.max(), (d < 20).mean() * 100))
    for s, p in spots.items(): p = np.array(p) - rest; print('   %-7s travel x %+.0f..%+.0f  y %+.0f..%+.0f  z %+.0f..%+.0f' % (s, p[:, 0].min(), p[:, 0].max(), p[:, 1].min(), p[:, 1].max(), p[:, 2].min(), p[:, 2].max()))
    print('   deepest into the coil (negative is clear, cm):', clip); return clip


def importer():
    text = open(os.path.join(HERE, 'cell_import.py'), encoding='utf-8').read(); made = {'/Game/Hunt/Hound/Materials/M_Hound' + s: 1 for s in ('', '_Steel', '_Dark', '_Copper')}; before = set(made); log, warned, wired = [], [], {}
    pub = UE + r'\Source\Runtime\Engine\Public\Materials'
    class Thing:
        def __init__(s, kind='', **k): s.kind, s.d = kind, k
        def set_editor_property(s, k, v):
            s.d[k] = v
        def get_editor_property(s, k): return s.d.setdefault(k, Thing(k))
        def get_bounding_box(s): v = s.d['v']; return types.SimpleNamespace(**{n: types.SimpleNamespace(**{a: f(p[i] for p in v) for i, a in enumerate('xyz')}) for n, f in (('min', min), ('max', max))})
    class Mod(types.ModuleType):
        def __getattr__(s, k):
            if k.startswith('MaterialExpression'): return k
            if k[0].isupper(): return type(k, (), {'__getattr__': lambda s, n: n, '__call__': lambda s, *a, **d: Thing(k, **d)})()
            raise AttributeError(k)
    def expression(m, cls, *a): assert os.path.exists(os.path.join(pub, cls + '.h')), cls; return Thing(cls)
    def connect(a, o, e, pin): assert pin in [i.d['input_name'] for i in e.d['inputs']]; wired[pin] = a; return True
    def finish(e, pin, prop): wired[prop] = e; return True
    def append(dm, b, k): n = len(b.d['vertices']); assert n == len(b.d['normals']) == len(b.d['uv0']) and max(map(max, b.d['triangles'])) < n; dm.d.setdefault('v', []).extend(b.d['vertices']); dm.d['t'] = dm.d.get('t', 0) + len(b.d['triangles'])
    def bake(dm, p, o): assert p not in made; made[p] = Thing('StaticMesh', **dm.d)
    u = Mod('unreal'); u.log = log.append; u.log_warning = warned.append; u.Vector = u.Vector2D = u.IntVector = u.LinearColor = lambda *a: a; u.load_asset = made.get
    u.GeometryScript_MeshEdits = types.SimpleNamespace(append_buffers_to_mesh=append); u.GeometryScript_NewAssetUtils = types.SimpleNamespace(create_new_static_mesh_asset_from_mesh=bake)
    u.EditorAssetLibrary = types.SimpleNamespace(does_asset_exist=lambda p: p in made, save_asset=lambda *a: True, delete_asset=made.pop)
    u.AssetToolsHelpers = types.SimpleNamespace(get_asset_tools=lambda: types.SimpleNamespace(create_asset=lambda n, p, *a: made.setdefault(p + '/' + n, Thing('Material'))))
    u.MaterialEditingLibrary = types.SimpleNamespace(create_material_expression=expression, connect_material_expressions=connect, connect_material_property=finish, recompile_material=lambda m: [], delete_all_material_expressions=lambda m: None); sys.modules['unreal'] = u
    for _ in range(2): exec(compile(text, 'cell_import.py', 'exec'), {'__file__': os.path.join(HERE, 'cell_import.py'), '__name__': '__main__'})
    assert not warned and len(log) == 2 and ' 0 problems' in log[1], (warned, log); new = set(made) - before; assert new == {'/Game/Hunt/Hound/Cell/M_Hound_Cell', '/Game/Hunt/Hound/Cell/SM_Hound_Cell'}, new; assert made['/Game/Hunt/Hound/Cell/SM_Hound_Cell'].d['t'] == man['triangles']
    for k, i in (('Charge', 0), ('Surge', 1)): assert wired[k].d['primitive_data_index'] == i and 'Cell->SetCustomPrimitiveDataFloat(%d' % i in src
    dxc = sorted(glob.glob(r'C:\Program Files (x86)\Windows Kits\10\bin\*\x64\dxc.exe'))[-1]
    with tempfile.TemporaryDirectory() as d:
        p = os.path.join(d, 'g.hlsl'); open(p, 'w').write('float3 f(float2 S, float T, float Charge, float Surge) {\n%s\n}\nfloat4 main(float4 p : SV_Position, float4 v : TEXCOORD0, float q : TEXCOORD1) : SV_Target { return float4(f(v.xy, v.z, v.w, q), 1); }' % wired['S'].d.get('code', re.search(r"GLOW = r'''(.*?)'''", text, re.S).group(1)))
        r = subprocess.run([dxc, '-T', 'ps_6_0', '-E', 'main', '-Fo', 'NUL', p], capture_output=True, text=True); assert r.returncode == 0 and 'warning' not in r.stderr, r.stdout + r.stderr
    print(log[1].split('  (')[0] + ', the same twice over, glow compiles')


def cpp():
    import reach_layout as L
    head = open(CPP[:-3] + 'h', encoding='utf-8').read(); trial = os.path.join(ROOT, 'Calyx', 'Intermediate', 'Build', 'Win64'); cl, env = L.msvc(); dirs = os.path.join(trial, 'x64', 'UnrealEditor', 'Development', 'Calyx'); shared = open(os.path.join(dirs, 'Calyx.Shared.rsp'), encoding='utf-8').read()
    pch = os.path.join(trial, 'x64', 'CalyxEditor', 'Development', 'UnrealEd', 'SharedPCH.UnrealEd.Project.ValApi.ValExpApi.Cpp20.h'); gen = open(os.path.join(trial, 'UnrealEditor', 'Inc', 'Calyx', 'UHT', 'ScrapHoundVisualComponent.generated.h'), encoding='utf-8').read(); at = lambda s: next(i for i, x in enumerate(head.splitlines(), 1) if x.strip().startswith(s))
    gen = re.sub(r'_h_(\d+)_(\w+)', lambda m: '_h_%d_%s' % (at('UCLASS' if m[2] == 'PROLOG' else 'GENERATED_BODY()'), m[2]), gen)     # the line numbers Unreal's own tool would write
    with tempfile.TemporaryDirectory() as d:
        open(os.path.join(d, 'ScrapHoundVisualComponent.generated.h'), 'w', encoding='utf-8').write(gen); rsp = os.path.join(d, 'check.rsp')
        with open(rsp, 'w', encoding='utf-8') as f: f.write(f'"{CPP}"\n/Zs\n/I"{d}"\n/I"{SOURCE}"\n/FI"{pch}"\n/FI"{os.path.join(dirs, "Definitions.Calyx.h")}"\n' + (f'/Yu"{pch}"\n/Fp"{pch}.pch"\n' if os.path.exists(pch + '.pch') else '') + shared.replace('\n/c\n', '\n') + '\n/nologo\n/TP\n/GR-\n/std:c++20\n/wd5054\n')
        r = subprocess.run([cl, '@' + rsp], cwd=UE + r'\Source', env=env, capture_output=True, text=True, errors='ignore', timeout=110)
    bad = [x for x in (r.stdout + r.stderr).splitlines() if 'error' in x or 'ScrapHoundVisual' in x and 'warning' in x]; assert r.returncode == 0 and not bad, '\n'.join(bad[:25] or [r.stdout[-1500:]]); print('no errors or warnings')


if __name__ == '__main__':
    if len(sys.argv) == 2: {'fit': fit, 'import': importer, 'cpp': cpp}[sys.argv[1]](); sys.exit()
    blender = sorted(glob.glob(r'C:\Program Files\Blender Foundation\Blender *\*\python\bin\python.exe'))[-1]   # the one with numpy
    todo = {k: subprocess.Popen([blender if k == 'fit' else sys.executable, '-B', os.path.abspath(__file__), k], stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True) for k in ('fit', 'import', 'cpp')}; bad = 0
    for k, p in todo.items(): out = p.communicate()[0].strip(); bad |= p.returncode != 0; print('FAIL' if p.returncode else 'PASS', k + ':', out[-3500:])
    sys.exit(bad)
