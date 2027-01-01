# Imports the Alpha Bellow-Bull into /Game/Hunt/Bull. Run inside the Unreal editor or its Python commandlet, with rendering allowed so
# the shaders compile now. Re-run any time: it overwrites that folder only.
# Reads assets/bull (export_bull.ts, then bull_build.py) and the wear map the Reedbinder already ships with.
# Follows fanear_import.py.
import array, json, os, time
import unreal
HERE = os.path.dirname(os.path.abspath(__file__)); ART = os.path.join(os.path.dirname(HERE), 'assets', 'bull'); ROOT = '/Game/Hunt/Bull'
WEAR_PNG = os.path.join(os.path.dirname(HERE), 'assets', 'reedbinder', 'tex', 'T_ReedbinderWear.png')
EAL = unreal.EditorAssetLibrary; MEL = unreal.MaterialEditingLibrary; MP = unreal.MaterialProperty; BM = unreal.BlendMode
tools = unreal.AssetToolsHelpers.get_asset_tools(); T0 = time.time(); problems = []
def say(s): unreal.log('BULL %s  (%.0fs)' % (s, time.time() - T0))
SHAPE = json.load(open(os.path.join(ART, 'export', 'bull.json'))); REST = SHAPE['rest']

def bring(path, name, factory, options=None):
    if not os.path.isfile(path): raise RuntimeError('missing ' + path)
    t = unreal.AssetImportTask()
    for k, v in dict(filename=path, destination_path=ROOT, destination_name=name, automated=True, replace_existing=True, save=False, factory=factory).items(): t.set_editor_property(k, v)
    if options: t.set_editor_property('options', options)
    tools.import_asset_tasks([t]); a = unreal.load_asset(ROOT + '/' + name)
    if not a: raise RuntimeError('import failed: ' + path)
    return a

# ------------------------------------------------------------------ texture: R soft grain, G fine crackle. Its own copy, so no machine breaks another
WEAR = bring(WEAR_PNG, 'T_BullWear', unreal.TextureFactory())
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
    def uv(s, i): return s.E('TextureCoordinate', coordinate_index=i)
    def k(s, x): return s.E('Constant', r=x)
    def dial(s, name, x): return s.E('ScalarParameter', parameter_name=name, default_value=x)
MAT = {}

# Every surface is a row in a table, and wear is looked up where the vertex was modelled, so it stays put on a moving part.
# Firebrick and enamel chip, iron rusts in its corners, copper goes green where nobody touches it, hooves carry soil.
# Kind: 0 plain, 1 hide, 2 eye, 3 valve lamp, 4 fire, 5 metal that heats. Hot: how soon it starts to glow.
S = SHAPE['surfaces']; ids = [s['name'] for s in S]; KIND = {'EYE': 2, 'VALVE_LAMP': 3, 'FIRE': 4, **{k: 1 for k in SHAPE['hides']}, **{k: 5 for k in SHAPE['heats']}}
TABLE = ', '.join('float4(%.5f, %.5f, %.5f, %.3f)' % (*s['color'], s['metal']) for s in S) + '};\nstatic const float4 More[%d] = {' % len(S) + ', '.join('float4(%.3f, %.1f, %.3f, %.3f)' % (s['rough'], KIND.get(s['name'], 0), SHAPE['heats'].get(s['name'], s['coat']), s['patina']) for s in S)
SKIN = """static const float4 Main[%d] = {%s};
const float SCALE = 100;
int id = clamp(int(B.y + .5), 0, %d), kind = int(More[id].y + .5); float3 c = Main[id].rgb, own = c; float metal = Main[id].a, rough = More[id].x, hide = kind == 1, hot = kind == 5 ? More[id].z : 0, coat = kind == 5 ? 0 : More[id].z, patina = More[id].w;
float3 p = float3(A.x - .37 * B.x, A.y - .21 * B.x, B.x), bn = float3(C.x, C.y, sqrt(saturate(1 - dot(C, C)))), w = bn * bn; w *= w; w /= max(w.x + w.y + w.z, 1e-4);
float ao = D.x, edge = D.y, hidden = 1 - ao;
float2 broad = Tex.Sample(TexSampler, p.zy * .7).rg * w.x + Tex.Sample(TexSampler, p.xz * .7).rg * w.y + Tex.Sample(TexSampler, p.xy * .7).rg * w.z;
float2 fine = Tex.Sample(TexSampler, p.zy * 3.7 + .31).rg * w.x + Tex.Sample(TexSampler, p.xz * 3.7 + .31).rg * w.y + Tex.Sample(TexSampler, p.xy * 3.7 + .31).rg * w.z;
float2 across = float2(p.x * .7 + p.z * .7, p.y);
float scratch = Tex.Sample(TexSampler, across * float2(.7, 8)).g, run = Tex.Sample(TexSampler, across * float2(5.5, .45)).r * (1 - bn.y);
float grime = smoothstep(.1, .75, hidden + (broad.r - .5) * .55);
// firebrick and enamel: uneven tone, chips down to dark iron, crackle that holds soot, rain marks
float chip = edge * smoothstep(.34, .54, fine.r * .65 + broad.r * .35), flake = smoothstep(.68, .715, fine.r * .5 + broad.r * .5), craze = smoothstep(.86, 1, fine.g) * smoothstep(.45, .7, broad.r);
float3 glaze = c * (.76 + .4 * broad.r) * lerp(float3(1, 1, 1), float3(1.04, .97, .88), fine.r);
glaze = lerp(glaze, glaze * float3(.42, .36, .3), craze * .5);
glaze = lerp(glaze, float3(.19, .155, .12) * (.7 + .6 * fine.r), max(chip * .85, flake * .65));
glaze = lerp(glaze, glaze * float3(.46, .36, .28), smoothstep(.52, .86, run) * .7);
glaze = lerp(glaze, glaze * float3(.32, .26, .2), grime * .85);
// metal: oxide in the corners, bright where it is handled and where joints rub
float rub = edge * smoothstep(.2, .5, fine.r * .6 + broad.r * .45);
float3 bare = c * (.68 + .55 * broad.r);
bare = lerp(bare, float3(.16, .065, .025) * (.6 + .8 * fine.r), grime * smoothstep(.35, .7, fine.r) * .75);
bare *= 1 - .45 * grime;
bare = lerp(bare, max(c, float3(.5, .47, .42)), rub * .85 * step(.3, metal));
bare = lerp(bare, bare * 1.35 + .03, smoothstep(.8, 1, scratch) * .35 * metal);
float bloom = smoothstep(.42, .72, broad.r * .5 + fine.r * .35 + hidden * .35) * min(1, patina * 1.25) * (1 - saturate(Heat * 1.4) * (hot > 0) * .7);
bare = lerp(bare, lerp(float3(.05, .16, .13), float3(.19, .36, .3), fine.r), bloom);
c = lerp(bare, glaze, coat);
// hide: oiled, dark in the folds, scuffed pale on every ridge
float3 skin = own * (.6 + .65 * broad.r) * (.85 + .3 * fine.r);
skin = lerp(skin, skin * .38, grime * .8); skin = lerp(skin, float3(.36, .23, .13), rub * .6);
c = lerp(c, skin, hide);
// soil on whatever works near the ground
float soil = (1 - smoothstep(.03, .24 + .36 * broad.r, p.y)) * smoothstep(.25, .6, broad.r + .35 * hidden + .2 * fine.r);
c = lerp(c, float3(.13, .085, .05) * (.7 + .6 * fine.r), soil * .8);
float wear = rub * (1 - coat) * (1 - hide), dull = max(max(bloom * (1 - coat), max(chip, grime * .6) * max(coat, hide * .7)), soil);
Rough = lerp(lerp(rough, .3, wear * .8), .86, dull); Metal = max(metal, wear * step(.3, metal)) * (1 - dull); Open = ao;
// relief from screen derivatives, gone before it can shimmer
float h = ((fine.r - .5) * lerp(.0011, .0022, hide) - craze * coat * .0009 - max(flake, chip * .6) * coat * .0014 + rub * .0006) * SCALE;
float3 n = normalize(N), sx = ddx(P), sy = ddy(P), r1 = cross(sy, n), r2 = cross(n, sx); float det = dot(sx, r1);
float3 g = sign(det) * (ddx(h) * r1 + ddy(h) * r2) * (1 - smoothstep(600, 1500, distance(P, Cam)));
Nrm = normalize(abs(det) * n - g + n * 1e-7);
// heat: the grooves of the throat go first, then the crests, never evenly
float warm = hot > 0 ? saturate(Heat * 1.5 - (1 - hot) * .95) : 0; warm = pow(warm, 1.5) * clamp(2.6 - 2.1 * ao, .25, 2) * (.65 + .6 * fine.r);
Glow = lerp(float3(1, .05, .004), float3(1, .17, .015), saturate(warm)) * warm * 2.2;
// lights: the eyes run from teal to amber with its temper, each valve shows whether it still holds, embers under the belly
float on = kind == 2 ? Eye : kind == 3 ? saturate(p.z > 0 ? LampLeft : LampRight) : kind == 4 ? Embers : 0, lamp = kind >= 2 && kind <= 4;
Glow += kind == 2 ? lerp(own, float3(1, .3, .04), Warning) * 2.4 * Eye : 0;
Glow += kind == 3 ? float3(1, .32, .035) * 1.5 * (p.z > 0 ? LampLeft : LampRight) : 0;
Glow += kind == 4 ? float3(1, .16, .015) * (.6 + .9 * fine.r) * Embers : 0;
Glow *= Light;
return saturate(lerp(c, own * (.1 + .6 * on), lamp) * (.55 + .45 * ao) * (1 - .6 * saturate(warm)));""" % (len(S), TABLE, len(S) - 1)
g = Graph('M_Bull', used_with_skeletal_mesh=True, tangent_space_normal=False)
c = g.code(F3, SKIN, dict(Rough=F1, Metal=F1, Open=F1, Nrm=F3, Glow=F3), A=g.uv(0), B=g.uv(1), C=g.uv(2), D=g.uv(3), P=g.E('WorldPosition'), N=g.E('VertexNormalWS'), Cam=g.E('CameraPositionWS'),
    Eye=g.dial('Eye', 1), Warning=g.dial('Warning', 0), Heat=g.dial('Heat', .1), Embers=g.dial('Embers', .8), LampLeft=g.dial('LampLeft', .7), LampRight=g.dial('LampRight', .7), Light=g.dial('Light', 3.5),
    Tex=g.E('TextureObject', texture=WEAR, sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_MASKS))
for prop, pin in ((MP.MP_BASE_COLOR, 'return'), (MP.MP_ROUGHNESS, 'Rough'), (MP.MP_METALLIC, 'Metal'), (MP.MP_AMBIENT_OCCLUSION, 'Open'), (MP.MP_NORMAL, 'Nrm'), (MP.MP_EMISSIVE_COLOR, 'Glow')): g.out(prop, (c, pin))
g.out(MP.MP_SPECULAR, g.k(.45)); MAT['body'] = g.done()

g = Graph('M_BullSpark', used_with_instanced_static_meshes=True, shading_model=unreal.MaterialShadingModel.MSM_UNLIT)
g.out(MP.MP_EMISSIVE_COLOR, g.code(F3, 'return float3(1, .42, .1) * 38;')); MAT['spark'] = g.done()
# One puff of vapor or dust, on an upright card that faces the camera. Each instance brings four numbers: how solid, how hot,
# what (0 vapor, 1 dust, 2 freezing vapor) and a seed. It is lit as a ball would be, soft where it meets the ground, and
# clears away from a camera inside it.
g = Graph('M_BullPuff', used_with_instanced_static_meshes=True, two_sided=True, blend_mode=BM.BLEND_TRANSLUCENT, translucency_lighting_mode=unreal.TranslucencyLightingMode.TLM_SURFACE, tangent_space_normal=False)
each = lambda i: g.E('PerInstanceCustomData', data_index=i, const_default_value=0.)
c = g.code(F3, """float2 q = UV * 2 - 1, at = q * .21 + float2(Seed * 7.3, Seed * 3.1);
float n = Tex.Sample(TexSampler, at).r * .62 + Tex.Sample(TexSampler, at * 2.7 + .37).r * .38, body = smoothstep(.22, .85, 1 - length(q) + (n - .5) * 1.1);
Cover = body * saturate(Solid) * Near * saturate((Deep - 70) / 260);
float3 n0 = normalize(N), r = normalize(cross(float3(0, 0, 1), n0)), u = cross(n0, r); q = -q;
Nrm = normalize(r * (q.x + (n - .5) * .9) + u * (q.y + .35 + (n - .5) * .9) + n0 * .55);
Glow = float3(1, .22, .03) * Heat * Heat * (Kind < .5) * (.5 + n) * body * Light;
return (Kind < .5 ? float3(.80, .77, .73) : Kind < 1.5 ? float3(.36, .245, .155) : float3(.70, .84, .93)) * (.82 + .3 * n);""", dict(Cover=F1, Nrm=F3, Glow=F3),
    UV=g.uv(0), Solid=each(0), Heat=each(1), Kind=each(2), Seed=each(3), Near=g.E('DepthFade', fade_distance_default=45.), Deep=g.E('PixelDepth'), N=g.E('VertexNormalWS'), Light=g.dial('Light', 1.1),
    Tex=g.E('TextureObject', texture=WEAR, sampler_type=unreal.MaterialSamplerType.SAMPLERTYPE_MASKS))
for prop, pin in ((MP.MP_BASE_COLOR, 'return'), (MP.MP_OPACITY, 'Cover'), (MP.MP_NORMAL, 'Nrm'), (MP.MP_EMISSIVE_COLOR, 'Glow')): g.out(prop, (c, pin))
g.out(MP.MP_ROUGHNESS, g.k(1.)); g.out(MP.MP_SPECULAR, g.k(0.)); MAT['puff'] = g.done()
say('materials')

# ------------------------------------------------------------------ small pieces: a spark 1 cm long and a flat square 1 m across that faces forward
def piece(name, mat, points, normals, uvs, tris):
    V, V2, I = unreal.Vector, unreal.Vector2D, unreal.IntVector; b = unreal.GeometryScriptSimpleMeshBuffers(); dm = unreal.DynamicMesh()
    b.set_editor_property('vertices', [V(*x) for x in points]); b.set_editor_property('normals', [V(*x) for x in normals]); b.set_editor_property('uv0', [V2(*x) for x in uvs]); b.set_editor_property('triangles', [I(*x) for x in tris])
    unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(dm, b, 0); opt = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
    for k, v in dict(enable_collision=False, enable_recompute_normals=False, enable_recompute_tangents=True, enable_nanite=False).items(): opt.set_editor_property(k, v)
    path = ROOT + '/' + name
    if EAL.does_asset_exist(path): EAL.delete_asset(path)
    unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(dm, path, opt); sm = unreal.load_asset(path); assert sm, 'mesh was not created: ' + name
    sm.set_editor_property('static_materials', [unreal.StaticMaterial(material_interface=MAT[mat], material_slot_name=mat)]); EAL.save_asset(path, False)
tip = [(.5, 0, 0), (-.5, 0, 0), (0, .5, 0), (0, -.5, 0), (0, 0, .5), (0, 0, -.5)]
faces = [(0, 2, 4), (2, 1, 4), (1, 3, 4), (3, 0, 4), (2, 0, 5), (1, 2, 5), (3, 1, 5), (0, 3, 5)]
piece('SM_BullSpark', 'spark', tip, [tuple(2 * v for v in p) for p in tip], [(0, 0)] * 6, [(a, c, b) for a, b, c in faces])
piece('SM_BullPuff', 'puff', [(0, -50, -50), (0, 50, -50), (0, 50, 50), (0, -50, 50)], [(1, 0, 0)] * 4, [(0, 1), (1, 1), (1, 0), (0, 0)], [(0, 1, 2), (0, 2, 3)])
say('sparks and puffs')

# ------------------------------------------------------------------ the animal
ui = unreal.FbxImportUI(); known = ROOT + '/SKM_Bull_Skeleton'
for k, v in dict(automated_import_should_detect_type=False, mesh_type_to_import=unreal.FBXImportType.FBXIT_SKELETAL_MESH, import_as_skeletal=True, import_mesh=True, create_physics_asset=False, import_animations=False, import_materials=False, import_textures=False).items(): ui.set_editor_property(k, v)
if EAL.does_asset_exist(known): ui.set_editor_property('skeleton', unreal.load_asset(known))
o = ui.get_editor_property('skeletal_mesh_import_data')
for k, v in dict(convert_scene=True, force_front_x_axis=False, convert_scene_unit=False, import_uniform_scale=1.0, use_t0_as_ref_pose=False, update_skeleton_reference_pose=True, import_morph_targets=False, import_mesh_lods=False,
    normal_import_method=unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS, normal_generation_method=unreal.FBXNormalGenerationMethod.MIKK_T_SPACE).items():
    try: o.set_editor_property(k, v)
    except Exception as e: unreal.log_warning('BULL option %s: %s' % (k, e))
body = bring(os.path.join(ART, 'import', 'SKM_Bull.fbx'), 'SKM_Bull', unreal.FbxFactory(), ui)  # naming the factory keeps the importer whose axes this was checked against
api = unreal.get_editor_subsystem(unreal.SkeletalMeshEditorSubsystem) or unreal.get_default_object(unreal.SkeletalMeshEditorSubsystem); FLAG = 'Interchange.FeatureFlags.Import.FBX'; lib = unreal.SystemLibrary
def bounds_of(l):
    """Triangles and box of one level as Unreal holds it, in centimetres."""
    dm = unreal.DynamicMesh(); want = unreal.GeometryScriptMeshReadLOD(); want.set_editor_property('lod_type', unreal.GeometryScriptLODType.SOURCE_MODEL); want.set_editor_property('lod_index', l)
    unreal.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(body, dm, unreal.GeometryScriptCopyMeshFromAssetOptions(), want); box = unreal.GeometryScript_MeshQueries.get_mesh_bounding_box(dm)
    return dm.get_triangle_count(), (box.min.x, box.min.y, box.min.z, box.max.x, box.max.y, box.max.z)
def modelled(l):
    p = array.array('f'); p.frombytes(open(os.path.join(ART, 'export', 'bull.lod%d.bin' % l), 'rb').read(SHAPE['lods'][l]['vertices'] * 12)); x, y, z = p[0::3], p[1::3], p[2::3]
    return tuple(100 * v for v in (min(x), -max(z), min(y), max(x), -min(z), max(y)))
# Further levels would otherwise go through Interchange, whose axes were not checked. The switch is put back afterwards.
world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world(); before = lib.get_console_variable_int_value(FLAG); lib.execute_console_command(world, FLAG + ' 0')
if lib.get_console_variable_int_value(FLAG) != 0: problems.append('could not turn Interchange off: check how levels 1 and 2 face')
try:
    for l in (1, 2):
        if api.import_lod(body, l, os.path.join(ART, 'import', 'SKM_Bull_LOD%d.fbx' % l)) != l: problems.append('level %d did not import: the animal keeps its finer level at a distance' % l); break
finally: lib.execute_console_command(world, '%s %d' % (FLAG, before))
for l in range(api.get_lod_count(body) - 1, 0, -1):
    try: n, got = bounds_of(l)
    except Exception as e: problems.append('level %d could not be measured, look at it from 15 and 40 m: %s' % (l, e)); continue
    off = max(abs(a - b) for a, b in zip(got, modelled(l))); unreal.log('BULL level %d: %d triangles of %d, box off by %.2f cm' % (l, n, SHAPE['lods'][l]['triangles'], off))
    if off > 1 or abs(n - SHAPE['lods'][l]['triangles']) > .02 * SHAPE['lods'][l]['triangles']: problems.append('level %d came in wrong and was removed' % l); api.remove_lods(body, [l])
count = api.get_lod_count(body)
for l in range(count):
    # The vertices carry positions and table rows in their UVs, which half precision would round to a millimetre or two.
    try: s = api.get_lod_build_settings(body, l); s.set_editor_property('use_full_precision_u_vs', True); s.set_editor_property('recompute_normals', False); api.set_lod_build_settings(body, l, s)
    except Exception as e: problems.append('level %d: build settings: %s' % (l, e))
    # Level 1 takes over about 18 m away and level 2 at about 50 m, at a 90 degree view and counting the component's wider bounds.
    try: api.set_lod_properties(body, l, {'ScreenSize': '(Default=%.3f)' % (1., .55, .2)[l]})
    except Exception as e: problems.append('level %d: switch distance: %s' % (l, e))
mats = list(body.get_editor_property('materials'))
for m in mats: m.set_editor_property('material_interface', MAT['body'])
body.set_editor_property('materials', mats); EAL.save_loaded_asset(body, False); EAL.save_loaded_asset(body.get_editor_property('skeleton'), False)

# What BullVisualComponent.cpp relies on: every bone by name, straight under the root, resting at its part's own joint.
look = unreal.SkeletalMeshComponent(); look.set_skeletal_mesh_asset(body); far = 0.; root = look.get_bone_name(0); base = look.get_ref_pose_transform(0)
for i, f in enumerate(REST):
    name = 'bu%02d' % i; j = look.get_bone_index(name)
    if j < 0 or look.get_parent_bone(name) != root: raise RuntimeError('SKM_Bull: %s is missing or is not under the root' % name)
    at = unreal.MathLibrary.compose_transforms(look.get_ref_pose_transform(j), base).translation; far = max(far, (at - unreal.Vector(f[9], f[10], f[11])).length())
b = body.get_bounds(); lo, hi = b.origin - b.box_extent, b.origin + b.box_extent; spread = max(abs(got - want) for got, want in zip((lo.x, lo.y, lo.z, hi.x, hi.y, hi.z), modelled(0)))
unreal.log('BULL mesh: %d bones, %d levels, %d material slots, joints off by %.4f cm, bounds off by %.2f cm, %s to %s' % (look.get_num_bones(), count, len(mats), far, spread, lo, hi))
if far > .05: raise RuntimeError('SKM_Bull: the joints are not where they were modelled. See the line above.')
if spread > 5: raise RuntimeError('SKM_Bull: wrong size or turned the wrong way. See the line above.')
if len(mats) != 1: problems.append('expected one material slot, found %d: BullVisualComponent only lights the first' % len(mats))
for p in problems: unreal.log_warning('BULL PROBLEM ' + p)
unreal.log('BULL IMPORT COMPLETE: 1 animal, 2 pieces, 3 materials, %d problems' % len(problems))
