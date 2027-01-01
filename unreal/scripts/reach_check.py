"""Offline checks for the Emerald Reach. Starts neither Unreal nor its build tool.

python scripts/reach_check.py            everything below, side by side, in well under a minute
  layout   clear fight space, open trail, sun on the machine, colliders that match the stones, names, counts
  import   runs reach_import.py against a stand-in editor that checks every class and property in the 5.9 headers
  cpp      compiles EmeraldReach.cpp for syntax against the real engine headers, writing nothing
"""
import array, glob, json, math, os, re, subprocess, sys, types
from concurrent.futures import ThreadPoolExecutor
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); sys.path.insert(0, HERE); import reach_layout as L
ART = os.path.join(ROOT, 'assets', 'reach'); UE = r'C:\Program Files\Epic Games\UE_5.9\Engine'; TRIAL = os.path.join(ROOT, 'Calyx', 'Intermediate', 'Build', 'Win64')
def floats(p, w): a = array.array('f'); a.frombytes(open(p, 'rb').read()); return list(zip(*[iter(a)] * w))
def bounds(name):
    import struct
    d = open(os.path.join(ART, 'mesh', name + '.lod0.reach'), 'rb').read(); n = struct.unpack_from('<4sI', d)[1]; o = 8; lo, hi = [1e9] * 3, [-1e9] * 3
    for _ in range(n):
        _, nv, nt = struct.unpack_from('<16sII', d, o); o += 24; a = array.array('f'); a.frombytes(d[o:o + nv * 12])
        for k in range(3): lo[k] = min(lo[k], min(a[k::3])); hi[k] = max(hi[k], max(a[k::3]))
        o += nv * 48 + nt * 12
    return lo, hi
def layout():
    L.main.__globals__['print'] = lambda *a: None; L.main(); K = L.kinds(); out = []; places = floats(os.path.join(ART, 'layout', 'places.bin'), 10); B = {}
    for k in K: assert os.path.exists(os.path.join(ART, 'mesh', f'SM_Reach{k}.lod0.reach')), 'no mesh for ' + k
    cpp = open(L.CPP, encoding='utf-8').read(); assert re.findall(r'\{ TEXT\("SM_Reach(\w+)"\)', cpp) == K, 'Looks table is out of step with EKind'
    solid = [K.index(k) for k in ('LowerA', 'LowerB', 'LowerBroken', 'UpperA', 'UpperB', 'UpperBroken', 'Rubble', 'Wall', 'Gate', 'Block', 'BoulderA', 'BoulderB', 'Crag', 'OakA', 'OakB', 'PineA', 'PineB', 'Bush')]; near = 1e9; tall = 0; sun = [float(re.search(k + r' = (-?[\d.]+)f', cpp).group(1)) for k in ('SunYaw', 'SunPitch')]; y, p = map(math.radians, sun); d = (-math.cos(p) * math.cos(y), -math.cos(p) * math.sin(y), -math.sin(p)); shade = 0
    for r in places:
        k = int(r[0]); name = K[k]
        if k in solid:
            if name not in B: B[name] = bounds('SM_Reach' + name)
            lo, hi = B[name]; x, yy = r[1], r[2]
            if name in ('OakA', 'OakB', 'PineA', 'PineB'):
                rad = 60 * r[7]; c = (x - 300, yy, r[3] + .6 * hi[2] * r[9] - 150); t = sum(a * b for a, b in zip(c, d)); miss = math.sqrt(max(0, sum(a * a for a in c) - t * t)); shade += t > 0 and miss < 330 * r[7]
                gap = math.hypot(x, yy) - rad
            else:
                c, s = math.cos(math.radians(r[5])), math.sin(math.radians(r[5])); px, py = -(c * x + s * yy) / r[7], -(-s * x + c * yy) / r[8]; qx, qy = min(max(px, lo[0]), hi[0]), min(max(py, lo[1]), hi[1]); gap = math.hypot((px - qx) * r[7], (py - qy) * r[8])
            near = min(near, gap)
        elif name not in ('Ground', 'Mountains', 'Water', 'Fall', 'Birds', 'Motes', 'Paver', 'IvyWall', 'IvyHang') and math.hypot(r[1] - 300, r[2]) < 500: tall = max(tall, (B.setdefault(name, bounds('SM_Reach' + name))[1][2]) * r[9])
    assert near >= 1400, f'solid object {near:.0f} cm from the centre'; assert shade == 0, f'{shade} trees shade the machine'
    for e in floats(os.path.join(ART, 'layout', 'edge.bin'), 9):
        n = K[int(e[0])]; lo, hi = bounds('SM_Reach' + n); w = [(hi[i] - lo[i]) / 2 * e[5] for i in range(3)]
        if e[6]: assert all(.55 * w[i] < e[6 + i] < 1.35 * w[i] for i in (0, 1)), (n, 'collider', e[6:8], 'mesh', w[:2])
        if e[6]: assert abs(math.hypot(e[1], e[2]) - math.hypot(e[6], e[7])) > 1400 or near >= 1400
    g = array.array('f'); g.frombytes(open(os.path.join(ART, 'layout', 'ground.bin'), 'rb').read()); nx, ny = int(g[0]), int(g[1]); ax, ay = g[2:nx + 2], g[nx + 2:nx + ny + 2]; worst = max(abs(g[nx + ny + 2 + 3 * (j * nx + i)]) for j in range(ny) for i in range(nx) if math.hypot(ax[i], ay[j]) < 2100); assert worst < .5, f'ground leaves the collision floor by {worst} cm'
    return f'nearest solid object {near:.0f} cm from centre, ground flat inside 21 m, sun clear on the machine, plants beside it at most {tall:.0f} cm, {len(places)} objects'
def header_names():
    """Every reflected property and enum entry in the headers the importer leans on, in Python spelling."""
    pub = UE + r'\Source\Runtime\Engine'; files = [pub + r'\Public\Materials\Material.h', pub + r'\Classes\Engine\Texture.h', pub + r'\Classes\Engine\StaticMesh.h', pub + r'\Classes\Engine\EngineTypes.h', UE + r'\Plugins\Runtime\GeometryScripting\Source\GeometryScriptingEditor\Public\GeometryScript\CreateNewAssetUtilityFunctions.h', UE + r'\Plugins\Runtime\GeometryScripting\Source\GeometryScriptingCore\Public\GeometryScript\MeshBasicEditFunctions.h', UE + r'\Source\Editor\UnrealEd\Public\AssetImportTask.h']; return '\n'.join(open(f, encoding='utf-8', errors='ignore').read() for f in files if os.path.exists(f)), pub
def snake(n): n = re.sub(r'^b(?=[A-Z])', '', n); return re.sub(r'(?<=[a-z0-9])(?=[A-Z])|(?<=[A-Z])(?=[A-Z][a-z])', '_', n).lower()
def importer():
    text, pub = header_names(); props = {snake(x) for x in re.findall(r'\b(\w+)(?:\s*:\s*1|\s*=\s*[^;\n]+|\[\w+\])?;', text)}; log = []; made = {}
    exp = lambda c: re.findall(r'\b(\w+)(?:\s*:\s*1|\s*=\s*[^;\n]+)?;', open(os.path.join(pub, 'Public', 'Materials', f'MaterialExpression{c}.h'), encoding='utf-8', errors='ignore').read() + open(pub + r'\Public\Materials\MaterialExpressionTextureBase.h', encoding='utf-8', errors='ignore').read())
    class Thing:
        def __init__(s, kind='Thing', **k): s.__dict__.update(kind=kind, d=dict(k))
        def set_editor_property(s, k, v):
            if s.kind.startswith('MaterialExpression'): assert k in {snake(x) for x in exp(s.kind[18:])}, (s.kind, k)
            elif s.kind in ('Material', 'Texture', 'Options', 'Buffers', 'Task', 'StaticMesh'): assert k in props, (s.kind, 'has no', k)
            s.d[k] = v
        def get_editor_property(s, k): return s.d.get(k) or Thing('Nanite')
        def __enter__(s): return s
        def __exit__(s, *a): return False
        def __getattr__(s, k): return lambda *a, **q: None
    outs = {'VertexColor': ('', 'R', 'G', 'B', 'A'), 'TextureSample': ('', 'RGB', 'R', 'G', 'B', 'A', 'RGBA')}; used = {}
    def make(m, cls, *a): assert isinstance(cls, str) and os.path.exists(os.path.join(pub, 'Public', 'Materials', cls + '.h')), cls; return Thing(cls)
    def pins(e): return [i.d['input_name'] for i in e.d['inputs']] if e.kind.endswith('Custom') else ['UVs'] if 'TextureSample' in e.kind else []
    def connect(a, o, b, p): assert o in outs.get(a.kind[18:], ('',)) and p in pins(b), (a.kind, o, b.kind, p); b.d.setdefault('wires', {})[p] = width(a, o); shaders.append(b) if b.kind.endswith('Custom') and b not in shaders else None; return True
    shaders = []
    def width(e, o): # components on a wire, as the material compiler sees them
        k = e.kind[18:]
        if k == 'Custom': return int(e.d['output_type'][-1])
        return 1 if o in ('R', 'G', 'B', 'A') or k in ('Time', 'PerInstanceRandom', 'TwoSidedSign', 'Constant') else 2 if k == 'TextureCoordinate' else 3
    def hlsl(m): return []
    class Mod(types.ModuleType):
        def __getattr__(s, k):
            if k.startswith('MaterialExpression'): return k
            if k[0].isupper(): return Enum(k)
            raise AttributeError(k)
    class Enum:
        def __init__(s, n): s.n = n
        def __getattr__(s, k):
            if re.match(r'(MSM|BLEND|TLM|TC|TEXTUREGROUP|SAMPLERTYPE|SSM|CMOT|MP)_', k): assert re.search(r'\b' + k.replace('_', '_?') + r'\b', ENUMS, re.I), ('no enum entry', k)
            return f'{s.n}.{k}'
        def __call__(s, *a, **k): return Thing(s.n, **k)
    ENUMS = text + ''.join(open(pub + p, encoding='utf-8', errors='ignore').read() for p in (r'\Public\SceneTypes.h', r'\Public\Materials\MaterialExpressionCustom.h', r'\Public\Materials\MaterialExpressionTextureBase.h', r'\Public\Materials\MaterialExpressionTextureSample.h', r'\Classes\Engine\TextureDefines.h', r'\Public\MaterialShared.h') if os.path.exists(pub + p)) + open(UE + r'\Source\Runtime\Engine\Public\MaterialValueType.h', errors='ignore').read() if os.path.exists(UE + r'\Source\Runtime\Engine\Public\MaterialValueType.h') else text + ''.join(open(pub + p, encoding='utf-8', errors='ignore').read() for p in (r'\Public\SceneTypes.h', r'\Public\Materials\MaterialExpressionCustom.h', r'\Public\Materials\MaterialExpressionTextureBase.h', r'\Public\Materials\MaterialExpressionTextureSample.h', r'\Classes\Engine\TextureDefines.h') if os.path.exists(pub + p))
    u = Mod('unreal'); u.log = log.append; u.log_warning = log.append; u.DynamicMesh = lambda: Thing('Dyn'); u.Vector = lambda *a: a; u.Vector2D = lambda *a: a; u.IntVector = lambda *a: a; u.LinearColor = lambda *a: a; u.Vector4 = lambda *a: a; u.AssetImportTask = lambda: Thing('Task'); u.CustomInput = lambda: Thing('CustomInput'); u.GeometryScriptSimpleMeshBuffers = lambda: Thing('Buffers'); u.GeometryScriptCreateNewStaticMeshAssetOptions = lambda: Thing('Options'); u.ScopedSlowTask = lambda *a: Thing('Bar'); u.TextureFactory = lambda: Thing('Factory'); u.MaterialFactoryNew = lambda: Thing('Factory')
    tris = {}
    class Sizes: # remembers the switch distances it was told, as the editor does
        kept = {}
        def set_lod_screen_sizes(s, m, v): s.kept[id(m)] = v; return True
        def get_lod_screen_sizes(s, m): return s.kept[id(m)]
        def get_lod_reduction_settings(s, m, i): return s.kept.setdefault((id(m), i), Thing('Reduction'))
        def set_lod_reduction_settings(s, m, i, v): s.kept[(id(m), i)] = v
    def append(dm, b, i): n = len(b.d['vertices']); assert n == len(b.d['normals']) == len(b.d['uv0']) == len(b.d['vertex_colors']) and max(map(max, b.d['triangles'])) < n; dm.d['t'] = dm.d.get('t', 0) + len(b.d['triangles'])
    def build(d, path, o): tris[path.split('/')[-1]] = [x.d['t'] for x in (d if isinstance(d, list) else [d])]; made[path] = Thing('StaticMesh')
    def bring(ts):
        for t in ts: assert os.path.exists(t.d['filename']), t.d['filename']; made[t.d['destination_path'] + '/' + t.d['destination_name']] = Thing('Texture')
    u.GeometryScript_MeshEdits = types.SimpleNamespace(append_buffers_to_mesh=append); u.GeometryScript_NewAssetUtils = types.SimpleNamespace(create_new_static_mesh_asset_from_mesh=build, create_new_static_mesh_asset_from_mesh_lods=build); u.load_asset = made.get; u.EditorAssetLibrary = types.SimpleNamespace(does_asset_exist=lambda p: p in made, save_asset=lambda *a: True, delete_asset=lambda p: made.pop(p)); u.get_editor_subsystem = lambda c: Sizes()
    u.AssetToolsHelpers = types.SimpleNamespace(get_asset_tools=lambda: types.SimpleNamespace(import_asset_tasks=bring, create_asset=lambda n, p, *a: made.setdefault(p + '/' + n, Thing('Material')))); u.MaterialEditingLibrary = types.SimpleNamespace(create_material_expression=make, connect_material_expressions=connect, connect_material_property=lambda e, o, p: o in outs.get(e.kind[18:], ('',)), get_material_expression_input_names=pins, get_material_expression_output_names=lambda e: [], recompile_material=hlsl, delete_all_material_expressions=lambda m: None)
    # traversal_import.py makes hidden meshes without normals or colours and reads its own work back, which only the real editor can answer.
    import runpy; real = runpy.run_path; runpy.run_path = lambda p, **k: {} if os.path.basename(p) == 'traversal_import.py' else real(p, **k)
    sys.modules['unreal'] = u; path = os.path.join(HERE, 'reach_import.py'); exec(compile(open(path, encoding='utf-8').read(), path, 'exec'), {'__file__': path, '__name__': '__main__'})
    dxc = sorted(glob.glob(r'C:\Program Files (x86)\Windows Kits\10\bin\*\x64\dxc.exe'))[-1]; src = os.path.join(ART, 'layout', 'snippets.hlsl'); T = ('', 'float', 'float2', 'float3')
    with open(src, 'w') as f: # every Custom node, called once so nothing is skipped
        for i, e in enumerate(shaders): assert set(e.d['wires']) == set(pins(e)); f.write('%s f%d(%s) { %s }\n' % (T[int(e.d['output_type'][-1])], i, ', '.join(T[w] + ' ' + k for k, w in e.d['wires'].items()), e.d['code'].replace('\n', ' ')))
        f.write('float4 main(float4 p : SV_Position) : SV_Target { float3 o = 0; ' + ' '.join('o.%s += f%d(%s);' % ('xyz'[:int(e.d['output_type'][-1])], i, ', '.join('p.' + 'xyz'[:w] for w in e.d['wires'].values())) for i, e in enumerate(shaders)) + ' return float4(o, 1); }\n')
    r = subprocess.run([dxc, '-T', 'ps_6_0', '-E', 'main', '-Fo', 'NUL', src], capture_output=True, text=True); assert r.returncode == 0, r.stdout + r.stderr; log[-1] += f', {len(shaders)} shader snippets compile'
    assert 'COMPLETE' in log[-1] and ' 0 problems' in log[-1], log[-3:]; json.dump(tris, open(os.path.join(ART, 'layout', 'triangles.json'), 'w'), indent=1); return log[-1]
def cpp():
    cl, env = L.msvc(); dirs = os.path.join(TRIAL, 'x64', 'UnrealEditor', 'Development', 'Calyx'); shared = open(os.path.join(dirs, 'Calyx.Shared.rsp'), encoding='utf-8').read(); pch = os.path.join(TRIAL, 'x64', 'CalyxEditor', 'Development', 'UnrealEd', 'SharedPCH.UnrealEd.Project.ValApi.ValExpApi.Cpp20.h'); rsp = os.path.join(ART, 'layout', 'check.rsp')
    with open(rsp, 'w', encoding='utf-8') as f: f.write(f'"{L.CPP}"\n/Zs\n/I"{os.path.dirname(L.CPP)}"\n/FI"{pch}"\n/FI"{os.path.join(dirs, "Definitions.Calyx.h")}"\n' + (f'/Yu"{pch}"\n/Fp"{pch}.pch"\n' if os.path.exists(pch + '.pch') else '') + shared.replace('\n/c\n', '\n') + '\n/nologo\n/TP\n/GR-\n/std:c++20\n/wd5054\n')
    r = subprocess.run([cl, '@' + rsp], cwd=UE + r'\Source', env=env, capture_output=True, text=True, errors='ignore', timeout=100); bad = [x for x in (r.stdout + r.stderr).splitlines() if 'error' in x or 'EmeraldReach.cpp(' in x]; assert r.returncode == 0, '\n'.join(bad[:25] or [r.stdout[-1500:]]); return 'no errors' + (f', {len(bad)} warnings:\n' + '\n'.join(bad[:10]) if bad else ' or warnings')
if __name__ == '__main__':
    todo = {'layout': layout, 'import': importer, 'cpp': cpp}
    if len(sys.argv) == 2: print(todo[sys.argv[1]]()); sys.exit()
    with ThreadPoolExecutor(3) as ex: done = {k: ex.submit(subprocess.run, [sys.executable, os.path.abspath(__file__), k], capture_output=True, text=True) for k in todo}
    for k, f in done.items(): r = f.result(); print(('PASS ' if r.returncode == 0 else 'FAIL ') + k + ': ' + (r.stdout.strip() if r.returncode == 0 else (r.stdout + r.stderr)[-2500:]))
    sys.exit(any(f.result().returncode for f in done.values()))
