# Turns two Tripo Arc-Spears into three game looks: Common, Rare (the common mesh, refinished and dressed here) and Epic.
# Uncommon is the common look with the parts under its dye mask turned green by the material. The cues sit on both ends of the shaft: the play camera
# sees the butt of a spear in hand and the head of one on the back. Her body hides everything from the fist to the collar.
# From game/unreal. Without names it makes all three; named looks can run side by side:
#   blender -b --factory-startup --python scripts/spearlooks_build.py -- Common
# Reads ../.artifacts/arcspear/<common|epic>-raw (not in Git). Writes assets/arcspear/mesh and tex, which spearlooks_import.py reads,
# and assets/arcspear/work/<Look>.blend for spearlooks_look.py. The reasons are in art/spear-looks.md.
import bpy, bmesh, hashlib, json, math, os, random, struct, sys, time
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

T0 = time.time(); HERE = os.path.dirname(os.path.abspath(__file__)); OUT = os.path.normpath(os.path.join(HERE, '..', 'assets', 'arcspear')); RAW = os.path.normpath(os.path.join(HERE, '..', '..', '.artifacts', 'arcspear'))
for d in ('mesh', 'tex', 'work'): os.makedirs(os.path.join(OUT, d), exist_ok=True)
SIZE, OVER = 1024, 2     # sheet, and samples each way in a texel
PAINT = ((-66, -46), (-43, -40), (64, 86))  # cm along the shaft
STRIP = .125             # bottom of each sheet, kept for the pieces made here
LONG = 228.              # cm, foot to tip. The present spear runs from -78 to 150 with the right fist at 0

# Raw height to cm along the shaft. Only plain shaft stretches: grip under the right fist, head and foot at true length.
ALONG = dict(Common=[(0, -78), (.043, -68.2), (.392, -14), (.521, 15.4), (.742, 91.2), (1, 150)], Epic=[(0, -78), (.11, -53), (.325, -15.5), (.46, 15.5), (.517, 39.8), (1, 150)])
# Parts by their lowest index in the raw file: name, scale across, share of triangles kept near, from 7 m and from 18 m.
PARTS = dict(
    Common={0: ('grip', .66, .55, .22, .08), 2: ('cord', .68, .5, .14, .05), 20: ('cap', .66, .5, .3, .12), 26: ('collar', .66, .6, .35, .25), 28: ('wood', .6, 1, .5, .25), 30: ('socket', .68, 1, .6, .25),
            535: ('blade', 1, 1, .7, .4), 840: ('rivet', .68, .4, 0, 0), 1359: ('bolt', 1, .35, 0, 0), 1362: ('bolt', 1, .35, 0, 0), 2143: ('bolt', 1, .35, 0, 0), 2146: ('bolt', 1, .35, 0, 0)},
    Epic={0: ('cable', .67, .7, .3, 0), 12: ('cable', .67, .7, .3, .12), 66: ('shaft', .65, .6, .3, .1), 72: ('collar', .74, .75, .35, .14), 90: ('prong', 1, 1, .5, .25), 91: ('prong', 1, 1, .5, .25),
          104: ('emitter', .82, .8, .35, .12), 114: ('blade', 1, 1, .6, .25)})
# Left out: 1477, 2952 and 2954 of the common spear (a stub and two rivets inside the flattened blade), and the epic spear's four moulded bells of cloth.

CLOTH = dict(Common=(.3, .2, .1), Rare=(.016, .072, .22), Epic=(.105, .028, .20))  # linear. The dye of each quality: blue and violet, as on the gear screen

lin = lambda c: np.where(c <= .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4)
srgb = lambda c: np.where(c <= .0031308, c * 12.92, 1.055 * np.clip(c, 0, None) ** (1 / 2.4) - .055)
unit = lambda v: v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)
def step(a, b, x): t = np.clip((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)
def noise(p, seed=0):
    """Smooth value noise over points, 0 to 1."""
    i = np.floor(p).astype(np.int64); f = p - i; f = f * f * (3 - 2 * f); out = 0
    for c in range(8):
        o = np.array([c & 1, c >> 1 & 1, c >> 2 & 1]); q = i + o; h = (q[:, 0] * 73856093 ^ q[:, 1] * 19349663 ^ q[:, 2] * 83492791 ^ seed * 2654435761) & 0xffffffff
        h = ((h ^ h >> 13) * 1274126177) & 0xffffffff; out = out + ((h ^ h >> 16) & 0xffff) / 65535. * np.prod(np.where(o, f, 1 - f), 1)
    return out

def load(kind):
    bpy.ops.wm.read_factory_settings(use_empty=True); bpy.ops.import_scene.fbx(filepath=os.path.join(RAW, f'{kind}-raw', f'arcspear_{kind}.fbx'))
    o = next(o for o in bpy.data.objects if o.type == 'MESH'); m = o.data; m.calc_loop_triangles()
    P = np.array([(o.matrix_world @ v.co)[:] for v in m.vertices]); T = np.array([t.vertices[:] for t in m.loop_triangles]); L = np.array([t.loops[:] for t in m.loop_triangles])
    uv = np.zeros(len(m.loops) * 2); m.uv_layers[0].data.foreach_get('uv', uv); lab = np.arange(len(P))
    while True:
        n = lab.copy(); low = lab[T].min(1)
        for i in range(3): np.minimum.at(n, T[:, i], low)
        n = n[n]
        if (n == lab).all(): break
        lab = n
    tex = {}
    for im in bpy.data.images:
        if im.size[0]: a = np.empty(im.size[0] * im.size[1] * 4, 'f4'); im.pixels.foreach_get(a); tex[im.name.rsplit('_', 1)[1].split('.')[0]] = a.reshape(im.size[1], im.size[0], 4)[..., :3]
    return P, T[:, ::-1], uv.reshape(-1, 2)[L[:, ::-1]], lab, tex # turned over, because fit() mirrors. Faces look outwards here and write() turns them back

def fit(look, P, lab, part, name, across):
    """Raw metres to cm in the spear's own space: X up the shaft, Y across the blade, Z through it. Swapping two axes turns Blender's hand into Unreal's."""
    Q = P[lab == part]; k = np.array(ALONG[look]); x = np.interp(Q[:, 2], k[:, 0], k[:, 1]); axis = -.0049 if look == 'Common' else -.003
    y, z = Q[:, 1] * LONG, (Q[:, 0] - axis) * LONG; w = np.full(len(Q), across)
    if name == 'blade' or name == 'bolt':
        if look == 'Common': z = z * .2; w = .68 + .34 * step(112, 121, x); return np.stack([x, y * w, z], 1) # two crossed plates become one plate with a raised spine
        z = z - 1.14; return np.stack([x, y, z * 1.25], 1)                                                     # came out a centimetre off the shaft
    if name == 'emitter': z = z - .98
    if name == 'prong': y = y - np.sign(y) * .85; return np.stack([x, y, z * .8], 1)
    return np.stack([x, y * w, z * w], 1)

# ------------------------------------------------------------------ pieces made here. Their sheet is a strip of four small swatches.
SWATCH = dict(wool=(0., .46), cordage=(.47, .69), band=(.70, .84), knot=(.85, .915), light=(.93, .99))
class Extra:
    def __init__(s): s.P, s.T, s.UV, s.N = [], [], [], []
    def tube(s, name, path, radii, sides, across=(0, 1), along=(0, 1), cap=False, squash=1.):
        path = np.array(path, float); a, b = SWATCH[name]; base = len(s.P); n = len(path)
        for i in range(n):
            d = unit(path[min(i + 1, n - 1)] - path[max(i - 1, 0)]); u = unit(np.cross(d, (0, .31, .95) if abs(d[2]) < .8 else (0, 1, 0))); w = np.cross(d, u)
            for j in range(sides): t = j / sides * 2 * math.pi; s.P.append(path[i] + u * math.cos(t) * radii[i] + w * math.sin(t) * radii[i] * squash)
        at = lambda i, j: (a + (b - a) * (along[0] + (along[1] - along[0]) * i / (n - 1)), STRIP * (.08 + .8 * (across[0] + (across[1] - across[0]) * j / sides)))
        for i in range(n - 1):
            for j in range(sides):
                q = [(i, j), (i, j + 1), (i + 1, j + 1), (i + 1, j)]; v = [base + r * sides + c % sides for r, c in q]; c = [at(*k) for k in q]
                for tri in ((0, 1, 2), (0, 2, 3)): s.T.append([v[k] for k in tri]); s.UV.append([c[k] for k in tri]); s.N.append(name)
        if cap:
            for i, order in ((0, -1), (n - 1, 1)):
                for j in range(1, sides - 1): v = [base + i * sides, base + i * sides + j, base + i * sides + j + 1][::order]; s.T.append(v); s.UV.append([at(i, 0), at(i, .5), at(i, 1)]); s.N.append(name)
def tassel(e, at, angle, length, rng, strands, size=1.):
    """Hangs towards the foot. A knot, a wire band and loose strands of uneven length."""
    out = np.array([0, math.cos(angle), math.sin(angle)]); side = np.array([0, -out[2], out[1]]); p = lambda x, o, t=0: np.array([x, 0, 0]) + out * o + side * t
    if strands == 1: return e.tube('wool', [p(at - .9, 2.75), p(at - 3.2, 2.85), p(at - 3.8, 2.9), p(at - 3.7 - length * .8, 3.1), p(at - 3.7 - length, 3.1)], [.4 * size, .7 * size, .6 * size, 1.5 * size, .6 * size], 5)
    bulk = 1 if strands > 8 else 1.55
    e.tube('cordage', [p(at + .4, 1.5), p(at + .1, 2.3), p(at - 1.2, 2.75)], [.22, .24, .24], 5, (0, .2), (0, .1))
    e.tube('knot', [p(at - .9, 2.75), p(at - 1.5, 2.8), p(at - 2.4, 2.85), p(at - 3.1, 2.85)], [.25 * size, .78 * size, .8 * size, .5 * size], 8); e.tube('band', [p(at - 2.9, 2.85), p(at - 3.0, 2.85), p(at - 3.9, 2.9), p(at - 4., 2.9)], [.5 * size, .68 * size, .68 * size, .5 * size], 8)
    for i in range(strands):
        t = i * 2.39996; r = math.sqrt((i + .5) / strands); L = length * rng.uniform(.8, 1.06); bend = rng.uniform(-.35, .35); path = []; spread = 1.45 * size
        for f in (0, .3, .68, 1): g = (.42 + .58 * f ** .8) * r * spread; path.append(p(at - 3.7 - L * f, 2.9 + .25 * f + math.cos(t) * g, math.sin(t) * g + bend * f * f))
        v = rng.uniform(0, .8); e.tube('wool', path, [.27 * size * bulk, .34 * size * bulk, .3 * size * bulk, .05], 3, (v, v + .2))
def band(e, x0, x1, r, sides=16): e.tube('band', [(x0, 0, 0), (x0 + .15, 0, 0), (x1 - .15, 0, 0), (x1, 0, 0)], [r - .25, r, r, r - .25], sides)
def lamp(e, x0, x1, r, sides=12):
    """A lit glass sleeve between two metal rings. It is round, so it reads from every side."""
    e.tube('light', [(x0, 0, 0), (x0 + .3, 0, 0), (x1 - .3, 0, 0), (x1, 0, 0)], [r - .3, r, r, r - .3], sides); band(e, x0 - 1.3, x0 + .2, r + .28, sides); band(e, x1 - .2, x1 + 1.3, r + .28, sides)
def wrapping(e, x0, x1, r, turns, sides=14):
    """Cord wound round the shaft: a ridged sleeve, one ridge to a turn."""
    n = turns * 3; e.tube('cordage', [(x0 + (x1 - x0) * i / n, 0, 0) for i in range(n + 1)], [r + (.16 if i % 3 == 1 else .1 if i % 3 == 2 else 0) for i in range(n + 1)], sides)

def obj(name, P, T, UV, groups, names):
    m = bpy.data.meshes.new(name); m.from_pydata(P.tolist(), [], T.tolist()); u = m.uv_layers.new(name='old'); u.data.foreach_set('uv', UV.reshape(-1).astype('f4'))
    for n in names: m.materials.append(bpy.data.materials.get(n) or bpy.data.materials.new(n))
    m.polygons.foreach_set('material_index', groups); o = bpy.data.objects.new(name, m); bpy.context.scene.collection.objects.link(o); return o

def thin(o, share):
    """Blender's collapse, which keeps the sheet coordinates in step."""
    if share >= 1: return o
    bpy.context.view_layer.objects.active = o; d = o.modifiers.new('d', 'DECIMATE'); d.ratio = share; d.use_collapse_triangulate = True; bpy.ops.object.modifier_apply(modifier='d'); return o

def arrays(o):
    m = o.data; m.calc_loop_triangles(); n = len(m.loop_triangles); T, L = np.empty(n * 3, int), np.empty(n * 3, int); m.loop_triangles.foreach_get('vertices', T); m.loop_triangles.foreach_get('loops', L)
    P = np.empty(len(m.vertices) * 3); m.vertices.foreach_get('co', P); N = np.array([c.vector[:] for c in m.corner_normals]); G = np.empty(n, int); m.loop_triangles.foreach_get('material_index', G)
    get = lambda k: (lambda a: (m.uv_layers[k].data.foreach_get('uv', a), a.reshape(-1, 2))[1])(np.empty(len(m.loops) * 2, 'f4'))
    return P.reshape(-1, 3), T.reshape(-1, 3), N[L].reshape(-1, 3, 3), {k.name: get(k.name)[L].reshape(-1, 3, 2) for k in m.uv_layers}, np.array([x.name for x in m.materials])[G]

def select(obs):
    bpy.ops.object.select_all(action='DESELECT')
    for o in obs: o.select_set(True)
    bpy.context.view_layer.objects.active = obs[0]

def join(obs, name):
    select(obs); bpy.ops.object.join(); o = bpy.context.view_layer.objects.active; o.name = name; o.data.set_sharp_from_angle(angle=math.radians(40)); return o

# ------------------------------------------------------------------ surfaces
def finish(look, name, c, metal, rough, p, half):
    """Takes what Tripo painted, in linear colour, and grades it for the look. Returns colour, metal, roughness, glow and how much of Tripo's relief to keep."""
    lum = c @ np.array([.2126, .7152, .0722]); grey = lum[:, None]; n = noise(p * .8, 3); fine = noise(p * (1.2, 5, 5), 5); glow = np.zeros(len(c)); relief = .7; x, y = p[:, 0], np.abs(p[:, 1])
    if name == 'wood':
        old = (step(6, 9, x) * (1 - step(43, 47, x)))[:, None]; grain = .55 + .9 * noise(p * (.12, 7, 7), 21); c = c * (1 - old) + np.array([.115, .062, .034]) * grain[:, None] * old; lum = c @ np.array([.2126, .7152, .0722]); grey = lum[:, None]; relief = .5 * (1 - old[:, 0])
    if look == 'Common':
        if name == 'wood': c = (c * .6 + grey * .4) * (.62 + .5 * n)[:, None]; rough = np.clip(rough + .12, .7, .95); metal = metal * 0
        elif name in ('blade', 'bolt', 'rivet'):
            edge = step(.8, .97, y / np.maximum(half(x), .3)); rust = .45 * noise(p * (.3, .5, .5), 9) + .33 * noise(p * (.9, 1.6, 1.6), 10) + .22 * noise(p * 4, 12) + .16 * step(124, 110, x); stain = .8 * step(.50, .74, rust) * (1 - edge)
            c = np.full_like(c, .20) * (.7 + .6 * n)[:, None]; c = c * (1 + .9 * edge)[:, None]; c = c * (1 - stain)[:, None] + np.array([.085, .05, .033]) * stain[:, None]; metal = 1 - .75 * stain; rough = .5 - .14 * edge + .28 * stain + .1 * fine; relief = .25
        elif name in ('collar', 'socket'): c = (c * .7 + grey * .3) * (.45 + .45 * n)[:, None]; rough = np.clip(rough + .2, .5, .8); metal = np.full(len(c), .85); relief = .5
        elif name == 'cap': c = c * .6; rough = np.clip(rough + .15, .5, .85); relief = .4
        elif name == 'cord': c = c * np.array([.62, .58, .5]); rough = np.full(len(c), .92); metal = metal * 0
        else: c = c * (.75 + .4 * n)[:, None]; rough = np.clip(rough + .1, .65, .95); metal = metal * 0
    elif look == 'Rare':
        if name == 'wood': c = np.array([.105, .042, .022]) * (.55 + .9 * np.clip(lum / .12, 0, 1.4) * .6 + .25 * fine)[:, None]; rough = np.full(len(c), .42) + .1 * fine; metal = metal * 0
        elif name in ('blade', 'bolt'):
            w = np.maximum(half(x), .3); r = y / w; edge = step(.84, .95, r); field = step(110, 113, x) * (1 - step(140.2, 140.6, x)) * (1 - step(.60, .64, r)); line = np.clip(1 - np.abs(y - .70 * w) / .34, 0, 1) ** .5 * step(109, 112, x) * (1 - step(140.9, 141.1, x))
            line = np.maximum(line, np.clip(1 - np.abs(x - 140.5) / .5, 0, 1) * (r < .7)); c = np.array([.46, .48, .50]) * (.82 + .25 * n)[:, None]; c = c * (1 + .35 * edge)[:, None]; metal = np.full(len(c), 1.); rough = .3 - .1 * edge + .08 * fine
            c = c * (1 - field)[:, None] + np.array([.055, .062, .07]) * field[:, None]; rough = rough + .14 * field
            f = (x - 117.4) / 4.2; k = f - np.floor(f); tri = (y > .95) & (y < .95 + (1 - k) * np.minimum(.52 * w - .95, 2.4)) & (k < .86) & (x > 117.4) & (x < 134.1); c = np.where(tri[:, None], np.array([.014, .16, .48]), c); metal = np.where(tri, 0, metal); rough = np.where(tri, .22, rough)
            c = c * (1 - line)[:, None] + np.array([.66, .25, .10]) * line[:, None]; rough = rough * (1 - line) + .26 * line; relief = .08
        elif name in ('collar', 'socket'): c = np.array([.62, .24, .10]) * (.75 + .4 * n)[:, None]; metal = np.full(len(c), 1.); rough = .3 + .12 * fine; relief = .3
        elif name in ('cap', 'rivet'): c = np.array([.62, .40, .15]) * (.7 + .4 * n)[:, None]; metal = np.full(len(c), 1.); rough = .34 + .1 * fine; relief = .2
        elif name == 'cord': c = np.array(CLOTH[look]) * (.45 + 1.5 * np.clip(lum / .4, 0, 1))[:, None]; rough = np.full(len(c), .85); metal = metal * 0
        else: c = np.array([.15, .027, .02]) * (.5 + 1.6 * np.clip(lum / .05, 0, 1.2) * .6)[:, None]; rough = np.full(len(c), .62); metal = metal * 0
    else:
        teal = np.clip((np.minimum(c[:, 1], c[:, 2]) - c[:, 0] * 1.6) * 3, 0, 1)
        if name == 'emitter': clamp = np.abs(x - 109) < .8; teal = np.where(clamp, 0, teal); c = np.where(clamp[:, None], np.array([.62, .24, .10]), c); metal = np.where(clamp, 1, metal); glow = step(.35, .8, teal); rough = np.clip(rough, .25, .6); c = c * (1 - .2 * glow)[:, None]
        elif name == 'blade':
            warm = np.clip((c[:, 0] - c[:, 2] * 1.35) * 5, 0, 1) * (1 - teal); c = c * np.where(teal > .3, 1., .8)[:, None]; steel = 1 - np.maximum(warm, teal > .3); c = c * (1 - steel)[:, None] + np.array([.40, .415, .44])[None] * (steel * (.72 + .3 * n + .12 * fine) * (1 + .45 * step(.84, .96, y / np.maximum(half(x), .3))))[:, None]
            c = c * (1 - warm)[:, None] + np.array([.64, .25, .10]) * warm[:, None]; metal = np.where(teal > .3, 0, 1.); rough = np.where(warm > .5, .32, .42 + .1 * fine - .12 * step(.84, .96, y / np.maximum(half(x), .3))); relief = .35
        elif name == 'prong': c = np.array([.62, .24, .10]) * (.75 + .35 * n)[:, None]; metal = np.full(len(c), 1.); rough = .28 + .1 * fine; relief = .3
        elif name == 'cable': c = np.array([.60, .24, .11]) * (.35 + 1.1 * np.clip(lum / .2, 0, 1))[:, None]; metal = np.full(len(c), .9); rough = .42 + .1 * fine; relief = .6
        elif name == 'shaft':
            green = (c[:, 1] > c[:, 0] * 1.4); gold = ~green & (np.abs(x) < 19) & (lum > .12); foot = ~green & (x < -52); wood = ~(green | gold | foot); c = np.where(wood[:, None], np.array([.085, .034, .02]) * (.75 + .4 * fine + .3 * n)[:, None], c)
            c = np.where(gold[:, None], np.array([.66, .42, .15]) * (.8 + .3 * n)[:, None], c); c = np.where(green[:, None], np.array(CLOTH[look]) * (.4 + 2.2 * np.clip(c[:, 1] / .3, 0, 1))[:, None], c); metal = np.where(gold, 1, np.where(wood | green, 0, np.where(foot, .95, metal))); rough = np.where(wood, .36 + .1 * fine, np.where(green, .85, np.where(gold, .3, np.clip(rough, .3, .6)))); relief = np.where(wood | gold, .2, .8)
        elif name == 'collar': ivory = step(.28, .5, c.min(1)); metal = metal * (1 - ivory); c = c * (1 - .25 * ivory)[:, None]; rough = np.clip(rough, .35, .6) * (1 - ivory) + .42 * ivory; relief = .5
    return c, metal, rough, glow, relief

def dyed(look, name, p):
    """What the uncommon finish turns green: the cord, and worn paint on the plain shaft at both ends."""
    if look != 'Common' or name not in ('wood', 'cord'): return np.zeros(len(p))
    if name == 'cord': return np.ones(len(p))
    x = p[:, 0] + 1.6 * (noise(p * (.5, 2.2, 2.2), 31) - .5); chips = step(.24, .36, noise(p * (.7, 2.6, 2.6), 33)); return sum(step(a, a + .5, x) * (1 - step(b - .5, b, x)) for a, b in PAINT) * chips

def swatch(look, u, v):
    """The strip at the foot of the sheet. u runs along a strand or a winding, v across."""
    k = v / STRIP; f = .62 + .38 * np.abs(np.sin(k * 40 + np.sin(u * 60) * .6)); n = noise(np.stack([u * 90, v * 300, u * 0], 1), 11); c = np.zeros((len(u), 3)); metal = np.zeros(len(u)); rough = np.full(len(u), .9); t = np.clip(u / .46, 0, 1)
    ochre = np.array([.50, .235, .05]); a, b = np.array(CLOTH[look]), ochre
    dip = step(.60, .66, t + .05 * n)[:, None]; w = u < .465; c[w] = ((a * (1 - dip) + b * dip) * (f * (.7 + .5 * n))[:, None])[w]
    w = (u >= .465) & (u < .695); g = (u - .47) / .22; ridge = .5 + .5 * np.cos((g * 14 + k * .9) * 2 * math.pi); c[w] = (a * (.35 + .85 * ridge * (.7 + .5 * n))[:, None])[w]
    w = (u >= .695) & (u < .845); c[w] = (np.array([.66, .42, .15]) * (.8 + .3 * n)[:, None])[w]; metal[w] = 1; rough[w] = .3
    w = (u >= .845) & (u < .922); c[w] = (b * (f * .9)[:, None])[w]
    w = u >= .922; c[w] = np.array([.012, .26, .30]); rough[w] = .3; return c, metal, rough, w * 1.

def bake(look, o, tex):
    P, T, N, uv, G = arrays(o); new, old = uv['new'].astype(float), uv['old'].astype(float); R = SIZE * OVER; hi = np.zeros((R, R, 10)); hit = np.zeros((R, R), bool); made = np.array([g in SWATCH for g in G])
    # Shade in the corners: how much of the sky above each vertex is open within 7 cm.
    tree = BVHTree.FromPolygons(P.tolist(), T.tolist()); VN = np.zeros_like(P); np.add.at(VN, T.reshape(-1), N.reshape(-1, 3)); VN = unit(VN); k = np.arange(28) + .5; cz = np.sqrt(1 - k / 28 * .97); ang = k * 2.39996; rays = np.stack([np.cos(ang) * np.sqrt(1 - cz ** 2), np.sin(ang) * np.sqrt(1 - cz ** 2), cz], 1); ao = np.ones(len(P))
    for i, (p, n) in enumerate(zip(P, VN)):
        a = unit(np.cross(n, (1, 0, 0) if abs(n[0]) < .8 else (0, 1, 0))); D = rays[:, :1] * a + rays[:, 1:2] * np.cross(n, a) + rays[:, 2:] * n; s = Vector(p + n * .06); ao[i] = 1 - .85 * sum(tree.ray_cast(s, Vector(d), 7.)[0] is not None for d in D) / 28
    B = P[np.unique(T[G == 'blade'])]; xs = np.linspace(B[:, 0].min(), B[:, 0].max(), 60); w = np.zeros(60); E = P[T[G == 'blade']]
    for a, b in ((0, 1), (1, 2), (2, 0)): # the blade's outline, for edges and inlay that follow it
        A, C = E[:, a], E[:, b]; t = (xs[None] - A[:, :1]) / np.where(np.abs(C[:, :1] - A[:, :1]) < 1e-6, 1e-6, C[:, :1] - A[:, :1]); y = np.abs(A[:, 1:2] + t * (C[:, 1:2] - A[:, 1:2])); w = np.maximum(w, np.where((t >= 0) & (t <= 1), y, 0).max(0))
    half = lambda x: np.interp(x, xs, w)
    parts = {}
    for i in range(len(T)):
        q = new[i] * R; lo, hi_ = np.floor(q.min(0)).astype(int), np.ceil(q.max(0)).astype(int); lo = np.clip(lo, 0, R - 1); hi_ = np.clip(hi_, 1, R); X, Y = np.meshgrid(np.arange(lo[0], hi_[0]), np.arange(lo[1], hi_[1])); d1, d2 = q[1] - q[0], q[2] - q[0]; det = d1[0] * d2[1] - d1[1] * d2[0]
        if abs(det) < 1e-9: continue
        ex, ey = X.ravel() + .5 - q[0, 0], Y.ravel() + .5 - q[0, 1]; b1, b2 = (ex * d2[1] - ey * d2[0]) / det, (d1[0] * ey - d1[1] * ex) / det; inside = (b1 > -.02) & (b2 > -.02) & (b1 + b2 < 1.02)
        if inside.any(): W = np.stack([1 - b1 - b2, b1, b2], 1)[inside]; parts.setdefault(G[i], []).append((Y.ravel()[inside], X.ravel()[inside], np.full(inside.sum(), i), W))
    frame = lambda s, i: (lambda e1, e2, a, b: (unit(e1 * b[:, 1:2] - e2 * a[:, 1:2]) * np.sign(a[:, :1] * b[:, 1:2] - a[:, 1:2] * b[:, :1] + 1e-20), unit(e2 * a[:, :1] - e1 * b[:, :1]) * np.sign(a[:, :1] * b[:, 1:2] - a[:, 1:2] * b[:, :1] + 1e-20)))(P[T[i, 1]] - P[T[i, 0]], P[T[i, 2]] - P[T[i, 0]], s[i, 1] - s[i, 0], s[i, 2] - s[i, 0])
    for name, got in parts.items():
        yy, xx, i, W = (np.concatenate(a) for a in zip(*got)); at = lambda A: (A[i] * W[..., None]).sum(1); p = (P[T[i]] * W[..., None]).sum(1); n = unit(at(N)); shade = (ao[T[i]] * W).sum(1); glow = np.zeros(len(i)); bump = np.tile([0., 0, 1], (len(i), 1))
        if name in SWATCH: c, metal, rough, glow = swatch(look, (xx + .5) / R, (yy + .5) / R)
        else:
            s = at(old); h, wd = tex['basecolor'].shape[:2]; fx, fy = np.clip(s[:, 0] * wd - .5, 0, wd - 1.001), np.clip(s[:, 1] * h - .5, 0, h - 1.001); ix, iy = fx.astype(int), fy.astype(int); u, v = (fx - ix)[:, None], (fy - iy)[:, None]
            pick = lambda t: (t[iy, ix] * (1 - u) + t[iy, ix + 1] * u) * (1 - v) + (t[iy + 1, ix] * (1 - u) + t[iy + 1, ix + 1] * u) * v
            c, metal, rough, glow, relief = finish(look, name, lin(pick(tex['basecolor'])), pick(tex['metallic'])[:, 0], pick(tex['roughness'])[:, 0], p, half)
            m = pick(tex['normal']) * 2 - 1; m[:, :2] *= np.broadcast_to(relief, len(i))[:, None]; a, b = frame(old, i); world = unit(a * m[:, :1] + b * m[:, 1:2] + n * np.maximum(m[:, 2:], .2)); a, b = frame(new, i); a = unit(a - n * (a * n).sum(1, keepdims=True)); b = unit(b - n * (b * n).sum(1, keepdims=True)); bump = unit(np.stack([(world * a).sum(1), (world * b).sum(1), np.maximum((world * n).sum(1), .2)], 1))
        hi[yy, xx] = np.concatenate([np.clip(c, 0, 1), glow[:, None], shade[:, None], np.clip(rough, .05, 1)[:, None], np.clip(metal, 0, 1)[:, None], bump[:, :2], dyed(look, name, p)[:, None]], 1); hit[yy, xx] = True
    yy, xx = np.nonzero(~hit[:int(R * STRIP)]); c, metal, rough, glow = swatch(look, (xx + .5) / R, (yy + .5) / R) # the far tassels may land anywhere on their strip
    hi[yy, xx] = np.concatenate([np.clip(c, 0, 1), np.stack([glow, c[:, 0] * 0 + .8, rough, metal, metal * 0, metal * 0, metal * 0], 1)], 1); hit[yy, xx] = True
    wgt = hit.astype(float).reshape(SIZE, OVER, SIZE, OVER).sum((1, 3)); low = (hi * hit[..., None]).reshape(SIZE, OVER, SIZE, OVER, 10).sum((1, 3)) / np.maximum(wgt, 1)[..., None]; full = wgt > 0; used = full.mean()
    for _ in range(20): # bleed outwards, so smaller mips never pick up the background
        pad, cnt = np.zeros_like(low), np.zeros(full.shape)
        for dy, dx in ((0, 1), (0, -1), (1, 0), (-1, 0), (1, 1), (-1, -1), (1, -1), (-1, 1)): f = np.roll(full, (dy, dx), (0, 1)); pad += np.roll(low, (dy, dx), (0, 1)) * f[..., None]; cnt += f
        go = ~full & (cnt > 0); low[go] = pad[go] / cnt[go][:, None]; full |= go
    low[~full] = low[full].mean(0) * (1, 1, 1, 0, 1, 1, 1, 0, 0, 0)
    def save(kind, rgba):
        im = bpy.data.images.new(kind, SIZE, SIZE, alpha=True); im.alpha_mode = 'CHANNEL_PACKED'; im.colorspace_settings.name = 'sRGB' if kind == 'Color' else 'Non-Color'; im.pixels.foreach_set(rgba.astype('f4').ravel()); im.filepath_raw = os.path.join(OUT, 'tex', f'T_ArcSpear_{look}_{kind}.png'); im.file_format = 'PNG'; im.save(); return im
    one = np.ones((SIZE, SIZE, 1)); xy = low[..., 7:9]; z = np.sqrt(np.clip(1 - (xy ** 2).sum(-1, keepdims=True), .01, 1))
    pics = dict(Color=save('Color', np.concatenate([srgb(low[..., :3]), low[..., 3:4]], -1)), Surface=save('Surface', np.concatenate([low[..., 4:7], 1 - low[..., 9:]], -1)), Normal=save('Normal', np.concatenate([xy[..., :1] * .5 + .5, .5 - xy[..., 1:] * .5, z * .5 + .5, one], -1)))
    return pics, used

def write(look, level, o):
    P, T, N, uv, _ = arrays(o); flat = np.concatenate([P[T].reshape(-1, 3), N.reshape(-1, 3), uv['new'].reshape(-1, 2) * (1, -1) + (0, 1)], 1).astype('<f4'); key, back = np.unique(np.round(flat, 4), axis=0, return_inverse=True); I = back.reshape(-1, 3)[:, ::-1]
    I = I[(I[:, 0] != I[:, 1]) & (I[:, 1] != I[:, 2]) & (I[:, 0] != I[:, 2])]; V = key[I, :3].astype(float); I = I[np.linalg.norm(np.cross(V[:, 1] - V[:, 0], V[:, 2] - V[:, 0]), axis=1) > 1e-5]; V = key[I]; face = np.cross(V[:, 1, :3] - V[:, 0, :3], V[:, 2, :3] - V[:, 0, :3]); right = ((face * V[:, :, 3:6].sum(1)).sum(1) < 0).mean()
    data = struct.pack('<4sII', b'SPR1', len(key), len(I)) + key.astype('<f4').tobytes() + I.astype('<u4').tobytes(); open(os.path.join(OUT, 'mesh', f'{look}.lod{level}.imp'), 'wb').write(data)
    return dict(triangles=len(I), vertices=len(key), min=[round(float(x), 3) for x in key[:, :3].min(0)], max=[round(float(x), 3) for x in key[:, :3].max(0)], facing=round(float(right), 4), sha256=hashlib.sha256(data).hexdigest())

def make(look):
    base = 'Epic' if look == 'Epic' else 'Common'; P, T, UV, lab, tex = load(base.lower())
    for o in list(bpy.data.objects): bpy.data.objects.remove(o)
    names = sorted({v[0] for v in PARTS[base].values()}) + list(SWATCH); obs, far = [], {}
    for part, (name, across, near, mid, away) in PARTS[base].items():
        t = lab[T[:, 0]] == part; ids = np.flatnonzero(lab == part); back = np.zeros(len(P), int); back[ids] = np.arange(len(ids)); o = obj(f'p{part}', fit(base, P, lab, part, name, across), back[T[t]], UV[t], np.full(t.sum(), names.index(name)), names); thin(o, near); far[o.name] = (mid / near, away / near)
        if name in ('wood', 'shaft'): # shorter lengths of shaft fit the sheet at the same scale as the blade
            bm = bmesh.new(); bm.from_mesh(o.data)
            for x in (-46, 30, 62): cut = bmesh.ops.bisect_plane(bm, geom=bm.verts[:] + bm.edges[:] + bm.faces[:], plane_co=(x, 0, 0), plane_no=(1, 0, 0))['geom_cut']; [setattr(e, 'seam', True) for e in cut if isinstance(e, bmesh.types.BMEdge)]
            bmesh.ops.triangulate(bm, faces=bm.faces); bm.to_mesh(o.data); bm.free()
        obs.append(o)
    # Own sheet: every Tripo surface at one scale, above the strip.
    for o in obs: o.data.uv_layers.new(name='new'); o.data.uv_layers.active = o.data.uv_layers['new']
    select(obs); bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.select_all(action='SELECT'); bpy.ops.uv.smart_project(angle_limit=math.radians(62), island_margin=.004, area_weight=0., correct_aspect=True, scale_to_bounds=False); bpy.ops.uv.select_all(action='SELECT'); bpy.ops.uv.average_islands_scale(); bpy.ops.uv.pack_islands(rotate=True, margin=.004); bpy.ops.object.mode_set(mode='OBJECT')
    ext = [np.empty(len(o.data.loops) * 2, 'f4') for o in obs]; [o.data.uv_layers['new'].data.foreach_get('uv', a) for o, a in zip(obs, ext)]; span = max(a.max() for a in ext); room = 1 - STRIP - .01
    for o, a in zip(obs, ext): a = a.reshape(-1, 2) / max(span, 1e-6) * room; a[:, 1] += STRIP + .008; o.data.uv_layers['new'].data.foreach_set('uv', a.reshape(-1).astype('f4'))
    area = sum(p.area for o in obs for p in o.data.polygons); e = Extra(); rng = random.Random(7)
    def own(name, build): # a piece built anew for each level
        for k, strands in enumerate((12, 6, 1)): build(strands); add(name + 'abc'[k], int(k == 1), int(k == 2)); only[name + 'abc'[k]] = k
    only = {}
    def add(name, mid, away):
        o = obj(name, np.array(e.P), np.array(e.T), np.array(e.UV), np.array([names.index(n) for n in e.N]), names); n = o.data.uv_layers.new(name='new'); n.data.foreach_set('uv', np.array(e.UV, 'f4').ravel()); obs.append(o); far[name] = (mid, away); e.__init__()
    if look == 'Rare':
        wrapping(e, 39, 58, 1.72, 11); band(e, 37.2, 39.2, 2.02); band(e, 57.8, 59.8, 2.02); add('foregrip', .3, .12); band(e, 89.6, 91.2, 2.25); add('ring', .4, .2)
        wrapping(e, 68, 88, 1.8, 11); band(e, 66.2, 68.2, 2.1); add('neck', .3, .12); wrapping(e, -62, -44, 1.85, 10); band(e, -44.2, -42.2, 2.2); band(e, -64, -61.8, 2.2); add('heel', .3, .12)
        for i, (at_, a, long) in enumerate(((90, 1.1, 14), (90, -2.0, 12), (-42.5, 1.6, 15))): own(f'tassel{i}', lambda n: tassel(e, at_, a, long, rng, n, 1.15))
    if look == 'Epic':
        lamp(e, -50, -43, 2.25); add('heel', .6, .5); lamp(e, 60, 65, 2.5); add('neck', .6, .5)
        for i, (at_, a, long) in enumerate(((86.4, -.15, 16), (86.4, 1.57, 18), (86.4, 3.3, 15), (-40.6, 1.2, 17), (-40.6, 4.3, 15))): own(f'tassel{i}', lambda n: tassel(e, at_, a, long, rng, n, 1.25))
    levels = []
    for level in range(3):
        copies = []
        for o in obs:
            share = 1 if level == 0 else far[o.name][level - 1]
            if o.name in only: share = int(only[o.name] == level)
            if share <= 0: continue
            c = o.copy(); c.data = o.data.copy(); bpy.context.scene.collection.objects.link(c); copies.append(thin(c, share))
        levels.append(join(copies, f'{look}_lod{level}'))
    for o in obs: bpy.data.objects.remove(o)
    print('SPEARLOOKS', look, f'shapes {time.time() - T0:.0f} s', flush=True); pics, used = bake(look, levels[0], tex); facts = [write(look, i, o) for i, o in enumerate(levels)]; a = arrays(levels[0]); q = a[3]['new'][~np.isin(a[4], list(SWATCH))]; dense = math.sqrt(np.abs(np.cross(np.c_[q[:, 1] - q[:, 0], np.zeros(len(q))], np.c_[q[:, 2] - q[:, 0], np.zeros(len(q))])[:, 2]).sum() / 2 / area) * SIZE
    mat = bpy.data.materials.new('preview'); mat.use_nodes = True; nt = mat.node_tree; b = nt.nodes['Principled BSDF']; tx = {}
    for k, im in pics.items(): n = nt.nodes.new('ShaderNodeTexImage'); n.image = im; tx[k] = n; im.pack()
    link = nt.links.new; link(tx['Color'].outputs[0], b.inputs['Base Color']); sp = nt.nodes.new('ShaderNodeSeparateColor'); link(tx['Surface'].outputs[0], sp.inputs[0]); link(sp.outputs[1], b.inputs['Roughness']); link(sp.outputs[2], b.inputs['Metallic']); link(tx['Color'].outputs[0], b.inputs['Emission Color']); mul = nt.nodes.new('ShaderNodeMath'); mul.operation = 'MULTIPLY'; mul.inputs[1].default_value = 4; link(tx['Color'].outputs[1], mul.inputs[0]); link(mul.outputs[0], b.inputs['Emission Strength'])
    sep = nt.nodes.new('ShaderNodeSeparateColor'); inv = nt.nodes.new('ShaderNodeInvert'); com = nt.nodes.new('ShaderNodeCombineColor'); nm = nt.nodes.new('ShaderNodeNormalMap'); nm.uv_map = 'new'; link(tx['Normal'].outputs[0], sep.inputs[0]); link(sep.outputs[0], com.inputs[0]); link(sep.outputs[1], inv.inputs[1]); link(inv.outputs[0], com.inputs[1]); link(sep.outputs[2], com.inputs[2]); link(com.outputs[0], nm.inputs[1]); link(nm.outputs[0], b.inputs['Normal'])
    for o in levels:
        o.data.uv_layers['new'].active_render = True
        for i in range(len(o.data.materials)): o.data.materials[i] = mat
    bpy.ops.wm.save_as_mainfile(filepath=os.path.join(OUT, 'work', f'{look}.blend'))
    print('SPEARLOOKS', look, [f['triangles'] for f in facts], 'facing', [f['facing'] for f in facts], 'box', facts[0]['min'], facts[0]['max'], f'sheet used {used:.0%}, {dense:.1f} texels to a cm'); return dict(levels=facts, texelsPerCm=round(dense, 1))

for look in [a for a in sys.argv[sys.argv.index('--') + 1:]] if '--' in sys.argv else ('Common', 'Rare', 'Epic'):
    json.dump(dict(units='cm, Unreal axes', stride=8, sheet=SIZE, **make(look)), open(os.path.join(OUT, 'mesh', look + '.json'), 'w'), indent=1); print('SPEARLOOKS BUILT', look, f'{time.time() - T0:.0f} s')
