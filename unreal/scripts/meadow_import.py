# Imports the near-camera meadow into /Game/Hunt/Meadow: twelve small meshes, nothing else. Run in the editor's Python commandlet:
#
#     python scripts/local_runtime.py meadow_import.py
#
# Needs reach_import.py to have run once. The meshes wear its M_ReachPlant as it is, so no shader compiles. Re-run any time:
# it overwrites /Game/Hunt/Meadow only. Reads assets/meadow/mesh, made by meadow_build.py.
import array, os, runpy, struct
import unreal
HERE = os.path.dirname(os.path.abspath(__file__)); ART = os.path.join(os.path.dirname(HERE), 'assets', 'meadow', 'mesh'); ROOT = '/Game/Hunt/Meadow/Meshes'
EAL = unreal.EditorAssetLibrary
PLANT = unreal.load_asset('/Game/Hunt/Reach/Materials/M_ReachPlant'); assert PLANT, 'run reach_import.py first: the meadow uses its plant material'
NAMES = ['SM_Meadow' + n for n in ('SeedA', 'SeedB', 'SeedC', 'BladeA', 'BladeB', 'DaisyA', 'DaisyB', 'PoppyA', 'PoppyB', 'BellA', 'BellB', 'Butter')]
PAINTED = ('Seed', 'Blade', 'Poppy')  # EmeraldReach.cpp recolours these from their vertex colours at runtime
lods_ = runpy.run_path(os.path.join(HERE, 'reach_lods.py')); set_sizes = lods_['set_sizes']
lods_['SWITCH'].update(runpy.run_path(os.path.join(HERE, 'meadow_layout.py'))['SWITCH'])  # metres at which each coarser LOD takes over

def lin(v): return v / 12.92 if v <= .04045 else ((v + .055) / 1.055) ** 2.4
LIN = [lin(i / 255.) for i in range(256)]  # the builder stores colours as sRGB bytes, the shader reads the bytes
def dynamic(path):
    """One LOD as a dynamic mesh, and the distance of its farthest corner."""
    d = open(path, 'rb').read(); magic, count = struct.unpack_from('<4sI', d); assert magic == b'RCH1' and count == 1, path
    name, nv, nt = struct.unpack_from('<16sII', d, 8); assert name.rstrip(b'\0') == b'plant', path; o = 32; part = []
    for w in (3, 3, 2, 4): a = array.array('f'); a.frombytes(d[o:o + nv * w * 4]); o += nv * w * 4; part.append(a)
    t = array.array('I'); t.frombytes(d[o:o + nt * 12]); assert o + nt * 12 == len(d), path
    V, V2, C, I = unreal.Vector, unreal.Vector2D, unreal.LinearColor, unreal.IntVector; it = lambda a, w: zip(*[iter(a)] * w); p, n, uv, c = part; b = unreal.GeometryScriptSimpleMeshBuffers(); dm = unreal.DynamicMesh()
    b.set_editor_property('vertices', [V(*x) for x in it(p, 3)]); b.set_editor_property('normals', [V(*x) for x in it(n, 3)]); b.set_editor_property('uv0', [V2(*x) for x in it(uv, 2)])
    b.set_editor_property('vertex_colors', [C(*[LIN[int(v * 255 + .5)] for v in x[:3]], x[3]) for x in it(c, 4)]); b.set_editor_property('triangles', [I(x, z, y) for x, y, z in it(t, 3)])
    unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(dm, b, 0); return dm, max(x * x + y * y + z * z for x, y, z in it(p, 3)) ** .5

def mesh(name):
    made = [dynamic(os.path.join(ART, '%s.lod%d.reach' % (name, i))) for i in range(3)]; path = ROOT + '/' + name
    opt = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
    for k, v in dict(enable_collision=False, enable_recompute_normals=False, enable_recompute_tangents=True, enable_nanite=False).items(): opt.set_editor_property(k, v)
    if EAL.does_asset_exist(path): EAL.delete_asset(path)
    unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh_lods([m for m, _ in made], path, opt)
    sm = unreal.load_asset(path); assert sm, 'mesh was not created: ' + name
    if any(k in name for k in PAINTED): sm.set_editor_property('allow_cpu_access', True)
    sm.set_editor_property('static_materials', [unreal.StaticMaterial(material_interface=PLANT, material_slot_name='plant')])
    set_sizes(sm, name, made[0][1], 3)
    if not EAL.save_asset(path, False): raise RuntimeError('could not save ' + name)

missing = [n for n in NAMES for i in range(3) if not os.path.exists(os.path.join(ART, '%s.lod%d.reach' % (n, i)))]; assert not missing, 'run meadow_build.py first: missing %s' % missing
with unreal.ScopedSlowTask(len(NAMES), 'Importing the meadow') as bar:
    for n in NAMES: bar.enter_progress_frame(1, n); mesh(n)
unreal.log('MEADOW IMPORT COMPLETE: %d meshes, 0 problems' % len(NAMES))
