"""Checks the reed crown and spool guards without Unreal: clearances in play-like poses, the exported files, and previews by Cycles on the processor.

blender -b --factory-startup --python scripts/fitting_check.py -- [measure] [files] [look <name>]
"""
import sys; from pathlib import Path; sys.path.insert(0, str(Path(__file__).parent))
import fitting_build as fb
import outfit_check as oc
from outfit_check import *
ARM = np.array(at('hand_l')) - np.array(at('lowerarm_l')); ARM = ARM / np.linalg.norm(ARM); MIRROR = ARM * (1, -1, -1)  # the same roll on her right
POSES = dict(oc.POSES, left=[*RELAXED, ('neck_01', Z_, 22), ('neck_02', Z_, 12), ('head', Z_, 36)], right=[*RELAXED, ('neck_01', Z_, -22), ('neck_02', Z_, -12), ('head', Z_, -36)],
    down=[*RELAXED, ('neck_01', X, 14), ('head', X, 22)], up=[*RELAXED, ('neck_01', X, -12), ('head', X, -24)], roll=[*RELAXED, *((b + s, tuple(a), q) for s, a in (('l', ARM), ('r', MIRROR)) for b, q in (('lowerarm_twist_02_', 22), ('lowerarm_twist_01_', 45), ('hand_', 65)))])
oc.POSES.update(POSES)
def weights(p): w = np.zeros((1, len(NAMES))); [w.__setitem__((0, J[b]), v) for b, v in p['W'].items()]; return np.repeat(w / w.sum(), len(p['V']), 0)
def groups(parts):
    out = {}
    for which, ps in parts.items():
        for p in ps:
            k = (('streamers' if p['kind'] == 'streamer' else 'band' if p['kind'] == 'ring' else 'fan') if which == 'crown' else 'guard ' + p['kind']); g = out.setdefault(k, [[], [], [], 0]); g[0].append(p['V']); g[1].append(weights(p)); g[2] += [tuple(int(i) + g[3] for i in f) for f in p['F']]; g[3] += len(p['V'])
    return {k: (np.vstack(v[0]), np.vstack(v[1]), v[2]) for k, v in out.items()}
def crossings(a, b): return len({i for i, _ in a.overlap(b)})
def measure(d, parts):
    P, F, W = d['body']; G = groups(parts); V, Wm, Fm, _ = mantle()
    for name, turns in POSES.items():
        M = pose(turns); S = skin(P, W, M); body = tree_of(S, F); drape = BVHTree.FromPolygons(worn(d, M, name).tolist(), [tuple(f) for f in d['F']]); armour = BVHTree.FromPolygons(skin(V, Wm, M).tolist(), Fm.tolist()); kit = {h: BVHTree.FromPolygons(*(lambda g: (g[0].tolist(), g[1]))(gear(M, h))) for h in ('spear', 'bow')}; print('--', name)
        for k, (v, w, f) in G.items():
            q = skin(v, w, M); t = BVHTree.FromPolygons(q.tolist(), f); x = depth(body, q); near = lambda o: min(o.find_nearest(Vector(p))[3] for p in q[::3]); print(f'   {k:10} body: {crossings(t, body):4} faces cross, {100 * (x < -.15).mean():4.1f}% under, deepest {max(0, -x.min()):.1f}, nearest {max(0, x.min()):.1f} | drape {crossings(t, drape):3} cross, {near(drape):.1f} cm | mantle {crossings(t, armour):3} cross, {near(armour):.1f} cm | slung bow {near(kit["spear"]):.1f}, spear {near(kit["bow"]):.1f} cm')
def files(parts):
    """Reads every exported file back: bones, bind pose, weights, UV sets, triangle count and place."""
    table = json.loads((fb.OUT / 'fitting.json').read_text()); bad = 0
    for name, want in table['meshes'].items():
        bpy.ops.wm.read_factory_settings(use_empty=True); bpy.ops.import_scene.fbx(filepath=str(fb.OUT / f'{name}.fbx'), automatic_bone_orientation=False, use_manual_orientation=True, axis_forward='Y', axis_up='Z'); o = next(o for o in bpy.data.objects if o.type == 'MESH'); rig = next(o for o in bpy.data.objects if o.type == 'ARMATURE'); me = o.data; P = np.array([o.matrix_world @ v.co for v in me.vertices]); scale = 1. if abs(P).max() > 20 else 100.; P *= scale
        far = max((rig.matrix_world @ b.head_local * scale - Vector(at(b.name))).length for b in rig.data.bones); loose = sum(abs(sum(g.weight for g in v.groups) - 1) > .01 for v in me.vertices); off = np.abs(np.array([P.min(0), P.max(0)]) - want['box']).max(); ok = len(rig.data.bones) == 89 and far < .02 and not loose and off < .05 and len(me.polygons) == want['triangles'] and [l.name for l in me.uv_layers] == ['Detail', 'Palette', 'Shade']; bad += not ok
        print('ok   ' if ok else 'FAIL ', name, len(rig.data.bones), 'bones, off by', round(far, 4), 'cm, box off', round(float(off), 3), 'cm,', len(me.polygons), 'triangles,', loose, 'vertices badly weighted, UVs', [l.name for l in me.uv_layers], 'slots', [m.name for m in me.materials])
    if bad: raise SystemExit(1)

def material():
    """What fitting_import.py builds in Unreal, in Cycles' nodes."""
    def build(t, b):
        def uv(n): x = t.nodes.new('ShaderNodeUVMap'); x.uv_map = n; return x.outputs[0]
        def num(op, a, c=None, k=None):
            x = t.nodes.new('ShaderNodeMath'); x.operation = op
            for i, v in enumerate(q for q in (a, c, k) if q is not None): (t.links.new(v, x.inputs[i]) if not isinstance(v, (int, float)) else setattr(x.inputs[i], 'default_value', v))
            return x.outputs[0]
        def parts(v): x = t.nodes.new('ShaderNodeSeparateXYZ'); t.links.new(v, x.inputs[0]); return x.outputs
        def read(path, where, near=False): n = tex(t, path); n.interpolation = 'Closest' if near else 'Linear'; t.links.new(where, n.inputs[0]); return n
        def at_(x, y): c = t.nodes.new('ShaderNodeCombineXYZ'); t.links.new(x, c.inputs[0]); c.inputs[1].default_value = y; return c.outputs[0]
        def mix(a, c, f):
            n = t.nodes.new('ShaderNodeMix'); n.data_type = 'RGBA'; t.links.new(f, n.inputs[0])
            for i, v in ((6, a), (7, c)): t.links.new(v, n.inputs[i]) if not isinstance(v, tuple) else setattr(n.inputs[i], 'default_value', (*v, 1))
            return n.outputs[2]
        def times(a, f): n = t.nodes.new('ShaderNodeVectorMath'); n.operation = 'SCALE'; t.links.new(a, n.inputs[0]); t.links.new(f, n.inputs['Scale']); return n.outputs[0]
        p = parts(uv('Palette')); s = parts(uv('Shade')); wear = num('SUBTRACT', 1, s[1]); rows = [read(fb.OUT / 'T_Fitting_Palette.png', at_(p[0], 1 - (i + .5) / 4), True).outputs[0] for i in range(4)]; lack = split(t, rows[3]); sq = t.nodes.new('ShaderNodeVectorMath'); sq.operation = 'MULTIPLY'; [t.links.new(rows[0], sq.inputs[i]) for i in (0, 1)]; mrg, kind = split(t, rows[1]), split(t, rows[2]); d = read(fb.OUT / 'T_Fitting_Detail.png', uv('Detail')); D = split(t, d.outputs[0])
        tone = lambda ch, k, lo, hi: num('ADD', 1, num('MULTIPLY', k, num('ADD', lo - 1, num('MULTIPLY', ch, hi - lo)))); c = sq.outputs[0]
        for ch, k, lo, hi in ((D[0], kind[0], .62, 1.2), (D[1], kind[1], .72, 1.2), (D[2], kind[2], .5, 1.25)): c = times(c, tone(ch, k, lo, hi))
        c = times(c, num('ADD', .8, num('MULTIPLY', d.outputs[1], .4))); rub = num('MULTIPLY', wear, lack[0]); rub = num('MINIMUM', num('MULTIPLY', num('MULTIPLY', rub, num('ADD', .35, D[1])), 1.1), 1.); c = mix(c, (.72, .42, .24), rub); pat = num('MULTIPLY', num('MULTIPLY', lack[1], num('SUBTRACT', 1, rub)), num('MINIMUM', num('MAXIMUM', num('MULTIPLY', num('SUBTRACT', num('ADD', num('MULTIPLY', d.outputs[1], .7), num('MULTIPLY', num('SUBTRACT', 1, s[0]), .8)), .62), 2.2), 0), .6)); c = mix(c, (.05, .16, .13), pat)
        t.links.new(times(c, num('ADD', .35, num('MULTIPLY', s[0], .65))), b.inputs['Base Color']); t.links.new(num('MULTIPLY', num('ADD', mrg[0], num('MULTIPLY', rub, .3)), num('SUBTRACT', 1, pat)), b.inputs['Metallic']); t.links.new(num('ADD', num('ADD', mrg[1], num('MULTIPLY', pat, .3)), num('MULTIPLY', num('SUBTRACT', .5, D[1]), num('MULTIPLY', kind[1], .24))), b.inputs['Roughness']); t.links.new(sq.outputs[0], b.inputs['Emission Color']); t.links.new(num('MULTIPLY', mrg[2], 6), b.inputs['Emission Strength'])
        h = num('ADD', num('ADD', num('MULTIPLY', num('MULTIPLY', D[0], kind[0]), .035), num('MULTIPLY', num('MULTIPLY', D[1], kind[1]), .012)), num('MULTIPLY', num('MULTIPLY', D[2], kind[2]), .05)); u = t.nodes.new('ShaderNodeBump'); u.inputs['Strength'].default_value = 1; t.links.new(h, u.inputs['Height']); t.links.new(u.outputs[0], b.inputs['Normal'])
    return shade('fitting', build)
SHOTS = dict(
    crown=[('relaxed', 'c', (4, 0, 172), 95, 0, 2), ('relaxed', 'c', (4, 0, 172), 95, 180, 6), ('relaxed', 'c', (4, 0, 172), 95, 50, 6), ('relaxed', 'c', (4, 0, 172), 95, -50, 6), ('relaxed', 'c', (4, 0, 172), 95, 90, 4), ('relaxed', 'c', (4, 0, 172), 95, 135, 10), ('down', 'c', (4, 0, 170), 105, 200, 10), ('relaxed', 'cm', (6, 0, 166), 120, 30, 6)],
    guards=[('relaxed', 'g', (33, -4, 106), 75, 20, 4), ('relaxed', 'g', (33, -4, 106), 75, 95, 4), ('relaxed', 'g', (33, -4, 108), 75, 170, 6), ('relaxed', 'g', (-33, -4, 106), 75, -60, 4), ('relaxed', 'g', (-33, -4, 106), 75, -110, 4), ('bow', 'g', (20, -30, 135), 150, 60, 8), ('roll', 'g', (33, -4, 106), 75, 90, 4), ('run', 'g', (12, 6, 120), 110, 110, 4)],
    close=[('relaxed', 'c', (1, -6, 174), 48, 15, 4), ('relaxed', 'c', (5, 2, 176), 52, 160, 6), ('relaxed', 'c', (9, 6, 166), 48, 125, 4), ('up', 'c', (7, 8, 160), 70, 150, 6)],
    whole=[('relaxed', 'cg', (0, 0, 96), 400, 180, 6), ('relaxed', 'cgm', (0, 0, 96), 400, 20, 4), ('relaxed', 'cgm', (0, 0, 96), 400, 205, 8), ('run', 'cg', (0, 0, 96), 400, 215, 8)])
def parade(d, parts, name, size=(520, 560), samples=20):
    reset(); s = bpy.context.scene; s.render.engine = 'CYCLES'; s.cycles.device = 'CPU'; s.cycles.samples = samples; s.cycles.use_denoising = True; s.cycles.max_bounces = 4; s.render.threads_mode = 'FIXED'; s.render.threads = 5; s.render.resolution_x, s.render.resolution_y = size; s.view_settings.view_transform = 'AgX'; w = bpy.data.worlds.new('W'); s.world = w; w.use_nodes = True; w.node_tree.nodes['Background'].inputs[0].default_value = (.55, .63, .72, 1); w.node_tree.nodes['Background'].inputs[1].default_value = .9
    sun = bpy.data.lights.new('S', 'SUN'); sun.energy = 3.6; sun.color = (1, .9, .75); sun.angle = .05; so = bpy.data.objects.new('S', sun); s.collection.objects.link(so); cam = bpy.data.cameras.new('C'); co = bpy.data.objects.new('C', cam); s.collection.objects.link(co); s.camera = co; cam.lens = 50; cam.clip_end = 4000
    P, F, W, UV, S = load_body(); source = json.loads((fb.SOURCE / 'parts.json').read_text()); slots = fb.slots_of(source); bm, tm, fm = body_material(), trim_material(), material(); cm = cloth_material(kits()[0]); grey = shade('gear', lambda t, b: setattr(b.inputs['Base Color'], 'default_value', (.16, .09, .05, 1))); uv = np.array([c for f in d['U'] for c in f]); rows = []; tree = tree_of(P, F)
    J_ = {k: fb.join(parts[k], slots) for k in parts}; AO = {k: fb.shade(J_[k], tree, 12) for k in J_}; Wt = {k: np.vstack([weights(p) for p in parts[k]]) for k in parts}
    if any('m' in x[1] for x in SHOTS[name]): mm = shade('armour', lambda t, b: t.links.new(tex(t, ROOT / 'assets/seeker/import/T_Mantle_BaseColor.png', False).outputs[0], b.inputs['Base Color']))
    for pose_, what, c, dist, az, el in SHOTS[name]:
        M = pose(POSES[pose_]); made = [add('body', skin(P, W, M), F, [bm, bm], UV.reshape(-1, 2), S), add('drape', worn(d, M, pose_), d['F'], [cm, tm], uv, d['M'])]; gv, gf = gear(M, 'spear'); made.append(add('gear', gv, gf, [grey]))
        for k, q in (('crown', 'c'), ('guards', 'g')):
            if q in what: j = dict(J_[k]); j['V'] = skin(j['V'], Wt[k], M); o = fb.object_(k, j, AO[k]); o.data.materials.append(fm); made.append(o)
        if 'm' in what: V, Wm, Fm, Um = mantle(); made.append(add('mantle', skin(V, Wm, M), Fm, [mm], Um))
        c = Vector(c); a, e = np.radians(az), np.radians(el); co.location = c + Vector((np.sin(a) * np.cos(e), -np.cos(a) * np.cos(e), np.sin(e))) * dist; co.rotation_euler = (c - co.location).to_track_quat('-Z', 'Y').to_euler(); so.rotation_euler = (np.radians(48), 0, a + np.radians(-38)); s.render.filepath = str(fb.QA / f'_{name}.png'); bpy.ops.render.render(write_still=True); i = bpy.data.images.load(s.render.filepath); i.colorspace_settings.name = 'Non-Color'; rows.append(np.array(i.pixels[:], np.float32).reshape(size[1], size[0], 4)); bpy.data.images.remove(i); [bpy.data.objects.remove(o) for o in made]
    (fb.QA / f'_{name}.png').unlink(); k = 4; S = np.vstack([np.hstack(rows[r:r + k]) for r in range(0, len(rows), k)][::-1]); i = bpy.data.images.new('s', S.shape[1], S.shape[0]); i.colorspace_settings.name = 'Non-Color'; i.pixels = S.ravel(); i.filepath_raw = str(fb.QA / f'{name}.png'); i.file_format = 'PNG'; i.save()
if __name__ == '__main__':
    a = args() or ['measure', 'files']; fb.QA.mkdir(parents=True, exist_ok=True)
    if 'files' in a: files(None)
    if 'measure' in a or 'look' in a: d = gather(); parts = fb.gather('look' in a)[3]
    if 'measure' in a: measure(d, parts)
    if 'look' in a: parade(d, parts, a[a.index('look') + 1])
