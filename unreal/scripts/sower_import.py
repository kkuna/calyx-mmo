# Imports the Sower into /Game/Hunt/Sower. Run inside the Unreal editor or its Python commandlet, with rendering allowed
# so the shaders compile now. Re-run any time: it overwrites that folder only. No map is touched.
# Reads assets/sower (made by export_sower.ts) and the shader text in sower_shader.py and training_import.py.
import array, importlib, json, os, sys, time
import unreal
HERE = os.path.dirname(os.path.abspath(__file__)); ART = os.path.join(os.path.dirname(HERE), 'assets', 'sower'); sys.path.insert(0, HERE); ROOT = '/Game/Hunt/Sower'
EAL = unreal.EditorAssetLibrary; MEL = unreal.MaterialEditingLibrary; MP = unreal.MaterialProperty; ST = unreal.MaterialSamplerType
tools = unreal.AssetToolsHelpers.get_asset_tools(); T0 = time.time(); problems = []
def say(s): unreal.log('SOWER %s  (%.0fs)' % (s, time.time() - T0))
MAN = json.load(open(os.path.join(ART, 'sower.json'))); BLOB = open(os.path.join(ART, 'sower.bin'), 'rb').read()

# ------------------------------------------------------------------ the wear field: R broad, G crackle, BA the slope of R
task = unreal.AssetImportTask()
for k, v in dict(filename=os.path.join(ART, 'T_SowerWear.png'), destination_path=ROOT + '/Textures', destination_name='T_SowerWear', automated=True, replace_existing=True, save=False, factory=unreal.TextureFactory()).items(): task.set_editor_property(k, v)
tools.import_asset_tasks([task]); WEAR = unreal.load_asset(ROOT + '/Textures/T_SowerWear'); assert WEAR, 'the wear texture did not import'
WEAR.set_editor_property('srgb', False); WEAR.set_editor_property('compression_settings', unreal.TextureCompressionSettings.TC_VECTOR_DISPLACEMENTMAP); EAL.save_asset(ROOT + '/Textures/T_SowerWear', False)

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
    def sent(s, name, i, default=0.0): return s.E('ScalarParameter', parameter_name=name, default_value=default, use_custom_primitive_data=True, primitive_data_index=i)  # from USowerVisualComponent::Apply
    def dial(s, name, default): return s.E('ScalarParameter', parameter_name=name, default_value=default)
    def out(s, prop, src):
        e, o = src if isinstance(src, tuple) else (src, '')
        if not MEL.connect_material_property(e, o, prop): raise AssertionError((s.name, str(prop), o))
    def done(s):
        for e in (MEL.recompile_material(s.m) or []): problems.append('%s: %s' % (s.name, e))
        EAL.save_asset(s.path, False); return s.m
LOCAL, WORLD = unreal.MaterialVectorCoordTransformSource, unreal.MaterialVectorCoordTransform

import sower_shader; importlib.reload(sower_shader)  # the editor keeps modules between runs

g = Graph('M_Sower', tangent_space_normal=False, used_with_nanite=True); nw = g.E('VertexNormalWS'); dye = g.E('VertexColor')
c = g.code(F3, sower_shader.BODY, dict(Rough=F1, Metal=F1, Nrm=F3, Emit=F3), L=g.E('LocalPosition'), N=g.turn(nw, LOCAL.TRANSFORMSOURCE_WORLD, WORLD.TRANSFORM_LOCAL), NW=nw, P=g.E('WorldPosition'), Cam=g.E('CameraPositionWS'), Eye=g.E('CameraVectorWS'), V=dye, AO=(dye, 'A'), S0=g.uv(0), S1=g.uv(1), S2=g.uv(2), S3=g.uv(3),
    T=g.E('Time'), Lamp=g.sent('Lamp', 0, 1.0), Cell=g.sent('Cell', 1, .5), Anger=g.sent('Anger', 2), Flash=g.sent('Flash', 3), Seed=g.sent('Seed', 4), Glow=g.dial('Glow', sower_shader.GLOW), Tex=g.E('TextureObject', texture=WEAR, sampler_type=ST.SAMPLERTYPE_LINEAR_COLOR))
g.out(MP.MP_BASE_COLOR, (c, 'return')); g.out(MP.MP_ROUGHNESS, (c, 'Rough')); g.out(MP.MP_METALLIC, (c, 'Metal')); g.out(MP.MP_EMISSIVE_COLOR, (c, 'Emit')); g.out(MP.MP_AMBIENT_OCCLUSION, (dye, 'A'))
bump = g.E('Transform', transform_source_type=LOCAL.TRANSFORMSOURCE_LOCAL, transform_type=WORLD.TRANSFORM_WORLD); g.wire(c, 'Nrm', bump, ''); g.out(MP.MP_NORMAL, bump); BODY_MAT = g.done()

# Falling seed: every grain is thrown by the shader, so a whole herd costs the game thread nothing but three numbers each.
g = Graph('M_SowerSeed', used_with_nanite=False); g.out(MP.MP_BASE_COLOR, g.E('Constant3Vector', constant=unreal.LinearColor(.6, .24, .045, 1))); g.out(MP.MP_ROUGHNESS, g.E('Constant', r=.55)); g.out(MP.MP_EMISSIVE_COLOR, g.E('Constant3Vector', constant=unreal.LinearColor(.1, .035, .005, 1)))
fly = g.code(F3, sower_shader.SEEDS, L=g.E('LocalPosition'), S0=g.uv(0), S1=g.uv(1), T=g.E('Time'), Sow=g.sent('Sow', 0), Speed=g.sent('Speed', 1), Drop=g.sent('Drop', 2, 78))
bump = g.E('Transform', transform_source_type=LOCAL.TRANSFORMSOURCE_LOCAL, transform_type=WORLD.TRANSFORM_WORLD); g.wire(fly, '', bump, ''); g.out(MP.MP_WORLD_POSITION_OFFSET, bump); SEED_MAT = g.done(); say('materials')

# ------------------------------------------------------------------ meshes
def lin(v): return v / 12.92 if v <= .04045 else ((v + .055) / 1.055) ** 2.4
LIN = [lin(i / 255.) for i in range(256)]  # the mesh builder stores colours as sRGB bytes, the shader reads the bytes
def mesh(name, info):
    V, V2, C, I = unreal.Vector, unreal.Vector2D, unreal.LinearColor, unreal.IntVector; n, o = info['vertices'], info['offset']
    a = array.array('f'); a.frombytes(BLOB[o:o + n * 72]); t = array.array('I'); t.frombytes(BLOB[o + n * 72:o + n * 72 + info['triangles'] * 12]); rows = [a[i:i + 18] for i in range(0, n * 18, 18)]; b = unreal.GeometryScriptSimpleMeshBuffers()
    b.set_editor_property('vertices', [V(*r[0:3]) for r in rows]); b.set_editor_property('normals', [V(*r[3:6]) for r in rows])
    b.set_editor_property('vertex_colors', [C(*(LIN[int(x * 255 + .5)] for x in r[6:9]), r[9]) for r in rows])
    for i in range(4): b.set_editor_property('uv%d' % i, [V2(*r[10 + i * 2:12 + i * 2]) for r in rows])
    b.set_editor_property('triangles', [I(*x) for x in zip(*[iter(t)] * 3)])
    dm = unreal.DynamicMesh(); unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(dm, b, 0)
    opt = unreal.GeometryScriptCreateNewStaticMeshAssetOptions(); nan = info['triangles'] > 300 and name != 'Seeds'  # the seed is moved by its shader
    for k, v in dict(enable_collision=False, enable_recompute_normals=False, enable_recompute_tangents=True, enable_nanite=nan).items(): opt.set_editor_property(k, v)
    if nan: ns = opt.get_editor_property('nanite_settings'); ns.set_editor_property('enabled', True); opt.set_editor_property('nanite_settings', ns)
    path = ROOT + '/Meshes/SM_Sower' + name
    if EAL.does_asset_exist(path): EAL.delete_asset(path)
    unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(dm, path, opt)
    sm = unreal.load_asset(path); assert sm, 'mesh was not created: ' + name
    sm.set_editor_property('static_materials', [unreal.StaticMaterial(material_interface=SEED_MAT if name == 'Seeds' else BODY_MAT, material_slot_name='Seed' if name == 'Seeds' else 'Body')]); EAL.save_asset(path, False)
    box = sm.get_bounding_box(); got = (box.min.x, box.min.y, box.min.z, box.max.x, box.max.y, box.max.z)
    if any(abs(x - y) > .5 for x, y in zip(got, info['min'] + info['max'])): problems.append('%s: bounds %s, not %s' % (name, got, info['min'] + info['max']))
    return info['triangles']
total = sum(mesh(k, v) for k, v in MAN['parts'].items())
for p in problems: unreal.log_warning('SOWER PROBLEM ' + p)
unreal.log('SOWER IMPORT COMPLETE: %d meshes, %d triangles, %d problems' % (len(MAN['parts']), total, len(problems)))
