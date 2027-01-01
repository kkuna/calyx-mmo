"""Cuts the salvor's helm and pauldrons out of one generated bust, fits them to the Seeker and writes what salvor_import.py reads.

blender -b --factory-startup --disable-autoexec --python scripts/salvor_build.py [-- fast]
  in    assets/salvor/work/salvor.glb    (the raw download, decoded with assets/hound/decode.mjs; stays off Git)
  out   assets/salvor/import/            SKM_*.fbx with two lower levels, T_Salvor_*.png, salvor.json
  fast  geometry only, keeps the textures already written. Use it after moving a piece.

Scene space is the wardrobe's: centimetres, +X her left, facing -Y, Z up. art/armor-looks.md explains the choices.
"""
import json, os, sys; from pathlib import Path; sys.path.insert(0, str(Path(__file__).parent))
import bpy, bmesh
os.environ.setdefault('CALYX_FBX', str(Path(bpy.utils.resource_path('LOCAL')) / 'scripts/addons_core/io_scene_fbx'))
import wardrobe_kit as K; from wardrobe_kit import np, at, unit, spin, smooth, J, NAMES, ROOT
from mathutils.bvhtree import BVHTree
ART = ROOT / 'assets/salvor'; RAW = ART / 'work/salvor.glb'; OUT = ART / 'import'; SIZE = 1024

# ---- the fit. Her skull and the mannequin's agree at 60 cm to one unit of the bust; the helm is a little larger to take hair
HELM = dict(scale=63.5, tilt=-4., move=(0, 1.8, 155.85), round=.17)    # round: how much wider the crown gets, which was too narrow for cropped curls
NAPE = [(-8.4, 140), (-8.4, 167), (-7.0, 170.6), (-4.2, 172.7), (0, 173.3), (4.2, 172.7), (7.0, 170.6), (8.4, 167), (8.4, 140)]  # opened for tied hair
PAULDRON = dict(scale=70., roll=-18., pitch=0., joint=(-.33, .12, -.12), move=(-3., 0, 0.), bone='upperarm_r', share=.5, over=(-14, 2))  # joint: where her shoulder sits inside the shell, in the bust's units.
# share: how much of the top edge follows the collarbone instead of the arm, fading out over these heights from the joint (cm). Measured on the game's poses, see art/armor-looks.md
RELAXED = [('upperarm_l', (0, 1, 0), 25.), ('upperarm_r', (0, 1, 0), -25.)]  # placed in this stance, since she is mostly seen in it
LEVELS = dict(SalvorHelm=(7000, 2600, 800), SalvorPauldrons=(4500, 1700, 560))  # triangles, before the cord; one shoulder for the pauldrons
SMALL = (0, 1.6, 4.2)  # cm. Rivets and laces under this size are left off a level, where they would be less than a pixel
CORDS = ((108, 8), (48, 6), (20, 4))
STRIP = .93   # the sheet above this height is painted: a braided cord, and over it a leather roll for the cut edge
ROLL, CORD = (.968, .998), (.934, .964)

def load():
    bpy.ops.wm.read_factory_settings(use_empty=True); bpy.ops.import_scene.gltf(filepath=str(RAW))
    ob = next(o for o in bpy.context.scene.objects if o.type == 'MESH'); me = ob.data; n = len(me.polygons)
    P = np.array([ob.matrix_world @ v.co for v in me.vertices]); F = np.empty(n * 3, int); me.polygons.foreach_get('vertices', F); F = F.reshape(-1, 3); uv = np.empty(n * 6, np.float32); me.uv_layers[0].data.foreach_get('uv', uv)
    N = np.empty(n * 9, np.float32); me.corner_normals.foreach_get('vector', N); R = np.array(ob.matrix_world.to_3x3()); N = unit(N.reshape(-1, 3) @ np.linalg.inv(R)); turn = lambda p: np.stack([p[..., 1], -p[..., 0], p[..., 2]], -1)
    sheets = {}
    for im in bpy.data.images:
        if im.size[0]: a = np.empty(len(im.pixels), np.float32); im.pixels.foreach_get(a); sheets[im.name.split('_')[0]] = a.reshape(im.size[1], im.size[0], 4)[::-1]
    return turn(P), F, uv.reshape(-1, 3, 2), turn(N).reshape(-1, 3, 3), sheets

def shells(P, F):
    """Every face's separate shell, after joining the points a texture seam split."""
    _, w = np.unique((P * 1e5).round().astype(np.int64), axis=0, return_inverse=True); W = w.ravel()[F]; lab = np.arange(W.max() + 1)
    while True:
        new = lab.copy(); np.minimum.at(new, W.ravel(), np.repeat(lab[W].min(1), 3)); new = new[new]
        if (new == lab).all(): return lab[W[:, 0]]
        lab = new

def tint(sheets, uv):
    c = K.texel(sheets['Color'][..., :3], uv.mean(1)); return np.minimum(c[:, 1], c[:, 2]) - c[:, 0]

def sort_out(P, F, tint):
    """The generator made each part its own shell, so nothing has to be cut from the mannequin: it is the biggest one, and her eyes are beside the brow."""
    c = shells(P, F); ids, c, n = np.unique(c, return_inverse=True, return_counts=True); lo = np.full((len(ids), 3), 9.); hi = -lo
    np.minimum.at(lo, np.repeat(c, 3), P[F].reshape(-1, 3)); np.maximum.at(hi, np.repeat(c, 3), P[F].reshape(-1, 3))
    bust = n == n.max(); eyes = (lo[:, 2] > .05) & (hi[:, 1] < -.12) & (hi[:, 2] < .30) & (np.maximum(abs(lo[:, 0]), abs(hi[:, 0])) < .11); head = (lo[:, 2] > .05) & ~bust & ~eyes; right = (hi[:, 2] < .05) & ~bust & (lo[:, 0] + hi[:, 0] < 0)
    dome = head & (hi[:, 2] - lo[:, 2] > .35)  # the two shells the nape opening has to go through: bowl and ridge
    cord = head & (np.bincount(c, tint) / n > .03)  # the braid: 8,700 tangled triangles that no reduction could touch. lay_cord makes a plain one in its place
    return (head & ~cord)[c], right[c], dome[c], cord[c]

def on_head(q):
    k = 1 + HELM['round'] * smooth(.24, .40, q[:, 2]); q = q.copy(); q[:, 0] *= k; q[:, 1] = (q[:, 1] + .04) * (1 + (k - 1) * .35) - .04
    return q @ spin((1, 0, 0), HELM['tilt']).T * HELM['scale'] + HELM['move']
def on_arm(q):
    M = K.pose(RELAXED); up = M[J['upperarm_r']]; hub = up[:3, :3] @ at('upperarm_r') + up[:3, 3]; R = spin((0, 1, 0), PAULDRON['roll']) @ spin((1, 0, 0), PAULDRON['pitch']); q = (q - PAULDRON['joint']) @ R.T * PAULDRON['scale'] + hub + PAULDRON['move']
    T = blend(q, hub[2], M); return np.einsum('vij,vj->vi', np.linalg.inv(T[:, :3, :3]), q - T[:, :3, 3])  # back to the bind pose, through the same two bones that will carry it
def collar(z): return PAULDRON['share'] * smooth(*PAULDRON['over'], z)
def blend(q, joint, M): w = collar(q[:, 2] - joint)[:, None, None]; return w * M[J['clavicle_r']] + (1 - w) * M[J['upperarm_r']]
def on_bones(p):
    """Weights for points of the right pauldron in the bind pose: the height they have in the relaxed stance decides."""
    M = K.pose(RELAXED); up = M[J['upperarm_r']]; joint = (up[:3, :3] @ at('upperarm_r') + up[:3, 3])[2]; z = p @ up[2, :3] + up[2, 3]
    for _ in range(20): w = collar(z - joint); z = w * (p @ M[J['clavicle_r']][2, :3] + M[J['clavicle_r']][2, 3]) + (1 - w) * (p @ up[2, :3] + up[2, 3])
    return collar(z - joint)

def mesh(name, P, F, uv, N=None):
    me = bpy.data.meshes.new(name); me.from_pydata(P.tolist(), [], F.tolist()); me.uv_layers.new(name='UV').data.foreach_set('uv', uv.astype(np.float32).ravel())
    ob = bpy.data.objects.new(name, me); bpy.context.scene.collection.objects.link(ob)
    if N is not None: me.polygons.foreach_set('use_smooth', np.ones(len(F), bool)); me.normals_split_custom_set(N.reshape(-1, 3).tolist())
    return ob
def read(ob):
    me = ob.data; me.calc_loop_triangles(); n = len(me.loop_triangles); P = np.empty(len(me.vertices) * 3, np.float32); me.vertices.foreach_get('co', P); F = np.empty(n * 3, np.int32); me.loop_triangles.foreach_get('vertices', F); L = np.empty(n * 3, np.int32); me.loop_triangles.foreach_get('loops', L); uv = np.empty(len(me.loops) * 2, np.float32); me.uv_layers[0].data.foreach_get('uv', uv); N = np.empty(len(me.loops) * 3, np.float32); me.corner_normals.foreach_get('vector', N)
    return P.reshape(-1, 3).astype(float), F.reshape(-1, 3), uv.reshape(-1, 2)[L].reshape(-1, 3, 2), N.reshape(-1, 3)[L].reshape(-1, 3, 3)

def tube(C, R, sides, band, turns):
    """A swept cord: points, triangles, and each triangle's sheet places and shading. band is its strip of the sheet, turns how often that repeats along it."""
    t = unit(np.gradient(C, axis=0)); a = unit(np.cross(t, (.03, 1., .05))); b = np.cross(t, a); w = np.arange(sides + 1) * 2 * np.pi / sides; ring = a[:, None] * np.cos(w)[None, :, None] + b[:, None] * np.sin(w)[None, :, None]; V = C[:, None] + ring * np.asarray(R)[:, None, None]; run = np.r_[0, np.cumsum(np.linalg.norm(np.diff(C, axis=0), axis=1))]
    U = np.stack(np.broadcast_arrays((run / run[-1])[:, None] * turns + .01, band[0] + (band[1] - band[0]) * (w / (2 * np.pi))[None]), -1); i, j = np.meshgrid(np.arange(len(C) - 1), np.arange(sides), indexing='ij'); q = lambda i, j: i * (sides + 1) + j
    f = np.stack([np.stack([q(i, j), q(i, j + 1), q(i + 1, j + 1)], -1), np.stack([q(i, j), q(i + 1, j + 1), q(i + 1, j)], -1)], 2).reshape(-1, 3); V, U, ring = V.reshape(-1, 3), U.reshape(-1, 2), ring.reshape(-1, 3); T = V[f]; g = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]); back = (g * ring[f].mean(1)).sum(1) < 0; f[back] = f[back][:, ::-1]
    return V, f, U[f], ring[f]

def lay_cord(Q, steps, sides):
    """The braid's own path round the helm, read from the generated one, as a single closed cord. It passes behind the bearing hubs."""
    mid = np.array((0, -.5)); a = np.arctan2(Q[:, 0], -(Q[:, 1] - mid[1])); k = np.linspace(-np.pi, np.pi, 73); got = []
    for lo, hi in zip(k[:-1], k[1:]):
        m = (a >= lo) & (a < hi)
        if m.sum() > 20: got.append(((lo + hi) / 2, *np.median(np.c_[np.hypot(Q[m, 0], Q[m, 1] - mid[1]), Q[m, 2]], axis=0)))
    g = np.array(got); w = np.linspace(-np.pi, np.pi, steps + 1); r, z = (np.interp(w, np.r_[g[:, 0] - 2 * np.pi, g[:, 0], g[:, 0] + 2 * np.pi], np.tile(g[:, k], 3)) for k in (1, 2)); n = max(1, steps // 36)
    for _ in range(2): r, z = ((np.roll(v[:-1], 1) + 2 * v[:-1] + np.roll(v[:-1], -1)) / 4 for v in (r, z)); r, z = np.r_[r, r[0]], np.r_[z, z[0]]
    C = np.stack([np.sin(w) * r, mid[1] - np.cos(w) * r, z], 1); bump = .62 * (1 + .10 * np.cos(np.arange(steps + 1) * np.pi)) if steps > 60 else .62 * np.ones(steps + 1)
    return tube(C, bump, sides, CORD, .98)

def open_nape(P, F, uv, N, dome):
    """Cuts an arch out of the back wall, then lays a leather roll over both cut edges so the thickness is closed."""
    ob = mesh('cut', P, F, uv, N); bm = bmesh.new(); bm.from_mesh(ob.data); edge = np.array(NAPE, float)
    for a, b in zip(edge[:-1], edge[1:]):
        d = b - a; n = (d[1], 0, -d[0]); near = [f for f in bm.faces if any(v.co.y > 4 for v in f.verts)]; bmesh.ops.bisect_plane(bm, geom=near + list({e for f in near for e in f.edges}) + list({v for f in near for v in f.verts}), dist=1e-4, plane_co=(a[0], 0, a[1]), plane_no=n)
    def inside(c): return c.y > 4 and all((b[0] - a[0]) * (c.z - a[1]) - (b[1] - a[1]) * (c.x - a[0]) < 0 for a, b in zip(edge[:-1], edge[1:]))
    bmesh.ops.delete(bm, geom=[f for f in bm.faces if inside(f.calc_center_median())], context='FACES'); bmesh.ops.triangulate(bm, faces=bm.faces[:]); bm.to_mesh(ob.data); bm.free(); cut = read(ob); bpy.data.objects.remove(ob)
    wall = BVHTree.FromPolygons(P.tolist(), F[dome].tolist()); s = np.r_[0, np.cumsum(np.linalg.norm(np.diff(edge, axis=0), axis=1))]; line = np.stack([np.interp(np.linspace(0, s[-1], 220), s, edge[:, k]) for k in (0, 1)], 1); out = line - (0, 160); C, R = [], []
    for x, z in line + unit(out) * .12:
        hit = wall.ray_cast((x, 40, z), (0, -1, 0))
        if hit[0] is None or hit[0].y < 3: continue
        two = wall.ray_cast((x, hit[0].y - .02, z), (0, -1, 0)); deep = hit[0].y - two[0].y if two[0] is not None and hit[0].y - two[0].y < 2 else .6; C.append((x, hit[0].y - deep / 2, z)); R.append(np.clip(deep / 2 + .14, .5, .78))
    C, R = np.array(C), np.array(R); step = np.arange(0, len(C), 5); k = np.ones(9) / 9; pad = lambda a: np.r_[np.repeat(a[:1], 4, 0), a, np.repeat(a[-1:], 4, 0)]; C = np.stack([np.convolve(pad(C[:, i]), k, 'valid') for i in range(3)], 1)[step]; R = np.convolve(pad(R), k, 'valid')[step]
    V, f, U, M = tube(C, R, 8, ROLL, .98); n0 = len(cut[0]); print('nape roll', len(f), 'triangles')
    return np.vstack([cut[0], V]), np.vstack([cut[1], f + n0]), np.vstack([cut[2], U]), np.vstack([cut[3], M]), np.r_[np.zeros(len(cut[1]), bool), np.ones(len(f), bool)]

def settle(u, isle, cells=256):
    """Lays the islands out on a coarse grid, largest first, each in the lowest free place, at the largest common scale that fits. Blender's own packer does nothing without a window."""
    n = isle.max() + 1; lo = np.full((n, 2), 1e9); np.minimum.at(lo, np.repeat(isle, 3), u.reshape(-1, 2)); u = u - lo[isle][:, None]; hi = np.zeros((n, 2)); np.maximum.at(hi, np.repeat(isle, 3), u.reshape(-1, 2)); order = np.argsort(-hi.max(1)); top = int(cells * (STRIP - .004)); by = [np.nonzero(isle == k)[0] for k in range(n)]
    def attempt(scale):
        full = np.zeros((cells, cells)); full[top:] = 1; spot = np.zeros((n, 2))
        for k in order:
            t = u[by[k]] * scale * cells; w, h = np.ceil(hi[k] * scale * cells).astype(int) + 2
            if w >= cells or h >= top: return None
            g = np.linspace(0, 1, max(3, int(max(w, h) * 1.6)) + 1); i, j = np.meshgrid(g, g); m = i + j <= 1; i, j = i[m], j[m]; q = (t[:, None, 0] * (1 - i - j)[None, :, None] + t[:, None, 1] * i[None, :, None] + t[:, None, 2] * j[None, :, None]).reshape(-1, 2) + .5; M = np.zeros((h + 1, w + 1)); c = np.floor(q).astype(int)
            for dx in (-.35, .35):
                for dy in (-.35, .35): c = np.clip(np.floor(q + (dx, dy)).astype(int), 0, (w, h)); M[c[:, 1], c[:, 0]] = 1
            hit = np.fft.irfft2(np.fft.rfft2(full) * np.conj(np.fft.rfft2(M, full.shape)), full.shape); free = hit[:top - h, :cells - w] < .5
            if not free.any(): return None
            y, x = np.unravel_index(free.argmax(), free.shape); full[y:y + h + 1, x:x + w + 1] = np.maximum(full[y:y + h + 1, x:x + w + 1], M); spot[k] = (x + .5, y + .5)
        return spot
    a, b = 0., (1.2 / np.abs((u[:, 1, 0] - u[:, 0, 0]) * (u[:, 2, 1] - u[:, 0, 1]) - (u[:, 2, 0] - u[:, 0, 0]) * (u[:, 1, 1] - u[:, 0, 1])).sum() * 2) ** .5; best = None
    for _ in range(8):
        mid = (a + b) / 2 if best is not None or a else b / 2; got = attempt(mid)
        if got is None: b = mid
        else: a, best = mid, got
    return u * a + (best / cells)[isle][:, None]

def pack(pieces):
    """One sheet for both pieces. Islands keep their direction, so the normal map stays true; what faces inwards gets less room."""
    P, F, uv, off = [], [], [], 0
    for p, f, u, n, strip in pieces: P.append(p); F.append(f[~strip] + off); uv.append(u[~strip]); off += len(p)
    P, F, uv = np.vstack(P), np.vstack(F), np.vstack(uv); ob = mesh('pack', P, F, uv); tree = BVHTree.FromPolygons(P.tolist(), F.tolist()); T = P[F]; mid = T.mean(1); nrm = unit(np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]))
    q = (uv.reshape(-1, 2) * 2 ** 14).round().astype(np.int64); weld = np.unique((P * 200).round().astype(np.int64), axis=0, return_inverse=True)[1].ravel(); key = np.unique(np.c_[weld[F.ravel()], q], axis=0, return_inverse=True)[1].reshape(-1, 3); lab = np.arange(key.max() + 1)
    while True:
        new = lab.copy(); np.minimum.at(new, key.ravel(), np.repeat(lab[key].min(1), 3)); new = new[new]
        if (new == lab).all(): break
        lab = new
    isle = np.unique(lab[key[:, 0]], return_inverse=True)[1].ravel(); area = np.linalg.norm(np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]), axis=1); shut = np.array([tree.ray_cast((m + n * .05).tolist(), n.tolist(), 22.)[0] is not None for m, n in zip(mid, nrm)]); part = np.bincount(isle, area * shut) / np.maximum(np.bincount(isle, area), 1e-9); flat = np.abs((uv[:, 1, 0] - uv[:, 0, 0]) * (uv[:, 2, 1] - uv[:, 0, 1]) - (uv[:, 2, 0] - uv[:, 0, 0]) * (uv[:, 1, 1] - uv[:, 0, 1])); size = np.sqrt(np.bincount(isle, area) / np.maximum(np.bincount(isle, flat), 1e-12)) ; size = np.minimum(size, np.median(np.repeat(size, np.bincount(isle))) * 1.6) * np.where(part > .75, .45, 1.); u = uv * size[isle][:, None, None]; u /= 200
    bpy.data.objects.remove(ob); kept = ART / 'work/layout.npz'  # moving a piece changes neither its islands nor this layout, which is the slow step
    old_ = np.load(kept) if kept.is_file() else None; new = old_['new'] if old_ is not None and old_['uv'].shape == uv.shape and np.allclose(old_['uv'], uv, atol=1e-4) else settle(u, isle); np.savez(kept, uv=uv, new=new); A = lambda t: np.abs((t[:, 1, 0] - t[:, 0, 0]) * (t[:, 2, 1] - t[:, 0, 1]) - (t[:, 2, 0] - t[:, 0, 0]) * (t[:, 1, 1] - t[:, 0, 1])).sum() / 2
    print(len(part), 'islands,', int((part > .75).sum()), 'facing inwards, sheet used', round(A(new), 2)); out, k = [], 0
    for p, f, u, n, strip in pieces: full = u.copy(); m = (~strip).sum(); full[~strip] = new[k:k + m]; k += m; out.append((p, f, full, n))
    return out, uv, new

def paint(old, new, sheets, inner):
    """Copies the generated sheets on to the new layout at twice the size, lifts the copper, adds the leather roll, then halves it."""
    S = SIZE * 2; P2 = np.stack([new[..., 0] * S, (1 - new[..., 1]) * S], -1).reshape(-1, 2); F = np.arange(len(P2)).reshape(-1, 3); _, who, B = K.raster(P2, np.full(len(P2), 5.), F, S, S); hit = np.nonzero(who >= 0)[0]; w = np.stack([1 - B[hit].sum(1), B[hit, 0], B[hit, 1]], 1); u = (old[who[hit]] * w[..., None]).sum(1); got = {}
    for k, im in sheets.items(): a = np.zeros((S * S, 3), np.float32); a[hit] = K.texel(im[..., :3], u); got[k] = a.reshape(S, S, 3)
    full = (who >= 0).reshape(S, S); C, O, N = got['Color'], got['ORM'], got['NormalGL']; r, g, b = C[..., 0], C[..., 1], C[..., 2]
    grey = (np.ptp(C, axis=2) < .06) & (C.mean(2) > .30) & full; helm_ = np.zeros(S * S, bool); helm_[hit] = inner[who[hit]]; bare = (grey & helm_.reshape(S, S))[..., None]; C[:] = np.where(bare, C * (.42, .28, .19), C); O[:] = np.where(bare, np.stack([O[..., 0], .85 + 0 * O[..., 0], 0 * O[..., 0]], -1), O)  # mannequin grey showed through inside the bowl: make it lining
    steel = (smooth(.35, .65, O[..., 2]) * full)[..., None]; C[:] = np.clip(C * (1 + .55 * steel), 0, .96); O[..., 1] *= 1 - .2 * steel[..., 0]  # its metal came half as bright as the forged pieces' (.23 against .47) and duller
    copper = smooth(.05, .16, r - b) * smooth(.28, .5, O[..., 2])[...] * full; C[:] = C * (1 - copper[..., None]) + np.clip(C * (1.2, .92, .72), 0, 1) * copper[..., None]  # and bare copper nearly grey brown
    O[..., 1] = np.where(full, np.clip(O[..., 1], .34, 1), O[..., 1])
    rng = np.random.default_rng(4)
    for band, braid in ((ROLL, False), (CORD, True)):
        top, rows = int(round((1 - band[1]) * S)) - 4, int(round((band[1] - band[0]) * S)) + 8; y, x = np.mgrid[0:rows, 0:S].astype(float); y /= rows; x /= S; grain = K.blur(rng.random((rows, S)), 1.2, 2.5, True); grain = (grain - grain.min()) / np.ptp(grain)
        if braid:  # two crossing families of strands, teal and undyed, each a low rounded ridge
            n = 84; p, q = x * n + y * 4, x * n - y * 4; up = (np.floor(p) + np.floor(q)) % 2 == 0; s_ = np.where(up, p, q) % 1; high = np.sin(s_ * np.pi) ** .6; dyed = np.floor(np.where(up, p, q)) % 2 == 0; c = np.where(dyed[..., None], (.10, .34, .38), (.70, .66, .55)) * (.35 + .75 * high + .25 * (grain - .5))[..., None]; o = np.stack([.45 + .55 * high, .86 - .08 * grain, 0 * grain], -1); dy, dx = np.gradient(high + .15 * grain); n_ = np.stack([.5 - dx * 1.1, .5 + dy * 1.1, np.full_like(dx, .95)], -1)
        else: stitch = (np.abs((x * 46) % 1 - .5) < .3) * (1 - smooth(.03, .07, np.abs(y - .38))); c = np.array((.30, .19, .125)) * (.72 + .5 * grain)[..., None] * (1 - stitch[..., None]) + np.array((.60, .50, .36)) * stitch[..., None]; o = np.stack([0 * grain + 1, .82 - .15 * grain, 0 * grain], -1); dy, dx = np.gradient(grain + .8 * stitch); n_ = np.stack([.5 - dx * 1.2, .5 + dy * 1.2, np.ones_like(dx)], -1)
        k = slice(top, top + rows); C[k], O[k], N[k], full[k] = c, o, n_, True
    for _ in range(12):  # bleed each island outwards so that small mips stay clean
        grow = np.zeros_like(full); add = {k: np.zeros_like(a) for k, a in got.items()}; cnt = np.zeros(full.shape, np.float32)
        for d, ax in ((1, 0), (-1, 0), (1, 1), (-1, 1)):
            f = np.roll(full, d, ax); cnt += f; grow |= f
            for k, a in got.items(): add[k] += np.roll(a, d, ax) * f[..., None]
        m = grow & ~full
        for k, a in got.items(): a[m] = add[k][m] / cnt[m][:, None]
        full |= m
    for k, a in got.items(): a[~full] = {'Color': (.2, .18, .16), 'ORM': (1, .7, .3), 'NormalGL': (.5, .5, 1)}[k]
    half = lambda a: a.reshape(SIZE, 2, SIZE, 2, 3).mean((1, 3)); lin = lambda c: np.where(c < .04045, c / 12.92, ((c + .055) / 1.055) ** 2.4); C = half(lin(C)); K.write_png(OUT / 'T_Salvor_BaseColor.png', np.where(C < .0031308, C * 12.92, 1.055 * np.maximum(C, 1e-9) ** (1 / 2.4) - .055)); K.write_png(OUT / 'T_Salvor_ORM.png', half(O)); n = unit(half(N) * 2 - 1); n[..., 1] *= -1; K.write_png(OUT / 'T_Salvor_Normal.png', n * .5 + .5)  # green down, as Unreal wants
    print('copper lifted on', round(float(copper.mean() * 100), 1), '% of the sheet')

def thin(name, P, F, uv, N, count):
    """Collapses to a triangle count. Shading comes from the full shell, or the plates would look dented."""
    high = mesh(name + '_high', P, F, uv, N); low = mesh(name, P, F, uv); bm = bmesh.new(); bm.from_mesh(low.data); bmesh.ops.remove_doubles(bm, verts=bm.verts[:], dist=.004); bmesh.ops.dissolve_degenerate(bm, edges=bm.edges[:], dist=.002); bm.to_mesh(low.data); bm.free(); bpy.context.view_layer.objects.active = low
    for _ in range(4):
        low.data.calc_loop_triangles(); have = len(low.data.loop_triangles)
        if have <= count * 1.02: break
        m = low.modifiers.new('thin', 'DECIMATE'); m.ratio = count / have; m.use_collapse_triangulate = True; bpy.ops.object.modifier_apply(modifier=m.name)
    low.data.polygons.foreach_set('use_smooth', np.ones(len(low.data.polygons), bool)); m = low.modifiers.new('shade', 'DATA_TRANSFER'); m.object = high; m.use_loop_data = True; m.data_types_loops = {'CUSTOM_NORMAL'}; m.loop_mapping = 'POLYINTERP_NEAREST'; bpy.ops.object.modifier_apply(modifier=m.name)
    p, f, u, n = read(low); T = p[f]; g = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]); ok = np.linalg.norm(g, axis=1) > 1e-7; f, u, n, g = f[ok], u[ok], n[ok], unit(g[ok]); bad = (n * g[:, None]).sum(2) < .25; n[bad] = np.repeat(g[:, None], 3, 1)[bad]; used, f = np.unique(f, return_inverse=True); bpy.data.objects.remove(high); bpy.data.objects.remove(low); return p[used], f.reshape(-1, 3), u, unit(n), bad.mean()

def main():
    fast = 'fast' in sys.argv and (OUT / 'T_Salvor_BaseColor.png').is_file(); P, F, uv, N, sheets = load(); head, right, dome, cord = sort_out(P, F, tint(sheets, uv)); print('helm', head.sum(), 'pauldron', right.sum(), 'left behind', (~head & ~right).sum()); OUT.mkdir(parents=True, exist_ok=True)
    def take(m, move, turn): u, f = np.unique(F[m], return_inverse=True); return move(P[u]), f.reshape(-1, 3), uv[m], unit(turn(P[F[m]].reshape(-1, 3), N[m].reshape(-1, 3), move)).reshape(-1, 3, 3)
    bend = lambda p, n, move: (move(p + n * 1e-3) - move(p))  # both moves are close to rigid, so a short step along the normal turns it well enough
    h = take(head, on_head, bend); s = take(right, on_arm, bend); helm = open_nape(*h, dome[head]); arm = (*s, np.zeros(len(s[1]), bool)); helm_strip = helm[4]; (helm, arm), old, new = pack([helm, arm])
    if not fast: paint(old, new, sheets, np.arange(len(old)) < (~helm_strip).sum())
    table = {}
    for name, (p, f, u, n) in dict(SalvorHelm=helm, SalvorPauldrons=arm).items():
        for lod, count in enumerate(LEVELS[name]):
            c = shells(p, f); lo, hi = np.full((c.max() + 1, 3), 1e9), np.full((c.max() + 1, 3), -1e9); np.minimum.at(lo, np.repeat(c, 3), p[f].reshape(-1, 3)); np.maximum.at(hi, np.repeat(c, 3), p[f].reshape(-1, 3)); big = (np.linalg.norm(hi - lo, axis=1) >= SMALL[lod])[c]; q, t, v, m, bad = thin(name, p, f[big], u[big], n[big], count)
            if name == 'SalvorHelm': V, e, U, M = lay_cord(on_head(P[np.unique(F[cord])]), *CORDS[lod]); t, v, m, q = np.vstack([t, e + len(q)]), np.vstack([v, U]), np.vstack([m, M]), np.vstack([q, V])
            W = np.zeros((len(q), len(NAMES)), np.float32); W[:, J['head' if name == 'SalvorHelm' else 'upperarm_r']] = 1
            if name == 'SalvorPauldrons':  # the other shoulder is this one seen in a mirror
                w = on_bones(q); L = np.zeros_like(W); W[:, J['upperarm_r']] = 1 - w; W[:, J['clavicle_r']] = w; L[:, J['upperarm_l']] = 1 - w; L[:, J['clavicle_l']] = w; t = np.vstack([t, t[:, ::-1] + len(q)]); v = np.vstack([v, v[:, ::-1]]); m = np.vstack([m, (m * (-1, 1, 1))[:, ::-1]]); q = np.vstack([q, q * (-1, 1, 1)]); W = np.vstack([W, L])
            file = f'SKM_{name}' + (f'_LOD{lod}' if lod else ''); K.write_fbx(OUT / f'{file}.fbx', file, dict(P=q, F=t, UV={'UV': v}, N=m, S=np.zeros(len(t), int), slots=['M_Salvor'], W=W)); table[file] = dict(triangles=len(t), box=[q.min(0).round(4).tolist(), q.max(0).round(4).tolist()], slots=['M_Salvor']); print(file, len(t), 'triangles', len(q), 'points, normals reset', round(100 * float(bad), 1), '%')
    (OUT / 'salvor.json').write_text(json.dumps(dict(fit=dict(helm=HELM, pauldron=PAULDRON), meshes=table), indent=1))
if __name__ == '__main__': main()
