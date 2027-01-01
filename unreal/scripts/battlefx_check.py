"""Offline checks for the combat effects, side by side in well under a minute. Starts neither Unreal nor its build tool.

    python scripts/battlefx_check.py
  contract  the meshes are the sizes the shaders and the rules expect, and C++, shaders and import script agree on their numbers
  import    runs battlefx_import.py twice against a stand-in editor that knows the 5.9 headers, and compiles its shaders
  cpp       compiles CalyxBattleFx.cpp for syntax against the real engine headers, writing nothing
"""
import array, glob, json, math, os, re, subprocess, sys, tempfile, types
from concurrent.futures import ThreadPoolExecutor
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); sys.path.insert(0, HERE)
import reach_layout as L
UE = r'C:\Program Files\Epic Games\UE_5.9\Engine'; SOURCE = os.path.join(ROOT, 'Calyx', 'Source', 'Calyx'); CPP = os.path.join(SOURCE, 'CalyxBattleFx.cpp'); IMPORT = os.path.join(HERE, 'battlefx_import.py'); ART = os.path.join(ROOT, 'assets', 'battlefx')
src, head, text = (open(p, encoding='utf-8').read() for p in (CPP, CPP[:-3] + 'h', IMPORT)); man = json.load(open(os.path.join(ART, 'battlefx.json'))); blob = open(os.path.join(ART, 'battlefx.bin'), 'rb').read()

def contract():
    import battlefx_build as B
    rows, index = B.dome(); P = [r[:3] for r in rows]; assert all(abs(math.hypot(*p) - 100) < .01 for p in P), 'the dome is not a sphere of 100 cm'
    low = {}
    for t in index: # no holes above the ground: every border is shared by exactly two cells
        a, b = sorted(tuple(round(v, 2) for v in P[k]) for k in t[1:]); low.setdefault((a, b), []).append(rows[t[1]][13])
    assert all(len(v) == 2 and v[0] == v[1] for (a, b), v in low.items() if min(a[2], b[2]) > 0), 'the lattice has a gap or an uneven edge'
    petals = sum(v[0] for v in low.values()); assert 40 < petals < 160, petals
    fresh = {k: (len(r), len(i)) for k, (r, i) in dict(Dome=(rows, index), Ground=B.ground(), Streak=B.streak(), Burst=B.burst()).items()}; assert fresh == {k: (v['vertices'], v['triangles']) for k, v in man['parts'].items()}, 'run battlefx_build.py again'
    num = lambda name: float(re.search(r'\b%s = (-?[\d.]+)' % name, src).group(1)); cell, nx, ny, x0, y0 = map(num, ('HeightCell', 'HeightCellsX', 'HeightCellsY', 'HeightWest', 'HeightNorth')); x1, y1 = x0 + nx * cell, y0 + ny * cell
    assert '(P.xy + float2(%d, %d)) / float2(%d, %d)' % (-x0, -y0, x1 - x0, y1 - y0) in text, 'the ground shader and CalyxBattleFx.cpp read the height map differently'
    west = open(os.path.join(SOURCE, 'WestReach.h'), encoding='utf-8').read(); rim, long_ = (float(re.search(r'constexpr float %s = ([\d.]+)f' % k, west).group(1)) for k in ('Radius', 'Extension')); edge = rim + 650 + 35
    assert x0 <= -long_ - edge and x1 >= edge and y0 <= -edge and y1 >= edge, 'the height map ends inside the walkable valley'
    assert (x0 + 5600) % cell == 0 and (y0 + 5600) % cell == 0 and cell == 70, 'the samples in the eastern valley have moved'
    rules = json.load(open(os.path.join(ROOT, 'Calyx', 'Config', 'Weapons.json')))['weapons']['spear']['skills']; by = {s['action']: s for s in rules}; assert by['dome']['radius'] == 4.5 and by['taunt']['radius'] == 6.5
    assert by['dome']['durationMs'] / 1000 > .45 + .7, 'the dome would close before it has opened'
    assert all('Mesh == 0' in src and 'TEXT("%s")' % k in src for k in man['parts'])
    return 'sealed lattice, %d of %d edges draw the petals, %d triangles in all, radii 450 and 650 cm come from the weapon data' % (petals, len(low), sum(v['triangles'] for v in man['parts'].values()))

# ------------------------------------------------------------------ the import
def importer():
    import reach_check as R
    header, pub = R.header_names(); snake = R.snake; names = lambda s: {snake(x) for x in re.findall(r'\b(\w+)(?:\s*:\s*1|\s*=\s*[^;\n]+|\[\w+\])?;', s)}; known = names(header); cache = {}
    def read(*parts): p = os.path.join(pub, *parts); return open(p, encoding='utf-8', errors='ignore').read()
    def props(cls):
        """Every property of an expression class and of the classes it is built on."""
        if cls not in cache: s = read('Public', 'Materials', cls + '.h'); up = re.search(r'class\s+(?:\w+\s+)?U%s\s*(?:final\s*)?:\s*public\s+U(\w+)' % cls, s).group(1); cache[cls] = names(s) | (props(up) if up != 'MaterialExpression' and os.path.exists(os.path.join(pub, 'Public', 'Materials', up + '.h')) else set())
        return cache[cls]
    enums = header + ''.join(read(*p) for p in (('Public', 'SceneTypes.h'), ('Public', 'Materials', 'MaterialExpressionCustom.h'), ('Public', 'Materials', 'MaterialExpressionTransform.h'), ('Public', 'Materials', 'MaterialExpressionTextureBase.h'), ('Classes', 'Engine', 'TextureDefines.h'))); enums += open(UE + r'\Source\Runtime\Engine\Public\MaterialValueType.h', errors='ignore').read() if os.path.exists(UE + r'\Source\Runtime\Engine\Public\MaterialValueType.h') else ''
    log, warned, made, shaders, saved, line = [], [], {}, [], [], ['']
    class Thing:
        def __init__(s, kind): s.__dict__.update(kind=kind, d={}, wires={})
        def set_editor_property(s, k, v):
            if s.kind.startswith('MaterialExpression'): assert k in props(s.kind), (s.kind, 'has no', k)
            elif s.kind in ('Material', 'Texture', 'Options', 'Buffers', 'Task', 'StaticMesh'): assert k in known, (s.kind, 'has no', k)
            s.d[k] = v
        def get_material(s, i): return s.d['static_materials'][i]['material_interface']
        def get_bounding_box(s): v = s.d['mesh']; return types.SimpleNamespace(**{n: types.SimpleNamespace(**{a: f(p[i] for p in v) for i, a in enumerate('xyz')}) for n, f in (('min', min), ('max', max))})
    class Enum:
        def __init__(s, n): s.n = n
        def __getattr__(s, k):
            assert re.search(r'\b' + k.replace('_', '_?') + r'\b', enums, re.I), ('no enum entry', s.n, k); return k
        def __call__(s, *a, **k): return Thing(s.n)
    class Mod(types.ModuleType):
        def __getattr__(s, k):
            if k.startswith('MaterialExpression'): return k
            if k[0].isupper(): return Enum(k)
            raise AttributeError(k)
    def pins(e): return [i.d['input_name'] for i in e.d['inputs']] if e.kind.endswith('Custom') else [''] if e.kind.endswith('Transform') else []
    def width(e, o):
        k = e.kind[18:]
        if k == 'Custom': return next((int(x.d['output_type'][-1]) for x in e.d.get('additional_outputs', []) if x.d['output_name'] == o), int(e.d['output_type'][-1]))
        return {'Time': 1, 'ScalarParameter': 1, 'TextureCoordinate': 2, 'TextureObject': 9, 'TextureObjectParameter': 9}.get(k, 3)
    def connect(a, o, b, p):
        assert p in pins(b), (b.kind, 'has no pin', p); assert o in ('', 'return', *[x.d['output_name'] for x in a.d.get('additional_outputs', [])]); b.wires[p] = width(a, o)
        return True
    def create(m, cls, *a): assert os.path.exists(os.path.join(pub, 'Public', 'Materials', cls + '.h')), cls; e = Thing(cls); shaders.append(e) if cls.endswith('Custom') else None; m.d.setdefault('nodes', []).append(e); return e
    def finish(e, pin, prop): assert pin in ('', 'return', 'Cover'); e.d.setdefault('feeds', set()).add(prop); return True
    def bring(ts):
        for t in ts: assert os.path.exists(t.d['filename']); made[t.d['destination_path'] + '/' + t.d['destination_name']] = Thing('Texture')
    def append(dm, b, i): n = len(b.d['vertices']); assert n == len(b.d['normals']) == len(b.d['uv0']) == len(b.d['uv2']) == len(b.d['vertex_colors']) and max(map(max, b.d['triangles'])) < n; dm.d['mesh'] = b.d['vertices']
    def bake(dm, path, o): assert path not in made, 'the old mesh is still there'; made[path] = Thing('StaticMesh'); made[path].d['mesh'] = dm.d['mesh']
    u = Mod('unreal'); u.log = log.append; u.log_warning = warned.append; u.DynamicMesh = lambda: Thing('Dyn'); u.Vector = u.Vector2D = u.IntVector = u.LinearColor = lambda *a: a; u.StaticMaterial = lambda **k: k; u.CustomInput = lambda: Thing('CustomInput'); u.CustomOutput = lambda: Thing('CustomOutput'); u.TextureFactory = u.MaterialFactoryNew = lambda: Thing('Factory'); u.AssetImportTask = lambda: Thing('Task'); u.GeometryScriptSimpleMeshBuffers = lambda: Thing('Buffers'); u.GeometryScriptCreateNewStaticMeshAssetOptions = lambda: Thing('Options'); u.load_asset = made.get
    u.GeometryScript_MeshEdits = types.SimpleNamespace(append_buffers_to_mesh=append); u.GeometryScript_NewAssetUtils = types.SimpleNamespace(create_new_static_mesh_asset_from_mesh=bake); u.EditorAssetLibrary = types.SimpleNamespace(does_asset_exist=lambda p: p in made, save_asset=lambda p, *a: saved.append(p) or True, delete_asset=made.pop)
    u.AssetToolsHelpers = types.SimpleNamespace(get_asset_tools=lambda: types.SimpleNamespace(import_asset_tasks=bring, create_asset=lambda n, p, *a: made.setdefault(p + '/' + n, Thing('Material'))))
    u.MaterialEditingLibrary = types.SimpleNamespace(create_material_expression=create, connect_material_expressions=connect, connect_material_property=finish, get_material_expression_input_names=pins, get_material_expression_output_names=lambda e: [], recompile_material=lambda m: [], delete_all_material_expressions=lambda m: m.d.pop('nodes', None))
    u.SystemLibrary = types.SimpleNamespace(get_command_line=lambda: line[0]); sys.modules['unreal'] = u
    for _ in range(2): shaders.clear(); exec(compile(text, IMPORT, 'exec'), {'__file__': IMPORT, '__name__': '__main__'}) # twice, as anyone may run it again
    assert not warned and len(log) == 2 and ' 0 problems' in log[1] and len(made) == 9, (warned, log, sorted(made)); assert all(p.startswith('/Game/Hunt/BattleFx/') for p in made)
    whole, before = list(shaders), dict(made); shaders.clear(); saved.clear(); line[0] = 'UnrealEditor-Cmd.exe -run=pythonscript -BattleFxGroundOnly'
    exec(compile(text, IMPORT, 'exec'), {'__file__': IMPORT, '__name__': '__main__'}); ground = '/Game/Hunt/BattleFx/M_BattleFxGround' # the short way writes one material, the same as the whole import makes
    assert saved == [ground] and made == before and not warned and 'GROUND COMPLETE: 1 material, 0 problems' in log[2], (saved, log[2:]); code = lambda es: [e.d['code'] for e in es if e.d['description'] == 'M_BattleFxGround']; assert code(shaders) == code(whole) and len(shaders) == len(code(whole)); shaders[:] = whole
    line[0] = ''; shaders.clear(); saved.clear(); log.pop(); short = os.path.join(HERE, 'battlefx_ground_import.py'); exec(compile(open(short, encoding='utf-8').read(), short, 'exec'), {'__file__': short, '__name__': '__main__'}) # and so does its own script
    assert saved == [ground] and made == before and not warned and 'GROUND COMPLETE: 1 material, 0 problems' in log[2] and code(shaders) == code(whole); shaders[:] = whole
    sent = {}
    for p, m in made.items():
        for e in m.d.get('nodes', []):
            if e.d.get('use_custom_primitive_data'): sent[e.d['parameter_name']] = e.d['primitive_data_index']
    assert set(sent.values()) <= set(range(12)) and all(sent[k] == i for i, k in enumerate(('Birth', 'Life', 'Seed', 'Level', 'HueR', 'HueG', 'HueB', 'Kind', 'X0', 'X1', 'X2', 'X3')) if k in sent), sent
    # every shader text through the real compiler, as pixel or vertex work
    dxc = sorted(glob.glob(r'C:\Program Files (x86)\Windows Kits\10\bin\*\x64\dxc.exe'))[-1]; T = ('', 'float', 'float2', 'float3'); stages = dict(ps='float4 main(float4 p : SV_Position, float4 v : TEXCOORD0) : SV_Target', vs='float4 main(float4 p : POSITION, float4 v : TEXCOORD0) : SV_Position'); counts = dict(ps=0, vs=0)
    with tempfile.TemporaryDirectory() as d:
        for stage, sig in stages.items():
            lines, calls = ['Texture2D Map : register(t0); SamplerState Smp : register(s0);'], []
            for i, e in enumerate(shaders):
                feeds = e.d.get('feeds', set()); below = 'WORLD_POSITION_OFFSET' in str(feeds)
                if feeds and below != (stage == 'vs'): continue
                assert set(e.wires) == set(pins(e)), ('unconnected', set(pins(e)) - set(e.wires)); more = [(x.d['output_name'], int(x.d['output_type'][-1])) for x in e.d.get('additional_outputs', [])]; counts[stage] += 1
                lines.append('%s f%d(%s) {\n%s\n}' % (T[int(e.d['output_type'][-1])], i, ', '.join(['Texture2D %s, SamplerState %sSampler' % (k, k) if w == 9 else T[w] + ' ' + k for k, w in e.wires.items()] + ['inout %s %s' % (T[w], k) for k, w in more]), e.d['code']))
                calls.append(' '.join('%s %s%d = 0;' % (T[w], k, i) for k, w in more) + ' o += f%d(%s);' % (i, ', '.join(['Map, Smp' if w == 9 else 'v.' + 'xyz'[:w] for w in e.wires.values()] + [k + str(i) for k, _ in more])) + ''.join(' o += %s%d;' % (k, i) for k, _ in more))
            path = os.path.join(d, stage + '.hlsl'); open(path, 'w').write('\n'.join(lines) + '\n' + sig + ' { float3 o = 0; ' + ' '.join(calls) + ' return float4(o, 1); }\n')
            r = subprocess.run([dxc, '-T', stage + '_6_0', '-E', 'main', '-Fo', 'NUL', path], capture_output=True, text=True); assert r.returncode == 0, r.stdout + r.stderr
            if 'warning' in r.stderr: print(r.stderr[:1500])
    assert counts['ps'] >= 4 and counts['vs'] >= 3, counts
    return log[1].split('  (')[0] + '; -battlefxgroundonly writes one material; %d pixel and %d vertex texts compile' % (counts['ps'], counts['vs'])

def cpp():
    """As training_check.py does it. Only Unreal's own tool can write the generated header, so the Scrap-Hound's stands in under this class's name."""
    trial = os.path.join(ROOT, 'Calyx', 'Intermediate', 'Build', 'Win64'); cl, env = L.msvc(); dirs = os.path.join(trial, 'x64', 'UnrealEditor', 'Development', 'Calyx'); shared = open(os.path.join(dirs, 'Calyx.Shared.rsp'), encoding='utf-8').read(); pch = os.path.join(trial, 'x64', 'CalyxEditor', 'Development', 'UnrealEd', 'SharedPCH.UnrealEd.Project.ValApi.ValExpApi.Cpp20.h'); uht = os.path.join(trial, 'UnrealEditor', 'Inc', 'Calyx', 'UHT')
    gen = open(os.path.join(uht, 'ScrapHoundVisualComponent.generated.h'), encoding='utf-8').read(); at = lambda s: next(i for i, x in enumerate(head.splitlines(), 1) if x.strip().startswith(s))
    gen = re.sub(r'_h_(\d+)_(\w+)', lambda m: '_h_%d_%s' % (at('UCLASS' if m[2] == 'PROLOG' else 'GENERATED_BODY()'), m[2]), gen).replace('ScrapHoundVisualComponent', 'CalyxBattleFx').replace('USceneComponent', 'UActorComponent')
    with tempfile.TemporaryDirectory() as d:
        open(os.path.join(d, 'CalyxBattleFx.generated.h'), 'w', encoding='utf-8').write(gen)
        if not os.path.exists(os.path.join(uht, 'CalyxWeaponData.generated.h')): open(os.path.join(d, 'CalyxWeaponData.generated.h'), 'w').write('#pragma once\n') # not built yet: it only holds an enum
        rsp = os.path.join(d, 'check.rsp')
        with open(rsp, 'w', encoding='utf-8') as f: f.write(f'"{CPP}"\n/Zs\n/I"{d}"\n/I"{SOURCE}"\n/FI"{pch}"\n/FI"{os.path.join(dirs, "Definitions.Calyx.h")}"\n' + (f'/Yu"{pch}"\n/Fp"{pch}.pch"\n' if os.path.exists(pch + '.pch') else '') + shared.replace('\n/c\n', '\n') + '\n/nologo\n/TP\n/GR-\n/std:c++20\n/wd5054\n')
        r = subprocess.run([cl, '@' + rsp], cwd=UE + r'\Source', env=env, capture_output=True, text=True, errors='ignore', timeout=110)
    bad = [x for x in (r.stdout + r.stderr).splitlines() if 'error' in x or 'CalyxBattleFx' in x and 'warning' in x]; assert r.returncode == 0, '\n'.join(bad[:25] or [r.stdout[-1500:]]); return 'no errors' + (', but:\n' + '\n'.join(bad[:10]) if bad else ' or warnings')

if __name__ == '__main__':
    todo = {'contract': contract, 'import': importer, 'cpp': cpp}
    if len(sys.argv) == 2: print(todo[sys.argv[1]]()); sys.exit()
    with ThreadPoolExecutor(3) as ex: done = {k: ex.submit(subprocess.run, [sys.executable, '-B', os.path.abspath(__file__), k], capture_output=True, text=True) for k in todo}
    for k, f in done.items(): r = f.result(); print(('PASS ' if r.returncode == 0 else 'FAIL ') + k + ': ' + (r.stdout.strip() if r.returncode == 0 else (r.stdout + r.stderr)[-2200:]))
    sys.exit(any(f.result().returncode for f in done.values()))
