"""Looks at the salvor's helm and pauldrons on the Seeker without Unreal, and measures how far they let the clothes through.

"C:/Program Files/Blender Foundation/Blender 5.3/5.3/python/bin/python.exe" scripts/salvor_check.py look [sheet ...]
blender -b --factory-startup --disable-autoexec --python scripts/salvor_check.py -- fit [bones.csv]     measures need Blender's ray casts
  bones.csv  poses the game wrote with -CalyxArmorLookBones. Without it, the hand-made poses below are used
"""
import csv, os, sys; from pathlib import Path; sys.path.insert(0, str(Path(__file__).parent))
try:
    import bpy; os.environ.setdefault('CALYX_FBX', str(Path(bpy.utils.resource_path('LOCAL')) / 'scripts/addons_core/io_scene_fbx'))
except ImportError: pass
import wardrobe_check as WC; from wardrobe_check import *
ART = ROOT / 'assets/salvor'; HEAD, ARMS = 'SKM_SalvorHelm', 'SKM_SalvorPauldrons'; CLAV, UP = 'clavicle_r', 'upperarm_r'
both = lambda b, axis, deg: [(b + '_r', axis, deg), (b + '_l', (axis[0], -axis[1], -axis[2]), deg)]
POSES.update(raised=[*both('clavicle', SY, 14), *both('upperarm', SY, 70)], ahead=[*both('clavicle', SZ, -8), *both('upperarm', SX, 80)], back=[*RELAXED, *both('upperarm', SX, -45)])
WC.pose = lambda t: t if isinstance(t, np.ndarray) else pose(t)

def metal():
    C, O, B = (read_png(ART / 'import' / f'T_Salvor_{k}.png', 1024) for k in ('BaseColor', 'ORM', 'Normal'))
    def look(uv, s): u = uv['UV']; o, m = texel(O, u), texel(B, u); return np.maximum(texel(C, u)[:, :3], 0) ** 2.2, o[:, 1], o[:, 2], 0, o[:, 0], (m[:, :2] - .5) * (1.6, -1.6)
    return look
def rehang(d, bone):
    """The pauldrons as placed, in the relaxed stance, but worn by another bone."""
    M = pose(RELAXED); P, W = d['P'].copy(), np.zeros_like(d['W'])
    for side in 'lr':
        was = next(b for b in ('upperarm_', 'clavicle_') if d['W'][:, J[b + side]].any()) + side; i = d['W'][:, J[was]] > 0; T = np.linalg.inv(M[J[bone[:-1] + side]]) @ M[J[was]]; P[i] = P[i] @ T[:3, :3].T + T[:3, 3]; W[i, J[bone[:-1] + side]] = 1
    return dict(d, P=P, W=W)
def worn(P_, lod, what=(HEAD, ARMS), bone=None):
    out = []
    for n in what:
        d = read_fbx(ART / 'import' / f'{n}{f"_LOD{lod}" if lod else ""}.fbx'); d = rehang(d, bone) if bone and n == ARMS else d; q, N = posed(d, WC.pose(POSES[P_]), P_); out.append(dict(P=q, F=d['F'], N=N, UV=d['UV'], S=d['S'], look=metal()))
    return out
def see(code='00000', az=20, pose_='relaxed', dye=0, held=None, hair=None, aim=(0, 0, 150), dist=170, el=8, size=(400, 440), lod=0, what=(HEAD, ARMS), bone=None):
    """code is the wardrobe's own: head, chest, gloves, legs, back. Its shoulder pieces are left off, as a slot would."""
    keep = WC.pieces; WC.pieces = lambda c: [p for p in keep(c) if p[1] not in ('SKM_FoundrySpaulders', 'SKM_WeaverEpaulettes')]
    try: parts = scene(code, dyes(LOOKS)[dye], pose_, held, hair, True)
    finally: WC.pieces = keep
    a, e = np.radians(az), np.radians(el); aim = np.array(aim, float); eye = aim + np.array((np.sin(a) * np.cos(e), -np.cos(a) * np.cos(e), np.sin(e))) * dist; return picture(parts + worn(pose_, lod, what, bone), eye, aim, 1.55, *size, twice=1 if max(size) > 420 else 2)
top = dict(aim=(0, 0, 168), dist=95)
PAIR = lambda *k: [dict(size=(330, 360), bone=b, **x) for b in (UP, CLAV) for x in k]
SHEETS = dict(stand=[dict(az=a) for a in (0, 40, 90, 180, 215, 300)], head=[dict(top, az=a) for a in (0, 35, 90, 145, 180)] + [dict(top, az=160, el=35)], hair=[dict(top, az=a, hair=h) for h, a in (('Knot', 150), ('Crop', 150), ('Puff', 125), ('Coil', 150), ('Plait', 125), ('Crop', 20))],
    bow=[dict(az=a, pose_='bow', held='bow') for a in (0, 60, 180, 280)], raised=[dict(az=a, pose_='raised') for a in (0, 90, 180)], ahead=[dict(az=a, pose_='ahead') for a in (30, 90, 180)], run=[dict(az=a, pose_='run') for a in (20, 90, 180, 270)],
    bone_bow=PAIR(dict(az=20, pose_='bow', held='bow'), dict(az=180, pose_='bow', held='bow'), dict(az=-70, pose_='bow', held='bow')), bone_raised=PAIR(dict(az=0, pose_='raised'), dict(az=90, pose_='raised'), dict(az=180, pose_='raised')), bone_ahead=PAIR(dict(az=30, pose_='ahead'), dict(az=90, pose_='ahead'), dict(az=180, pose_='ahead')), bone_run=PAIR(dict(az=20, pose_='run'), dict(az=90, pose_='run'), dict(az=180, pose_='run')),
    chest=[dict(code='02000', az=25, dye=1), dict(code='02000', az=180, dye=1), dict(code='01000', az=-25, dye=6), dict(code='02002', az=25, dye=1), dict(code='02002', az=180, dye=1)], far=[dict(az=a, lod=l, dist=d, size=(300, 330)) for l, d in ((0, 170), (1, 170), (2, 170)) for a in (20, 180)])

def game_poses(file, every=6):
    """Bind-to-posed matrices for some of the frames the game wrote. Its first row is the bind pose, and Unreal turns Y over."""
    rows = list(csv.reader(open(file, encoding='utf-8-sig'))); names = rows[0][2:]; flip = np.diag((1., -1, 1, 1))
    def frames(cells):
        v = np.array([c.split() for c in cells], float); x, y, z, w = v[:, 3:].T; T = np.tile(np.eye(4), (len(v), 1, 1)); T[:, :3, 3] = v[:, :3]
        T[:, :3, :3] = np.stack([1 - 2 * (y * y + z * z), 2 * (x * y - z * w), 2 * (x * z + y * w), 2 * (x * y + z * w), 1 - 2 * (x * x + z * z), 2 * (y * z - x * w), 2 * (x * z - y * w), 2 * (y * z + x * w), 1 - 2 * (x * x + y * y)], 1).reshape(-1, 3, 3); return T
    B = np.linalg.inv(frames(rows[1][2:])); pick_ = [names.index(n) for n in NAMES]; out = {}
    for i, r in enumerate(rows[2:]):
        if i % every == 0: out.setdefault(r[0], []).append((float(r[1]), (flip @ frames(r[2:]) @ B @ flip)[pick_]))
    return out
def fit(file=None):
    """For both bones that could wear the pauldrons: the share of their outside that cloth has swallowed, and how much of the outer upper arm they still cover.
    A ray leaves each outside point along its normal. Meeting the back of a surface first means the point is inside the clothes, so the cloth shows through the plate there."""
    from mathutils.bvhtree import BVHTree
    poses = game_poses(file) if file else {k: [(0, pose(POSES[k]))] for k in ('relaxed', 'bow', 'run', 'raised', 'ahead', 'back')}; rng = np.random.default_rng(2)
    clothes = dict(clothes=load_body(), cape=read_fbx(ROOT / 'assets/outfit/import/SKM_SeekerDrape.fbx'), cuirass=read_fbx(ROOT / 'assets/wardrobe/import/SKM_FoundryCuirass_LOD1.fbx'), coat=read_fbx(ROOT / 'assets/wardrobe/import/SKM_WeaverCoat_LOD1.fbx'))
    for d in clothes.values(): d['F'] = d['F'][np.linalg.norm(d['P'][d['F']].mean(1)[:, None] - np.stack([at('upperarm_l'), at('upperarm_r')]), axis=2).min(1) < 42]  # only what could touch
    base = read_fbx(ART / 'import' / f'{ARMS}_LOD1.fbx'); arm = {s: unit(at('lowerarm_' + s) - at('upperarm_' + s)) for s in 'lr'}; pts = {}
    for bone in (UP, CLAV):
        d = base if bone == UP else rehang(base, bone); M = pose(RELAXED); q = skin(d['P'], d['W'], M); V = q[d['F']]; c, n = V.mean(1), unit(np.cross(V[:, 1] - V[:, 0], V[:, 2] - V[:, 0])); t = BVHTree.FromPolygons(q.tolist(), d['F'].tolist())
        open_ = np.array([t.ray_cast((a + b * .05).tolist(), b.tolist(), 30.)[0] is None for a, b in zip(c, n)]); side = d['W'][d['F'][:, 0], J[bone[:-1] + 'l']] > 0; axis = np.where(side[:, None], *(M[J['upperarm_' + s]][:3, :3] @ at('upperarm_' + s) + M[J['upperarm_' + s]][:3, 3] for s in 'lr')); area = np.linalg.norm(np.cross(V[:, 1] - V[:, 0], V[:, 2] - V[:, 0]), axis=1)
        good = np.nonzero(open_ & (((c - axis) * n).sum(1) > 0))[0]; pts[bone] = d, rng.choice(good, 900, p=area[good] / area[good].sum())
    B = clothes['clothes']; X, own = sprinkle(B['P'], B['F'], 1.); W = np.vstack([B['W'], B['W'][B['F'][own[len(B['P']):]]].mean(1)]); skinp = {}
    for s, out in (('l', 1), ('r', -1)):
        v = X - at('upperarm_' + s); k = v @ arm[s]; r = v - k[:, None] * arm[s]; i = np.nonzero((k > -1) & (k < 11) & (r[:, 0] * out > 1.5) & (np.linalg.norm(r, axis=1) < 11))[0]; i = rng.permutation(i)[:220]; skinp[s] = X[i], W[i], k[i]
    print('worst frame of each part. Plate outside swallowed by each garment | outer upper arm still under a plate')
    for part, frames in poses.items():
        worst = {(b_, k): (0, 0) for b_ in pts for k in clothes}; cover = {b_: (100, 0) for b_ in pts}
        for t, M in frames:
            trees = {k: (lambda V: BVHTree.FromPolygons(V.tolist(), d['F'].tolist()))(skin(d['P'], d['W'], M)) for k, d in clothes.items()}
            for b_, (d, i) in pts.items():
                q = skin(d['P'], d['W'], M); V = q[d['F'][i]]; c, n = V.mean(1), unit(np.cross(V[:, 1] - V[:, 0], V[:, 2] - V[:, 0]))
                for k, tree in trees.items():
                    hit = [tree.ray_cast((a + b * .3).tolist(), b.tolist(), 14.) for a, b in zip(c, n)]; x = 100 * np.mean([h[0] is not None and (np.dot(h[1], b) > 0 or (k == 'cape' and h[3] < 2)) for h, b in zip(hit, n)]); worst[b_, k] = max(worst[b_, k], (x, t))
                plates = BVHTree.FromPolygons(q.tolist(), d['F'].tolist())
                for s, (X_, W_, along) in skinp.items():
                    m = M[J['upperarm_' + s]]; p = skin(X_, W_, M); o = (at('upperarm_' + s) + along[:, None] * arm[s]) @ m[:3, :3].T + m[:3, 3]; w = unit(p - o); cover[b_] = min(cover[b_], (100 * np.mean([plates.ray_cast(a.tolist(), b.tolist(), 14.)[0] is not None for a, b in zip(p, w)]), t))
        for b_ in pts: print(f'{part:13} {len(frames):3} {b_[:-2]:9}', '  '.join(f'{k} {worst[b_, k][0]:4.1f}%@{worst[b_, k][1]:.2f}' for k in clothes), f'| {cover[b_][0]:3.0f}%@{cover[b_][1]:.2f}', flush=True)

if __name__ == '__main__':
    a = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else sys.argv[1:]
    if a[0] == 'look':
        for n in a[1:] or SHEETS: write_png(ART / 'qa' / f'{n}.png', np.hstack([see(**k) for k in SHEETS[n]])); print(n, flush=True)
    elif a[0] == 'fit': fit(*a[1:2])
