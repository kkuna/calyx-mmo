# Imports the Shock-Maul, the Elemental Sling and the Mender's Staff into /Game/Hunt/Implements. From game/unreal: python scripts/local_runtime.py implements_import.py
# Safe to run again: it rebuilds the same assets and touches nothing outside that folder. Reads assets/implements (made by implements_build.py).
# Run armory_import.py first: the weapons share its worn-detail and slope sheets.
import array, json, os, struct, sys, unreal
try: HERE = os.path.dirname(os.path.abspath(__file__))
except NameError: HERE = os.path.normpath(os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), '..', 'scripts'))
if HERE not in sys.path: sys.path.insert(0, HERE)
sys.modules.pop('implements_shader', None)  # an open editor would keep the last run's text
import implements_shader as hlsl
SRC = os.path.normpath(os.path.join(HERE, '..', 'assets', 'implements')); ROOT = '/Game/Hunt/Implements'; SHARED = '/Game/Hunt/Armory/Textures/'
SWITCH = (7, 18)  # metres at which the second and third versions take over
STRIDE = 14
EAL = unreal.EditorAssetLibrary; MEL = unreal.MaterialEditingLibrary; MP = unreal.MaterialProperty; ST = unreal.MaterialSamplerType; OT = unreal.CustomMaterialOutputType; FROM = unreal.MaterialVectorCoordTransformSource; TO = unreal.MaterialVectorCoordTransform; tools = unreal.AssetToolsHelpers.get_asset_tools()
with open(os.path.join(SRC, 'mesh', 'implements.json')) as f: TABLE = json.load(f)
if TABLE['units'] != 'cm, Unreal axes' or TABLE['slots'] != 64 or TABLE['stride'] != STRIDE or list(TABLE['pieces']) != ['Maul', 'Sling', 'Mender'] or TABLE['pieces']['Mender']['pivot'] != hlsl.PIVOT: raise RuntimeError('assets/implements/mesh is not what this script expects: run implements_build.py')
for name in ('T_Armory_Detail', 'T_Armory_Slope'):
    if not EAL.does_asset_exist(SHARED + name): raise RuntimeError(SHARED + name + ' is missing: run armory_import.py first')

def pick(kind, name):
    """An enum entry by name, however Unreal's Python splits words and digits with underscores."""
    plain = lambda s: s.replace('_', '').upper(); return getattr(kind, next(n for n in dir(kind) if plain(n) == plain(name)))

# ------------------------------------------------------------------ textures
def texture(name, compression='TC_BC7', group='TEXTUREGROUP_CHARACTER_SPECULAR', **more):
    """Both sheets are data, so neither is sRGB."""
    path = os.path.join(SRC, 'tex', name + '.png')
    if not os.path.isfile(path): raise RuntimeError('missing ' + path)
    task = unreal.AssetImportTask()
    for k, v in dict(filename=path, destination_path=ROOT + '/Textures', destination_name=name, automated=True, replace_existing=True, save=False, factory=unreal.TextureFactory()).items(): task.set_editor_property(k, v)
    tools.import_asset_tasks([task]); t = unreal.load_asset(f'{ROOT}/Textures/{name}')
    if not t: raise RuntimeError('texture did not import: ' + name)
    for k, v in dict(srgb=False, flip_green_channel=False, compression_settings=pick(unreal.TextureCompressionSettings, compression), lod_group=pick(unreal.TextureGroup, group), **more).items(): t.set_editor_property(k, v)
    EAL.save_loaded_asset(t, False); return t

# ------------------------------------------------------------------ material
class Graph:
    """A material rebuilt from nothing each run. Wrong pins stop the import instead of leaving a grey weapon."""
    def __init__(s, name):
        path = f'{ROOT}/Materials/{name}'; s.name = name; s.y = 0
        if EAL.does_asset_exist(path): s.m = unreal.load_asset(path); MEL.delete_all_material_expressions(s.m)
        else: s.m = tools.create_asset(name, ROOT + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
        for k, v in dict(shading_model=unreal.MaterialShadingModel.MSM_DEFAULT_LIT, tangent_space_normal=False).items(): s.m.set_editor_property(k, v)
    def node(s, kind, **props):
        e = MEL.create_material_expression(s.m, getattr(unreal, 'MaterialExpression' + kind), -900, s.y); s.y += 130
        for k, v in props.items(): e.set_editor_property(k, v)
        return e
    def link(s, a, e, pin=''):
        src, out = a if isinstance(a, tuple) else (a, '')
        if not MEL.connect_material_expressions(src, out, e, pin): raise RuntimeError(f'{s.name}: {type(src).__name__}.{out} does not fit {type(e).__name__}.{pin}')
    def code(s, width, hlsl, **ins):
        """One small HLSL expression. Names in ins become its variables."""
        e = s.node('Custom', output_type=getattr(OT, f'CMOT_FLOAT{width}'), code=hlsl, description=s.name); pins = []
        for k in ins: c = unreal.CustomInput(); c.set_editor_property('input_name', k); pins.append(c)
        e.set_editor_property('inputs', pins)
        for k, v in ins.items(): s.link(v, e, k)
        return e
    def sample(s, t, uv):
        e = s.node('TextureSample', texture=t, sampler_type=ST.SAMPLERTYPE_LINEAR_COLOR); pins = [str(x) for x in MEL.get_material_expression_input_names(e)]; s.link(uv, e, next((p for p in pins if p in ('UVs', 'Coordinates')), pins[0])); return e
    def uv(s, i): return s.node('TextureCoordinate', coordinate_index=i)
    def sent(s, name, slot): return s.node('ScalarParameter', parameter_name=name, default_value=0., use_custom_primitive_data=True, primitive_data_index=slot)  # from USeekerImplementsComponent::Send
    def out(s, a, prop):
        if not MEL.connect_material_property(a, '', prop): raise RuntimeError(f'{s.name}: could not connect {prop}')
    def done(s):
        for e in (MEL.recompile_material(s.m) or []): raise RuntimeError(f'{s.name}: {e}')
        EAL.save_loaded_asset(s.m, False); return s.m

def material():
    """One material and one draw for each weapon. UV0 is the worked detail, six centimetres to a repeat. UV1 picks a surface from the palette and says how
    late a light fills, or how hot metal has been. UV2 is baked shade and wear. UV3 names the joint a part moves on and how far. Text in implements_shader.py."""
    palette = texture('T_Implements_Palette', 'TC_EDITOR_ICON', 'TEXTUREGROUP_PIXELS2D', mip_gen_settings=pick(unreal.TextureMipGenSettings, 'TMGS_NoMipmaps'), filter=pick(unreal.TextureFilter, 'TF_Nearest')); craft = texture('T_Implements_Craft')
    g = Graph('M_Implements'); at, place, worn, joint = (g.uv(i) for i in range(4)); all4 = lambda t, uv: (g.sample(t, uv), 'RGBA'); I = dict(W=worn, L=place, U=at, J=joint)
    for i, k in enumerate('TPKB'): I[k] = all4(palette, g.code(2, f'return float2(P.x, {(i + .5) / 4});', P=place))
    for k, t in dict(D=unreal.load_asset(SHARED + 'T_Armory_Detail'), S=unreal.load_asset(SHARED + 'T_Armory_Slope'), C=craft).items(): I[k] = all4(t, at)
    for i, k in enumerate(hlsl.SLOTS): I[k] = g.sent(k, i)
    I['Glow'] = g.node('ScalarParameter', parameter_name='Glow', default_value=8.)
    def run(name, **more): width, pins = hlsl.CODES[name]; return g.code(width, getattr(hlsl, name), **{k: more.get(k, I.get(k)) for k in pins})
    def turned(a, source, target): e = g.node('Transform', transform_source_type=source, transform_type=target); g.link(a, e); return e
    I['R'] = run('RUB'); I['G'] = run('GREEN')
    g.out(run('COLOUR'), MP.MP_BASE_COLOR); g.out(run('METAL'), MP.MP_METALLIC); g.out(run('ROUGH'), MP.MP_ROUGHNESS); g.out(g.code(1, 'return W.x;', W=worn), MP.MP_AMBIENT_OCCLUSION)
    # Light and shadow have to follow a turned leaf, so its normal turns with it on the way from the surface to the world.
    g.out(turned(run('TURN', A=turned(run('BUMP'), FROM.TRANSFORMSOURCE_TANGENT, TO.TRANSFORM_LOCAL)), FROM.TRANSFORMSOURCE_LOCAL, TO.TRANSFORM_WORLD), MP.MP_NORMAL)
    g.out(run('GLOW', N=g.node('PixelNormalWS'), V=g.node('CameraVectorWS')), MP.MP_EMISSIVE_COLOR)
    # The last frame's joint goes in beside this one's, so motion blur and temporal upscaling see the part move.
    here = g.node('LocalPosition', included_offsets=pick(unreal.PositionIncludedOffsets, 'EXCLUDE_OFFSETS')); both = g.node('PreviousFrameSwitch'); g.link(run('MOVE', A=here), both, 'Current Frame'); g.link(run('MOVE', A=here, Move=I['MovePrev']), both, 'Previous Frame')
    g.out(turned(both, FROM.TRANSFORMSOURCE_LOCAL, TO.TRANSFORM_WORLD), MP.MP_WORLD_POSITION_OFFSET); return g.done()

# ------------------------------------------------------------------ meshes
def manifold(t, n):
    """Unreal's mesh type drops a triangle whose edge already has two owners, or that repeats an earlier one.
    Such a triangle gets its own copies of its three corners. Returns the new indices and the source vertex of each copy."""
    edges, seen, copies, out = {}, set(), [], []
    for i in range(0, len(t), 3):
        a, b, c = t[i], t[i + 1], t[i + 2]; es = [(a, b) if a < b else (b, a), (b, c) if b < c else (c, b), (a, c) if a < c else (c, a)]; key = tuple(sorted((a, b, c)))
        if key in seen or any(edges.get(e, 0) > 1 for e in es):
            out += (n + len(copies), n + len(copies) + 1, n + len(copies) + 2); copies += (a, b, c); continue
        seen.add(key); out += (a, b, c)
        for e in es: edges[e] = edges.get(e, 0) + 1
    return out, copies

def level(name, lod):
    with open(os.path.join(SRC, 'mesh', f'{name}.lod{lod}.imp'), 'rb') as f: data = f.read()
    magic, nv, nt = struct.unpack_from('<4sII', data); want = TABLE['pieces'][name]['levels'][lod]
    if magic != b'IMP1' or len(data) != 12 + nv * STRIDE * 4 + nt * 12 or nt != want['triangles']: raise RuntimeError(f'{name}.lod{lod}.imp does not match implements.json: run implements_build.py')
    v, t = array.array('f'), array.array('I'); v.frombytes(data[12:12 + nv * STRIDE * 4]); t.frombytes(data[12 + nv * STRIDE * 4:]); t, copies = manifold(t, nv)
    for c in copies: v.extend(v[c * STRIDE:c * STRIDE + STRIDE])
    b = unreal.GeometryScriptSimpleMeshBuffers(); rows = range(0, len(v), STRIDE); V, V2 = unreal.Vector, unreal.Vector2D
    for key, value in dict(vertices=[V(v[i], v[i + 1], v[i + 2]) for i in rows], normals=[V(v[i + 3], v[i + 4], v[i + 5]) for i in rows], uv0=[V2(v[i + 6], v[i + 7]) for i in rows], uv1=[V2(v[i + 8], v[i + 9]) for i in rows],
        uv2=[V2(v[i + 10], v[i + 11]) for i in rows], uv3=[V2(v[i + 12], v[i + 13]) for i in rows], triangles=[unreal.IntVector(t[i], t[i + 1], t[i + 2]) for i in range(0, len(t), 3)]).items(): b.set_editor_property(key, value)
    dm = unreal.DynamicMesh(); unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(dm, b, 0); kept = dm.get_triangle_count()
    if kept != nt: raise RuntimeError(f'{name} level {lod}: Unreal kept {kept} of {nt} triangles')
    return dm

def mesh(name, mat, api):
    want = TABLE['pieces'][name]['levels']; lods = [level(name, i) for i in range(len(want))]; asset = 'SM_Implement_' + name; path = f'{ROOT}/Meshes/{asset}'; opt = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
    for k, v in dict(enable_collision=False, enable_recompute_normals=False, enable_recompute_tangents=True, enable_nanite=False).items(): opt.set_editor_property(k, v)
    if EAL.does_asset_exist(path) and not EAL.delete_asset(path): raise RuntimeError('could not replace ' + path)
    unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh_lods(lods, path, opt); sm = unreal.load_asset(path)
    if not sm: raise RuntimeError('mesh was not created: ' + asset)
    for i in range(len(want)):
        # Unreal marks every level after the first for its own reduction, to 1/2, 1/4 and so on of the first, which would replace ours. Ours are finished.
        r = api.get_lod_reduction_settings(sm, i)
        for k, v in dict(percent_triangles=1., percent_vertices=1., max_deviation=0.).items(): r.set_editor_property(k, v)
        api.set_lod_reduction_settings(sm, i, r)
        # The detail repeats several times over, too often for half-precision coordinates.
        s = api.get_lod_build_settings(sm, i)
        for k, v in dict(use_full_precision_u_vs=True, generate_lightmap_u_vs=False, recompute_normals=False, recompute_tangents=True).items(): s.set_editor_property(k, v)
        api.set_lod_build_settings(sm, i, s)
    sm.set_editor_property('static_materials', [unreal.StaticMaterial(material_interface=mat, material_slot_name='Implement')])
    radius = sm.get_bounds().sphere_radius; sizes = [1.] + [min(.95 - .1 * i, 1.78 * radius / (m * 100)) for i, m in enumerate(SWITCH)]
    if not api.set_lod_screen_sizes(sm, sizes): raise RuntimeError(f'{asset}: could not set its switch distances')
    box = sm.get_bounding_box(); off = max(abs(a - b) for a, b in zip((box.min.x, box.min.y, box.min.z, box.max.x, box.max.y, box.max.z), want[0]['min'] + want[0]['max'])); built = [sm.get_num_triangles(i) for i in range(api.get_lod_count(sm))]; sheets = [api.get_num_uv_channels(sm, i) for i in range(len(built))]
    said = f'{asset}: triangles {built}, {sheets} coordinate sets, box off by {off:.3f} cm, switches at {[round(s, 4) for s in sizes[1:]]}'; unreal.log('IMPLEMENTS ' + said)
    kept = [api.get_lod_reduction_settings(sm, i).get_editor_property(k) for i in range(len(built)) for k in ('percent_triangles', 'percent_vertices')]
    if min(kept) < .9999: raise RuntimeError(f'{asset}: Unreal still reduces a level by itself, {kept}')
    if off > .1 or len(built) != len(want) or any(not .98 * w['triangles'] <= b <= w['triangles'] for b, w in zip(built, want)) or any(s != 4 for s in sheets): raise RuntimeError('does not match its source. ' + said)
    if not EAL.save_loaded_asset(sm, False): raise RuntimeError('could not save ' + asset)
    return built

mat = material(); api = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem) or unreal.get_default_object(unreal.StaticMeshEditorSubsystem)
counts = {name: mesh(name, mat, api) for name in TABLE['pieces']}
unreal.log(f'IMPLEMENTS IMPORT OK: {len(counts)} meshes, {[sum(c[i] for c in counts.values()) for i in range(3)]} triangles by level, source {" ".join(p["sha256"][:12] for p in TABLE["pieces"].values())}')
