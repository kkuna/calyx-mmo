"""Makes /Game/Hunt/LocalFab/World: scanned ground, boulders and cliffs for the Reach, from six free Quixel listings on Fab.

Claim the listings in art/README.md ("Art that is not in Git"), save the zips named in ZIPS below to cache/fab-world, then from unreal:

    python scripts/local_runtime.py fab_world_import.py

Needs no network and no Fab plugin. The game plays the same without it: ReachLocalArt.cpp uses these assets only when all are there,
and what is solid never comes from them. How the ground is put together is in design/scanned-ground.md.
"""
import array, json, math, os, re, time, zipfile
import unreal

HERE = os.path.dirname(os.path.abspath(__file__))
SRC = os.path.join(os.path.dirname(HERE), 'cache', 'fab-world')
WORK = os.path.join(SRC, 'work')
ROOT = '/Game/Hunt/LocalFab/World'
ZIPS = {  # short name: the file Fab gives for the glTF format, and the scan's own id inside it
    'Turf': ('uncut_grass_oilpt20_2k_ue_mid.zip', 'oilpt20'),
    'Litter': ('forest_floor_sfjmafua_2k_ue_mid.zip', 'sfjmafua'),
    'Path': ('forest_path_ugsnfawlw_2k_ue_mid.zip', 'ugsnfawlw'),
    'Pebble': ('pebble_ground_uk1medslw_2k_ue_mid.zip', 'uk1medslw'),
    'Boulder': ('mossy_forest_boulder_wfstcdnaw_ue_high.zip', 'wfstcdnaw'),
    'Cliff': ('nordic_forest_cliff_large_xibsff1_ue_high.zip', 'xibsff1'),
}
GROUND, ROCKS = ('Turf', 'Litter', 'Path', 'Pebble'), ('Boulder', 'Cliff')
EAL = unreal.EditorAssetLibrary; MEL = unreal.MaterialEditingLibrary; MP = unreal.MaterialProperty
tools = unreal.AssetToolsHelpers.get_asset_tools(); T0 = time.time(); problems = []; TEX = {}
say = lambda s: unreal.log('FABWORLD %s  (%.0fs)' % (s, time.time() - T0))


def need(ok, message):
    if not ok:
        raise RuntimeError('FABWORLD ' + message)


# ---- the downloads. Fab's website may name a zip differently, so one with the scan's id in its name will do. Only the files asked for are read
def archive(key):
    name, ident = ZIPS[key]; exact = os.path.join(SRC, name)
    if os.path.isfile(exact): return exact
    other = [f for f in (os.listdir(SRC) if os.path.isdir(SRC) else []) if ident in f.lower() and f.lower().endswith('.zip')]
    return os.path.join(SRC, other[0]) if len(other) == 1 else None


missing = [name for key, (name, _) in ZIPS.items() if not archive(key)]
need(not missing, 'save these to %s first: %s. See "Art that is not in Git" in art/README.md' % (SRC, ', '.join(missing)))
os.makedirs(WORK, exist_ok=True)


def unpack(key, pattern):
    """The one file in this listing's zip whose name matches, copied to cache/fab-world/work."""
    with zipfile.ZipFile(archive(key)) as z:
        found = [i for i in z.infolist() if re.fullmatch(pattern, os.path.basename(i.filename))]
        need(len(found) == 1, '%s should hold one %s, it has %d' % (os.path.basename(archive(key)), pattern, len(found)))
        need(0 < found[0].file_size < 128 * 1024 * 1024, 'unexpected size for ' + pattern)
        out = os.path.join(WORK, key + '_' + os.path.basename(found[0].filename))
        with open(out, 'wb') as f:
            f.write(z.read(found[0]))
    return out


def texture(key, pattern, kind):
    name = 'T_Scan%s_%s' % (key, {'color': 'D', 'normal': 'N', 'linear': 'ORM'}[kind])
    task = unreal.AssetImportTask()
    for k, v in dict(filename=unpack(key, pattern), destination_path=ROOT + '/Textures', destination_name=name, automated=True, replace_existing=True, save=False, factory=unreal.TextureFactory()).items():
        task.set_editor_property(k, v)
    tools.import_asset_tasks([task]); t = unreal.load_asset(ROOT + '/Textures/' + name); need(t, 'texture did not import: ' + name)
    C, G = unreal.TextureCompressionSettings, unreal.TextureGroup
    # The scans' normals point up the picture, as glTF has them. Unreal's point down it, so green is turned over.
    for k, v in dict(srgb=kind == 'color', compression_settings={'color': C.TC_DEFAULT, 'normal': C.TC_NORMALMAP, 'linear': C.TC_MASKS}[kind], flip_green_channel=kind == 'normal',
                     lod_group={'color': G.TEXTUREGROUP_WORLD, 'normal': G.TEXTUREGROUP_WORLD_NORMAL_MAP, 'linear': G.TEXTUREGROUP_WORLD_SPECULAR}[kind], max_texture_size=2048).items():
        t.set_editor_property(k, v)
    need(EAL.save_asset(ROOT + '/Textures/' + name, False), 'could not save ' + name); TEX[name] = (t, kind)


for key in GROUND + ROCKS:
    for suffix, kind in (('B', 'color'), ('N', 'normal')) + ((('ORM', 'linear'),) if key in ROCKS else ()):
        texture(key, r'T_%s_\d+K_%s\.png' % (ZIPS[key][1], suffix), kind)
for n, kind in (('T_ReachStone_D', 'color'), ('T_ReachMacro', 'linear')):
    TEX[n] = (unreal.load_asset('/Game/Hunt/Reach/Textures/' + n), kind); need(TEX[n][0], 'missing from the game: ' + n)
say('textures')

# ---- materials, written with reach_import.py's own graph helper. Only ROOT differs
source = open(os.path.join(HERE, 'reach_import.py'), encoding='utf-8').read()
exec(source[source.index('F1, F2, F3 = '):source.index('MAT = {}')], globals())

# Mean colour of each ground scan, and the colour it takes here: the painted ground's, so converted and unconverted land agree.
MEAN = dict(Turf=(.0911, .1203, .0243), Litter=(.0543, .0451, .0054), Path=(.1388, .0916, .0588), Pebble=(.0985, .0643, .0445))
WANT = dict(Turf=(.0505, .0583, .0108), Litter=(.0640, .0500, .0190), Path=(.2002, .1270, .0653), Pebble=(.1500, .1250, .0950))
F = lambda v: 'float3(%.4f, %.4f, %.4f)' % tuple(v)
SCAN = '''
struct FScan
{
    float2 U, X, Y; float Turned, Far;
    float2 Spin(float2 p, float2 a) { return float2(p.x * a.x - p.y * a.y, p.x * a.y + p.y * a.x); }
    float3 Tap(Texture2D T, SamplerState S, float2 a, float Wide, float2 Off) { return T.SampleGrad(S, Spin(U, a) / Wide + Off, Spin(X, a) / Wide, Spin(Y, a) / Wide).rgb; }
    // Close by: the scan at its real 2 m, in patches turned two ways. Far off: once more at 7.6 m, turned a third way.
    float3 Colour(Texture2D T, SamplerState S)
    {
        float3 c = 0;
        [branch] if (Far < 1)
        {
            float3 n = 0;
            [branch] if (Turned < 1) n += (1 - Turned) * Tap(T, S, float2(1, 0), 200, 0);
            [branch] if (Turned > 0) n += Turned * Tap(T, S, float2(-.454, .891), 200, .37);
            c += n * (1 - Far);
        }
        [branch] if (Far > 0) c += Far * Tap(T, S, float2(.788, .616), 760, .11);
        return c;
    }
    float2 Slope(Texture2D T, SamplerState S)
    {
        float2 n = 0;
        [branch] if (Far < 1)
        {
            [branch] if (Turned < 1) n += (1 - Turned) * (Tap(T, S, float2(1, 0), 200, 0).rg * 2 - 1);
            [branch] if (Turned > 0) n += Turned * Spin(Tap(T, S, float2(-.454, .891), 200, .37).rg * 2 - 1, float2(-.454, -.891));
        }
        return n * (1 - Far);
    }
};
FScan s; s.U = P; s.X = PX * View.MaterialTextureDerivativeMultiply; s.Y = PY * View.MaterialTextureDerivativeMultiply;
s.Turned = saturate((M.g - .5) * 7 + .5); s.Far = smoothstep(900, 3600, Z);
const float3 Grey = float3(.3, .6, .1);
'''
TURF = '''float3 g = s.Colour(Turf, TurfSampler) * %s; float lit = dot(g, Grey) / dot(%s, Grey); g *= sqrt(lit) * 1.05; lit *= sqrt(lit) * 1.05; // more light and shade between the blades
    float3 turf = lerp(g, float3(.20, .18, .065) * lit, M.r * .5);''' % (F([w / m for w, m in zip(WANT['Turf'], MEAN['Turf'])]), F(WANT['Turf']))


def gain(key):
    return F([w / m for w, m in zip(WANT[key], MEAN[key])])


REACH = SCAN + '''
float bare = saturate((V.r + (M.b - .5) * .5) * 2 - .5), rock = saturate(V.g + (M.g - .5) * V.g), wet = V.b;
float woods = saturate(V.a * Woods * (.55 + 1.1 * M.r)), bed = saturate((wet - .30) * 2.6 + (M.b - .5) * wet);
float3 c = 0; float2 n = 0;
[branch] if (woods < 1 && bare < 1 && bed < 1) { %s c = turf; n = s.Slope(TurfN, TurfNSampler) * .8; }
[branch] if (woods > 0 && bare < 1 && bed < 1) { c = lerp(c, s.Colour(Litter, LitterSampler) * %s, woods); n = lerp(n, s.Slope(LitterN, LitterNSampler), woods); }
[branch] if (bare > 0 && bed < 1)
{
    float3 p = 0; float2 pn = 0; float tread = saturate((V.r - .62) * 5 + (M.r - .5) * 9); // here and there the old road's cobbles show through the litter
    [branch] if (tread < 1) { p = (1 - tread) * s.Colour(Path, PathSampler) * %s; pn = (1 - tread) * s.Slope(PathN, PathNSampler); }
    [branch] if (tread > 0) { float3 b = s.Colour(Pebble, PebbleSampler); p += tread * lerp(b, dot(b, Grey), .6) * %s; pn += tread * s.Slope(PebbleN, PebbleNSampler); }
    p *= lerp(.78, 1.18, M.b); float high = dot(p, Grey) / dot(%s, Grey) - 1; // chips and stones stand clear of the grass first
    float k = saturate(bare + high * 1.6 * bare * (1 - bare)); c = lerp(c, p, k); n = lerp(n, pn, k);
}
[branch] if (rock > 0 && bed < 1) { c = lerp(c, Stone.SampleGrad(StoneSampler, Q / 520, QX / 520, QY / 520).rgb * float3(.8, .8, .75), rock); n *= 1 - .6 * rock; }
[branch] if (bed > 0) { float3 b = s.Colour(Pebble, PebbleSampler); b = lerp(b, dot(b, Grey), .35) * %s; c = lerp(c, b, bed); n = lerp(n, s.Slope(PebbleN, PebbleNSampler), bed); }
c *= lerp(1, .55, wet); Normal = normalize(float3(n, 1)); Rough = lerp(.93, .45, wet * .8); return c;
''' % (TURF, gain('Litter'), gain('Path'), F((2.35, 1.95, 1.55)), F(WANT['Path']), gain('Pebble'))
VALLEY = SCAN + '''
float3 c = 0; float2 n = 0;
[branch] if (V.a < 1)
{
    // Painted land keeps its colour. What it is decides its grain: grass where it is green, the path's litter on brown tracks, and stone where it is steep or red.
    float flat_ = smoothstep(.74, .86, Up + (M.g - .5) * .08), red = V.r - V.g;
    float green = flat_ * smoothstep(.02, -.06, red), dry = (flat_ - green) * smoothstep(.20, .12, red), steep = 1 - green - dry, pale = smoothstep(.60, .80, V.b), grain = 0;
    [branch] if (steep > 0) grain += steep * dot(Stone.SampleGrad(StoneSampler, Q / 520, QX / 520, QY / 520).rgb, Grey) / %s;
    [branch] if (green > 0) { grain += green * dot(s.Colour(Turf, TurfSampler), Grey) / dot(%s, Grey); n += green * s.Slope(TurfN, TurfNSampler) * .8; }
    [branch] if (dry > 0) { grain += dry * dot(s.Colour(Path, PathSampler), Grey) / dot(%s, Grey); n += dry * s.Slope(PathN, PathNSampler) * .8; }
    grain = lerp(grain, 1, pale * .7); n *= 1 - pale * .7; // snow lies over all of it
    float3 land = pow(V.rgb, 2.2) * .82 * lerp(1, grain, .75) * lerp(.80, 1.20, M.g * .6 + W.r * .4);
    c = lerp(dot(land, float3(.3, .6, .1)).xxx, land, .72) * .80;
}
[branch] if (V.a > 0) { %s c = lerp(c, turf, V.a); n = lerp(n, s.Slope(TurfN, TurfNSampler) * .8, V.a); }
Normal = normalize(float3(n, 1)); Rough = .93; return c;
''' % (repr(round(.2753 * .3 + .2383 * .6 + .1652 * .1, 4)), F(MEAN['Turf']), F(MEAN['Path']), TURF)


def ground(name, hlsl, keys, **more):
    g = Graph(name, nanite=True); ST = unreal.MaterialSamplerType
    def slope(cls, of):
        e = g.E(cls); g.wire(of, e, str(MEL.get_material_expression_input_names(e)[0])); return e
    lean = lambda v: g.code(F2, 'return P.xy + P.z * .6;', P=v); across, down = slope('DDX', g.P), slope('DDY', g.P)
    flat = lambda v: g.code(F2, 'return P.xy;', P=v)
    ins = dict(P=flat(g.P), PX=flat(across), PY=flat(down), Z=g.E('PixelDepth'), V=g.code(unreal.CustomMaterialOutputType.CMOT_FLOAT4, 'return float4(C, A);', C=g.V, A=g.VA), M=g.macro())
    if 'Stone' in keys: ins.update(Q=lean(g.P), QX=lean(across), QY=lean(down), Stone=g.E('TextureObject', texture=TEX['T_ReachStone_D'][0], sampler_type=ST.SAMPLERTYPE_COLOR))
    for k in keys:
        if k == 'Stone': continue
        ins[k] = g.E('TextureObject', texture=TEX['T_Scan%s_D' % k][0], sampler_type=ST.SAMPLERTYPE_COLOR); ins[k + 'N'] = g.E('TextureObject', texture=TEX['T_Scan%s_N' % k][0], sampler_type=ST.SAMPLERTYPE_NORMAL)
    for k, make in more.items(): ins[k] = make(g)
    e = g.E('Custom', output_type=F3, code=hlsl, description=name); pins = []; outs = []
    for k in ins: i = unreal.CustomInput(); i.set_editor_property('input_name', k); pins.append(i)
    for k, t in (('Normal', F3), ('Rough', F1)): o = unreal.CustomOutput(); o.set_editor_property('output_name', k); o.set_editor_property('output_type', t); outs.append(o)
    e.set_editor_property('inputs', pins); e.set_editor_property('additional_outputs', outs)
    for k, v in ins.items(): g.wire(v, e, k)
    first = str(MEL.get_material_expression_output_names(e)[0])
    g.out(MP.MP_BASE_COLOR, (e, first)); g.out(MP.MP_NORMAL, (e, 'Normal')); g.out(MP.MP_ROUGHNESS, (e, 'Rough')); g.out(MP.MP_SPECULAR, g.k(.2)); return g.done()


reach = ground('M_ScanGround', REACH, ('Turf', 'Litter', 'Path', 'Pebble', 'Stone'), Woods=lambda g: g.E('ScalarParameter', parameter_name='Woods', default_value=1.0))
ground('M_ScanValley', VALLEY, ('Turf', 'Path', 'Stone'), Up=lambda g: g.code(F1, 'return N.z;', N=g.N), W=lambda g: g.tex('T_ReachMacro', g.code(F2, 'return (P.yx + P.z * float2(.5, .8)) / 9700;', P=g.P)))
# The verges beside the road wear the same ground, but their vertex alpha says nothing about trees.
path = ROOT + '/Materials/MI_ScanVerge'
verge = unreal.load_asset(path) if EAL.does_asset_exist(path) else tools.create_asset('MI_ScanVerge', ROOT + '/Materials', unreal.MaterialInstanceConstant, unreal.MaterialInstanceConstantFactoryNew())
MEL.set_material_instance_parent(verge, reach); MEL.set_material_instance_scalar_parameter_value(verge, 'Woods', 0.0); MEL.update_material_instance(verge); EAL.save_asset(path, False)


def rock(key, tint):
    g = Graph('M_Scan' + key, nanite=True); orm = (g.tex('T_Scan%s_ORM' % key, g.UV)); orm.set_editor_property('sampler_type', unreal.MaterialSamplerType.SAMPLERTYPE_MASKS)
    g.out(MP.MP_BASE_COLOR, g.code(F3, 'return D * %s * lerp(.80, 1.18, M.r);' % F(tint), D=g.tex('T_Scan%s_D' % key, g.UV), M=g.macro()))
    g.out(MP.MP_NORMAL, g.tex('T_Scan%s_N' % key, g.UV)); g.out(MP.MP_AMBIENT_OCCLUSION, (orm, 'R')); g.out(MP.MP_ROUGHNESS, (orm, 'G')); g.out(MP.MP_SPECULAR, g.k(.3)); return g.done()


MAT = dict(Boulder=rock('Boulder', (1.5, 1.45, 1.5)), Cliff=rock('Cliff', (1.35, 1.3, 1.35)))
say('materials')


# ---- meshes
def scan(key):
    """Points in cm with Z up, as Unreal turns them, then normals, UVs and triangles."""
    ident = ZIPS[key][1]; doc = json.load(open(unpack(key, ident + r'_tier_\d\.gltf'), encoding='utf-8')); blob = open(unpack(key, ident + r'_tier_\d\.bin'), 'rb').read()
    need(len(doc['meshes']) == 1 and len(doc['meshes'][0]['primitives']) == 1, key + ' should be one mesh'); part = doc['meshes'][0]['primitives'][0]
    def read(index, width):
        a = doc['accessors'][index]; v = doc['bufferViews'][a['bufferView']]; code = {5126: 'f', 5125: 'I', 5123: 'H'}[a['componentType']]
        need(not v.get('byteStride'), key + ' has an interleaved buffer'); at = v.get('byteOffset', 0) + a.get('byteOffset', 0); out = array.array(code)
        out.frombytes(blob[at:at + a['count'] * width * out.itemsize]); return list(zip(*[iter(out)] * width))
    up = lambda v: (v[0], v[1], -v[2])  # the node lays the scan on its back: its own -Z is up
    return [up(p) for p in read(part['attributes']['POSITION'], 3)], [up(n) for n in read(part['attributes']['NORMAL'], 3)], read(part['attributes']['TEXCOORD_0'], 2), read(part['indices'], 3)


def turned(key, data, name, yaw, size, mirror=False, top=None, middle=(0, 0), low=None):
    """One variant: turned, sized on the three axes, and moved so that its top or its foot and its middle are where the generated rock has them."""
    a = math.radians(yaw); c, s = math.cos(a), math.sin(a); flip = -1 if mirror else 1
    spin = lambda v: (flip * v[0] * c - v[1] * s, flip * v[0] * s + v[1] * c, v[2])
    pts = [spin(p) for p in data[0]]; box = [(min(p[i] for p in pts), max(p[i] for p in pts)) for i in range(3)]; mid = [(lo + hi) / 2 for lo, hi in box]
    z0 = top - box[2][1] * size[2] if top is not None else low - box[2][0] * size[2]
    pts = [((p[0] - mid[0]) * size[0] + middle[0], (p[1] - mid[1]) * size[1] + middle[1], p[2] * size[2] + z0) for p in pts]; nrm = []
    for n in data[1]:
        n = spin(n); n = [n[i] / size[i] for i in range(3)]; k = math.sqrt(sum(x * x for x in n)) or 1; nrm.append([x / k for x in n])
    b = unreal.GeometryScriptSimpleMeshBuffers(); b.set_editor_property('vertices', [unreal.Vector(*p) for p in pts]); b.set_editor_property('normals', [unreal.Vector(*n) for n in nrm]); b.set_editor_property('uv0', [unreal.Vector2D(*u) for u in data[2]])
    b.set_editor_property('triangles', [unreal.IntVector(t[0], t[1], t[2]) if not mirror else unreal.IntVector(t[0], t[2], t[1]) for t in data[3]])
    dm = unreal.DynamicMesh(); unreal.GeometryScript_MeshEdits.append_buffers_to_mesh(dm, b, 0)
    o = unreal.GeometryScriptCreateNewStaticMeshAssetOptions()
    for k, v in dict(enable_collision=False, enable_recompute_normals=False, enable_recompute_tangents=True, enable_nanite=True).items(): o.set_editor_property(k, v)
    ns = o.get_editor_property('nanite_settings'); ns.set_editor_property('enabled', True); o.set_editor_property('nanite_settings', ns)
    path = '%s/Meshes/%s' % (ROOT, name)
    if EAL.does_asset_exist(path): need(EAL.delete_asset(path), 'could not replace ' + path)
    unreal.GeometryScript_NewAssetUtils.create_new_static_mesh_asset_from_mesh(dm, path, o); sm = unreal.load_asset(path); need(sm, 'mesh was not created: ' + name)
    sm.set_editor_property('static_materials', [unreal.StaticMaterial(material_interface=MAT[key], material_slot_name='rock')]); need(EAL.save_asset(path, False), 'could not save ' + name)
    box = sm.get_bounding_box(); say('%s: %d triangles, %.0f x %.0f x %.0f cm, foot at %.0f' % (name, sm.get_num_triangles(0), box.max.x - box.min.x, box.max.y - box.min.y, box.max.z - box.min.z, box.min.z))


# Each boulder is laid over a generated one, whose shape stays solid. These turns keep the two within about 9 cm of each other.
data = scan('Boulder')
for n, (yaw, size) in enumerate((( 75, (.85, .75, .57)), (225, (.84, .74, .57)), (345, (.85, .76, .57)))): turned('Boulder', data, 'SM_ScanBoulderA_%d' % n, yaw, size, top=62, middle=(0, 6))
for n, (yaw, size) in enumerate(((255, (1.0, .92, .68)), (165, (1.0, .93, .68)), (0, (1.02, .95, .69)))): turned('Boulder', data, 'SM_ScanBoulderB_%d' % n, yaw, size, top=67, middle=(-5, 7))
# The cliff has no back, so it looks out along +X with its back in a bank. Its middle and its top are at the origin: ReachLocalArt.cpp says where each stands.
data = scan('Cliff')
for n in (0, 1): turned('Cliff', data, 'SM_ScanCliff_%d' % n, -90, (1, 1, 1), mirror=n == 1, top=0)
for p in problems: unreal.log_warning('FABWORLD PROBLEM ' + p)
need(not problems, '%d materials did not compile' % len(problems))
unreal.log('FABWORLD IMPORT COMPLETE: %d textures, 5 materials, 8 meshes (%.0fs)' % (len(TEX) - 2, time.time() - T0))
