"""Renders the two landmarks in Blender on the processor, on the valley's own ground and among its own trees, to assets/landmarks/preview.
Nothing here ships. It never touches the graphics card, so it is safe while somebody plays.

blender -b --factory-startup --python-exit-code 1 --python scripts/landmarks_preview.py -- [view names] [solid]

Run landmarks_build.py first. `solid` draws what blocks a Seeker instead of what is seen. The materials only come near Unreal's.
"""
import array, json, math, os, struct, sys
import bpy, numpy as np
from mathutils import Matrix, Vector
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); ASSETS = os.path.join(ROOT, 'assets'); ART = os.path.join(ASSETS, 'landmarks'); OUT = os.path.join(ART, 'preview'); os.makedirs(OUT, exist_ok=True); sys.path.insert(0, HERE)
import landmarks_build as L
args = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []; SOLID = 'solid' in args; args = [a for a in args if a != 'solid']
# eye and target in the landmark's own frame: along, right, up from the ground there. Then the field of view
VIEWS = {'over-road': ('Overpass', (700, 4000, 230), (0, 0, 560), 80), 'over-far': ('Overpass', (900, 9500, 230), (0, 0, 560), 50), 'over-floor': ('Overpass', (-2300, 1900, 220), (-3100, -900, 420), 85), 'over-foot': ('Overpass', (5600, 900, 230), (2500, 0, 350), 80),
    'over-deck': ('Overpass', (-400, 60, 'deck'), (-3600, -40, 1080), 80), 'over-deck2': ('Overpass', (-700, -60, 'deck'), (3600, 60, 500), 80), 'over-hang': ('Overpass', (-5750, 950, 260), (-3900, -250, 560), 85), 'over-under': ('Overpass', (-300, -3200, 230), (200, 0, 500), 80), 'over-east': ('Overpass', (-5200, -9200, 'world'), (-1200, 0, 1100), 45), 'over-meadow': ('Overpass', (-8200, 2200, 'world'), (-1200, 0, 1100), 45), 'over-above': ('Overpass', (1500, 6800, 4200), (0, 0, 0), 60),
    'gate-road': ('Gate', (-2900, 250, 230), (600, 0, 900), 80), 'gate-far': ('Gate', (-12500, -400, 230), (600, 0, 900), 40), 'gate-front': ('Gate', (-1900, -250, 230), (600, -500, 700), 85), 'gate-back': ('Gate', (3600, 120, 230), (400, 0, 900), 80), 'gate-left': ('Gate', (-700, -700, 220), (700, 1300, 600), 85), 'gate-above': ('Gate', (-5200, 2600, 3600), (550, 0, 700), 60), 'gate-340': ('Gate', (-3200, -7200, 'world'), (600, 0, 1000), 30), 'gate-380': ('Gate', (-8400, -2800, 'world'), (600, 0, 1000), 28), 'gate-camp': ('Gate', (-2050, -350, 200), (-1350, -700, 170), 70)}
m3 = lambda p: (p[0] / 100, -p[1] / 100, p[2] / 100)
for ob in list(bpy.data.objects): bpy.data.objects.remove(ob)
scene = bpy.context.scene
def read(path):
    d = open(path, 'rb').read(); _, count = struct.unpack_from('<4sI', d); o = 8; parts = []
    for _ in range(count):
        name, nv, nt = struct.unpack_from('<16sII', d, o); o += 24; out = [name.rstrip(b'\0').decode()]
        for w in (3, 3, 2, 4): out.append(np.frombuffer(d, '<f4', nv * w, o).reshape(-1, w)); o += nv * w * 4
        parts.append(out + [np.frombuffer(d, '<u4', nt * 3, o).reshape(-1, 3)]); o += nt * 12
    return parts
IMG = {}
def image(folder, name, data):
    if name not in IMG: IMG[name] = bpy.data.images.load(os.path.join(ASSETS, folder, 'tex', name + '.png')); IMG[name].colorspace_settings.name = 'Non-Color' if data else 'sRGB'
    return IMG[name]
def material(key, dust=False):
    mat = bpy.data.materials.new(key); mat.use_nodes = True; t = mat.node_tree; s = next(n for n in t.nodes if n.type == 'BSDF_PRINCIPLED'); s.inputs['Roughness'].default_value = .92; s.inputs['Specular IOR Level'].default_value = .2; link = t.links.new
    def N(kind, **k):
        n = t.nodes.new('ShaderNode' + kind)
        for a, v in k.items(): setattr(n, a, v)
        return n
    def math_(op, a, b=0., c=0., clamp=False):
        n = N('Math', operation=op, use_clamp=clamp)
        for i, v in enumerate((a, b, c)): link(v, n.inputs[i]) if hasattr(v, 'node') else setattr(n.inputs[i], 'default_value', v)
        return n.outputs[0]
    def mixc(a, b, f, kind='MIX'):
        n = N('Mix', data_type='RGBA', blend_type=kind)
        for i, v in ((0, f), (6, a), (7, b)): link(v, n.inputs[i]) if hasattr(v, 'node') else setattr(n.inputs[i], 'default_value', v if i == 0 else (*v, 1))
        return n.outputs[2]
    def tex(folder, name, data=False): n = N('TexImage'); n.image = image(folder, name, data); return n
    dye = N('VertexColor', layer_name='dye'); sep = N('SeparateColor'); link(dye.outputs['Color'], sep.inputs[0]); r, g, b = sep.outputs; a = dye.outputs['Alpha']
    geo = N('NewGeometry'); nrm = N('SeparateXYZ'); link(geo.outputs['Normal'], nrm.inputs[0]); noise = N('TexNoise'); noise.inputs['Scale'].default_value = .22; noise.inputs['Detail'].default_value = 6; link(geo.outputs['Position'], noise.inputs['Vector']); cloud = math_('MULTIPLY_ADD', noise.outputs[0], 2.2, -.6, True)
    def bump(folder, name): n = N('NormalMap'); link(tex(folder, name, True).outputs[0], n.inputs['Color']); link(n.outputs[0], s.inputs['Normal'])
    if key in ('stone', 'gate', 'rock', 'concrete', 'asphalt'):
        folder, name = ('reach', 'T_ReachStone') if key in ('stone', 'gate', 'rock') else ('landmarks', 'T_Landmark' + key.capitalize()); d = tex(folder, name + '_D'); bump(folder, name + '_N'); c = d.outputs[0]
        tone = math_('MULTIPLY_ADD', b, .7, .62); tone = math_('MULTIPLY', tone, math_('MULTIPLY_ADD', cloud, .3, .82)); gray = N('CombineColor'); [link(tone, gray.inputs[i]) for i in range(3)]; c = mixc(c, gray.outputs[0], 1., 'MULTIPLY')
        if key == 'concrete': c = mixc(c, (.20, .085, .035), math_('MULTIPLY', a, .62))
        if key == 'asphalt': c = mixc(c, (.52, .50, .43), math_('MULTIPLY', math_('MULTIPLY_ADD', math_('SUBTRACT', math_('MULTIPLY_ADD', cloud, .9, a), 1.), 4., .5, True), math_('MULTIPLY', math_('SUBTRACT', 1., d.outputs[1]), math_('MULTIPLY', a, .8))))
        k = math_('MULTIPLY_ADD', nrm.outputs[2], .55, .10); k = math_('MULTIPLY_ADD', cloud, .75, k); k = math_('MULTIPLY', k, math_('ADD', math_('ADD', g, .15), math_('MULTIPLY', d.outputs[1], .45) if key == 'asphalt' else 0.)); f = math_('MULTIPLY', math_('MULTIPLY', math_('SUBTRACT', k, .36 if key != 'asphalt' else .42), 4., clamp=True), .9)
        if dust:
            yaw = math.radians(L.GATE.yaw); ny = math_('MULTIPLY', nrm.outputs[1], -math.sin(yaw)); red = math_('MULTIPLY_ADD', nrm.outputs[0], math.cos(yaw), ny); red = math_('MULTIPLY_ADD', red, .95, math_('MULTIPLY', cloud, .55)); red = math_('MULTIPLY', math_('MULTIPLY', math_('SUBTRACT', red, .12), 1.9, clamp=True), .82)
            f = math_('MULTIPLY', f, math_('SUBTRACT', 1., red)); c = mixc(c, mixc(c, (.50, .20, .10), .72), red)
        fine = N('TexNoise'); fine.inputs['Scale'].default_value = 5; fine.inputs['Detail'].default_value = 5; link(geo.outputs['Position'], fine.inputs['Vector']); green = mixc((.05, .065, .016), (.15, .165, .05), math_('MULTIPLY_ADD', fine.outputs[0], 2.4, -.7, True)); c = mixc(c, green, f); dark = math_('MULTIPLY_ADD', r, .78, .22); gray = N('CombineColor'); [link(dark, gray.inputs[i]) for i in range(3)]; link(mixc(c, gray.outputs[0], 1., 'MULTIPLY'), s.inputs['Base Color'])
    elif key in ('frame', 'cloth', 'sway'):
        d = tex(*(('workshop', 'T_Workshop' + key.capitalize() + '_D') if key != 'sway' else ('relay', 'T_RelayCloth'))); pw = N('Gamma'); pw.inputs[1].default_value = 2.2; link(dye.outputs['Color'], pw.inputs[0]); link(mixc(d.outputs[0], pw.outputs[0], 1., 'MULTIPLY'), s.inputs['Base Color'])
        if key == 'frame': bump('workshop', 'T_WorkshopFrame_N'); o = N('SeparateColor'); link(tex('workshop', 'T_WorkshopFrame_ORM', True).outputs[0], o.inputs[0]); link(o.outputs[1], s.inputs['Roughness']); link(o.outputs[2], s.inputs['Metallic'])
        if key == 'sway': link(d.outputs[1], s.inputs['Alpha'])
    elif key == 'leaf': d = tex('reach', 'T_ReachLeaf_D'); gray = N('CombineColor'); [link(r, gray.inputs[i]) for i in range(3)]; link(mixc(d.outputs[0], gray.outputs[0], 1., 'MULTIPLY'), s.inputs['Base Color']); link(math_('GREATER_THAN', d.outputs[1], .4), s.inputs['Alpha'])
    elif key == 'bark': link(tex('reach', 'T_ReachBark_D').outputs[0], s.inputs['Base Color'])
    else: pw = N('Gamma'); pw.inputs[1].default_value = 2.2; link(dye.outputs['Color'], pw.inputs[0]); link(pw.outputs[0], s.inputs['Base Color'])
    return mat
SKIN, MESHES = {}, {}
def skin(key, dust=False): return SKIN.setdefault((key, dust), None) or SKIN.__setitem__((key, dust), material(key, dust)) or SKIN[key, dust]
def build(name, parts, dust=False):
    V = np.concatenate([p[1] for p in parts]); Nn = np.concatenate([p[2] for p in parts]); UV = np.concatenate([p[3] for p in parts]); C = np.concatenate([p[4] for p in parts]); off = np.cumsum([0] + [len(p[1]) for p in parts[:-1]]); F = np.concatenate([p[5].astype(int) + o for p, o in zip(parts, off)])[:, [0, 2, 1]]
    me = bpy.data.meshes.new(name); me.vertices.add(len(V)); me.vertices.foreach_set('co', (V * (.01, -.01, .01)).astype('f4').ravel()); me.loops.add(F.size); me.loops.foreach_set('vertex_index', F.ravel()); me.polygons.add(len(F)); me.polygons.foreach_set('loop_start', np.arange(len(F)) * 3); me.polygons.foreach_set('material_index', np.concatenate([np.full(len(p[5]), i) for i, p in enumerate(parts)]))
    for p in parts: me.materials.append(skin(p[0], dust))
    u = me.uv_layers.new(name='uv'); u.data.foreach_set('uv', (UV[F.ravel()] * (1, -1) + (0, 1)).astype('f4').ravel()); d = me.color_attributes.new('dye', 'FLOAT_COLOR', 'POINT'); d.data.foreach_set('color', C.astype('f4').ravel()); me.update(calc_edges=True); me.normals_split_custom_set_from_vertices((Nn * (1, -1, 1)).tolist())
    fn = np.cross(V[F[:, 2]] - V[F[:, 0]], V[F[:, 1]] - V[F[:, 0]]); ok = ((fn * Nn[F[:, 0]]).sum(1) > 0).mean(); ok < .97 and name.startswith(('SM_Over', 'SM_Gate')) and print('%s: only %.1f%% of faces agree with their normals' % (name, 100 * ok)); return me
def find(name, lod=0):
    for folder in ('landmarks', 'reach', 'meadow'):
        for l in range(lod, -1, -1):
            p = os.path.join(ASSETS, folder, 'mesh', '%s.lod%d.reach' % (name, l))
            if os.path.exists(p): return p
    raise SystemExit('no mesh ' + name)
def rot(pitch, yaw, roll): X, Y, Z = L.turn(yaw, pitch, roll); A = np.array((X, Y, Z)).T; F = np.diag((1, -1, 1)); return Matrix((F @ A @ F).tolist()).to_4x4()
def place(name, loc, pitch, yaw, roll, scale, lod=0, dust=False):
    k = (name, lod, dust); MESHES[k] = MESHES.get(k) or build(name, read(find(name, lod)), dust); ob = bpy.data.objects.new(name, MESHES[k]); ob.matrix_world = Matrix.Translation(m3(loc)) @ rot(pitch, yaw, roll) @ Matrix.Diagonal((*scale, 1)); scene.collection.objects.link(ob); return ob
DATA = {s['name']: s for s in json.load(open(os.path.join(ART, 'work', 'layout.json')))['sites']}; SITES = {'Overpass': L.OVER, 'Gate': L.GATE}
def spot(S, p): q = S.at + S.X * p[0] + S.Y * p[1]; return (q[0], q[1], S.base + p[2])
def cube(half, mat): x, y, z = half; me = bpy.data.meshes.new('box'); me.from_pydata([(i * x / 100, j * y / 100, k * z / 100) for i in (-1, 1) for j in (-1, 1) for k in (-1, 1)], [], [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]); me.materials.append(mat); return me
def stage(name):
    S, D = SITES[name], DATA[name]; B = Matrix.Translation(m3((*S.at, S.base))) @ rot(0, S.yaw, 0)
    if SOLID:
        for i, r in enumerate(D['solid']):
            mat = bpy.data.materials.new('s'); mat.use_nodes = True; next(n for n in mat.node_tree.nodes if n.type == 'BSDF_PRINCIPLED').inputs['Base Color'].default_value = ((.7, .35, .1, 1), (.15, .4, .6, 1), (.3, .55, .2, 1))[i % 3]
            if r[0] == 'hull': continue
            ob = bpy.data.objects.new('solid', cube(r[7:10], mat)); ob.matrix_world = B @ Matrix.Translation(m3(r[1:4])) @ rot(r[4], r[5], r[6]); scene.collection.objects.link(ob)
    else:
        for r in D['show']: ob = place(r[0], (0, 0, 0), 0, 0, 0, (1, 1, 1), 1 if r[0].startswith(('SM_ReachGrass', 'SM_ReachClover', 'SM_ReachFern')) else 0, name == 'Gate'); ob.matrix_world = B @ Matrix.Translation(m3(r[1:4])) @ rot(*r[4:7]) @ Matrix.Diagonal((*r[7:10], 1))
    # the land: 2 m near by, 8 m out to the ridges
    for step, near, far in ((200, 0, 16000), (800, 15200, 72000)):
        k = np.arange(-far, far + 1, step); cx, cy = np.round(S.at / 800) * 800; X, Y = np.meshgrid(k + cx, k + cy, indexing='ij'); ok = (np.maximum(abs(X - cx), abs(Y - cy)) >= near) & (X > -45000) & (X < 99000) & (Y > -86000) & (Y < 50000); Z = L.land(X, Y) - (30 if near else 0); n = len(k); i = np.arange(n * n).reshape(n, n); q = np.stack([i[:-1, :-1], i[1:, :-1], i[1:, 1:], i[:-1, 1:]], -1)[ok[:-1, :-1] & ok[1:, 1:]].reshape(-1, 4)
        gx, gy = np.gradient(Z, step); steep = np.hypot(gx, gy); road = np.frombuffer(L._raw, 'u1', L._cols * L._rows, 12 + 3 * L._cols * L._rows).reshape(L._rows, L._cols) / 4.; I, J = np.clip((X + 45000) / 200, 0, L._cols - 1).astype(int), np.clip((Y + 86000) / 200, 0, L._rows - 1).astype(int); way = np.clip((3.6 - road[J, I]) / 1.5, 0, 1); east = np.clip((X - 29500) / 3500, 0, 1)
        green, bare, red, rock = (np.array(c) for c in ((.155, .165, .05), (.30, .22, .13), (.33, .125, .065), (.20, .18, .15))); c = green * (1 - east[..., None]) + red * east[..., None]; w = np.clip((steep - .55) * 2.5, 0, 1)[..., None] * (1 - east[..., None]); c = c * (1 - w) + rock * w; c = c * (1 - way[..., None]) + (bare * (1 - .5 * east[..., None]) + red * .5 * east[..., None]) * way[..., None]
        me = bpy.data.meshes.new('land'); me.from_pydata((np.stack([X, -Y, Z], -1).reshape(-1, 3) / 100).tolist(), [], q[:, ::-1].tolist()); d = me.color_attributes.new('dye', 'FLOAT_COLOR', 'POINT'); d.data.foreach_set('color', np.concatenate([c ** (1 / 2.2), np.ones(c.shape[:2] + (1,))], -1).astype('f4').ravel()); me.materials.append(skin('land')); me.polygons.foreach_set('use_smooth', [True] * len(me.polygons)); scene.collection.objects.link(bpy.data.objects.new('land', me))
    # the woods as the rules plant them now, apart from what the landmark will clear
    kinds = json.load(open(os.path.join(ASSETS, 'reach', 'layout', 'layout.json')))['kinds']; rows = np.fromfile(os.path.join(ASSETS, 'reach', 'layout', 'places.bin'), '<f4').reshape(-1, 10)
    S.clear, S.looks = D['clear'], D['looks']; SIZE = dict(OakA=(514, 1511), OakB=(515, 1400), PineA=(269, 1787), PineB=(246, 1474)); gone = 0  # crown and height of a tree at scale 1
    for r in rows:
        kind = kinds[int(r[0])]; d = math.hypot(r[1] - S.at[0], r[2] - S.at[1])
        if kind not in ('OakA', 'OakB', 'PineA', 'PineB', 'Bush', 'BoulderA', 'BoulderB') or d > 52000 or (kind == 'Bush' and d > 9000): continue
        if kind in SIZE and S.blocks(*r[1:4], SIZE[kind][0] * r[7] * .8, SIZE[kind][1] * r[9]): gone += 1; continue
        place('SM_Reach' + kind, r[1:4], *r[4:7], r[7:10], 3 if d > 7000 else 2)
    print('%s: %d trees left out' % (name, gone)); a = bpy.data.materials.new('hero'); a.use_nodes = True; next(n for n in a.node_tree.nodes if n.type == 'BSDF_PRINCIPLED').inputs['Base Color'].default_value = (.03, .16, .2, 1)
    for x, y in ((0, 900), (-3150, -870), (-700, 120)) if name == 'Overpass' else ((-380, 1010), (-700, 120), (-360, -635)): z = L.DECK if name == 'Overpass' and abs(y) < 500 and x == -700 else float(S.under(x, y)); ob = bpy.data.objects.new('hero', cube((22, 30, 92), a)); ob.location = m3(spot(S, (x, y, z + 92))); scene.collection.objects.link(ob)
sun = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN')); sun.data.energy, sun.data.color, sun.data.angle = 4.5, (1, .88, .70), .012; y, p = math.radians(58), math.radians(-37); sun.rotation_euler = Vector(m3((math.cos(p) * math.cos(y), math.cos(p) * math.sin(y), math.sin(p)))).to_track_quat('-Z', 'Y').to_euler(); scene.collection.objects.link(sun)
world = bpy.data.worlds.new('sky'); scene.world = world; world.use_nodes = True; back = next(n for n in world.node_tree.nodes if n.type == 'BACKGROUND'); back.inputs[0].default_value, back.inputs[1].default_value = (.5, .62, .78, 1), .85
scene.render.engine = 'CYCLES'; scene.cycles.device = 'CPU'; scene.cycles.samples = 10; scene.cycles.use_denoising = True; scene.cycles.max_bounces = 3; scene.cycles.transparent_max_bounces = 12; scene.render.threads_mode = 'FIXED'; scene.render.threads = 5; scene.render.use_persistent_data = True
scene.render.resolution_x, scene.render.resolution_y = 1120, 630; scene.view_settings.view_transform = 'AgX'; scene.view_settings.exposure = .8; cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam')); cam.data.clip_end = 2000; scene.collection.objects.link(cam); scene.camera = cam
wanted = args or list(VIEWS); names = {VIEWS[v][0] for v in wanted}; assert len(names) == 1, 'one landmark at a time: run the other one beside this'; stage(names.pop())
for v in wanted:
    name, e, to, fov = VIEWS[v]; S = SITES[name]; d = np.array(e[:2]) - S.at; e = (d @ S.X, d @ S.Y, 230) if e[2] == 'world' else e; ez = L.DECK + 215 if e[2] == 'deck' else float(S.under(e[0], e[1])) + e[2] if e[2] < 1000 else e[2]; a, b = Vector(m3(spot(S, (e[0], e[1], ez)))), Vector(m3(spot(S, to))); cam.location = a; cam.rotation_euler = (b - a).to_track_quat('-Z', 'Y').to_euler(); cam.data.angle = math.radians(fov); scene.render.filepath = os.path.join(OUT, v + ('-solid' if SOLID else '') + '.png'); bpy.ops.render.render(write_still=True)
