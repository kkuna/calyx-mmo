# Imports the Seeker and the jaw-spring mantle into /Game/Hunt/Seeker. Runs inside the Unreal 5.9 editor or its Python commandlet.
# Safe to run again: it updates the same assets. Needs assets/seeker/import/ and Epic's Manny mesh already in the project.
import os, unreal
try: HERE = os.path.dirname(os.path.abspath(__file__))
except NameError: HERE = os.path.join(unreal.Paths.convert_relative_path_to_full(unreal.Paths.project_dir()), '..', 'scripts')
SRC = os.path.normpath(os.path.join(HERE, '..', 'assets', 'seeker', 'import')); ROOT = '/Game/Hunt/Seeker'
MANNY = '/Game/Characters/Mannequins/Meshes/SKM_Manny_Simple'
EAL = unreal.EditorAssetLibrary; MEL = unreal.MaterialEditingLibrary; MP = unreal.MaterialProperty; tools = unreal.AssetToolsHelpers.get_asset_tools()

def run(file, name, factory=None, options=None):
    path = os.path.join(SRC, file)
    if not os.path.isfile(path): raise RuntimeError('missing ' + path)
    t = unreal.AssetImportTask()
    for k, v in dict(filename=path, destination_path=ROOT, destination_name=name, automated=True, replace_existing=True, save=False).items(): t.set_editor_property(k, v)
    if factory: t.set_editor_property('factory', factory)
    if options: t.set_editor_property('options', options)
    tools.import_asset_tasks([t]); a = unreal.load_asset(f'{ROOT}/{name}')
    if not a: raise RuntimeError('import failed: ' + file)
    return a

def texture(name, kind):
    t = run(name + '.png', name, unreal.TextureFactory())
    t.set_editor_property('srgb', kind == 'color'); t.set_editor_property('flip_green_channel', False)
    t.set_editor_property('compression_settings', {'color': unreal.TextureCompressionSettings.TC_DEFAULT, 'masks': unreal.TextureCompressionSettings.TC_MASKS, 'normal': unreal.TextureCompressionSettings.TC_NORMALMAP}[kind])
    t.set_editor_property('lod_group', {'color': unreal.TextureGroup.TEXTUREGROUP_CHARACTER, 'masks': unreal.TextureGroup.TEXTUREGROUP_CHARACTER_SPECULAR, 'normal': unreal.TextureGroup.TEXTUREGROUP_CHARACTER_NORMAL_MAP}[kind])
    EAL.save_loaded_asset(t, False); return t

def material(name, color, orm, normal, skin=False):
    path = f'{ROOT}/{name}'
    if EAL.does_asset_exist(path): m = unreal.load_asset(path); MEL.delete_all_material_expressions(m)
    else: m = tools.create_asset(name, ROOT, unreal.Material, unreal.MaterialFactoryNew())
    m.set_editor_property('used_with_skeletal_mesh', True)
    m.set_editor_property('shading_model', unreal.MaterialShadingModel.MSM_PREINTEGRATED_SKIN if skin else unreal.MaterialShadingModel.MSM_DEFAULT_LIT)
    ST = unreal.MaterialSamplerType
    def sample(t, kind, y): e = MEL.create_material_expression(m, unreal.MaterialExpressionTextureSample, -600, y); e.set_editor_property('texture', t); e.set_editor_property('sampler_type', kind); return e
    def const(v, y): e = MEL.create_material_expression(m, unreal.MaterialExpressionConstant, -600, y); e.set_editor_property('r', v); return e
    def put(e, prop, out=''):
        if not MEL.connect_material_property(e, out, prop): raise RuntimeError(f'{name}: could not connect {prop}')
    c, o, n = sample(color, ST.SAMPLERTYPE_COLOR, 0), sample(orm, ST.SAMPLERTYPE_MASKS, 280), sample(normal, ST.SAMPLERTYPE_NORMAL, 560)
    put(c, MP.MP_BASE_COLOR, 'RGB'); put(o, MP.MP_AMBIENT_OCCLUSION, 'R'); put(o, MP.MP_ROUGHNESS, 'G'); put(o, MP.MP_METALLIC, 'B'); put(n, MP.MP_NORMAL, 'RGB')
    if skin:
        s = MEL.create_material_expression(m, unreal.MaterialExpressionConstant3Vector, -600, 840); s.set_editor_property('constant', unreal.LinearColor(0.42, 0.11, 0.06, 1)); put(s, MP.MP_SUBSURFACE_COLOR); put(const(0.4, 1000), MP.MP_OPACITY); put(const(0.42, 1100), MP.MP_SPECULAR)
    MEL.recompile_material(m); EAL.save_loaded_asset(m, False); return m

def mesh(name, slots):
    manny = unreal.load_asset(MANNY)
    if not manny: raise RuntimeError('Manny is missing: ' + MANNY)
    ui = unreal.FbxImportUI()
    for k, v in dict(automated_import_should_detect_type=False, mesh_type_to_import=unreal.FBXImportType.FBXIT_SKELETAL_MESH, import_as_skeletal=True, import_mesh=True,
        skeleton=manny.get_editor_property('skeleton'), create_physics_asset=False, import_animations=False, import_materials=False, import_textures=False).items():
        try: ui.set_editor_property(k, v)
        except Exception as e: unreal.log_warning(f'SEEKER option {k}: {e}')
    d = ui.get_editor_property('skeletal_mesh_import_data')
    for k, v in dict(convert_scene=True, force_front_x_axis=False, convert_scene_unit=False, import_uniform_scale=1.0, use_t0_as_ref_pose=False, update_skeleton_reference_pose=False, import_morph_targets=False, import_mesh_lo_ds=False,
        normal_import_method=unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS, normal_generation_method=unreal.FBXNormalGenerationMethod.MIKK_T_SPACE).items():
        try: d.set_editor_property(k, v)
        except Exception as e: unreal.log_warning(f'SEEKER option {k}: {e}')
    a = run(name + '.fbx', name, unreal.FbxFactory(), ui)  # naming the factory keeps the importer whose axes these files were checked against
    mats = list(a.get_editor_property('materials')); found = []
    for i, x in enumerate(mats):
        slot = str(x.get_editor_property('material_slot_name')); hit = next((s for s in slots if slot.startswith(s)), list(slots)[min(i, len(slots) - 1)]); x.set_editor_property('material_interface', slots[hit]); mats[i] = x; found.append(f'{slot} -> {hit}')
    a.set_editor_property('materials', mats); EAL.save_loaded_asset(a, False); verify(name, a, manny, found, len(slots)); return a

def verify(name, a, manny, found, slots):
    """The Seeker copies Manny's bones in play, so both must share names, parents and bind pose."""
    A, B = unreal.SkeletalMeshComponent(), unreal.SkeletalMeshComponent(); A.set_skeletal_mesh_asset(a); B.set_skeletal_mesh_asset(manny); far = turned = 0.0; missing = []
    for i in range(B.get_num_bones()):
        n = B.get_bone_name(i); j = A.get_bone_index(n)
        if j < 0: missing.append(str(n)); continue
        p, q = A.get_ref_pose_transform(j), B.get_ref_pose_transform(i); far = max(far, (p.translation - q.translation).length()); dot = abs(p.rotation.x * q.rotation.x + p.rotation.y * q.rotation.y + p.rotation.z * q.rotation.z + p.rotation.w * q.rotation.w); turned = max(turned, 1 - min(dot, 1))
    b = a.get_bounds(); height = b.origin.z + b.box_extent.z; unreal.log(f'SEEKER {name}: bones {A.get_num_bones()}, missing {missing}, offset {far:.4f} cm, rotation error {turned:.6f}, top {height:.1f} cm, slots {found}')
    if missing or far > 0.05 or turned > 1e-4 or len(found) != slots or not 150 < height < 215: raise RuntimeError(name + ' does not match Manny. See the SEEKER line above.')

T = {n: texture(n, k) for s in ('Seeker', 'Mantle') for n, k in ((f'T_{s}_BaseColor', 'color'), (f'T_{s}_ORM', 'masks'), (f'T_{s}_Normal', 'normal'))}
body = [T['T_Seeker_BaseColor'], T['T_Seeker_ORM'], T['T_Seeker_Normal']]
mesh('SKM_Seeker', {'M_Seeker_Outfit': material('M_Seeker_Outfit', *body), 'M_Seeker_Skin': material('M_Seeker_Skin', *body, skin=True)})
mesh('SKM_SeekerMantle', {'M_SeekerMantle': material('M_SeekerMantle', T['T_Mantle_BaseColor'], T['T_Mantle_ORM'], T['T_Mantle_Normal'])})
unreal.log('SEEKER IMPORT OK')
