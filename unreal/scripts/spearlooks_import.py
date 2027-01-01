# Imports the looks of the Arc-Spear into /Game/Hunt/ArcSpear: three meshes, and a fourth finish for Uncommon on the common one. From game/unreal: python scripts/local_runtime.py spearlooks_import.py
# Safe to run again: it rebuilds the same assets and touches nothing outside that folder. Reads assets/arcspear (made by spearlooks_build.py).
# CalyxGearLooks.cpp picks one by the item's quality. The names are the convention in art/README.md.
# Another weapon with the same kind of files can borrow this script by setting KIT first, as bowlooks_import.py does.
import array, hashlib, json, os, struct, unreal
KIT = globals().get('KIT') or dict(name='ArcSpear', folder='arcspear', slot='Spear', build='spearlooks_build.py', dye=(.032, .115, .040))
try: HERE = os.path.dirname(os.path.abspath(__file__))
except NameError: HERE = os.path.normpath(os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), '..', 'scripts'))
SRC = os.path.normpath(os.path.join(HERE, '..', 'assets', KIT['folder'])); NAME = KIT['name']; ROOT = '/Game/Hunt/' + NAME; LOOKS = ('Common', 'Rare', 'Epic')
SWITCH = (7, 18)  # metres at which the second and third versions take over, as for the other weapons
STRIDE = 8
EAL = unreal.EditorAssetLibrary; MEL = unreal.MaterialEditingLibrary; MP = unreal.MaterialProperty; ST = unreal.MaterialSamplerType; tools = unreal.AssetToolsHelpers.get_asset_tools()
TABLE = {}
for k in LOOKS:
    with open(os.path.join(SRC, 'mesh', k + '.json')) as f: TABLE[k] = json.load(f)
    if TABLE[k]['units'] != 'cm, Unreal axes' or TABLE[k]['stride'] != STRIDE or len(TABLE[k]['levels']) != 3: raise RuntimeError(k + '.json is not what this script expects: run ' + KIT['build'])

def pick(kind, name):
    """An enum entry by name, however Unreal's Python splits words and digits with underscores."""
    plain = lambda s: s.replace('_', '').upper(); return getattr(kind, next(n for n in dir(kind) if plain(n) == plain(name)))

KINDS = dict(Color=('TC_BC7', True, 'TEXTUREGROUP_CHARACTER'), Surface=('TC_BC7', False, 'TEXTUREGROUP_CHARACTER_SPECULAR'), Normal=('TC_NORMALMAP', False, 'TEXTUREGROUP_CHARACTER_NORMAL_MAP'))
def texture(look, kind):
    name = f'T_{NAME}_{look}_{kind}'; path = os.path.join(SRC, 'tex', name + '.png'); compression, srgb, group = KINDS[kind]
    if not os.path.isfile(path): raise RuntimeError('missing ' + path)
    task = unreal.AssetImportTask()
    for k, v in dict(filename=path, destination_path=ROOT + '/Textures', destination_name=name, automated=True, replace_existing=True, save=False, factory=unreal.TextureFactory()).items(): task.set_editor_property(k, v)
    tools.import_asset_tasks([task]); t = unreal.load_asset(f'{ROOT}/Textures/{name}')
    if not t: raise RuntimeError('texture did not import: ' + name)
    for k, v in dict(srgb=srgb, flip_green_channel=False, max_texture_size=1024, compression_settings=pick(unreal.TextureCompressionSettings, compression), lod_group=pick(unreal.TextureGroup, group)).items(): t.set_editor_property(k, v)
    EAL.save_loaded_asset(t, False); return t

def asset(name, kind, factory):
    path = f'{ROOT}/Materials/{name}'; return unreal.load_asset(path) if EAL.does_asset_exist(path) else tools.create_asset(name, ROOT + '/Materials', kind, factory)

def material(first):
    """Colour with the light's mask in its alpha, a sheet of shade, roughness and metal, and a normal map. One material, a set of sheets for each look."""
    m = asset('M_' + NAME, unreal.Material, unreal.MaterialFactoryNew()); MEL.delete_all_material_expressions(m); m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    def node(kind, y, **props):
        e = MEL.create_material_expression(m, getattr(unreal, 'MaterialExpression' + kind), -700, y)
        for k, v in props.items(): e.set_editor_property(k, v)
        return e
    def link(a, out, b, pin):
        if not MEL.connect_material_expressions(a, out, b, pin): raise RuntimeError(f'{out} does not fit {pin}')
    def put(a, out, prop):
        if not MEL.connect_material_property(a, out, prop): raise RuntimeError(f'could not connect {prop}')
    s = {k: node('TextureSampleParameter2D', i * 300, parameter_name=k, texture=first[k], sampler_type=(ST.SAMPLERTYPE_COLOR, ST.SAMPLERTYPE_LINEAR_COLOR, ST.SAMPLERTYPE_NORMAL)[i]) for i, k in enumerate(KINDS)}
    # The dye replaces the hue under the mask and keeps the painted light and dark. Its alpha turns it on, for the uncommon finish only.
    dye = node('VectorParameter', 1250, parameter_name='Dye', default_value=unreal.LinearColor(0, 0, 0, 0)); grey = node('Desaturation', 1350); full = node('Constant', 1400, r=1.); link(s['Color'], 'RGB', grey, ''); link(full, '', grey, 'Fraction')
    lift = node('Multiply', 1450, const_b=4.); link(grey, '', lift, 'A'); floor = node('Add', 1500, const_b=.35); link(lift, '', floor, 'A'); wool = node('Multiply', 1550); link(floor, '', wool, 'A'); link(dye, '', wool, 'B')
    off = node('OneMinus', 1600); link(s['Surface'], 'A', off, ''); much = node('Multiply', 1650); link(off, '', much, 'A'); link(dye, 'A', much, 'B'); blend = node('LinearInterpolate', 1700); link(s['Color'], 'RGB', blend, 'A'); link(wool, '', blend, 'B'); link(much, '', blend, 'Alpha')
    put(blend, '', MP.MP_BASE_COLOR); put(s['Surface'], 'R', MP.MP_AMBIENT_OCCLUSION); put(s['Surface'], 'G', MP.MP_ROUGHNESS); put(s['Surface'], 'B', MP.MP_METALLIC); put(s['Normal'], 'RGB', MP.MP_NORMAL)
    a, b, glow = node('Multiply', 900), node('Multiply', 1000), node('ScalarParameter', 1100, parameter_name='Glow', default_value=6.)
    link(s['Color'], 'RGB', a, 'A'); link(s['Color'], 'A', a, 'B'); link(a, '', b, 'A'); link(glow, '', b, 'B'); put(b, '', MP.MP_EMISSIVE_COLOR)
    for e in (MEL.recompile_material(m) or []): raise RuntimeError(f'M_{NAME}: {e}')
    EAL.save_loaded_asset(m, False); return m

def manifold(t, n):
    """Unreal's mesh type drops a triangle whose edge already has two owners, or that repeats an earlier one. Such a triangle gets its own copies of its corners."""
    edges, seen, copies, out = {}, set(), [], []
    for i in range(0, len(t), 3):
        a, b, c = t[i], t[i + 1], t[i + 2]; es = [(min(p), max(p)) for p in ((a, b), (b, c), (a, c))]; key = tuple(sorted((a, b, c)))
        if key in seen or any(edges.get(e, 0) > 1 for e in es): out += (n + len(copies), n + len(copies) + 1, n + len(copies) + 2); copies += (a, b, c); continue
        seen.add(key); out += (a, b, c)
        for e in es: edges[e] = edges.get(e, 0) + 1
    return out, copies

def level(look, lod):
    with open(os.path.join(SRC, 'mesh', f'{look}.lod{lod}.imp'), 'rb') as f: data = f.read()
    magic, nv, nt = struct.unpack_from('<4sII', data); want = TABLE[look]['levels'][lod]
    if magic != b'SPR1' or nt != want['triangles'] or hashlib.sha256(data).hexdigest() != want['sha256']: raise RuntimeError(f'{look}.lod{lod}.imp does not match its table: run ' + KIT['build'])
    v, t = array.array('f'), array.array('I'); cut = 12 + nv * STRIDE * 4; v.frombytes(data[12:cut]); t.frombytes(data[cut:]); t, copies = manifold(t, nv)
    for c in copies: v.extend(v[c * STRIDE:c * STRIDE + STRIDE])
    b = unreal.GeometryScriptSimpleMeshBuffers(); rows = range(0, len(v), STRIDE); V = unreal.Vector
    for key, value in dict(vertices=[V(v[i], v[i + 1], v[i + 2]) for i in rows], normals=[V(v[i + 3], v[i + 4], v[i + 5]) for i in rows], uv0=[unreal.Vector2D(v[i + 6], v[i + 7]) for i in rows],
        triangles=[unreal.IntVector(t[i], t[i + 1], t[i + 2]) for i in range(0, len(t), 3)]).items(): b.set_editor_property(key, value)
    dm = unreal.DynamicMesh(); unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(dm, b, 0); kept = dm.get_triangle_count()
    if kept != nt: raise RuntimeError(f'{look} level {lod}: Unreal kept {kept} of {nt} triangles')
    return dm

def mesh(look, mat, api):
    want = TABLE[look]['levels']; lods = [level(look, i) for i in range(3)]; name = f'SM_{NAME}_{look}'; path = f'{ROOT}/Meshes/{name}'; opt = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
    # No collision, like the present spear: the server works out every blow from the weapon data.
    for k, v in dict(enable_collision=False, enable_recompute_normals=False, enable_recompute_tangents=True, enable_nanite=False).items(): opt.set_editor_property(k, v)
    if EAL.does_asset_exist(path) and not EAL.delete_asset(path): raise RuntimeError('could not replace ' + path)
    unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh_lods(lods, path, opt); sm = unreal.load_asset(path)
    if not sm: raise RuntimeError('mesh was not created: ' + name)
    for i in range(3): # ours are finished, so Unreal must not reduce them again
        r = api.get_lod_reduction_settings(sm, i)
        for k, v in dict(percent_triangles=1., percent_vertices=1., max_deviation=0.).items(): r.set_editor_property(k, v)
        api.set_lod_reduction_settings(sm, i, r); s = api.get_lod_build_settings(sm, i)
        for k, v in dict(generate_lightmap_u_vs=False, recompute_normals=False, recompute_tangents=True).items(): s.set_editor_property(k, v)
        api.set_lod_build_settings(sm, i, s)
    sm.set_editor_property('static_materials', [unreal.StaticMaterial(material_interface=mat, material_slot_name=KIT['slot'])])
    radius = sm.get_bounds().sphere_radius; sizes = [1.] + [min(.95 - .1 * i, 1.78 * radius / (m * 100)) for i, m in enumerate(SWITCH)]
    if not api.set_lod_screen_sizes(sm, sizes): raise RuntimeError(f'{name}: could not set its switch distances')
    box = sm.get_bounding_box(); off = max(abs(a - b) for a, b in zip((box.min.x, box.min.y, box.min.z, box.max.x, box.max.y, box.max.z), want[0]['min'] + want[0]['max'])); built = [sm.get_num_triangles(i) for i in range(api.get_lod_count(sm))]
    said = f'{name}: triangles {built}, box off by {off:.3f} cm, switches at {[round(s, 4) for s in sizes[1:]]}'; unreal.log('SPEARLOOKS ' + said)
    if off > .1 or len(built) != 3 or any(not .97 * w['triangles'] <= b <= w['triangles'] for b, w in zip(built, want)): raise RuntimeError('does not match its source. ' + said)
    if not EAL.save_loaded_asset(sm, False): raise RuntimeError('could not save ' + name)

sheets = {look: {kind: texture(look, kind) for kind in KINDS} for look in LOOKS}; master = material(sheets['Common'])
api = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem) or unreal.get_default_object(unreal.StaticMeshEditorSubsystem)
for look in LOOKS:
    mi = asset(f'MI_{NAME}_{look}', unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew()); MEL.set_material_instance_parent(mi, master)
    for kind, t in sheets[look].items():
        if not MEL.set_material_instance_texture_parameter_value(mi, kind, t) and MEL.get_material_instance_texture_parameter_value(mi, kind) != t: raise RuntimeError(f'{look}: could not set {kind}')
    MEL.update_material_instance(mi); EAL.save_loaded_asset(mi, False); mesh(look, mi, api)
mi = asset(f'MI_{NAME}_Uncommon', unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew()); MEL.set_material_instance_parent(mi, master) # the common sheets, dyed green
for kind, t in sheets['Common'].items(): MEL.set_material_instance_texture_parameter_value(mi, kind, t)
MEL.set_material_instance_vector_parameter_value(mi, 'Dye', unreal.LinearColor(*KIT['dye'], 1)); MEL.update_material_instance(mi)
if MEL.get_material_instance_vector_parameter_value(mi, 'Dye').a != 1: raise RuntimeError('Uncommon: could not set Dye')
EAL.save_loaded_asset(mi, False)
unreal.log('SPEARLOOKS IMPORT OK: 3 meshes, 9 textures, 1 material with 4 instances')
