"""Makes the other Seekers: one shared body, five sculpted heads and five ways of wearing hair, all on Manny's bones.

blender -b --factory-startup --python scripts/kin_build.py -- [base] [masks] [strand] [mesh]
base    reads the fitted Seeker, parts head from body, takes off the knot, closes the scalp, packs a second UV set     assets/kin/source/base.npz
masks   paints what is hair, brow, lip, eye, freckle, stubble and war paint in that second UV set                       assets/kin/import/T_Kin_*.png
strand  the tiled hair sheets                                                                                          T_Kin_Strand, T_Kin_StrandNormal
mesh    every FBX with its far versions, and kin.json for the importer
Faces, complexions and marks come from the browser game's identity/face.ts and identity/traits.ts. Nobody else gets the first Seeker's own face.
"""
import sys, time; from pathlib import Path; sys.path.insert(0, str(Path(__file__).parent))
from seeker_common import *
from outfit_build import NAMES, J, TRIAL, tree_of, write4
from seeker_body import write, sheet
ART = ROOT / 'assets/kin'; SOURCE, OUT, QA = ART / 'source', ART / 'import', ART / 'qa'; SEEKER = ROOT / 'assets/seeker/import'
N = 2048                                     # second UV set's sheets
CORE = np.array((-.3, 1., 169.))             # inside the skull
def smooth(a, b, x): t = np.clip((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)
def bell(x, at_, w): return np.exp(-((x - at_) / w) ** 2)
unit = lambda v: v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)

# ---------------------------------------------------------------- faces, from identity/face.ts and identity/traits.ts
LIMIT = dict(jaw=.14, chin=.24, chinOut=.0045, length=.07, cheek=.0044, soft=.0055, noseWide=.27, noseLong=.0038, noseOut=.0044, bridge=.0037, mouth=.13, lips=.3, smile=.0024, eyeGap=.0018, eyeSize=.085, eyeTilt=.13, lid=.3, brow=.003, browTilt=.0034, browArch=.0024, browFull=.46, browGap=.0035, ridge=.0022)
FACES = dict(
    Broad=dict(smile=.8, browTilt=-.8, jaw=.45, soft=.7, cheek=.3, noseWide=.9, bridge=-.6, lips=.85, mouth=.6, browFull=.25, brow=.3, eyeGap=.5),
    Long=dict(jaw=-.75, length=.9, cheek=.55, soft=-.6, noseOut=.7, noseLong=.6, noseWide=-.5, bridge=.8, lips=-.6, chin=-.3, browFull=-1, browTilt=-.45, eyeGap=-.5, smile=.1),
    Square=dict(jaw=1, chin=.9, chinOut=.7, soft=-.4, noseWide=.25, bridge=.5, noseOut=.2, lips=-.7, mouth=.4, eyeSize=-.6, lid=.35, ridge=1, brow=-.3, browTilt=-.45, browFull=.65, browArch=-.8, smile=.2),
    Almond=dict(cheek=1, soft=.5, jaw=.35, chin=-.4, length=-.1, bridge=-1, noseOut=-.7, noseWide=.35, eyeTilt=.85, lid=.6, browTilt=-.9, smile=.6, eyeGap=.9, eyeSize=-.2, browArch=-.5, browFull=-.6, brow=.6, lips=.25),
    Heart=dict(jaw=-.75, chin=-.85, length=-.3, cheek=.7, soft=.25, noseWide=-.65, noseLong=-.8, bridge=-.2, eyeSize=1, eyeTilt=.35, lips=.5, mouth=-.4, brow=.8, browArch=.9, browFull=-.85, browTilt=-.65, smile=.5))
MORE = 1.3                                   # this camera stands further off than the browser game's, so each face goes a little further
# Heights on this sculpt (centimetres) against the same landmark on the browser game's (metres): collar, under the chin, chin, mouth, nose, eye, brow, head band.
HERE, THERE = np.array((153.5, 157.4, 158.7, 161.5, 164.7, 168.6, 170.6, 174.)), np.array((1.505, 1.552, 1.567, 1.597, 1.631, 1.6737, 1.691, 1.722)); MID, WIDE, DEEP = -.65, .96, 2.45
EYE = (.0321, 1.6737, -.0612)
def reshape(face, P):
    """Moves space around the sculpt, so lids, lips and both sides of every seam travel together. Nothing above the head band, behind the ears or in the collar moves."""
    f = {k: face.get(k, 0) * v * MORE for k, v in LIMIT.items()}; X = (P[:, 0] - MID) * WIDE / 100; y = np.interp(P[:, 2], HERE, THERE); z = (P[:, 1] + DEEP) / 100; live = (P[:, 2] > HERE[0]) & (P[:, 2] < HERE[-1]) & (z < .03); ax, side = np.abs(X), np.sign(X); S = smooth
    front = 1 - S(-.05, -.022, z); ahead = 1 - S(-.015, .028, z); dx, dy, dz = np.zeros_like(X), np.zeros_like(X), np.zeros_like(X)
    dx += ax * f['jaw'] * S(.016, .046, ax) * S(1.53, 1.565, y) * (1 - S(1.6, 1.655, y)) * ahead
    dy -= np.where(y < 1.66, f['length'] * (1.66 - y) * S(1.505, 1.56, y) * (1 - S(-.03, .03, z)), 0)
    chin = bell(y, 1.567, .018) * front; dx += ax * f['chin'] * chin * (1 - S(.022, .046, ax)); dz -= f['chinOut'] * chin * bell(ax, 0, .024)
    bone = f['cheek'] * bell(ax, .053, .019) * bell(y, 1.649, .0165) * front; dx += bone * .75; dz -= bone * .55
    flesh = f['soft'] * bell(ax, .046, .0185) * bell(y, 1.611, .021) * front; dx += flesh * .7; dz -= flesh * .65
    near = (1 - S(.0185, .03, ax)) * front; dx += ax * f['noseWide'] * near * np.maximum(bell(y, 1.631, .0155), .4 * bell(y, 1.652, .014)); dy -= f['noseLong'] * near * bell(y, 1.631, .0145); dz -= f['noseOut'] * bell(y, 1.634, .0125) * bell(ax, 0, .0125) * front + f['bridge'] * bell(y, 1.657, .0155) * bell(ax, 0, .0115) * front
    dy += f['smile'] * bell(ax, .027, .0105) * bell(y, 1.5985, .012) * front; dx += ax * f['mouth'] * (1 - S(.026, .044, ax)) * bell(y, 1.597, .0175) * front
    fr = y - 1.597; within = (1 - S(.02, .033, ax)) * (1 - S(.0085, .022, np.abs(fr))) * front; dy += fr * f['lips'] * within; dz -= f['lips'] * .0065 * within * S(0, .005, np.abs(fr))
    ex, ey, ez = ax - EYE[0], y - EYE[1], z - EYE[2]; held = (1 - S(.0175, .031, np.hypot(ex, ey * 1.3))) * (1 - S(-.042, -.028, z)); c, s = np.cos(f['eyeTilt']) - 1, np.sin(f['eyeTilt']); z_ = f['eyeSize']
    dx += held * (f['eyeGap'] + ex * (c + z_) - ey * s); dy += held * (ey * (c + z_) + ex * s); dz += held * ez * z_; dy -= held * f['lid'] * np.maximum(ey, 0) * (1 - S(.006, .014, ey))  # no separate lids here, so a heavy lid is a lower upper edge
    t = np.clip((ax - .0145) / .0435, 0, 1); line = np.where(t < .63, 1.687 + .0085 * S(-.35, .63, t), 1.6955 - .004 * (t - .63) / .37); fr = y - line; held = S(.003, .012, ax) * (1 - S(.06, .076, ax)) * np.where(fr < 0, S(-.0125, -.002, fr), 1 - S(.005, .022, fr)) * front
    dy += held * (f['brow'] + f['browTilt'] * (t * 2 - 1) + f['browArch'] * (bell(t, .62, .3) - .35) + fr * f['browFull']); dx += held * f['browGap'] * (1 - t); dz -= held * f['ridge']
    return P + np.stack([side * dx, dz, dy], 1) * 100 * (live * S(HERE[-1], HERE[-1] - 1.2, P[:, 2]) * S(HERE[0], HERE[0] + 1, P[:, 2]))[:, None]
def turned(face, P, Nr):
    """Normals of reshaped space, by the cofactors of its gradient."""
    h = .02; o = reshape(face, P); G = np.stack([(reshape(face, P + np.eye(3)[k] * h) - o) / h for k in range(3)], 1); return o, unit(np.einsum('vij,vj->vi', np.stack([np.cross(G[:, 1], G[:, 2]), np.cross(G[:, 2], G[:, 0]), np.cross(G[:, 0], G[:, 1])], 1).transpose(0, 2, 1), Nr))

# ---------------------------------------------------------------- the sculpt taken apart
def vertex_normals(P, F): n = np.cross(P[F[:, 1]] - P[F[:, 0]], P[F[:, 2]] - P[F[:, 0]]); N_ = np.zeros_like(P); [np.add.at(N_, F[:, k], n) for k in range(3)]; return unit(N_)
def parts_of(F, n):
    """Connected pieces of a triangle list, as a label for each face."""
    L = np.arange(n)
    while True:
        m = L[F].min(1); K = L.copy(); [np.minimum.at(K, F[:, k], m) for k in range(3)]; K = K[K]
        if (K == L).all(): return L[F[:, 0]]
        L = K
def rings(F):
    """Open borders as closed loops of vertices."""
    e = np.sort(np.concatenate([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]), 1); u, c = np.unique(e, axis=0, return_counts=True); near = {}; out = []
    for a, b in u[c == 1]: near.setdefault(a, []).append(b); near.setdefault(b, []).append(a)
    while near:
        a = next(iter(near)); loop = [a]
        while True:
            q = [b for b in near.get(loop[-1], [])]
            if not q: break
            b = q[0]; near[loop[-1]].remove(b); near[b].remove(loop[-1]); [near.pop(v) for v in (loop[-1], b) if v in near and not near[v]]
            if b == a: break
            loop.append(b)
        out.append(loop)
    return sorted(out, key=len, reverse=True)
def scalp_of(tree):
    """Distance from the core to the scalp in every direction, with the opening where the knot grows smoothed over. Rows from -60 to 90 degrees up, columns round from her left."""
    el, az = np.radians(np.arange(-60, 91, 2.)), np.radians(np.arange(0, 360, 2.)); R = np.full((len(el), len(az)), np.nan)
    for i, e in enumerate(el):
        for j, a in enumerate(az): h = tree.ray_cast(Vector(CORE), Vector((np.cos(e) * np.cos(a), np.cos(e) * np.sin(a), np.sin(e))), 40); R[i, j] = h[3] if h[0] else np.nan
    A, E = np.degrees(np.meshgrid(az, el)); hole = (abs(A - 92) < 42) & (abs(E - 4) < 36); low = np.where(hole, np.nan, R); med = np.nanmedian(low[(abs(A - 92) < 62) & (abs(E - 4) < 40)]); bad = np.isnan(R) | (hole & (R > med + 1.1)); bad |= np.roll(bad, 1, 1) | np.roll(bad, -1, 1) | np.roll(bad, 1, 0) | np.roll(bad, -1, 0); Q = np.where(bad, med, R)
    for _ in range(900): Q = np.where(bad, (np.roll(Q, 1, 1) + np.roll(Q, -1, 1) + np.roll(Q, 1, 0) + np.roll(Q, -1, 0)) / 4, Q)
    return Q
def radius(R, d):
    e = np.clip((np.degrees(np.arcsin(np.clip(d[:, 2], -1, 1))) + 60) / 2, 0, len(R) - 1.001); a = np.degrees(np.arctan2(d[:, 1], d[:, 0])) % 360 / 2; i, j = e.astype(int), a.astype(int) % 180; u, v = e - i, a - np.floor(a); k = (j + 1) % 180; return (R[i, j] * (1 - v) + R[i, k] * v) * (1 - u) + (R[i + 1, j] * (1 - v) + R[i + 1, k] * v) * u

def base():
    bpy.ops.wm.open_mainfile(filepath=str(TRIAL / 'fitted.blend')); o = bpy.data.objects['SKM_Seeker']; me = o.data; P = points(me).astype(float); F = np.array([p.vertices[:] for p in me.polygons]); uv = np.empty(len(me.loops) * 2, np.float32); me.uv_layers[0].data.foreach_get('uv', uv); UV = uv.reshape(-1, 3, 2).astype(float); S = np.array([p.material_index for p in me.polygons]); W = np.zeros((len(P), len(NAMES))); g = {x.index: J[x.name] for x in o.vertex_groups}
    for v in me.vertices:
        for x in v.groups: W[v.index, g[x.group]] = x.weight
    W /= W.sum(1, keepdims=True); Nr = vertex_normals(P, F); im = sheet(SEEKER / 'T_Seeker_BaseColor.png')[..., :3].copy(); c_ = UV.mean(1); fc = np.median(np.stack([im[np.clip((c_[:, 1] * 4096).astype(int) + b, 0, 4095), np.clip((c_[:, 0] * 4096).astype(int) + a, 0, 4095)] for a, b in ((0, 0), (3, 0), (-3, 0), (0, 3), (0, -3))]), 0)
    # Head and neck, without the scarf: that is ochre, a deep yellow with hardly any blue, and its rim partly follows the head.
    low = P[F].mean(1)[:, 2] < 161; scarf = (low & (fc[:, 2] < fc[:, 1] * .55) & (fc.max(1) > .2)).astype(float)
    for _ in range(4): v = np.bincount(F.ravel(), np.repeat(scarf, 3), len(P)) / np.maximum(np.bincount(F.ravel(), minlength=len(P)), 1); scarf = (v[F].mean(1) > .5).astype(float)
    head = (W[F][:, :, J['head']].min(1) > .02) & (scarf < .5); lab = parts_of(F[head], len(P)); ids, n = np.unique(lab, return_counts=True); k = np.nonzero(head)[0]; head[k[lab != ids[n.argmax()]]] = False
    R = scalp_of(tree_of(P, F)); d = P - CORE; r = np.linalg.norm(d, axis=1); over = r - radius(R, unit(d)); back = (d[:, 1] > 1) & (abs(d[:, 0]) < 11) & (P[:, 2] > 153); loose = back & (over > .55); q = head & (loose[F].sum(1) >= 2) & (fc.max(1) < .4); lab = parts_of(F[q], len(P)); ids, n = np.unique(lab, return_counts=True); print('loose pieces', sorted(n.tolist(), reverse=True)[:8]); k = np.nonzero(q)[0]; knot = np.zeros(len(F), bool); knot[k[np.isin(lab, ids[n > 100])]] = True
    for _ in range(2): v = np.zeros(len(P), bool); v[F[knot]] = True; knot |= head & v[F].any(1) & (fc.max(1) < .4)  # past the torn edge where it was pressed to the skull
    scalp = head & ~knot; lab = parts_of(F[scalp], len(P)); ids, n = np.unique(lab, return_counts=True); print('scalp pieces', sorted(n.tolist(), reverse=True)[:8]); k = np.nonzero(scalp)[0]; lost = k[lab != ids[n.argmax()]]; knot[lost] = True; scalp[lost] = False
    # Close the scalp where the knot was. New points lie on the smoothed skull, and borrow a clean patch of the sculpt's own hair.
    V, Nv, Wv = [P], [Nr], [W]; G, GU = [], []; total = len(P); collar = None; patch = None
    for loop in rings(F[scalp]):
        c = P[loop].mean(0)
        if np.isin(loop, F[knot]).mean() < .9: collar = (collar or []) + loop; continue  # skin that runs on beneath the scarf stays open, its neighbours are in the body
        dirs = unit(P[loop] - CORE); m = unit(dirs.mean(0)); wide = np.linalg.norm(P[loop] - c, axis=1).max(); steps = max(1, int(round(wide / .45))); rows = [np.array(loop)]; o_ = P[loop] - CORE; ro = np.linalg.norm(o_, axis=1) - radius(R, dirs)
        for s in range(1, steps): t = s / steps; q_ = unit(dirs * (1 - t) + m * t); p = CORE + q_ * (radius(R, q_) + ro * (1 - t) ** 2)[:, None]; V.append(p); Nv.append(q_); Wv.append(np.repeat(W[loop].mean(0)[None], len(p), 0)); rows.append(np.arange(total, total + len(p))); total += len(p)
        V.append((CORE + m * radius(R, m[None])[0])[None]); Nv.append(m[None]); Wv.append(W[loop].mean(0)[None]); tip = total; total += 1; n_ = len(loop); f = []
        for a, b in zip(rows[:-1], rows[1:]): f += [t for i in range(n_) for t in ((a[i], a[(i + 1) % n_], b[(i + 1) % n_]), (a[i], b[(i + 1) % n_], b[i]))]
        f += [(rows[-1][i], rows[-1][(i + 1) % n_], tip) for i in range(n_)]; f = np.array(f); new = np.arange(len(P), total); V_ = np.vstack(V); ring_ = set(loop); e = np.unique(np.sort(np.concatenate([f[:, [0, 1]], f[:, [1, 2]], f[:, [2, 0]]]), 1), axis=0); deg = np.bincount(e.ravel(), minlength=total)
        for _ in range(80): S_ = np.zeros_like(V_); np.add.at(S_, e[:, 0], V_[e[:, 1]]); np.add.at(S_, e[:, 1], V_[e[:, 0]]); V_[new] = S_[new] / deg[new, None]; q_ = unit(V_[new] - CORE); k_ = np.linalg.norm(V_[new] - CORE, axis=1); V_[new] = CORE + q_ * (k_ * .6 + .4 * (radius(R, q_) - .1))[:, None]
        V = [V_]; A = V_[f]; out_ = (np.cross(A[:, 1] - A[:, 0], A[:, 2] - A[:, 0]) @ m).sum(); f = f if out_ > 0 else f[:, ::-1]; G.append(f); print('closed a hole of', n_, 'points,', round(float(wide), 1), 'cm wide at', c.round(1))
    V, Nv, Wv = np.vstack(V), np.vstack(Nv), np.vstack(Wv); G = np.vstack(G); Nv[len(P):] = vertex_normals(V, G)[len(P):]
    # planar texture on the filled part, from the middle of the widest hair chart
    cu = UV[scalp].mean(1); hairy = im[np.clip((cu[:, 1] * 4096).astype(int), 0, 4095), np.clip((cu[:, 0] * 4096).astype(int), 0, 4095)].max(1) < .3; cs = P[F[scalp]].mean(1); pool = np.nonzero(hairy & (cs[:, 2] > 172) & (cs[:, 1] > 0))[0]; clear = [(lambda b: b.size and b.max() < .42 and b.min() > .02)(im[max(int(cu[i, 1] * 4096) - 70, 0):int(cu[i, 1] * 4096) + 70, max(int(cu[i, 0] * 4096) - 70, 0):int(cu[i, 0] * 4096) + 70]) for i in pool]; best = cu[pool[np.nonzero(clear)[0][len(np.nonzero(clear)[0]) // 2]]] if any(clear) else cu[pool[0]]; print('hair patch at', (best * 4096).round(), 'clear', sum(clear)); m = unit(V[G].mean((0, 1)) - CORE); a = unit(np.cross((0, 0, 1.), m)); b = np.cross(m, a); q_ = V[G] - V[G].mean((0, 1)); tri = np.stack([q_ @ a, q_ @ b], 2); GU = best + np.clip(tri * 30.7, -66, 66) / 4096
    # The second UV set: the head's own charts at their own scale, packed alone.
    reset(); H = np.vstack([F[scalp], G]); HU = np.concatenate([UV[scalp], GU]); K = F[knot]; A = np.vstack([H, K]); AU = np.concatenate([HU, UV[knot]]); AU2 = AU.copy(); AU2[len(F[scalp]):len(H)] += 3  # the patch gets a chart of its own
    me = bpy.data.meshes.new('h'); me.from_pydata(V.tolist(), [], A.tolist()); ob = bpy.data.objects.new('h', me); bpy.context.scene.collection.objects.link(ob); l = me.uv_layers.new(name='a'); l.data.foreach_set('uv', AU2.astype(np.float32).ravel()); bpy.context.view_layer.objects.active = ob; ob.select_set(True); bpy.ops.object.mode_set(mode='EDIT'); bpy.ops.mesh.select_all(action='SELECT'); bpy.ops.uv.select_all(action='SELECT'); bpy.ops.uv.average_islands_scale(); bpy.ops.uv.pack_islands(rotate=True, scale=True, margin_method='ADD', margin=.0022, shape_method='CONCAVE'); bpy.ops.object.mode_set(mode='OBJECT'); u = np.empty(len(me.loops) * 2, np.float32); me.uv_layers[0].data.foreach_get('uv', u); U2 = u.reshape(-1, 3, 2); T = V[A]; area3 = np.linalg.norm(np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]), axis=1).sum(); e1, e2 = U2[:, 1] - U2[:, 0], U2[:, 2] - U2[:, 0]; area2 = abs(e1[:, 0] * e2[:, 1] - e1[:, 1] * e2[:, 0]).sum(); print('second UV set', U2.min((0, 1)), U2.max((0, 1)), round(float(N * np.sqrt(area2 / area3)), 1), 'pixels to a centimetre, filled', round(float(area2 / 2), 2))
    body = ~head; SOURCE.mkdir(parents=True, exist_ok=True); np.savez_compressed(SOURCE / 'base.npz', V=V.astype(np.float32), N=Nv.astype(np.float32), W=Wv.astype(np.float32), H=H, HU=HU.astype(np.float32), H2=U2[:len(H)], K=K, KU=UV[knot].astype(np.float32), K2=U2[len(H):], B=F[body], BU=UV[body].astype(np.float32), BS=S[body], R=R, root=V[G].mean((0, 1))); print('head', len(H), 'knot', len(K), 'body', body.sum(), 'collar', len(collar or []), 'root', V[G].mean((0, 1)).round(1))
def load(): d = np.load(SOURCE / 'base.npz'); return {k: d[k].astype(float) if d[k].dtype.kind == 'f' else d[k] for k in d.files}

# ---------------------------------------------------------------- what is what on the head
def texels(d, pad=5):
    """Place, colour and kind of every pixel of the second UV set. Each triangle spills a little over its edge, so nothing bleeds in from beyond."""
    V, A, U0, U2 = d['V'], np.vstack([d['H'], d['K']]), np.vstack([d['HU'], d['KU']]), np.vstack([d['H2'], d['K2']]) * N; X = np.full((N, N, 3), np.nan, np.float32); T = np.zeros((N, N, 2), np.float32); D = np.full((N, N), 1e9, np.float32); K = np.zeros((N, N), bool); first = len(d['H'])
    for i, (u, w, p) in enumerate(zip(U2, U0, V[A])):
        x0, y0 = np.maximum(np.floor(u.min(0)).astype(int) - pad, 0); x1, y1 = np.minimum(np.ceil(u.max(0)).astype(int) + pad, N); gx, gy = np.meshgrid(np.arange(x0, x1) + .5, np.arange(y0, y1) + .5); a, b = u[1] - u[0], u[2] - u[0]; det = a[0] * b[1] - a[1] * b[0]
        if abs(det) < 1e-9: continue
        qx, qy = gx - u[0, 0], gy - u[0, 1]; s = (qx * b[1] - qy * b[0]) / det; t = (a[0] * qy - a[1] * qx) / det; out = np.maximum(0, np.maximum(-np.minimum(s, t), s + t - 1)) * max(np.abs(a).max(), np.abs(b).max(), 1); m = out < np.minimum(D[y0:y1, x0:x1], pad)
        if not m.any(): continue
        s, t = np.clip(s, -.3, 1.3)[m], np.clip(t, -.3, 1.3)[m]; D[y0:y1, x0:x1][m] = out[m]; X[y0:y1, x0:x1][m] = p[0] + s[:, None] * (p[1] - p[0]) + t[:, None] * (p[2] - p[0]); T[y0:y1, x0:x1][m] = w[0] + s[:, None] * (w[1] - w[0]) + t[:, None] * (w[2] - w[0]); K[y0:y1, x0:x1][m] = i >= first
    im = sheet(SEEKER / 'T_Seeker_BaseColor.png')[..., :3].copy(); q = np.clip(T * 4096 - .5, 0, 4094.99); i = q.astype(int); f = (q - i)[..., None]; C = (im[i[..., 1], i[..., 0]] * (1 - f[..., 0, :]) + im[i[..., 1], i[..., 0] + 1] * f[..., 0, :]) * (1 - f[..., 1, :]) + (im[i[..., 1] + 1, i[..., 0]] * (1 - f[..., 0, :]) + im[i[..., 1] + 1, i[..., 0] + 1] * f[..., 0, :]) * f[..., 1, :]
    return X, np.where(C < .04045, C / 12.92, ((C + .055) / 1.055) ** 2.4).astype(np.float32), D < 1e8, K
LUM = np.array((.3, .6, .1), np.float32)
EYES = [((-5.55, 168.57), (-2.55, 168.40), .56, .50, (-3.98, 168.56)), ((1.10, 168.27), (3.88, 168.66), .62, .44, (2.62, 168.52))]  # corners, rise and fall of the lids, pupil
IRIS = .60
# Pigment pressed on by thumb, as strokes between two points of the browser game's face: x to her right, height, half width. The last is an old scar, not paint.
MARKS = [[(-.05, 1.652, -.034, 1.6475, .0024), (-.046, 1.644, -.034, 1.6405, .002)], [(-.0035, 1.5795, -.0035, 1.5635, .0024), (.0035, 1.5795, .0035, 1.5635, .002)], [(.03, 1.643, .05, 1.654, .0024), (.034, 1.6365, .053, 1.647, .002)], [(.0425, 1.707, .0405, 1.6885, .0011), (.0435, 1.661, .0375, 1.638, .0012)]]
def noise(x, y, seed=0):
    h = lambda i, j: np.modf(np.abs(np.sin(i * 127.1 + j * 311.7 + seed * 17.3) * 43758.5453))[0]; i, j = np.floor(x), np.floor(y); u, v = x - i, y - j; u, v = u * u * (3 - 2 * u), v * v * (3 - 2 * v); return (h(i, j) * (1 - u) + h(i + 1, j) * u) * (1 - v) + (h(i, j + 1) * (1 - u) + h(i + 1, j + 1) * u) * v
def spots(x, y):
    h = lambda i, j: np.modf(np.abs(np.sin(i * 127.1 + j * 311.7) * 43758.5453))[0]; i, j = np.floor(x), np.floor(y); s = h(i, j); return smooth(0, 1, 1 - (np.hypot(x - i - .3 - .4 * s, y - j - .3 - .4 * h(i + 17, j + 17)) - .04) / (.08 + .16 * s)) * s * s
def masks():
    d = load(); X, C, live, knot = texels(d); V = np.nan_to_num(X); x, yd, z = V[..., 0], V[..., 1], V[..., 2]; L = C @ LUM; ox = (x - MID) * WIDE / 100; ax = np.abs(ox); y = np.interp(z, HERE, THERE); zo = (yd + DEEP) / 100; front = 1 - smooth(-.05, -.035, zo); ground = np.median(C[live & (front > .9) & (ax < .045) & (y > 1.61) & (y < 1.66) & (L > .12)], 0); Ls = float(ground @ LUM)
    far = unit(V - CORE); over = np.linalg.norm(V - CORE, axis=-1) - radius(d['R'], far.reshape(-1, 3)).reshape(N, N); ear = smooth(.25, .5, over) * (np.abs(x - MID) > 6.3) * (z > 162.5) * (z < 171.3) * (yd > -5) * (yd < 4.5) * ~knot; ear = np.maximum(ear, (np.hypot((yd - .2 + .12 * (z - 167.1)) / 2.7, (z - 167.1) / 3.6) < 1) * (np.abs(x - MID) > 5.8) * ~knot * np.maximum(smooth(.1, .3, over), smooth(Ls * .22, Ls * .4, L))); oval = np.hypot((x - MID) / 6.3, (z - 167.2) / np.where(z > 167.2, 9.2, 12.5)); field = smooth(.9, 1.03, oval) + (yd > -1.5); field = np.clip(field, 0, 1) * (1 - ear) * np.maximum(smooth(163.5, 165, z), smooth(2, 3.2, yd))
    strands = live & (field > .9) & (L < .06) & (z > 165); Lh = float(np.median(L[strands])); cover = np.clip((Ls * .62 - L) / (Ls * .62 - Lh * 1.6), 0, 1); hair = cover * field; crown = smooth(1.5, 3, yd) * smooth(160.2, 161.2, z) * (1 - ear); hair = np.maximum(np.maximum(hair, crown), knot)
    t = np.clip((ax - .0145) / .0435, 0, 1); line = np.where(t < .63, 1.687 + .0085 * smooth(-.35, .63, t), 1.6955 - .004 * (t - .63) / .37); brow = np.clip((Ls * .78 - L) / (Ls * .55), 0, 1) * smooth(.006, .011, ax) * (1 - smooth(.060, .066, ax)) * smooth(-.0105, -.006, y - line) * (1 - smooth(.008, .013, y - line)) * front * (1 - hair)
    code = np.zeros((N, N)); eye = np.zeros((N, N))
    for (xa, za), (xb, zb), up, down, (px, pz) in EYES:
        s = np.clip((x - xa) / (xb - xa), 0, 1); m = za + (zb - za) * s; arch = np.maximum(np.sin(np.pi * s), 0) ** .75; e = smooth(-.03, .03, np.minimum(m + up * arch - z, z - m + down * arch)) * (x > xa) * (x < xb) * (yd < -7); r_ = np.hypot(x - px, z - pz) / IRIS; code = np.where(e > 0, e * np.where(r_ < 1, .5 + .5 * (1 - r_), .3), code); eye = np.maximum(eye, e)
    s = np.clip((x - MID) / 2.95, -1, 1); arch = np.maximum(1 - s * s, 0); lip = smooth(-.10, .10, np.minimum(161.5 + .95 * arch ** .8 - .12 * np.exp(-(s / .12) ** 2) - z, z - 161.5 + 1.15 * arch ** .75)) * (np.abs(s) < 1) * front * np.maximum(smooth(ground[1] / ground[0] * .93, ground[1] / ground[0] * .8, C[..., 1] / np.maximum(C[..., 0], 1e-3)), smooth(Ls * .75, Ls * .5, L))
    where = (1 - smooth(.03, .062, ax)) * smooth(1.612, 1.64, y) * (1 - smooth(1.655, 1.668, y)) + .35 * smooth(1.698, 1.706, y); u = ox - .35 * zo * np.sign(ox); freckle = np.minimum(1, (spots(u * 290, y * 290) + .8 * spots(y * 410 + 31, u * 410 + 31)) * where * front * 1.5) * (1 - eye) * (1 - smooth(.05, .5, hair))
    cut = smooth(173.6, 170.6, z + .6 * smooth(4, 9, yd)) * hair * ~knot * (oval > .9)
    jaw = smooth(1.638, 1.615, y + .35 * np.maximum(ax - .03, 0) - .55 * np.maximum(ax - .052, 0)) * smooth(.0235, .036, ax + np.maximum(1.583 - y, 0) * 1.2) * smooth(1.530, 1.548, y); tache = smooth(1.6025, 1.606, y) * (1 - smooth(1.6165, 1.6225, y)) * (1 - smooth(.026, .034, ax)) * (.35 + .65 * smooth(.002, .007, ax)); goatee = smooth(1.588, 1.580, y) * smooth(1.535, 1.55, y) * (1 - smooth(.026, .04, ax)); grow = np.maximum(np.maximum(jaw, tache), goatee) * (1 - smooth(.02, .034, zo)) * (1 - lip) * (1 - ear) * (1 - hair); fuzz = .5 + .7 * noise(x * 15 + yd * 9, z * 15 - yd * 9, 2); beard = np.clip(grow * fuzz, 0, 1)
    flat = np.clip(ear * smooth(Ls * .45, Ls * .2, L) + smooth(.0485, .0535, ax) * (1 - smooth(.062, .066, ax)) * smooth(1.679, 1.683, y) * (1 - smooth(1.7, 1.704, y)) * front * .0 + smooth(.80, .95, oval) * (yd < 0) * (z > 165.5) * (1 - ear) * smooth(1.702, 1.712, y + .5 * np.maximum(ax - .05, 0)), 0, 1)
    M = np.zeros((4, N, N)); rx = -ox
    for k, lines in enumerate(MARKS):
        for a, b, c, e, w in lines: s = np.clip(((rx - a) * (c - a) + (y - b) * (e - b)) / ((c - a) ** 2 + (e - b) ** 2), 0, 1); rag = noise(rx * 900, y * 900) * .0007 + noise(rx * 260, y * 260, 1) * .0007; M[k] = np.maximum(M[k], smooth(.0004, -.0004, np.hypot(rx - a - (c - a) * s, y - b - (e - b) * s) + rag - w * 1.7 * (1 - .45 * s)) * front)
    M *= 1 - eye; OUT.mkdir(parents=True, exist_ok=True); z_ = lambda *c: np.dstack([np.where(live, q, 0) for q in c]); write4(OUT / 'T_Kin_Features.png', z_(hair, brow, lip, code)); write4(OUT / 'T_Kin_Growth.png', z_(freckle, cut, beard, flat)); write4(OUT / 'T_Kin_Paint.png', z_(*M)); Ll = float(np.median(L[live & (lip > .9)])); tone = dict(skin=ground.tolist(), hair=Lh, lip=Ll); (SOURCE / 'tone.json').write_text(json.dumps(tone)); np.savez_compressed(SOURCE / 'texels.npz', C=(np.clip(C, 0, 1) ** .5 * 65535).astype(np.uint16), live=live); print('tone', tone)

# ---------------------------------------------------------------- hair
TILE = 5.                                    # centimetres to one repeat of the hair sheets
def strand():
    """R straight fibre, G tight curl, B slow mottle, A depth between curls. Slopes: fibre in R and G, curl in B and A."""
    n = 1024; rng = np.random.default_rng(9); fy, fx = np.meshgrid(np.fft.fftfreq(n) * n, np.fft.fftfreq(n) * n, indexing='ij')
    def band(sx, sy, lo): a = np.fft.ifft2(np.fft.fft2(rng.standard_normal((n, n))) * np.exp(-(fx / sx) ** 2 - (fy / sy) ** 2) * (1 - np.exp(-(fx ** 2 + fy ** 2) / lo ** 2))).real; return a / a.std()
    fibre = band(3, 75, 12) * .8 + band(2, 160, 40) * .5; fold = lambda a, w: np.exp(-(a / w) ** 2); a, b = band(17, 17, 9), band(30, 30, 16); curl = 1.5 * fold(a, .34) + fold(b, .3) - .9 + band(70, 70, 30) * .22  # strands are the zero lines of smooth noise, which wander and close like coils
    deep = np.clip(.15 + .75 * fold(a, .6) + .35 * fold(b, .5), 0, 1); q = lambda a: .5 + .5 * np.tanh(a * .8); gx, gy = (lambda a: np.roll(a, -1, 1) - np.roll(a, 1, 1)), (lambda a: np.roll(a, -1, 0) - np.roll(a, 1, 0)); e = lambda a, k: np.clip(.5 + k * a, 0, 1)
    OUT.mkdir(parents=True, exist_ok=True); write4(OUT / 'T_Kin_Strand.png', np.dstack([q(fibre), q(curl), q(band(7, 7, 2)), deep])); write4(OUT / 'T_Kin_StrandSlope.png', np.dstack([e(-gx(fibre), .8), e(-gy(fibre), .5), e(-gx(curl), 3.), e(-gy(curl), 3.)]))

class Lock:
    """A piece of hair under construction. Texture runs in tiles along the hair, the second set holds shade and tie, the third says how curly and how closely clipped."""
    def __init__(s, curl=0): s.V, s.F, s.U, s.A, s.n, s.curl = [], [], [], [], 0, curl
    def add(s, V, F, U, shade=None, tie=0):
        V = np.asarray(V, float); F = np.asarray(F); shade = np.ones(len(V)) if shade is None else shade; s.V.append(V); s.F.append(F + s.n); s.U.append(U); s.A.append(np.stack([shade[F], np.full(F.shape, 1. - tie)], 2)); s.n += len(V)
    def tube(s, path, r, sides=10, tie=0, shade=1., twist=0., lobes=0):
        P = np.array(path, float); n = len(P); r = np.broadcast_to(r, n); T = unit(np.gradient(P, axis=0)); A = np.zeros_like(P); a = np.array((.2, .1, 1.));
        for i in range(n): a = a - T[i] * (a @ T[i]); a /= np.linalg.norm(a); A[i] = a
        B = np.cross(T, A); th = np.arange(sides + 1) * 2 * np.pi / sides; along = np.append(0, np.cumsum(np.linalg.norm(np.diff(P, axis=0), axis=1))); ang = th[None] + along[:, None] * twist; k = 1 + (.16 * np.cos(lobes * th)[None] if lobes else 0); G = P[:, None] + r[:, None, None] * (k * np.ones((n, 1)))[..., None] * (A[:, None] * np.cos(ang)[..., None] + B[:, None] * np.sin(ang)[..., None]); i, j = np.mgrid[0:n - 1, 0:sides]; q = lambda a, b: a * (sides + 1) + b; f = np.stack([np.stack([q(i, j), q(i, j + 1), q(i + 1, j + 1)], -1), np.stack([q(i, j), q(i + 1, j + 1), q(i + 1, j)], -1)], 2).reshape(-1, 3)
        uv = np.stack([np.repeat(np.round(2 * np.pi * r.max() / TILE * 4) / 4 * np.arange(sides + 1)[None] / sides, n, 0), np.repeat(along[:, None] / TILE, sides + 1, 1)], 2).reshape(-1, 2); sh = np.full(G.shape[:2], shade) * (1 - .45 * smooth(.2, -1, np.cos(lobes * th))[None] if lobes else 1)
        # One closed skin with capped ends: only texture coordinates break along the seam, so the far versions can simplify across it.
        w = lambda k: k // (sides + 1) * sides + k % (sides + 1) % sides; m = np.arange(sides); e = n * sides; z = (n - 1) * sides; caps = [np.stack([(m + 1) % sides, m, np.full(sides, e)], 1), np.stack([z + m, z + (m + 1) % sides, np.full(sides, e + 1)], 1)]
        s.add(np.vstack([G[:, :-1].reshape(-1, 3), P[0], P[-1]]), np.vstack([w(f), *caps]), np.concatenate([uv[f], np.full((2 * sides, 3, 2), .5)]), np.concatenate([sh[:, :-1].ravel(), [shade * .8] * 2]), tie)
    def blob(s, V, F, shade): T = V[F]; n = np.abs(np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0])); k = n.argmax(1); o = np.array([(1, 2), (0, 2), (0, 1)])[k]; s.add(V, F, np.stack([np.take_along_axis(T, np.repeat(o[:, :1, None], 3, 1), 2)[..., 0], np.take_along_axis(T, np.repeat(o[:, 1:, None], 3, 1), 2)[..., 0]], 2) / TILE, shade)
    def done(s): V, F = np.vstack(s.V), np.vstack(s.F); return dict(V=V, F=F, uv=[np.vstack(s.U), np.vstack(s.A), np.full((len(F), 3, 2), (float(s.curl), 0.))])
def hairdo(d):
    R = d['R']; back = unit(np.array((.045, .998, -.02))); g = CORE + back * radius(R, back[None])[0]; up = np.array((0, 0, 1.)); side = np.cross(up, back); out = {}; print('hair gathers at', g.round(1))
    ring = lambda c, n, u, w, r: [c + (u * np.cos(a) + w * np.sin(a)) * r for a in np.linspace(0, 2 * np.pi, n)]
    # A round puff at the back of the head, tied off below the crown's band.
    q = Lock(1); bpy.ops.mesh.primitive_ico_sphere_add(subdivisions=5, radius=1); o = bpy.context.object; V = points(o.data).astype(float); F = np.array([p.vertices[:] for p in o.data.polygons]); bpy.data.objects.remove(o); lump = sum(k * np.sin(V @ a * f + p_) for k, a, f, p_ in ((.045, (1, .3, .5), 5, 0), (.04, (-.4, 1, .6), 7, 2), (.035, (.5, -.7, 1), 9, 4), (.02, (1, 1, -1), 17, 1))); c = g + back * 2.9 + np.array((0, 0, .1)); V = V * (1 + lump)[:, None] * (4.5, 3.6, 4.1); nearer = smooth(-.9, .1, (V @ back) / 3.6); q.blob(c + V, F, .45 + .55 * nearer); q.tube(ring(g + back * .25, 29, side, up, 2.3), .42, 8, tie=1); out['Puff'] = q.done()
    # One rope of hair wound flat, with two bone pins.
    q = Lock(); t = np.linspace(0, 1, 76); a = t * 2.35 * 2 * np.pi + 2.2; r_ = 3.25 - 2.75 * t ** .9; path = g + back * (.75 + 1.9 * t ** 1.3)[:, None] + (side * np.cos(a)[:, None] + up * np.sin(a)[:, None]) * r_[:, None]; q.tube(path, 1.18 - .32 * t, 14, twist=.9, lobes=3); m = g + back * 1.35
    for s_ in (1, -1): v = unit(side * s_ * .9 + up * .42); q.tube([m - v * 4.9, m - v * 2, m + v * 2, m + v * 5.1], [.1, .2, .2, .26], 7, tie=1)
    out['Coil'] = q.done()
    # A short plait, ending above the scarf.
    q = Lock(); keys = np.array([g + back * .2 + up * .9, g + back * 1.9 + up * .3, g + back * 2.7 - up * 2.2, g + back * 2.3 - up * 5.2 - side * .3, g + back * 1.9 - up * 8.0 - side * .6]); s_ = np.linspace(0, 4, 64); i = np.clip(s_.astype(int), 0, 3); f = (s_ - i)[:, None]; K = np.vstack([2 * keys[0] - keys[1], keys, 2 * keys[-1] - keys[-2]]); C_ = .5 * (2 * K[i + 1] + (K[i + 2] - K[i]) * f + (2 * K[i] - 5 * K[i + 1] + 4 * K[i + 2] - K[i + 3]) * f ** 2 + (3 * K[i + 1] - K[i] - 3 * K[i + 2] + K[i + 3]) * f ** 3); T = unit(np.gradient(C_, axis=0)); X = np.repeat(side[None], 64, 0); Y = np.cross(T, X); w = np.interp(s_, (0, .8, 4), (1.15, 1.25, .8))
    for k in range(3): a = s_ / 4 * 3.1 * 2 * np.pi + k * 2 * np.pi / 3; q.tube(C_ + X * (np.sin(a) * w * .95)[:, None] + Y * (np.sin(2 * a) * w * .42)[:, None], w * .74, 9)
    e, v = C_[-1], T[-1]; u = unit(np.cross(v, (1., .2, 0))); [q.tube(ring(e + v * (.15 + .34 * k), 19, u, np.cross(v, u), .78), .24, 7, tie=1) for k in range(3)]; q.tube([e + v * h for h in (.3, 1.2, 2.0, 2.7)], [.7, .82, .6, .1], 10); out['Plait'] = q.done()
    # Towards the hairline, the sides and the nape it fades into stubble.
    # Cropped close: an even cap of curls over the sculpt's combed hair, sinking beneath the skin at the hairline.
    el, az = np.radians(np.arange(-58, 91, 2.25)), np.radians(np.arange(0, 360, 2.25)); E, A = np.meshgrid(el, az, indexing='ij'); D = np.stack([np.cos(E) * np.cos(A), np.cos(E) * np.sin(A), np.sin(E)], -1).reshape(-1, 3); Q = R.copy()
    Q = np.max([np.roll(Q, k, 1) for k in (-2, -1, 0, 1, 2)], 0); Q = np.max([Q, np.vstack([Q[1:], Q[-1:]]), np.vstack([Q[:1], Q[:-1]])], 0)
    for _ in range(30): Q = (np.roll(Q, 1, 1) + np.roll(Q, -1, 1) + Q * 2 + np.vstack([Q[:1], Q[:-1]]) + np.vstack([Q[1:], Q[-1:]])) / 6
    p = CORE + D * np.maximum(radius(Q, D), radius(R, D))[:, None]; z = p[:, 2]; oval = np.hypot((p[:, 0] - MID) / 6.3, (z - 167.2) / np.where(z > 167.2, 9.2, 12.5)); line = np.where(p[:, 1] > -1.5, 9, (oval - 1.05) * 6.5); ear = np.where(abs(p[:, 0]) > 5, (np.hypot((p[:, 1] - .2 + .12 * (z - 167.1)) / 2.7, (z - 167.1) / 3.6) - 1.06) * 3, 9); low = z - np.interp(p[:, 1], (-3.5, -1.5, .3, 2.5, 5), (171., 168.6, 166.6, 161.5, 160.3)); short = smooth(3.2, -2.2, z - np.interp(p[:, 1], (-4, 0, 3, 6, 9), (172.5, 171.5, 169.5, 167.6, 167.0))); edge = np.minimum(np.minimum(line, ear), low); Q[-4:] = Q[-5].mean(); real = radius(R, D); inner = smooth(.1, 1.7, edge); p = CORE + D * (real + (radius(Q, D) + .36 - .08 * short - real) * inner - .45 * (1 - smooth(-.5, .7, edge)))[:, None]; n = len(az); i, j = np.mgrid[0:len(el) - 1, 0:n]; F = np.stack([np.stack([i * n + j, i * n + (j + 1) % n, (i + 1) * n + (j + 1) % n], -1), np.stack([i * n + j, (i + 1) * n + (j + 1) % n, (i + 1) * n + j], -1)], 2).reshape(-1, 3); F = F[(edge[F] > -.3).any(1)]; F = F[np.linalg.norm(np.cross(p[F[:, 1]] - p[F[:, 0]], p[F[:, 2]] - p[F[:, 0]]), axis=1) > 1e-6]; use, F = np.unique(F, return_inverse=True); q = Lock(1); q.blob(p[use], F.reshape(-1, 3), np.ones(len(use))); out['Crop'] = q.done(); fade = np.maximum(short * .62, .8 * (1 - smooth(.1, .9, edge)))[use]; out['Crop']['uv'][2][..., 1] = fade[F.reshape(-1, 3)]
    for v in out.values(): v['N'] = None; v['W'] = np.eye(len(NAMES))[np.full(len(v['V']), J['head'])]; v['mat'] = np.zeros(len(v['F']), int); v['slots'] = ['M_KinHair']
    use, F = np.unique(d['K'], return_inverse=True); out['Knot'] = dict(V=d['V'][use], N=d['N'][use], W=d['W'][use], F=F.reshape(-1, 3), uv=[d['KU'], d['K2']], mat=np.zeros(len(F.reshape(-1, 3)), int), slots=['M_KinHead']); return out
def heads(d):
    use, F = np.unique(d['H'], return_inverse=True); F = F.reshape(-1, 3); out = {}; rim = np.array([i for l in rings(F) for i in l]); P = d['V'][use]; away = np.min([np.linalg.norm(P - p, axis=1) for p in P[rim]], 0)  # the border to the body never moves
    for name, face in FACES.items(): V, Nr = turned(face, d['V'][use], d['N'][use]); k = smooth(.0, 2.2, away)[:, None]; V, Nr = d['V'][use] * (1 - k) + V * k, unit(d['N'][use] * (1 - k) + Nr * k); out[name] = dict(V=V, N=Nr, W=d['W'][use], F=F, uv=[d['HU'], d['H2']], mat=np.zeros(len(F), int), slots=['M_KinHead'])
    return out
def body(d): use, F = np.unique(d['B'], return_inverse=True); return dict(V=d['V'][use], N=d['N'][use], W=d['W'][use], F=F.reshape(-1, 3), uv=[d['BU']], mat=d['BS'].astype(int), slots=['M_Seeker_Outfit', 'M_KinSkin'])

# ---------------------------------------------------------------- meshes
UVS = ('UV', 'Second', 'Third')
def object_(name, m):
    me = bpy.data.meshes.new(name); me.from_pydata(m['V'].tolist(), [], m['F'].tolist()); o = bpy.data.objects.new(name, me); bpy.context.scene.collection.objects.link(o); me.polygons.foreach_set('use_smooth', np.ones(len(me.polygons), bool)); me.polygons.foreach_set('material_index', m['mat'].astype(np.int32)); [me.materials.append(bpy.data.materials.get(s) or bpy.data.materials.new(s)) for s in m['slots']]
    for n, u in zip(UVS, m['uv']): me.uv_layers.new(name=n).data.foreach_set('uv', np.asarray(u, np.float32).ravel())
    if m['N'] is not None: me.normals_split_custom_set_from_vertices(m['N'].tolist())
    me.update(); return o
def lighter(name, m, share):
    """Fewer triangles by collapsing edges. Open edges stay point for point, so a head still meets the body whatever level each one draws."""
    e = np.sort(np.concatenate([m['F'][:, [0, 1]], m['F'][:, [1, 2]], m['F'][:, [2, 0]]]), 1); u, c = np.unique(e, axis=0, return_counts=True); rim = np.zeros(len(m['V']), bool); rim[u[c == 1]] = True; q = dict(m, N=None); o = object_(name + '_x', q); names = np.nonzero(m['W'].max(0) > 0)[0]; set_weights(o, m['W'][:, names], [NAMES[j] for j in names]); g = o.vertex_groups.new(name='free'); g.add(np.nonzero(~rim)[0].tolist(), 1, 'REPLACE'); bpy.context.view_layer.objects.active = o; x = o.modifiers.new('d', 'DECIMATE'); x.ratio = share; x.vertex_group = 'free'; x.vertex_group_factor = 10; x.use_collapse_triangulate = True; dep = bpy.context.evaluated_depsgraph_get(); me = bpy.data.meshes.new_from_object(o.evaluated_get(dep)); V = points(me).astype(float); F = np.array([p.vertices[:] for p in me.polygons]); W = np.zeros((len(V), len(NAMES))); back = {k.index: J.get(k.name) for k in o.vertex_groups}
    for v in me.vertices:
        for k in v.groups:
            if back[k.group] is not None: W[v.index, back[k.group]] = k.weight
    uv = []
    for l in me.uv_layers: a = np.empty(len(me.loops) * 2, np.float32); l.data.foreach_get('uv', a); uv.append(a.reshape(-1, 3, 2))
    Nr = None
    if m['N'] is not None:
        t = tree_of(m['V'], m['F']); Nr = np.empty_like(V)
        for i, p in enumerate(V):
            h, _, f, _ = t.find_nearest(Vector(p)); a, b, c_ = m['V'][m['F'][f]]; A = np.stack([a, b, c_], 1); w = np.clip(np.linalg.lstsq(np.vstack([A, np.ones(3) * 1e2]), np.append(np.array(h), 1e2), rcond=None)[0], 0, 1); Nr[i] = w @ m['N'][m['F'][f]]
        Nr = unit(Nr)
    mat = np.array([p.material_index for p in me.polygons]); bpy.data.objects.remove(o); lost = rim.sum() - sum(1 for p in m['V'][rim] if np.linalg.norm(V - p, axis=1).min() < 1e-3); return dict(m, V=V, F=F, N=Nr, W=W / W.sum(1, keepdims=True), uv=uv, mat=mat), int(lost)
LEVELS = dict(body=(1, .34, .12), head=(1, .36, .12), hair=(1, .45, .2))
def mesh():
    d = load(); reset(); sets = dict(SKM_KinBody=('body', body(d)), **{'SKM_KinHead_' + k: ('head', v) for k, v in heads(d).items()}, **{'SKM_KinHair_' + k: ('hair', v) for k, v in hairdo(d).items()}); table = dict(tone=json.loads((SOURCE / 'tone.json').read_text()), tile=TILE, meshes={}); OUT.mkdir(parents=True, exist_ok=True)
    for name, (kind, m) in sets.items():
        levels = []
        for k, share in enumerate(LEVELS[kind]):
            reset(); q, lost = (m, 0) if share == 1 else lighter(name, m, share); file = name + (f'_LOD{k}' if k else ''); reset(); o = object_(file, q); used = np.nonzero(q['W'].max(0) > 0)[0]; set_weights(o, q['W'][:, used], [NAMES[j] for j in used]); rig = armature(); bind(o, rig); export(OUT / f'{file}.fbx', rig, [o]); levels.append(dict(file=file, triangles=len(q['F']), box=[q['V'].min(0).round(2).tolist(), q['V'].max(0).round(2).tolist()])); print('MESH', file, len(q['V']), 'vertices', len(q['F']), 'triangles, rim points lost', lost)
        table['meshes'][name] = dict(slots=m['slots'], levels=levels)
    (OUT / 'kin.json').write_text(json.dumps(table, indent=1))

if __name__ == '__main__':
    for stage in args(): t = time.time(); globals()[stage](); print('STAGE', stage, round(time.time() - t, 1), 's')
