# Imports the vista into /Game/Hunt/Vista. Run inside the Unreal editor or its Python commandlet, after reach_import.py,
# with rendering allowed so the shaders compile now. Re-run any time: it overwrites /Game/Hunt/Vista only.
# Reads assets/vista, made by vista_build.py, and borrows three textures from /Game/Hunt/Reach. No map or setting is touched.
import array, math, os, struct, time
import unreal
HERE = os.path.dirname(os.path.abspath(__file__)); ART = os.path.join(os.path.dirname(HERE), 'assets', 'vista'); ROOT = '/Game/Hunt/Vista'
EAL = unreal.EditorAssetLibrary; MEL = unreal.MaterialEditingLibrary; MP = unreal.MaterialProperty; BM = unreal.BlendMode; SM = unreal.MaterialShadingModel
tools = unreal.AssetToolsHelpers.get_asset_tools(); T0 = time.time(); problems = []
def say(s): unreal.log('VISTA %s  (%.0fs)' % (s, time.time() - T0))

# ------------------------------------------------------------------ textures
TEX = {}
def texture(name, packing):
    task = unreal.AssetImportTask(); path = ROOT + '/Textures/' + name
    for k, v in dict(filename=os.path.join(ART, 'tex', name + '.png'), destination_path=ROOT + '/Textures', destination_name=name, automated=True, replace_existing=True, save=False, factory=unreal.TextureFactory()).items(): task.set_editor_property(k, v)
    tools.import_asset_tasks([task]); t = unreal.load_asset(path); assert t, 'texture did not import: ' + name
    t.set_editor_property('srgb', False); t.set_editor_property('compression_settings', packing); t.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD); EAL.save_asset(path, False); TEX[name] = (t, 'linear')
TC = unreal.TextureCompressionSettings
texture('T_VistaCliff', TC.TC_DEFAULT); texture('T_VistaFall', TC.TC_DEFAULT); texture('T_VistaRelief', TC.TC_BC7) # four slopes in one texture, so it needs the better packing
for n, kind in (('T_ReachStone_D', 'color'), ('T_ReachTurf_D', 'color'), ('T_ReachMacro', 'linear')):
    t = unreal.load_asset('/Game/Hunt/Reach/Textures/' + n); assert t, 'run reach_import.py first: missing ' + n; TEX[n] = (t, kind)
say('textures')

# ------------------------------------------------------------------ materials
F1, F2, F3 = (getattr(unreal.CustomMaterialOutputType, 'CMOT_FLOAT%d' % i) for i in (1, 2, 3))
class Graph:
    def __init__(s, name, **props):
        s.name = name; s.path = ROOT + '/Materials/' + name
        if EAL.does_asset_exist(s.path): s.m = unreal.load_asset(s.path); MEL.delete_all_material_expressions(s.m)
        else: s.m = tools.create_asset(name, ROOT + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
        for k, v in props.items(): s.m.set_editor_property(k, v)
        s.cache = {}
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
    def tex(s, name, uv):
        t, kind = TEX[name]; st = unreal.MaterialSamplerType; e = s.E('TextureSample', texture=t, sampler_type=dict(color=st.SAMPLERTYPE_COLOR, linear=st.SAMPLERTYPE_LINEAR_COLOR)[kind], sampler_source=unreal.SamplerSourceMode.SSM_WRAP_WORLD_GROUP_SETTINGS)
        pins = [str(x) for x in MEL.get_material_expression_input_names(e)]; s.wire(uv, e, next((p for p in pins if p in ('UVs', 'Coordinates')), pins[0])); return e
    def out(s, prop, src):
        e, o = src if isinstance(src, tuple) else (src, '')
        if not MEL.connect_material_property(e, o, prop): raise AssertionError((s.name, str(prop), o))
    def done(s):
        for e in (MEL.recompile_material(s.m) or []): problems.append('%s: %s' % (s.name, e))
        EAL.save_asset(s.path, False); return s.m
    P = property(lambda s: s.once('WorldPosition')); V = property(lambda s: s.once('VertexColor')); VA = property(lambda s: (s.once('VertexColor'), 'A')); UV = property(lambda s: s.once('TextureCoordinate')); T = property(lambda s: s.once('Time')); N = property(lambda s: s.once('VertexNormalWS'))
    def k(s, x): return s.E('Constant', r=x)
    def dial(s, name, x): return s.E('ScalarParameter', parameter_name=name, default_value=x)
    def sides(s, name, size): # the same picture projected along X and along Y, upright
        return s.tex(name, s.code(F2, 'return float2(P.y, -P.z) / %g;' % size, P=s.P)), s.tex(name, s.code(F2, 'return float2(P.x, -P.z) / %g;' % size, P=s.P))
WEIGH = 'float2 w = N.xy * N.xy + 1e-4; w /= w.x + w.y; '
MAT = {}

# The ranges. Vertex colour is finished albedo with the mountains' own shade in it; alpha is bare rock. Texture only adds what is too fine to model.
g = Graph('M_VistaRange', used_with_nanite=True, tangent_space_normal=False); cx, cy = g.sides('T_VistaCliff', 4600); rx, ry = g.sides('T_VistaRelief', 4600); flat = g.code(F2, 'return P.xy / 1300;', P=g.P); ct, rt = g.tex('T_VistaCliff', flat), g.tex('T_VistaRelief', flat)
g.out(MP.MP_BASE_COLOR, g.code(F3, WEIGH + '''float rock = (dot(w, float2(X.r, Y.r)) * 1.5 + .28) * (Z.b * .5 + .78), leaf = Z.g * 1.5 + .25;
return pow(V, 2.2) * lerp(leaf, rock, A);''', N=g.N, X=cx, Y=cy, Z=ct, V=g.V, A=g.VA))
g.out(MP.MP_NORMAL, g.code(F3, WEIGH + '''float2 a = X.rg - .5, b = Y.rg - .5; float3 rock = float3(0, a.x, a.y) * w.x + float3(b.x, 0, b.y) * w.y, leaf = float3(Z.b - .5, .5 - ZA, 0);
return normalize(N + lerp(leaf * 1.5, rock * 2.2, A));''', N=g.N, X=rx, Y=ry, Z=rt, ZA=(rt, 'A'), A=g.VA))
g.out(MP.MP_ROUGHNESS, g.k(.94)); g.out(MP.MP_SPECULAR, g.k(.15)); MAT['range'] = g.done()

g = Graph('M_VistaCanopy', used_with_nanite=True); g.out(MP.MP_BASE_COLOR, g.code(F3, 'return pow(V, 2.2);', V=g.V)); g.out(MP.MP_ROUGHNESS, g.k(.9)); g.out(MP.MP_SPECULAR, g.k(.15)); MAT['canopy'] = g.done()

# Outcrops. Vertex colour: R shade, G where turf may sit, B tone of the bed. The turf matches M_ReachGround, so beds grow out of the hill.
g = Graph('M_VistaLedge', used_with_nanite=True, used_with_instanced_static_meshes=True, tangent_space_normal=False); sx, sy = g.sides('T_ReachStone_D', 240); cx, cy = g.sides('T_VistaCliff', 900); rx, ry = g.sides('T_VistaRelief', 900); up = g.code(F2, 'return P.xy / 250;', P=g.P); turf, st = g.tex('T_ReachTurf_D', up), g.tex('T_ReachStone_D', up)
M = g.tex('T_ReachMacro', g.code(F2, 'return (P.xy + P.z * float2(.7, .6)) / 2200;', P=g.P))
g.out(MP.MP_BASE_COLOR, g.code(F3, WEIGH + '''float flat = saturate((N.z - .45) * 4); float3 c = lerp(X * w.x + Y * w.y, S, flat) * float3(1.25, 1.06, .80) * (.45 + .9 * V.b);
c *= lerp(dot(w, float2(CX.r, CY.r)) * 1.1 + .45, 1, flat); float3 green = lerp(B, float3(.20, .18, .065), M.r * .5); return lerp(c, green, saturate((N.z - .55) * 4) * saturate(V.g * (M.g + .6))) * V.r;''', N=g.N, X=sx, Y=sy, S=st, CX=cx, CY=cy, B=turf, M=M, V=g.V))
g.out(MP.MP_NORMAL, g.code(F3, WEIGH + 'float2 a = X.rg - .5, b = Y.rg - .5; return normalize(N + (float3(0, a.x, a.y) * w.x + float3(b.x, 0, b.y) * w.y) * 1.5);', N=g.N, X=rx, Y=ry))
g.out(MP.MP_ROUGHNESS, g.k(.93)); g.out(MP.MP_SPECULAR, g.k(.2)); g.out(MP.MP_AMBIENT_OCCLUSION, (g.V, 'R')); MAT['ledge'] = g.done()

# Mist between the ridges. It is unlit, so Glow has to follow the exposure if that ever changes.
def near(g, cm): return g.E('DepthFade', fade_distance_default=cm)
g = Graph('M_VistaMist', two_sided=True, shading_model=SM.MSM_UNLIT, blend_mode=BM.BLEND_TRANSLUCENT); M = g.tex('T_ReachMacro', g.code(F2, 'return UV * float2(.8, .35) + T * float2(.0016, .0005);', UV=g.UV, T=g.T))
g.out(MP.MP_EMISSIVE_COLOR, g.code(F3, 'return float3(1, 1.03, .98) * G;', G=g.dial('Glow', .30))); g.out(MP.MP_OPACITY, g.code(F1, 'return V.r * saturate(M.g * 2.2 - .55) * D * K;', V=g.V, M=M, D=near(g, 2500), K=g.dial('Amount', 1))); MAT['mist'] = g.done()

# Falling water: two layers of threads at different speeds, torn further apart the further they drop. G is how torn.
LIT = dict(two_sided=True, blend_mode=BM.BLEND_TRANSLUCENT, translucency_lighting_mode=unreal.TranslucencyLightingMode.TLM_SURFACE)
g = Graph('M_VistaFall', **LIT); a = g.tex('T_VistaFall', g.code(F2, 'return UV - float2(0, T * 1.25);', UV=g.UV, T=g.T)); b = g.tex('T_VistaFall', g.code(F2, 'return UV * float2(.57, .61) + float2(.31, -T * .83);', UV=g.UV, T=g.T))
g.out(MP.MP_BASE_COLOR, g.code(F3, 'return float3(.72, .78, .80);')); g.out(MP.MP_EMISSIVE_COLOR, g.code(F3, 'return float3(.13, .145, .15);')); g.out(MP.MP_ROUGHNESS, g.k(.45))
g.out(MP.MP_OPACITY, g.code(F1, 'float s = A.r * .62 + B.r * .38; return saturate(V.r * saturate(s * 1.9 - .30 - .62 * V.g * (1.25 - B.g)) * D);', V=g.V, A=a, B=b, D=near(g, 40))); MAT['fall'] = g.done()

# Spray where it lands: each puff swells, lifts and thins on its own clock. B is where in that it starts.
LIFE = 'float l = frac(T * .13 + V.b); '
g = Graph('M_VistaSpray', **LIT); p = g.tex('T_VistaFall', g.code(F2, LIFE + 'return saturate((UV - .5) / lerp(.62, 1.0, l) + .5);', UV=g.UV, T=g.T, V=g.V))
g.out(MP.MP_BASE_COLOR, g.code(F3, 'return float3(.72, .78, .80);')); g.out(MP.MP_EMISSIVE_COLOR, g.code(F3, 'return float3(.12, .135, .14);')); g.out(MP.MP_ROUGHNESS, g.k(.9)); g.out(MP.MP_SPECULAR, g.k(0))
g.out(MP.MP_OPACITY, g.code(F1, LIFE + 'return V.r * P.b * sin(3.14159 * l) * D;', T=g.T, V=g.V, P=p, D=near(g, 90))); g.out(MP.MP_WORLD_POSITION_OFFSET, g.code(F3, LIFE + 'return float3(-14, 9, 62) * l;', T=g.T, V=g.V)); MAT['spray'] = g.done()

# Weathering on the masonry. Placed by world position, so no two stains match and none repeats the blocks' own pattern.
EDGE = 'float2 e = 1 - abs(UV * 2 - 1); float edge = smoothstep(0, .45, e.x) * smoothstep(0, .35, e.y); float along = P.x * .5 - P.y * .8660254; '
DECAL = dict(material_domain=unreal.MaterialDomain.MD_DEFERRED_DECAL, blend_mode=BM.BLEND_TRANSLUCENT)
def grain(g, x, z): return g.tex('T_ReachMacro', g.code(F2, 'return float2(P.x * .5 - P.y * .8660254, -P.z) / float2(%g, %g);' % (x, z), P=g.P))
g = Graph('M_VistaDamp', **DECAL); g.out(MP.MP_BASE_COLOR, g.code(F3, 'return lerp(float3(.040, .036, .024), float3(.040, .052, .020), M.b);', M=grain(g, 700, 900))); g.out(MP.MP_ROUGHNESS, g.k(.5))
g.out(MP.MP_OPACITY, g.code(F1, EDGE + 'return .60 * edge * smoothstep(.36, .66, S.g * .7 + M.r * .3);', UV=g.UV, P=g.P, S=grain(g, 420, 5200), M=grain(g, 900, 1300))); g.done()
g = Graph('M_VistaFaded', **DECAL); g.out(MP.MP_BASE_COLOR, g.code(F3, 'return lerp(float3(.33, .285, .20), float3(.145, .145, .060), smoothstep(.42, .62, M.b));', M=grain(g, 1500, 1200))); g.out(MP.MP_ROUGHNESS, g.k(.95))
g.out(MP.MP_OPACITY, g.code(F1, EDGE + 'return .46 * edge * smoothstep(.40, .62, M.g * .65 + S.r * .35);', UV=g.UV, P=g.P, M=grain(g, 1900, 1500), S=grain(g, 430, 380))); g.done()
say('materials')

# ------------------------------------------------------------------ meshes
def lin(v): return v / 12.92 if v <= .04045 else ((v + .055) / 1.055) ** 2.4
LIN = [lin(i / 255.) for i in range(256)]  # the mesh builder stores colours as sRGB bytes, the shader reads the bytes
def byte(v): return LIN[int(min(max(v, 0), 1) * 255 + .5)]
def read(name):
    path = os.path.join(ART, 'mesh', name + '.lod0.reach'); d = open(path, 'rb').read(); magic, count = struct.unpack_from('<4sI', d); assert magic == b'RCH1', path; o = 8; out = []
    for _ in range(count):
        key, nv, nt = struct.unpack_from('<16sII', d, o); o += 24; part = [key.rstrip(b'\0').decode()]
        for w in (3, 3, 2, 4): a = array.array('f'); a.frombytes(d[o:o + nv * w * 4]); o += nv * w * 4; part.append(a)
        a = array.array('I'); a.frombytes(d[o:o + nt * 12]); o += nt * 12; out.append(part + [a])
    assert o == len(d), path; return out
def forest():
    """Joins the trees of forest.bin into one mesh: one draw, and nothing to keep per tree at run time."""
    trees = [read('SM_Vista' + n)[0] for n in ('FirA', 'FirB', 'Broad', 'FirNear', 'BroadNear')]; rows = array.array('f'); rows.frombytes(open(os.path.join(ART, 'forest.bin'), 'rb').read()); P, N, UV, C, T = (array.array(k) for k in 'ffffI'); it = lambda a, w: zip(*[iter(a)] * w)
    for x, y, z, yaw, s, tone, shade, kind in it(rows, 8):
        _, p, n, _, c, t = trees[int(kind)]; cs, sn = math.cos(math.radians(yaw)), math.sin(math.radians(yaw)); base = len(P) // 3; k = .55 + .45 * shade; r, g_, b = (.84 + .30 * tone) * k, (.88 + .18 * tone) * k, (.96 - .10 * tone) * k
        for a, b_, h in it(p, 3): P.extend((x + (a * cs - b_ * sn) * s, y + (a * sn + b_ * cs) * s, z + h * s))
        for a, b_, h in it(n, 3): N.extend((a * cs - b_ * sn, a * sn + b_ * cs, h))
        for q in it(c, 4): C.extend((q[0] * r, q[1] * g_, q[2] * b, 0.))
        T.extend(i + base for i in t)
    UV.extend([0.] * (len(P) // 3 * 2)); return [['canopy', P, N, UV, C, T]]
SOLID = ('range', 'canopy', 'ledge')
def mesh(name):
    dm = unreal.DynamicMesh(); keys = []; total = 0; V, V2, C, I = unreal.Vector, unreal.Vector2D, unreal.LinearColor, unreal.IntVector; it = lambda a, w: zip(*[iter(a)] * w)
    for key, p, n, uv, c, t in (forest() if name == 'SM_VistaForest' else read(name)):
        b = unreal.GeometryScriptSimpleMeshBuffers(); total += len(t) // 3
        b.set_editor_property('vertices', [V(*x) for x in it(p, 3)]); b.set_editor_property('normals', [V(*x) for x in it(n, 3)]); b.set_editor_property('uv0', [V2(*x) for x in it(uv, 2)])
        b.set_editor_property('vertex_colors', [C(byte(r), byte(g_), byte(b_), a) for r, g_, b_, a in it(c, 4)]); b.set_editor_property('triangles', [I(x, z, y) for x, y, z in it(t, 3)])
        unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(dm, b, len(keys)); keys.append(key)
    opt = unreal.GeometryScriptCreateNewStaticMeshAssetOptions(); nan = all(k in SOLID for k in keys)
    for k, v in dict(enable_collision=False, enable_recompute_normals=False, enable_recompute_tangents=True, enable_nanite=nan).items(): opt.set_editor_property(k, v)
    if nan: ns = opt.get_editor_property('nanite_settings'); ns.set_editor_property('enabled', True); opt.set_editor_property('nanite_settings', ns)
    path = ROOT + '/Meshes/' + name
    if EAL.does_asset_exist(path): EAL.delete_asset(path)
    unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(dm, path, opt); sm = unreal.load_asset(path); assert sm, 'mesh was not created: ' + name
    sm.set_editor_property('static_materials', [unreal.StaticMaterial(material_interface=MAT[k], material_slot_name=k) for k in keys]); EAL.save_asset(path, False); say('%s: %d triangles' % (name, total))
names = ['SM_Vista' + n for n in ('LedgeA', 'LedgeB', 'LedgeC', 'Fall', 'Mist', 'Forest', 'Ranges')]
with unreal.ScopedSlowTask(len(names), 'Importing the vista') as bar:
    for n in names: bar.enter_progress_frame(1, n); mesh(n)
for p in problems: unreal.log_warning('VISTA PROBLEM ' + p)
unreal.log('VISTA IMPORT COMPLETE: %d meshes, %d materials, %d textures, %d problems' % (len(names), len(MAT) + 2, 3, len(problems)))
