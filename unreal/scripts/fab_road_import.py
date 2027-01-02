"""Makes /Game/Hunt/LocalFab/Road: scanned asphalt, rail, barriers, car shells and scrap for the old road, from free listings on Fab.

Run fab_road_prep.py in Blender first, then from unreal:

    python scripts/local_runtime.py fab_road_import.py

Needs no network and no Fab plugin. The game plays the same without it: CalyxLandmarks.cpp draws these only when all are there, each in the place of a
generated piece or beside them, and what is solid never comes from them. See design/old-road.md.
"""
import array, json, os, struct, time
import unreal

HERE = os.path.dirname(os.path.abspath(__file__)); WORK = os.path.join(os.path.dirname(HERE), 'cache', 'fab-inspect', 'SourceArt', 'road', 'work'); ROOT = '/Game/Hunt/LocalFab/Road'
EAL = unreal.EditorAssetLibrary; MEL = unreal.MaterialEditingLibrary; MP = unreal.MaterialProperty; tools = unreal.AssetToolsHelpers.get_asset_tools(); T0 = time.time(); problems = []; TEX = {}
if not os.path.isfile(os.path.join(WORK, 'road.json')): raise RuntimeError('FABROAD run fab_road_prep.py first. See "Roads and wrecks" in art/README.md')
INFO = json.load(open(os.path.join(WORK, 'road.json'), encoding='utf-8')); MEAN = INFO['mean']; C, G = unreal.TextureCompressionSettings, unreal.TextureGroup


FAST = os.environ.get('FABROAD_ONLY') == 'materials'  # to try out a change of colour in half the time: textures and meshes stay as they are
def texture(name, kind):
    task = unreal.AssetImportTask()
    for k, v in dict(filename=os.path.join(WORK, name + '.png'), destination_path=ROOT + '/Textures', destination_name=name, automated=True, replace_existing=True, save=False, factory=unreal.TextureFactory()).items(): task.set_editor_property(k, v)
    return task, name, kind
jobs = [texture('T_ScanRoad%s_%s' % (k, s), kind) for k in MEAN for s, kind in (('D', 'color'), ('N', 'normal'), ('ORM', 'masks'))] + [texture('T_ScanRoadMask', 'masks')]
if not FAST: tools.import_asset_tasks([j[0] for j in jobs])
for _, name, kind in jobs:
    t = unreal.load_asset(ROOT + '/Textures/' + name); assert t, 'texture did not import: ' + name
    TEX[name] = (t, kind)
    if FAST: continue
    for k, v in dict(srgb=kind == 'color', compression_settings=dict(color=C.TC_DEFAULT, normal=C.TC_NORMALMAP, masks=C.TC_MASKS)[kind], flip_green_channel=kind == 'normal', max_texture_size=2048,  # the scans' green points up, Unreal's down
                     lod_group=dict(color=G.TEXTUREGROUP_WORLD, normal=G.TEXTUREGROUP_WORLD_NORMAL_MAP, masks=G.TEXTUREGROUP_WORLD_SPECULAR)[kind]).items(): t.set_editor_property(k, v)
    EAL.save_asset(ROOT + '/Textures/' + name, False)
TEX['T_ReachMacro'] = (unreal.load_asset('/Game/Hunt/Reach/Textures/T_ReachMacro'), 'linear'); TEX['T_ReachTurf_D'] = (unreal.load_asset('/Game/Hunt/Reach/Textures/T_ReachTurf_D'), 'color'); assert all(t for t, _ in TEX.values())
unreal.log('FABROAD textures (%.0fs)' % (time.time() - T0))

# ---- materials, with landmarks_import.py's own graph helper. Only ROOT and the kind of a packed texture differ
source = open(os.path.join(HERE, 'landmarks_import.py'), encoding='utf-8').read(); exec(source[source.index('F1, F2, F3 = '):source.index('MAT = {}')].replace('linear=st.SAMPLERTYPE_LINEAR_COLOR', 'linear=st.SAMPLERTYPE_LINEAR_COLOR, masks=st.SAMPLERTYPE_MASKS'), globals())
F = lambda v: 'float3(%.4f, %.4f, %.4f)' % tuple(v); MAT = {}
def at(g, size): return g.code(F2, 'return (P.xy + P.z * float2(.83, .61)) / %d;' % size, P=g.once('WorldPosition'))
def runs(g, size): return g.code(F2, 'return abs(N.z) > .7 ? P.xy / %d : float2((P.x + P.y * .7) * 1.3, P.z * .45) / %d;' % (size, size), P=g.once('WorldPosition'), N=g.once('VertexNormalWS'))  # down in streaks on upright faces
def thing(key, tint=(1, 1, 1), rust=0., moss=.25):
    """One scanned thing. rust turns soot, paint and zinc into old rust and keeps only how light or dark each spot was."""
    g = Graph('M_ScanRoad' + key); g.m.set_editor_property('two_sided', True); uv = g.once('TextureCoordinate'); D, orm = g.tex('T_ScanRoad%s_D' % key, uv), g.tex('T_ScanRoad%s_ORM' % key, uv)
    ins = dict(D=D, A=g.tex('T_ReachMacro', at(g, 700)), B=g.tex('T_ReachMacro', runs(g, 160)), N=g.once('VertexNormalWS')); mean = sum(a * b for a, b in zip(MEAN[key], (.3, .6, .1)))
    g.out(MP.MP_BASE_COLOR, g.code(F3, '''float s = dot(D, float3(.3, .6, .1)) / %.4f; float3 c = D * %s;
float r = saturate(.06 + .42 * A.g + .30 * B.r + saturate(s * .42 - .12) * .55); float3 old = lerp(float3(.040, .019, .012), float3(.215, .086, .034), r); old = lerp(old, float3(.34, .140, .046), smoothstep(.60, .88, B.b * .8 + s * .16) * .6) * lerp(.55, 1.15, saturate(s * .6));
c = lerp(c, old, %.2f); float f = saturate((N.z * .6 + A.b * .8 - .95 + %.2f) * 4) * .75; return lerp(c, lerp(float3(.055, .075, .018), float3(.17, .19, .05), B.b), f);''' % (mean, F(tint), rust, moss - .25), **ins))
    g.out(MP.MP_ROUGHNESS, g.code(F1, 'return lerp(O.g, .9, %.2f);' % (.35 + .6 * rust), O=orm)); g.out(MP.MP_AMBIENT_OCCLUSION, (orm, 'R')); g.out(MP.MP_SPECULAR, g.E('Constant', r=.3)); g.out(MP.MP_NORMAL, g.tex('T_ScanRoad%s_N' % key, uv)); MAT[key] = g.done()
for key, more in dict(CarA=dict(rust=.93), CarB=dict(rust=.93), Rail=dict(rust=.9, moss=.02), Door=dict(rust=.55), Hood=dict(rust=.6), Fender=dict(rust=.7), Panel=dict(rust=.6), Boot=dict(rust=.6), Clutch=dict(rust=.2), Tyre=dict(tint=(1.6, 1.6, 1.55), moss=.35), Debris=dict(tint=(1.5, 1.7, 2.0), moss=.3),
                      Cone=dict(tint=(.62, .80, .85), rust=.35, moss=.55), BlockA=dict(tint=(.46, .50, .55), moss=.5), BlockB=dict(tint=(.95, 1.1, 1.3), moss=.5), BlockC=dict(tint=(.58, .58, .58), moss=.5)).items(): thing(key, **more)
def asphalt():
    """Two scans by turns, their cracks, the flaking line, and the road's own dust. Vertex colour: R shade, G moss, B low where it is dusty, A paint. One UV is 4 m, along the road."""
    g = Graph('M_ScanRoadAsphalt'); uv = g.once('TextureCoordinate'); V = g.once('VertexColor'); two = g.code(F2, 'return U * 2;', U=uv); far = g.code(F2, 'return float2(U.x * .8 + U.y * .6, U.y * .8 - U.x * .6) * 1.7;', U=uv)
    ins = dict(X=g.tex('T_ScanRoadAsphalt_D', two), Y=g.tex('T_ScanRoadCoarse_D', far), K1=g.tex('T_ScanRoadMask', g.code(F2, 'return U + float2(.13, .29);', U=uv)), K2=g.tex('T_ScanRoadMask', g.code(F2, 'return float2(-U.y, U.x) * .73 + .31;', U=uv)), K3=g.tex('T_ScanRoadMask', g.code(F2, 'return U * 2 + float2(0, .37);', U=uv)), M=g.tex('T_ReachMacro', at(g, 2200)), B=g.tex('T_ReachMacro', at(g, 420)), T=g.tex('T_ReachTurf_D', at(g, 210)), V=V, A=(V, 'A'), N=g.once('VertexNormalWS'))
    how = 'float worn = saturate((B.r - .5) * 5 + .45), crack = saturate(K1.r * 1.3 + K2.g * .9), dust = saturate(-.62 + (.5 - V.b) * 1.9 + (M.g - .5) * .9 + (B.b - .5) * .7 + crack * .2) * .5; '
    g.out(MP.MP_BASE_COLOR, g.code(F3, how + '''float3 c = lerp(X / %s * float3(.058, .058, .057), dot(Y, float3(.3, .6, .1)) / %.4f * float3(.070, .069, .066), worn); c *= 1 - .62 * crack;
c = lerp(c, float3(.50, .48, .41), saturate(A * 1.25 - .15) * saturate(K3.b * 1.4 - .45 + (M.r - .5)) * (1 - crack) * .72); c = lerp(c, float3(.150, .112, .072) * lerp(.75, 1.2, dot(Y, 1) * 4), dust);
float f = saturate(((N.z * .55 + .10 + M.g * .75) * (V.g + .15 + crack * .35) - .42 + (dot(T, float3(.3, .6, .1)) - .042) * 3) * 4) * .9; return lerp(c, T * 1.5, f) * lerp(.3, 1, V.r);''' % (F(MEAN['Asphalt']), sum(a * b for a, b in zip(MEAN['Coarse'], (.3, .6, .1)))), **ins))
    g.out(MP.MP_ROUGHNESS, g.E('Constant', r=.92)); g.out(MP.MP_AMBIENT_OCCLUSION, (V, 'R')); g.out(MP.MP_SPECULAR, g.E('Constant', r=.25))
    g.out(MP.MP_NORMAL, g.code(F3, how + 'return normalize(float3(lerp(X.xy, Y.xy, worn) * (1 - dust * .6), 1));', X=g.tex('T_ScanRoadAsphalt_N', two), Y=g.tex('T_ScanRoadCoarse_N', far), **{k: ins[k] for k in ('K1', 'K2', 'M', 'B', 'V')})); MAT['Asphalt'] = g.done()
asphalt(); unreal.log('FABROAD materials (%.0fs)' % (time.time() - T0))

source = source[source.index('def mesh(name):'):source.index('names = sorted(')].replace("os.path.join(ART, 'mesh', name + '.lod0.reach')", "os.path.join(WORK, name + '.reach')").replace("unreal.load_asset(ROOT + '/Materials/M_LandmarkGateStone') if name in GATE else MAT[k]", 'MAT[k]'); byte = lambda v: v; exec(source, globals())
names = ['SM_ScanRoad' + n for n in INFO['sizes']]; total = 0 if FAST else sum(mesh(n) for n in names)
for p in problems: unreal.log_warning('FABROAD PROBLEM ' + p)
unreal.log('FABROAD IMPORT COMPLETE: %d textures, %d materials, %d meshes, %d triangles, %d problems (%.0fs)' % (len(TEX) - 2, len(MAT), len(names), total, len(problems), time.time() - T0))
