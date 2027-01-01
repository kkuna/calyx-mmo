"""Checks the other Seekers without Unreal: files, seams and clearances, and portraits rendered by Cycles on the processor with the colours the game will use.

blender -b --factory-startup --python scripts/kin_check.py -- [files] [measure] [look <name>]
The people come from the tables in SeekerKin.cpp. paint() and lock() are the recipe of kin_import.py's materials, line for line.
"""
import re, sys; from pathlib import Path; sys.path.insert(0, str(Path(__file__).parent))
import kin_build as kb
import fitting_build as fb
import fitting_check as fc
from fitting_check import *
from seeker_body import sheet, write
POSES = fc.POSES
def tables():
    """Everybody, read out of the component, as plain numbers in linear light."""
    t = (ROOT / 'Calyx/Source/Calyx/SeekerKin.cpp').read_text(); enum = lambda n: [x.strip() for x in re.search(rf'enum E{n} : uint8 {{([^}}]*)}}', t)[1].split(',')]; lin = lambda h: np.array(LINEAR(int(h, 16))[:3]); row = lambda n: re.findall(r'0x(\w+)', re.search(rf'{n}\[\] =\s*{{(.*?)}};', t, re.S)[1])
    tones = row('Tones'); hair, pig = row('HairColours'), row('Pigments'); iris = [[float(v) for v in re.findall(r'([\d.]+)f', l)] for l in re.findall(r'\{ (FLinearColor.*?) \},', re.search(r'Irises\[\] =(.*?)};', t, re.S)[1])]; lum = lambda c: float(c @ np.array((.3, .6, .1))); out = []
    for r in re.findall(r'\{ (\w+), *(\d), (\w+), *(\w+), *(\w+), *([\d.]+)f, ([\d.]+)f, ([\d.]+)f, (\w+), *(\w+) *\}', t):
        k = int(r[1]); skin, lock_ = lin(tones[2 * k]), lin(hair[enum('Hair').index(r[2])]); brow = lock_ * (.62, .52, .46); brow = brow * min(1, .3 * lum(skin) / max(lum(brow), 1e-4)); i = iris[enum('Iris').index(r[4])]; mark = enum('Mark').index(r[8]); p = lin(pig[enum('Pigment').index(r[9])])
        out.append(dict(seat=len(out) + 1, face=r[0], style=r[3], skin=skin, lip=lin(tones[2 * k + 1]), hair=lock_, brow=brow, inner=np.array(i[:3]), outer=np.array(i[3:]), freckles=float(r[5]), beard=float(r[6]), cut=float(r[7]), mark=np.eye(5)[mark][1:], paint=skin * 1.3 + (.03, .02, .02) if r[8] == 'Scar' else p, tie=p, words=' '.join((r[0], r[2], r[3]))))
    if len(out) != 19: raise SystemExit(f'read {len(out)} people out of SeekerKin.cpp instead of 19')
    return out
lum = lambda c: float(np.asarray(c) @ np.array((.3, .6, .1)))
def lerp(a, b, t): return a + (b - a) * t
TONE = json.loads((kb.SOURCE / 'tone.json').read_text())
def sheets(step=1):
    C = (np.load(kb.SOURCE / 'texels.npz')['C'][::step, ::step] / 65535.) ** 2; return C, *[sheet(kb.OUT / f'T_Kin_{n}.png')[::step, ::step] for n in ('Features', 'Growth', 'Paint')]
def paint(s, p):
    """M_KinHead: colour and roughness of head and scalp."""
    C, F, G, P = s; s1 = lambda a: a[..., None]; L = s1(C @ np.array((.3, .6, .1))); hair, brow, lips, code = [s1(F[..., i]) for i in range(4)]; freckle, cut, beard, flat = [s1(G[..., i]) for i in range(4)]; S0 = np.array(TONE['skin'])
    contrast = np.clip(1.12 - .5 * p['skin'][0], .78, 1.05); ratio = np.clip(C / S0, .1, 1.7) ** contrast; skin = p['skin'] * lerp(ratio, 1, np.clip(np.maximum(flat, np.maximum(hair, brow)), 0, 1))
    skin = lerp(skin, p['lip'] * np.clip(L / TONE['lip'], .6, 2) ** .45, lips * .85); skin = skin * (1 - np.array((.34, .56, .64)) * freckle * p['freckles'])
    skin = lerp(skin, p['hair'] * .8 + p['skin'] * .12, beard * p['beard'] * .62); m = s1(P @ p['mark']); skin = lerp(skin, p['paint'] * np.clip(.4 + .6 * L / (S0 @ np.array((.3, .6, .1))), .5, 1.3), m * .88)
    lock_ = p['hair'] * .82 * np.minimum(np.clip(L / TONE['hair'], .35, 2.2) ** (1 - .65 * min(1, 5 * lum(p['hair']))), 1.35); lock_ = lerp(lock_, lerp(p['hair'] * .8, p['skin'] * .8, .35), np.clip(cut * p['cut'] + p['cut'] - 1, 0, 1)); c = lerp(skin, lock_, hair); c = lerp(c, p['brow'] * np.clip(.6 + .4 * L / (S0 @ np.array((.3, .6, .1))) * 2, .6, 1.3), brow * .92)
    eye = np.clip(code / .3, 0, 1); k = np.clip((code - .5) / .5, 0, 1); ring = np.clip((code - .42) / .08, 0, 1); iris = lerp(p['outer'], p['inner'], np.clip(k / .6, 0, 1)) * (.25 + .75 * np.clip(k / .22, 0, 1)); iris = iris * (1 - np.clip((k - .60) / .08, 0, 1) * .97); white = np.clip(C, .0, .55); c = lerp(c, lerp(white, iris, ring), eye)
    return np.clip(c, 0, 1), np.clip(eye[..., 0], 0, 1), hair[..., 0]
def encode(c): return np.where(c < .0031308, c * 12.92, 1.055 * np.maximum(c, 1e-9) ** (1 / 2.4) - .055)
def picture(name, a, data=False):
    i = bpy.data.images.new(name, a.shape[1], a.shape[0], alpha=True, float_buffer=False); i.colorspace_settings.name = 'Non-Color' if data else 'sRGB'; i.pixels.foreach_set(np.dstack([a, np.ones(a.shape[:2])]).astype(np.float32).ravel()); i.update(); return i
def wire(t):
    """Small helpers for Cycles nodes."""
    def num(op, *a):
        x = t.nodes.new('ShaderNodeMath'); x.operation = op
        for i, v in enumerate(a): (t.links.new(v, x.inputs[i]) if not isinstance(v, (int, float)) else setattr(x.inputs[i], 'default_value', v))
        return x.outputs[0]
    def uv(n): x = t.nodes.new('ShaderNodeUVMap'); x.uv_map = n; return x.outputs[0]
    def mix(a, c, f):
        n = t.nodes.new('ShaderNodeMix'); n.data_type = 'RGBA'; t.links.new(f, n.inputs[0])
        for i, v in ((6, a), (7, c)): t.links.new(v, n.inputs[i]) if not isinstance(v, tuple) else setattr(n.inputs[i], 'default_value', (*v, 1))
        return n.outputs[2]
    def times(a, f):
        n = t.nodes.new('ShaderNodeVectorMath'); n.operation = 'SCALE'; (t.links.new(a, n.inputs[0]) if not isinstance(a, tuple) else setattr(n.inputs[0], 'default_value', a)); t.links.new(f, n.inputs['Scale']); return n.outputs[0]
    return num, uv, mix, times
def head_material(p, s):
    c, eye, hair = paint(s, p); colour, mask = picture(f'kin{p["seat"]}', encode(c)), picture(f'eye{p["seat"]}', np.dstack([eye, hair, eye * 0]), True)
    def build(t, b):
        num, uv, mix, times = wire(t); at2 = uv('Second'); n = t.nodes.new('ShaderNodeTexImage'); n.image = colour; t.links.new(at2, n.inputs[0]); t.links.new(n.outputs[0], b.inputs['Base Color']); m = t.nodes.new('ShaderNodeTexImage'); m.image = mask; t.links.new(at2, m.inputs[0]); q = split(t, m.outputs[0]); o = tex(t, kb.SEEKER / 'T_Seeker_ORM.png'); t.links.new(uv('UV'), o.inputs[0]); r = split(t, o.outputs[0])[1]; t.links.new(num('ADD', num('MULTIPLY', num('ADD', num('MULTIPLY', r, num('SUBTRACT', 1, q[1])), num('MULTIPLY', q[1], .6)), num('SUBTRACT', 1, q[0])), num('MULTIPLY', q[0], .12)), b.inputs['Roughness']); t.links.new(num('MULTIPLY', num('SUBTRACT', 1, q[1]), .06), b.inputs['Subsurface Weight']); b.inputs['Subsurface Radius'].default_value = (1, .35, .2); b.inputs['Subsurface Scale'].default_value = .6
        bump(t, b, kb.SEEKER / 'T_Seeker_Normal.png', False); nm = next(x for x in t.nodes if x.type == 'NORMAL_MAP'); nm.uv_map = 'UV'; pic = next(x for x in t.nodes if x.type == 'TEX_IMAGE' and x.image and 'Normal' in x.image.name); t.links.new(uv('UV'), pic.inputs[0]); u = t.nodes.new('ShaderNodeMath')
    return shade(f'head{p["seat"]}', build)
def lock_material(p):
    """M_KinHair: fibre or curl from one tiled sheet."""
    def build(t, b):
        num, uv, mix, times = wire(t); s = tex(t, kb.OUT / 'T_Kin_Strand.png'); t.links.new(uv('UV'), s.inputs[0]); S = split(t, s.outputs[0]); x = t.nodes.new('ShaderNodeSeparateXYZ'); t.links.new(uv('Second'), x.inputs[0]); y = t.nodes.new('ShaderNodeSeparateXYZ'); t.links.new(uv('Third'), y.inputs[0]); curl = y.outputs[0]; tie = num('SUBTRACT', 1, x.outputs[1]); straight = num('ADD', .45, num('MULTIPLY', S[0], 1.1)); coil = num('MULTIPLY', num('ADD', .55, num('MULTIPLY', S[1], .6)), num('ADD', .6, num('MULTIPLY', s.outputs[1], .55))); k = num('ADD', num('MULTIPLY', straight, num('SUBTRACT', 1, curl)), num('MULTIPLY', coil, curl)); k = num('MULTIPLY', num('MULTIPLY', k, num('ADD', .85, num('MULTIPLY', S[2], .3))), num('ADD', .25, num('MULTIPLY', x.outputs[0], .75)))
        close = num('MULTIPLY', num('MULTIPLY', y.outputs[1], .72), num('ADD', .8, num('MULTIPLY', num('SUBTRACT', 1, S[1]), .4))); t.links.new(mix(mix(times(tuple(p['hair']), k), tuple(p['skin'] * .8), close), times(tuple(p['tie']), num('ADD', .55, num('MULTIPLY', S[0], .7))), tie), b.inputs['Base Color']); t.links.new(num('ADD', .55, num('MULTIPLY', curl, .27)), b.inputs['Roughness']); b.inputs['Specular IOR Level'].default_value = .3; h = num('ADD', num('MULTIPLY', S[0], num('MULTIPLY', num('SUBTRACT', 1, curl), .04)), num('MULTIPLY', num('ADD', S[1], s.outputs[1]), num('MULTIPLY', curl, .09))); u = t.nodes.new('ShaderNodeBump'); u.inputs['Strength'].default_value = .8; t.links.new(h, u.inputs['Height']); t.links.new(u.outputs[0], b.inputs['Normal'])
    return shade(f'lock{p["seat"]}', build)
def hands_material(p):
    """M_KinSkin: the recoloured part of the shared body."""
    c = sheet(kb.SEEKER / 'T_Seeker_BaseColor.png')[::4, ::4, :3]; c = np.where(c < .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4); i = picture(f'skin{p["seat"]}', encode(p['skin'] * np.clip(c / np.array(TONE['skin']), .1, 1.7) ** np.clip(1.12 - .5 * p['skin'][0], .78, 1.05)))
    def build(t, b): n = t.nodes.new('ShaderNodeTexImage'); n.image = i; t.links.new(n.outputs[0], b.inputs['Base Color']); b.inputs['Roughness'].default_value = .5
    return shade(f'hands{p["seat"]}', build)
def put(name, m, M, mats):
    q = dict(m); q['V'] = skin(m['V'], m['W'], M)
    if m['N'] is not None: R_ = np.einsum('vj,jab->vab', m['W'], np.array(M)[:, :3, :3]); q['N'] = kb.unit(np.einsum('vab,vb->va', R_, m['N']))
    o = kb.object_(name, dict(q, slots=[])); [o.data.materials.append(x) for x in mats]; o.data.polygons.foreach_set('material_index', m['mat'].astype(np.int32)); return o
def stage(size, samples, threads=6):
    reset(); s = bpy.context.scene; s.render.engine = 'CYCLES'; s.cycles.device = 'CPU'; s.cycles.samples = samples; s.cycles.use_denoising = True; s.cycles.max_bounces = 4; s.render.threads_mode = 'FIXED'; s.render.threads = threads; s.render.resolution_x, s.render.resolution_y = size; s.view_settings.view_transform = 'AgX'; w = bpy.data.worlds.new('W'); s.world = w; w.use_nodes = True; w.node_tree.nodes['Background'].inputs[0].default_value = (.55, .63, .72, 1); w.node_tree.nodes['Background'].inputs[1].default_value = .9
    sun = bpy.data.lights.new('S', 'SUN'); sun.energy = 3.4; sun.color = (1, .92, .8); sun.angle = .08; so = bpy.data.objects.new('S', sun); s.collection.objects.link(so); cam = bpy.data.cameras.new('C'); co = bpy.data.objects.new('C', cam); s.collection.objects.link(co); s.camera = co; cam.lens = 70; cam.clip_end = 4000
    def shot(c, dist, az, el, name='_x'):
        c = Vector(c); a, e = np.radians(az), np.radians(el); co.location = c + Vector((np.sin(a) * np.cos(e), -np.cos(a) * np.cos(e), np.sin(e))) * dist; co.rotation_euler = (c - co.location).to_track_quat('-Z', 'Y').to_euler(); so.rotation_euler = (np.radians(50), 0, a + np.radians(-38)); s.render.filepath = str(kb.QA / f'{name}.png'); bpy.ops.render.render(write_still=True); i = bpy.data.images.load(s.render.filepath); i.colorspace_settings.name = 'Non-Color'; a = np.array(i.pixels[:], np.float32).reshape(size[1], size[0], 4); bpy.data.images.remove(i); Path(s.render.filepath).unlink(); return a
    return shot
def album(name, rows, k): rows += [np.zeros_like(rows[0])] * (-len(rows) % k); write(kb.QA / f'{name}.png', np.vstack([np.hstack(rows[r:r + k]) for r in range(0, len(rows), k)][::-1]))
def first(): P, F, W, UV, S = load_body(); return dict(V=P, N=None, W=W, F=F, uv=[UV.reshape(-1, 3, 2)], mat=S.astype(int), slots=[])
def crowd(names, pose_='relaxed'): d = kb.load(); return d, kb.body(d), kb.heads(d), kb.hairdo(d)
def faces(name, seats, views, size=(360, 400), samples=14, dress='', k=5, pose_='relaxed', c=(-.5, -2, 166.5), dist=72):
    """Portraits. dress: d drape, c crown, m mantle. Seat 0 is the first Seeker herself."""
    shot = stage(size, samples); folk = tables(); _, torso, hd, hr = crowd(seats); s = sheets(1 if size[0] > 400 else 2); M = pose(POSES[pose_]); suit = body_material(); rows = []; d = gather() if 'd' in dress else None; worn_ = {}
    if d: tm, cloths, uv = trim_material(), kits(), np.array([c_ for f in d['U'] for c_ in f]); drape = add('drape', worn(d, M, pose_), d['F'], [suit, tm], uv, d['M'])
    if 'c' in dress: parts = fb.gather(True)[3]; slots = fb.slots_of(json.loads((fb.SOURCE / 'parts.json').read_text())); j = fb.join(parts['crown'], slots); P, F, *_ = load_body(); ao = fb.shade(j, tree_of(P, F), 12); j = dict(j, V=skin(j['V'], np.vstack([weights(p) for p in parts['crown']]), M)); fb.object_('crown', j, ao).data.materials.append(fc.material())
    if 'm' in dress: V, Wm, Fm, Um = mantle(); add('mantle', skin(V, Wm, M), Fm, [shade('armour', lambda t, b: t.links.new(tex(t, ROOT / 'assets/seeker/import/T_Mantle_BaseColor.png', False).outputs[0], b.inputs['Base Color']))], Um)
    for seat in seats:
        if seat: p = folk[seat - 1]; made = [put('body', torso, M, [suit, hands_material(p)]), put('head', hd[p['face']], M, [hm := head_material(p, s)]), put('hair', hr[p['style']], M, [hm if p['style'] == 'Knot' else lock_material(p)])]
        else: made = [put('body', first(), M, [suit, suit])]
        if d: drape.data.materials[0] = worn_.setdefault(seat % 8, None) or cloth_material(cloths[seat % 8])
        for az, el in views: rows.append(shot(c, dist, az, el))
        [bpy.data.objects.remove(o) for o in made]
    album(name, rows, k)
def border(m):
    """Points on the open edge of a mesh."""
    e = np.sort(np.concatenate([m['F'][:, [0, 1]], m['F'][:, [1, 2]], m['F'][:, [2, 0]]]), 1); u, c_ = np.unique(e, axis=0, return_counts=True); return np.unique(u[c_ == 1])
def measure():
    """Seams between head and body at every mix of detail levels, then what hair touches in play-like poses."""
    bad = 0; d, torso, hd, hr = crowd([]); source = first(); levels = lambda n, m, kind: [m if s == 1 else kb.lighter(n, m, s)[0] for s in kb.LEVELS[kind]]; B = levels('b', torso, 'body')
    from mathutils.kdtree import KDTree
    def near(P): t = KDTree(len(P)); [t.insert(p, i) for i, p in enumerate(P)]; t.balance(); return t
    Bt = [near(m['V'][border(m)]) for m in B]; Bi = [border(m) for m in B]
    for name, m in hd.items():
        worst = [0, 0, 0]
        for h in levels(name, m, 'head'):
            for b, t, ids in zip(B, Bt, Bi):
                for i in border(h): _, j, far = t.find(h['V'][i]); j = ids[j]; worst = [max(worst[0], far), max(worst[1], float(np.degrees(np.arccos(np.clip(h['N'][i] @ b['N'][j], -1, 1))))), max(worst[2], float(np.abs(h['W'][i] - b['W'][j]).max()))]
        ok = worst[0] < .01 and worst[1] < 6 and worst[2] < .01; bad += not ok; print('ok   ' if ok else 'FAIL ', f'{name}: gap to the body up to {worst[0]:.4f} cm, normals {worst[1]:.1f} degrees apart, weights {worst[2]:.3f} apart, over 9 mixes of detail')
    parts = fb.gather(False)[3]; G = groups(parts); g = gather(); V, Wm, Fm, _ = mantle(); neck = torso
    for name, turns in POSES.items():
        M = pose(turns); S = skin(torso['V'], torso['W'], M); scarf = tree_of(S, torso['F']); drape = BVHTree.FromPolygons(worn(g, M, name).tolist(), [tuple(f) for f in g['F']]); armour = BVHTree.FromPolygons(skin(V, Wm, M).tolist(), Fm.tolist()); kit = {h: BVHTree.FromPolygons(*(lambda q: (q[0].tolist(), q[1]))(gear(M, h))) for h in ('spear', 'bow')}; crown = {k: BVHTree.FromPolygons(skin(v, w, M).tolist(), f) for k, (v, w, f) in G.items() if not k.startswith('guard')}; print('--', name)
        for k, m in hr.items(): q = skin(m['V'], m['W'], M); t = BVHTree.FromPolygons(q.tolist(), m['F'].tolist()); gap = lambda o: min(o.find_nearest(Vector(p))[3] for p in q[::4]); print(f'   {k:6}', ' | '.join(f'{n} {crossings(t, o)} cross, {gap(o):.1f} cm' for n, o in (*crown.items(), ('scarf', scarf), ('drape', drape), ('mantle', armour), ('slung bow', kit['spear']), ('slung spear', kit['bow']))))
    c_ = hr['Crop']; h = hd['Broad']; t = tree_of(c_['V'], c_['F']); up = h['V'][(h['V'][:, 2] > 172) & (h['V'][:, 1] > -3)]; over = [(t.ray_cast(Vector(p), Vector(p - kb.CORE).normalized(), 9)[3]) for p in up]; miss = sum(o is None for o in over); print(f'cropped hair leaves {100 * miss / len(up):.1f}% of the upper scalp uncovered, and stands up to {max(o for o in over if o is not None):.2f} cm off it')
    if bad: raise SystemExit(1)
def files():
    """Reads every exported file back: bones, bind pose, weights, UV sets, slots, triangle count and place."""
    table = json.loads((kb.OUT / 'kin.json').read_text()); bad = 0
    for name, info in table['meshes'].items():
        for want in info['levels']:
            bpy.ops.wm.read_factory_settings(use_empty=True); bpy.ops.import_scene.fbx(filepath=str(kb.OUT / f'{want["file"]}.fbx'), automatic_bone_orientation=False, use_manual_orientation=True, axis_forward='Y', axis_up='Z'); o = next(o for o in bpy.data.objects if o.type == 'MESH'); rig = next(o for o in bpy.data.objects if o.type == 'ARMATURE'); me = o.data; P = np.array([o.matrix_world @ v.co for v in me.vertices]); scale = 1. if abs(P).max() > 20 else 100.; P *= scale
            far = max((rig.matrix_world @ b.head_local * scale - Vector(at(b.name))).length for b in rig.data.bones); loose = sum(abs(sum(g.weight for g in v.groups) - 1) > .01 for v in me.vertices); off = np.abs(np.array([P.min(0), P.max(0)]) - want['box']).max(); uvs = {'body': 1, 'head': 2, 'hair': 3}['body' if 'Body' in name else 'head' if 'Head' in name or 'Knot' in name else 'hair']; slots = [m.name for m in me.materials]
            ok = len(rig.data.bones) == 89 and far < .02 and not loose and off < .05 and len(me.polygons) == want['triangles'] and len(me.uv_layers) == uvs and slots == info['slots']; bad += not ok; print('ok   ' if ok else 'FAIL ', want['file'], len(rig.data.bones), 'bones, off by', round(far, 4), 'cm, box off', round(float(off), 3), 'cm,', len(me.polygons), 'triangles,', loose, 'badly weighted,', len(me.uv_layers), 'UV sets,', slots)
    if bad: raise SystemExit(1)
def far(name, seats, size=(360, 440), samples=14):
    """The same people at each level of detail, far closer than the game ever shows the coarse ones."""
    shot = stage(size, samples); folk = tables(); _, torso, hd, hr = crowd(seats); s = sheets(2); M = pose(POSES['relaxed']); suit = body_material(); rows = []
    for seat in seats:
        p = folk[seat - 1]; hm = head_material(p, s); lm = hm if p['style'] == 'Knot' else lock_material(p); hands = hands_material(p)
        for k in range(3):
            lod = lambda m, kind: m if k == 0 else kb.lighter('l', m, kb.LEVELS[kind][k])[0]; made = [put('body', lod(torso, 'body'), M, [suit, hands]), put('head', lod(hd[p['face']], 'head'), M, [hm]), put('hair', lod(hr[p['style']], 'hair'), M, [lm])]
            for az, c, dist in ((15, (-.5, -2, 164), 80), (200, (0, 0, 150), 150)): rows.append(shot(c, dist, az, 5))
            [bpy.data.objects.remove(o) for o in made]
    album(name, rows, 6)
LOOKS = dict(
    far=lambda: far('far', [2, 3, 8]),
    bare=lambda: faces('bare', [0, 6, 7, 9, 3, 5], [(10, 2)], (480, 540), 16, k=3),
    all=lambda: faces('all', list(range(20)), [(12, 2)], k=5),
    crop=lambda: faces('crop', [6, 9, 11], [(12, 2), (-45, 4), (75, 6), (200, 20)], (420, 440), k=4),
    crown=lambda: faces('crown', [6, 11, 2, 10], [(20, 4), (80, 6), (200, 12)], (420, 440), dress='c', k=3),
    dressed=lambda: faces('dressed', [1, 4, 12, 18], [(18, 4), (205, 8)], (440, 560), dress='dcm', k=4, c=(4, 0, 138), dist=230),
    back=lambda: faces('back', [7, 6, 8, 3, 2], [(140, 8), (180, 6), (250, 6)], k=3))
if __name__ == '__main__':
    a = args() or ['files', 'measure']; kb.QA.mkdir(parents=True, exist_ok=True)
    if 'look' in a: LOOKS[a[a.index('look') + 1]]()
    if 'files' in a: files()
    if 'measure' in a: measure()
