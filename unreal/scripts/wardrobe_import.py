# Imports the nine new wardrobe pieces into /Game/Hunt/Wardrobe. Runs inside the Unreal 5.9 editor or its Python commandlet.
# Safe to run again: it updates the same assets. Needs assets/wardrobe/import/, Epic's Manny mesh, and seeker_import.py and fitting_import.py run before.
import json, os, unreal
try: HERE = os.path.dirname(os.path.abspath(__file__))
except NameError: HERE = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), '..', 'scripts')
SRC = os.path.normpath(os.path.join(HERE, '..', 'assets', 'wardrobe', 'import')); ROOT = '/Game/Hunt/Wardrobe'
MANNY = '/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple'; SEEKER = '/Game/Hunt/Seeker'; LOOM = '/Game/Hunt/Fitting'
FAR = .2        # the far version takes over once her whole body spans this share of the screen, as on the loom pieces
EAL = unreal.EditorAssetLibrary; MEL = unreal.MaterialEditingLibrary; MP = unreal.MaterialProperty; ST = unreal.MaterialSamplerType; OT = unreal.CustomMaterialOutputType; tools = unreal.AssetToolsHelpers.get_asset_tools()
with open(os.path.join(SRC, 'wardrobe.json')) as f: TABLE = json.load(f)['meshes']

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

def need(path):
    a = unreal.load_asset(path)
    if not a: raise RuntimeError('missing ' + path + '. Run the seeker and fitting imports first.')
    return a
def texture(name, compression, group):
    """Masks and slopes, so none is sRGB."""
    t = run(name + '.png', name, unreal.TextureFactory())
    for k, v in dict(srgb=False, flip_green_channel=False, compression_settings=pick(unreal.TextureCompressionSettings, compression), lod_group=pick(unreal.TextureGroup, group)).items(): t.set_editor_property(k, v)
    EAL.save_loaded_asset(t, False); return t

class Graph:
    """A material rebuilt from nothing each run. Wrong pins stop the import instead of leaving grey armour."""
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
    def sample(s, t, uv, kind=ST.SAMPLERTYPE_LINEAR_COLOR):
        e = s.node('TextureSample', texture=t, sampler_type=kind); pins = [str(x) for x in MEL.get_material_expression_input_names(e)]; s.link(uv, e, next((p for p in pins if p in ('UVs', 'Coordinates')), pins[0])); return e
    def vector(s, name, c): return s.node('VectorParameter', parameter_name=name, default_value=c)
    def scalar(s, name, v): return s.node('ScalarParameter', parameter_name=name, default_value=v)
    def uv(s, i): return s.node('TextureCoordinate', coordinate_index=i)
    def out(s, a, prop):
        src, o = a if isinstance(a, tuple) else (a, '')
        if not MEL.connect_material_property(src, o, prop): raise RuntimeError(f'{s.name}: could not connect {prop}')
    def done(s):
        for e in (MEL.recompile_material(s.m) or []): raise RuntimeError(f'{s.name}: {e}')
        EAL.save_loaded_asset(s.m, False); return s.m

def dye(h): f = lambda c: c / 12.92 if c < .04045 else ((c + .055) / 1.055) ** 2.4; return unreal.LinearColor(*[f(((h >> k) & 255) / 255) for k in (16, 8, 0)], 1)
def cloth():
    """The drape's recipe and parameter names on the wardrobe's own charts, so USeekerAppearanceComponent::Tint dyes both alike.
    UV1 holds a phase and how loose each point hangs, UV2 baked shade. scripts/wardrobe_check.py draws the same recipes."""
    p, w, n = texture('T_Wardrobe_Pattern', 'TC_BC7', 'TEXTUREGROUP_CHARACTER_SPECULAR'), texture('T_Wardrobe_Weave', 'TC_MASKS', 'TEXTUREGROUP_CHARACTER_SPECULAR'), texture('T_Wardrobe_Normal', 'TC_NORMALMAP', 'TEXTUREGROUP_CHARACTER_NORMAL_MAP')
    g = Graph('M_WardrobeCloth'); at, hang, shade = g.uv(0), g.uv(1), g.uv(2); p, w, n = g.sample(p, at), g.sample(w, at, ST.SAMPLERTYPE_MASKS), g.sample(n, at, ST.SAMPLERTYPE_NORMAL)
    g.out(g.code(3, '''float3 c = lerp(Wool, Second, saturate(W.r * Stripes + W.g * Bands));
c = lerp(c, Dark, P.b);
c = lerp(c, Trim, P.r);
c = lerp(c, Paint, P.g);
return c * A * 2 * (.4 + .6 * S.x);''', P=(p, 'RGB'), A=(p, 'A'), W=(w, 'RGB'), S=shade, Wool=g.vector('Wool', dye(0x702E26)), Second=g.vector('Second', dye(0x451B1A)), Dark=g.vector('Shade', dye(0x451B1A)), Trim=g.vector('Trim', dye(0xA97C38)), Paint=g.vector('Paint', dye(0xC8B896)), Stripes=g.scalar('Stripes', 0), Bands=g.scalar('Bands', 0)), MP.MP_BASE_COLOR)
    g.out((w, 'B'), MP.MP_ROUGHNESS); g.out(g.node('Constant', r=.3), MP.MP_SPECULAR); g.out((n, 'RGB'), MP.MP_NORMAL); g.out(g.code(1, 'return S.x;', S=shade), MP.MP_AMBIENT_OCCLUSION)
    g.out(g.code(3, 'return (Swing + N * sin((T * .42 + L.x) * 6.2832) * Stir) * saturate(L.y);', Swing=g.vector('Swing', unreal.LinearColor(0, 0, 0, 0)), Stir=g.scalar('Stir', 1.1), N=g.node('VertexNormalWS'), T=g.node('Time'), L=hang), MP.MP_WORLD_POSITION_OFFSET); return g.done()

def forged():
    """The hound mantle's painted metals, with heat colours, furnace light and worn edges held in the mesh. UV1: heat, glow. UV2: shade, wear."""
    c, o, n = (need(f'{SEEKER}/T_Mantle_{k}') for k in ('BaseColor', 'ORM', 'Normal')); g = Graph('M_WardrobeForged'); at, heat, shade = g.uv(0), g.uv(1), g.uv(2); c, o, n = g.sample(c, at, ST.SAMPLERTYPE_COLOR), g.sample(o, at, ST.SAMPLERTYPE_MASKS), g.sample(n, at, ST.SAMPLERTYPE_NORMAL); bare = g.code(1, 'return saturate(S.y * O.b * .8);', S=shade, O=(o, 'RGB'))
    g.out(g.code(3, '''float h = saturate(H.x);
float3 t = lerp(float3(1, 1, 1), float3(1.9, 1.25, .5), saturate(h / .3));
t = lerp(t, float3(1.25, .55, .55), saturate((h - .3) / .25));
t = lerp(t, float3(.62, .5, 1.25), saturate((h - .55) / .23));
t = lerp(t, float3(.5, .95, 1.7), saturate((h - .78) / .22));
float3 c = C * (1 + .4 * O.b) * lerp(float3(1, 1, 1), t, O.b);
c = lerp(c, c * .45 + float3(.34, .31, .27), B);
return saturate(c * (.3 + .7 * S.x));''', C=(c, 'RGB'), O=(o, 'RGB'), H=heat, S=shade, B=bare), MP.MP_BASE_COLOR)
    g.out(g.code(1, 'return saturate(O.g - .12 * B);', O=(o, 'RGB'), B=bare), MP.MP_ROUGHNESS); g.out((o, 'B'), MP.MP_METALLIC); g.out((n, 'RGB'), MP.MP_NORMAL); g.out(g.code(1, 'return O.r * S.x;', O=(o, 'RGB'), S=shade), MP.MP_AMBIENT_OCCLUSION)
    g.out(g.code(3, 'return float3(1, .27, .045) * saturate(H.y) * G;', H=heat, G=g.scalar('Glow', 5.0)), MP.MP_EMISSIVE_COLOR); return g.done()

def skeletal(name, asset, manny):
    def options(target, props):
        for k, v in props.items():
            try: target.set_editor_property(k, v)
            except Exception as e: unreal.log_warning(f'WARDROBE option {k}: {e}')
    ui = unreal.FbxImportUI(); options(ui, dict(automated_import_should_detect_type=False, mesh_type_to_import=unreal.FBXImportType.FBXIT_SKELETAL_MESH, import_as_skeletal=True, import_mesh=True,
        skeleton=manny.get_editor_property('skeleton'), create_physics_asset=False, import_animations=False, import_materials=False, import_textures=False))
    options(ui.get_editor_property('skeletal_mesh_import_data'), dict(convert_scene=True, force_front_x_axis=False, convert_scene_unit=False, import_uniform_scale=1.0, use_t0_as_ref_pose=False, update_skeleton_reference_pose=False, import_morph_targets=False, import_mesh_lods=False,
        normal_import_method=unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS, normal_generation_method=unreal.FBXNormalGenerationMethod.MIKK_T_SPACE))
    a = run(name + '.fbx', asset, unreal.FbxFactory(), ui); mats = list(a.get_editor_property('materials'))  # naming the factory keeps the importer whose axes these files were checked against
    found = [str(x.get_editor_property('material_slot_name')) for x in mats]
    if found != TABLE[name]['slots']: raise RuntimeError(f"{name}: material slots are {found} instead of {TABLE[name]['slots']}")
    for x, slot in zip(mats, found): x.set_editor_property('material_interface', MATERIALS[slot])
    a.set_editor_property('materials', mats); return a

def read(a, lod):
    """One level of a skeletal mesh as plain geometry, bones and weights included."""
    dm = unreal.DynamicMesh(); r = unreal.GeometryScriptMeshReadLOD(); r.set_editor_property('lod_type', pick(unreal.GeometryScriptLODType, 'SourceModel')); r.set_editor_property('lod_index', lod)
    unreal.GeometryScript_AssetUtils.copy_mesh_from_skeletal_mesh(a, dm, unreal.GeometryScriptCopyMeshFromAssetOptions(), r); return dm
def same(dm, name):
    """Count and place against the file's own table. Unreal turns Y over. No piece is centred front to back, so a turned import cannot pass."""
    want = TABLE[name]; lo, hi = want['box']; b = unreal.GeometryScript_MeshQueries.get_mesh_bounding_box(dm); p, q = b.get_editor_property('min'), b.get_editor_property('max'); off = max(abs(x - y) for x, y in zip((p.x, p.y, p.z, q.x, q.y, q.z), (lo[0], -hi[1], lo[2], hi[0], -lo[1], hi[2]))); n = dm.get_triangle_count(); ids = unreal.GeometryScript_Materials.get_max_material_id(dm); top = (ids[0] if isinstance(ids, tuple) else ids) + 1; return off < .3 and n >= want['triangles'] * .98 and top == len(want['slots']), f'{n} triangles of {want["triangles"]}, {top} of {len(want["slots"])} materials, box off by {off:.3f} cm'

def bones(name, a, manny):
    """The armour copies Manny's bones in play, so both must share names and bind pose."""
    A, B = unreal.SkeletalMeshComponent(), unreal.SkeletalMeshComponent(); A.set_skeletal_mesh_asset(a); B.set_skeletal_mesh_asset(manny); far = turned = 0.0; missing = []
    for i in range(B.get_num_bones()):
        n = B.get_bone_name(i); j = A.get_bone_index(n)
        if j < 0: missing.append(str(n)); continue
        p, q = A.get_ref_pose_transform(j), B.get_ref_pose_transform(i); far = max(far, (p.translation - q.translation).length()); dot = abs(p.rotation.x * q.rotation.x + p.rotation.y * q.rotation.y + p.rotation.z * q.rotation.z + p.rotation.w * q.rotation.w); turned = max(turned, 1 - min(dot, 1))
    ok, said = same(read(a, 0), name); unreal.log(f'WARDROBE {name}: bones {A.get_num_bones()}, missing {missing}, offset {far:.4f} cm, rotation error {turned:.6f}, {said}')
    if missing or far > .05 or turned > 1e-4 or not ok: raise RuntimeError(name + ' does not match its source. See the WARDROBE line above.')

def far_level(name, a, manny):
    """Brings the far version in by the same importer as the near one, then moves its geometry across as the second level of detail."""
    spare = name + '_Far'; b = skeletal(name + '_LOD1', spare, manny); dm = read(b, 0); ok, said = same(dm, name + '_LOD1')
    if not ok: raise RuntimeError(f'{name}: far version is wrong, {said}')
    o = unreal.GeometryScriptCopyMeshToAssetOptions(); o.set_editor_property('bone_hierarchy_mismatch_handling', pick(unreal.GeometryScriptBoneHierarchyMismatchHandling, 'RemapGeometryToReferenceSkeleton')); o.set_editor_property('emit_transaction', False); w = unreal.GeometryScriptMeshWriteLOD(); w.set_editor_property('lod_index', 1)
    unreal.GeometryScript_AssetUtils.copy_mesh_to_skeletal_mesh(dm, a, o, w); api = unreal.get_editor_subsystem(unreal.SkeletalMeshEditorSubsystem) or unreal.get_default_object(unreal.SkeletalMeshEditorSubsystem); levels = api.get_lod_count(a)
    if levels != 2: raise RuntimeError(f'{name}: {levels} levels of detail instead of 2')
    ok, now = same(read(a, 1), name + '_LOD1')
    if not ok: raise RuntimeError(f'{name}: far version was changed on the way in, {now}')
    api.set_lod_properties(a, 1, {'ScreenSize': f'(Default={FAR:.6f})', 'LODHysteresis': '0.020000'}); unreal.log(f'WARDROBE {name}: far version {now}, below {api.get_lod_properties(a, 1).get("ScreenSize")} of the screen'); EAL.save_loaded_asset(a, False); EAL.delete_asset(f'{ROOT}/{spare}')

manny = unreal.load_asset(MANNY)
if not manny: raise RuntimeError('Manny is missing: ' + MANNY)
MATERIALS = dict(M_WardrobeCloth=cloth(), M_Fitting=need(f'{LOOM}/M_Fitting'), M_WardrobeForged=forged()); trouble = []
for name in [n for n in TABLE if not n.endswith('_LOD1')]:
    a = skeletal(name, name, manny); bones(name, a, manny); EAL.save_loaded_asset(a, False)
    try: far_level(name, a, manny)  # the near mesh is already saved and usable if this step fails
    except Exception as e: trouble.append(str(e)); unreal.log_error(f'WARDROBE {name} has no far version: {e}')
if trouble: raise RuntimeError('WARDROBE: pieces imported, but without every far version')
unreal.log('WARDROBE IMPORT OK')
