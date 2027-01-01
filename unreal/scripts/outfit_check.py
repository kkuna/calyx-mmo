"""Checks the Seeker's drape without Unreal: distances in play-like poses, and a small preview rendered by Cycles on the processor.

blender -b --factory-startup --python scripts/outfit_check.py -- [measure] [look <name>]
"""
import sys; from pathlib import Path; sys.path.insert(0, str(Path(__file__).parent))
from outfit_build import *
X, Y_, Z_ = (1, 0, 0), (0, 1, 0), (0, 0, 1)
POSES = dict(bind=[], relaxed=RELAXED,
    bow=[('spine_03', Z_, 25), ('upperarm_l', Y_, -38), ('upperarm_l', Z_, -62), ('upperarm_r', Y_, 30), ('upperarm_r', Z_, 50), ('lowerarm_r', Z_, 80)],
    run=[('pelvis', X, 9), *RELAXED, ('thigh_l', X, -55), ('calf_l', X, 75), ('thigh_r', X, 26), ('calf_r', X, 40), ('upperarm_l', X, 38), ('lowerarm_l', X, -70), ('upperarm_r', X, -38), ('lowerarm_r', X, -70)],
    swing=[('pelvis', X, 9), *RELAXED, ('thigh_r', X, -55), ('calf_r', X, 75), ('thigh_l', X, 26), ('calf_l', X, 40), ('upperarm_l', X, -38), ('lowerarm_l', X, -70), ('upperarm_r', X, 38), ('lowerarm_r', X, -70)])
TRAIL = dict(run=(0, 17, 4), swing=(0, 17, 4))  # the component's Swing at a run, in centimetres
def worn(d, M, name):
    """The drape as drawn: skinned, then trailed by the material."""
    loose = np.zeros(len(d['V'])); loose[np.concatenate([np.array(f) for f in d['F']])] = np.array([k[0] for f in d['K'] for k in f]); return skin(d['V'], d['W'], M) + loose[:, None] * np.array(TRAIL.get(name, (0, 0, 0)), float)
def gear(M, held=None):
    """Quiver, bow and spear from bake.py as simple tubes, where CalyxCharacter.cpp hangs them on the back."""
    V, F = [], []
    def tube(path, r, fx, fy, place, sides=12):
        b = sum(len(v) for v in V); P = np.array(path, float); r = np.broadcast_to(r, len(P)); a = np.arange(sides) * 2 * np.pi / sides; axis = np.abs(P[-1] - P[0]).argmax(); o = [k for k in range(3) if k != axis]; Q = np.repeat(P, sides, 0); Q[:, o[0]] += (np.cos(a)[None] * r[:, None] * fx).ravel(); Q[:, o[1]] += (np.sin(a)[None] * r[:, None] * fy).ravel(); V.append(Q @ place[:3, :3].T + place[:3, 3]); F.extend([(b + i * sides + k, b + i * sides + (k + 1) % sides, b + (i + 1) * sides + (k + 1) % sides, b + (i + 1) * sides + k) for i in range(len(P) - 1) for k in range(sides)])
    def spot(at_, X, Z, bone):
        X, Z = np.array(X, float), np.array(Z, float); X /= np.linalg.norm(X); Z = Z - X * (Z @ X); Z /= np.linalg.norm(Z); T = np.eye(4); T[:3, 0], T[:3, 1], T[:3, 2], T[:3, 3] = X, np.cross(Z, X), Z, at_; T[1] *= -1; return M[J[bone]] @ T
    q = spot((-7, -15, 112), (0, -1, 0), (-.45, 0, .9), 'spine_03'); tube([(0, 0, z) for z in (-24, -23, 0, 20, 22)], [3.5, 4.8, 5.6, 6.2, 6.], 1, .8, q); [tube([(x, y, 10), (x * 1.15, y * 1.15, 36)], .5, 1, 1, q, 6) for x, y in ((2.9, 0), (1.4, 2.9), (-1.4, 2.9), (-2.9, 0), (-1.4, -2.9), (1.4, -2.9))]
    limb = lambda z: (lambda t: (-1.5 + 5.5 * np.sin(t * np.pi * .8) - 21 * t ** 3 + 46.8 * max(0, t - .88), 0, z))(abs(z) / 70)
    if held != 'bow': tube([limb(z) for z in np.linspace(-70, 70, 41)], [2.1 - 1.35 * abs(z) / 70 for z in np.linspace(-70, 70, 41)], .62, 1, spot((-2, -22, 122), (0, -1, 0), (.5, 0, .86), 'spine_05'), 10)
    else: tube([(x, 0, 0) for x in np.linspace(-78, 150, 40)], 1.5, 1, 1, spot((16, -19, 92), (-.42, 0, .9), (0, -1, 0), 'spine_05'), 10)
    return np.vstack(V), F
def depth(tree, P, N=None):
    """Signed distance to a closed body, negative inside."""
    out = np.empty(len(P))
    for i, p in enumerate(P): q, n, _, d = tree.find_nearest(Vector(p)); out[i] = d if (Vector(p) - q).dot(n) >= 0 else -d
    return out
def measure(d):
    P, F, W = d['body']; bad = 0
    for name, turns in POSES.items():
        M = pose(turns); tree = tree_of(skin(P, W, M), F); V = worn(d, M, name); said = []
        for part, (a, b) in d['parts'].items(): x = depth(tree, V[a:b]); said.append(f'{part} {100 * (x < -.3).mean():.1f}% under by up to {max(0, -x.min()):.1f}')
        for held in ('spear', 'bow'):
            gv, gf = gear(M, held); g = BVHTree.FromPolygons(gv.tolist(), gf); a, b = d['parts']['cape']; near = min(g.find_nearest(Vector(p))[3] for p in V[a:b]); back = [h for p in V[a:b] if (h := g.ray_cast(Vector(p) + Vector((0, 80, 0)), Vector((0, -1, 0)), 80)[0])]; said.append(f"with the {held} in hand the cape comes within {near:.1f} cm of the slung gear")
        print(f'{name:8}', '; '.join(said))

LINEAR = lambda h: [(c / 12.92 if c < .04045 else ((c + .055) / 1.055) ** 2.4) for c in (((h >> s) & 255) / 255 for s in (16, 8, 0))] + [1]
def kits():
    """Reads the dye table out of the component, so the preview shows what the game will."""
    import re; t = (ROOT / 'Calyx/Source/Calyx/SeekerAppearanceComponent.cpp').read_text(); rows = re.findall(r'\{\s*TEXT\("([^"]+)"\),\s*0x(\w+),\s*0x(\w+),\s*0x(\w+),\s*0x(\w+),\s*0x(\w+),\s*(\d)\s*\}', t); return [(r[0], *[int(x, 16) for x in r[1:6]], int(r[6])) for r in rows]
def image(path, data=True): i = bpy.data.images.load(str(path)); i.colorspace_settings.name = 'Non-Color' if data else 'sRGB'; i.alpha_mode = 'CHANNEL_PACKED'; return i
def shade(name, build):
    m = bpy.data.materials.new(name); m.use_nodes = True; t = m.node_tree; b = next(n for n in t.nodes if n.type == 'BSDF_PRINCIPLED'); build(t, b); return m
def tex(t, path, data=True): n = t.nodes.new('ShaderNodeTexImage'); n.image = image(path, data); return n
def split(t, s): n = t.nodes.new('ShaderNodeSeparateColor'); t.links.new(s, n.inputs[0]); return n.outputs
def bump(t, b, path, flip): n = tex(t, path); c = split(t, n.outputs[0]); inv = t.nodes.new('ShaderNodeMath'); inv.operation = 'SUBTRACT'; inv.inputs[0].default_value = 1; t.links.new(c[1], inv.inputs[1]); j = t.nodes.new('ShaderNodeCombineColor'); t.links.new(c[0], j.inputs[0]); t.links.new(inv.outputs[0], j.inputs[1]); t.links.new(c[2], j.inputs[2]); k = t.nodes.new('ShaderNodeNormalMap'); t.links.new(j.outputs[0], k.inputs['Color']); t.links.new(k.outputs[0], b.inputs['Normal'])
def cloth_material(kit):
    def build(t, b):
        p, q = tex(t, OUT / 'T_Drape_Pattern.png'), tex(t, OUT / 'T_Drape_Cloth.png'); P, Q = split(t, p.outputs[0]), split(t, q.outputs[0])
        def lerp(a, c, f):
            n = t.nodes.new('ShaderNodeMix'); n.data_type = 'RGBA'; t.links.new(f, n.inputs[0]); [t.links.new(v, n.inputs[i]) if not isinstance(v, list) else setattr(n.inputs[i], 'default_value', v) for i, v in ((6, a), (7, c))]; return n.outputs[2]
        wool, second, shade_, trim, pale = [LINEAR(h) for h in kit[1:6]]; c = wool
        if kit[6]: c = lerp(c, second, Q[kit[6] - 1])
        c = lerp(lerp(lerp(c, shade_, P[2]), trim, P[0]), pale, P[1]); x = t.nodes.new('ShaderNodeVectorMath'); x.operation = 'SCALE'; t.links.new(c, x.inputs[0]); two = t.nodes.new('ShaderNodeMath'); two.operation = 'MULTIPLY'; two.inputs[1].default_value = 2; t.links.new(p.outputs[1], two.inputs[0]); t.links.new(two.outputs[0], x.inputs['Scale']); t.links.new(x.outputs[0], b.inputs['Base Color']); t.links.new(Q[2], b.inputs['Roughness']); bump(t, b, OUT / 'T_Drape_Normal.png', True)
    return shade('cloth', build)
def trim_material():
    def build(t, b): c, o = tex(t, OUT / 'T_DrapeTrim_Color.png', False), tex(t, OUT / 'T_DrapeTrim_GRM.png'); O = split(t, o.outputs[0]); t.links.new(c.outputs[0], b.inputs['Base Color']); t.links.new(O[1], b.inputs['Roughness']); t.links.new(O[2], b.inputs['Metallic']); t.links.new(c.outputs[0], b.inputs['Emission Color']); e = t.nodes.new('ShaderNodeMath'); e.operation = 'MULTIPLY'; e.inputs[1].default_value = 3; t.links.new(O[0], e.inputs[0]); t.links.new(e.outputs[0], b.inputs['Emission Strength'])
    return shade('trim', build)
def body_material(skin_=False):
    A = ROOT / 'assets/seeker/import'
    def build(t, b): c, o = tex(t, A / 'T_Seeker_BaseColor.png', False), tex(t, A / 'T_Seeker_ORM.png'); O = split(t, o.outputs[0]); t.links.new(c.outputs[0], b.inputs['Base Color']); t.links.new(O[1], b.inputs['Roughness']); t.links.new(O[2], b.inputs['Metallic'])
    return shade('body', build)
def add(name, V, F, mats, uv=None, which=None, smooth_=True):
    me = bpy.data.meshes.new(name); me.from_pydata(np.asarray(V).tolist(), [], [tuple(int(i) for i in f) for f in F]); [me.materials.append(m) for m in mats]
    if uv is not None: me.uv_layers.new(name='UV').data.foreach_set('uv', np.asarray(uv, np.float32).ravel())
    if which is not None: me.polygons.foreach_set('material_index', np.asarray(which, np.int32))
    me.polygons.foreach_set('use_smooth', [smooth_] * len(me.polygons)); o = bpy.data.objects.new(name, me); bpy.context.scene.collection.objects.link(o)
    if smooth_ == 'angle' or name.startswith('drape'): bpy.ops.object.select_all(action='DESELECT'); o.select_set(True); bpy.context.view_layer.objects.active = o; bpy.ops.object.shade_smooth_by_angle(angle=np.radians(50))
    return o
def look(d, name, shots, size=(440, 620), samples=12):
    """shots: pose, kit index, held weapon, centre, distance, azimuth (0 from ahead, 180 from behind), height angle, armour worn."""
    reset(); s = bpy.context.scene; s.render.engine = 'CYCLES'; s.cycles.device = 'CPU'; s.cycles.samples = samples; s.cycles.use_denoising = False; s.cycles.max_bounces = 3; s.render.threads_mode = 'FIXED'; s.render.threads = 4; s.render.resolution_x, s.render.resolution_y = size; s.view_settings.view_transform = 'AgX'; w = bpy.data.worlds.new('W'); s.world = w; w.use_nodes = True; w.node_tree.nodes['Background'].inputs[0].default_value = (.55, .63, .72, 1); w.node_tree.nodes['Background'].inputs[1].default_value = .9
    sun = bpy.data.lights.new('S', 'SUN'); sun.energy = 3.6; sun.color = (1, .9, .75); sun.angle = .05; so = bpy.data.objects.new('S', sun); s.collection.objects.link(so); cam = bpy.data.cameras.new('C'); co = bpy.data.objects.new('C', cam); s.collection.objects.link(co); s.camera = co; cam.lens = 50; cam.clip_end = 4000
    P, F, W, UV, S = load_body(); table = kits(); bm, tm = body_material(), trim_material(); grey = shade('gear', lambda t, b: setattr(b.inputs['Base Color'], 'default_value', (.16, .09, .05, 1))); cm = {}; rows = []; uv = np.array([c for f in d['U'] for c in f])
    for pose_, kit, held, c, dist, az, el, armour in shots:
        M = pose(POSES[pose_]); made = [add('body', skin(P, W, M), F, [bm, bm], UV.reshape(-1, 2), S)]; cm.setdefault(kit, None); cm[kit] = cm[kit] or cloth_material(table[kit]); made.append(add('drape', worn(d, M, pose_), d['F'], [cm[kit], tm], uv, d['M'])); gv, gf = gear(M, held); made.append(add('gear', gv, gf, [grey]))
        if armour: V, Wm, Fm, Um = mantle(); mm = cm.setdefault('armour', None) or shade('armour', lambda t, b: t.links.new(tex(t, ROOT / 'assets/seeker/import/T_Mantle_BaseColor.png', False).outputs[0], b.inputs['Base Color'])); cm['armour'] = mm; made.append(add('mantle', skin(V, Wm, M), Fm, [mm], Um))
        c = Vector(c); a, e = np.radians(az), np.radians(el); co.location = c + Vector((np.sin(a) * np.cos(e), -np.cos(a) * np.cos(e), np.sin(e))) * dist; co.rotation_euler = (c - co.location).to_track_quat('-Z', 'Y').to_euler(); so.rotation_euler = (np.radians(48), 0, a + np.radians(-38)); s.render.filepath = str(QA / f'_{name}.png'); bpy.ops.render.render(write_still=True); i = bpy.data.images.load(s.render.filepath); i.colorspace_settings.name = 'Non-Color'; rows.append(np.array(i.pixels[:], np.float32).reshape(size[1], size[0], 4)); bpy.data.images.remove(i); [bpy.data.objects.remove(o) for o in made]
    (QA / f'_{name}.png').unlink(); k = 4; rows += [np.zeros_like(rows[0])] * (-len(rows) % k); S = np.vstack([np.hstack(rows[r:r + k]) for r in range(0, len(rows), k)][::-1]); i = bpy.data.images.new('s', S.shape[1], S.shape[0]); i.colorspace_settings.name = 'Non-Color'; i.pixels = S.ravel(); i.filepath_raw = str(QA / f'{name}.png'); i.file_format = 'PNG'; i.save()
_mantle = None
def mantle():
    global _mantle
    if _mantle is None:
        with bpy.data.libraries.load(str(TRIAL / 'mantle.blend')) as (src, dst): dst.objects = ['SKM_SeekerMantle']
        o = dst.objects[0]; me = o.data; W = np.zeros((len(me.vertices), len(NAMES))); g = {x.index: J[x.name] for x in o.vertex_groups}
        for v in me.vertices:
            for x in v.groups: W[v.index, g[x.group]] = x.weight
        uv = np.empty(len(me.loops) * 2, np.float32); me.uv_layers[0].data.foreach_get('uv', uv); _mantle = points(me).astype(float), W / W.sum(1, keepdims=True), np.array([p.vertices[:] for p in me.polygons]), uv
    return _mantle
def poke(d):
    """How much of the cape shows through the jaw-spring armour when that is worn."""
    V, W, F, _ = mantle(); a, b = d['parts']['cape']
    for name in ('bind', 'relaxed', 'bow'):
        M = pose(POSES[name]); t = BVHTree.FromPolygons(skin(V, W, M).tolist(), F.tolist()); P = skin(d['V'], d['W'], M)[a:b]; c = np.array((M[J['upperarm_l']] @ np.append(at('upperarm_l'), 1))[:3]); out = under = 0
        for p in P:  # looking out from the shoulder joint: armour beyond the cloth hides it, armour before it is pierced
            v = Vector(p - c); r = v.length; h = t.ray_cast(Vector(c), v.normalized(), 60);
            if h[0]: under += h[3] >= r - .1; out += h[3] < r - .1
        print(f'{name:8} armour over the cape on {100 * under / len(P):.0f}% of it, cape outside the armour on {100 * out / len(P):.0f}%')
def packed(d):
    """Decodes the four-channel sheet byte by byte, since a premultiplied alpha would quietly spoil the masks in Unreal."""
    import zlib, struct; raw = (OUT / 'T_Drape_Pattern.png').read_bytes(); i, z = 8, b''
    while i < len(raw):
        n, k = struct.unpack('>I4s', raw[i:i + 8]); z += raw[i + 8:i + 8 + n] if k == b'IDAT' else b''; head = raw[i + 8:i + 8 + n] if k == b'IHDR' else head if i > 8 else None; i += 12 + n
    w, h, depth_, kind = struct.unpack('>IIBB', head[:10]); z = np.frombuffer(zlib.decompress(z), np.uint8).reshape(h, 1 + w * 4); print('pattern sheet', w, h, 'bits', depth_, 'kind', kind); out = np.zeros((h, w * 4), np.int32); last = np.zeros(w * 4, np.int32)
    for y in range(h):
        f, r = z[y, 0], z[y, 1:].astype(np.int32).reshape(w, 4)
        if f == 1: r = np.cumsum(r, 0) & 255
        elif f == 2: r = (r + last.reshape(w, 4)) & 255
        elif f > 2:
            up = last.reshape(w, 4).tolist(); src = r.tolist(); row = []; a = [0] * 4; c = [0] * 4
            for x in range(w):
                b = up[x]; v = []
                for q in range(4):
                    if f == 3: g = (a[q] + b[q]) >> 1
                    else: e = a[q] + b[q] - c[q]; pa, pb, pc = abs(e - a[q]), abs(e - b[q]), abs(e - c[q]); g = a[q] if pa <= pb and pa <= pc else b[q] if pb <= pc else c[q]
                    v.append((src[x][q] + g) & 255)
                row.append(v); a, c = v, b
            r = np.array(row)
        last = r.reshape(-1); out[y] = last
    want = cloth.sheets(d['charts'])[0]; off = np.abs(out.reshape(h, w, 4) / 255 - np.clip(want, 0, 1)).max(); print('ok   ' if off < .006 else 'FAIL ', f'masks on disk match the painted ones within {off:.4f}')
if __name__ == '__main__':
    a = args() or ['measure']; d = gather(); QA.mkdir(parents=True, exist_ok=True)
    if 'measure' in a: measure(d); poke(d); packed(d)
    if 'look' in a: n = a[a.index('look') + 1]; look(d, n, dict(first=[('relaxed', 0, 'spear', (4, 0, 92), 400, 180, 8, False), ('relaxed', 0, 'bow', (4, 0, 92), 400, 215, 8, False), ('relaxed', 1, 'spear', (4, 0, 92), 400, 150, 8, False), ('bow', 1, 'bow', (4, 0, 92), 400, 200, 8, False), ('relaxed', 2, 'spear', (14, 0, 128), 190, 190, 12, False), ('relaxed', 3, 'spear', (8, 0, 128), 190, 20, 8, False), ('run', 4, 'spear', (4, 0, 92), 400, 165, 8, False), ('relaxed', 0, 'spear', (8, 0, 128), 210, 190, 14, True)],
        dyes=[('relaxed', k, 'spear', (6, 0, 95), 400, 196, 8, False) for k in range(8)], armour=[('relaxed', 0, 'spear', (16, 0, 136), 130, 200, 12, True), ('relaxed', 0, 'spear', (14, 0, 138), 130, 25, 10, True), ('bow', 1, 'bow', (16, 0, 136), 170, 160, 12, True), ('bow', 1, 'bow', (16, 0, 130), 200, 40, 8, False), ('run', 0, 'spear', (0, 0, 92), 300, 180, 5, False), ('run', 0, 'spear', (0, 0, 92), 300, 250, 5, False), ('swing', 1, 'spear', (0, 0, 92), 300, 180, 5, False), ('swing', 1, 'spear', (0, 0, 92), 300, 120, 5, False)], close=[('relaxed', 0, 'bow', (14, 6, 128), 130, 205, 8, False), ('relaxed', 1, 'bow', (-7, 15, 112), 130, 180, 5, False), ('relaxed', 0, 'bow', (0, 10, 75), 170, 185, 5, False), ('relaxed', 2, 'bow', (10, -8, 138), 110, 15, 8, False)])[n], *(((560, 560), 24) if n == 'close' else ()))
