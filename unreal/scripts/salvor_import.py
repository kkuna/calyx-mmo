# Imports the salvor's helm and pauldrons into /Game/Hunt/Salvor, beside the wardrobe. Runs inside the Unreal 5.9 editor or its Python commandlet.
# Safe to run again: it updates the same assets. Needs assets/salvor/import/ from salvor_build.py and Epic's Manny mesh. CalyxGearLooks.cpp puts them on for a Rare or Epic visor and cuirass.
import json, os, unreal
try: HERE = os.path.dirname(os.path.abspath(__file__))
except NameError: HERE = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), '..', 'scripts')
SRC = os.path.normpath(os.path.join(HERE, '..', 'assets', 'salvor', 'import')); ROOT = '/Game/Hunt/Salvor'; MANNY = '/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple'
SIZES = (.2, .07)   # her body's share of the screen below which each lower level takes over. The first is the wardrobe's own
EAL = unreal.EditorAssetLibrary; MEL = unreal.MaterialEditingLibrary; MP = unreal.MaterialProperty; ST = unreal.MaterialSamplerType; tools = unreal.AssetToolsHelpers.get_asset_tools()
with open(os.path.join(SRC, 'salvor.json')) as f: TABLE = json.load(f)['meshes']

def pick(kind, name):
    """An enum entry by name, however Unreal's Python splits words and digits with underscores."""
    plain = lambda s: s.replace('_', '').upper(); return getattr(kind, next(n for n in dir(kind) if plain(n) == plain(name)))
def run(file, name, factory, options=None):
    path = os.path.join(SRC, file)
    if not os.path.isfile(path): raise RuntimeError('missing ' + path)
    t = unreal.AssetImportTask()
    for k, v in dict(filename=path, destination_path=ROOT, destination_name=name, automated=True, replace_existing=True, save=False, factory=factory).items(): t.set_editor_property(k, v)
    if options: t.set_editor_property('options', options)
    tools.import_asset_tasks([t]); a = unreal.load_asset(f'{ROOT}/{name}')
    if not a: raise RuntimeError('import failed: ' + file)
    return a
def texture(name, colour, compression, group):
    t = run(name + '.png', name, unreal.TextureFactory())
    for k, v in dict(srgb=colour, flip_green_channel=False, compression_settings=pick(unreal.TextureCompressionSettings, compression), lod_group=pick(unreal.TextureGroup, group)).items(): t.set_editor_property(k, v)
    EAL.save_loaded_asset(t, False); return t

def metal():
    """One surface for both pieces: colour, occlusion with roughness and metal, slopes. Parameters recolour the cord, the glaze and the copper for a better finish; at rest they change nothing."""
    path = f'{ROOT}/M_Salvor'
    if EAL.does_asset_exist(path): m = unreal.load_asset(path); MEL.delete_all_material_expressions(m)
    else: m = tools.create_asset('M_Salvor', ROOT, unreal.Material, unreal.MaterialFactoryNew())
    sheets = (texture('T_Salvor_BaseColor', True, 'TC_DEFAULT', 'TEXTUREGROUP_CHARACTER'), ST.SAMPLERTYPE_COLOR), (texture('T_Salvor_ORM', False, 'TC_MASKS', 'TEXTUREGROUP_CHARACTER_SPECULAR'), ST.SAMPLERTYPE_MASKS), (texture('T_Salvor_Normal', False, 'TC_NORMALMAP', 'TEXTUREGROUP_CHARACTER_NORMAL_MAP'), ST.SAMPLERTYPE_NORMAL)
    m.set_editor_property('used_with_skeletal_mesh', True); m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_DEFAULT_LIT); nodes = []
    for i, (t, kind) in enumerate(sheets):
        e = MEL.create_material_expression(m, unreal.MaterialExpressionTextureSample, -500, i * 280); e.set_editor_property('texture', t); e.set_editor_property('sampler_type', kind); nodes.append(e)
    c, o, n = nodes
    def node(kind, x, y, **props):
        e = MEL.create_material_expression(m, getattr(unreal, 'MaterialExpression' + kind), x, y)
        for k, v in props.items(): e.set_editor_property(k, v)
        return e
    def code(text, out, y, **pins):
        ins = []
        for k in pins: i = unreal.CustomInput(); i.set_editor_property('input_name', k); ins.append(i)
        e = node('Custom', 300, y, code=text, output_type=out, inputs=ins)
        for k, (src, pin) in pins.items():
            if not MEL.connect_material_expressions(src, pin, e, k): raise RuntimeError(f'M_Salvor: {k} does not fit')
        return e
    F3, F1 = unreal.CustomMaterialOutputType.CMOT_FLOAT3, unreal.CustomMaterialOutputType.CMOT_FLOAT1; uv = node('TextureCoordinate', -500, 900)
    dye, glaze, gilt = (node('VectorParameter', -500, 1000 + 180 * i, parameter_name=k, default_value=unreal.LinearColor(0, 0, 0, 0)) for i, k in enumerate(('Cord', 'Glaze', 'Gilt')))
    # Which part a texel belongs to, from what is painted there. The cord has a strip of the sheet to itself (salvor_build.py, CORD). x cord, y glazed ceramic, z copper. The metal sheet calls the brightest ceramic half metal, so brightness and hue decide
    part = code("""float cord = step(UV.y, 0.0672) * step(0.0345, UV.y); float light = dot(C, float3(.2126, .7152, .0722));
float glaze = (1 - cord) * smoothstep(.30, .42, light) * (1 - smoothstep(.50, .65, (C.r - C.b) / max(C.r, .01))); float copper = (1 - cord - glaze) * S.b * smoothstep(.06, .18, C.r - C.b);
return float3(cord, glaze, copper);""", F3, 900, UV=(uv, ''), C=(c, 'RGB'), S=(o, 'RGB'))
    colour = code("""float light = dot(C, float3(.2126, .7152, .0722));
float3 x = lerp(C, Cord.rgb * (.3 + 2.6 * light), P.x * Cord.a); x = lerp(x, Glaze.rgb * (.15 + 1.6 * light * light), P.y * Glaze.a); return lerp(x, Gilt.rgb * (.55 + 1.2 * light), P.z * Gilt.a);""", F3, 0, C=(c, 'RGB'), P=(part, ''), Cord=(dye, 'RGBA'), Glaze=(glaze, 'RGBA'), Gilt=(gilt, 'RGBA'))
    rough = code('return lerp(S.g, max(.22, S.g * .6), saturate(P.y * Glaze.a + P.z * Gilt.a));', F1, 300, S=(o, 'RGB'), P=(part, ''), Glaze=(glaze, 'RGBA'), Gilt=(gilt, 'RGBA'))
    steel = code('return S.b * (1 - P.y * Glaze.a);', F1, 450, S=(o, 'RGB'), P=(part, ''), Glaze=(glaze, 'RGBA'))
    for e, pin, prop in ((colour, '', MP.MP_BASE_COLOR), (o, 'R', MP.MP_AMBIENT_OCCLUSION), (rough, '', MP.MP_ROUGHNESS), (steel, '', MP.MP_METALLIC), (n, 'RGB', MP.MP_NORMAL)):
        if not MEL.connect_material_property(e, pin, prop): raise RuntimeError(f'M_Salvor: could not connect {prop}')
    for e in (MEL.recompile_material(m) or []): raise RuntimeError(f'M_Salvor: {e}')
    EAL.save_loaded_asset(m, False); path = f'{ROOT}/MI_Salvor_Epic'; mi = unreal.load_asset(path) if EAL.does_asset_exist(path) else tools.create_asset('MI_Salvor_Epic', ROOT, unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
    MEL.set_material_instance_parent(mi, m)  # violet glaze and cord, gilded copper: the same mesh and sheets
    for k, v in dict(Cord=(.085, .024, .16, 1), Glaze=(.066, .018, .125, 1), Gilt=(.80, .47, .14, 1)).items():
        MEL.set_material_instance_vector_parameter_value(mi, k, unreal.LinearColor(*v))
        if MEL.get_material_instance_vector_parameter_value(mi, k).a != 1: raise RuntimeError('MI_Salvor_Epic: could not set ' + k)
    MEL.update_material_instance(mi); EAL.save_loaded_asset(mi, False); return m

def skeletal(name, asset, manny, material):
    def options(target, props):
        for k, v in props.items():
            try: target.set_editor_property(k, v)
            except Exception as e: unreal.log_warning(f'SALVOR option {k}: {e}')
    ui = unreal.FbxImportUI(); options(ui, dict(automated_import_should_detect_type=False, mesh_type_to_import=unreal.FBXImportType.FBXIT_SKELETAL_MESH, import_as_skeletal=True, import_mesh=True,
        skeleton=manny.get_editor_property('skeleton'), create_physics_asset=False, import_animations=False, import_materials=False, import_textures=False))
    options(ui.get_editor_property('skeletal_mesh_import_data'), dict(convert_scene=True, force_front_x_axis=False, convert_scene_unit=False, import_uniform_scale=1.0, use_t0_as_ref_pose=False, update_skeleton_reference_pose=False, import_morph_targets=False, import_mesh_lods=False,
        normal_import_method=unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS, normal_generation_method=unreal.FBXNormalGenerationMethod.MIKK_T_SPACE))
    a = run(name + '.fbx', asset, unreal.FbxFactory(), ui); mats = list(a.get_editor_property('materials')); found = [str(x.get_editor_property('material_slot_name')) for x in mats]
    if found != TABLE[name]['slots']: raise RuntimeError(f"{name}: material slots are {found} instead of {TABLE[name]['slots']}")
    for x in mats: x.set_editor_property('material_interface', material)
    a.set_editor_property('materials', mats); return a
def read(a, lod):
    dm = unreal.DynamicMesh(); r = unreal.GeometryScriptMeshReadLOD(); r.set_editor_property('lod_type', pick(unreal.GeometryScriptLODType, 'SourceModel')); r.set_editor_property('lod_index', lod)
    unreal.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(a, dm, unreal.GeometryScriptCopyMeshFromAssetOptions(), r); return dm
def same(dm, name):
    """Count and place against the file's own table. Unreal turns Y over, and neither piece is centred front to back, so a turned import cannot pass."""
    want = TABLE[name]; lo, hi = want['box']; b = unreal.GeometryScript_MeshQueries.get_mesh_bounding_box(dm); p, q = b.get_editor_property('min'), b.get_editor_property('max')
    off = max(abs(x - y) for x, y in zip((p.x, p.y, p.z, q.x, q.y, q.z), (lo[0], -hi[1], lo[2], hi[0], -lo[1], hi[2]))); n = dm.get_triangle_count()
    return off < .3 and n >= want['triangles'] * .98, f'{n} triangles of {want["triangles"]}, box off by {off:.3f} cm'
def bones(name, a, manny):
    """The armour copies Manny's bones in play, so both must share names and bind pose."""
    A, B = unreal.SkeletalMeshComponent(), unreal.SkeletalMeshComponent(); A.set_skeletal_mesh_asset(a); B.set_skeletal_mesh_asset(manny); far = turned = 0.0; missing = []
    for i in range(B.get_num_bones()):
        n = B.get_bone_name(i); j = A.get_bone_index(n)
        if j < 0: missing.append(str(n)); continue
        p, q = A.get_ref_pose_transform(j), B.get_ref_pose_transform(i); far = max(far, (p.translation - q.translation).length()); dot = abs(p.rotation.x * q.rotation.x + p.rotation.y * q.rotation.y + p.rotation.z * q.rotation.z + p.rotation.w * q.rotation.w); turned = max(turned, 1 - min(dot, 1))
    ok, said = same(read(a, 0), name); unreal.log(f'SALVOR {name}: bones {A.get_num_bones()}, missing {missing}, offset {far:.4f} cm, rotation error {turned:.6f}, {said}')
    if missing or far > .05 or turned > 1e-4 or not ok: raise RuntimeError(name + ' does not match its source. See the SALVOR line above.')
def level(name, i, a, manny, material):
    """Brings a lower level in by the same importer, then moves its geometry across."""
    file, spare = f'{name}_LOD{i}', f'{name}_Far{i}'; dm = read(skeletal(file, spare, manny, material), 0); ok, said = same(dm, file)
    if not ok: raise RuntimeError(f'{file} is wrong, {said}')
    o = unreal.GeometryScriptCopyMeshToAssetOptions(); o.set_editor_property('bone_hierarchy_mismatch_handling', pick(unreal.GeometryScriptBoneHierarchyMismatchHandling, 'RemapGeometryToReferenceSkeleton')); o.set_editor_property('emit_transaction', False); w = unreal.GeometryScriptMeshWriteLOD(); w.set_editor_property('lod_index', i)
    unreal.GeometryScript_AssetUtils.copy_mesh_to_skeletal_mesh(dm, a, o, w); ok, now = same(read(a, i), file)
    if not ok: raise RuntimeError(f'{file} was changed on the way in, {now}')
    api = unreal.get_editor_subsystem(unreal.SkeletalMeshEditorSubsystem) or unreal.get_default_object(unreal.SkeletalMeshEditorSubsystem); api.set_lod_properties(a, i, {'ScreenSize': f'(Default={SIZES[i - 1]:.6f})', 'LODHysteresis': '0.020000' if i == 1 else '0.010000'})
    unreal.log(f'SALVOR {file}: {now}, below {api.get_lod_properties(a, i).get("ScreenSize")} of the screen, {api.get_lod_count(a)} levels'); EAL.save_loaded_asset(a, False); EAL.delete_asset(f'{ROOT}/{spare}')

manny = unreal.load_asset(MANNY)
if not manny: raise RuntimeError('Manny is missing: ' + MANNY)
surface = metal()
for name in [n for n in TABLE if '_LOD' not in n]:
    a = skeletal(name, name, manny, surface); bones(name, a, manny); EAL.save_loaded_asset(a, False)
    for i in range(1, len(SIZES) + 1): level(name, i, a, manny, surface)
unreal.log('SALVOR IMPORT OK')
