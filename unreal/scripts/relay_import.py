# Imports the broken relay, its beacons and pennants into /Game/Hunt/Relay. Run inside the Unreal editor or its
# Python commandlet, with rendering allowed so the shaders compile now. Re-run any time: it overwrites that folder only.
# Reads assets/relay (made by assets/relay/export_relay.ts from the web client's own builders) and reuses M_ReachPlant.
import array, os, struct, time
import unreal
HERE = os.path.dirname(os.path.abspath(__file__)); ART = os.path.join(os.path.dirname(HERE), 'assets', 'relay'); ROOT = '/Game/Hunt/Relay'
EAL = unreal.EditorAssetLibrary; MEL = unreal.MaterialEditingLibrary; MP = unreal.MaterialProperty; BM = unreal.BlendMode; SM = unreal.MaterialShadingModel
tools = unreal.AssetToolsHelpers.get_asset_tools(); T0 = time.time(); problems = []
def say(s): unreal.log('RELAY %s  (%.0fs)' % (s, time.time() - T0))

# ------------------------------------------------------------------ textures
def texture(name, cloth):
    task = unreal.AssetImportTask(); path = ROOT + '/Textures/' + name
    for k, v in dict(filename=os.path.join(ART, 'tex', name + '.png'), destination_path=ROOT + '/Textures', destination_name=name, automated=True, replace_existing=True, save=False, factory=unreal.TextureFactory()).items(): task.set_editor_property(k, v)
    tools.import_asset_tasks([task]); t = unreal.load_asset(path); assert t, 'texture did not import: ' + name
    t.set_editor_property('srgb', cloth); t.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD)
    # The noise keeps slopes in blue and alpha, which block compression would step. It is only 256 pixels wide.
    t.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_DEFAULT if cloth else unreal.TextureCompressionSettings.TC_VECTOR_DISPLACEMENTMAP)
    if cloth: t.set_editor_property('do_scale_mips_for_alpha_coverage', True); t.set_editor_property('alpha_coverage_thresholds', unreal.Vector4(0, 0, 0, .4))
    EAL.save_asset(path, False); return t
NOISE = texture('T_RelayNoise', False); CLOTH = texture('T_RelayCloth', True); say('textures')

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
    def code(s, out, hlsl, extra=None, **ins):
        """One HLSL expression. Names in ins become variables; names in extra become further outputs."""
        e = s.E('Custom', output_type=out, code=hlsl, description=s.name); pins = []
        for k in ins: c = unreal.CustomInput(); c.set_editor_property('input_name', k); pins.append(c)
        e.set_editor_property('inputs', pins)
        if extra:
            more = []
            for k, kind in extra.items(): o = unreal.CustomOutput(); o.set_editor_property('output_name', k); o.set_editor_property('output_type', kind); more.append(o)
            e.set_editor_property('additional_outputs', more)
        for k, v in ins.items(): s.wire(v, e, k)
        return e
    def out(s, prop, src):
        e, o = src if isinstance(src, tuple) else (src, '')
        if not MEL.connect_material_property(e, o, prop): raise AssertionError((s.name, str(prop), o))
    def done(s):
        for e in (MEL.recompile_material(s.m) or []): problems.append('%s: %s' % (s.name, e))
        EAL.save_asset(s.path, False); return s.m
    P = property(lambda s: s.once('WorldPosition')); V = property(lambda s: s.once('VertexColor')); VA = property(lambda s: (s.once('VertexColor'), 'A')); UV = property(lambda s: s.once('TextureCoordinate'))
    T = property(lambda s: s.once('Time')); N = property(lambda s: s.once('VertexNormalWS'))
    def k(s, x): return s.E('Constant', r=x)
    def dial(s, name, x): return s.E('ScalarParameter', parameter_name=name, default_value=x)
MAT = {}

# aging.ts agedMaterial, line for line, in the web client's axes (metres, y up). Mip levels come from distance, so the
# lookups need no screen derivatives and behave the same in Nanite, shadow and Lumen passes.
AGED = '''
struct FAged { float2 Get(Texture2D Map, SamplerState Smp, float3 p, float3 w, float Mip, out float3 r) {
  float4 x = Map.SampleLevel(Smp, p.zy, Mip), y = Map.SampleLevel(Smp, p.xz, Mip), z = Map.SampleLevel(Smp, p.xy, Mip);
  r = float3(0, x.a - .5, x.b - .5) * w.x + float3(y.b - .5, 0, y.a - .5) * w.y + float3(z.b - .5, z.a - .5, 0) * w.z;
  return x.rg * w.x + y.rg * w.y + z.rg * w.z; } } Aged;
float3 p = float3(P.y, P.z, -P.x) * .01, wn = normalize(float3(N.y, N.z, -N.x));
float Mip = log2(max(distance(P, Cam) * .01, .5) * 256. / 1100.) + .3;
float3 w = pow(abs(wn), 5); w /= w.x + w.y + w.z;
float3 own = p + Age.y * float3(37.1, 19.7, 53.3), r0, r1, r2;
float2 broad = Aged.Get(Tex, TexSampler, p * .105, w, max(Mip - 3.25, 0), r0), fine = Aged.Get(Tex, TexSampler, own * .47, w, max(Mip - 1.09, 0), r1), grit = Aged.Get(Tex, TexSampler, own * 2.1 + .37, w, max(Mip + 1.07, 0), r2);
float3 c = pow(V, 2.2);
float coat = fine.x * .6 + broad.x * .3 + grit.x * .16 - .02, bare = smoothstep(.625, .655, coat) * {flake}, lip = smoothstep(.585, .625, coat) * {flake} - bare;
c = lerp(c, c * 1.14, max(lip, 0)); c = lerp(c, float3(.205, .165, .122) * (.6 + .8 * grit.x), bare * .88);
c *= lerp(1, .6 + .84 * (.4 * broad.x + .36 * fine.x + .24 * grit.x), {stain});
c *= 1 - (1 - smoothstep(.16, .38, grit.x)) * .3 * {stain};
c *= 1 - (1 - smoothstep(.004, .02, abs(fine.x - .5 + (grit.x - .5) * .12))) * smoothstep(.46, .62, broad.y) * .62 * {cracks};
float wall = 1 - abs(wn.y); float2 run = Tex.SampleLevel(TexSampler, float2(dot(p.xz, float2(-wn.z, wn.x)) * .37, p.y * .028), max(Mip - 1.43, 0)).rg;
float tail = smoothstep(.5, .8, run.x * .8 + broad.x * .3) * wall; c = lerp(c, c * float3(.46, .41, .36), tail * {stain} * .78);
float salt = smoothstep(.62, .8, run.y * .75 + fine.x * .25) * wall * (1 - tail); c = lerp(c, c * 1.28 + .018, salt * {stain} * .4);
float damp = smoothstep(.25, .95, Age.x + (fine.x - .5) * .7); c = lerp(c, c * float3(.56, .51, .4), damp * .8);
float bleed = smoothstep(.5, .72, run.x * .52 + fine.x * .34 + grit.x * .2); c = lerp(c, lerp(float3(.105, .036, .014), float3(.3, .115, .034), grit.x), bleed * {rust});
float verdigris = smoothstep(.5, .72, broad.x * .42 + fine.x * .5 + run.x * .12); c = lerp(c, lerp(float3(.075, .17, .145), float3(.2, .34, .27), grit.x), verdigris * {patina});
float rosette = smoothstep(.64, .7, fine.y * .62 + grit.y * .2 + broad.y * .2) * (.35 + .65 * grit.x); c = lerp(c, lerp(float3(.36, .34, .24), float3(.44, .24, .05), smoothstep(.5, .64, broad.x)), rosette * {lichen});
float moss = smoothstep(.42, .86, wn.y * .56 + damp * .24 + (broad.x - .5) * 1.1 + (fine.x - .5) * .55 + (grit.x - .5) * .2) * {moss};
c = lerp(c, lerp(float3(.085, .095, .028), float3(.24, .225, .068), grit.x * .75 + fine.x * .25), moss);
float dull = max(moss, bare); Rough = lerp({rough}, .97, max(dull, {corroded})); Metal = {metal} * (1 - dull);
float3 n = normalize(wn - (r1 * .9 + r2 * 1.15) * {relief}); Nrm = float3(-n.z, n.x, n.y);
return saturate(c);'''
def aged(name, **o):
    v = dict(flake=0, stain=0, cracks=0, rust=0, patina=0, lichen=0, moss=0, rough=.7, metal=0, relief=.8); v.update(o); v['corroded'] = max(v['rust'], v['patina']) * .5
    src = AGED
    for k, x in v.items(): src = src.replace('{%s}' % k, '%.4f' % x)
    g = Graph(name, used_with_nanite=True, tangent_space_normal=False)
    tex = g.E('TextureObject', texture=NOISE, sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_LINEAR_COLOR)
    c = g.code(F3, src, dict(Rough=F1, Metal=F1, Nrm=F3), P=g.P, N=g.N, V=g.V, Age=g.UV, Cam=g.E('CameraPositionWS'), Tex=tex)
    g.out(MP.MP_BASE_COLOR, (c, 'return')); g.out(MP.MP_ROUGHNESS, (c, 'Rough')); g.out(MP.MP_METALLIC, (c, 'Metal')); g.out(MP.MP_NORMAL, (c, 'Nrm')); g.out(MP.MP_SPECULAR, g.k(.35)); return g.done()
MAT['casing'] = aged('M_RelayCasing', rough=.68, moss=.46, stain=.9, lichen=.34, cracks=.75, flake=.95, rust=.16, relief=.5)
MAT['bronze'] = aged('M_RelayBronze', rough=.5, metal=.5, moss=.12, stain=.75, patina=.78, rust=.1, relief=.4)
MAT['salvage'] = aged('M_RelaySalvage', rough=.9, moss=.1, stain=.7, rust=.12)

# Light. Vertex colour is the web client's light value over 2.4. 'Glow' is set from RelayLandmark.cpp.
g = Graph('M_RelayGlow', shading_model=SM.MSM_UNLIT, used_with_nanite=True)
g.out(MP.MP_EMISSIVE_COLOR, g.code(F3, 'return pow(V, 2.2) * 2.4 * G * (.86 + .14 * sin(P.z * .025 - T * 2.6));', V=g.V, G=g.dial('Glow', 3.5), P=g.P, T=g.T)); MAT['glow'] = g.done()

g = Graph('M_RelayCloth', two_sided=True, shading_model=SM.MSM_TWO_SIDED_FOLIAGE, blend_mode=BM.BLEND_MASKED, opacity_mask_clip_value=.4)
d = g.E('TextureSample', texture=CLOTH, sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_COLOR); c = g.code(F3, 'return D * pow(V, 2.2);', D=(d, 'RGB'), V=g.V)
g.out(MP.MP_BASE_COLOR, c); g.out(MP.MP_SUBSURFACE_COLOR, g.code(F3, 'return C * .6;', C=c)); g.out(MP.MP_OPACITY_MASK, (d, 'A')); g.out(MP.MP_ROUGHNESS, g.k(.92)); g.out(MP.MP_SPECULAR, g.k(.15))
g.out(MP.MP_WORLD_POSITION_OFFSET, g.code(F3, 'float s = T * 4.2 + dot(P, float3(.004, .006, 0)) - A * 8; return N * A * (sin(s) * 7 + sin(s * 1.7 + 1) * 2.5);', T=g.T, P=g.P, N=g.N, A=g.VA)); MAT['cloth'] = g.done()

g = Graph('M_RelayBeam', two_sided=True, shading_model=SM.MSM_UNLIT, blend_mode=BM.BLEND_ADDITIVE)
g.out(MP.MP_EMISSIVE_COLOR, g.code(F3, 'return float3(.1, 1.55, 1.85) * G;', G=g.dial('Glow', 3.5)))
g.out(MP.MP_OPACITY, g.code(F1, '''if (UV.x > 1) return .22 + .1 * sin(T * 2.2);
float core = pow(saturate(abs(dot(normalize(N), C))), 2.4), lift = pow(saturate(1 - UV.y), 1.7) * smoothstep(0, .05, UV.y); return .3 * core * lift * (.86 + .14 * sin(UV.y * 26 - T * 2));''', UV=g.UV, T=g.T, N=g.N, C=g.E('CameraVectorWS'))); MAT['beam'] = g.done()
MAT['vine'] = unreal.load_asset('/Game/Hunt/Reach/Materials/M_ReachPlant'); assert MAT['vine'], 'run reach_import.py first: the creepers use its plant material'
say('materials')

# ------------------------------------------------------------------ meshes
def lin(v): return v / 12.92 if v <= .04045 else ((v + .055) / 1.055) ** 2.4
LIN = [lin(i / 255.) for i in range(256)]  # the mesh builder stores colours as sRGB bytes, the shader reads the bytes
def read(path):
    d = open(path, 'rb').read(); magic, count = struct.unpack_from('<4sI', d); assert magic == b'RCH1', path; o = 8; out = []
    for _ in range(count):
        name, nv, nt = struct.unpack_from('<16sII', d, o); o += 24; part = [name.rstrip(b'\0').decode()]
        for w in (3, 3, 2, 4): a = array.array('f'); a.frombytes(d[o:o + nv * w * 4]); o += nv * w * 4; part.append(a)
        a = array.array('I'); a.frombytes(d[o:o + nt * 12]); o += nt * 12; out.append(part + [a])
    assert o == len(d), path; return out
NANITE = ('SM_RelayRing', 'SM_RelayPlinth')
def mesh(name):
    dm = unreal.DynamicMesh(); keys = []; total = 0; V, V2, C, I = unreal.Vector, unreal.Vector2D, unreal.LinearColor, unreal.IntVector; it = lambda a, w: zip(*[iter(a)] * w)
    for key, p, n, uv, c, t in read(os.path.join(ART, 'mesh', name + '.lod0.reach')):
        b = unreal.GeometryScriptSimpleMeshBuffers(); total += len(t) // 3
        b.set_editor_property('vertices', [V(*x) for x in it(p, 3)]); b.set_editor_property('normals', [V(*x) for x in it(n, 3)]); b.set_editor_property('uv0', [V2(*x) for x in it(uv, 2)])
        b.set_editor_property('vertex_colors', [C(LIN[int(r * 255 + .5)], LIN[int(g_ * 255 + .5)], LIN[int(b_ * 255 + .5)], a) for r, g_, b_, a in it(c, 4)]); b.set_editor_property('triangles', [I(x, z, y) for x, y, z in it(t, 3)])
        unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(dm, b, len(keys)); keys.append(key)
    opt = unreal.GeometryScriptCreateNewStaticMeshAssetOptions(); nan = name in NANITE
    for k, v in dict(enable_collision=False, enable_recompute_normals=False, enable_recompute_tangents=True, enable_nanite=nan).items(): opt.set_editor_property(k, v)
    if nan: ns = opt.get_editor_property('nanite_settings'); ns.set_editor_property('enabled', True); opt.set_editor_property('nanite_settings', ns)
    path = ROOT + '/Meshes/' + name
    if EAL.does_asset_exist(path): EAL.delete_asset(path)
    unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(dm, path, opt)
    sm = unreal.load_asset(path); assert sm, 'mesh was not created: ' + name
    sm.set_editor_property('static_materials', [unreal.StaticMaterial(material_interface=MAT[k], material_slot_name=k) for k in keys]); EAL.save_asset(path, False)
    return total
names = sorted(f.split('.')[0] for f in os.listdir(os.path.join(ART, 'mesh')) if f.endswith('.reach')); assert len(names) == 11, 'assets/relay/mesh is incomplete: run export_relay.ts'
triangles = 0
with unreal.ScopedSlowTask(len(names), 'Importing the relay') as bar:
    for n in names: bar.enter_progress_frame(1, n); triangles += mesh(n)
for p in problems: unreal.log_warning('RELAY PROBLEM ' + p)
unreal.log('RELAY IMPORT COMPLETE: %d meshes, %d triangles, %d problems' % (len(names), triangles, len(problems)))
