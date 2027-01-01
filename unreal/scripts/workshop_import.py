# Imports the weaver's workshop into /Game/Hunt/Workshop. Run inside the Unreal editor or its Python commandlet,
# with rendering allowed so the shaders compile now. Re-run any time: it overwrites that folder only. No map is touched.
# Reads assets/workshop (made by export_workshop.ts and workshop_textures.py). Needs reach_import.py and relay_import.py
# to have run: the ivy uses M_ReachPlant, and the stone ages through the relay's noise field.
import array, ast, os, struct, time
import unreal
HERE = os.path.dirname(os.path.abspath(__file__)); ART = os.path.join(os.path.dirname(HERE), 'assets', 'workshop'); ROOT = '/Game/Hunt/Workshop'
EAL = unreal.EditorAssetLibrary; MEL = unreal.MaterialEditingLibrary; MP = unreal.MaterialProperty; SM = unreal.MaterialShadingModel; ST = unreal.MaterialSamplerType
tools = unreal.AssetToolsHelpers.get_asset_tools(); T0 = time.time(); problems = []
def say(s): unreal.log('WORKSHOP %s  (%.0fs)' % (s, time.time() - T0))

# ------------------------------------------------------------------ what it borrows
NOISE = unreal.load_asset('/Game/Hunt/Relay/Textures/T_RelayNoise'); assert NOISE, 'run relay_import.py first: the stone samples its noise field'
VINE = unreal.load_asset('/Game/Hunt/Reach/Materials/M_ReachPlant'); assert VINE, 'run reach_import.py first: the ivy uses its plant material'
# aging.ts agedMaterial, ported once in relay_import.py. Read from there so the relay and the workshop weather alike.
_relay = ast.parse(open(os.path.join(HERE, 'relay_import.py'), encoding='utf-8').read())
AGED = next((n.value.value for n in _relay.body if isinstance(n, ast.Assign) and getattr(n.targets[0], 'id', '') == 'AGED'), None); assert AGED, 'relay_import.py no longer defines AGED'

# ------------------------------------------------------------------ textures
def texture(name, kind):
    task = unreal.AssetImportTask(); path = ROOT + '/Textures/' + name; TC = unreal.TextureCompressionSettings; TG = unreal.TextureGroup
    for k, v in dict(filename=os.path.join(ART, 'tex', name + '.png'), destination_path=ROOT + '/Textures', destination_name=name, automated=True, replace_existing=True, save=False, factory=unreal.TextureFactory()).items(): task.set_editor_property(k, v)
    tools.import_asset_tasks([task]); t = unreal.load_asset(path); assert t, 'texture did not import: ' + name
    t.set_editor_property('srgb', kind == 'color'); t.set_editor_property('flip_green_channel', kind == 'normal')  # glTF normals are OpenGL style
    t.set_editor_property('compression_settings', dict(color=TC.TC_DEFAULT, normal=TC.TC_NORMALMAP, masks=TC.TC_MASKS)[kind])
    t.set_editor_property('lod_group', TG.TEXTUREGROUP_WORLD_NORMAL_MAP if kind == 'normal' else TG.TEXTUREGROUP_WORLD); EAL.save_asset(path, False); return t
TEX = {n: texture('T_Workshop' + n, k) for n, k in (('Cloth_D', 'color'), ('Cloth_N', 'normal'), ('Frame_D', 'color'), ('Frame_N', 'normal'), ('Frame_ORM', 'masks'))}; say('textures')

# ------------------------------------------------------------------ materials
F1, F3 = unreal.CustomMaterialOutputType.CMOT_FLOAT1, unreal.CustomMaterialOutputType.CMOT_FLOAT3
class Graph:
    def __init__(s, name, **props):
        s.name = name; s.path = ROOT + '/Materials/' + name
        if EAL.does_asset_exist(s.path): s.m = unreal.load_asset(s.path); MEL.delete_all_material_expressions(s.m)
        else: s.m = tools.create_asset(name, ROOT + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
        for k, v in dict(props, used_with_nanite=True).items(): s.m.set_editor_property(k, v)
    def E(s, cls, **props):
        e = MEL.create_material_expression(s.m, getattr(unreal, 'MaterialExpression' + cls), -400, 0)
        for k, v in props.items(): e.set_editor_property(k, v)
        return e
    def code(s, out, hlsl, extra=None, **ins):
        """One HLSL expression. Names in ins become variables; names in extra become further outputs."""
        e = s.E('Custom', output_type=out, code=hlsl, description=s.name); pins = []; more = []
        for k in ins: c = unreal.CustomInput(); c.set_editor_property('input_name', k); pins.append(c)
        e.set_editor_property('inputs', pins)
        for k, kind in (extra or {}).items(): o = unreal.CustomOutput(); o.set_editor_property('output_name', k); o.set_editor_property('output_type', kind); more.append(o)
        if more: e.set_editor_property('additional_outputs', more)
        for k, src in ins.items():
            a, pin = src if isinstance(src, tuple) else (src, '')
            if not MEL.connect_material_expressions(a, pin, e, k): raise AssertionError((s.name, k, pin, [str(x) for x in MEL.get_material_expression_output_names(a)]))
        return e
    def map(s, name, kind): return s.E('TextureSample', texture=TEX[name], sampler_type=kind)
    def k(s, x): return s.E('Constant', r=x)
    def out(s, prop, src):
        e, o = src if isinstance(src, tuple) else (src, '')
        if not MEL.connect_material_property(e, o, prop): raise AssertionError((s.name, str(prop), o))
    def done(s):
        for e in (MEL.recompile_material(s.m) or []): problems.append('%s: %s' % (s.name, e))
        EAL.save_asset(s.path, False); return s.m
MAT = {'vine': VINE}

# masonry.ts stoneAge. The web's other dials are zero.
AGE = dict(flake=0, stain=.95, cracks=.9, rust=0, patina=0, lichen=.5, moss=.72, rough=.94, metal=0, relief=.8, corroded=0)
for k, x in AGE.items(): AGED = AGED.replace('{%s}' % k, '%.4f' % x)
g = Graph('M_WorkshopStone', tangent_space_normal=False)
c = g.code(F3, AGED, dict(Rough=F1, Metal=F1, Nrm=F3), P=g.E('WorldPosition'), N=g.E('VertexNormalWS'), V=g.E('VertexColor'), Age=g.E('TextureCoordinate'), Cam=g.E('CameraPositionWS'), Tex=g.E('TextureObject', texture=NOISE, sampler_type=ST.SAMPLERTYPE_LINEAR_COLOR))
g.out(MP.MP_BASE_COLOR, (c, 'return')); g.out(MP.MP_ROUGHNESS, (c, 'Rough')); g.out(MP.MP_NORMAL, (c, 'Nrm')); g.out(MP.MP_SPECULAR, g.k(.35)); MAT['stone'] = g.done()

# Vertex colour is the GLB's linear dye and baked contact shade, stored as sRGB bytes like every other mesh here.
DYED = 'return D * pow(V, 2.2);'
g = Graph('M_WorkshopFrame'); o = g.map('Frame_ORM', ST.SAMPLERTYPE_MASKS)
g.out(MP.MP_BASE_COLOR, g.code(F3, DYED, D=(g.map('Frame_D', ST.SAMPLERTYPE_COLOR), 'RGB'), V=g.E('VertexColor'))); g.out(MP.MP_ROUGHNESS, (o, 'G')); g.out(MP.MP_METALLIC, (o, 'B')); g.out(MP.MP_NORMAL, (g.map('Frame_N', ST.SAMPLERTYPE_NORMAL), 'RGB')); MAT['frame'] = g.done()

g = Graph('M_WorkshopCloth', two_sided=True, shading_model=SM.MSM_TWO_SIDED_FOLIAGE)  # the sun glows through the weave from below
c = g.code(F3, DYED, D=(g.map('Cloth_D', ST.SAMPLERTYPE_COLOR), 'RGB'), V=g.E('VertexColor'))
g.out(MP.MP_BASE_COLOR, c); g.out(MP.MP_SUBSURFACE_COLOR, g.code(F3, 'return C * .35;', C=c)); g.out(MP.MP_ROUGHNESS, g.k(.94)); g.out(MP.MP_SPECULAR, g.k(.2)); g.out(MP.MP_NORMAL, (g.map('Cloth_N', ST.SAMPLERTYPE_NORMAL), 'RGB')); MAT['cloth'] = g.done(); say('materials')

# ------------------------------------------------------------------ meshes
def lin(v): return v / 12.92 if v <= .04045 else ((v + .055) / 1.055) ** 2.4
LIN = [lin(i / 255.) for i in range(256)]  # the mesh builder stores colours as sRGB bytes, the shader reads the bytes
def read(path):
    d = open(path, 'rb').read(); magic, count = struct.unpack_from('<4sI', d); assert magic == b'RCH1' and count == 1, path
    name, nv, nt = struct.unpack_from('<16sII', d, 8); o = 32; out = [name.rstrip(b'\0').decode()]
    for w in (3, 3, 2, 4): a = array.array('f'); a.frombytes(d[o:o + nv * w * 4]); o += nv * w * 4; out.append(a)
    a = array.array('I'); a.frombytes(d[o:o + nt * 12]); assert o + nt * 12 == len(d), path; return out + [a]
def mesh(name):
    dm = unreal.DynamicMesh(); V, V2, C, I = unreal.Vector, unreal.Vector2D, unreal.LinearColor, unreal.IntVector; it = lambda a, w: zip(*[iter(a)] * w)
    key, p, n, uv, c, t = read(os.path.join(ART, 'mesh', name + '.lod0.reach')); b = unreal.GeometryScriptSimpleMeshBuffers()
    b.set_editor_property('vertices', [V(*x) for x in it(p, 3)]); b.set_editor_property('normals', [V(*x) for x in it(n, 3)]); b.set_editor_property('uv0', [V2(*x) for x in it(uv, 2)])
    b.set_editor_property('vertex_colors', [C(LIN[int(r * 255 + .5)], LIN[int(g_ * 255 + .5)], LIN[int(b_ * 255 + .5)], a) for r, g_, b_, a in it(c, 4)]); b.set_editor_property('triangles', [I(x, z, y) for x, y, z in it(t, 3)])
    unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(dm, b, 0)
    opt = unreal.GeometryScriptCreateNewStaticMeshAssetOptions(); nan = key != 'vine'  # M_ReachPlant sways, and a few thousand triangles of ivy need no clusters
    for k, v in dict(enable_collision=False, enable_recompute_normals=False, enable_recompute_tangents=True, enable_nanite=nan).items(): opt.set_editor_property(k, v)
    if nan: ns = opt.get_editor_property('nanite_settings'); ns.set_editor_property('enabled', True); opt.set_editor_property('nanite_settings', ns)
    path = ROOT + '/Meshes/' + name
    if EAL.does_asset_exist(path): EAL.delete_asset(path)
    unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(dm, path, opt)
    sm = unreal.load_asset(path); assert sm, 'mesh was not created: ' + name
    sm.set_editor_property('static_materials', [unreal.StaticMaterial(material_interface=MAT[key], material_slot_name=key)]); EAL.save_asset(path, False)
    return len(t) // 3
NAMES = ['SM_Workshop' + n for n in ('Stone', 'Frame', 'Cloth', 'Vines')]; total = sum(map(mesh, NAMES))
for p in problems: unreal.log_warning('WORKSHOP PROBLEM ' + p)
unreal.log('WORKSHOP IMPORT COMPLETE: %d meshes, %d triangles, %d problems' % (len(NAMES), total, len(problems)))
