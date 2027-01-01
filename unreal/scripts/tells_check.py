"""Offline checks for the ground warnings, side by side in a few seconds. Starts neither Unreal nor its build tool.

    python scripts/tells_check.py [folder that holds HuntTelegraph.cpp]
  import  runs tells_import.py twice against a stand-in editor, compiles its shaders and compares what C++ sends with what they read
  cpp     compiles HuntTelegraph.cpp for syntax against the real engine headers, writing nothing
How far the drawn edge is from the true one is measured by tells_preview.py.
"""
import glob, os, re, subprocess, sys, tempfile, types
from concurrent.futures import ThreadPoolExecutor
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); sys.path.insert(0, HERE)
UE = r'C:\Program Files\Epic Games\UE_5.9\Engine'; SOURCE = os.path.join(ROOT, 'Calyx', 'Source', 'Calyx'); IMPORT = os.path.join(HERE, 'tells_import.py')
FOLDER = next(d for d in (*map(os.path.abspath, [a for a in sys.argv[1:] if a not in ('import', 'cpp')]), SOURCE) if os.path.exists(os.path.join(d, 'HuntTelegraph.cpp')))
CPP = os.path.join(FOLDER, 'HuntTelegraph.cpp'); src, head, text = (open(p, encoding='utf-8').read() for p in (CPP, CPP[:-3] + 'h', IMPORT))

def importer():
    log, warned, made, shaders = [], [], {'/Game/Hunt/BattleFx/T_BattleFxNoise': 'noise'}, []
    class Thing:
        def __init__(s, kind): s.__dict__.update(kind=kind, d={}, wires={}, feeds=set())
        def set_editor_property(s, k, v): s.d[k] = v
        def get_bounding_box(s): v = s.d['mesh']; return types.SimpleNamespace(**{n: types.SimpleNamespace(**{a: f(p[i] for p in v) for i, a in enumerate('xyz')}) for n, f in (('min', min), ('max', max))})
    class Names:
        def __getattr__(s, k): return k
    class Mod(types.ModuleType):
        def __getattr__(s, k):
            if k.startswith('MaterialExpression'): return k
            if k[0].isupper(): return Names()
            raise AttributeError(k)
    def width(e): return int(e.d['output_type'][-1]) if e.kind.endswith('Custom') else {'Time': 1, 'ScalarParameter': 1, 'TextureCoordinate': 2, 'TextureObject': 9}.get(e.kind[18:], 3)
    def connect(a, o, b, p): assert p in ([i.d['input_name'] for i in b.d['inputs']] if b.kind.endswith('Custom') else ['']), p; b.wires[p] = width(a); return True
    def create(m, cls, *a): e = Thing(cls); m.d.setdefault('nodes', []).append(e); shaders.extend([e] if cls.endswith('Custom') else []); return e
    def finish(e, pin, prop): e.feeds.add(prop); return True
    def append(dm, b, i): n = len(b.d['vertices']); assert n == len(b.d['normals']) == len(b.d['uv0']) == len(b.d['uv1']) and max(map(max, b.d['triangles'])) < n; dm.d['mesh'] = b.d['vertices']
    def bake(dm, path, o): assert path not in made, 'the old mesh is still there'; made[path] = Thing('StaticMesh'); made[path].d['mesh'] = dm.d['mesh']
    u = Mod('unreal'); u.log = log.append; u.log_warning = warned.append; u.Vector = u.Vector2D = u.IntVector = lambda *a: a; u.StaticMaterial = lambda **k: k; u.load_asset = made.get
    for k in ('DynamicMesh', 'CustomInput', 'CustomOutput', 'GeometryScriptSimpleMeshBuffers', 'GeometryScriptCreateNewStaticMeshAssetOptions', 'MaterialFactoryNew'): setattr(u, k, lambda k=k: Thing(k))
    u.GeometryScript_MeshEdits = types.SimpleNamespace(append_buffers_to_mesh=append); u.GeometryScript_NewAssetUtils = types.SimpleNamespace(create_new_static_mesh_asset_from_mesh=bake)
    u.EditorAssetLibrary = types.SimpleNamespace(does_asset_exist=lambda p: p in made, save_asset=lambda *a: True, delete_asset=made.pop); u.AssetToolsHelpers = types.SimpleNamespace(get_asset_tools=lambda: types.SimpleNamespace(create_asset=lambda n, p, *a: made.setdefault(p + '/' + n, Thing('Material'))))
    u.MaterialEditingLibrary = types.SimpleNamespace(create_material_expression=create, connect_material_expressions=connect, connect_material_property=finish, get_material_expression_input_names=lambda e: [], recompile_material=lambda m: [], delete_all_material_expressions=lambda m: m.d.pop('nodes', None)); sys.modules['unreal'] = u
    for _ in range(2): shaders.clear(); exec(compile(text, IMPORT, 'exec'), {'__file__': IMPORT, '__name__': '__main__'})
    assert not warned and ' 0 problems' in log[-1] and sorted(made)[1:] == ['/Game/Hunt/Tells/M_Tell', '/Game/Hunt/Tells/SM_Tell'], (warned, log, sorted(made))
    # the numbers C++ sends land where the shader reads them
    sent = {e.d['primitive_data_index']: e.d['parameter_name'] for e in made['/Game/Hunt/Tells/M_Tell'].d['nodes'] if e.d.get('use_custom_primitive_data')}; told = {0: 'Progress'}
    words = {'(double)Form.Shape': 'Kind', 'Half.X': 'HalfX', 'Half.Y': 'HalfY', 'Middle.X': 'MidX', 'Middle.Y': 'MidY', 'Form.Reach': 'Reach', 'Form.Turn': 'Turn', 'Seed': 'Seed', 'Form.Half': 'Half'}
    for at, row in re.findall(r'DataVector4\((\d+), FVector4\((.*?)\)\);', src): told.update({int(at) + i: words[w.strip()] for i, w in enumerate(re.split(r', ', row))})
    told.update({int(a): words[w] for a, w in re.findall(r'DataFloat\((\d+), (Form\.\w+)\)', src)}); assert sent == told, (sent, told)
    dxc = sorted(glob.glob(r'C:\Program Files (x86)\Windows Kits\10\bin\*\x64\dxc.exe'))[-1]; T = ('', 'float', 'float2', 'float3'); ran = 0
    with tempfile.TemporaryDirectory() as d:
        for i, e in enumerate(shaders):
            below = 'MP_WORLD_POSITION_OFFSET' in e.feeds or not e.feeds; stage = 'vs' if below else 'ps'; more = [x.d['output_name'] for x in e.d.get('additional_outputs', [])]; path = os.path.join(d, '%d.hlsl' % i); ran += 1
            args = ['Texture2D %s, SamplerState %sSampler' % (k, k) if w == 9 else T[w] + ' ' + k for k, w in e.wires.items()] + ['inout float ' + k for k in more]
            # parameters come from a constant buffer, as they do in the engine
            call = ['Map, Smp' if w == 9 else 'C%d.%s' % (n, 'xyz'[:w]) if w == 1 else 'v%d.%s' % (n % 4, 'xyz'[:w]) for n, w in enumerate(e.wires.values())] + more
            open(path, 'w').write('Texture2D Map : register(t0); SamplerState Smp : register(s0); cbuffer K { %s };\n%s f(%s) {\n%s\n}\nfloat4 main(%s) : %s { %s float3 o = f(%s); return float4(o, %s); }\n' % (' '.join('float4 C%d;' % n for n in range(20)), T[width(e)], ', '.join(args), e.d['code'], ', '.join('float4 v%d : TEXCOORD%d' % (n, n) for n in range(4)), 'SV_Position' if below else 'SV_Target', ' '.join('float %s = 0;' % k for k in more), ', '.join(call), more[0] if more else '1'))
            for tool, model in ((dxc, '_6_0'), (dxc.replace('dxc.exe', 'fxc.exe'), '_5_0')): r = subprocess.run([tool, '-T', stage + model, '-E', 'main', '-Fo', 'NUL', path], capture_output=True, text=True); assert r.returncode == 0 and 'warning' not in r.stderr.replace('warning X4000', ''), r.stdout + r.stderr # X4000 is what fxc says of any early return
    return '%s, the same twice over. %d shader texts compile for D3D12 and D3D11, and C++ sends the %d numbers they read' % (log[-1].split('  (')[0], ran, len(sent))

def cpp():
    """As battlefx_check.py does it. Only Unreal's own tool can write the generated header, so that of CalyxBattleFx stands in under this name."""
    import reach_layout as L
    trial = os.path.join(ROOT, 'Calyx', 'Intermediate', 'Build', 'Win64'); cl, env = L.msvc(); dirs = os.path.join(trial, 'x64', 'UnrealEditor', 'Development', 'Calyx'); shared = open(os.path.join(dirs, 'Calyx.Shared.rsp'), encoding='utf-8').read(); pch = os.path.join(trial, 'x64', 'CalyxEditor', 'Development', 'UnrealEd', 'SharedPCH.UnrealEd.Project.ValApi.ValExpApi.Cpp20.h')
    gen = open(os.path.join(trial, 'UnrealEditor', 'Inc', 'Calyx', 'UHT', 'CalyxBattleFx.generated.h'), encoding='utf-8').read(); at = lambda s: next(i for i, x in enumerate(head.splitlines(), 1) if x.strip().startswith(s))
    gen = re.sub(r'_h_(\d+)_(\w+)', lambda m: '_h_%d_%s' % (at('UCLASS' if m[2] == 'PROLOG' else 'GENERATED_BODY()'), m[2]), gen).replace('CalyxBattleFx', 'HuntTelegraph')
    with tempfile.TemporaryDirectory() as d:
        open(os.path.join(d, 'HuntTelegraph.generated.h'), 'w', encoding='utf-8').write(gen); rsp = os.path.join(d, 'check.rsp')
        open(rsp, 'w', encoding='utf-8').write(f'"{CPP}"\n/Zs\n/I"{d}"\n/I"{FOLDER}"\n/I"{SOURCE}"\n/FI"{pch}"\n/FI"{os.path.join(dirs, "Definitions.Calyx.h")}"\n' + (f'/Yu"{pch}"\n/Fp"{pch}.pch"\n' if os.path.exists(pch + '.pch') else '') + shared.replace('\n/c\n', '\n') + '\n/nologo\n/TP\n/GR-\n/std:c++20\n/wd5054\n')
        r = subprocess.run([cl, '@' + rsp], cwd=UE + r'\Source', env=env, capture_output=True, text=True, errors='ignore', timeout=110)
    bad = [x for x in (r.stdout + r.stderr).splitlines() if 'error' in x or 'HuntTelegraph' in x and 'warning' in x]; assert r.returncode == 0 and not bad, '\n'.join(bad[:25] or [r.stdout[-1500:]]); return os.path.relpath(CPP, ROOT) + ', no errors or warnings'

if __name__ == '__main__':
    todo = {'import': importer, 'cpp': cpp}; one = [a for a in sys.argv[1:] if a in todo]
    if one: print(todo[one[0]]()); sys.exit()
    with ThreadPoolExecutor(2) as ex: done = {k: ex.submit(subprocess.run, [sys.executable, '-B', os.path.abspath(__file__), k, *sys.argv[1:]], capture_output=True, text=True) for k in todo}
    for k, f in done.items(): r = f.result(); print(('PASS ' if r.returncode == 0 else 'FAIL ') + k + ': ' + (r.stdout.strip() if r.returncode == 0 else (r.stdout + r.stderr)[-2500:]))
    sys.exit(any(f.result().returncode for f in done.values()))
