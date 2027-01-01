# Imports the Arc-Spear's kinetic shield and the bow's quiver into /Game/Hunt/Armory. From game/unreal: python scripts/local_runtime.py armory_import.py
# Safe to run again: it rebuilds the same assets and touches nothing outside that folder. Reads assets/armory (made by armory_build.py).
import array, json, os, struct, unreal
try: HERE = os.path.dirname(os.path.abspath(__file__))
except NameError: HERE = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), '..', 'scripts')
SRC = os.path.normpath(os.path.join(HERE, '..', 'assets', 'armory')); ROOT = '/Game/Hunt/Armory'
SWITCH = (7, 18)  # metres at which the second and third versions take over, for every piece at once
EAL = unreal.EditorAssetLibrary; MEL = unreal.MaterialEditingLibrary; MP = unreal.MaterialProperty; ST = unreal.MaterialSamplerType; OT = unreal.CustomMaterialOutputType; tools = unreal.AssetToolsHelpers.get_asset_tools()
with open(os.path.join(SRC, 'mesh', 'armory.json')) as f: TABLE = json.load(f)
if TABLE['units'] != 'cm, Unreal axes' or TABLE['slots'] != 64 or len(TABLE['pieces']) != 9: raise RuntimeError('assets/armory/mesh is not what this script expects: run armory_build.py')

def pick(kind, name):
    """An enum entry by name, however Unreal's Python splits words and digits with underscores."""
    plain = lambda s: s.replace('_', '').upper(); return getattr(kind, next(n for n in dir(kind) if plain(n) == plain(name)))

# ------------------------------------------------------------------ textures
def texture(name, compression='TC_BC7', group='TEXTUREGROUP_CHARACTER_SPECULAR', **more):
    """All three sheets are data, so none is sRGB."""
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
    """A material rebuilt from nothing each run. Wrong pins stop the import instead of leaving grey gear."""
    def __init__(s, name):
        path = f'{ROOT}/Materials/{name}'; s.name = name; s.y = 0
        if EAL.does_asset_exist(path): s.m = unreal.load_asset(path); MEL.delete_all_material_expressions(s.m)
        else: s.m = tools.create_asset(name, ROOT + '/Materials', unreal.Material, unreal.MaterialFactoryNew())
        s.m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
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
    def sent(s, name, slot): return s.node('ScalarParameter', parameter_name=name, default_value=0., use_custom_primitive_data=True, primitive_data_index=slot)  # from USeekerArmoryComponent::Light
    def out(s, a, prop):
        if not MEL.connect_material_property(a, '', prop): raise RuntimeError(f'{s.name}: could not connect {prop}')
    def done(s):
        for e in (MEL.recompile_material(s.m) or []): raise RuntimeError(f'{s.name}: {e}')
        EAL.save_loaded_asset(s.m, False); return s.m

def material():
    """One material for every piece, so shields and quivers batch across players. UV0 is the worked detail, six centimetres to a repeat. UV1 picks a
    surface from the palette and says how late a conduit fills. UV2 is baked shade and wear. scripts/armory_check.py draws the same recipe."""
    palette = texture('T_Armory_Palette', 'TC_EDITOR_ICON', 'TEXTUREGROUP_PIXELS2D', mip_gen_settings=pick(unreal.TextureMipGenSettings, 'TMGS_NoMipmaps'), filter=pick(unreal.TextureFilter, 'TF_Nearest'))
    detail, slope = texture('T_Armory_Detail'), texture('T_Armory_Slope', group='TEXTUREGROUP_CHARACTER_NORMAL_MAP'); g = Graph('M_Armory'); at, place, worn = g.uv(0), g.uv(1), g.uv(2)
    tint, mrg, grain, bare = ((g.sample(palette, g.code(2, f'return float2(P.x, {(i + .5) / 4});', P=place)), 'RGB') for i in range(4)); d, n = g.sample(detail, at), g.sample(slope, at); D = dict(D=(d, 'RGB'), M=(d, 'A'))
    charge, shield, opened, pulse = (g.sent(name, i) for i, name in enumerate(('Charge', 'Shield', 'Open', 'Pulse')))
    rub = g.code(1, 'return min(saturate(W.y) * B.r * (.35 + D.g) * 1.25, 1);', W=worn, B=bare, D=(d, 'RGB'))
    green = g.code(1, 'return B.g * (1 - R) * clamp((M * .7 + (1 - W.x) * .8 - .66) * 2, 0, .55);', B=bare, R=rub, W=worn, M=(d, 'A'))  # verdigris gathers where hands never reach
    g.out(g.code(3, '''float twist = .5 + .5 * sin(6.28318 * (U.x * 20 + U.y * 24));
float3 c = T * T;
c *= 1 + K.r * (lerp(.62, 1.2, D.r) - 1);
c *= 1 + K.g * (lerp(.74, 1.2, D.g) - 1);
c *= 1 + K.b * (lerp(.5, 1.24, D.b) - 1);
c *= 1 + B.b * (lerp(.5, 1.25, twist) - 1);
c *= .8 + .4 * M;
float3 raw = B.r < .5 ? c * 2 : (B.g > .1 ? float3(.60, .42, .24) : c * 2.4 + .05);
c = lerp(c, raw, R);
c = lerp(c, float3(.05, .15, .125), G);
c *= P.b > .01 ? .14 : 1;
return saturate(c * (.35 + .65 * W.x));''', T=tint, K=grain, B=bare, R=rub, G=green, W=worn, U=at, P=mrg, **D), MP.MP_BASE_COLOR)
    g.out(g.code(1, 'return saturate((P.r + .5 * R * (B.r > .5)) * (1 - G));', P=mrg, R=rub, B=bare, G=green), MP.MP_METALLIC)
    g.out(g.code(1, 'return clamp(P.g - .1 * R + .3 * G + (.5 - D.g) * K.g * .26 + (.5 - D.b) * K.b * .2, .12, 1);', P=mrg, R=rub, G=green, D=(d, 'RGB'), K=grain), MP.MP_ROUGHNESS)
    g.out(g.code(1, 'return W.x;', W=worn), MP.MP_AMBIENT_OCCLUSION)
    # Conduits fill outward from the hub with the charge. A caught blow runs out along them, and a Pulse Taunt's shield also catches the light at its edges.
    g.out(g.code(3, '''float fill = L.y, wave = (fill - (1 - Pulse) * 1.25) / .11;
float lit = fill < .01 ? .5 + .6 * Charge + Pulse : max(smoothstep(fill - .035, fill + .015, Charge * 1.04), .1 * Open) + .7 * Shield + 1.6 * exp(-wave * wave) * saturate(Pulse * 4);
float edge = pow(saturate(1 - abs(dot(normalize(N), C))), 3);
return (T * T * P.b * lit + float3(.05, .36, .33) * edge * .22 * Shield * W.x) * Glow;''', T=tint, P=mrg, L=place, W=worn, N=g.node('VertexNormalWS'), C=g.node('CameraVectorWS'), Charge=charge, Shield=shield, Open=opened, Pulse=pulse, Glow=g.node('ScalarParameter', parameter_name='Glow', default_value=8.)), MP.MP_EMISSIVE_COLOR)
    g.out(g.code(3, '''float2 s = float2((S.r - .5) * 2.4, 0) * K.r + float2(S.g - .5, .5 - S.b) * .5 * K.g + (A - .5) * float2(1, -1) * K.b;
return normalize(float3(s, 1));''', S=(n, 'RGB'), A=(n, 'A'), K=grain), MP.MP_NORMAL); return g.done()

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
    with open(os.path.join(SRC, 'mesh', f'{name}.lod{lod}.arm'), 'rb') as f: data = f.read()
    magic, nv, nt = struct.unpack_from('<4sII', data); want = TABLE['pieces'][name][lod]
    if magic != b'ARM1' or len(data) != 12 + nv * 48 + nt * 12 or nt != want['triangles']: raise RuntimeError(f'{name}.lod{lod}.arm does not match armory.json: run armory_build.py')
    v, t = array.array('f'), array.array('I'); v.frombytes(data[12:12 + nv * 48]); t.frombytes(data[12 + nv * 48:]); t, copies = manifold(t, nv)
    for c in copies: v.extend(v[c * 12:c * 12 + 12])
    b = unreal.GeometryScriptSimpleMeshBuffers(); rows = range(0, len(v), 12); V, V2 = unreal.Vector, unreal.Vector2D
    for key, value in dict(vertices=[V(v[i], v[i + 1], v[i + 2]) for i in rows], normals=[V(v[i + 3], v[i + 4], v[i + 5]) for i in rows], uv0=[V2(v[i + 6], v[i + 7]) for i in rows], uv1=[V2(v[i + 8], v[i + 9]) for i in rows],
        uv2=[V2(v[i + 10], v[i + 11]) for i in rows], triangles=[unreal.IntVector(t[i], t[i + 1], t[i + 2]) for i in range(0, len(t), 3)]).items(): b.set_editor_property(key, value)
    dm = unreal.DynamicMesh(); unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(dm, b, 0); kept = dm.get_triangle_count()
    if kept != nt: raise RuntimeError(f'{name} level {lod}: Unreal kept {kept} of {nt} triangles')
    return dm

def mesh(name, mat, api):
    want = TABLE['pieces'][name]; lods = [level(name, i) for i in range(len(want))]; asset = 'SM_Armory_' + name; path = f'{ROOT}/Meshes/{asset}'; opt = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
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
    sm.set_editor_property('static_materials', [unreal.StaticMaterial(material_interface=mat, material_slot_name='Armory')])
    radius = sm.get_bounds().sphere_radius; sizes = [1.] + [min(.95 - .1 * i, 1.78 * radius / (m * 100)) for i, m in enumerate(SWITCH)]
    if not api.set_lod_screen_sizes(sm, sizes): raise RuntimeError(f'{asset}: could not set its switch distances')
    box = sm.get_bounding_box(); off = max(abs(a - b) for a, b in zip((box.min.x, box.min.y, box.min.z, box.max.x, box.max.y, box.max.z), want[0]['min'] + want[0]['max'])); built = [sm.get_num_triangles(i) for i in range(api.get_lod_count(sm))]; sheets = [api.get_num_uv_channels(sm, i) for i in range(len(built))]
    said = f'{asset}: triangles {built}, {sheets} coordinate sets, box off by {off:.3f} cm, switches at {[round(s, 4) for s in sizes[1:]]}'; unreal.log('ARMORY ' + said)
    kept = [api.get_lod_reduction_settings(sm, i).get_editor_property(k) for i in range(len(built)) for k in ('percent_triangles', 'percent_vertices')]
    if min(kept) < .9999: raise RuntimeError(f'{asset}: Unreal still reduces a level by itself, {kept}')
    if off > .1 or len(built) != len(want) or any(not .98 * w['triangles'] <= b <= w['triangles'] for b, w in zip(built, want)) or any(s != 3 for s in sheets): raise RuntimeError('does not match its source. ' + said)
    if not EAL.save_loaded_asset(sm, False): raise RuntimeError('could not save ' + asset)
    return built

mat = material(); api = unreal.get_editor_subsystem(unreal.StaticMeshEditorSubsystem) or unreal.get_default_object(unreal.StaticMeshEditorSubsystem)
counts = {name: mesh(name, mat, api) for name in TABLE['pieces']}
unreal.log(f'ARMORY IMPORT OK: {len(counts)} meshes, {[sum(c[i] for c in counts.values()) for i in range(3)]} triangles by level, source {TABLE["sha256"][:12]}')
