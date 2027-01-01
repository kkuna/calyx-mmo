"""Adds the shock cell to the Scrap-Hound: one mesh and its glow material in /Game/Hunt/Hound/Cell. Nothing else is written.
Run inside the editor or its Python commandlet, with rendering allowed:  python scripts/local_runtime.py cell_import.py
Safe to run again. Needs the hound's own materials, so hound_import.py comes first. Reads assets/hound/cell (made by cell_build.py)."""
import array, json, os, time
import unreal
HERE = os.path.dirname(os.path.abspath(__file__)); ART = os.path.join(os.path.dirname(HERE), 'assets', 'hound', 'cell'); ROOT = '/Game/Hunt/Hound/Cell'
EAL = unreal.EditorAssetLibrary; MEL = unreal.MaterialEditingLibrary; MP = unreal.MaterialProperty
T0 = time.time(); problems = []; INFO = json.load(open(os.path.join(ART, 'cell.json')))['parts']['Cell']; BLOB = open(os.path.join(ART, 'cell.bin'), 'rb').read()

# ------------------------------------------------------------------ the glow
# S.x runs along the rod, S.y once around it. ScrapHoundVisualComponent.cpp sends Charge (1 idle, more while it winds up, 0 dead) and Surge (1 stunned).
GLOW = r'''float mid = 1 - abs(S.x - .5) * 2, flow = .5 + .5 * sin(S.x * 19 - T * 4), beat = .9 + .1 * sin(T * 2.3);
// Two arcs crawl along the rod. They are faint at ease and take over when the cell shorts out.
float bend = sin(S.x * 23 + T * 31) * .06 + sin(S.x * 57 - T * 43) * .04, off = abs(frac(S.y * 2 + bend + T * .15) - .5), soft = max(fwidth(S.y) * 2, .02);
float arc = 1 - smoothstep(.03, .03 + soft + .05, off), snap = lerp(1, step(-.2, sin(T * 37) * sin(T * 23)), Surge);
float3 deep = float3(0, .42, 1), pale = float3(.5, .95, 1);
return lerp(deep, float3(.01, .72, 1), flow * .5 + mid * .3) * (1.5 + .9 * flow + .5 * mid) * beat * Charge + pale * arc * snap * (.5 * Charge + 5 * Surge * step(.02, Charge));'''


def glow():
    path = ROOT + '/M_Hound_Cell'
    if EAL.does_asset_exist(path): m = unreal.load_asset(path); MEL.delete_all_material_expressions(m)
    else: m = unreal.AssetToolsHelpers.get_asset_tools().create_asset('M_Hound_Cell', ROOT, unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property('used_with_nanite', True)
    def E(cls, **props):
        e = MEL.create_material_expression(m, getattr(unreal, 'MaterialExpression' + cls), -400, 0)
        for k, v in props.items(): e.set_editor_property(k, v)
        return e
    feed = dict(S=E('TextureCoordinate', coordinate_index=0), T=E('Time'), Charge=E('ScalarParameter', parameter_name='Charge', default_value=1.0, use_custom_primitive_data=True, primitive_data_index=0), Surge=E('ScalarParameter', parameter_name='Surge', default_value=0.0, use_custom_primitive_data=True, primitive_data_index=1))
    pins = []
    for k in feed: c = unreal.CustomInput(); c.set_editor_property('input_name', k); pins.append(c)
    e = E('Custom', output_type=unreal.CustomMaterialOutputType.CMOT_FLOAT3, code=GLOW, description='Shock cell'); e.set_editor_property('inputs', pins)
    for k, a in feed.items():
        if not MEL.connect_material_expressions(a, '', e, k): raise AssertionError(('no pin', k))
    for node, prop in ((e, MP.MP_EMISSIVE_COLOR), (E('Constant3Vector', constant=unreal.LinearColor(.004, .02, .03, 1)), MP.MP_BASE_COLOR), (E('Constant', r=.16), MP.MP_ROUGHNESS)):
        if not MEL.connect_material_property(node, '', prop): raise AssertionError(('not connected', str(prop)))
    for x in (MEL.recompile_material(m) or []): problems.append('M_Hound_Cell: %s' % x)
    EAL.save_asset(path, False); return m


def material(slot):
    if slot == 'Cell': return glow()
    path = '/Game/Hunt/Hound/Materials/' + ('M_Hound' if slot == 'Hound' else 'M_Hound_' + slot); m = unreal.load_asset(path); assert m, 'run hound_import.py first, missing ' + path; return m


# ------------------------------------------------------------------ the mesh
def manifold(t, n):
    """As in hound_import.py: a triangle on an edge that already has two owners gets its own corners, or Unreal drops it."""
    edges, seen, copies, out = {}, set(), [], []
    for i in range(0, len(t), 3):
        a, b, c = t[i], t[i + 1], t[i + 2]; es = [(a, b) if a < b else (b, a), (b, c) if b < c else (c, b), (a, c) if a < c else (c, a)]; key = tuple(sorted((a, b, c)))
        if key in seen or any(edges.get(e, 0) > 1 for e in es): out += (n + len(copies), n + len(copies) + 1, n + len(copies) + 2); copies += (a, b, c); continue
        seen.add(key); out += (a, b, c)
        for e in es: edges[e] = edges.get(e, 0) + 1
    return out, copies


slots = {s['material']: material(s['material']) for s in INFO['sections']}
dm = unreal.DynamicMesh(); V, V2, T3 = unreal.Vector, unreal.Vector2D, unreal.IntVector
for k, s in enumerate(INFO['sections']):
    n, o = s['vertices'], s['offset']; f = array.array('f'); f.frombytes(BLOB[o:o + n * 32]); raw = array.array('I'); raw.frombytes(BLOB[o + n * 32:o + n * 32 + s['triangles'] * 12]); t, copies = manifold(raw, n)
    for c in copies: f.extend(f[c * 8:c * 8 + 8])
    at = range(0, len(f), 8); b = unreal.GeometryScriptSimpleMeshBuffers()
    b.set_editor_property('vertices', [V(f[i], f[i + 1], f[i + 2]) for i in at]); b.set_editor_property('normals', [V(f[i + 3], f[i + 4], f[i + 5]) for i in at]); b.set_editor_property('uv0', [V2(f[i + 6], f[i + 7]) for i in at])
    b.set_editor_property('triangles', [T3(t[i], t[i + 1], t[i + 2]) for i in range(0, len(t), 3)]); unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(dm, b, k)
path = ROOT + '/SM_Hound_Cell'
if EAL.does_asset_exist(path): EAL.delete_asset(path)
opt = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
for k, v in dict(enable_collision=False, enable_recompute_normals=False, enable_recompute_tangents=True).items(): opt.set_editor_property(k, v)
unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(dm, path, opt); sm = unreal.load_asset(path); assert sm, 'the mesh was not created'
sm.set_editor_property('static_materials', [unreal.StaticMaterial(material_interface=m, material_slot_name=k) for k, m in slots.items()])
nan = sm.get_editor_property('nanite_settings'); nan.set_editor_property('enabled', True); sm.set_editor_property('nanite_settings', nan); EAL.save_asset(path, False)
box = sm.get_bounding_box(); got = (box.min.x, box.min.y, box.min.z, box.max.x, box.max.y, box.max.z)
if any(abs(a - b) > .5 for a, b in zip(got, INFO['min'] + INFO['max'])): problems.append('bounds %s, not %s' % (got, INFO['min'] + INFO['max']))
for p in problems: unreal.log_warning('CELL PROBLEM ' + p)
unreal.log('CELL IMPORT COMPLETE: 1 mesh, %d triangles, %d materials, %d problems  (%.0fs)' % (INFO['triangles'], len(slots), len(problems), time.time() - T0))
