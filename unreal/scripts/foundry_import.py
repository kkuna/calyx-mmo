# Imports the bellows yard into /Game/Hunt/Foundry. Run inside the Unreal editor or its Python commandlet, with rendering allowed so the
# shaders compile now:   python scripts/local_runtime.py foundry_import.py
# Re-run any time: it overwrites /Game/Hunt/Foundry only. No map, setting or other folder is touched. Reads assets/foundry, made by foundry_build.py.
# To import some meshes only, without touching the textures, the materials or the other meshes: CALYX_FOUNDRY_ONLY=Cliff0,Cliff1,Hall
# The word Materials in that list rebuilds the six materials from the textures already in the project. No mesh has to follow.
# Needs reach_import.py to have run once: growth and cloth wear the meadow's M_ReachPlant.
import array, os, runpy, struct, time
import unreal
HERE = os.path.dirname(os.path.abspath(__file__)); ART = os.path.join(os.path.dirname(HERE), 'assets', 'foundry'); ROOT = '/Game/Hunt/Foundry'
EAL = unreal.EditorAssetLibrary; MEL = unreal.MaterialEditingLibrary; MP = unreal.MaterialProperty; ST = unreal.MaterialSamplerType
tools = unreal.AssetToolsHelpers.get_asset_tools(); T0 = time.time(); problems = []
def say(s): unreal.log('FOUNDRY %s  (%.0fs)' % (s, time.time() - T0))
ONLY = [s.strip() for s in os.environ.get('CALYX_FOUNDRY_ONLY', '').split(',') if s.strip()]
REMAKE = not ONLY or 'Materials' in ONLY; ONLY_MESHES = [s for s in ONLY if s != 'Materials']
PLANT = unreal.load_asset('/Game/Hunt/Reach/Materials/M_ReachPlant'); assert PLANT, 'run reach_import.py first: growth and cloth use its plant material'

# ------------------------------------------------------------------ textures. All 1K. Colour maps are detail round one half, so none is sRGB, except that the court's tint is decoded in its material
TEX = {}
def texture(name, normal, clamp=False):
    task = unreal.AssetImportTask(); path = ROOT + '/Textures/' + name; TC = unreal.TextureCompressionSettings; TG = unreal.TextureGroup
    for k, v in dict(filename=os.path.join(ART, 'tex', name + '.png'), destination_path=ROOT + '/Textures', destination_name=name, automated=True, replace_existing=True, save=False, factory=unreal.TextureFactory()).items(): task.set_editor_property(k, v)
    tools.import_asset_tasks([task]); t = unreal.load_asset(path); assert t, 'texture did not import: ' + name
    t.set_editor_property('srgb', False); t.set_editor_property('compression_settings', TC.TC_NORMALMAP if normal else TC.TC_BC7); t.set_editor_property('lod_group', TG.TEXTUREGROUP_WORLD_NORMAL_MAP if normal else TG.TEXTUREGROUP_WORLD)
    if clamp: t.set_editor_property('address_x', unreal.TextureAddress.TA_CLAMP); t.set_editor_property('address_y', unreal.TextureAddress.TA_CLAMP)
    if not EAL.save_asset(path, False): raise RuntimeError('could not save ' + name)
    TEX[name] = (t, normal, clamp)
for n in () if ONLY else ('Rock', 'Block', 'Earth', 'Copper', 'Timber', 'Hide', 'Court'): texture('T_Foundry%s_D' % n, False, n == 'Court'); texture('T_Foundry%s_N' % n, True, n == 'Court')
if ONLY and REMAKE: # the same textures, only looked up
    for n in ('Rock', 'Block', 'Earth', 'Copper', 'Timber', 'Hide', 'Court'):
        for k in 'DN': t = unreal.load_asset(ROOT + '/Textures/T_Foundry%s_%s' % (n, k)); assert t, 'run a full foundry import first'; TEX['T_Foundry%s_%s' % (n, k)] = (t, k == 'N', n == 'Court')
say('textures')

# ------------------------------------------------------------------ materials
F1, F2, F3, F4 = (getattr(unreal.CustomMaterialOutputType, 'CMOT_FLOAT%d' % i) for i in (1, 2, 3, 4))
class Graph:
    def __init__(s, name, **props):
        s.name = name; s.path = ROOT + '/Materials/' + name; s.cache = {}
        if EAL.does_asset_exist(s.path): s.m = unreal.load_asset(s.path); MEL.delete_all_material_expressions(s.m)
        else: s.m = tools.create_asset(name, ROOT + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
        for k, v in dict(props, used_with_nanite=True, used_with_instanced_static_meshes=True).items(): s.m.set_editor_property(k, v)
    def E(s, cls, **props):
        e = MEL.create_material_expression(s.m, getattr(unreal, 'MaterialExpression' + cls), -400, 0)
        for k, v in props.items(): e.set_editor_property(k, v)
        return e
    def once(s, cls):
        if cls not in s.cache: s.cache[cls] = s.E(cls)
        return s.cache[cls]
    def wire(s, src, dst, pin):
        e, out = src if isinstance(src, tuple) else (src, '')
        if not MEL.connect_material_expressions(e, out, dst, pin): raise AssertionError((s.name, pin, out, [str(x) for x in MEL.get_material_expression_input_names(dst)], [str(x) for x in MEL.get_material_expression_output_names(e)]))
    def code(s, out, hlsl, **ins):
        """One small HLSL expression. Names in ins become variables."""
        e = s.E('Custom', output_type=out, code=hlsl, description=s.name); pins = []
        for k in ins: c = unreal.CustomInput(); c.set_editor_property('input_name', k); pins.append(c)
        e.set_editor_property('inputs', pins)
        for k, v in ins.items(): s.wire(v, e, k)
        return e
    def tex(s, name, uv=None):
        t, normal, clamp = TEX['T_Foundry' + name]; e = s.E('TextureSample', texture=t, sampler_type=ST.SAMPLERTYPE_NORMAL if normal else ST.SAMPLERTYPE_LINEAR_COLOR, sampler_source=unreal.SamplerSourceMode.SSM_FROM_TEXTURE_ASSET if clamp else unreal.SamplerSourceMode.SSM_WRAP_WORLD_GROUP_SETTINGS)
        pins = [str(x) for x in MEL.get_material_expression_input_names(e)]; s.wire(uv or s.UV, e, next((p for p in pins if p in ('UVs', 'Coordinates')), pins[0])); return e
    def out(s, prop, src):
        e, o = src if isinstance(src, tuple) else (src, '')
        if not MEL.connect_material_property(e, o, prop): raise AssertionError((s.name, str(prop), o))
    def done(s):
        for e in (MEL.recompile_material(s.m) or []): problems.append('%s: %s' % (s.name, e))
        if not EAL.save_asset(s.path, False): raise RuntimeError('could not save ' + s.name)
        return s.m
    P = property(lambda s: s.once('WorldPosition')); V = property(lambda s: s.once('VertexColor')); VA = property(lambda s: (s.once('VertexColor'), 'A')); UV = property(lambda s: s.once('TextureCoordinate')); N = property(lambda s: s.once('VertexNormalWS'))
    def k(s, x): return s.E('Constant', r=x)
    def sides(s, name, size): return s.tex(name, s.code(F2, 'return float2(P.y, -P.z) / %g;' % size, P=s.P)), s.tex(name, s.code(F2, 'return float2(P.x, -P.z) / %g;' % size, P=s.P)), s.tex(name, s.code(F2, 'return P.xy / %g;' % size, P=s.P))
MAT = {}
if not REMAKE:
    MAT = {k.lower(): unreal.load_asset(ROOT + '/Materials/M_Foundry' + k) for k in ('Rock', 'Ground', 'Stone', 'Timber', 'Hide', 'Copper')}; assert all(MAT.values()), 'run a full foundry import first'
else:

    # Vertex colour is finished albedo with its shade already in it. Maps only add what is too fine to model, so every one averages to a half.
    # It reaches these shaders already linear. Raising it to 2.2 here once more is what made the brick blood red and the bare copper almost black.
    WEIGH = 'float3 w = pow(abs(N), 4); w /= w.x + w.y + w.z; '
    g = Graph('M_FoundryRock', tangent_space_normal=False); dx, dy, dz = g.sides('Rock_D', 400); nx, ny, nz = g.sides('Rock_N', 400); broad = g.tex('Rock_D', g.code(F2, 'return float2(P.x * .8 + P.y * .6, P.x * .3 - P.z) / 1700;', P=g.P))
    g.out(MP.MP_BASE_COLOR, g.code(F3, WEIGH + 'return V * (X * w.x + Y * w.y + Z * w.z) * 2 * lerp(1, B * 2, .8);', N=g.N, V=g.V, X=dx, Y=dy, Z=dz, B=broad))
    g.out(MP.MP_NORMAL, g.code(F3, WEIGH + 'return normalize(N + (float3(0, X.x, -X.y) * w.x + float3(Y.x, 0, -Y.y) * w.y + float3(Z.xy, 0) * w.z) * 1.1);', N=g.N, X=nx, Y=ny, Z=nz)); g.out(MP.MP_ROUGHNESS, g.k(.93)); g.out(MP.MP_SPECULAR, g.k(.2)); MAT['rock'] = g.done()

    # The court's picture is 64 m across and fades out at its rim. Ground UVs are metres from the middle over 3, so nothing here depends on where the yard stands.
    g = Graph('M_FoundryGround'); far = g.tex('Earth_D', g.code(F2, 'float2 m = UV * 3; return float2(m.x * .7648 - m.y * .6442, m.x * .6442 + m.y * .7648) / 11;', UV=g.UV)); cuv = g.code(F2, 'return UV * (3. / 64.) + .5;', UV=g.UV); e, r, c = g.tex('Earth_D'), g.tex('Rock_D'), g.tex('Court_D', cuv)
    g.out(MP.MP_BASE_COLOR, g.code(F3, 'return lerp(V, pow(C, 2.2), M) * lerp(E, R, A) * 2 * (B + .5);', V=g.V, A=g.VA, C=c, M=(c, 'A'), E=e, R=r, B=far))
    g.out(MP.MP_NORMAL, g.code(F3, 'return normalize(float3(E.xy * (1 - A) + R.xy * A + C.xy * M, 1));', E=g.tex('Earth_N'), R=g.tex('Rock_N'), C=g.tex('Court_N', cuv), M=(c, 'A'), A=g.VA)); g.out(MP.MP_ROUGHNESS, g.k(.94)); g.out(MP.MP_SPECULAR, g.k(.18)); MAT['ground'] = g.done()

    def plain(name, tex, rough, spec, k=1.):
        g = Graph('M_Foundry' + name); d = g.tex(tex + '_D'); g.out(MP.MP_BASE_COLOR, g.code(F3, 'return V * D * 2 * %g;' % k, V=g.V, D=d)); g.out(MP.MP_NORMAL, g.tex(tex + '_N')); g.out(MP.MP_ROUGHNESS, g.code(F1, 'return saturate(%g + (.5 - H) * .25);' % rough, H=(d, 'A'))); g.out(MP.MP_SPECULAR, g.k(spec)); return g.done()
    MAT['timber'] = plain('Timber', 'Timber', .84, .22, .8); MAT['hide'] = plain('Hide', 'Hide', .70, .3, .8)

    # Long marks that rain leaves down a wall, and patches as big as a cart. Both lie across the stones, so the courses stop reading as tiles.
    def runs(g): return g.tex('Block_D', g.code(F2, 'return float2((P.x * .8 + P.y * .9) / 210, -P.z / 2600);', P=g.P))
    # Brick and stone. The yard's floor is at world Z 0; the last metre above it is dusty. Vertex alpha 1 is worn paving, which has its dust painted in.
    g = Graph('M_FoundryStone'); d = g.tex('Block_D'); broad = g.tex('Block_D', g.code(F2, 'return float2(P.x * .35 + P.y * .94, P.x * .3 - P.z) / 1150;', P=g.P))
    g.out(MP.MP_BASE_COLOR, g.code(F3, """float a = saturate(.5 + (M.r - .5) * 4.5); float3 c = V * D * 2; float l = dot(c, float3(.3, .59, .11));
c = lerp(c, l * float3(1.30, .95, .70), .04 + .24 * a) * (.50 + .44 * a);
float side = 1 - abs(N.z), up = smoothstep(.35, .9, N.z);
c *= lerp(float3(1, 1, 1), float3(.40, .37, .37), smoothstep(.53, .66, S.r) * side * .62);
return lerp(c, float3(.37, .225, .135) * saturate(V.r / .34), up * (.25 + .4 * a) + (1 - up) * saturate(1 - P.z / 110) * .32 * (1 - A));""", V=g.V, A=g.VA, D=d, M=broad, S=runs(g), N=g.N, P=g.P))
    g.out(MP.MP_NORMAL, g.tex('Block_N')); g.out(MP.MP_ROUGHNESS, g.code(F1, 'return saturate(.92 + (.5 - H) * .25);', H=(d, 'A'))); g.out(MP.MP_SPECULAR, g.k(.2)); MAT['stone'] = g.done()

    # Copper, in the order it ages: brown oxide, bare where it is rubbed; a dull film; then a crust of verdigris where vertex alpha invites it, below joints and down the runs. Dust on top.
    # The baked shade holds for every layer, so crevices stay dark under the green. Alpha out is how metallic it still is.
    g = Graph('M_FoundryCopper'); d = g.tex('Copper_D'); b = g.tex('Copper_D', g.code(F2, 'return UV * .23 + .37;', UV=g.UV))
    c = g.code(F4, """float hold = A * .8 + (H - .5) * .9 + (G - .5) * 1.2 + (S.r - .5) * 1.6 * (1 - abs(N.z)) + N.z * .08;
float crust = smoothstep(.50, .78, hold), film = smoothstep(.26, .56, hold), rub = smoothstep(.52, .72, D.r + (B.r - .5) * 1.5) * (1 - film), shade = saturate(V.r / .55);
float3 c = lerp(V * .30 + float3(.030, .019, .013) * shade, V * .85, rub * .65);
c = lerp(c, float3(.115, .088, .055) * shade, film * .7);
c = lerp(c, lerp(float3(.075, .118, .094), float3(.150, .215, .170), saturate(.5 + (D.r - .5) * 4)) * shade, crust * .9);
float dust = smoothstep(.55, .95, N.z) * smoothstep(.44, .60, (B.r + D.r) * .5) * .6;
c = lerp(c, float3(.33, .205, .125) * shade, dust) * lerp(1, D * 2, .9);
return float4(c, .9 * (1 - crust) * (1 - film * .45) * (1 - dust));""", V=g.V, A=g.VA, D=d, H=(d, 'A'), B=b, G=(b, 'A'), S=runs(g), N=g.N)
    g.out(MP.MP_BASE_COLOR, g.code(F3, 'return C.rgb;', C=c)); g.out(MP.MP_METALLIC, g.code(F1, 'return C.a;', C=c)); g.out(MP.MP_ROUGHNESS, g.code(F1, 'return lerp(.88, .50, C.a / .9);', C=c)); g.out(MP.MP_NORMAL, g.tex('Copper_N')); MAT['copper'] = g.done()
MAT['plant'] = PLANT; say('materials')

# ------------------------------------------------------------------ meshes
def lin(v): return v / 12.92 if v <= .04045 else ((v + .055) / 1.055) ** 2.4
LIN = [lin(i / 255.) for i in range(256)]  # what is written here is what the shader reads: linear for the yard's own materials
def byte(v): return LIN[int(min(max(v, 0), 1) * 255 + .5)]
def read(path):
    d = open(path, 'rb').read(); magic, count = struct.unpack_from('<4sI', d); assert magic == b'RCH1', path; o = 8; out = []
    for _ in range(count):
        key, nv, nt = struct.unpack_from('<16sII', d, o); o += 24; part = [key.rstrip(b'\0').decode()]
        for w in (3, 3, 2, 4): a = array.array('f'); a.frombytes(d[o:o + nv * w * 4]); o += nv * w * 4; part.append(a)
        a = array.array('I'); a.frombytes(d[o:o + nt * 12]); o += nt * 12; out.append(part + [a])
    assert o == len(d), path; return out
def dynamic(path, keys):
    dm = unreal.DynamicMesh(); V, V2, C, I = unreal.Vector, unreal.Vector2D, unreal.LinearColor, unreal.IntVector; it = lambda a, w: zip(*[iter(a)] * w); r2 = 0.; total = 0
    for key, p, n, uv, c, t in read(path):
        if key not in keys: keys.append(key)
        tone = (lambda v: min(max(v, 0.), 1.)) if key == 'plant' else byte # M_ReachPlant raises it to 2.2 itself
        b = unreal.GeometryScriptSimpleMeshBuffers(); r2 = max(r2, max(x * x + y * y + z * z for x, y, z in it(p, 3))); total += len(t) // 3
        b.set_editor_property('vertices', [V(*x) for x in it(p, 3)]); b.set_editor_property('normals', [V(*x) for x in it(n, 3)]); b.set_editor_property('uv0', [V2(*x) for x in it(uv, 2)])
        b.set_editor_property('vertex_colors', [C(tone(r), tone(g_), tone(b_), a) for r, g_, b_, a in it(c, 4)]); b.set_editor_property('triangles', [I(x, z, y) for x, y, z in it(t, 3)])
        unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(dm, b, keys.index(key))
    kept = dm.get_triangle_count()
    if kept != total: raise RuntimeError('%s: Unreal kept %d of %d triangles. Run foundry_topology.py' % (os.path.basename(path), kept, total)) # before the old asset is touched
    return dm, r2 ** .5, total
apply_sizes = runpy.run_path(os.path.join(HERE, 'reach_lods.py'))['set_sizes'] # falls back to the class default where a commandlet has no editor subsystem
def mesh(name):
    lods, keys, radius, total = [], [], 0, 0
    while os.path.exists(os.path.join(ART, 'mesh', '%s.lod%d.reach' % (name, len(lods)))): dm, r, k = dynamic(os.path.join(ART, 'mesh', '%s.lod%d.reach' % (name, len(lods))), keys); lods.append(dm); radius = radius or r; total = total or k
    opt = unreal.GeometryScriptCreateNewStaticMeshAssetOptions(); nan = 'plant' not in keys
    for k, v in dict(enable_collision=False, enable_recompute_normals=False, enable_recompute_tangents=True, enable_nanite=nan).items(): opt.set_editor_property(k, v)
    if nan: ns = opt.get_editor_property('nanite_settings'); ns.set_editor_property('enabled', True); opt.set_editor_property('nanite_settings', ns)
    path = ROOT + '/Meshes/' + name
    if EAL.does_asset_exist(path): EAL.delete_asset(path)
    f = unreal.GeometryScript_NewAssetUtils
    if len(lods) > 1: f.create_new_static_mesh_asset_from_mesh_lods(lods, path, opt)
    else: f.create_new_static_mesh_asset_from_mesh(lods[0], path, opt)
    sm = unreal.load_asset(path); assert sm, 'mesh was not created: ' + name
    sm.set_editor_property('static_materials', [unreal.StaticMaterial(material_interface=MAT[k], material_slot_name=k) for k in keys])
    if len(lods) > 1:
        try: apply_sizes(sm, name, radius, len(lods))
        except Exception as ex: problems.append('%s kept default LOD distances: %s' % (name, ex))
    if not EAL.save_asset(path, False): raise RuntimeError('could not save ' + name)
    say('%s: %d triangles' % (name, total)); return total
names = sorted({f.split('.')[0] for f in os.listdir(os.path.join(ART, 'mesh')) if f.endswith('.reach')}); assert len(names) >= 34, 'assets/foundry/mesh is incomplete: run foundry_build.py'
if ONLY:
    missing = [n for n in ONLY_MESHES if 'SM_Foundry' + n not in names]; assert not missing, 'CALYX_FOUNDRY_ONLY names no such mesh: %s' % missing
    names = ['SM_Foundry' + n for n in dict.fromkeys(ONLY_MESHES)]
with unreal.ScopedSlowTask(len(names), 'Importing the bellows yard') as bar:
    total = 0
    for n in names: bar.enter_progress_frame(1, n); total += mesh(n)
for p in problems: unreal.log_warning('FOUNDRY PROBLEM ' + p)
unreal.log('FOUNDRY IMPORT COMPLETE%s: %d meshes, %d triangles, %d materials, %d textures, %d problems' % (' (only %s)' % ', '.join(ONLY) if ONLY else '', len(names), total, len(MAT) - 1 if REMAKE else 0, 0 if ONLY else len(TEX), len(problems)))
