# Imports the Reach's landmarks into /Game/Hunt/Landmarks. Run through local_runtime.py, which starts Unreal's Python commandlet with
# rendering allowed so the shaders compile now. Re-run any time: it overwrites that folder only. Needs reach_import.py, workshop_import.py
# and relay_import.py to have run, because it borrows their textures and materials. Reads assets/landmarks, made by landmarks_build.py.
# LANDMARKS_ONLY=OldRoad,Lamp in the environment brings in only the meshes with one of those in their name, and the rust, and leaves the rest of the folder as it is.
import array, math, os, struct, time
import unreal
HERE = os.path.dirname(os.path.abspath(__file__)); ART = os.path.join(os.path.dirname(HERE), 'assets', 'landmarks'); ROOT = '/Game/Hunt/Landmarks'
EAL = unreal.EditorAssetLibrary; MEL = unreal.MaterialEditingLibrary; MP = unreal.MaterialProperty; tools = unreal.AssetToolsHelpers.get_asset_tools(); T0 = time.time(); problems = []
ONLY = [w for w in os.environ.get('LANDMARKS_ONLY', '').split(',') if w]; kept = lambda path: unreal.load_asset(path) if ONLY and EAL.does_asset_exist(path) else None

# ------------------------------------------------------------------ textures
TEX = {}
def texture(name, kind):
    task = unreal.AssetImportTask(); path = ROOT + '/Textures/' + name
    if kept(path): TEX[name] = (kept(path), kind); return
    for k, v in dict(filename=os.path.join(ART, 'tex', name + '.png'), destination_path=ROOT + '/Textures', destination_name=name, automated=True, replace_existing=True, save=False, factory=unreal.TextureFactory()).items(): task.set_editor_property(k, v)
    tools.import_asset_tasks([task]); t = unreal.load_asset(path); assert t, 'texture did not import: ' + name; TC, TG = unreal.TextureCompressionSettings, unreal.TextureGroup
    t.set_editor_property('srgb', kind == 'color'); t.set_editor_property('compression_settings', TC.TC_NORMALMAP if kind == 'normal' else TC.TC_DEFAULT); t.set_editor_property('lod_group', TG.TEXTUREGROUP_WORLD_NORMAL_MAP if kind == 'normal' else TG.TEXTUREGROUP_WORLD)
    EAL.save_asset(path, False); TEX[name] = (t, kind)
for n in ('Concrete', 'Asphalt'): texture('T_Landmark%s_D' % n, 'color'); texture('T_Landmark%s_N' % n, 'normal')
for n, kind in (('T_ReachTurf_D', 'color'), ('T_ReachStone_D', 'color'), ('T_ReachStone_N', 'normal'), ('T_ReachMacro', 'linear')):
    t = unreal.load_asset('/Game/Hunt/Reach/Textures/' + n); assert t, 'run reach_import.py first: missing ' + n; TEX[n] = (t, kind)

# ------------------------------------------------------------------ materials
F1, F2, F3 = (getattr(unreal.CustomMaterialOutputType, 'CMOT_FLOAT%d' % i) for i in (1, 2, 3))
class Graph:
    def __init__(s, name):
        s.name = name; s.path = ROOT + '/Materials/' + name; s.cache = {}
        if EAL.does_asset_exist(s.path): s.m = unreal.load_asset(s.path); MEL.delete_all_material_expressions(s.m)
        else: s.m = tools.create_asset(name, ROOT + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
        for k in ('used_with_nanite', 'used_with_instanced_static_meshes'): s.m.set_editor_property(k, True)
    def E(s, cls, **props):
        e = MEL.create_material_expression(s.m, getattr(unreal, 'MaterialExpression' + cls), -400, 0)
        for k, v in props.items(): e.set_editor_property(k, v)
        return e
    def once(s, cls):
        if cls not in s.cache: s.cache[cls] = s.E(cls)
        return s.cache[cls]
    def wire(s, src, dst, pin):
        e, out = src if isinstance(src, tuple) else (src, '')
        if not MEL.connect_material_expressions(e, out, dst, pin): raise AssertionError((s.name, pin, out))
    def code(s, out, hlsl, **ins):
        """One small HLSL expression. Names in ins become variables."""
        e = s.E('Custom', output_type=out, code=hlsl, description=s.name); pins = []
        for k in ins: c = unreal.CustomInput(); c.set_editor_property('input_name', k); pins.append(c)
        e.set_editor_property('inputs', pins)
        for k, v in ins.items(): s.wire(v, e, k)
        return e
    def tex(s, name, uv):
        t, kind = TEX[name]; st = unreal.MaterialSamplerType; e = s.E('TextureSample', texture=t, sampler_type=dict(color=st.SAMPLERTYPE_COLOR, normal=st.SAMPLERTYPE_NORMAL, linear=st.SAMPLERTYPE_LINEAR_COLOR)[kind], sampler_source=unreal.SamplerSourceMode.SSM_WRAP_WORLD_GROUP_SETTINGS)
        pins = [str(x) for x in MEL.get_material_expression_input_names(e)]; s.wire(uv, e, next((p for p in pins if p in ('UVs', 'Coordinates')), pins[0])); return e
    def out(s, prop, src):
        e, o = src if isinstance(src, tuple) else (src, '')
        if not MEL.connect_material_property(e, o, prop): raise AssertionError((s.name, str(prop), o))
    def done(s):
        for e in (MEL.recompile_material(s.m) or []): problems.append('%s: %s' % (s.name, e))
        EAL.save_asset(s.path, False); return s.m
MAT = {}
# Vertex colour everywhere: R shade, G where moss may sit, B tone. The moss is the one on the aqueduct by the hunting ground, so stone and concrete belong to one valley.
MOSS = 'float3 green = lerp(float3(.055, .075, .018), float3(.17, .19, .05), M.b); '
def solid(name, skin, colour, spare=0., uses_cracks=False, dust=False):
    """colour turns the texture D into c. K, the alpha of the vertex colour, is rust on concrete and paint on asphalt. Q is the texture's own alpha."""
    if kept(ROOT + '/Materials/' + name): return kept(ROOT + '/Materials/' + name)
    g = Graph(name); uv = g.once('TextureCoordinate'); d = g.tex('T_%s_D' % skin, uv); V = g.once('VertexColor'); N = g.once('VertexNormalWS'); P = g.once('WorldPosition')
    M = g.tex('T_ReachMacro', g.code(F2, 'return (P.xy + P.z * float2(.7, .6)) / 2200;', P=P)); ins = dict(D=d, Q=(d, 'A'), V=V, K=(V, 'A'), M=M, N=N)
    red = 'float red = saturate((dot(N.xy, float2(.97318, .23003)) * .95 + M.g * .55 - .12) * 1.9) * .82; ' if dust else 'float red = 0; '  # the way from the gate to Redrock
    if not dust or uses_cracks: ins['T'] = g.tex('T_ReachTurf_D', g.code(F2, 'return P.xy / 210;', P=P))  # seen from a step away on the deck, so the moss has the turf's own grain and a ragged edge
    grain = ' + (dot(T, float3(.3, .6, .1)) - .042) * 3' if 'T' in ins else ''; soft = 'green = lerp(green * .4, T * 1.7, .75); ' if 'T' in ins else ''
    moss = red + 'float f = saturate(((N.z * .55 + .10 + M.g * .75) * (V.g + .15%s) - %g%s) * 4) * .9 * (1 - red); ' % (' + Q * .45' if uses_cracks else '', .36 + spare, grain)
    g.out(MP.MP_BASE_COLOR, g.code(F3, moss + MOSS + soft + 'float3 c = D * (.62 + .7 * V.b) * lerp(.82, 1.12, M.r); ' + colour + 'c = lerp(c, lerp(c, float3(.42, .165, .085), .72), red); return lerp(c, green, f) * lerp(.22, 1, V.r);', **ins))
    g.out(MP.MP_ROUGHNESS, g.code(F1, moss + 'return lerp(%s, .96, max(f, red));' % ('.9' if uses_cracks else 'Q'), **ins)); g.out(MP.MP_AMBIENT_OCCLUSION, (V, 'R')); g.out(MP.MP_SPECULAR, g.E('Constant', r=.3)); g.out(MP.MP_NORMAL, g.tex('T_%s_N' % skin, uv)); return g.done()
MAT['concrete'] = solid('M_LandmarkConcrete', 'LandmarkConcrete', 'c = lerp(c, float3(.20, .085, .035), K * .62); ')
MAT['asphalt'] = solid('M_LandmarkAsphalt', 'LandmarkAsphalt', 'c = lerp(c, float3(.52, .50, .43), saturate((M.g * .9 + K - 1) * 4 + .5) * (1 - Q) * K * .8); ', .06, True)
MAT['gate'] = solid('M_LandmarkGateStone', 'ReachStone', 'c *= float3(1, .97, .90); ', dust=True)
# The workshop's and the relay's own looks. These are copies, because theirs may not be drawn as instances.
SKIN = dict(frame='/Game/Hunt/Workshop/Materials/M_WorkshopFrame', cloth='/Game/Hunt/Workshop/Materials/M_WorkshopCloth', stone='/Game/Hunt/Workshop/Materials/M_WorkshopStone', sway='/Game/Hunt/Relay/Materials/M_RelayCloth')
for k, v in SKIN.items():
    path = ROOT + '/Materials/M_Landmark' + k.capitalize(); assert EAL.does_asset_exist(v), 'run workshop_import.py and relay_import.py first: missing ' + v
    if kept(path): MAT[k] = kept(path); continue
    if EAL.does_asset_exist(path): EAL.delete_asset(path)
    m = MAT[k] = EAL.duplicate_asset(v, path); assert m, 'could not copy ' + v
    for p in ('used_with_nanite', 'used_with_instanced_static_meshes'): m.set_editor_property(p, True)
    problems += ['%s: %s' % (k, e) for e in (MEL.recompile_material(m) or [])]; EAL.save_asset(path, False)
# Old steel: rails, lamps, the mast, sign posts and car shells. R is shade and K what is left of paint or zinc. It lies in the world, so no two pieces rust alike.
def rust():
    g = Graph('M_LandmarkRust'); g.m.set_editor_property('two_sided', True); P = g.once('WorldPosition'); N = g.once('VertexNormalWS'); V = g.once('VertexColor'); at = lambda size: g.code(F2, 'return abs(N.z) > .7 ? P.xy / %d : float2((P.x + P.y * .7) * 1.6, P.z * .32) / %d;' % (size, size), P=P, N=N)  # on upright faces it runs down in streaks
    ins = dict(A=g.tex('T_ReachMacro', at(700)), B=g.tex('T_ReachMacro', at(160)), S=g.tex('T_ReachStone_D', at(90)), V=V, K=(V, 'A'), N=N)
    mix = 'float s = dot(S, float3(.3, .6, .1)) / .2383, r = saturate(.10 + .55 * A.g + .45 * B.r + (s - 1) * .35), worn = saturate((B.g * .6 + A.r * .6 + (s - 1) * .25 + K - 1.02) * 5); '
    g.out(MP.MP_BASE_COLOR, g.code(F3, mix + 'float3 c = lerp(float3(.050, .023, .014), float3(.205, .082, .033), r); c = lerp(c, float3(.33, .135, .045), smoothstep(.62, .90, B.b + (s - 1) * .3) * .4); c = lerp(c, float3(.20, .195, .175) * lerp(.7, 1.1, B.r), worn * .75); float f = saturate((N.z * .6 + A.b * .8 - 1.12) * 4) * .5; return lerp(c, lerp(float3(.055, .075, .018), float3(.17, .19, .05), B.b), f) * lerp(.22, 1, V.r) * .78;', **ins))
    g.out(MP.MP_ROUGHNESS, g.code(F1, mix + 'return lerp(.90, .62, worn);', **ins)); g.out(MP.MP_AMBIENT_OCCLUSION, (V, 'R')); g.out(MP.MP_SPECULAR, g.E('Constant', r=.3)); return g.done()
MAT['rust'] = rust()
GATE = ('SM_GateNorth', 'SM_GateSouth', 'SM_GateStones')
unreal.log('LANDMARKS textures and materials (%.0fs)' % (time.time() - T0))

# ------------------------------------------------------------------ meshes
def lin(v): return v / 12.92 if v <= .04045 else ((v + .055) / 1.055) ** 2.4
LIN = [lin(i / 255.) for i in range(256)]  # the mesh builder stores colours as sRGB bytes, the shader reads the bytes
byte = lambda v: LIN[int(min(max(v, 0), 1) * 255 + .5)]
def mesh(name):
    d = open(os.path.join(ART, 'mesh', name + '.lod0.reach'), 'rb').read(); magic, count = struct.unpack_from('<4sI', d); assert magic == b'RCH1', name
    dm = unreal.DynamicMesh(); V, V2, C, I = unreal.Vector, unreal.Vector2D, unreal.LinearColor, unreal.IntVector; it = lambda a, w: zip(*[iter(a)] * w); o = 8; keys = []; total = 0
    for k in range(count):
        key, nv, nt = struct.unpack_from('<16sII', d, o); o += 24; keys.append(key.rstrip(b'\0').decode()); got = []
        for w in (3, 3, 2, 4): a = array.array('f'); a.frombytes(d[o:o + nv * w * 4]); o += nv * w * 4; got.append(a)
        t = array.array('I'); t.frombytes(d[o:o + nt * 12]); o += nt * 12; total += nt; p, n, uv, c = got; b = unreal.GeometryScriptSimpleMeshBuffers()
        b.set_editor_property('vertices', [V(*x) for x in it(p, 3)]); b.set_editor_property('normals', [V(*x) for x in it(n, 3)]); b.set_editor_property('uv0', [V2(*x) for x in it(uv, 2)])
        b.set_editor_property('vertex_colors', [C(byte(r), byte(g), byte(b_), a) for r, g, b_, a in it(c, 4)]); b.set_editor_property('triangles', [I(x, z, y) for x, y, z in it(t, 3)])
        unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(dm, b, k)
    assert o == len(d), name; still = 'sway' not in keys; opt = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()  # cloth that moves is masked and casts nothing
    for k, v in dict(enable_collision=False, enable_recompute_normals=False, enable_recompute_tangents=True, enable_nanite=still).items(): opt.set_editor_property(k, v)
    if still: ns = opt.get_editor_property('nanite_settings'); ns.set_editor_property('enabled', True); opt.set_editor_property('nanite_settings', ns)
    path = ROOT + '/Meshes/' + name
    if EAL.does_asset_exist(path): EAL.delete_asset(path)
    unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(dm, path, opt); sm = unreal.load_asset(path); assert sm, 'mesh was not created: ' + name
    skin = lambda k: unreal.load_asset(ROOT + '/Materials/M_LandmarkGateStone') if name in GATE else MAT[k]
    sm.set_editor_property('static_materials', [unreal.StaticMaterial(material_interface=skin(k), material_slot_name=k) for k in keys]); EAL.save_asset(path, False); return total
names = sorted(f.split('.')[0] for f in os.listdir(os.path.join(ART, 'mesh')) if f.endswith('.reach')); assert len(names) >= 22, 'assets/landmarks/mesh is incomplete: run landmarks_build.py'
names = [n for n in names if not ONLY or any(w in n for w in ONLY)]; total = sum(mesh(n) for n in names)
for p in problems: unreal.log_warning('LANDMARKS PROBLEM ' + p)
unreal.log('LANDMARKS IMPORT COMPLETE: %d meshes, %d triangles, %d materials, %d problems, in %.0f s' % (len(names), total, len(MAT), len(problems), time.time() - T0))
