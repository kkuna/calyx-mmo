"""Turns the raw generated Seeker into a game mesh on Manny's skeleton. Blender 5.3, background.

blender -b --factory-startup --python scripts/seeker_body.py -- raw     import, turn to face -Y, scale to 180 cm
blender -b --factory-startup --python scripts/seeker_body.py -- mesh    reduce, weight, cut UV charts
blender -b --factory-startup --python scripts/seeker_body.py -- bake    colour, ORM and normal onto the new charts
blender -b --factory-startup --python scripts/seeker_body.py -- paint   repair the colours, pack AO/roughness/metal, flip green for Unreal
blender -b --factory-startup --python scripts/seeker_body.py -- fit     warp onto Manny's bind pose and export
Every stage reads the .blend the one before it saved in assets/seeker/work.
"""
import sys, time; from pathlib import Path; sys.path.insert(0, str(Path(__file__).parent))
from seeker_common import *
import bmesh
TRIANGLES = 96_000
EYES, EYE_Z, LIP = (2.72, -4.08), 167.55, (-.5, -9, 161.1)  # pupils and upper lip on the scaled sculpt
SHIFT = Vector((0, 3.4, 0))  # the generated body stands this far behind Manny's axis

# Joints read off orthographic renders of the scaled sculpt, left side, centimetres in scene space.
JOINT = dict(head=(0, 1.9, 161.5), neck_02=(0, 3.2, 156.5), neck_01=(0, 4.4, 151.5), clavicle=(1.6, 4.9, 146.2), upperarm=(17, 5.7, 143), lowerarm=(33.6, 4.4, 122.6), hand=(48.7, -1.8, 104.3),
    thigh=(9.8, 1.2, 93.7), calf=(14.1, 1.8, 52.6), foot=(19, 5.4, 8.4), ball=(21.6, -8.6, .9),
    index_metacarpal=(49.6, -3.6, 103), index_01=(53, -7.75, 99), index_02=(54.9, -8, 95.3), index_03=(55.3, -8.2, 92.5), index_tip=(55.7, -8.5, 89.6),
    middle_metacarpal=(50.1, -2.7, 103), middle_01=(53.6, -5, 99), middle_02=(55.6, -5, 95), middle_03=(56.2, -5.15, 91.7), middle_tip=(56.9, -5.3, 88),
    ring_metacarpal=(50.1, -1.8, 103), ring_01=(53.3, -2.3, 98.7), ring_02=(55.2, -2.3, 94.7), ring_03=(55.7, -2.35, 91.5), ring_tip=(56, -2.4, 87.8),
    pinky_metacarpal=(49.9, -1, 103), pinky_01=(52.6, .2, 98.7), pinky_02=(54.2, .35, 95.5), pinky_03=(54.6, .3, 92.4), pinky_tip=(54.8, .25, 89.7),
    thumb_01=(47.7, -5.4, 102.6), thumb_02=(47.6, -8.7, 99.5), thumb_03=(48.5, -9.7, 96.5), thumb_tip=(48.8, -10.1, 93.2), ball_tip=(23.5, -16.5, .9), head_tip=(0, 1.9, 180))
# What each bone points at. Twist and IK bones are left out here and filled in by split_twist.
NEXT = dict(pelvis='spine_01', spine_01='spine_02', spine_02='spine_03', spine_03='spine_04', spine_04='spine_05', spine_05='neck_01', neck_01='neck_02', neck_02='head', head='head_tip',
    clavicle='upperarm', upperarm='lowerarm', lowerarm='hand', hand='middle_01', thigh='calf', calf='foot', foot='ball', ball='ball_tip')
for f in ('index', 'middle', 'ring', 'pinky'): NEXT |= {f'{f}_metacarpal': f'{f}_01', f'{f}_01': f'{f}_02', f'{f}_02': f'{f}_03', f'{f}_03': f'{f}_tip'}
NEXT |= dict(thumb_01='thumb_02', thumb_02='thumb_03', thumb_03='thumb_tip')
MID = ('pelvis', 'spine_', 'neck_', 'head')
def sided(n): return not n.startswith(MID)
def source(n):
    """Where a joint sits in the generated sculpt."""
    base, s = (n[:-2], -1 if n.endswith('_r') else 1) if n[-2:] in ('_l', '_r') else (n, 1)
    if base in JOINT: x, y, z = JOINT[base]; return Vector((x * s, y, z))
    return at(n) + SHIFT
def target(n):
    """Where the same joint sits on Manny. Tips follow the last bone by the sculpt's own length."""
    if n in BONE: return at(n)
    side = n[-2:] if n[-2:] in ('_l', '_r') else ''; base = n[:-2] if side else n; stem = base[:-4]
    last = {'head': 'head', 'ball': 'ball'}.get(stem, f'{stem}_03') + side
    L = (source(n) - source(last)).length
    if stem == 'head': return at(last) + Vector((0, 0, L))
    if stem == 'ball': return at(last) + (source(n) - source(last)).normalized() * L
    return at(last) + (at(last) - at(f'{stem}_02{side}')).normalized() * L
def segments():
    out = []
    for b in REF:
        n = b['name']; side = n[-2:] if n[-2:] in ('_l', '_r') else ''; base = n[:-2] if side else n
        if base in NEXT: out.append((n, NEXT[base] + side))
    return out
def load(name): bpy.ops.wm.open_mainfile(filepath=str(WORK / name))
def save(name): bpy.ops.wm.save_as_mainfile(filepath=str(WORK / name), compress=False)
def only(o): bpy.ops.object.select_all(action='DESELECT'); o.select_set(True); bpy.context.view_layer.objects.active = o
def adjacency(me): e = np.empty(len(me.edges) * 2, np.int32); me.edges.foreach_get('vertices', e); return e.reshape(-1, 2)
def spread(W, E, n, keep=0.5):
    """Laplacian smoothing of any per-vertex array along mesh edges."""
    deg = np.bincount(E.ravel(), minlength=len(W)).astype(np.float32)[:, None]; S = np.zeros_like(W)
    for c in range(W.shape[1]): S[:, c] = np.bincount(E[:, 0], W[E[:, 1], c], len(W)) + np.bincount(E[:, 1], W[E[:, 0], c], len(W))
    W = W * keep + S / np.maximum(deg, 1) * (1 - keep); return W if n <= 1 else spread(W, E, n - 1, keep)

def raw():
    reset(); bpy.ops.import_scene.gltf(filepath=str(ART / 'raw/seeker-meshopt.glb')); o = next(o for o in bpy.data.objects if o.type == 'MESH')
    M = Matrix.Rotation(-np.pi / 2, 4, 'Z') @ o.matrix_world; o.parent = None; o.data.transform(M); o.matrix_world = Matrix(); P = points(o.data)
    put(o.data, (P - [0, 0, P[:, 2].min()]) * 180 / np.ptp(P[:, 2])); o.name = 'Raw'
    for x in list(bpy.data.objects):
        if x is not o: bpy.data.objects.remove(x)
    for i, n in zip(sorted(bpy.data.images, key=lambda i: i.name), ('color', 'normal', 'orm')): i.name = n; i.pack()
    save('raw.blend')

def heat(o):
    """Bone heat on the source skeleton."""
    data = bpy.data.armatures.new('Source'); rig = bpy.data.objects.new('Source', data); bpy.context.scene.collection.objects.link(rig); only(rig); bpy.ops.object.mode_set(mode='EDIT')
    for n, to in segments():
        e = data.edit_bones.new(n); e.head, e.tail = source(n), source(to)
        if n == 'pelvis': e.head = source('pelvis') - Vector((0, 0, 6))
    bpy.ops.object.mode_set(mode='OBJECT'); only(o); rig.select_set(True); bpy.context.view_layer.objects.active = rig
    bpy.ops.object.parent_set(type='ARMATURE_AUTO'); o.parent = None; o.modifiers.clear()
    names = [n for n, _ in segments()]; W = np.zeros((len(o.data.vertices), len(names)), np.float32); col = {o.vertex_groups[n].index: j for j, n in enumerate(names)}
    for v in o.data.vertices:
        for g in v.groups: W[v.index, col[g.group]] = g.weight
    bpy.data.objects.remove(rig); empty = W.sum(1) < 1e-4; print('unweighted', empty.sum())
    if empty.any():
        P = points(o.data); near = np.array([np.argmin(((P[~empty] - p) ** 2).sum(1)) for p in P[empty]]); W[empty] = W[~empty][near]
    return W / W.sum(1, keepdims=True), names

def mesh():
    load('raw.blend'); R = bpy.data.objects['Raw']; o = R.copy(); o.data = R.data.copy(); o.name = 'Seeker'; bpy.context.scene.collection.objects.link(o); only(o)
    bm = bmesh.new(); bm.from_mesh(o.data); bmesh.ops.remove_doubles(bm, verts=bm.verts, dist=1e-4); bm.to_mesh(o.data); bm.free()
    o.data.attributes.remove(o.data.attributes['custom_normal']) if 'custom_normal' in o.data.attributes else None
    # Face and hands keep more of their triangles than sleeves and trousers.
    P = points(o.data); g = o.vertex_groups.new(name='thin'); w = np.ones(len(P)); w[(P[:, 2] > 154) & (P[:, 1] < 6)] = 0.8; w[abs(P[:, 0]) > 45.5] = 0.9
    for v in np.unique(w): g.add(np.nonzero(w == v)[0].tolist(), float(v), 'REPLACE')
    m = o.modifiers.new('d', 'DECIMATE'); m.ratio = TRIANGLES / len(o.data.polygons); m.vertex_group = 'thin'; m.vertex_group_factor = 2.5; m.use_collapse_triangulate = True; bpy.ops.object.modifier_apply(modifier='d')
    o.vertex_groups.clear(); print('triangles', len(o.data.polygons)); P = points(o.data); print('head', (P[:, 2] > 155).sum(), 'hands', (abs(P[:, 0]) > 46).sum(), 'of', len(P))
    W, names = heat(o); np.save(WORK / 'heat.npy', W); (WORK / 'heat.json').write_text(json.dumps(names)); charts(o, W, names); save('game.blend')

def charts(o, W, names):
    me = o.data; P = points(me); F = np.array([p.vertices[:] for p in me.polygons]); C = P[F].mean(1); N = np.array([p.normal[:] for p in me.polygons]); FW = W[F].mean(1); J = {n: j for j, n in enumerate(names)}
    def part(*keys): return FW[:, [j for n, j in J.items() if n.startswith(keys)]].sum(1)
    groups = [part('head', 'neck'), part('spine', 'pelvis', 'clavicle')]
    for s in ('_l', '_r'):
        own = lambda *k: FW[:, [j for n, j in J.items() if n.endswith(s) and n.startswith(k)]].sum(1)
        groups += [own('upperarm'), own('lowerarm'), own('hand', 'index', 'middle', 'ring', 'pinky', 'thumb'), own('thigh'), own('calf'), own('foot', 'ball')]
    seg = np.argmax(groups, 0); mid = np.zeros_like(C)
    # Each segment splits into two shells along the direction that hides the cut best.
    for k in range(len(groups)):
        m = seg == k; x = C[m]
        if k == 0: side = (x[:, 1] + N[m, 1] * 3 > np.where(x[:, 2] > 172, 2.2 - (x[:, 2] - 172) * .55, 4.2))  # hairline and behind the ears
        elif k == 1: side = (x[:, 1] + N[m, 1] * 5 > 3.2)
        else:
            s, q = (1, (k - 2)) if k < 8 else (-1, k - 8); a, b = [('upperarm', 'lowerarm'), ('lowerarm', 'hand'), ('hand', 'middle_tip'), ('thigh', 'calf'), ('calf', 'foot'), ('foot', 'ball_tip')][q]; suf = '_l' if s > 0 else '_r'
            A, B = np.array(source(a + suf)), np.array(source(b + suf)); d = (B - A) / np.linalg.norm(B - A); out = np.array([s, 0, 0.]) if q != 5 else np.array([0, 0, 1.]); out = out - d * (out @ d); out /= np.linalg.norm(out)
            t = np.clip((x - A) @ d, 0, np.linalg.norm(B - A))[:, None]; side = ((x - A - d * t) @ out + (N[m] @ out) * 2.5) > (0 if q != 5 else -4)
        seg[m] = k * 2 + side
    # Majority vote across shared edges removes ragged borders and islands of a few triangles.
    pairs = {}
    for i, p in enumerate(me.polygons):
        for e in p.edge_keys: pairs.setdefault(e, []).append(i)
    A = np.array([v for v in pairs.values() if len(v) == 2]); K = len(groups) * 2
    for _ in range(14):
        V = np.zeros((len(F), K)); V[np.arange(len(F)), seg] = 1.01; np.add.at(V, (A[:, 0], seg[A[:, 1]]), 1); np.add.at(V, (A[:, 1], seg[A[:, 0]]), 1); seg = V.argmax(1)
    S = np.array([p.area for p in me.polygons]); soft = N * S[:, None]
    for _ in range(4): t = soft.copy(); np.add.at(t, A[:, 0], soft[A[:, 1]]); np.add.at(t, A[:, 1], soft[A[:, 0]]); soft = t
    soft /= np.maximum(np.linalg.norm(soft, axis=1, keepdims=True), 1e-9); home = seg.copy()
    def pieces(lab):
        """Connected pieces of equal label, by spreading the lowest index."""
        E = A[lab[A[:, 0]] == lab[A[:, 1]]]; c = np.arange(len(lab))
        while True:
            m = np.minimum(c[E[:, 0]], c[E[:, 1]]); n = c.copy(); np.minimum.at(n, E[:, 0], m); np.minimum.at(n, E[:, 1], m); n = n[n]
            if (n == c).all(): return np.unique(c, return_inverse=True)[1]
            c = n
    def absorb(c, least):
        """Hands every piece smaller than `least` square centimetres to the neighbour it shares most edges with."""
        for _ in range(12):
            size = np.bincount(c, S); small = size < least; E = A[c[A[:, 0]] != c[A[:, 1]]]; E = np.vstack([E, E[:, ::-1]]); E = E[small[c[E[:, 0]]]]
            if not len(E): break
            k, n = np.unique(c[E[:, 0]].astype(np.int64) * len(size) + c[E[:, 1]], return_counts=True); order = np.argsort(n); to = np.arange(len(size)); to[k[order] // len(size)] = k[order] % len(size)
            both = (to[to] == np.arange(len(size))) & (np.arange(len(size)) < to); to[both] = np.nonzero(both)[0]; c = pieces(to[c] + 0)
        return c
    # Folded cloth hides surface from its own shell. Cut those turned-away pieces free so nothing collapses.
    comp = absorb(pieces(seg), 14)
    for turn in range(3):
        mean = np.zeros((comp.max() + 1, 3)); np.add.at(mean, comp, soft * S[:, None]); mean /= np.maximum(np.linalg.norm(mean, axis=1, keepdims=True), 1e-9); away = (soft * mean[comp]).sum(1) < -0.12
        comp = absorb(pieces(comp * 2 + away), 5)
    print('charts', comp.max() + 1); edge = {tuple(sorted(e.vertices[:])): e.index for e in me.edges}; seam = np.zeros(len(me.edges), bool)
    for k, v in pairs.items():
        if len(v) == 2 and comp[v[0]] != comp[v[1]]: seam[edge[tuple(sorted(k))]] = True
    me.edges.foreach_set('use_seam', seam)
    while me.uv_layers: me.uv_layers.remove(me.uv_layers[0])
    me.uv_layers.new(name='UV'); only(o); bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.select_all(action='SELECT')
    bpy.ops.uv.unwrap(method='MINIMUM_STRETCH', iterations=40, fill_holes=True, margin=0.001)
    # The stretch solver gives up on charts with handles or pinches. Flatten those by angle instead.
    def measure():
        bpy.ops.object.mode_set(mode='OBJECT'); u = np.empty(len(me.loops) * 2, np.float32); me.uv_layers[0].data.foreach_get('uv', u); T = u.reshape(-1, 3, 2)
        a = ((T[:, 1, 0] - T[:, 0, 0]) * (T[:, 2, 1] - T[:, 0, 1]) - (T[:, 1, 1] - T[:, 0, 1]) * (T[:, 2, 0] - T[:, 0, 0])) / 2; bad = []
        for c in np.unique(comp):
            m = comp == c; r = np.sqrt(abs(a[m]) / np.maximum(S[m], 1e-9)); low = (r < np.median(r) * .15).mean() if np.median(r) > 0 else 1; neg = min((a[m] < 0).mean(), (a[m] > 0).mean())
            if low > .1 or neg > .05: bad.append(c); print('  weak chart', home[m][0], m.sum(), 'collapsed %.2f flipped %.2f' % (low, neg))
        return np.isin(comp, bad)
    for how in ('ANGLE_BASED', 'CONFORMAL'):
        weak = measure()
        if weak.any(): me.polygons.foreach_set('select', weak); me.update(); bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.uv.unwrap(method=how, fill_holes=True, margin=0.001)
        else: break
    measure(); bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.select_all(action='SELECT'); bpy.ops.uv.select_all(action='SELECT'); bpy.ops.uv.average_islands_scale(); bpy.ops.object.mode_set(mode='OBJECT')
    n = len(me.loops); uv = np.empty(n * 2, np.float32); me.uv_layers[0].data.foreach_get('uv', uv); uv = uv.reshape(-1, 2); loops = np.repeat(home, 3); uv[loops == 0] *= 1.9; uv[loops == 1] *= 1.15
    for k in (4, 10): uv[(loops // 2) == k] *= 1.25
    me.uv_layers[0].data.foreach_set('uv', uv.ravel()); bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.uv.select_all(action='SELECT')
    bpy.ops.uv.pack_islands(udim_source='CLOSEST_UDIM', rotate=True, scale=True, margin_method='FRACTION', margin=0.004, shape_method='CONCAVE'); bpy.ops.object.mode_set(mode='OBJECT')

def gpu(samples):
    s = bpy.context.scene; s.render.engine = 'CYCLES'; p = bpy.context.preferences.addons['cycles'].preferences; p.compute_device_type = 'HIP'; p.get_devices()
    for d in p.devices: d.use = d.type == 'HIP'
    s.cycles.device = 'GPU'; s.cycles.samples = samples; s.cycles.use_denoising = False
def bake():
    """One process per map would fight over the graphics card, so they run in turn."""
    for what in ('color', 'orm', 'normal', 'ao'): bake_one(what)
def bake_one(what):
    load('game.blend'); gpu({'ao': 24, 'normal': 4}.get(what, 1)); R, o = bpy.data.objects['Raw'], bpy.data.objects['Seeker']; nt = R.active_material.node_tree; out = next(n for n in nt.nodes if n.type == 'OUTPUT_MATERIAL')
    if what in ('color', 'orm'):
        tex = next(n for n in nt.nodes if n.type == 'TEX_IMAGE' and n.image.name == what); e = nt.nodes.new('ShaderNodeEmission'); nt.links.new(tex.outputs[0], e.inputs[0]); nt.links.new(e.outputs[0], out.inputs[0])
    img = bpy.data.images.new('bake', 4096, 4096, alpha=False, float_buffer=what == 'normal'); img.colorspace_settings.name = 'sRGB' if what == 'color' else 'Non-Color'
    m = bpy.data.materials.new('T'); m.use_nodes = True; n = m.node_tree.nodes.new('ShaderNodeTexImage'); n.image = img; m.node_tree.nodes.active = n; o.data.materials.clear(); o.data.materials.append(m); o.data.polygons.foreach_set('use_smooth', [True] * len(o.data.polygons))
    only(o); R.select_set(True); b = bpy.context.scene.render.bake; b.use_selected_to_active = True; b.cage_extrusion = 0.35; b.max_ray_distance = 0.9; b.margin = 12; b.margin_type = 'EXTEND'; b.normal_g = 'POS_Y'
    if what == 'ao': bpy.context.scene.world = bpy.data.worlds.new('W'); bpy.context.scene.world.light_settings.distance = 14
    bpy.ops.object.bake(type={'normal': 'NORMAL', 'ao': 'AO'}.get(what, 'EMIT')); img.filepath_raw = str(WORK / f'bake_{what}.png'); img.file_format = 'PNG'; img.save()

def sheet(path, cs='Non-Color'):
    i = bpy.data.images.load(str(path)); i.colorspace_settings.name = cs; a = np.empty(i.size[0] * i.size[1] * 4, np.float32); i.pixels.foreach_get(a); w, h = i.size; bpy.data.images.remove(i); return a.reshape(h, w, 4)
def write(path, a):
    path.parent.mkdir(parents=True, exist_ok=True); h, w = a.shape[:2]; i = bpy.data.images.new('o', w, h, alpha=False); i.colorspace_settings.name = 'Non-Color'; i.pixels.foreach_set(np.clip(a, 0, 1).astype(np.float32).ravel()); i.filepath_raw = str(path); i.file_format = 'PNG'; i.save(); bpy.data.images.remove(i)
def blur(a, n):
    for _ in range(n): a = (a + np.roll(a, 1, 0) + np.roll(a, -1, 0) + np.roll(a, 1, 1) + np.roll(a, -1, 1)) / 5
    return a
def texel(o, p, reach=1.2):
    """Where a point on the sculpt's surface lands in the sheet, plus texels per centimetre there."""
    me = o.data; hit, loc, n, i = o.closest_point_on_mesh(Vector(p)); f = me.polygons[i]; T = np.array([me.vertices[v].co[:] for v in f.vertices]); U = np.array([me.uv_layers[0].data[l].uv[:] for l in f.loop_indices]) * 4096
    A = np.vstack([T.T, np.ones(3) * 1e-3]); w = np.linalg.lstsq(A, np.append(np.array(loc), 1e-3), rcond=None)[0]; e = np.linalg.norm(U[1] - U[0]) / max(np.linalg.norm(T[1] - T[0]), 1e-6); return U.T @ w, e
def paint():
    load('game.blend'); o = bpy.data.objects['Seeker']; c = sheet(WORK / 'bake_color.png'); orm = sheet(WORK / 'bake_orm.png'); ao = blur(sheet(WORK / 'bake_ao.png')[..., 0], 2); n = sheet(WORK / 'bake_normal.png'); empty = c[..., :3].max(2) < .004
    r, g, b = c[..., 0].copy(), c[..., 1].copy(), c[..., 2].copy(); hi = np.maximum(np.maximum(r, g), b); lum = r * .3 + g * .5 + b * .2
    teal = np.clip(ramp(1.15, 1.5, b / np.maximum(r, .02)) * ramp(1.02, 1.2, b / np.maximum(g, .02)) * ramp(.2, .3, hi), 0, 1)[..., None]; c[..., :3] = c[..., :3] * (1 - teal) + np.stack([lum * .42, lum * 1.32, lum * 1.2], 2) * teal
    hair = (ramp(.24, .16, hi) * (b > r))[..., None]; c[..., :3] = c[..., :3] * (1 - hair) + np.stack([lum * 1.12, lum * .98, lum * .88], 2) * hair
    yy, xx = np.mgrid[0:4096, 0:4096]; skin = ramp(1.15, 1.35, r / np.maximum(g, .02)) * ramp(.4, .55, r) * ramp(2.4, 2.0, r / np.maximum(b, .02)) * (orm[..., 1] < .62)
    # Brown irises and neutral whites in place of the generated blue-grey.
    for x in EYES:
        (u, v), k = texel(o, (x, -7.4, EYE_Z)); d = np.hypot(xx - u, yy - v) / k; iris = ramp(.66, .5, d)[..., None]; white = (ramp(1.9, 1.3, d) * (b > r * .96))[..., None]; print('eye', x, round(u), round(v), 'texels/cm', round(k, 1))
        c[..., :3] = c[..., :3] * (1 - white) + np.stack([lum * 1.06, lum, lum * .93], 2) * white; c[..., :3] = c[..., :3] * (1 - iris) + np.clip(np.stack([lum * 1.22, lum * .8, lum * .46], 2), 0, .62) * iris; orm[..., 1] = np.where(d < 1.0, .16, orm[..., 1])
    # The upper lip came out nearly black and read as a moustache.
    (u, v), k = texel(o, LIP); d = np.hypot(xx - u, yy - v) / k; lip = (ramp(3.4, 2.7, d) * ramp(.4, .31, lum) * (r > b))[..., None]; lift = np.stack([.33 + lum * .72, .145 + lum * .52, .12 + lum * .44], 2); c[..., :3] = c[..., :3] * (1 - lip) + lift * lip; print('lip texels', int((lip > .5).sum()))
    c[empty, :3] = (.16, .13, .1); rough = orm[..., 1]; rough = np.where(skin > .5, np.clip(rough + .17, .5, .62), rough); rough = np.where((hi < .22) & (rough > .4), np.clip(rough, .55, 1), rough)
    out = np.ones_like(c); out[..., 0] = np.where(empty, 1, .25 + .75 * np.clip(ao * 1.15, 0, 1)); out[..., 1] = rough; out[..., 2] = np.where(orm[..., 2] > .35, orm[..., 2], 0); n[..., 1] = 1 - n[..., 1]; n[n[..., 2] < .5, :3] = (.5, .5, 1)
    write(OUT / 'T_Seeker_BaseColor.png', c); write(OUT / 'T_Seeker_ORM.png', out); write(OUT / 'T_Seeker_Normal.png', n)
def align(a, b): return Vector(a).rotation_difference(Vector(b)).to_matrix()
def warp_matrices(names, to):
    """One transform per bone: the sculpt's joint frame onto Manny's, stretched along the bone only."""
    hand = {}
    for s in ('_l', '_r'):
        def basis(f): d = (f('middle_01' + s) - f('hand' + s)).normalized(); w = (f('index_01' + s) - f('pinky_01' + s)); w = (w - d * w.dot(d)).normalized(); return Matrix((d, w, d.cross(w))).transposed()
        hand[s] = basis(target) @ basis(source).transposed()
    M = []
    for n in names:
        a, b, A, B = source(n), source(to[n]), target(n), target(to[n]); d, D = b - a, B - A; side = n[-2:]
        if n.startswith(('hand', 'index', 'middle', 'ring', 'pinky', 'thumb')): R = align(hand[side] @ d, D) @ hand[side]
        elif n.startswith('lowerarm'):
            R = align(d, D); q = (R.transposed() @ align(hand[side] @ d, D) @ hand[side]).to_quaternion(); ang = 2 * np.arctan2(Vector((q.x, q.y, q.z)).dot(d.normalized()), q.w); ang = (ang + np.pi) % (2 * np.pi) - np.pi; print(n, 'roll', round(float(np.degrees(ang)))); R = R @ Matrix.Rotation(ang * .5, 3, d)
        elif n.startswith(MID): R = Matrix.Identity(3)
        else: R = align(d, D)
        u = np.array(d.normalized()); k = 1 if n.startswith(MID) else D.length / d.length; L = np.array(R) @ (np.eye(3) + (k - 1) * np.outer(u, u)); M.append((L, np.array(A) - L @ np.array(a)))
    return M
def split_twist(W, names, P):
    """Spreads limb weights over Manny's twist bones, so a turned wrist or hip shares its roll along the limb."""
    names = list(names); cols = [W]
    for s in ('_l', '_r'):
        for limb, end, first, second in (('upperarm', 'lowerarm', 'upperarm_twist_01', 'upperarm_twist_02'), ('lowerarm', 'hand', 'lowerarm_twist_02', 'lowerarm_twist_01'), ('thigh', 'calf', 'thigh_twist_01', 'thigh_twist_02'), ('calf', 'foot', 'calf_twist_02', 'calf_twist_01')):
            A, B = np.array(at(limb + s)), np.array(at(end + s)); d = B - A; t = np.clip((P - A) @ d / (d @ d), 0, 1); j = names.index(limb + s); w = W[:, j].copy(); up = limb in ('upperarm', 'thigh')
            x = [0, .33, .67, 1]; own = np.interp(t, x, [0, 0, 0, 1] if up else [1, 0, 0, 0]); one = np.interp(t, x, [1, 1, 0, 0] if up else [0, 1, 0, 0]); two = np.interp(t, x, [0, 0, 1, 0] if up else [0, 0, 1, 1])
            W[:, j] = w * own; cols += [(w * one)[:, None], (w * two)[:, None]]; names += [first + s, second + s]
    return np.hstack(cols), names
def ramp(a, b, x): t = np.clip((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)

def fit():
    load('game.blend'); o = bpy.data.objects['Seeker']; bpy.data.objects.remove(bpy.data.objects['Raw']); me = o.data; P = points(me); W = np.load(WORK / 'heat.npy'); names = json.loads((WORK / 'heat.json').read_text()); J = {n: j for j, n in enumerate(names)}; E = adjacency(me)
    F = np.array([p.vertices[:] for p in me.polygons]); uv = np.empty(len(me.loops) * 2, np.float32); me.uv_layers[0].data.foreach_get('uv', uv); uv = uv.reshape(-1, 3, 2).mean(1); col = sheet(WORK / 'bake_color.png')[..., :3]; t = np.clip((uv * 4096).astype(int), 0, 4095); fc = np.median(np.stack([col[np.clip(t[:, 1] + dy, 0, 4095), np.clip(t[:, 0] + dx, 0, 4095)] for dx, dy in ((0, 0), (3, 0), (-3, 0), (0, 3), (0, -3))]), 0)
    hi, lo = fc.max(1), fc.min(1); sat = (hi - lo) / np.maximum(hi, 1e-3); C = P[F].mean(1)
    plate = (hi > .68) & (sat < .3) & (C[:, 2] < 148); ochre = (fc[:, 0] > fc[:, 2] * 2.0) & (fc[:, 1] > fc[:, 2] * 1.45) & (hi > .33); skin = (fc[:, 0] > .42) & (fc[:, 0] > fc[:, 1] * 1.22) & (fc[:, 1] < fc[:, 2] * 1.6) & ((C[:, 2] > 150) | (abs(C[:, 0]) > 46))
    def verts(f, share=.5): n = np.bincount(F.ravel(), np.repeat(f.astype(float), 3), len(P)); return n / np.maximum(np.bincount(F.ravel(), minlength=len(P)), 1) > share
    # The head moves as one piece. The scarf rests on the chest and only leans with the neck.
    vs = verts(ochre) & (P[:, 2] > 136) & (P[:, 2] < 153.5 + .75 * np.clip(P[:, 1], 0, 8)) & (abs(P[:, 0]) < 14); s = spread(vs.astype(np.float32)[:, None], E, 6)[:, 0]; neck = [J['neck_01'], J['neck_02'], J['head']]
    h = ramp(152.5, 157, P[:, 2] - .35 * np.clip(P[:, 1] - 4, 0, 9)) * (1 - ramp(.35, .7, s)) * (abs(P[:, 0]) < 12); W *= (1 - h)[:, None]; W[:, neck[2]] += h
    k = ramp(.3, .7, s); give = W[:, neck].sum(1) * k; W[:, neck] *= (1 - k)[:, None]; W[:, J['spine_05']] += give * .78; W[:, neck[0]] += give * .22
    # The hem hangs from the hips and shares the swing of both thighs, so the front opening never tears apart.
    m = ramp(104, 92, P[:, 2]) * (P[:, 2] > 84) * verts(ochre | ((fc[:, 1] > fc[:, 0]) & (C[:, 2] > 90)), .3) * (abs(P[:, 0]) < 25); m = spread(m[:, None].astype(np.float32), E, 4)[:, 0]
    soft = spread(W, E, 24); W = W * (1 - m)[:, None] + soft * m[:, None]; th = [J['thigh_l'], J['thigh_r']]; part = W[:, th].sum(1) * m * .35; W[:, th] *= (1 - m * .35)[:, None]; W[:, J['pelvis']] += part
    # Ceramic does not bend: every plate takes one average weight.
    pv = verts(plate); idx = np.arange(len(P)); e = E[pv[E[:, 0]] & pv[E[:, 1]]]
    while True:
        q = idx.copy(); lowest = np.minimum(q[e[:, 0]], q[e[:, 1]]); np.minimum.at(q, e[:, 0], lowest); np.minimum.at(q, e[:, 1], lowest); q = q[q]
        if (q == idx).all(): break
        idx = q
    ids, n = np.unique(idx[pv], return_counts=True); R = W.copy(); made = 0; hard = np.zeros(len(P), np.float32)
    for i, c in zip(ids, n):
        if c < 60: continue
        g = pv & (idx == i); a = W[g].mean(0); top = a.argmax()
        if names[top].startswith(('thigh', 'calf')) and abs(P[g][:, 2].mean() - 55) < 6: a = np.zeros_like(a); a[J['calf' + names[top][-2:]]] = .6; a[J['thigh' + names[top][-2:]]] = .4
        R[g] = a; hard[g] = 1; made += 1
    R = spread(R, E, 2); R[hard > 0] = np.where(hard[:, None] > 0, R, W)[hard > 0]; W = R; print('plates', made)
    W[W < .004] = 0; W /= W.sum(1, keepdims=True); M = warp_matrices(names, dict(segments())); Q = np.zeros_like(P, dtype=np.float64)
    for j, (L, T) in enumerate(M): Q += W[:, j:j + 1] * (P @ L.T + T)
    print('soles at %.2f, top %.1f, moved at most %.1f cm' % (Q[:, 2].min(), Q[:, 2].max(), np.linalg.norm(Q - P + np.array(SHIFT), axis=1).max())); Q[:, 2] -= Q[:, 2].min() * ramp(12, 2, Q[:, 2]); put(me, Q)
    W, names = split_twist(W, names, Q)
    # Skin gets its own slot; neighbours vote so the border stays clean.
    for _ in range(3): v = np.bincount(F.ravel(), np.repeat(skin.astype(float), 3), len(P)) / np.maximum(np.bincount(F.ravel(), minlength=len(P)), 1); skin = v[F].mean(1) > .5
    me.materials.clear()
    for n in ('M_Seeker_Outfit', 'M_Seeker_Skin'): me.materials.append(bpy.data.materials.get(n) or bpy.data.materials.new(n))
    me.polygons.foreach_set('material_index', skin.astype(np.int32)); me.polygons.foreach_set('use_smooth', [True] * len(F)); me.edges.foreach_set('use_seam', [False] * len(me.edges)); me.update(); print('skin triangles', skin.sum())
    rig = armature(); set_weights(o, W, names); bind(o, rig); o.name = me.name = 'SKM_Seeker'; export(OUT / 'SKM_Seeker.fbx', rig, [o]); save('fitted.blend')

if __name__ == '__main__':
    WORK.mkdir(exist_ok=True, parents=True)
    for stage in args(): t = time.time(); globals()[stage](); print('STAGE', stage, round(time.time() - t, 1), 's')
