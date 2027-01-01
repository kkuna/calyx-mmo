# Imports the Reedbinder into /Game/Hunt/Reedbinder. Run inside the Unreal editor or its Python commandlet, with rendering
# allowed so the shaders compile now. Re-run any time: it overwrites that folder only.
# Reads assets/reedbinder (export_reedbinder.ts, then reedbinder_build.py) and reuses the meadow's M_ReachPlant.
import array, json, os, struct, time
import unreal
HERE = os.path.dirname(os.path.abspath(__file__)); ART = os.path.join(os.path.dirname(HERE), 'assets', 'reedbinder'); ROOT = '/Game/Hunt/Reedbinder'
EAL = unreal.EditorAssetLibrary; MEL = unreal.MaterialEditingLibrary; MP = unreal.MaterialProperty; BM = unreal.BlendMode
tools = unreal.AssetToolsHelpers.get_asset_tools(); T0 = time.time(); problems = []
def say(s): unreal.log('REEDBINDER %s  (%.0fs)' % (s, time.time() - T0))
SHAPE = json.load(open(os.path.join(ART, 'export', 'machine.json')))

def bring(file, name, factory, options=None):
    path = os.path.join(ART, *file.split('/'))
    if not os.path.isfile(path): raise RuntimeError('missing ' + path)
    t = unreal.AssetImportTask()
    for k, v in dict(filename=path, destination_path=ROOT, destination_name=name, automated=True, replace_existing=True, save=False, factory=factory).items(): t.set_editor_property(k, v)
    if options: t.set_editor_property('options', options)
    tools.import_asset_tasks([t]); a = unreal.load_asset(ROOT + '/' + name)
    if not a: raise RuntimeError('import failed: ' + file)
    return a

# ------------------------------------------------------------------ texture: R soft grain, G fine crackle
WEAR = bring('tex/T_ReedbinderWear.png', 'T_ReedbinderWear', unreal.TextureFactory())
WEAR.set_editor_property('srgb', False); WEAR.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_MASKS); WEAR.set_editor_property('lod_group', unreal.TextureGroup.TEXTUREGROUP_WORLD); EAL.save_loaded_asset(WEAR, False)

# ------------------------------------------------------------------ materials
F1, F2, F3 = (getattr(unreal.CustomMaterialOutputType, 'CMOT_FLOAT%d' % i) for i in (1, 2, 3))
class Graph:
    def __init__(s, name, **props):
        s.name = name; s.path = ROOT + '/' + name; s.cache = {}
        if EAL.does_asset_exist(s.path): s.m = unreal.load_asset(s.path); MEL.delete_all_material_expressions(s.m)
        else: s.m = tools.create_asset(name, ROOT, unreal.Material, unreal.MaterialFactoryNew())
        for k, v in props.items(): s.m.set_editor_property(k, v)
    def E(s, cls, **props):
        e = MEL.create_material_expression(s.m, getattr(unreal, 'MaterialExpression' + cls), -400, 0)
        for k, v in props.items(): e.set_editor_property(k, v)
        return e
    def once(s, cls):
        if cls not in s.cache: s.cache[cls] = s.E(cls)
        return s.cache[cls]
    def code(s, out, hlsl, extra=None, **ins):
        """One HLSL expression. Names in ins become variables; names in extra become further outputs."""
        e = s.E('Custom', output_type=out, code=hlsl, description=s.name); pins = []
        for k in ins: c = unreal.CustomInput(); c.set_editor_property('input_name', k); pins.append(c)
        e.set_editor_property('inputs', pins); more = []
        for k, kind in (extra or {}).items(): o = unreal.CustomOutput(); o.set_editor_property('output_name', k); o.set_editor_property('output_type', kind); more.append(o)
        if more: e.set_editor_property('additional_outputs', more)
        for k, v in ins.items():
            if not MEL.connect_material_expressions(v, '', e, k): raise AssertionError((s.name, k))
        return e
    def out(s, prop, src):
        e, o = src if isinstance(src, tuple) else (src, '')
        if not MEL.connect_material_property(e, o, prop): raise AssertionError((s.name, str(prop), o))
    def done(s):
        for e in (MEL.recompile_material(s.m) or []): problems.append('%s: %s' % (s.name, e))
        EAL.save_asset(s.path, False); return s.m
    P = property(lambda s: s.once('WorldPosition')); T = property(lambda s: s.once('Time')); N = property(lambda s: s.once('VertexNormalWS'))
    def uv(s, i): return s.E('TextureCoordinate', coordinate_index=i)
    def k(s, x): return s.E('Constant', r=x)
    def dial(s, name, x): return s.E('ScalarParameter', parameter_name=name, default_value=x)
MAT = {}

# After materials.ts: fired glaze that chips and crackles, metal that rubs bright and blooms green, a tide mark
# where the creek stands. Every surface is a row in a table, and the wear is looked up where the vertex was modelled,
# so it stays put on a moving part. Heights are in the rig's metres; SCALE is MachineScale in Reedbinder.cpp.
TABLE = ', '.join('float4(%.5f, %.5f, %.5f, %.3f)' % (*s['color'], s['metal']) for s in SHAPE['surfaces']) + '};\nstatic const float4 More[%d] = {' % len(SHAPE['surfaces']) + ', '.join('float4(%.3f, %.3f, %.1f, %.3f)' % (s['rough'], s['glow'], s['coat'], s['patina']) for s in SHAPE['surfaces'])
SKIN = '''static const float4 Main[%d] = {%s};
const float SCALE = 145;
int id = clamp(int(B.y + .5), 0, %d); float3 c = Main[id].rgb, own = c; float metal = Main[id].a, rough = More[id].x, glow = More[id].y, coat = More[id].z, patina = More[id].w;
float3 p = float3(A.x - .37 * B.x, A.y - .21 * B.x, B.x), bn = float3(C.x, C.y, sqrt(saturate(1 - dot(C, C)))), w = bn * bn; w *= w; w /= max(w.x + w.y + w.z, 1e-4);
float ao = D.x, edge = D.y, hidden = 1 - ao, height = (P.z - WaterZ) / SCALE;
float2 broad = Tex.Sample(TexSampler, p.zy * .9).rg * w.x + Tex.Sample(TexSampler, p.xz * .9).rg * w.y + Tex.Sample(TexSampler, p.xy * .9).rg * w.z;
float2 fine = Tex.Sample(TexSampler, p.zy * 4.3 + .31).rg * w.x + Tex.Sample(TexSampler, p.xz * 4.3 + .31).rg * w.y + Tex.Sample(TexSampler, p.xy * 4.3 + .31).rg * w.z;
float2 across = float2(p.x * .7 + p.z * .7, p.y);
float scratch = Tex.Sample(TexSampler, across * float2(.8, 9)).g, run = Tex.Sample(TexSampler, across * float2(7, .55)).r * (1 - bn.y);
float grime = smoothstep(.1, .75, hidden + (broad.r - .5) * .55);
// fired glaze: uneven tone, chips that show buff clay, crackle that holds dirt
float chip = edge * smoothstep(.34, .52, fine.r * .65 + broad.r * .35), flake = smoothstep(.69, .72, fine.r * .5 + broad.r * .5), craze = smoothstep(.86, 1, fine.g) * smoothstep(.45, .7, broad.r);
float3 glaze = c * (.8 + .36 * broad.r) * lerp(float3(1, 1, 1), float3(1.05, .98, .86), fine.r);
glaze = lerp(glaze, glaze * float3(.42, .35, .27), craze * .5);
glaze = lerp(glaze, float3(.56, .44, .3) * (.7 + .5 * fine.r), max(chip * .8, flake * .55));
glaze = lerp(glaze, glaze * float3(.5, .4, .3), smoothstep(.52, .86, run) * .75);
glaze = lerp(glaze, glaze * float3(.34, .27, .19), grime * .85);
// metal: oxide in the corners, bright where hands, water and joints have rubbed it
float rub = edge * smoothstep(.22, .5, fine.r * .6 + broad.r * .45);
float3 bare = c * (.72 + .5 * broad.r);
bare = lerp(bare, bare * float3(1, .56, .34) * .8, grime * smoothstep(.35, .7, fine.r) * .8);
bare *= 1 - .45 * grime;
bare = lerp(bare, max(c, float3(.5, .48, .43)), rub * .85 * step(.3, metal));
bare = lerp(bare, bare * 1.35 + .03, smoothstep(.8, 1, scratch) * .35 * metal);
float bloom = (1 - smoothstep(.3, .62, broad.r * .55 + fine.r * .45 + .28 * (1 - patina) - hidden * .2)) * min(1, patina * 1.6);
bare = lerp(bare, lerp(float3(.07, .2, .17), float3(.26, .47, .4), fine.r), bloom);
c = lerp(bare, glaze, coat);
// a tide mark of silt and algae where the creek has stood for years
float wet = 1 - smoothstep(.02, .16 + .16 * broad.r, height), slime = smoothstep(0, .05, height) * (1 - smoothstep(.06, .3 + .2 * run, height)) * (1 - step(2, glow));
c = lerp(c, float3(.1, .105, .045) * (.6 + fine.r), slime * .5 * smoothstep(.3, .62, broad.r + .2 * hidden)); c *= 1 - .42 * wet;
float fibrous = (1 - coat) * step(.8, rough), wear = lerp(rub, 0, coat), dull = max(bloom * (1 - coat), max(chip, grime * .6) * coat); wet *= 1 - .7 * fibrous;
Rough = lerp(lerp(lerp(rough, .3, wear * .8), .86, dull), .16, wet * .75); Metal = max(metal, wear * step(.3, metal)) * (1 - dull); Open = ao;
// relief from screen derivatives, gone before it can shimmer
float h = ((fine.r - .5) * .0008 * (1 - fibrous) - craze * coat * .0008 - max(flake, chip * .6) * coat * .0011 + rub * .0006) * SCALE;
float3 n = normalize(N), sx = ddx(P), sy = ddy(P), r1 = cross(sy, n), r2 = cross(n, sx); float det = dot(sx, r1);
float3 g = sign(det) * (ddx(h) * r1 + ddy(h) * r2) * (1 - smoothstep(500, 1300, distance(P, Cam)));
Nrm = normalize(abs(det) * n - g + n * 1e-7);
float lamp = step(.02, glow); Glow = own * glow * lamp * Light * Pulse * (.82 + .18 * sin(T * 2.1 - p.x * 3.2 - p.y * 1.7));
return saturate(lerp(c, own, lamp) * (.55 + .45 * ao));''' % (len(SHAPE['surfaces']), TABLE, len(SHAPE['surfaces']) - 1)
g = Graph('M_Reedbinder', used_with_skeletal_mesh=True, tangent_space_normal=False)
c = g.code(F3, SKIN, dict(Rough=F1, Metal=F1, Open=F1, Nrm=F3, Glow=F3), A=g.uv(0), B=g.uv(1), C=g.uv(2), D=g.uv(3), P=g.P, N=g.N, Cam=g.E('CameraPositionWS'), T=g.T, WaterZ=g.dial('WaterZ', -95), Pulse=g.dial('Pulse', 1), Light=g.dial('Light', 3.5),
    Tex=g.E('TextureObject', texture=WEAR, sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_MASKS))
for prop, pin in ((MP.MP_BASE_COLOR, 'return'), (MP.MP_ROUGHNESS, 'Rough'), (MP.MP_METALLIC, 'Metal'), (MP.MP_AMBIENT_OCCLUSION, 'Open'), (MP.MP_NORMAL, 'Nrm'), (MP.MP_EMISSIVE_COLOR, 'Glow')): g.out(prop, (c, pin))
g.out(MP.MP_SPECULAR, g.k(.45)); MAT['machine'] = g.done()

# water.ts: several low crests trail each ring's front. Reedbinder.cpp sends where the front is, how wide a crest is,
# how steep, and how strong. The quads are not turned with the machine, so their sides are the world's.
g = Graph('M_ReedbinderRing', used_with_instanced_static_meshes=True, blend_mode=BM.BLEND_TRANSLUCENT, translucency_lighting_mode=unreal.TranslucencyLightingMode.TLM_SURFACE_PER_PIXEL_LIGHTING, tangent_space_normal=False)
c = g.code(F3, '''float r = max(length(UV), 1e-4), q = (r - Front) / max(Width, 1e-4), band = smoothstep(-6.2, -.4, q) * (1 - smoothstep(.1, 1, q)), swell = cos(q * 2.7), slope = -Steep * band * sin(q * 2.7) * 2.7;
Nrm = normalize(float3(-slope * UV / r, 1)); Alpha = saturate(band * Strong * (.12 + .4 * abs(swell)));
return lerp(float3(.012, .06, .065), float3(.16, .3, .28), smoothstep(-.5, 1, swell));''', dict(Nrm=F3, Alpha=F1), UV=g.uv(0), **{k: g.E('PerInstanceCustomData', data_index=i, const_default_value=0.) for i, k in enumerate(('Front', 'Width', 'Steep', 'Strong'))})
g.out(MP.MP_BASE_COLOR, (c, 'return')); g.out(MP.MP_NORMAL, (c, 'Nrm')); g.out(MP.MP_OPACITY, (c, 'Alpha')); g.out(MP.MP_ROUGHNESS, g.k(.1)); g.out(MP.MP_SPECULAR, g.k(.5)); MAT['ring'] = g.done()

g = Graph('M_ReedbinderDrop', used_with_instanced_static_meshes=True)
g.out(MP.MP_BASE_COLOR, g.code(F3, 'return float3(.35, .64, .6);')); g.out(MP.MP_ROUGHNESS, g.k(.08)); g.out(MP.MP_SPECULAR, g.k(.6)); MAT['drop'] = g.done()
MAT['plant'] = unreal.load_asset('/Game/Hunt/Reach/Materials/M_ReachPlant'); assert MAT['plant'], 'run reach_import.py first: the reed beds use its plant material'
say('materials')

# ------------------------------------------------------------------ still pieces
def lin(v): return v / 12.92 if v <= .04045 else ((v + .055) / 1.055) ** 2.4
LIN = [lin(i / 255.) for i in range(256)]  # the mesh builder stores colours as sRGB bytes, the shader reads the bytes
def piece(name):
    d = open(os.path.join(ART, 'mesh', name + '.lod0.reach'), 'rb').read(); magic, count = struct.unpack_from('<4sI', d); assert magic == b'RCH1' and count == 1, name
    key, nv, nt = struct.unpack_from('<16sII', d, 8); key = key.rstrip(b'\0').decode(); o = 32; parts = []
    for w in (3, 3, 2, 4): a = array.array('f'); a.frombytes(d[o:o + nv * w * 4]); o += nv * w * 4; parts.append(a)
    t = array.array('I'); t.frombytes(d[o:o + nt * 12]); assert o + nt * 12 == len(d), name; p, n, uv, c = parts; it = lambda a, w: zip(*[iter(a)] * w)
    V, V2, C, I = unreal.Vector, unreal.Vector2D, unreal.LinearColor, unreal.IntVector; b = unreal.GeometryScriptSimpleMeshBuffers(); dm = unreal.DynamicMesh()
    b.set_editor_property('vertices', [V(*x) for x in it(p, 3)]); b.set_editor_property('normals', [V(*x) for x in it(n, 3)]); b.set_editor_property('uv0', [V2(*x) for x in it(uv, 2)])
    b.set_editor_property('vertex_colors', [C(LIN[int(r * 255 + .5)], LIN[int(g_ * 255 + .5)], LIN[int(b_ * 255 + .5)], a) for r, g_, b_, a in it(c, 4)]); b.set_editor_property('triangles', [I(x, z, y) for x, y, z in it(t, 3)])
    unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(dm, b, 0); opt = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
    for k, v in dict(enable_collision=False, enable_recompute_normals=False, enable_recompute_tangents=True, enable_nanite=False).items(): opt.set_editor_property(k, v)
    path = ROOT + '/' + name
    if EAL.does_asset_exist(path): EAL.delete_asset(path)
    unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(dm, path, opt); sm = unreal.load_asset(path); assert sm, 'mesh was not created: ' + name
    sm.set_editor_property('static_materials', [unreal.StaticMaterial(material_interface=MAT[key], material_slot_name=key)]); EAL.save_asset(path, False)
for name in ('SM_ReedbinderRing', 'SM_ReedbinderDrop', 'SM_ReedbinderBedA', 'SM_ReedbinderBedB'): piece(name)
say('reeds and water')

# ------------------------------------------------------------------ the machine
ui = unreal.FbxImportUI(); known = ROOT + '/SKM_Reedbinder_Skeleton'
for k, v in dict(automated_import_should_detect_type=False, mesh_type_to_import=unreal.FBXImportType.FBXIT_SKELETAL_MESH, import_as_skeletal=True, import_mesh=True, create_physics_asset=False, import_animations=False, import_materials=False, import_textures=False).items(): ui.set_editor_property(k, v)
if EAL.does_asset_exist(known): ui.set_editor_property('skeleton', unreal.load_asset(known))
o = ui.get_editor_property('skeletal_mesh_import_data')
for k, v in dict(convert_scene=True, force_front_x_axis=False, convert_scene_unit=False, import_uniform_scale=1.0, use_t0_as_ref_pose=False, update_skeleton_reference_pose=True, import_morph_targets=False, import_mesh_lo_ds=False,
    normal_import_method=unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS, normal_generation_method=unreal.FBXNormalGenerationMethod.MIKK_T_SPACE).items():
    try: o.set_editor_property(k, v)
    except Exception as e: unreal.log_warning('REEDBINDER option %s: %s' % (k, e))
body = bring('import/SKM_Reedbinder.fbx', 'SKM_Reedbinder', unreal.FbxFactory(), ui)  # naming the factory keeps the importer whose axes this was checked against
mats = list(body.get_editor_property('materials')); assert len(mats) == 1, 'expected one material slot, found %d' % len(mats)
mats[0].set_editor_property('material_interface', MAT['machine']); body.set_editor_property('materials', mats)
# The vertices carry positions and table rows in their UVs, which half precision would round to a millimetre or two.
api = unreal.SkeletalMeshEditorSubsystem; s = api.get_lod_build_settings(body, 0)
try: s.set_editor_property('use_full_precision_u_vs', True); api.set_lod_build_settings(body, 0, s)
except Exception as e: problems.append('UVs stay at half precision: %s' % e)
EAL.save_loaded_asset(body, False); EAL.save_loaded_asset(body.get_editor_property('skeleton'), False)

# What Reedbinder.cpp relies on: every bone by name, straight under the root, resting at its part's own joint.
look = unreal.SkeletalMeshComponent(); look.set_skeletal_mesh_asset(body); far = 0.; root = look.get_bone_name(0); base = look.get_ref_pose_transform(0)
for i, f in enumerate(SHAPE['rest']):
    name = 'rb%02d' % i; j = look.get_bone_index(name)
    if j < 0 or look.get_parent_bone(name) != root: raise RuntimeError('SKM_Reedbinder: %s is missing or is not under the root' % name)
    at = unreal.MathLibrary.compose_transforms(look.get_ref_pose_transform(j), base).translation; far = max(far, (at - unreal.Vector(f[9] * 100, -f[11] * 100, f[10] * 100)).length())
b = body.get_bounds(); lo, hi = b.origin - b.box_extent, b.origin + b.box_extent; spread = 0.
d = open(os.path.join(ART, 'export', 'machine.bin'), 'rb').read(SHAPE['vertices'] * 12); p = array.array('f'); p.frombytes(d); x, y, z = p[0::3], p[1::3], p[2::3]
for got, want in zip((lo.x, lo.y, lo.z, hi.x, hi.y, hi.z), (min(x), -max(z), min(y), max(x), -min(z), max(y))): spread = max(spread, abs(got - want * 100))
unreal.log('REEDBINDER mesh: %d bones, joints off by %.4f cm, bounds off by %.2f cm, %s to %s' % (look.get_num_bones(), far, spread, lo, hi))
if far > .05: raise RuntimeError('SKM_Reedbinder: the joints are not where they were modelled. See the line above.')
if spread > 5: raise RuntimeError('SKM_Reedbinder: wrong size or turned the wrong way. See the line above.')
for p in problems: unreal.log_warning('REEDBINDER PROBLEM ' + p)
unreal.log('REEDBINDER IMPORT COMPLETE: 1 machine, 4 pieces, 3 materials, %d problems' % len(problems))
