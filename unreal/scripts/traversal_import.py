"""Makes the collision-only meshes in /Game/Hunt/Reach/Collision. Run in the editor's Python commandlet:

    python scripts/local_runtime.py traversal_import.py

Reads the same assets/reach/mesh files as reach_import.py, so the ground a player walks on has exactly the triangles of
the ground they see. Writes that one folder and nothing else. Run again after any change to the terrain or the stones.
"""
import array, os, re, struct
import unreal

HERE = os.path.dirname(os.path.abspath(__file__))
ART = os.path.join(os.path.dirname(HERE), 'assets', 'reach', 'mesh')
ROOT = '/Game/Hunt/Reach/Collision'
# The visible valley and its hidden physics surface use the same vertex positions.
# Keep extra triangles behind both rounded ends, including the coarse cells in the west.
with open(os.path.join(os.path.dirname(HERE), 'Calyx', 'Source', 'Calyx', 'WestReach.h'), encoding='utf-8') as header:
    extent = dict(re.findall(r'constexpr float (Radius|Extension) = ([0-9.]+)f;', header.read()))
REACH = float(extent['Radius']) + 850.
WEST = -float(extent['Extension'])
EAL = unreal.EditorAssetLibrary

def read(name):
    """One list of corners and one of triangles, every material section together."""
    d = open(os.path.join(ART, 'SM_Reach%s.lod0.reach' % name), 'rb').read()
    magic, count = struct.unpack_from('<4sI', d); assert magic == b'RCH1', name
    o, verts, tris = 8, [], []
    for _ in range(count):
        _, nv, nt = struct.unpack_from('<16sII', d, o); o += 24
        p = array.array('f'); p.frombytes(d[o:o + nv * 12]); o += nv * 48  # then normals, uvs and colours
        t = array.array('I'); t.frombytes(d[o:o + nt * 12]); o += nt * 12
        base = len(verts); verts += zip(*[iter(p)] * 3); tris += [(a + base, b + base, c + base) for a, b, c in zip(*[iter(t)] * 3)]
    return verts, tris

def near(verts, tris):
    """Only the ground a player can reach, with unused corners dropped."""
    inside = [(x - min(0., max(WEST, x))) ** 2 + y * y < REACH * REACH for x, y, _ in verts]
    tris = [t for t in tris if inside[t[0]] or inside[t[1]] or inside[t[2]]]
    new, out = {}, []
    for t in tris:
        for v in t:
            if v not in new: new[v] = len(out); out.append(verts[v])
    return out, [tuple(new[v] for v in t) for t in tris]

def dynamic(verts, tris):
    mesh, b = unreal.DynamicMesh(), unreal.GeometryScriptSimpleMeshBuffers()
    b.set_editor_property('vertices', [unreal.Vector(*v) for v in verts])
    # UE builds tangents even on a hidden collision mesh. Supply a planar channel for the builder.
    b.set_editor_property('uv0', [unreal.Vector2D((x + z * 0.23) / 256.0, (y - z * 0.37) / 256.0) for x, y, z in verts])
    b.set_editor_property('triangles', [unreal.IntVector(a, c, d) for a, d, c in tris])  # RCH1 winds the other way round
    unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(mesh, b, 0)
    return mesh

def asset(name, mesh, trace):
    path = '%s/SM_Walk%s' % (ROOT, name)
    if EAL.does_asset_exist(path) and not EAL.delete_asset(path): raise RuntimeError('could not replace ' + path)
    o = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
    for k, v in dict(enable_recompute_normals=True, enable_recompute_tangents=True, enable_nanite=False, enable_collision=True, collision_mode=trace).items(): o.set_editor_property(k, v)
    unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(mesh, path, o)
    sm = unreal.load_asset(path)
    if not sm: raise RuntimeError('was not created: ' + path)
    return path, sm

# Editor commandlets need no UI-only StaticMeshEditorSubsystem. Read the saved collision data directly.
COMPLEX, SIMPLE = unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE, unreal.CollisionTraceFlag.CTF_USE_DEFAULT

# ---- the ground. Not Nanite: its collision would come from the reduced fallback mesh, not from these triangles
verts, tris = near(*read('Ground'))
path, sm = asset('Ground', dynamic(verts, tris), COMPLEX)
built = sm.get_num_triangles(0)
if sm.get_editor_property('body_setup').get_editor_property('collision_trace_flag') != COMPLEX: raise RuntimeError('the ground lost its complex collision')
if built < len(tris) * .999: raise RuntimeError('the ground was simplified: %d of %d triangles' % (built, len(tris)))
if not EAL.save_asset(path, False): raise RuntimeError('could not save ' + path)
unreal.log('TRAVERSAL ground: %d triangles' % built)

# ---- stones. One convex hull each, so there is no crevice for a capsule to catch in
ground_only = '-reachgroundonly' in unreal.SystemLibrary.get_command_line().lower().split()
for name in (() if ground_only else ('BoulderA', 'BoulderB', 'Rubble')):
    mesh = dynamic(*read(name))
    path, sm = asset(name, mesh, SIMPLE)
    o = unreal.GeometryScriptCollisionFromMeshOptions()
    for k, v in dict(emit_transaction=False, method=unreal.GeometryScriptCollisionGenerationMethod.CONVEX_HULLS, auto_detect_spheres=False, auto_detect_boxes=False, auto_detect_capsules=False,
                     simplify_hulls=True, convex_hull_target_face_count=32, max_convex_hulls_per_mesh=1).items(): o.set_editor_property(k, v)
    # The source has split corners at UV seams. Enclose all sections together first,
    # otherwise Geometry Script treats each disconnected triangle as a separate hull.
    hull = unreal.DynamicMesh()
    unreal.GeometryScript_Containment.compute_mesh_convex_hull(mesh, hull, unreal.GeometryScriptMeshSelection(), unreal.GeometryScriptConvexHullOptions())
    unreal.GeometryScript_Collision.set_static_mesh_collision_from_mesh(hull, sm, o)
    hulls = len(sm.get_editor_property('body_setup').get_editor_property('agg_geom').get_editor_property('convex_elems'))
    if hulls != 1: raise RuntimeError('%s has %d hulls, expected 1' % (name, hulls))
    if not EAL.save_asset(path, False): raise RuntimeError('could not save ' + path)
    unreal.log('TRAVERSAL %s: one hull' % name)

unreal.log('TRAVERSAL IMPORT COMPLETE')
