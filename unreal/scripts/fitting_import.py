# Imports the weavers' reed crown and spool guards into /Game/Hunt/Fitting. Runs inside the Unreal 5.9 editor or its Python commandlet.
# Safe to run again: it updates the same assets. Needs assets/fitting/import/ and Epic's Manny mesh already in the project.
import json, os, unreal
try: HERE = os.path.dirname(os.path.abspath(__file__))
except NameError: HERE = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), '..', 'scripts')
SRC = os.path.normpath(os.path.join(HERE, '..', 'assets', 'fitting', 'import')); ROOT = '/Game/Hunt/Fitting'
MANNY = '/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple'
FAR = .2        # the far version takes over once her whole body spans this share of the screen
EAL = unreal.EditorAssetLibrary; MEL = unreal.MaterialEditingLibrary; MP = unreal.MaterialProperty; ST = unreal.MaterialSamplerType; OT = unreal.CustomMaterialOutputType; tools = unreal.AssetToolsHelpers.get_asset_tools()
with open(os.path.join(SRC, 'fitting.json')) as f: TABLE = json.load(f)['meshes']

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

def texture(name, compression='TC_BC7', group='TEXTUREGROUP_CHARACTER_SPECULAR', **more):
    """All three sheets are data, so none is sRGB."""
    t = run(name + '.png', name, unreal.TextureFactory())
    for k, v in dict(srgb=False, flip_green_channel=False, compression_settings=pick(unreal.TextureCompressionSettings, compression), lod_group=pick(unreal.TextureGroup, group), **more).items(): t.set_editor_property(k, v)
    EAL.save_loaded_asset(t, False); return t

class Graph:
    """A material rebuilt from nothing each run. Wrong pins stop the import instead of leaving grey kit."""
    def __init__(s, name):
        path = f'{ROOT}/{name}'; s.name = name; s.y = 0
        if EAL.does_asset_exist(path): s.m = unreal.load_asset(path); MEL.delete_all_material_expressions(s.m)
        else: s.m = tools.create_asset(name, ROOT, unreal.Material, unreal.MaterialFactoryNew())
        s.m.set_editor_property('used_with_skeletal_mesh', True); s.m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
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
    def out(s, a, prop):
        src, o = a if isinstance(a, tuple) else (a, '')
        if not MEL.connect_material_property(src, o, prop): raise RuntimeError(f'{s.name}: could not connect {prop}')
    def done(s):
        for e in (MEL.recompile_material(s.m) or []): raise RuntimeError(f'{s.name}: {e}')
        EAL.save_loaded_asset(s.m, False); return s.m

def material():
    """One material for both pieces. UV0 runs along the fibre, six centimetres to a repeat. UV1 picks a surface from the palette and holds how
    freely the point hangs. UV2 holds baked shade and how rubbed the point is. scripts/fitting_check.py draws the same recipe."""
    palette = texture('T_Fitting_Palette', 'TC_EDITOR_ICON', 'TEXTUREGROUP_PIXELS2D', mip_gen_settings=pick(unreal.TextureMipGenSettings, 'TMGS_NoMipmaps'), filter=pick(unreal.TextureFilter, 'TF_Nearest'))
    detail, slope = texture('T_Fitting_Detail'), texture('T_Fitting_Slope', group='TEXTUREGROUP_CHARACTER_NORMAL_MAP'); g = Graph('M_Fitting'); at, place, worn = g.uv(0), g.uv(1), g.uv(2)
    row = [(g.sample(palette, g.code(2, f'return float2(P.x, {(i + .5) / 4});', P=place)), 'RGB') for i in range(4)]; d = g.sample(detail, at); n = g.sample(slope, at); D = dict(D=(d, 'RGB'), M=(d, 'A'))
    tint, mrg, grain, bare = row; rub = g.code(1, 'return min(saturate(W.y) * B.r * (.35 + D.g) * 1.1, 1);', W=worn, B=bare, D=(d, 'RGB'))
    green = g.code(1, 'return B.g * (1 - R) * clamp((M * .7 + (1 - W.x) * .8 - .62) * 2.2, 0, .6);', B=bare, R=rub, W=worn, M=(d, 'A'))  # verdigris gathers where hands never reach
    g.out(g.code(3, '''float3 c = T * T;
c *= 1 + K.r * (lerp(.62, 1.2, D.r) - 1);
c *= 1 + K.g * (lerp(.72, 1.2, D.g) - 1);
c *= 1 + K.b * (lerp(.5, 1.25, D.b) - 1);
c *= .8 + .4 * M;
c = lerp(c, float3(.72, .42, .24), R);
c = lerp(c, float3(.05, .16, .13), G);
return c * (.35 + .65 * W.x);''', T=tint, K=grain, R=rub, G=green, W=worn, **D), MP.MP_BASE_COLOR)
    g.out(g.code(1, 'return saturate((P.r + .3 * R) * (1 - G));', P=mrg, R=rub, G=green), MP.MP_METALLIC); g.out(g.code(1, 'return saturate(P.g + .3 * G + (.5 - D.g) * K.g * .24);', P=mrg, G=green, D=(d, 'RGB'), K=grain), MP.MP_ROUGHNESS)
    g.out(g.code(1, 'return W.x;', W=worn), MP.MP_AMBIENT_OCCLUSION); g.out(g.code(3, 'return T * T * P.b * S;', T=tint, P=mrg, S=g.node('ScalarParameter', parameter_name='Glow', default_value=6.0)), MP.MP_EMISSIVE_COLOR)
    g.out(g.code(3, '''float2 s = float2((S.r - .5) * 2.4, 0) * K.r + float2(S.g - .5, .5 - S.b) * .45 * K.g;
s += (A * 2 - 1) * float2(-.51, .62) * K.b;
return normalize(float3(s, 1));''', S=(n, 'RGB'), A=(n, 'A'), K=grain), MP.MP_NORMAL)
    # Streamers and reed tips trail by Swing, in world centimetres, and stir a little. WeaverKitComponent sets Swing. The guards never move by themselves.
    swing = g.node('VectorParameter', parameter_name='Swing', default_value=unreal.LinearColor(0, 0, 0, 0)); stir = g.node('ScalarParameter', parameter_name='Stir', default_value=.22)
    g.out(g.code(3, 'return (S + float3(.8, .6, 0) * A * sin(T * 2.3 + L.y * .9)) * saturate(L.y) * 2.5;', S=swing, A=stir, T=g.node('Time'), L=place), MP.MP_WORLD_POSITION_OFFSET); return g.done()

def skeletal(name, asset, manny, mat):
    def options(target, props):
        for k, v in props.items():
            try: target.set_editor_property(k, v)
            except Exception as e: unreal.log_warning(f'FITTING option {k}: {e}')
    ui = unreal.FbxImportUI(); options(ui, dict(automated_import_should_detect_type=False, mesh_type_to_import=unreal.FBXImportType.FBXIT_SKELETAL_MESH, import_as_skeletal=True, import_mesh=True,
        skeleton=manny.get_editor_property('skeleton'), create_physics_asset=False, import_animations=False, import_materials=False, import_textures=False))
    options(ui.get_editor_property('skeletal_mesh_import_data'), dict(convert_scene=True, force_front_x_axis=False, convert_scene_unit=False, import_uniform_scale=1.0, use_t0_as_ref_pose=False, update_skeleton_reference_pose=False, import_morph_targets=False, import_mesh_lo_ds=False,
        normal_import_method=unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS, normal_generation_method=unreal.FBXNormalGenerationMethod.MIKK_T_SPACE))
    a = run(name + '.fbx', asset, unreal.FbxFactory(), ui); mats = list(a.get_editor_property('materials'))  # naming the factory keeps the importer whose axes these files were checked against
    if [str(x.get_editor_property('material_slot_name')) for x in mats] != ['M_Fitting']: raise RuntimeError(f'{name}: unexpected material slots')
    mats[0].set_editor_property('material_interface', mat); a.set_editor_property('materials', mats); return a

def read(a, lod):
    """One level of a skeletal mesh as plain geometry, bones and weights included."""
    dm = unreal.DynamicMesh(); r = unreal.GeometryScriptMeshReadLOD(); r.set_editor_property('lod_type', pick(unreal.GeometryScriptLODType, 'SourceModel')); r.set_editor_property('lod_index', lod)
    unreal.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(a, dm, unreal.GeometryScriptCopyMeshFromAssetOptions(), r); return dm
def same(dm, name):
    """Count and place against the file's own table. Unreal turns Y over. The crown leans to her left, so a mirrored or turned import cannot pass."""
    want = TABLE[name]; lo, hi = want['box']; b = unreal.GeometryScript_MeshQueries.get_mesh_bounding_box(dm); p, q = b.get_editor_property('min'), b.get_editor_property('max'); off = max(abs(x - y) for x, y in zip((p.x, p.y, p.z, q.x, q.y, q.z), (lo[0], -hi[1], lo[2], hi[0], -lo[1], hi[2]))); n = dm.get_triangle_count(); return off < .3 and n >= want['triangles'] * .98, f'{n} triangles of {want["triangles"]}, box off by {off:.3f} cm'

def bones(name, a, manny):
    """The kit copies Manny's bones in play, so both must share names and bind pose."""
    A, B = unreal.SkeletalMeshComponent(), unreal.SkeletalMeshComponent(); A.set_skeletal_mesh_asset(a); B.set_skeletal_mesh_asset(manny); far = turned = 0.0; missing = []
    for i in range(B.get_num_bones()):
        n = B.get_bone_name(i); j = A.get_bone_index(n)
        if j < 0: missing.append(str(n)); continue
        p, q = A.get_ref_pose_transform(j), B.get_ref_pose_transform(i); far = max(far, (p.translation - q.translation).length()); dot = abs(p.rotation.x * q.rotation.x + p.rotation.y * q.rotation.y + p.rotation.z * q.rotation.z + p.rotation.w * q.rotation.w); turned = max(turned, 1 - min(dot, 1))
    ok, said = same(read(a, 0), name); unreal.log(f'FITTING {name}: bones {A.get_num_bones()}, missing {missing}, offset {far:.4f} cm, rotation error {turned:.6f}, {said}')
    if missing or far > .05 or turned > 1e-4 or not ok: raise RuntimeError(name + ' does not match its source. See the FITTING line above.')

def far_level(name, a, manny, mat):
    """Brings the far version in by the same importer as the near one, then moves its geometry across as the second level of detail."""
    spare = name + '_Far'; b = skeletal(name + '_LOD1', spare, manny, mat); dm = read(b, 0); ok, said = same(dm, name + '_LOD1')
    if not ok: raise RuntimeError(f'{name}: far version is wrong, {said}')
    o = unreal.GeometryScriptCopyMeshToAssetOptions(); o.set_editor_property('bone_hierarchy_mismatch_handling', pick(unreal.GeometryScriptBoneHierarchyMismatchHandling, 'RemapGeometryToReferenceSkeleton')); o.set_editor_property('emit_transaction', False); w = unreal.GeometryScriptMeshWriteLOD(); w.set_editor_property('lod_index', 1)
    unreal.GeometryScript_AssetUtils.copy_mesh_to_skeletal_mesh(dm, a, o, w); api = unreal.get_editor_subsystem(unreal.SkeletalMeshEditorSubsystem) or unreal.get_default_object(unreal.SkeletalMeshEditorSubsystem); levels = api.get_lod_count(a)
    if levels != 2: raise RuntimeError(f'{name}: {levels} levels of detail instead of 2')
    ok, now = same(read(a, 1), name + '_LOD1')
    if not ok: raise RuntimeError(f'{name}: far version was changed on the way in, {now}')
    api.set_lod_properties(a, 1, {'ScreenSize': f'(Default={FAR:.6f})', 'LODHysteresis': '0.020000'}); unreal.log(f'FITTING {name}: far version {now}, below {api.get_lod_properties(a, 1).get("ScreenSize")} of the screen'); EAL.save_loaded_asset(a, False); EAL.delete_asset(f'{ROOT}/{spare}')

manny = unreal.load_asset(MANNY)
if not manny: raise RuntimeError('Manny is missing: ' + MANNY)
mat = material(); trouble = []
for name in ('SKM_ReedCrown', 'SKM_SpoolGuards'):
    a = skeletal(name, name, manny, mat); bones(name, a, manny); EAL.save_loaded_asset(a, False)
    try: far_level(name, a, manny, mat)  # the near mesh is already saved and usable if this step fails
    except Exception as e: trouble.append(str(e)); unreal.log_error(f'FITTING {name} has no far version: {e}')
if trouble: raise RuntimeError('FITTING: pieces imported, but without every far version')
unreal.log('FITTING IMPORT OK')
