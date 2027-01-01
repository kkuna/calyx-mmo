# Imports the other Seekers, body, heads and hair, into /Game/Hunt/Kin. Runs inside the Unreal 5.9 editor or its Python commandlet.
# Safe to run again: it updates the same assets. Needs assets/kin/import/, Epic's Manny mesh and the Seeker from seeker_import.py already in the project.
import json, os, unreal
try: HERE = os.path.dirname(os.path.abspath(__file__))
except NameError: HERE = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), '..', 'scripts')
SRC = os.path.normpath(os.path.join(HERE, '..', 'assets', 'kin', 'import')); ROOT = '/Game/Hunt/Kin'; SEEKER = '/Game/Hunt/Seeker'
MANNY = '/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple'
FAR = (.42, .16)        # each coarser version takes over once the whole body spans this share of the screen
EAL = unreal.EditorAssetLibrary; MEL = unreal.MaterialEditingLibrary; MP = unreal.MaterialProperty; ST = unreal.MaterialSamplerType; OT = unreal.CustomMaterialOutputType; tools = unreal.AssetToolsHelpers.get_asset_tools()
with open(os.path.join(SRC, 'kin.json')) as f: TABLE = json.load(f)
TONE = TABLE['tone']

def pick(kind, name):
    """An enum entry by name, however Unreal's Python splits words and digits with underscores."""
    plain = lambda s: s.replace('_', '').upper(); return getattr(kind, next(n for n in dir(kind) if plain(n) == plain(name)))
def need(path):
    a = unreal.load_asset(path)
    if not a: raise RuntimeError(path + ' is missing. Run scripts/seeker_import.py first.')
    return a
def run(file, name, factory, options=None):
    path = os.path.join(SRC, file)
    if not os.path.isfile(path): raise RuntimeError('missing ' + path)
    t = unreal.AssetImportTask()
    for k, v in dict(filename=path, destination_path=ROOT, destination_name=name, automated=True, replace_existing=True, save=False, factory=factory).items(): t.set_editor_property(k, v)
    if options: t.set_editor_property('options', options)
    tools.import_asset_tasks([t]); a = unreal.load_asset(f'{ROOT}/{name}')
    if not a: raise RuntimeError('import failed: ' + file)
    return a
def texture(name):
    """All five sheets are masks or slopes, so none is sRGB."""
    t = run(name + '.png', name, unreal.TextureFactory())
    for k, v in dict(srgb=False, flip_green_channel=False, compression_settings=pick(unreal.TextureCompressionSettings, 'TC_BC7'), lod_group=pick(unreal.TextureGroup, 'TEXTUREGROUP_CHARACTER_SPECULAR')).items(): t.set_editor_property(k, v)
    EAL.save_loaded_asset(t, False); return t

class Graph:
    """A material rebuilt from nothing each run. Wrong pins stop the import instead of leaving grey faces."""
    def __init__(s, name, skin):
        path = f'{ROOT}/{name}'; s.name = name; s.y = 0
        if EAL.does_asset_exist(path): s.m = unreal.load_asset(path); MEL.delete_all_material_expressions(s.m)
        else: s.m = tools.create_asset(name, ROOT, unreal.Material, unreal.MaterialFactoryNew())
        s.m.set_editor_property('used_with_skeletal_mesh', True); s.m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_PREINTEGRATED_SKIN if skin else unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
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
    def sample(s, t, uv, kind=ST.SAMPLERTYPE_LINEAR_COLOR):
        e = s.node('TextureSample', texture=t, sampler_type=kind); pins = [str(x) for x in MEL.get_material_expression_input_names(e)]; s.link(uv, e, next((p for p in pins if p in ('UVs', 'Coordinates')), pins[0])); return e
    def uv(s, i): return s.node('TextureCoordinate', coordinate_index=i)
    def colour(s, name, *v): return s.node('VectorParameter', parameter_name=name, default_value=unreal.LinearColor(*v))
    def number(s, name, v): return s.node('ScalarParameter', parameter_name=name, default_value=v)
    def out(s, a, prop):
        src, o = a if isinstance(a, tuple) else (a, '')
        if not MEL.connect_material_property(src, o, prop): raise RuntimeError(f'{s.name}: could not connect {prop}')
    def done(s):
        for e in (MEL.recompile_material(s.m) or []): raise RuntimeError(f'{s.name}: {e}')
        EAL.save_loaded_asset(s.m, False); return s.m

# The defaults are the seat 1 colours. SeekerKin.cpp sets every parameter for each wearer. scripts/kin_check.py draws the same recipe.
SKIN, LIP, HAIR, BROW = (.147, .056, .030, 1), (.156, .051, .038, 1), (.012, .009, .008, 1), (.0076, .0048, .0039, 1)
CONSTANTS = f'''const float3 S0 = float3({TONE['skin'][0]:.5f}, {TONE['skin'][1]:.5f}, {TONE['skin'][2]:.5f}), LUM = float3(.3, .6, .1);
const float H0 = {TONE['hair']:.6f}, L0 = {TONE['lip']:.5f};
'''
TINT = 'pow(clamp(C / S0, .1, 1.7), clamp(1.12 - .5 * Skin.r, .78, 1.05))'  # her own sculpt's pores and blush, carried over onto another complexion

def head_material(base, orm, normal, load_texture=texture):
    """Face and scalp in one section. UV0 reads the first Seeker's own atlas, UV1 the masks of what is hair, brow, lip, eye and paint."""
    g = Graph('M_KinHead', True); at, over = g.uv(0), g.uv(1); c, o, n = g.sample(base, at, ST.SAMPLERTYPE_COLOR), g.sample(orm, at, ST.SAMPLERTYPE_MASKS), g.sample(normal, at, ST.SAMPLERTYPE_NORMAL)
    f, w, p = [g.sample(load_texture(f'T_Kin_{k}'), over) for k in ('Features', 'Growth', 'Paint')]; skin, hair = g.colour('Skin', *SKIN), g.colour('Hair', *HAIR)
    g.out(g.code(3, CONSTANTS + f'''float L = dot(C, LUM), light = L / dot(S0, LUM);
float3 c = Skin * lerp({TINT}, float3(1, 1, 1), saturate(max(Flat, max(F.r, F.g))));
c = lerp(c, Lip * pow(clamp(L / L0, .6, 2), .45), F.b * .85);
c *= 1 - float3(.34, .56, .64) * G.r * Freckles;
c = lerp(c, Hair * .8 + Skin * .12, G.b * Beard * .62);
c = lerp(c, Paint * clamp(.4 + .6 * light, .5, 1.3), dot(float4(P, Scar), Mark) * .88);
float3 strand = Hair * .82 * min(pow(clamp(L / H0, .35, 2.2), 1 - .65 * saturate(5 * dot(Hair, LUM))), 1.35);
strand = lerp(strand, lerp(Hair * .8, Skin * .8, .35), saturate(G.g * Undercut + Undercut - 1));
c = lerp(c, strand, F.r);
c = lerp(c, Brow * clamp(.6 + .8 * light, .6, 1.3), F.g * .92);
float k = saturate((Eye - .5) * 2);
float3 iris = lerp(IrisOuter, IrisInner, saturate(k / .6)) * (.25 + .75 * saturate(k / .22)) * (1 - .97 * saturate((k - .6) / .08));
c = lerp(c, lerp(min(C, .55), iris, saturate((Eye - .42) / .08)), saturate(Eye / .3));
return saturate(c);''', C=(c, 'RGB'), F=(f, 'RGB'), Eye=(f, 'A'), G=(w, 'RGB'), Flat=(w, 'A'), P=(p, 'RGB'), Scar=(p, 'A'), Skin=skin, Hair=hair, Lip=g.colour('Lip', *LIP), Brow=g.colour('Brow', *BROW), IrisInner=g.colour('IrisInner', .05, .02, .008, 1), IrisOuter=g.colour('IrisOuter', .022, .011, .006, 1), Paint=g.colour('Paint', .644, .546, .361, 1),
        Mark=(g.colour('Mark', 0, 0, 0, 0), 'RGBA'), Freckles=g.number('Freckles', 0.), Beard=g.number('Beard', 0.), Undercut=g.number('Undercut', 0.)), MP.MP_BASE_COLOR)
    g.out(g.code(1, 'return lerp(lerp(O.g, .6, F.r), .12, saturate(Eye / .3));', O=(o, 'RGB'), F=(f, 'RGB'), Eye=(f, 'A')), MP.MP_ROUGHNESS); g.out((o, 'R'), MP.MP_AMBIENT_OCCLUSION); g.out((n, 'RGB'), MP.MP_NORMAL)
    # Only skin glows from within. Over the painted eyes that glow buried the iris, most of all on fair faces.
    g.out(g.code(3, 'return Skin * float3(.845, .53, .52) * (1 - F.r) * (1 - saturate(Eye / .3));', Skin=skin, F=(f, 'RGB'), Eye=(f, 'A')), MP.MP_SUBSURFACE_COLOR); g.out(g.code(1, 'return lerp(.4, 1, F.r);', F=(f, 'RGB')), MP.MP_OPACITY); g.out(g.code(1, 'return lerp(.42, .3, F.r);', F=(f, 'RGB')), MP.MP_SPECULAR); return g.done()

def skin_material(base, orm, normal):
    """What shows of neck and hands on the shared body, in the same complexion as the head above it."""
    g = Graph('M_KinSkin', True); at = g.uv(0); c, o, n = g.sample(base, at, ST.SAMPLERTYPE_COLOR), g.sample(orm, at, ST.SAMPLERTYPE_MASKS), g.sample(normal, at, ST.SAMPLERTYPE_NORMAL); skin = g.colour('Skin', *SKIN)
    g.out(g.code(3, CONSTANTS + f'return Skin * {TINT};', C=(c, 'RGB'), Skin=skin), MP.MP_BASE_COLOR); g.out((o, 'G'), MP.MP_ROUGHNESS); g.out((o, 'R'), MP.MP_AMBIENT_OCCLUSION); g.out((n, 'RGB'), MP.MP_NORMAL)
    g.out(g.code(3, 'return Skin * float3(.845, .53, .52);', Skin=skin), MP.MP_SUBSURFACE_COLOR); g.out(g.node('Constant', r=.4), MP.MP_OPACITY); g.out(g.node('Constant', r=.42), MP.MP_SPECULAR); return g.done()

def hair_material():
    """Added hair. UV0 tiles fibre or curl, UV1 holds shade and ties, UV2 how curly and how closely clipped."""
    g = Graph('M_KinHair', False); at = g.uv(0); t, b = g.sample(texture('T_Kin_Strand'), at), g.sample(texture('T_Kin_StrandSlope'), at); way, kind = g.uv(1), g.uv(2); D = dict(S=(t, 'RGB'), A=(t, 'A'), W=way, K=kind)
    # The exporter turns V over, as it does for every sheet, so the second number of each pair arrives as one minus itself.
    g.out(g.code(3, '''float curl = K.x, shorn = 1 - K.y, tie = W.y;
float straight = .45 + 1.1 * S.r, coil = (.55 + .6 * S.g) * (.6 + .55 * A);
float3 c = Hair * lerp(straight, coil, curl) * (.85 + .3 * S.b) * (.25 + .75 * W.x);
c = lerp(c, Skin * .8, saturate(shorn * .72 * (.8 + .4 * (1 - S.g))));
return saturate(lerp(c, Tie * (.55 + .7 * S.r), tie));''', Hair=g.colour('Hair', *HAIR), Skin=g.colour('Skin', *SKIN), Tie=g.colour('Tie', .644, .546, .361, 1), **D), MP.MP_BASE_COLOR)
    g.out(g.code(1, 'return lerp(.55, .82, K.x);', K=kind), MP.MP_ROUGHNESS); g.out(g.node('Constant', r=.3), MP.MP_SPECULAR); g.out(g.code(1, 'return W.x;', W=way), MP.MP_AMBIENT_OCCLUSION)
    g.out(g.code(3, 'return normalize(float3(lerp(float2(S.r - .5, .5 - S.g) * .9, float2(S.b - .5, .5 - A) * .7, K.x), 1));', S=(b, 'RGB'), A=(b, 'A'), K=kind), MP.MP_NORMAL); return g.done()

def skeletal(file, asset, manny, slots):
    def options(target, props):
        for k, v in props.items():
            try: target.set_editor_property(k, v)
            except Exception as e: unreal.log_warning(f'KIN option {k}: {e}')
    ui = unreal.FbxImportUI(); options(ui, dict(automated_import_should_detect_type=False, mesh_type_to_import=unreal.FBXImportType.FBXIT_SKELETAL_MESH, import_as_skeletal=True, import_mesh=True,
        skeleton=manny.get_editor_property('skeleton'), create_physics_asset=False, import_animations=False, import_materials=False, import_textures=False))
    options(ui.get_editor_property('skeletal_mesh_import_data'), dict(convert_scene=True, force_front_x_axis=False, convert_scene_unit=False, import_uniform_scale=1.0, use_t0_as_ref_pose=False, update_skeleton_reference_pose=False, import_morph_targets=False, import_mesh_lo_ds=False,
        normal_import_method=unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS, normal_generation_method=unreal.FBXNormalGenerationMethod.MIKK_T_SPACE))
    a = run(file + '.fbx', asset, unreal.FbxFactory(), ui); mats = list(a.get_editor_property('materials')); found = [str(x.get_editor_property('material_slot_name')) for x in mats]  # naming the factory keeps the importer whose axes these files were checked against
    if found != list(slots): raise RuntimeError(f'{file}: material slots are {found} instead of {list(slots)}')
    for x, m in zip(mats, slots.values()): x.set_editor_property('material_interface', m)
    a.set_editor_property('materials', mats); return a

def read(a, lod):
    """One level of a skeletal mesh as plain geometry, bones and weights included."""
    dm = unreal.DynamicMesh(); r = unreal.GeometryScriptMeshReadLOD(); r.set_editor_property('lod_type', pick(unreal.GeometryScriptLODType, 'SourceModel')); r.set_editor_property('lod_index', lod)
    unreal.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(a, dm, unreal.GeometryScriptCopyMeshFromAssetOptions(), r); return dm
def same(dm, want):
    """Count and place against the file's own table. Unreal turns Y over, and every piece lies off centre, so a turned import cannot pass."""
    lo, hi = want['box']; b = unreal.GeometryScript_MeshQueries.get_mesh_bounding_box(dm); p, q = b.get_editor_property('min'), b.get_editor_property('max'); off = max(abs(x - y) for x, y in zip((p.x, p.y, p.z, q.x, q.y, q.z), (lo[0], -hi[1], lo[2], hi[0], -lo[1], hi[2]))); n = dm.get_triangle_count(); ids = unreal.GeometryScript_Materials.get_max_material_id(dm); top = ids[0] if isinstance(ids, tuple) else ids; slots = 2 if 'Body' in want['file'] else 1; return off < .3 and n >= want['triangles'] * .98 and top == slots - 1, f'{n} triangles of {want["triangles"]}, {top + 1} of {slots} materials, box off by {off:.3f} cm'

def bones(name, a, manny, want):
    """Every piece copies Manny's bones in play, so both must share names and bind pose."""
    A, B = unreal.SkeletalMeshComponent(), unreal.SkeletalMeshComponent(); A.set_skeletal_mesh_asset(a); B.set_skeletal_mesh_asset(manny); far = turned = 0.0; missing = []
    for i in range(B.get_num_bones()):
        n = B.get_bone_name(i); j = A.get_bone_index(n)
        if j < 0: missing.append(str(n)); continue
        p, q = A.get_ref_pose_transform(j), B.get_ref_pose_transform(i); far = max(far, (p.translation - q.translation).length()); dot = abs(p.rotation.x * q.rotation.x + p.rotation.y * q.rotation.y + p.rotation.z * q.rotation.z + p.rotation.w * q.rotation.w); turned = max(turned, 1 - min(dot, 1))
    ok, said = same(read(a, 0), want); unreal.log(f'KIN {name}: bones {A.get_num_bones()}, missing {missing}, offset {far:.4f} cm, rotation error {turned:.6f}, {said}')
    if missing or far > .05 or turned > 1e-4 or not ok: raise RuntimeError(name + ' does not match its source. See the KIN line above.')

def far_levels(name, a, manny, slots, levels):
    """Brings each far version in by the same importer as the near one, then moves its geometry across as the next level of detail."""
    api = unreal.get_editor_subsystem(unreal.SkeletalMeshEditorSubsystem) or unreal.get_default_object(unreal.SkeletalMeshEditorSubsystem)
    for i, want in enumerate(levels[1:], 1):
        spare = f'{name}_Far{i}'; b = skeletal(want['file'], spare, manny, slots); dm = read(b, 0); ok, said = same(dm, want)
        if not ok: raise RuntimeError(f'{name}: far version {i} is wrong, {said}')
        o = unreal.GeometryScriptCopyMeshToAssetOptions(); o.set_editor_property('bone_hierarchy_mismatch_handling', pick(unreal.GeometryScriptBoneHierarchyMismatchHandling, 'RemapGeometryToReferenceSkeleton')); o.set_editor_property('emit_transaction', False); w = unreal.GeometryScriptMeshWriteLOD(); w.set_editor_property('lod_index', i)
        unreal.GeometryScript_AssetUtils.copy_mesh_to_skeletal_mesh(dm, a, o, w); ok, now = same(read(a, i), want)
        if not ok: raise RuntimeError(f'{name}: far version {i} was changed on the way in, {now}')
        api.set_lod_properties(a, i, {'ScreenSize': f'(Default={FAR[i - 1]:.6f})', 'LODHysteresis': '0.020000'}); unreal.log(f'KIN {name}: far version {i}, {now}, below {api.get_lod_properties(a, i).get("ScreenSize")} of the screen')
        EAL.save_loaded_asset(a, False); EAL.delete_asset(f'{ROOT}/{spare}')
    n = api.get_lod_count(a)
    if n != len(levels): raise RuntimeError(f'{name}: {n} levels of detail instead of {len(levels)}')

atlas = [need(f'{SEEKER}/T_Seeker_{k}') for k in ('BaseColor', 'ORM', 'Normal')]
if os.environ.get('CALYX_KIN_HEAD_ONLY') == '1':
    # Regenerate just the graph on a prepared project. Deleting live expressions on a
    # loaded material can assert in the UE 5.9 commandlet when a node is rooted.
    if EAL.does_asset_exist(f'{ROOT}/M_KinHead'):
        raise RuntimeError('Head material still loaded from disk. Close Unreal and back up M_KinHead.uasset outside Content before this rebuild.')
    head_material(*atlas, load_texture=lambda name: need(f'{ROOT}/{name}'))
    unreal.log('KIN HEAD MATERIAL OK')
else:
    manny = unreal.load_asset(MANNY)
    if not manny: raise RuntimeError('Manny is missing: ' + MANNY)
    MATERIALS = dict(M_Seeker_Outfit=need(f'{SEEKER}/M_Seeker_Outfit'), M_KinSkin=skin_material(*atlas), M_KinHead=head_material(*atlas), M_KinHair=hair_material()); trouble = []
    for name, info in TABLE['meshes'].items():
        slots = {s: MATERIALS[s] for s in info['slots']}; a = skeletal(name, name, manny, slots); bones(name, a, manny, info['levels'][0]); EAL.save_loaded_asset(a, False)
        try: far_levels(name, a, manny, slots, info['levels'])  # the near mesh is already saved and usable if this step fails
        except Exception as e: trouble.append(str(e)); unreal.log_error(f'KIN {name} lacks a far version: {e}')
    if trouble: raise RuntimeError('KIN: pieces imported, but without every far version')
    unreal.log('KIN IMPORT OK')
