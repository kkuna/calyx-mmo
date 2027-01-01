# Imports the Emerald Reach into /Game/Hunt/Reach. Run inside the Unreal editor or its Python commandlet,
# with rendering allowed so the shaders compile now. Re-run any time: it overwrites /Game/Hunt/Reach only.
# Everything it reads sits in ../assets/reach, built by reach_build.py. No map or setting is touched.
import array, os, struct, time
import unreal
HERE = os.path.dirname(os.path.abspath(__file__)); ART = os.path.join(os.path.dirname(HERE), 'assets', 'reach'); ROOT = '/Game/Hunt/Reach'
EAL = unreal.EditorAssetLibrary; MEL = unreal.MaterialEditingLibrary; MP = unreal.MaterialProperty; tools = unreal.AssetToolsHelpers.get_asset_tools(); T0 = time.time(); problems = []
def say(s): unreal.log('REACH %s  (%.0fs)' % (s, time.time() - T0))

# ------------------------------------------------------------------ textures
TEX = {}
def texture(name, kind, alpha_cut=False):
    task = unreal.AssetImportTask()
    for k, v in dict(filename=os.path.join(ART, 'tex', name + '.png'), destination_path=ROOT + '/Textures', destination_name=name, automated=True, replace_existing=True, save=False, factory=unreal.TextureFactory()).items(): task.set_editor_property(k, v)
    tools.import_asset_tasks([task]); t = unreal.load_asset(ROOT + '/Textures/' + name); assert t, 'texture did not import: ' + name
    t.set_editor_property('srgb', kind == 'color'); t.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_NORMALMAP if kind == 'normal' else unreal.TextureCompressionSettings.TC_DEFAULT)
    t.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD_NORMAL_MAP if kind == 'normal' else unreal.TextureGroup.TEXTUREGROUP_WORLD)
    if alpha_cut: t.set_editor_property('do_scale_mips_for_alpha_coverage', True); t.set_editor_property('alpha_coverage_thresholds', unreal.Vector4(0, 0, 0, .4))
    EAL.save_asset(ROOT + '/Textures/' + name, False); TEX[name] = (t, kind)
for n in ('Stone', 'Earth', 'Turf', 'Bark', 'Leaf'): texture('T_Reach%s_D' % n, 'color', n == 'Leaf'); texture('T_Reach%s_N' % n, 'normal')
texture('T_ReachRipple_N', 'normal'); texture('T_ReachMacro', 'linear'); say('textures')

# ------------------------------------------------------------------ materials
F1, F2, F3 = (getattr(unreal.CustomMaterialOutputType, 'CMOT_FLOAT%d' % i) for i in (1, 2, 3))
class Graph:
    def __init__(s, name, two_sided=False, foliage=False, nanite=False, blend=None, unlit=False, clip=None):
        path = ROOT + '/Materials/' + name; s.name = name; s.path = path
        if EAL.does_asset_exist(path): s.m = unreal.load_asset(path); MEL.delete_all_material_expressions(s.m)
        else: s.m = tools.create_asset(name, ROOT + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
        sm = unreal.MaterialShadingModel; p = s.m.set_editor_property
        p('two_sided', two_sided); p('shading_model', sm.MSM_TWO_SIDED_FOLIAGE if foliage else sm.MSM_UNLIT if unlit else sm.MSM_DEFAULT_LIT); p('blend_mode', blend or unreal.BlendMode.BLEND_OPAQUE); p('used_with_instanced_static_meshes', True); p('used_with_nanite', nanite)
        if clip: p('opacity_mask_clip_value', clip)
        if blend == unreal.BlendMode.BLEND_TRANSLUCENT and not unlit: p('translucency_lighting_mode', unreal.TranslucencyLightingMode.TLM_SURFACE)
        s.cache = {}
    def E(s, cls, **props):
        e = MEL.create_material_expression(s.m, getattr(unreal, 'MaterialExpression' + cls), -400, 0)
        for k, v in props.items(): e.set_editor_property(k, v)
        return e
    def once(s, cls): return s.cache.setdefault(cls, None) or s.cache.__setitem__(cls, s.E(cls)) or s.cache[cls]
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
        t, kind = TEX[name]; st = unreal.MaterialSamplerType; e = s.E('TextureSample', texture=t, sampler_type=dict(color=st.SAMPLERTYPE_COLOR, normal=st.SAMPLERTYPE_NORMAL, linear=st.SAMPLERTYPE_LINEAR_COLOR)[kind], sampler_source=unreal.SamplerSourceMode.SSM_WRAP_WORLD_GROUP_SETTINGS)
        pins = [str(x) for x in MEL.get_material_expression_input_names(e)]; s.wire(uv, e, next((p for p in pins if p in ('UVs', 'Coordinates')), pins[0])); return e
    def out(s, prop, src):
        e, o = src if isinstance(src, tuple) else (src, '')
        if not MEL.connect_material_property(e, o, prop): raise AssertionError((s.name, str(prop), o))
    def done(s):
        for e in (MEL.recompile_material(s.m) or []): problems.append('%s: %s' % (s.name, e))
        EAL.save_asset(s.path, False); return s.m
    P = property(lambda s: s.once('WorldPosition')); V = property(lambda s: s.once('VertexColor')); VA = property(lambda s: (s.once('VertexColor'), 'A')); UV = property(lambda s: s.once('TextureCoordinate')); T = property(lambda s: s.once('Time')); N = property(lambda s: s.once('VertexNormalWS'))
    def macro(s): return s.tex('T_ReachMacro', s.code(F2, 'return (P.xy + P.z * float2(.7, .6)) / 2200;', P=s.P))
    def k(s, x): return s.E('Constant', r=x)
MAT = {}
def stone(tint, moss):
    g = Graph('M_Reach' + ('Stone' if moss == 1 else 'Rock'), nanite=True); d = g.tex('T_ReachStone_D', g.UV); M = g.macro()
    f = g.code(F1, 'float f = (N.z * .55 + .10 + M.g * .75) * (V.g * %g + .15); return saturate((f - .36) * 4) * .9;' % moss, N=g.N, M=M, V=g.V)
    g.out(MP.MP_BASE_COLOR, g.code(F3, 'float3 c = D * float3(%g, %g, %g) * (.62 + .7 * V.b); c *= lerp(.82, 1.12, M.r); return lerp(c, lerp(float3(.055, .075, .018), float3(.17, .19, .05), M.b), F) * lerp(.22, 1, V.r);' % tint, D=d, V=g.V, M=M, F=f))
    g.out(MP.MP_ROUGHNESS, g.code(F1, 'return lerp(R, .96, F);', R=(d, 'A'), F=f)); g.out(MP.MP_AMBIENT_OCCLUSION, (g.V, 'R')); g.out(MP.MP_SPECULAR, g.k(.3)); g.out(MP.MP_NORMAL, g.tex('T_ReachStone_N', g.UV)); return g.done()
MAT['stone'] = stone((1, .97, .90), 1); MAT['rock'] = stone((.80, .80, .77), 1.05)

g = Graph('M_ReachGround', nanite=True); uv = g.code(F2, 'return P.xy / 250;', P=g.P); M = g.macro(); e = g.tex('T_ReachEarth_D', uv); t = g.tex('T_ReachTurf_D', uv); r = g.tex('T_ReachStone_D', g.code(F2, 'return (P.xy + P.z * .6) / 520;', P=g.P))
g.out(MP.MP_BASE_COLOR, g.code(F3, '''float bare = saturate((V.r + (M.b - .5) * .5) * 2 - .5); float3 turf = lerp(B, float3(.20, .18, .065), M.r * .5);
float3 c = lerp(turf, A, bare); c = lerp(c, C * float3(.8, .8, .75), saturate(V.g + (M.g - .5) * V.g)); return lerp(c, A * float3(.45, .45, .42), V.b);''', V=g.V, M=M, A=e, B=t, C=r))
g.out(MP.MP_ROUGHNESS, g.code(F1, 'return lerp(.93, .45, V.b * .8);', V=g.V)); g.out(MP.MP_SPECULAR, g.k(.2)); g.out(MP.MP_NORMAL, g.tex('T_ReachEarth_N', uv)); MAT['ground'] = g.done()

g = Graph('M_ReachMountain', nanite=True); a = g.tex('T_ReachMacro', g.code(F2, 'return UV * 1.9;', UV=g.UV)); b = g.tex('T_ReachMacro', g.code(F2, 'return UV.yx * .31;', UV=g.UV))
g.out(MP.MP_BASE_COLOR, g.code(F3, 'return pow(V, 2.2) * lerp(.72, 1.28, A.g * .5 + B.r * .5);', V=g.V, A=a, B=b)); g.out(MP.MP_ROUGHNESS, g.k(.95)); g.out(MP.MP_SPECULAR, g.k(.15)); MAT['mountain'] = g.done()

WIND = 'float ph = P.x * .0042 + P.y * .0026; float s = sin(ph + T * 1.5) + .35 * sin(ph * 5.3 + T * 3.7) + .4; float fl = sin(T * 7 + dot(P, float3(.061, .083, .047))); return float3(1, .45, -.12) * s * A * %g + fl * A * %g;'
def soft(g, normal=None):
    """Keeps the authored normal on both faces, so a clump is lit as one soft volume."""
    s = g.E('TwoSidedSign'); g.out(MP.MP_NORMAL, g.code(F3, 'return N * S;' if normal else 'return float3(0, 0, S);', **(dict(N=normal, S=s) if normal else dict(S=s))))
g = Graph('M_ReachPlant', two_sided=True, foliage=True); M = g.macro()
c = g.code(F3, 'float3 c = pow(V, 2.2); return lerp(c, float3(.33, .25, .08) * (.35 + dot(c, 1)), saturate(R * .22 + (M.r - .45) * .5) * .6);', V=g.V, R=g.E('PerInstanceRandom'), M=M)
g.out(MP.MP_BASE_COLOR, c); g.out(MP.MP_SUBSURFACE_COLOR, g.code(F3, 'return C * .6;', C=c)); g.out(MP.MP_ROUGHNESS, g.k(.62)); g.out(MP.MP_SPECULAR, g.k(.25)); g.out(MP.MP_WORLD_POSITION_OFFSET, g.code(F3, WIND % (5.5, .35), P=g.P, T=g.T, A=g.VA)); soft(g); MAT['plant'] = g.done()

g = Graph('M_ReachLeaf', two_sided=True, foliage=True, blend=unreal.BlendMode.BLEND_MASKED, clip=.4); d = g.tex('T_ReachLeaf_D', g.UV)
c = g.code(F3, 'return lerp(D, float3(.30, .25, .05), saturate(V.g * .24 + R * .14)) * V.r;', D=d, V=g.V, R=g.E('PerInstanceRandom'))
g.out(MP.MP_BASE_COLOR, c); g.out(MP.MP_SUBSURFACE_COLOR, g.code(F3, 'return C * .75;', C=c)); g.out(MP.MP_OPACITY_MASK, (d, 'A')); g.out(MP.MP_ROUGHNESS, g.k(.56)); g.out(MP.MP_SPECULAR, g.k(.3)); g.out(MP.MP_WORLD_POSITION_OFFSET, g.code(F3, WIND % (7, 1.3), P=g.P, T=g.T, A=g.VA)); soft(g, g.tex('T_ReachLeaf_N', g.UV)); MAT['leaf'] = g.done()

g = Graph('M_ReachBark'); g.out(MP.MP_BASE_COLOR, g.tex('T_ReachBark_D', g.UV)); g.out(MP.MP_NORMAL, g.tex('T_ReachBark_N', g.UV)); g.out(MP.MP_ROUGHNESS, g.k(.9)); g.out(MP.MP_SPECULAR, g.k(.2)); MAT['bark'] = g.done()

g = Graph('M_ReachWater'); n1 = g.tex('T_ReachRipple_N', g.code(F2, 'return P.xy / 330 + T * float2(.021, -.050);', P=g.P, T=g.T)); n2 = g.tex('T_ReachRipple_N', g.code(F2, 'return P.yx / 190 + T * float2(-.045, .018);', P=g.P, T=g.T)); M = g.tex('T_ReachMacro', g.code(F2, 'return P.xy / 160 + T * float2(.05, -.09);', P=g.P, T=g.T))
g.out(MP.MP_BASE_COLOR, g.code(F3, 'float3 c = lerp(float3(.085, .085, .045), float3(.010, .030, .025), V.r); return lerp(c, .72, saturate(V.g * 1.5 * M.b));', V=g.V, M=M)); g.out(MP.MP_ROUGHNESS, g.code(F1, 'return .06 + .5 * saturate(V.g * 1.5 * M.b);', V=g.V, M=M)); g.out(MP.MP_SPECULAR, g.k(.5)); g.out(MP.MP_NORMAL, g.code(F3, 'return normalize(float3((A.xy + B.xy) * lerp(.16, .6, V.g), 1));', A=n1, B=n2, V=g.V)); MAT['water'] = g.done()

g = Graph('M_ReachFall', two_sided=True, blend=unreal.BlendMode.BLEND_TRANSLUCENT); s_ = g.tex('T_ReachMacro', g.code(F2, 'return A > .5 ? UV * .35 + T * float2(.02, .05) : UV * float2(1, .5) - float2(0, T * .62);', UV=g.UV, T=g.T, A=g.VA))
g.out(MP.MP_BASE_COLOR, g.code(F3, 'return float3(.80, .85, .87);')); g.out(MP.MP_EMISSIVE_COLOR, g.code(F3, 'return float3(.20, .22, .23);')); g.out(MP.MP_ROUGHNESS, g.k(.5)); g.out(MP.MP_OPACITY, g.code(F1, 'float q = saturate(1 - length(UV * 2 - 1)); return A > .5 ? q * q * M.r * .32 : saturate(V.r * S * 1.25);', UV=g.UV, A=g.VA, V=g.V, M=s_, S=(s_, 'A'))); MAT['fall'] = g.done()

g = Graph('M_ReachBird', two_sided=True); g.out(MP.MP_BASE_COLOR, g.code(F3, 'return float3(.018, .018, .02);')); g.out(MP.MP_ROUGHNESS, g.k(.7)); g.out(MP.MP_WORLD_POSITION_OFFSET, g.code(F3, 'float beat = saturate(sin(T * .8 + V.r * 31) * 2 + .9); return float3(0, 0, (sin(T * 10 + V.r * 43) * beat + .25) * A * 34);', T=g.T, V=g.V, A=g.VA)); MAT['bird'] = g.done()
g = Graph('M_ReachMote', two_sided=True, unlit=True, blend=unreal.BlendMode.BLEND_TRANSLUCENT); g.out(MP.MP_EMISSIVE_COLOR, g.code(F3, 'return float3(1.1, .88, .58);')); g.out(MP.MP_OPACITY, g.code(F1, 'float q = saturate(1 - length(UV * 2 - 1)); return q * .55;', UV=g.UV)); g.out(MP.MP_WORLD_POSITION_OFFSET, g.code(F3, 'float3 a = T * (.16 + .22 * V) + V.gbr * 6.28; return float3(sin(a.x) * 75, cos(a.y) * 75, sin(a.z) * 28);', T=g.T, V=g.V)); MAT['mote'] = g.done()
say('materials')

# ------------------------------------------------------------------ meshes
def lin(v): return v / 12.92 if v <= .04045 else ((v + .055) / 1.055) ** 2.4
LIN = [lin(i / 255.) for i in range(256)]  # the mesh builder stores colours as sRGB bytes, the shader reads the bytes
def read(path):
    d = open(path, 'rb').read(); magic, count = struct.unpack_from('<4sI', d); assert magic == b'RCH1', path; o = 8; out = []
    for _ in range(count):
        name, nv, nt = struct.unpack_from('<16sII', d, o); o += 24; part = [name.rstrip(b'\0').decode()]
        for w, code in ((3, 'f'), (3, 'f'), (2, 'f'), (4, 'f')): a = array.array(code); a.frombytes(d[o:o + nv * w * 4]); o += nv * w * 4; part.append(a)
        a = array.array('I'); a.frombytes(d[o:o + nt * 12]); o += nt * 12; out.append(part + [a])
    return out
def dynamic(path, keys):
    dm = unreal.DynamicMesh(); V, V2, C, I = unreal.Vector, unreal.Vector2D, unreal.LinearColor, unreal.IntVector; r2 = 0.
    for name, p, n, uv, c, t in read(path):
        if name not in keys: keys.append(name)
        b = unreal.GeometryScriptSimpleMeshBuffers(); it = lambda a, w: zip(*[iter(a)] * w); r2 = max(r2, max(x * x + y * y + z * z for x, y, z in it(p, 3)))
        b.set_editor_property('vertices', [V(*x) for x in it(p, 3)]); b.set_editor_property('normals', [V(*x) for x in it(n, 3)]); b.set_editor_property('uv0', [V2(*x) for x in it(uv, 2)])
        b.set_editor_property('vertex_colors', [C(LIN[int(r * 255 + .5)], LIN[int(g_ * 255 + .5)], LIN[int(b_ * 255 + .5)], a) for r, g_, b_, a in it(c, 4)]); b.set_editor_property('triangles', [I(x, z, y) for x, y, z in it(t, 3)])
        unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(dm, b, keys.index(name))
    return dm, r2 ** .5
SOLID = ('stone', 'rock', 'ground', 'mountain')
import runpy
apply_sizes = runpy.run_path(os.path.join(HERE, 'reach_lods.py'))['set_sizes']
def mesh(name):
    lods = []; keys = []; radius = 0
    while os.path.exists(os.path.join(ART, 'mesh', '%s.lod%d.reach' % (name, len(lods)))): dm, r = dynamic(os.path.join(ART, 'mesh', '%s.lod%d.reach' % (name, len(lods))), keys); lods.append(dm); radius = radius or r
    opt = unreal.GeometryScriptCreateNewStaticMeshAssetOptions(); nan = all(k in SOLID for k in keys)
    for k, v in dict(enable_collision=False, enable_recompute_normals=False, enable_recompute_tangents=True, enable_nanite=nan).items(): opt.set_editor_property(k, v)
    if nan: ns = opt.get_editor_property('nanite_settings'); ns.set_editor_property('enabled', True); opt.set_editor_property('nanite_settings', ns)
    path = ROOT + '/Meshes/' + name
    if EAL.does_asset_exist(path): EAL.delete_asset(path)
    f = unreal.GeometryScript_NewAssetUtils
    if len(lods) > 1: f.create_new_static_mesh_asset_from_mesh_lods(lods, path, opt)
    else: f.create_new_static_mesh_asset_from_mesh(lods[0], path, opt)
    sm = unreal.load_asset(path); assert sm, 'mesh was not created: ' + name
    # EmeraldReach.cpp recolours just these meshes from their vertex colour data at runtime.
    if name in ('SM_ReachPoppy', 'SM_ReachGrassSeed', 'SM_ReachGrassA', 'SM_ReachOakA', 'SM_ReachOakB'):
        sm.set_editor_property('allow_cpu_access', True)
    sm.set_editor_property('static_materials', [unreal.StaticMaterial(material_interface=MAT[k], material_slot_name=k) for k in keys])
    if len(lods) > 1:
        try: apply_sizes(sm, name, radius, len(lods))
        except Exception as ex: problems.append('%s kept default LOD distances: %s' % (name, ex))
    EAL.save_asset(path, False)
names = sorted({f.split('.')[0] for f in os.listdir(os.path.join(ART, 'mesh')) if f.endswith('.reach')}); assert len(names) >= 36, 'assets/reach/mesh is incomplete: run reach_build.py'
with unreal.ScopedSlowTask(len(names), 'Importing the Emerald Reach') as bar:
    for n in names: bar.enter_progress_frame(1, n); mesh(n)
say('%d meshes' % len(names))
for p in problems: unreal.log_warning('REACH PROBLEM ' + p)
unreal.log('REACH IMPORT COMPLETE: %d meshes, %d materials, %d textures, %d problems' % (len(names), len(MAT), len(TEX), len(problems)))

# Keep traversal meshes in sync with the displayed surface on future terrain imports.
import runpy
runpy.run_path(os.path.join(HERE, 'traversal_import.py'))
