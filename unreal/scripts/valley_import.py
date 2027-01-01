"""Makes /Game/Hunt/Valley from assets/valley/mesh. Run in the editor's Python commandlet, after valley_ground.py mesh:

    python scripts/local_runtime.py valley_import.py

What is drawn uses Nanite. What is walked on is a second, plain mesh of the same triangles, because a Nanite mesh collides with
its reduced stand-in. It borrows its textures and its water from /Game/Hunt/Reach, and replaces three meshes there: the first region's
ground, its water and the ground's collision, which have to end where the valley's pieces begin.
"""
import array, os, runpy, struct, time
import unreal

HERE = os.path.dirname(os.path.abspath(__file__))
ART = os.path.join(os.path.dirname(HERE), 'assets', 'valley')
ROOT = '/Game/Hunt/Valley'
EAL = unreal.EditorAssetLibrary; MEL = unreal.MaterialEditingLibrary; MP = unreal.MaterialProperty
tools = unreal.AssetToolsHelpers.get_asset_tools(); T0 = time.time(); problems = []; TEX = {}
say = lambda s: unreal.log('VALLEY %s  (%.0fs)' % (s, time.time() - T0))

# The material graph and the mesh reader are reach_import.py's own. Only ROOT differs.
source = open(os.path.join(HERE, 'reach_import.py'), encoding='utf-8').read()
for first, last in (('F1, F2, F3 = ', 'MAT = {}'), ('def lin(v)', "SOLID = (")):
    exec(source[source.index(first):source.index(last)], globals())

for n, kind in (('T_ReachStone_D', 'color'), ('T_ReachTurf_D', 'color'), ('T_ReachEarth_N', 'normal'), ('T_ReachMacro', 'linear')):
    TEX[n] = (unreal.load_asset('/Game/Hunt/Reach/Textures/' + n), kind); assert TEX[n][0], 'run reach_import.py first: missing ' + n
MAT = {'water': unreal.load_asset('/Game/Hunt/Reach/Materials/M_ReachWater')}; assert MAT['water']

# ---- the land. The vertex colour is the ground's own. Its alpha is how much of it is the first region's turf, mixed as M_ReachGround does
g = Graph('M_ValleyGround', nanite=True); uv = g.code(F2, 'return P.xy / 250;', P=g.P); M = g.macro()
far = g.tex('T_ReachMacro', g.code(F2, 'return (P.yx + P.z * float2(.5, .8)) / 9700;', P=g.P)); stone = g.tex('T_ReachStone_D', g.code(F2, 'return (P.xy + P.z * .6) / 520;', P=g.P))
g.out(MP.MP_BASE_COLOR, g.code(F3, '''float3 turf = lerp(B, float3(.20, .18, .065), M.r * .5);
float3 land = pow(V, 2.2) * (.55 + .45 * dot(C, float3(.9, .9, .9))) * lerp(.80, 1.20, M.g * .6 + W.r * .4);
land = lerp(dot(land, float3(.3, .6, .1)).xxx, land, .72) * .80; return lerp(land, turf, A);''', V=g.V, A=g.VA, M=M, W=far, B=g.tex('T_ReachTurf_D', uv), C=stone))
g.out(MP.MP_ROUGHNESS, g.k(.93)); g.out(MP.MP_SPECULAR, g.k(.2)); g.out(MP.MP_NORMAL, g.tex('T_ReachEarth_N', uv)); MAT['valley'] = g.done()

# ---- one plain material for every placeholder. Each shape brings its colour, and how brightly it glows
g = Graph('M_ValleyMark', nanite=True); tint = g.E('PerInstanceCustomData3Vector', data_index=0); glow = g.E('PerInstanceCustomData', data_index=3)
g.out(MP.MP_BASE_COLOR, g.code(F3, 'return C * lerp(.75, 1.15, M.r);', C=tint, M=g.macro())); g.out(MP.MP_EMISSIVE_COLOR, g.code(F3, 'return C * G;', C=tint, G=glow)); g.out(MP.MP_ROUGHNESS, g.k(.85)); g.out(MP.MP_SPECULAR, g.k(.25)); MAT['mark'] = g.done()
say('materials')

NEW = unreal.GeometryScript_NewAssetUtils
def fresh(path):
    if EAL.does_asset_exist(path) and not EAL.delete_asset(path): raise RuntimeError('could not replace ' + path)
    return path
def drawn(name):
    keys = []; dm, _ = dynamic(os.path.join(ART, 'mesh', name + '.lod0.reach'), keys); nanite = keys != ['water']
    o = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
    for k, v in dict(enable_collision=False, enable_recompute_normals=False, enable_recompute_tangents=True, enable_nanite=nanite).items(): o.set_editor_property(k, v)
    if nanite: ns = o.get_editor_property('nanite_settings'); ns.set_editor_property('enabled', True); o.set_editor_property('nanite_settings', ns)
    path = fresh(ROOT + '/Meshes/' + name); NEW.create_new_static_mesh_asset_from_mesh(dm, path, o); sm = unreal.load_asset(path); assert sm, 'mesh was not created: ' + name
    sm.set_editor_property('static_materials', [unreal.StaticMaterial(material_interface=MAT[k], material_slot_name=k) for k in keys]); EAL.save_asset(path, False)
def solid(name):
    dm = unreal.DynamicMesh(); total = 0
    for _, p, n, uv, c, t in read(os.path.join(ART, 'mesh', name + '.lod0.reach')):
        b = unreal.GeometryScriptSimpleMeshBuffers(); pts = list(zip(*[iter(p)] * 3)); tris = list(zip(*[iter(t)] * 3)); new = {}; total += len(tris)
        for tri in tris:                    # only the corners in use
            for v in tri: new.setdefault(v, len(new))
        pts = [pts[v] for v in new]
        b.set_editor_property('vertices', [unreal.Vector(*v) for v in pts]); b.set_editor_property('uv0', [unreal.Vector2D(x / 256., y / 256.) for x, y, z in pts])
        b.set_editor_property('triangles', [unreal.IntVector(new[a], new[d], new[e]) for a, e, d in tris]); unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(dm, b, 0)
    o = unreal.GeometryScriptCreateNewStaticMeshAssetOptions(); flag = unreal.CollisionTraceFlag.CTF_USE_COMPLEX_AS_SIMPLE
    for k, v in dict(enable_recompute_normals=True, enable_recompute_tangents=True, enable_nanite=False, enable_collision=True, collision_mode=flag).items(): o.set_editor_property(k, v)
    path = fresh(ROOT + '/Collision/' + name); NEW.create_new_static_mesh_asset_from_mesh(dm, path, o); sm = unreal.load_asset(path); assert sm, 'mesh was not created: ' + name
    if sm.get_num_triangles(0) < total * .999 or sm.get_editor_property('body_setup').get_editor_property('collision_trace_flag') != flag: raise RuntimeError(name + ' lost triangles or its collision')
    if not EAL.save_asset(path, False): raise RuntimeError('could not save ' + path)

names = sorted(f.split('.')[0] for f in os.listdir(os.path.join(ART, 'mesh')) if f.endswith('.reach')); walk = [n for n in names if n.startswith('SM_Walk')]
assert len(names) > 200, 'assets/valley/mesh is incomplete: run valley_ground.py mesh'
wanted = {ROOT + ('/Collision/' if n in walk else '/Meshes/') + n for n in names}
for old in EAL.list_assets(ROOT, recursive=True):     # a piece that the valley no longer has
    if old.split('.')[0] not in wanted and '/Materials/' not in old: EAL.delete_asset(old.split('.')[0])
with unreal.ScopedSlowTask(len(names), 'Importing the valley') as bar:
    for n in names: bar.enter_progress_frame(1, n); (solid if n in walk else drawn)(n)

# ---- the first region's own ground and creek
exec(source[source.index('SOLID = ('):source.index('names = sorted(')], globals())
ART = os.path.join(os.path.dirname(HERE), 'assets', 'reach'); ROOT = '/Game/Hunt/Reach'; MAT['ground'] = unreal.load_asset(ROOT + '/Materials/M_ReachGround'); assert MAT['ground']
mesh('SM_ReachGround'); mesh('SM_ReachWater')
runpy.run_path(os.path.join(HERE, 'traversal_import.py'), init_globals={'GROUND_ONLY': True})
for p in problems: unreal.log_warning('VALLEY PROBLEM ' + p)
unreal.log('VALLEY IMPORT COMPLETE: %d drawn, %d solid, %d problems (%.0fs)' % (len(names) - len(walk), len(walk), len(problems), time.time() - T0))
