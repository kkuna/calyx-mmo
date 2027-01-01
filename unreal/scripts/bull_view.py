"""Offline look at the Bellow-Bull in the poses bull_check.py --poses writes. Nothing here ships.

blender -b --factory-startup --python scripts/bull_view.py -- <out_dir> <camera>:<pose>[:lod1|lod2|box|clay] ...

Skins the exported mesh with the same arithmetic as BullVisualComponent.cpp, in a paint that follows M_Bull's rules, on dry
ground in late sun, with a hunter-sized figure beside it. Pose "rest" is the one it is modelled in.
"""
import json, math, sys
from pathlib import Path
import bpy, numpy as np
from mathutils import Matrix, Vector
ART = Path(__file__).resolve().parents[1] / 'assets/bull'; args = sys.argv[sys.argv.index('--') + 1:]; out = Path(args[0]).resolve(); out.mkdir(parents=True, exist_ok=True)
INFO = json.loads((ART / 'export/bull.json').read_text()); REST = np.array(INFO['rest']); N = len(REST); S = INFO['surfaces']; NAMES = [s['name'] for s in S]
POSES = json.loads((ART / 'qa/poses.json').read_text()) if (ART / 'qa/poses.json').exists() else {}
POSES['rest'] = dict(bones=INFO['rest'], valve=[1, 1], stub=[0, 0], heat=.1, warning=0, eye=1, lamp=[.7, .7], embers=.8, puffs=[], sparks=[], shapes=[])
FLANK, PER, VALVE, STUB = 65, 11, 9, 10
# Where the camera stands and looks, in centimetres: forward, right, up. Then its angle of view.
CAMS = {'quarter': ((760, 520, 230), (0, 0, 140), 38), 'left': ((700, -560, 210), (0, 0, 140), 38), 'front': ((980, 30, 190), (0, 0, 140), 30), 'side': ((-5, 1000, 180), (-5, 0, 140), 36), 'back': ((-760, 520, 290), (-20, 0, 130), 38), 'far': ((2600, 1500, 300), (0, 0, 140), 16), 'hunter': ((1050, 230, 190), (0, 0, 130), 60), 'top': ((60, 10, 1150), (0, 0, 0), 36),
    'head': ((470, 190, 190), (200, 0, 168), 34), 'valve': ((240, 420, 240), (0, 140, 185), 30), 'valveleft': ((240, -420, 240), (0, -140, 185), 30), 'throat': ((330, 260, 110), (135, 0, 145), 34), 'hump': ((330, -260, 420), (30, 0, 245), 34), 'rump': ((-470, 260, 250), (-165, 20, 175), 36), 'leg': ((300, 330, 70), (95, 90, 75), 32), 'flank': ((-60, 520, 130), (-40, 100, 130), 36), 'road': ((1500, 900, 380), (420, 0, 90), 44)}
bpy.ops.wm.read_factory_settings(use_empty=True); s = bpy.context.scene; s.unit_settings.system = 'METRIC'; s.unit_settings.scale_length = 0.01

def frames(rows): R = np.asarray(rows, float); M = np.zeros((len(R), 4, 4)); M[:, :3, 0], M[:, :3, 1], M[:, :3, 2], M[:, :3, 3] = R[:, 0:3], R[:, 3:6], R[:, 6:9], R[:, 9:12]; M[:, 3, 3] = 1; return M
def load(l):
    n, t = INFO['lods'][l]['vertices'], INFO['lods'][l]['triangles']; raw = (ART / ('export/bull.lod%d.bin' % l)).read_bytes(); o = 0; got = []
    for kind, width, count in (('<f4', 3, n), ('<f4', 3, n), ('<f4', 3, n), ('<u4', 2, n), ('<f4', 2, n), ('<u4', 3, t)): got.append(np.frombuffer(raw, kind, count * width, o).reshape(-1, width)); o += count * width * 4
    return got
class Nodes:
    """Just enough to write a shader as arithmetic."""
    def __init__(s, name): s.m = bpy.data.materials.new(name); s.t = s.m.node_tree; s.b = next(n for n in s.t.nodes if n.type == 'BSDF_PRINCIPLED')
    def attr(s, name, out='Fac'): n = s.t.nodes.new('ShaderNodeAttribute'); n.attribute_name = name; return n.outputs[out]
    def link(s, a, b): s.t.links.new(a, b)
    def math(s, op, a, b=0., c=0., clamp=False):
        n = s.t.nodes.new('ShaderNodeMath'); n.operation = op; n.use_clamp = clamp
        for i, v in enumerate((a, b, c)): (s.link(v, n.inputs[i]) if hasattr(v, 'links') else setattr(n.inputs[i], 'default_value', v))
        return n.outputs[0]
    def mul(s, a, b): return s.math('MULTIPLY', a, b)
    def add(s, a, b): return s.math('ADD', a, b)
    def sub(s, a, b): return s.math('SUBTRACT', a, b)
    def step(s, a, b, v): n = s.t.nodes.new('ShaderNodeMapRange'); n.interpolation_type = 'SMOOTHSTEP'; n.inputs[1].default_value, n.inputs[2].default_value = a, b; s.link(v, n.inputs[0]); return n.outputs[0]
    def mix(s, a, b, t):
        n = s.t.nodes.new('ShaderNodeMix'); n.data_type = 'RGBA'; s.link(t, n.inputs[0]) if hasattr(t, 'links') else setattr(n.inputs[0], 'default_value', t)
        for i, v in ((6, a), (7, b)): (s.link(v, n.inputs[i]) if hasattr(v, 'links') else setattr(n.inputs[i], 'default_value', (*v, 1)))
        return n.outputs[2]
    def tint(s, c, k):
        n = s.t.nodes.new('ShaderNodeVectorMath'); n.operation = 'SCALE'; s.link(c, n.inputs[0]); s.link(k, n.inputs['Scale']) if hasattr(k, 'links') else setattr(n.inputs['Scale'], 'default_value', k); return n.outputs[0]
    def noise(s, at, scale, detail, rough=.6): n = s.t.nodes.new('ShaderNodeTexNoise'); n.inputs['Scale'].default_value = scale; n.inputs['Detail'].default_value = detail; n.inputs['Roughness'].default_value = rough; s.link(at, n.inputs['Vector']); return s.step(.3, .7, n.outputs[0])
def paint():
    g = Nodes('bull'); A = g.attr; col, rest = A('col', 'Color'), A('rest', 'Vector'); ao, edge, coat, metal, rough, patina, hide = (A(k) for k in ('ao', 'edge', 'coat', 'metal', 'rough', 'patina', 'hide'))
    broad, fine, grit = g.noise(rest, 3.2, 4), g.noise(rest, 17, 4), g.noise(rest, 90, 3); hidden = g.sub(1., ao); grime = g.step(.12, .8, g.add(hidden, g.mul(g.sub(broad, .5), .5)))
    chip = g.mul(edge, g.step(.36, .56, g.add(g.mul(fine, .65), g.mul(broad, .35)))); flake = g.step(.70, .74, g.add(g.mul(fine, .5), g.mul(broad, .5)))
    glaze = g.tint(col, g.add(.74, g.mul(broad, .4))); glaze = g.mix(glaze, (.20, .165, .13), g.math('MAXIMUM', g.mul(chip, .85), g.mul(flake, .65))); glaze = g.mix(glaze, g.tint(glaze, .28), g.mul(grime, .85))
    bare = g.tint(col, g.add(.66, g.mul(broad, .55))); bare = g.mix(bare, (.16, .065, .025), g.mul(g.mul(grime, g.step(.3, .7, fine)), .7)); rub = g.mul(edge, g.step(.2, .5, fine)); bare = g.mix(bare, (.5, .47, .42), g.mul(rub, .85)); bare = g.tint(bare, g.sub(1., g.mul(grime, .5)))
    bloom = g.mul(g.step(.42, .74, g.add(g.add(g.mul(broad, .5), g.mul(fine, .35)), g.mul(hidden, .35))), g.math('MINIMUM', g.mul(patina, 1.25), 1.)); bare = g.mix(bare, g.mix((.05, .16, .13), (.19, .36, .30), fine), bloom)
    skin = g.tint(col, g.add(.62, g.mul(broad, .6))); skin = g.mix(skin, g.tint(skin, .4), g.mul(grime, .8)); skin = g.mix(skin, (.36, .23, .13), g.mul(rub, .6))
    c = g.mix(bare, glaze, coat); c = g.mix(c, skin, hide); up = g.t.nodes.new('ShaderNodeSeparateXYZ'); g.link(rest, up.inputs[0]); soil = g.mul(g.sub(1., g.step(.06, .75, up.outputs[2])), g.step(.3, .7, g.add(broad, g.mul(hidden, .4)))); c = g.mix(c, (.20, .10, .055), g.mul(soil, .75))
    g.link(c, g.b.inputs['Base Color']); dull = g.math('MAXIMUM', g.math('MAXIMUM', g.mul(bloom, g.sub(1., coat)), g.mul(grime, .6)), soil); g.link(g.add(g.mul(rough, g.sub(1., dull)), g.mul(dull, .88)), g.b.inputs['Roughness']); g.link(g.mul(metal, g.sub(1., dull)), g.b.inputs['Metallic'])
    b = g.t.nodes.new('ShaderNodeBump'); b.inputs['Strength'].default_value = .35; b.inputs['Distance'].default_value = .6; g.link(g.add(g.mul(grit, .5), g.mul(fine, .6)), b.inputs['Height']); g.link(b.outputs[0], g.b.inputs['Normal']); g.link(A('light', 'Color'), g.b.inputs['Emission Color']); g.b.inputs['Emission Strength'].default_value = 1; return g.m
PAINT = paint()
def plain(name, color, rough=.8, glow=0): g = Nodes(name); I = g.b.inputs; I['Base Color'].default_value = (*color, 1); I['Roughness'].default_value = rough; I['Emission Color'].default_value = (*color, 1); I['Emission Strength'].default_value = glow; return g.m
def smoke():
    g = Nodes('puff'); A = g.attr; d = A('away'); n = g.noise(A('swirl', 'Vector'), 2.2, 3); a = g.mul(g.step(.25, .85, g.add(g.sub(1., d), g.mul(g.sub(n, .5), .8))), A('thick')); g.link(a, g.b.inputs['Alpha']); g.link(A('col', 'Color'), g.b.inputs['Base Color']); g.b.inputs['Roughness'].default_value = 1; g.link(A('light', 'Color'), g.b.inputs['Emission Color']); g.b.inputs['Emission Strength'].default_value = 1; g.m.surface_render_method = 'BLENDED'; return g.m
SMOKE, SPARK, BOX = smoke(), plain('spark', (1, .42, .1), .5, 12), plain('box', (.1, .9, 1), .5, 1)
MODELS = {}
def model(l):
    if l in MODELS: return MODELS[l]
    P, Nr, data, bones, weights, tris = load(l); me = bpy.data.meshes.new('bull%d' % l); ob = bpy.data.objects.new('bull%d' % l, me); s.collection.objects.link(ob); n = len(P); T = tris[:, ::-1]; me.vertices.add(n); me.loops.add(T.size); me.loops.foreach_set('vertex_index', T.ravel().astype(np.int32)); me.polygons.add(len(T)); me.polygons.foreach_set('loop_start', np.arange(0, T.size, 3, dtype=np.int32)); me.update(calc_edges=True); me.polygons.foreach_set('use_smooth', np.ones(len(T), bool)); me.materials.append(PAINT)
    ids = data[:, 0].astype(int); pick = lambda k: np.array([x[k] for x in S], float)[ids]
    def put(name, v, kind): a = me.attributes.new(name, kind, 'POINT'); a.data.foreach_set('color' if 'COLOR' in kind else 'vector' if 'VECTOR' in kind else 'value', np.asarray(v, np.float32).ravel())
    put('col', np.c_[pick('color'), np.ones(n)], 'FLOAT_COLOR'); put('light', np.zeros((n, 4)), 'FLOAT_COLOR'); put('rest', np.stack([P[:, 0], P[:, 2], P[:, 1]], 1), 'FLOAT_VECTOR'); put('ao', data[:, 2], 'FLOAT'); put('edge', data[:, 1], 'FLOAT'); put('hide', np.isin(ids, [NAMES.index(h) for h in INFO['hides']]), 'FLOAT')
    for k in ('metal', 'rough', 'coat', 'patina'): put(k, pick(k), 'FLOAT')
    X = np.c_[P[:, 0], -P[:, 2], P[:, 1]] * 100; Y = np.c_[Nr[:, 0], -Nr[:, 2], Nr[:, 1]]  # Unreal's axes: forward, right, up
    MODELS[l] = (ob, X, Y, ids, bones.astype(int), weights, P, data); return MODELS[l]
def draw(l, P):
    ob, X, Y, ids, bones, weights, raw, data = model(l); D = frames(P['bones']) @ np.linalg.inv(frames(REST))
    for side in range(2):
        for part, on in ((VALVE, P['valve'][side]), (STUB, P['stub'][side])):
            if not on: D[FLANK + side * PER + part, :3, :3] = 0; D[FLANK + side * PER + part, :3, 3] = frames(P['bones'])[0, :3, 3]
    M = D[bones[:, 0]] * weights[:, :1, None] + D[bones[:, 1]] * weights[:, 1:, None]; V = np.einsum('nij,nj->ni', M[:, :3, :3], X) + M[:, :3, 3]; W = np.einsum('nij,nj->ni', M[:, :3, :3], Y); W /= np.linalg.norm(W, axis=1, keepdims=True) + 1e-9
    V[:, 1] *= -1; W[:, 1] *= -1; me = ob.data; me.vertices.foreach_set('co', V.astype(np.float32).ravel()); me.update(); me.normals_split_custom_set_from_vertices(W.astype(np.float32))
    name = np.array(NAMES)[ids]; own = np.array([x['color'] for x in S])[ids]; E = np.zeros((len(ids), 4)); h = P['heat']; hot = np.array([INFO['heats'].get(x, 0) for x in NAMES])[ids]
    glow = np.clip(h * 1.5 - (1 - hot) * .95, 0, 1)[:, None] * (hot > 0)[:, None]; ao = data[:, 2:3]; E[:, :3] = glow ** 1.5 * (np.array((1, .05, .004)) * (1 - glow) + np.array((1, .17, .015)) * glow) * np.clip(2.6 - 2.1 * ao, .25, 2)
    eye = np.array((.25, .88, .8)) * (1 - P['warning']) + np.array((1, .30, .04)) * P['warning']; E[name == 'EYE', :3] = eye * 5 * P['eye']; E[name == 'FIRE', :3] = np.array((1, .16, .015)) * 1.2 * P['embers']
    for side in range(2): E[(name == 'VALVE_LAMP') & ((raw[:, 2] < 0) == bool(side)), :3] = np.array((1, .30, .03)) * 1.1 * P['lamp'][side]
    me.attributes['light'].data.foreach_set('color', E.astype(np.float32).ravel()); return ob
def cloud(P, eye):
    """Cards that face the camera, as the component lays them."""
    me = bpy.data.meshes.new('puffs'); ob = bpy.data.objects.new('puffs', me); s.collection.objects.link(ob); Q = P['puffs']
    if not Q: return ob
    R = 5; ring = [(0, 0)] + [(math.cos(a / 16 * math.tau) * r / R, math.sin(a / 16 * math.tau) * r / R) for r in range(1, R + 1) for a in range(16)]; vs, fs, away, swirl, col, light, thick = [], [], [], [], [], [], []
    for q in sorted(Q, key=lambda q: -(Vector((q[0], -q[1], q[2])) - eye).length):
        at = Vector((q[0], -q[1], q[2])); n = (eye - at).normalized(); r = n.cross(Vector((0, 0, 1))).normalized(); u = r.cross(n); base = len(vs); size, alpha, heat, kind, seed, cold = q[3], q[4], q[5], q[6], q[7], q[8]
        for x, y in ring: vs.append(at + (r * x + u * y) * size); away.append(math.hypot(x, y)); swirl.append((x + seed * 31, y + seed * 17, seed * 9)); col.append((*((.34, .22, .14) if kind else (.78, .85, .9) if cold else (.82, .79, .75)), 1)); light.append((heat * .9 * (not cold), heat * (.30 if not cold else .35), heat * (.06 if not cold else .5), 1)); thick.append(alpha)
        for a in range(16): fs.append((base, base + 1 + a, base + 1 + (a + 1) % 16))
        for k in range(R - 1):
            for a in range(16): i, j = base + 1 + k * 16 + a, base + 1 + k * 16 + (a + 1) % 16; fs.append((i, i + 16, j + 16, j))
    me.from_pydata(vs, [], fs); me.materials.append(SMOKE)
    for name, v, kind in (('away', away, 'FLOAT'), ('thick', thick, 'FLOAT'), ('swirl', swirl, 'FLOAT_VECTOR'), ('col', col, 'FLOAT_COLOR'), ('light', light, 'FLOAT_COLOR')): me.attributes.new(name, kind, 'POINT').data.foreach_set({'FLOAT': 'value', 'FLOAT_VECTOR': 'vector', 'FLOAT_COLOR': 'color'}[kind], np.array(v, np.float32).ravel())
    return ob
s.render.engine = 'BLENDER_EEVEE'; s.render.resolution_x, s.render.resolution_y = 1100, 760; s.view_settings.view_transform = 'AgX'; s.view_settings.look = 'AgX - Medium High Contrast'
try: s.eevee.taa_render_samples = 24; s.eevee.use_raytracing = True
except Exception: pass
w = bpy.data.worlds.new('sky'); s.world = w; b = next(n for n in w.node_tree.nodes if n.type == 'BACKGROUND'); b.inputs['Color'].default_value, b.inputs['Strength'].default_value = (.46, .58, .74, 1), .7
l = bpy.data.objects.new('sun', bpy.data.lights.new('sun', 'SUN')); l.data.energy, l.data.color, l.data.angle = 4.6, (1, .84, .62), .01; l.rotation_euler = Vector((-.62, .50, -.56)).to_track_quat('-Z', 'Y').to_euler(); s.collection.objects.link(l)
bpy.ops.mesh.primitive_plane_add(size=12000); bpy.context.object.data.materials.append(plain('ground', (.23, .135, .08), .95))
bpy.ops.mesh.primitive_cylinder_add(radius=20, depth=150, location=(-60, 330, 75)); man = bpy.context.object; man.data.materials.append(plain('man', (.08, .16, .2))); bpy.ops.mesh.primitive_uv_sphere_add(radius=13, location=(-60, 330, 168)); head = bpy.context.object; head.data.materials.append(man.data.materials[0])
cam = bpy.data.objects.new('cam', bpy.data.cameras.new('cam')); s.collection.objects.link(cam); s.camera = cam; cam.data.clip_end = 30000
for job in args[1:]:
    cn, pn, *more = job.split(':'); level = next((int(x[3]) for x in more if x.startswith('lod')), 0); P = POSES[pn]; ob = draw(level, P); extra = []
    for k, v in MODELS.items(): v[0].hide_render = k != level
    at, to, fov = CAMS[cn]; V = lambda p: Vector((p[0], -p[1], p[2])); cam.location = V(at); cam.data.angle = math.radians(fov); cam.rotation_euler = (V(to) - V(at)).to_track_quat('-Z', 'Y').to_euler(); extra.append(cloud(P, cam.location.copy()))
    if 'box' in more:
        for kind, size, f in P['shapes']:
            M = Matrix([list(r) for r in frames([f])[0]]); F = Matrix.Diagonal((1, -1, 1, 1))
            if kind == 0: bpy.ops.mesh.primitive_cube_add(size=2); D = Matrix.Diagonal((*size, 1))
            elif kind == 2: bpy.ops.mesh.primitive_uv_sphere_add(radius=1, segments=16, ring_count=10); D = Matrix.Diagonal((size[0],) * 3 + (1,))
            else: bpy.ops.mesh.primitive_cylinder_add(radius=1, depth=2, vertices=14); D = Matrix.Diagonal((size[0], size[0], size[2], 1))
            o = bpy.context.object; o.matrix_world = F @ M @ D @ F; m = o.modifiers.new('w', 'WIREFRAME'); m.thickness = .03; m.use_even_offset = False; o.data.materials.append(BOX); extra.append(o)
    for q in P['sparks']: bpy.ops.mesh.primitive_ico_sphere_add(radius=2.2, subdivisions=1, location=(q[0], -q[1], q[2])); o = bpy.context.object; o.data.materials.append(SPARK); extra.append(o)
    man.hide_render = head.hide_render = cn in ('head', 'valve', 'throat', 'rump', 'leg', 'top', 'flank', 'valveleft', 'hump')
    bpy.context.view_layer.update(); s.render.filepath = str(out / (job.replace(':', '_') + '.png')); bpy.ops.render.render(write_still=True)
    for o in extra: bpy.data.objects.remove(o)
