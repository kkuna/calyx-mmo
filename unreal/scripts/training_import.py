# Imports the training automaton into /Game/Hunt/Training. Run inside the Unreal editor or its Python commandlet,
# with rendering allowed so the shaders compile now. Re-run any time: it overwrites that folder only. No map is touched.
# Reads assets/training (made by export_training.ts). Needs nothing else to have run.
import array, json, os, time
import unreal
HERE = os.path.dirname(os.path.abspath(__file__)); ART = os.path.join(os.path.dirname(HERE), 'assets', 'training'); ROOT = '/Game/Hunt/Training'
EAL = unreal.EditorAssetLibrary; MEL = unreal.MaterialEditingLibrary; MP = unreal.MaterialProperty; ST = unreal.MaterialSamplerType
tools = unreal.AssetToolsHelpers.get_asset_tools(); T0 = time.time(); problems = []
def say(s): unreal.log('TRAINING %s  (%.0fs)' % (s, time.time() - T0))
MAN = json.load(open(os.path.join(ART, 'training.json'))); BLOB = open(os.path.join(ART, 'training.bin'), 'rb').read()

# ------------------------------------------------------------------ the wear field: R broad, G crackle, BA the slope of R
task = unreal.AssetImportTask()
for k, v in dict(filename=os.path.join(ART, 'T_TrainingWear.png'), destination_path=ROOT + '/Textures', destination_name='T_TrainingWear', automated=True, replace_existing=True, save=False, factory=unreal.TextureFactory()).items(): task.set_editor_property(k, v)
tools.import_asset_tasks([task]); WEAR = unreal.load_asset(ROOT + '/Textures/T_TrainingWear'); assert WEAR, 'the wear texture did not import'
WEAR.set_editor_property('srgb', False); WEAR.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_VECTOR_DISPLACEMENTMAP); EAL.save_asset(ROOT + '/Textures/T_TrainingWear', False)

# ------------------------------------------------------------------ materials
F1, F3 = unreal.CustomMaterialOutputType.CMOT_FLOAT1, unreal.CustomMaterialOutputType.CMOT_FLOAT3
class Graph:
    def __init__(s, name, **props):
        s.name = name; s.path = ROOT + '/Materials/' + name
        if EAL.does_asset_exist(s.path): s.m = unreal.load_asset(s.path); MEL.delete_all_material_expressions(s.m)
        else: s.m = tools.create_asset(name, ROOT + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
        for k, v in props.items(): s.m.set_editor_property(k, v)
    def E(s, cls, **props):
        e = MEL.create_material_expression(s.m, getattr(unreal, 'MaterialExpression' + cls), -400, 0)
        for k, v in props.items(): e.set_editor_property(k, v)
        return e
    def wire(s, a, pin, e, k):
        if not MEL.connect_material_expressions(a, pin, e, k): raise AssertionError((s.name, k, pin, [str(x) for x in MEL.get_material_expression_input_names(e)], [str(x) for x in MEL.get_material_expression_output_names(a)]))
    def code(s, out, hlsl, extra=None, **ins):
        """One HLSL expression. Names in ins become variables; names in extra become further outputs."""
        e = s.E('Custom', output_type=out, code=hlsl, description=s.name); pins = []; more = []
        for k in ins: c = unreal.CustomInput(); c.set_editor_property('input_name', k); pins.append(c)
        e.set_editor_property('inputs', pins)
        for k, kind in (extra or {}).items(): o = unreal.CustomOutput(); o.set_editor_property('output_name', k); o.set_editor_property('output_type', kind); more.append(o)
        if more: e.set_editor_property('additional_outputs', more)
        for k, src in ins.items(): a, pin = src if isinstance(src, tuple) else (src, ''); s.wire(a, pin, e, k)
        return e
    def turn(s, src, a, b): e = s.E('Transform', transform_source_type=a, transform_type=b); s.wire(src, '', e, ''); return e
    def uv(s, i): return s.E('TextureCoordinate', coordinate_index=i)
    def sent(s, name, i, default=0.0): return s.E('ScalarParameter', parameter_name=name, default_value=default, use_custom_primitive_data=True, primitive_data_index=i)  # from UTrainingVisualComponent::Apply
    def dial(s, name, default): return s.E('ScalarParameter', parameter_name=name, default_value=default)
    def out(s, prop, src):
        e, o = src if isinstance(src, tuple) else (src, '')
        if not MEL.connect_material_property(e, o, prop): raise AssertionError((s.name, str(prop), o))
    def done(s):
        for e in (MEL.recompile_material(s.m) or []): problems.append('%s: %s' % (s.name, e))
        EAL.save_asset(s.path, False); return s.m
LOCAL, WORLD = unreal.MaterialVectorCoordTransformSource, unreal.MaterialVectorCoordTransform

# materials.ts AGE_COLOR with the changes paint.ts makes to it: no creek, straw rope, lamp and cell driven apart.
# Frost and scorching are left out, because nothing in this game leaves them. p and bn are in the browser's axes, metres.
BODY = r'''
struct FWear {
  Texture2D Map; SamplerState Smp;
  float4 Get(float3 p, float3 w, float Mip, out float3 g) {
    Mip = max(Mip, 0); float4 x = Map.SampleLevel(Smp, p.zy, Mip), y = Map.SampleLevel(Smp, p.xz, Mip), z = Map.SampleLevel(Smp, p.xy, Mip);
    g = float3(0, x.a - .5, x.b - .5) * w.x + float3(y.b - .5, 0, y.a - .5) * w.y + float3(z.b - .5, z.a - .5, 0) * w.z;
    return x * w.x + y * w.y + z * w.z; }
  // Fibres wind around each coil. The boss spirals about the chest, the keg about its post. x: shade, y: height in metres.
  float2 Straw(float3 p, float Mip) {
    float2 q = p.xy - float2(0, 1.16); bool front = p.z > .1;
    float along = front ? atan2(q.y, q.x) : atan2(p.x, p.z), reach = front ? length(q) : .3;
    float lay = front ? reach / .0481 + along * .159 : p.y / .0525, wind = along * reach * 52 + lay * 2.6;
    float fibre = Map.SampleLevel(Smp, float2(wind * .9, lay * .07 + along * .05), max(Mip + 5.5, 0)).r * .6 + Map.SampleLevel(Smp, float2(wind * 2.7, lay * .19), max(Mip + 7.1, 0)).r * .4;
    float strand = abs(frac(wind * .42) - .5) * 2;
    return float2((.5 + .95 * fibre) * lerp(.72, 1.06, smoothstep(0, .3, strand)), (fibre - .5) * .0011 + smoothstep(0, .4, strand) * .0008); }
};
FWear Wear; Wear.Map = Tex; Wear.Smp = TexSampler;
float3 p = float3(-L.y, L.z, L.x) * .01, bn = normalize(float3(-N.y, N.z, N.x)), own = p + Seed * float3(1.7, .9, 2.3), g0, g1;
float away = distance(P, Cam) * .01, Mip = log2(max(away, .4) * 256. / 1100.) + .3;
float3 w = bn * bn; w *= w; w /= w.x + w.y + w.z;
float2 broad = Wear.Get(own * .9, w, Mip - .15, g0).rg, fine = Wear.Get(own * 4.3 + .31, w, Mip + 2.1, g1).rg;
float2 across = float2((own.x + own.z) * .7, own.y);
float scratch = Tex.SampleLevel(TexSampler, across * float2(.8, 9), max(Mip + 3.2, 0)).g, track = Tex.SampleLevel(TexSampler, across * float2(7, .55), max(Mip + 2.8, 0)).r * (1 - abs(bn.y));
float metal = S0.x, rough = S0.y, glow = S1.x, edge = S1.y, coat = S2.x, patina = S2.y, hidden = 1 - AO;
float3 raw = pow(V, 2.2), c = raw;
float grime = smoothstep(.1, .75, hidden + (broad.r - .5) * .55);
// Fired glaze: uneven tone, chips that show buff clay, crackle that holds dirt.
float chip = edge * smoothstep(.34, .52, fine.r * .65 + broad.r * .35), flake = smoothstep(.69, .72, fine.r * .5 + broad.r * .5), craze = smoothstep(.86, 1, fine.g) * smoothstep(.45, .7, broad.r);
float3 glaze = c * (.8 + .36 * broad.r) * lerp(float3(1, 1, 1), float3(1.05, .98, .86), fine.r);
glaze = lerp(glaze, glaze * float3(.42, .35, .27), craze * .5);
glaze = lerp(glaze, float3(.56, .44, .3) * (.7 + .5 * fine.r), max(chip * .8, flake * .55));
glaze = lerp(glaze, glaze * float3(.5, .4, .3), smoothstep(.52, .86, track) * .75);
glaze = lerp(glaze, glaze * float3(.34, .27, .19), grime * .85);
// Metal: oxide in the corners, bright where hands and joints have rubbed it.
float rub = edge * smoothstep(.22, .5, fine.r * .6 + broad.r * .45);
float3 bare = c * (.72 + .5 * broad.r);
bare = lerp(bare, bare * float3(1, .56, .34) * .8, grime * smoothstep(.35, .7, fine.r) * .8);
bare *= 1 - .45 * grime;
bare = lerp(bare, max(c, float3(.5, .48, .43)), rub * .85 * step(.3, metal));
bare = lerp(bare, bare * 1.35 + .03, smoothstep(.8, 1, scratch) * .35 * metal);
float bloom = (1 - smoothstep(.3, .62, broad.r * .55 + fine.r * .45 + .28 * (1 - patina) - hidden * .2)) * min(1, patina * 1.6);
bare = lerp(bare, lerp(float3(.07, .2, .17), float3(.26, .47, .4), fine.r), bloom);
c = lerp(bare, glaze, coat);
float gwear = rub * (1 - coat), dull = max(bloom * (1 - coat), max(chip, grime * .6) * coat), fibrous = (1 - coat) * step(.8, rough);
float near = 1 - smoothstep(3.5, 9, away);
float3 n = bn - g1 * .44 * (1 - fibrous) * near;
if (rough > .97) {
  float3 r = p + float3(0, .74, 0), t1 = normalize(cross(bn, abs(bn.y) < .9 ? float3(0, 1, 0) : float3(1, 0, 0))), t2 = cross(bn, t1); float2 s = Wear.Straw(r, Mip);
  c *= s.x; n -= (t1 * (Wear.Straw(r + t1 * .0015, Mip).y - s.y) + t2 * (Wear.Straw(r + t2 * .0015, Mip).y - s.y)) / .0015 * near; }
n = normalize(n); Nrm = float3(n.z, -n.x, n.y);
Rough = lerp(lerp(rough, .3, gwear * .8), .86, dull); Metal = max(metal, gwear) * (1 - dull);
// Warm lights are the crown lamp and turn red with the charge. Cold ones are the cell that feeds the windlass.
float warm = step(raw.b, raw.r), breath = .82 + .18 * sin(T * 2.1 - p.x * 3.2 - p.y * 1.7), lit = step(.02, glow);
Emit = lerp(raw, float3(1, .1, .02), warm * Anger * .8) * glow * 4 * lerp(Cell, Lamp, warm) * breath * Glow;
Emit += float3(1, .82, .55) * Flash * (.1 + .5 * pow(1 - saturate(dot(normalize(NW), Eye)), 2)) * 1.6;
return saturate(lerp(c * (.5 + .5 * AO), raw, lit));
'''
g = Graph('M_Training', tangent_space_normal=False, used_with_nanite=True); nw = g.E('VertexNormalWS'); dye = g.E('VertexColor')
c = g.code(F3, BODY, dict(Rough=F1, Metal=F1, Nrm=F3, Emit=F3), L=g.E('LocalPosition'), N=g.turn(nw, LOCAL.TRANSFORMSOURCE_WORLD, WORLD.TRANSFORM_LOCAL), NW=nw, P=g.E('WorldPosition'), Cam=g.E('CameraPositionWS'), Eye=g.E('CameraVectorWS'), V=dye, AO=(dye, 'A'), S0=g.uv(0), S1=g.uv(1), S2=g.uv(2),
    T=g.E('Time'), Lamp=g.sent('Lamp', 0, 1.0), Cell=g.sent('Cell', 1, .5), Anger=g.sent('Anger', 2), Flash=g.sent('Flash', 3), Seed=g.sent('Seed', 4), Glow=g.dial('Glow', 1.0), Tex=g.E('TextureObject', texture=WEAR, sampler_type=ST.SAMPLERTYPE_LINEAR_COLOR))
g.out(MP.MP_BASE_COLOR, (c, 'return')); g.out(MP.MP_ROUGHNESS, (c, 'Rough')); g.out(MP.MP_METALLIC, (c, 'Metal')); g.out(MP.MP_EMISSIVE_COLOR, (c, 'Emit')); g.out(MP.MP_AMBIENT_OCCLUSION, (dye, 'A'))
bump = g.E('Transform', transform_source_type=LOCAL.TRANSFORMSOURCE_LOCAL, transform_type=WORLD.TRANSFORM_WORLD); g.wire(c, 'Nrm', bump, ''); g.out(MP.MP_NORMAL, bump); BODY_MAT = g.done()

# fields.ts Ground: the warning that fills towards its rim and the wave that runs out when the stones land.
# S is distance from the post over the strike radius, and the turn. The raised edge still reads through knee-high grass.
CREST = '''float r = S.x, q = S.y * 6.2831853;
float warn = smoothstep(.962, .99, r) * (1 - smoothstep(.995, 1.022, r)) + .3 * (1 - smoothstep(0, .1, abs(r - Fill))) * step(r, .95);
float wave = smoothstep(Front - .16, Front, r) * (1 - smoothstep(Front, Front + .045, r)) * (1 - Front * .45);
'''
LIFT = CREST + '''float2 at = float2(cos(q), sin(q)) * r * 370 / 780 + .5;
return float3(0, 0, Heights.SampleLevel(HeightsSampler, (at * 47 + .5) / 48, 0).r + 3.5 + warn * 30 * Level + wave * 50 * Shock);'''
FIRE = CREST + '''struct FNoise {
  float Hash(float2 p) { return frac(sin(dot(p, float2(41.3, 289.1))) * 43758.5453); }
  float At(float2 p) { float2 i = floor(p), f = frac(p); f = f * f * (3 - 2 * f); return lerp(lerp(Hash(i), Hash(i + float2(1, 0)), f.x), lerp(Hash(i + float2(0, 1)), Hash(i + 1), f.x), f.y); } } Noise;
float now = fmod(T, 600), m = r * 3.7; float2 spot = float2(cos(q), sin(q)) * m;
float soil = Noise.At(spot * 2.1) * .6 + Noise.At(spot * 6.7) * .4;
// Embers creep outward along furrows. Barbs taper to a point at the rim, so the way out reads without relying on red.
float notch = abs(frac(S.y * 30) - .5) * 2, tongue = Noise.At(float2(q * 58, now * 3.4)) * .6 + Noise.At(float2(q * 131, now * 6)) * .4;
float rim = smoothstep(.962, .975, r) * (1 - smoothstep(1, 1.02, r)) * (.22 + .9 * smoothstep(warn * .72, warn * .72 + .3, tongue)) * (1.15 - .7 * warn) + .5 * (1 - smoothstep(.003, .009, abs(r - .968)));
float barb = (r - .865) / .11, teeth = smoothstep(0, .1, (1 - barb) * .62 - notch) * step(0, barb) * step(barb, 1) * (.35 + .65 * soil);
float fill = 1 - smoothstep(Fill - .03, Fill + .02, r), lip = (1 - smoothstep(0, .075, abs(r - Fill))) * step(r, 1), furrow = smoothstep(.55, .9, Noise.At(float2(q * 11, m * .8 - now * 2.2)));
float a = (rim * (.8 + .2 * sin(now * lerp(12, 38, Fill))) + teeth * .55 + fill * (.07 + .42 * furrow * soil) * smoothstep(.1, .3, r) + lip * (.12 + .55 * soil * soil)) * Level;
float3 c = float3(.7425, .0935, .01925); c = lerp(c, c * float3(1.25, 3.4, 2), rim * (1 - smoothstep(0, .5, warn)) * .6) * (.85 + .45 * Fill);
float trail = smoothstep(Front - .34, Front, r) * step(r, Front + .05), torn = Noise.At(float2(q * 46, r * 5)) * .6 + Noise.At(float2(q * 17, r * 9 + 4)) * .4;
float b = (wave * wave * (.25 + .9 * smoothstep(.3, .8, torn)) + trail * .3 * smoothstep(.42, .85, torn)) * (1 - smoothstep(.5, 1, Front)) * Shock;
Cover = saturate(min(1, a) * .8 + min(1, b) * .16);
return (c * a + float3(1.1, .5, .2) * b) * Glow;'''
g = Graph('M_TrainingRing', two_sided=True, shading_model=unreal.MaterialShadingModel.MSM_UNLIT, blend_mode=unreal.BlendMode.BLEND_ALPHA_COMPOSITE)
sent = dict(S=g.uv(0), Fill=g.sent('Fill', 0), Level=g.sent('Level', 1), Front=g.sent('Front', 2), Shock=g.sent('Shock', 3))
c = g.code(F3, FIRE, dict(Cover=F1), T=g.E('Time'), Glow=g.dial('Glow', 2.4), **sent); g.out(MP.MP_EMISSIVE_COLOR, (c, 'return')); g.out(MP.MP_OPACITY, (c, 'Cover'))
g.out(MP.MP_WORLD_POSITION_OFFSET, g.code(F3, LIFT, Heights=g.E('TextureObjectParameter', parameter_name='Heights', texture=WEAR, sampler_type=ST.SAMPLERTYPE_LINEAR_COLOR), **sent)); RING_MAT = g.done(); say('materials')

# ------------------------------------------------------------------ meshes
def lin(v): return v / 12.92 if v <= .04045 else ((v + .055) / 1.055) ** 2.4
LIN = [lin(i / 255.) for i in range(256)]  # the mesh builder stores colours as sRGB bytes, the shader reads the bytes
def mesh(name, info):
    V, V2, C, I = unreal.Vector, unreal.Vector2D, unreal.LinearColor, unreal.IntVector; n, o = info['vertices'], info['offset']
    a = array.array('f'); a.frombytes(BLOB[o:o + n * 64]); t = array.array('I'); t.frombytes(BLOB[o + n * 64:o + n * 64 + info['triangles'] * 12]); rows = [a[i:i + 16] for i in range(0, n * 16, 16)]; b = unreal.GeometryScriptSimpleMeshBuffers()
    b.set_editor_property('vertices', [V(*r[0:3]) for r in rows]); b.set_editor_property('normals', [V(*r[3:6]) for r in rows])
    b.set_editor_property('vertex_colors', [C(*(LIN[int(x * 255 + .5)] for x in r[6:9]), r[9]) for r in rows])
    for i in range(3): b.set_editor_property('uv%d' % i, [V2(*r[10 + i * 2:12 + i * 2]) for r in rows])
    b.set_editor_property('triangles', [I(*x) for x in zip(*[iter(t)] * 3)])
    dm = unreal.DynamicMesh(); unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(dm, b, 0)
    opt = unreal.GeometryScriptCreateNewStaticMeshAssetOptions(); nan = info['triangles'] > 300 and name != 'Ring'  # the ring is see-through and bends in its shader
    for k, v in dict(enable_collision=False, enable_recompute_normals=False, enable_recompute_tangents=True, enable_nanite=nan).items(): opt.set_editor_property(k, v)
    if nan: ns = opt.get_editor_property('nanite_settings'); ns.set_editor_property('enabled', True); opt.set_editor_property('nanite_settings', ns)
    path = ROOT + '/Meshes/SM_Training' + name
    if EAL.does_asset_exist(path): EAL.delete_asset(path)
    unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(dm, path, opt)
    sm = unreal.load_asset(path); assert sm, 'mesh was not created: ' + name
    sm.set_editor_property('static_materials', [unreal.StaticMaterial(material_interface=RING_MAT if name == 'Ring' else BODY_MAT, material_slot_name='Ring' if name == 'Ring' else 'Body')]); EAL.save_asset(path, False)
    box = sm.get_bounding_box(); got = (box.min.x, box.min.y, box.min.z, box.max.x, box.max.y, box.max.z)
    if any(abs(x - y) > .5 for x, y in zip(got, info['min'] + info['max'])): problems.append('%s: bounds %s, not %s' % (name, got, info['min'] + info['max']))
    return info['triangles']
total = sum(mesh(k, v) for k, v in MAN['parts'].items())
for p in problems: unreal.log_warning('TRAINING PROBLEM ' + p)
unreal.log('TRAINING IMPORT COMPLETE: %d meshes, %d triangles, %d problems' % (len(MAN['parts']), total, len(problems)))
