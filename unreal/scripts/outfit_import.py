# Imports the Seeker's woven drape (cape, belt tails, brooch, quiver trim) into /Game/Hunt/Outfit. Runs inside the Unreal 5.9 editor or its
# Python commandlet. Safe to run again: it updates the same assets. OUTFIT_CLOTH_ONLY=1 rebuilds just the cloth material. Needs assets/outfit/import/ and Epic's Manny mesh already in the project.
import os, unreal
try: HERE = os.path.dirname(os.path.abspath(__file__))
except NameError: HERE = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), '..', 'scripts')
SRC = os.path.normpath(os.path.join(HERE, '..', 'assets', 'outfit', 'import')); ROOT = '/Game/Hunt/Outfit'
MANNY = '/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple'
EAL = unreal.EditorAssetLibrary; MEL = unreal.MaterialEditingLibrary; MP = unreal.MaterialProperty; ST = unreal.MaterialSamplerType; tools = unreal.AssetToolsHelpers.get_asset_tools()

def run(file, name, factory, options=None):
    path = os.path.join(SRC, file)
    if not os.path.isfile(path): raise RuntimeError('missing ' + path)
    t = unreal.AssetImportTask()
    for k, v in dict(filename=path, destination_path=ROOT, destination_name=name, automated=True, replace_existing=True, save=False, factory=factory).items(): t.set_editor_property(k, v)
    if options: t.set_editor_property('options', options)
    tools.import_asset_tasks([t]); a = unreal.load_asset(f'{ROOT}/{name}')
    if not a: raise RuntimeError('import failed: ' + file)
    return a

def texture(name, compression, group, srgb=False):
    t = run(name + '.png', name, unreal.TextureFactory()); C, G = unreal.TextureCompressionSettings, unreal.TextureGroup
    for k, v in dict(srgb=srgb, flip_green_channel=False, compression_settings=getattr(C, compression), lod_group=getattr(G, group)).items(): t.set_editor_property(k, v)
    EAL.save_loaded_asset(t, False); return t

class Graph:
    """A material rebuilt from nothing each run. Wrong pins stop the import instead of leaving a grey cloth."""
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
    def op(s, kind, a, b): e = s.node(kind); s.link(a, e, 'A'); s.link(b, e, 'B'); return e
    def lerp(s, a, b, t): e = s.op('LinearInterpolate', a, b); s.link(t, e, 'Alpha'); return e
    def sample(s, t, kind): return s.node('TextureSample', texture=t, sampler_type=kind)
    def number(s, v): return s.node('Constant', r=v)
    def scalar(s, name, v): return s.node('ScalarParameter', parameter_name=name, default_value=v)
    def vector(s, name, c): return s.node('VectorParameter', parameter_name=name, default_value=c)
    def out(s, a, prop):
        src, o = a if isinstance(a, tuple) else (a, '')
        if not MEL.connect_material_property(src, o, prop): raise RuntimeError(f'{s.name}: could not connect {prop}')
    def done(s): MEL.recompile_material(s.m); EAL.save_loaded_asset(s.m, False); return s.m

def dye(h): f = lambda c: c / 12.92 if c < .04045 else ((c + .055) / 1.055) ** 2.4; return unreal.LinearColor(*[f(((h >> k) & 255) / 255) for k in (16, 8, 0)], 1)

def cloth_material(pattern, weave, normal):
    """One set of masks for every dye. SeekerAppearanceComponent sets the parameters from the wearer's seat; the defaults are seat A's."""
    g = Graph('M_SeekerDrape'); p, w, n = g.sample(pattern, ST.SAMPLERTYPE_LINEAR_COLOR), g.sample(weave, ST.SAMPLERTYPE_MASKS), g.sample(normal, ST.SAMPLERTYPE_NORMAL)
    figure = g.op('Add', g.op('Multiply', (w, 'R'), g.scalar('Stripes', 0)), g.op('Multiply', (w, 'G'), g.scalar('Bands', 0)))
    c = g.lerp(g.vector('Wool', dye(0x702E26)), g.vector('Second', dye(0x451B1A)), figure); c = g.lerp(c, g.vector('Shade', dye(0x451B1A)), (p, 'B')); c = g.lerp(c, g.vector('Trim', dye(0xA97C38)), (p, 'R')); c = g.lerp(c, g.vector('Paint', dye(0xC8B896)), (p, 'G'))
    g.out(g.op('Multiply', c, g.op('Multiply', (p, 'A'), g.number(2))), MP.MP_BASE_COLOR); g.out((w, 'B'), MP.MP_ROUGHNESS); g.out(g.number(.3), MP.MP_SPECULAR); g.out((n, 'RGB'), MP.MP_NORMAL)
    # The second UV set holds how loose each point hangs, and a phase. Loose cloth trails by Swing, in world centimetres, and stirs a little.
    uv = g.node('TextureCoordinate', coordinate_index=1); loose, phase = g.node('ComponentMask', r=True, g=False, b=False, a=False), g.node('ComponentMask', r=False, g=True, b=False, a=False); g.link(uv, loose); g.link(uv, phase)
    beat = g.node('Sine', period=1.0); g.link(g.op('Add', g.op('Multiply', g.node('Time'), g.number(.42)), phase), beat); stir = g.op('Multiply', g.node('VertexNormalWS'), g.op('Multiply', beat, g.scalar('Stir', 1.1)))
    # Cape moves the shoulder cape alone: what lies over a metre up before she is posed. The belt tails are still pinned at that height.
    up = g.node('ComponentMask', r=False, g=False, b=True, a=False); g.link(g.node('PreSkinnedPosition'), up); high = g.node('Saturate'); g.link(g.op('Multiply', g.op('Subtract', up, g.number(98)), g.number(.1)), high)
    cape = g.op('Multiply', g.vector('Cape', unreal.LinearColor(0, 0, 0, 0)), high)
    g.out(g.op('Multiply', g.op('Add', g.op('Add', g.vector('Swing', unreal.LinearColor(0, 0, 0, 0)), cape), stir), loose), MP.MP_WORLD_POSITION_OFFSET); return g.done()

def trim_material(color, grm):
    g = Graph('M_SeekerDrapeTrim'); c, o = g.sample(color, ST.SAMPLERTYPE_COLOR), g.sample(grm, ST.SAMPLERTYPE_MASKS); g.out((c, 'RGB'), MP.MP_BASE_COLOR); g.out((o, 'G'), MP.MP_ROUGHNESS); g.out((o, 'B'), MP.MP_METALLIC)
    g.out(g.op('Multiply', (c, 'RGB'), g.op('Multiply', (o, 'R'), g.scalar('Glow', 3.0))), MP.MP_EMISSIVE_COLOR); return g.done()

def mesh(name, slots):
    manny = unreal.load_asset(MANNY)
    if not manny: raise RuntimeError('Manny is missing: ' + MANNY)
    def options(target, props):
        for k, v in props.items():
            try: target.set_editor_property(k, v)
            except Exception as e: unreal.log_warning(f'OUTFIT option {k}: {e}')
    ui = unreal.FbxImportUI(); options(ui, dict(automated_import_should_detect_type=False, mesh_type_to_import=unreal.FBXImportType.FBXIT_SKELETAL_MESH, import_as_skeletal=True, import_mesh=True,
        skeleton=manny.get_editor_property('skeleton'), create_physics_asset=False, import_animations=False, import_materials=False, import_textures=False))
    options(ui.get_editor_property('skeletal_mesh_import_data'), dict(convert_scene=True, force_front_x_axis=False, convert_scene_unit=False, import_uniform_scale=1.0, use_t0_as_ref_pose=False, update_skeleton_reference_pose=False, import_morph_targets=False, import_mesh_lods=False,
        normal_import_method=unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS, normal_generation_method=unreal.FBXNormalGenerationMethod.MIKK_T_SPACE))
    a = run(name + '.fbx', name, unreal.FbxFactory(), ui)  # naming the factory keeps the importer whose axes these files were checked against
    mats = list(a.get_editor_property('materials')); found = []
    for i, x in enumerate(mats):
        slot = str(x.get_editor_property('material_slot_name'))
        if slot not in slots: raise RuntimeError(f'{name}: unexpected material slot {slot}')
        x.set_editor_property('material_interface', slots[slot]); mats[i] = x; found.append(slot)
    a.set_editor_property('materials', mats); EAL.save_loaded_asset(a, False); verify(name, a, manny, found, slots); return a

def verify(name, a, manny, found, slots):
    """The drape copies Manny's bones in play, so both must share names and bind pose."""
    A, B = unreal.SkeletalMeshComponent(), unreal.SkeletalMeshComponent(); A.set_skeletal_mesh_asset(a); B.set_skeletal_mesh_asset(manny); far = turned = 0.0; missing = []
    for i in range(B.get_num_bones()):
        n = B.get_bone_name(i); j = A.get_bone_index(n)
        if j < 0: missing.append(str(n)); continue
        p, q = A.get_ref_pose_transform(j), B.get_ref_pose_transform(i); far = max(far, (p.translation - q.translation).length()); dot = abs(p.rotation.x * q.rotation.x + p.rotation.y * q.rotation.y + p.rotation.z * q.rotation.z + p.rotation.w * q.rotation.w); turned = max(turned, 1 - min(dot, 1))
    b = a.get_bounds(); top = b.origin.z + b.box_extent.z; unreal.log(f'OUTFIT {name}: bones {A.get_num_bones()}, missing {missing}, offset {far:.4f} cm, rotation error {turned:.6f}, centre {b.origin.x:.1f} {b.origin.y:.1f}, top {top:.1f} cm, slots {found}')
    # Imported bounds may be padded, so only gross errors of scale or axis are refused.
    if missing or far > 0.05 or turned > 1e-4 or sorted(found) != sorted(slots) or not 120 < top < 230: raise RuntimeError(name + ' does not match Manny. See the OUTFIT line above.')

if os.environ.get('OUTFIT_CLOTH_ONLY'): # a change of the cloth's material alone leaves the mesh and the sheets as they are
    cloth_material(*[unreal.load_asset(f'{ROOT}/{n}') for n in ('T_Drape_Pattern', 'T_Drape_Cloth', 'T_Drape_Normal')]); unreal.log('OUTFIT CLOTH OK')
else:
    pattern = texture('T_Drape_Pattern', 'TC_BC7', 'TEXTUREGROUP_CHARACTER_SPECULAR'); weave = texture('T_Drape_Cloth', 'TC_MASKS', 'TEXTUREGROUP_CHARACTER_SPECULAR'); normal = texture('T_Drape_Normal', 'TC_NORMALMAP', 'TEXTUREGROUP_CHARACTER_NORMAL_MAP')
    color = texture('T_DrapeTrim_Color', 'TC_DEFAULT', 'TEXTUREGROUP_CHARACTER', True); grm = texture('T_DrapeTrim_GRM', 'TC_MASKS', 'TEXTUREGROUP_CHARACTER_SPECULAR')
    mesh('SKM_SeekerDrape', {'M_SeekerDrape': cloth_material(pattern, weave, normal), 'M_SeekerDrapeTrim': trim_material(color, grm)})
    unreal.log('OUTFIT IMPORT OK')
