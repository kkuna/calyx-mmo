# Imports the looks of the Pulse Staff and the Mender Staff into /Game/Hunt/PulseStaff and /Game/Hunt/MenderStaff. From game/unreal: python scripts/local_runtime.py stafflooks_import.py
# CALYX_STAFF=PulseStaff in the environment does just that one. Safe to run again: it rebuilds the same assets and touches nothing outside those folders.
# Reads assets/pulsestaff and assets/menderstaff (made by stafflooks_build.py), and uses the implements' craft sheet and the armory's detail sheets as they are.
# The material is M_Implements with one more number, Bank, which picks a half of the palette. Uncommon is the common mesh with the green half.
# Another weapon with the same kind of files can borrow this script by setting KIT first, as maullooks_import.py does.
import array, hashlib, json, os, struct, sys, unreal
try: HERE = os.path.dirname(os.path.abspath(__file__))
except NameError: HERE = os.path.normpath(os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), '..', 'scripts'))
if HERE not in sys.path: sys.path.insert(0, HERE)
sys.modules.pop('implements_shader', None)  # an open editor would keep the last run's text
import implements_shader as hlsl
FOLDER = globals().get('KIT') or dict(PulseStaff='pulsestaff', MenderStaff='menderstaff'); WANTED = [n for n in FOLDER if n in os.environ.get('CALYX_STAFF', ' '.join(FOLDER))]; LOOKS = ('Common', 'Rare', 'Epic')
SHARED = dict(D='/Game/Hunt/Armory/Textures/T_Armory_Detail', S='/Game/Hunt/Armory/Textures/T_Armory_Slope', C='/Game/Hunt/Implements/Textures/T_Implements_Craft')
SWITCH = (7, 18)  # metres at which the second and third versions take over
STRIDE, BANKS = 14, 2
EAL = unreal.EditorAssetLibrary; MEL = unreal.MaterialEditingLibrary; MP = unreal.MaterialProperty; ST = unreal.MaterialSamplerType; OT = unreal.CustomMaterialOutputType; FROM = unreal.MaterialVectorCoordTransformSource; TO = unreal.MaterialVectorCoordTransform; tools = unreal.AssetToolsHelpers.get_asset_tools()
for path in SHARED.values():
    if not EAL.does_asset_exist(path): raise RuntimeError(path + ' is missing: run armory_import.py and implements_import.py first')
if not WANTED: raise RuntimeError('CALYX_STAFF names neither staff')
def src(staff, *more): return os.path.normpath(os.path.join(HERE, '..', 'assets', FOLDER[staff], *more))
TABLE = {}
for staff in WANTED:
    with open(src(staff, 'mesh', FOLDER[staff] + '.json')) as f: TABLE[staff] = json.load(f)
    if TABLE[staff]['units'] != 'cm, Unreal axes' or TABLE[staff]['stride'] != STRIDE or TABLE[staff]['slots'] != 64 or TABLE[staff]['banks'] != BANKS or tuple(TABLE[staff]['looks']) != LOOKS: raise RuntimeError(f'{staff} is not what this script expects: run stafflooks_build.py')

def pick(kind, name):
    """An enum entry by name, however Unreal's Python splits words and digits with underscores."""
    plain = lambda s: s.replace('_', '').upper(); return getattr(kind, next(n for n in dir(kind) if plain(n) == plain(name)))
def palette(staff):
    """64 surfaces across, four rows of numbers for each bank. Data, so not sRGB, and never blended."""
    name = f'T_{staff}_Palette'; path = src(staff, 'tex', name + '.png'); home = f'/Game/Hunt/{staff}/Textures'
    if not os.path.isfile(path): raise RuntimeError('missing ' + path)
    task = unreal.AssetImportTask()
    for k, v in dict(filename=path, destination_path=home, destination_name=name, automated=True, replace_existing=True, save=False, factory=unreal.TextureFactory()).items(): task.set_editor_property(k, v)
    tools.import_asset_tasks([task]); t = unreal.load_asset(f'{home}/{name}')
    if not t: raise RuntimeError('texture did not import: ' + name)
    for k, v in dict(srgb=False, flip_green_channel=False, compression_settings=pick(unreal.TextureCompressionSettings, 'TC_EDITOR_ICON'), lod_group=pick(unreal.TextureGroup, 'TEXTUREGROUP_PIXELS2D'), mip_gen_settings=pick(unreal.TextureMipGenSettings, 'TMGS_NoMipmaps'), filter=pick(unreal.TextureFilter, 'TF_Nearest')).items(): t.set_editor_property(k, v)
    EAL.save_loaded_asset(t, False); return t
def asset(staff, name, kind, factory):
    path = f'/Game/Hunt/{staff}/Materials/{name}'; return unreal.load_asset(path) if EAL.does_asset_exist(path) else tools.create_asset(name, f'/Game/Hunt/{staff}/Materials', kind, factory)

class Graph:
    """A material rebuilt from nothing each run. Wrong pins stop the import instead of leaving a grey weapon."""
    def __init__(s, staff):
        s.name = 'M_' + staff; s.y = 0; s.m = asset(staff, s.name, unreal.Material, unreal.MaterialFactoryNew()); MEL.delete_all_material_expressions(s.m)
        for k, v in dict(shading_model=unreal.MaterialShadingModel.MSM_DEFAULT_LIT, tangent_space_normal=False).items(): s.m.set_editor_property(k, v)
    def node(s, kind, **props):
        e = MEL.create_material_expression(s.m, getattr(unreal, 'MaterialExpression' + kind), -900, s.y); s.y += 130
        for k, v in props.items(): e.set_editor_property(k, v)
        return e
    def link(s, a, e, pin=''):
        source, out = a if isinstance(a, tuple) else (a, '')
        if not MEL.connect_material_expressions(source, out, e, pin): raise RuntimeError(f'{s.name}: {type(source).__name__}.{out} does not fit {type(e).__name__}.{pin}')
    def code(s, width, text, **ins):
        e = s.node('Custom', output_type=getattr(OT, f'CMOT_FLOAT{width}'), code=text, description=s.name); pins = []
        for k in ins: c = unreal.CustomInput(); c.set_editor_property('input_name', k); pins.append(c)
        e.set_editor_property('inputs', pins)
        for k, v in ins.items(): s.link(v, e, k)
        return e
    def sample(s, t, uv):
        e = s.node('TextureSample', texture=t, sampler_type=ST.SAMPLERTYPE_LINEAR_COLOR); pins = [str(x) for x in MEL.get_material_expression_input_names(e)]; s.link(uv, e, next((p for p in pins if p in ('UVs', 'Coordinates')), pins[0])); return (e, 'RGBA')
    def out(s, a, prop):
        if not MEL.connect_material_property(a, '', prop): raise RuntimeError(f'{s.name}: could not connect {prop}')
def material(staff):
    """M_Implements again, see implements_import.py and implements_shader.py: same coordinate sets, same custom primitive data, same joints."""
    sheet = palette(staff); g = Graph(staff); at, place, worn, joint = (g.node('TextureCoordinate', coordinate_index=i) for i in range(4)); I = dict(W=worn, L=place, U=at, J=joint); bank = g.node('ScalarParameter', parameter_name='Bank', default_value=0.)
    for i, k in enumerate('TPKB'): I[k] = g.sample(sheet, g.code(2, f'return float2(P.x, (Bank * 4 + {i + .5}) / {4 * BANKS});', P=place, Bank=bank))
    for k, path in SHARED.items(): I[k] = g.sample(unreal.load_asset(path), at)
    for i, k in enumerate(hlsl.SLOTS): I[k] = g.node('ScalarParameter', parameter_name=k, default_value=0., use_custom_primitive_data=True, primitive_data_index=i)  # from USeekerImplementsComponent::Send
    I['Glow'] = g.node('ScalarParameter', parameter_name='Glow', default_value=8.)
    def run(name, **more): width, pins = hlsl.CODES[name]; return g.code(width, getattr(hlsl, name), **{k: more.get(k, I.get(k)) for k in pins})
    def turned(a, source, target): e = g.node('Transform', transform_source_type=source, transform_type=target); g.link(a, e); return e
    I['R'] = run('RUB'); I['G'] = run('GREEN')
    g.out(run('COLOUR'), MP.MP_BASE_COLOR); g.out(run('METAL'), MP.MP_METALLIC); g.out(run('ROUGH'), MP.MP_ROUGHNESS); g.out(g.code(1, 'return W.x;', W=worn), MP.MP_AMBIENT_OCCLUSION)
    g.out(turned(run('TURN', A=turned(run('BUMP'), FROM.TRANSFORMSOURCE_TANGENT, TO.TRANSFORM_LOCAL)), FROM.TRANSFORMSOURCE_LOCAL, TO.TRANSFORM_WORLD), MP.MP_NORMAL)
    g.out(run('GLOW', N=g.node('PixelNormalWS'), V=g.node('CameraVectorWS')), MP.MP_EMISSIVE_COLOR)
    here = g.node('LocalPosition', included_offsets=pick(unreal.PositionIncludedOffsets, 'EXCLUDE_OFFSETS')); both = g.node('PreviousFrameSwitch'); g.link(run('MOVE', A=here), both, 'Current Frame'); g.link(run('MOVE', A=here, Move=I['MovePrev']), both, 'Previous Frame')
    g.out(turned(both, FROM.TRANSFORMSOURCE_LOCAL, TO.TRANSFORM_WORLD), MP.MP_WORLD_POSITION_OFFSET)
    for e in (MEL.recompile_material(g.m) or []): raise RuntimeError(f'{g.name}: {e}')
    EAL.save_loaded_asset(g.m, False); return g.m

def manifold(t, n):
    """Unreal's mesh type drops a triangle whose edge already has two owners, or that repeats an earlier one. Such a triangle gets its own copies of its corners."""
    edges, seen, copies, out = {}, set(), [], []
    for i in range(0, len(t), 3):
        a, b, c = t[i], t[i + 1], t[i + 2]; es = [(min(p), max(p)) for p in ((a, b), (b, c), (a, c))]; key = tuple(sorted((a, b, c)))
        if key in seen or any(edges.get(e, 0) > 1 for e in es): out += (n + len(copies), n + len(copies) + 1, n + len(copies) + 2); copies += (a, b, c); continue
        seen.add(key); out += (a, b, c)
        for e in es: edges[e] = edges.get(e, 0) + 1
    return out, copies
def level(staff, look, lod, h):
    with open(src(staff, 'mesh', f'{look}.lod{lod}.imp'), 'rb') as f: data = f.read()
    h.update(data); magic, nv, nt = struct.unpack_from('<4sII', data); cut = 12 + nv * STRIDE * 4
    if magic != b'IMP1' or len(data) != cut + nt * 12 or nt != TABLE[staff]['looks'][look]['levels'][lod]['triangles']: raise RuntimeError(f'{staff} {look} level {lod} does not match its table: run stafflooks_build.py')
    v, t = array.array('f'), array.array('I'); v.frombytes(data[12:cut]); t.frombytes(data[cut:]); t, copies = manifold(t, nv)
    for c in copies: v.extend(v[c * STRIDE:c * STRIDE + STRIDE])
    b = unreal.GeometryScriptSimpleMeshBuffers(); rows = range(0, len(v), STRIDE); V, V2 = unreal.Vector, unreal.Vector2D
    for key, value in dict(vertices=[V(v[i], v[i + 1], v[i + 2]) for i in rows], normals=[V(v[i + 3], v[i + 4], v[i + 5]) for i in rows], **{f'uv{k}': [V2(v[i + 6 + 2 * k], v[i + 7 + 2 * k]) for i in rows] for k in range(4)}, triangles=[unreal.IntVector(t[i], t[i + 1], t[i + 2]) for i in range(0, len(t), 3)]).items(): b.set_editor_property(key, value)
    dm = unreal.DynamicMesh(); unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(dm, b, 0); kept = dm.get_triangle_count()
    if kept != nt: raise RuntimeError(f'{staff} {look} level {lod}: Unreal kept {kept} of {nt} triangles')
    return dm
def mesh(staff, look, mat, api):
    want = TABLE[staff]['looks'][look]; h = hashlib.sha256(); lods = [level(staff, look, i, h) for i in range(3)]; name = f'SM_{staff}_{look}'; path = f'/Game/Hunt/{staff}/Meshes/{name}'; opt = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
    if h.hexdigest() != want['sha256']: raise RuntimeError(f'{staff} {look} is not the mesh its table describes: run stafflooks_build.py')
    for k, v in dict(enable_collision=False, enable_recompute_normals=False, enable_recompute_tangents=True, enable_nanite=False).items(): opt.set_editor_property(k, v)
    if EAL.does_asset_exist(path) and not EAL.delete_asset(path): raise RuntimeError('could not replace ' + path)
    unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh_lods(lods, path, opt); sm = unreal.load_asset(path)
    if not sm: raise RuntimeError('mesh was not created: ' + name)
    for i in range(3):  # ours are finished, so Unreal must not reduce them again. The detail repeats too often for half-precision coordinates
        r = api.get_lod_reduction_settings(sm, i)
        for k, v in dict(percent_triangles=1., percent_vertices=1., max_deviation=0.).items(): r.set_editor_property(k, v)
        api.set_lod_reduction_settings(sm, i, r); s = api.get_lod_build_settings(sm, i)
        for k, v in dict(use_full_precision_u_vs=True, generate_lightmap_u_vs=False, recompute_normals=False, recompute_tangents=True).items(): s.set_editor_property(k, v)
        api.set_lod_build_settings(sm, i, s)
    sm.set_editor_property('static_materials', [unreal.StaticMaterial(material_interface=mat, material_slot_name='Staff')])
    radius = sm.get_bounds().sphere_radius; sizes = [1.] + [min(.95 - .1 * i, 1.78 * radius / (m * 100)) for i, m in enumerate(SWITCH)]
    if not api.set_lod_screen_sizes(sm, sizes): raise RuntimeError(f'{name}: could not set its switch distances')
    box = sm.get_bounding_box(); first = want['levels'][0]; off = max(abs(a - b) for a, b in zip((box.min.x, box.min.y, box.min.z, box.max.x, box.max.y, box.max.z), first['min'] + first['max'])); built = [sm.get_num_triangles(i) for i in range(api.get_lod_count(sm))]; sets = [api.get_num_uv_channels(sm, i) for i in range(len(built))]
    said = f'{name}: triangles {built}, {sets} coordinate sets, box off by {off:.3f} cm, switches at {[round(s, 4) for s in sizes[1:]]}'; unreal.log('STAFFLOOKS ' + said)
    if off > .1 or len(built) != 3 or any(not .98 * w['triangles'] <= b <= w['triangles'] for b, w in zip(built, want['levels'])) or any(s != 4 for s in sets): raise RuntimeError('does not match its source. ' + said)
    if not EAL.save_loaded_asset(sm, False): raise RuntimeError('could not save ' + name)

api = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem) or unreal.get_default_object(unreal.StaticMeshEditorSubsystem)
for staff in WANTED:
    master = material(staff)
    for look in (*LOOKS, 'Uncommon'):
        mi = asset(staff, f'MI_{staff}_{look}', unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew()); MEL.set_material_instance_parent(mi, master); dyed = float(look == 'Uncommon'); MEL.set_material_instance_scalar_parameter_value(mi, 'Bank', dyed); MEL.update_material_instance(mi)
        if MEL.get_material_instance_scalar_parameter_value(mi, 'Bank') != dyed: raise RuntimeError(f'{staff} {look}: could not set Bank')
        EAL.save_loaded_asset(mi, False)
        if look in LOOKS: mesh(staff, look, mi, api)
    unreal.log(f'STAFFLOOKS {staff}: 3 meshes, 1 palette, 1 material with 4 instances')
unreal.log('STAFFLOOKS IMPORT OK: ' + ', '.join(WANTED))
