"""Import the local Adman workshop set for the western Reach, without a network or Fab plugin.

Download the FBX archive from the collection listed in design/west-reach.md.
Save it as cache/fab-inspect/SourceArt/medievalassetpack.zip before running
python scripts/local_runtime.py workshop_props.py. The models remain optional.
"""
import os
import struct
import zipfile

import unreal

BASE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HERE = os.path.join(BASE, 'Calyx')
PROJECT = os.path.join(HERE, 'Calyx.uproject')
SRC = os.path.join(BASE, 'cache', 'fab-inspect', 'SourceArt')
ROOT = '/Game/Hunt/LocalFab/Workshop'
DISK = os.path.join(HERE, 'Content', 'Hunt', 'LocalFab', 'Workshop')

# Read from the FBX files: size in cm on Unreal's X, Y, Z, and source triangles. Every file has one mesh, one material
# slot, an untransformed node, and its base centred on the origin.
PROPS = {
    'LanternRound': ((33.083, 25.933, 42.832), 8816),
    'WoodenCrate': ((72.000, 72.000, 72.963), 1280),
    'SackTied': ((64.005, 64.005, 85.943), 1344),
    'Bucket': ((49.253, 53.179, 40.901), 5632),
    'Barrle1': ((82.283, 82.283, 99.247), 3324),
}
METALLIC = {'LanternRound'}
TOLERANCE = 0.1  # cm
FLIP_GREEN = False  # the normal maps measured as DirectX style, which is what Unreal expects

EAL = unreal.EditorAssetLibrary
MEL = unreal.MaterialEditingLibrary
NOTIFY = unreal.PropertyAccessChangeNotifyMode
tools = unreal.AssetToolsHelpers.get_asset_tools()


def need(ok, message):
    if not ok:
        raise RuntimeError('WEST workshop: ' + message)


def pick(kind, name):
    """An enum entry by name, however Unreal's Python splits the words."""
    plain = lambda s: s.replace('_', '').upper()
    found = [n for n in dir(kind) if plain(n) == plain(name)]
    need(found, 'no %s in %s' % (name, kind))
    return getattr(kind, found[0])


TC = lambda n: pick(unreal.TextureCompressionSettings, n)
TG = lambda n: pick(unreal.TextureGroup, n)
ST = lambda n: pick(unreal.MaterialSamplerType, n)
MP = lambda n: pick(unreal.MaterialProperty, n)
# suffix: sRGB, compression, texture group, sampler, output pin, material input
MAPS = {
    'BaseColor': (True, TC('TC_Default'), TG('TEXTUREGROUP_World'), ST('SAMPLERTYPE_Color'), 'RGB', MP('MP_BaseColor')),
    'Normal': (False, TC('TC_Normalmap'), TG('TEXTUREGROUP_WorldNormalMap'), ST('SAMPLERTYPE_Normal'), 'RGB', MP('MP_Normal')),
    'Roughness': (False, TC('TC_Masks'), TG('TEXTUREGROUP_WorldSpecular'), ST('SAMPLERTYPE_Masks'), 'R', MP('MP_Roughness')),
    'Metallic': (False, TC('TC_Masks'), TG('TEXTUREGROUP_WorldSpecular'), ST('SAMPLERTYPE_Masks'), 'R', MP('MP_Metallic')),
}


def maps_of(name):
    return [m for m in MAPS if m != 'Metallic' or name in METALLIC]


def source(file):
    return os.path.join(SRC, file)


def prepare_sources():
    """Read just the mesh and map files we use. The archive also contains a Blender project."""
    prefix = 'MedievalAssetPack/'
    paths = {}
    for name in PROPS:
        paths[name + '.fbx'] = prefix + 'Props/Medieval1.fbx_' + name + '.fbx'
        for kind in maps_of(name):
            image = name + '_' + kind + '.png'
            paths[image] = prefix + 'Textures/MedievalAssetsWithoutTextures3_' + image
    missing = [f for f in paths if not os.path.isfile(source(f))]
    if not missing:
        return
    archive = source('medievalassetpack.zip')
    need(os.path.isfile(archive), 'place the licensed FBX zip at ' + archive)
    with zipfile.ZipFile(archive) as pack:
        for filename in missing:
            item = pack.getinfo(paths[filename])
            need(0 < item.file_size < 32 * 1024 * 1024, 'unexpected file size for ' + filename)
            data = pack.read(item)
            with open(source(filename), 'xb') as file:
                file.write(data)


def check_before_writing():
    """Nothing is written until this has passed. Returns each texture's pixel size."""
    same = lambda a, b: os.path.normcase(os.path.realpath(a)) == os.path.normcase(os.path.realpath(b))
    full = unreal.Paths.convert_relative_path_to_full
    open_project = full(unreal.Paths.get_project_file_path())
    need(same(open_project, PROJECT), 'refusing to write: the open project is %s, not %s' % (open_project, PROJECT))
    content = full(unreal.Paths.project_content_dir())
    need(same(content, os.path.join(HERE, 'Content')), 'refusing to write: unexpected content folder ' + content)
    version = unreal.SystemLibrary.get_engine_version()
    need(version.startswith('5.9'), 'expected Unreal 5.9, this is ' + version)

    prepare_sources()
    sizes = {}
    expected = set()
    for name in PROPS:
        path = source(name + '.fbx')
        need(os.path.isfile(path), 'missing ' + path)
        with open(path, 'rb') as f:
            need(f.read(18) == b'Kaydara FBX Binary', 'not a binary FBX: ' + path)
        expected.update({'SM_' + name, 'M_' + name})
        for kind in maps_of(name):
            path = source('%s_%s.png' % (name, kind))
            need(os.path.isfile(path), 'missing ' + path)
            with open(path, 'rb') as f:
                head = f.read(24)
            need(head[:8] == b'\x89PNG\r\n\x1a\n' and len(head) == 24, 'not a PNG: ' + path)
            sizes[name, kind] = struct.unpack('>II', head[16:24])
            expected.add('T_%s_%s' % (name, kind))
    need(len(sizes) == 16 and len(expected) == 26, 'the lists in this script do not add up')
    strays = sorted(os.path.join(d, f) for d, _, files in os.walk(DISK) for f in files
                    if d != DISK or os.path.splitext(f)[0] not in expected)
    need(not strays, 'files this script did not make are in the target folder: %s' % strays)
    return sizes


def existing(asset, kind):
    """The asset from an earlier run, or None. A different type under the same name stops the run."""
    path = '%s/%s' % (ROOT, asset)
    if not EAL.does_asset_exist(path):
        return None
    found = unreal.load_asset(path)
    need(isinstance(found, kind), '%s exists but is not a %s' % (path, kind.__name__))
    return found


def bring(file, asset, kind, factory, options=None):
    existing(asset, kind)
    task = unreal.AssetImportTask()
    # Naming the factory keeps the legacy importer; Interchange would take over otherwise.
    for k, v in dict(filename=file, destination_path=ROOT, destination_name=asset, automated=True, replace_existing=True,
                     replace_existing_settings=True, save=False, factory=factory).items():
        task.set_editor_property(k, v)
    if options:
        task.set_editor_property('options', options)
    tools.import_asset_tasks([task])
    made = [str(p).split('.')[0] for p in task.get_editor_property('imported_object_paths')]
    need(made == ['%s/%s' % (ROOT, asset)], '%s imported as %s, expected only %s' % (file, made, asset))
    return existing(asset, kind)


def save(asset):
    need(EAL.save_loaded_asset(asset, False), 'could not save ' + asset.get_path_name())
    need(os.path.isfile(os.path.join(DISK, asset.get_name() + '.uasset')), 'not on disk after saving: ' + asset.get_name())


def texture(name, kind, size):
    asset = 'T_%s_%s' % (name, kind)
    srgb, compression, group = MAPS[kind][:3]
    t = bring(source('%s_%s.png' % (name, kind)), asset, unreal.Texture2D, unreal.TextureFactory())
    # The largest use in the valley is a crate by the road. Cap texture mips at gameplay distance.
    want = dict(max_texture_size=1024, compression_settings=compression, lod_group=group, flip_green_channel=FLIP_GREEN and kind == 'Normal', srgb=srgb)
    for k, v in want.items():  # one rebuild, on the last, instead of one for each
        t.set_editor_property(k, v, NOTIFY.ALWAYS if k == 'srgb' else NOTIFY.NEVER)
    for k, v in want.items():
        need(t.get_editor_property(k) == v, '%s: %s did not stay %s' % (asset, k, v))
    got = (t.blueprint_get_size_x(), t.blueprint_get_size_y())
    need(size == (2048, 2048) and got in (size, (1024, 1024)), '%s is %s pixels, the PNG is %s' % (asset, got, size))
    save(t)
    return t


def can_compile():
    """A commandlet has no renderer unless asked for one, and recompile_material raises without it."""
    line = unreal.SystemLibrary.get_command_line().lower()
    return '-nullrhi' not in line and ('-run=' not in line or '-allowcommandletrendering' in line)


def material(name, textures):
    asset = 'M_' + name
    m = existing(asset, unreal.Material)
    if m:
        MEL.delete_all_material_expressions(m)
    else:
        m = tools.create_asset(asset, ROOT, unreal.Material, unreal.MaterialFactoryNew())
        need(m, 'could not create ' + asset)
    # The cart, depot and lookout share each mesh through HISM components.
    # Without this permutation the cooked game substitutes plain grey material.
    m.set_editor_property('used_with_instanced_static_meshes', True)
    need(m.get_editor_property('used_with_instanced_static_meshes'), asset + ': instanced usage disabled')
    wired = {}
    for i, (kind, t) in enumerate(textures.items()):
        sampler, pin, prop = MAPS[kind][3:]
        e = MEL.create_material_expression(m, unreal.MaterialExpressionTextureSample, -500, i * 280)
        e.set_editor_property('texture', t)
        e.set_editor_property('sampler_type', sampler)
        need(MEL.connect_material_property(e, pin, prop), '%s: could not connect %s' % (asset, kind))
        wired[kind] = (prop, e)
    if 'Metallic' not in textures:
        e = MEL.create_material_expression(m, unreal.MaterialExpressionConstant, -500, 840)
        e.set_editor_property('r', 0.0)
        need(MEL.connect_material_property(e, '', MP('MP_Metallic')), asset + ': could not connect metallic 0')
        wired['Metallic'] = (MP('MP_Metallic'), e)
    # Always notifying makes the material take in the new graph, renderer or not.
    m.set_editor_property('two_sided', False, NOTIFY.ALWAYS)
    if can_compile():
        errors = [str(e) for e in (MEL.recompile_material(m) or [])]
        need(not errors, '%s does not compile: %s' % (asset, errors))
    for kind, (prop, e) in wired.items():
        need(MEL.get_material_property_input_node(m, prop) == e, '%s: %s is not connected' % (asset, kind))
        if kind in textures:
            need(e.get_editor_property('texture') == textures[kind], '%s: wrong texture on %s' % (asset, kind))
            need(e.get_editor_property('sampler_type') == MAPS[kind][3], '%s: wrong sampler on %s' % (asset, kind))
    save(m)
    return m


def fbx_options():
    ui = unreal.FbxImportUI()
    for k, v in dict(automated_import_should_detect_type=False, mesh_type_to_import=unreal.FBXImportType.FBXIT_STATIC_MESH,
                     import_as_skeletal=False, import_mesh=True, import_animations=False, import_materials=False,
                     import_textures=False, override_full_name=True).items():
        ui.set_editor_property(k, v)
    o = ui.get_editor_property('static_mesh_import_data')
    # transform_vertex_to_absolute has to stay on: the Y-up to Z-up turn is applied to the node, and is lost without it.
    for k, v in dict(import_translation=unreal.Vector(0, 0, 0), import_rotation=unreal.Rotator(0, 0, 0), import_uniform_scale=1.0,
                     convert_scene=True, force_front_x_axis=False, convert_scene_unit=True, transform_vertex_to_absolute=True,
                     bake_pivot_in_vertex=False, combine_meshes=True, import_mesh_lods=False, auto_generate_collision=False,
                     build_nanite=False, remove_degenerates=True, generate_lightmap_u_vs=False,
                     normal_import_method=unreal.FBXNormalImportMethod.FBXNIM_IMPORT_NORMALS,
                     normal_generation_method=unreal.FBXNormalGenerationMethod.MIKK_T_SPACE).items():
        o.set_editor_property(k, v)
    return ui


def mesh(name, mat, api):
    asset = 'SM_' + name
    size, source_triangles = PROPS[name]
    sm = bring(source(name + '.fbx'), asset, unreal.StaticMesh, unreal.FbxFactory(), fbx_options())

    box = sm.get_bounding_box()
    low = (box.min.x, box.min.y, box.min.z)
    high = (box.max.x, box.max.y, box.max.z)
    got = tuple(b - a for a, b in zip(low, high))
    need(all(abs(a - b) <= TOLERANCE for a, b in zip(got, size)), '%s measures %s cm, expected %s' % (asset, got, size))
    off = ((low[0] + high[0]) / 2, (low[1] + high[1]) / 2, low[2])
    need(all(abs(v) <= TOLERANCE for v in off), '%s: base centre is %s cm from the origin' % (asset, off))
    triangles = sm.get_num_triangles(0)
    need(.98 * source_triangles <= triangles <= source_triangles, '%s has %d triangles, the FBX has %d' % (asset, triangles, source_triangles))

    slots = len(sm.get_editor_property('static_materials'))
    need(slots == 1, '%s has %d material slots, expected 1' % (asset, slots))
    for i in range(slots):
        sm.set_material(i, mat)
        need(sm.get_material(i) == mat, '%s: slot %d did not take its material' % (asset, i))

    # Unreal retains collision on reimport. Replace the previous body rather than accumulating hulls.
    if api.get_convex_collision_count(sm) or api.get_simple_collision_count(sm):
        need(api.remove_collisions(sm), asset + ': could not clear old collision')
    shape = pick(unreal.ScriptCollisionShapeType, 'NDOP26')
    need(api.add_simple_collisions(sm, shape) >= 0, asset + ': collision generation failed')
    hulls = api.get_convex_collision_count(sm)
    need(hulls == 1, '%s has %d collision hulls, expected 1' % (asset, hulls))
    save(sm)
    return 'WEST workshop %s: %.1f x %.1f x %.1f cm, %d triangles, %d slot, %d collision hull' % ((asset,) + got + (triangles, slots, hulls))


def main():
    sizes = check_before_writing()
    api = unreal.get_default_object(unreal.StaticMeshEditorSubsystem)
    need(api, 'no static mesh editor subsystem')
    lines = []
    for name in PROPS:
        textures = {kind: texture(name, kind, sizes[name, kind]) for kind in maps_of(name)}
        lines.append(mesh(name, material(name, textures), api))
    files = sorted(f for f in os.listdir(DISK) if f.endswith('.uasset'))
    need(len(files) == 26, '%d assets on disk, expected 26' % len(files))
    for line in lines:
        unreal.log(line)
    unreal.log('WEST workshop OK: 5 meshes, 5 materials (%s), 16 textures in %s' % ('compiled' if can_compile() else 'wired, not compiled: no renderer', ROOT))


main()
