"""Draws the character sheet's item icons from the game's own meshes, on the processor. No Unreal, no Blender window, no GPU.

Run with the Python inside Blender, from unreal/. ffmpeg must be on PATH for the first run, which shrinks the textures.

"C:/Program Files/Blender Foundation/Blender 5.3/5.3/python/bin/python.exe" scripts/icon_build.py [name ...]
Writes assets/icons/renders/*.png (256 px with alpha). icon_pack.py turns them into Source/Calyx/CalyxProfileIcons.inl,
and icon_preview.py lays them all out on one picture. assets/icons keeps nothing in Git: everything in it is made here.
"""
import inspect, math, random, re, sys, types
from pathlib import Path
SCRIPTS = Path(__file__).resolve().parent; sys.path.insert(0, str(SCRIPTS))
import numpy as np
import implements_kit as ik
import wardrobe_kit as wk
import wardrobe_check as wc
from implements_kit import Maker, bezier, rounded
from wardrobe_kit import mix, smooth, unit, spin
ART = wk.ROOT / 'assets/icons'; wk.WORK = ART / 'work'; wk.WORK.mkdir(parents=True, exist_ok=True); wc.read_png = ik.read_png
OUT = ART / 'renders'; OUT.mkdir(parents=True, exist_ok=True); A = wk.ROOT / 'assets'; SIZE = 256

# wardrobe_kit.picture with a clear background, and the coverage handed back as well.
src = inspect.getsource(wk.picture)
src = re.sub(r"img\[:\] = mix\(.*?\);", "img[:] = 0;", src, count=1)
src = src.replace("img = img.reshape(H, L, 3).reshape(h, twice, w, twice, 3).mean((1, 3)) * .92;",
    "cover = (who >= 0).reshape(h, twice, w, twice).mean((1, 3)); img = np.minimum(img, 4); img = img.reshape(h, twice, w, twice, 3).mean((1, 3)) / np.maximum(cover, 1e-6)[..., None] * GAIN;")
src = re.sub(r"; return \(x \* \(6\.2(.*?)\)  #.*", r"; return np.clip((x * (6.2 * x + .5)) / (x * (6.2 * x + 1.7) + .06), 0, 1), cover", src)
wk.GAIN = 1.0; exec(src.replace('def picture', 'def icon'), wk.__dict__); icon = wk.icon

def shoot(parts, az, el, roll=0, fill=.86, focus=None, gain=1.0, sun=(-.6, -.55, .8), twice=3):
    """Fits the whole of the parts, or only the points focus picks, into a square. A long lens keeps the shapes true."""
    a, e = np.radians(az), np.radians(el); eye_dir = np.array((np.sin(a) * np.cos(e), -np.cos(a) * np.cos(e), np.sin(e)))
    if roll:  # lean the piece itself about the line of sight, so the light still falls from above
        R = spin(-eye_dir, roll); parts = [dict(p, P=p['P'] @ R.T, N=p['N'] @ R.T) for p in parts]
        if focus is not None: old = focus; focus = lambda P: old(P @ R)
    P = np.vstack([p['P'] for p in parts]); r = unit(np.cross(-eye_dir, (0, 0, 1))); u = np.cross(r, -eye_dir); Q = P if focus is None else P[focus(P)]
    x, y = Q @ r, Q @ u; half = max(np.ptp(x), np.ptp(y)) / 2 / fill; mid = r * (x.max() + x.min()) / 2 + u * (y.max() + y.min()) / 2 + eye_dir * (Q @ eye_dir).mean()
    dist = half * 9; wk.GAIN = gain; return icon(parts, mid + eye_dir * dist, mid, .5 / (half / dist), SIZE, SIZE, sun=sun, twice=twice)

def save(name, made):
    rgb, cover = made; lum = rgb @ (.3, .59, .11); rgb = np.clip(lum[..., None] + (rgb - lum[..., None]) * 1.16, 0, 1)
    wk.write_png(OUT / f'{name}.png', np.dstack([rgb, cover])); print(name, f'{cover.mean():.2f}', flush=True)

# ---------------------------------------------------------------- what she wears
DYES = wc.dyes(wc.LOOKS)
def worn(*files, dye=6, pose='bind', keep=None):
    M = wk.pose(wc.POSES[pose]); out = []
    for folder, name in files:
        d = wk.read_fbx(A / folder / 'import' / f'{name}.fbx'); q, N = wc.posed(d, M, pose); F, UV, S = d['F'], d['UV'], d['S']
        if keep is not None: m = keep(q[F].mean(1)); F, N, UV, S = F[m], N[m], {k: v[m] for k, v in UV.items()}, S[m]; used = np.unique(F); back = np.full(len(q), 0); back[used] = np.arange(len(used)); q, F = q[used], back[F]
        out.append(dict(P=q, F=F, N=N, UV=UV, S=S, look=wc.several(d['slots'], DYES[dye])))
    return out
W_, FT, SK = 'wardrobe', 'fitting', 'seeker'

# ---------------------------------------------------------------- the spear and bow, from bake.py's own recipe
def baked():
    text = (SCRIPTS / 'bake.py').read_text(encoding='utf-8'); head = text[text.index('def add(a,b)'):text.index('# ------------------------------------------------------------------ materials')]
    mesh = text[text.index('class Mesh:'):text.index('    def save(s,name,mats')]; rest = text[text.index('rng=random.Random(11)'):text.index("m=Mesh() # quiver")]
    done = {}; env = dict(math=math, random=random, M=None); exec(head + mesh + '    def save(s,name,mats,**k): DONE[name]=s\n', dict_ := env); env['DONE'] = done; exec(rest, env); return done
TINT = dict(dark=((.13, .07, .04), 0, .55), copper=((.72, .34, .18), 1, .36), leather=((.20, .095, .045), 0, .62), steel=((.30, .33, .35), .75, .5), cloth=((.05, .30, .28), 0, .9), string=((.6, .55, .44), 0, .8), wood=((.3, .18, .09), 0, .6), feather=((.62, .58, .5), 0, .9))
def solid(m):
    P = np.array(m.v, float) * (1, -1, 1); F = []; S = []; names = list(m.t)
    for i, k in enumerate(names): F += m.t[k]; S += [i] * len(m.t[k])
    F = np.array(F); S = np.array(S); T = P[F]; fn = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]); key = np.unique(P.round(3), axis=0, return_inverse=True)[1].ravel()[F]; fu = unit(fn); N = np.zeros((len(F), 3, 3)); order = {}
    for f, tri in enumerate(key):
        for c in tri: order.setdefault((c, S[f]), []).append(f)
    for f, tri in enumerate(key):
        for j, c in enumerate(tri): g = np.array(order[(c, S[f])]); g = g[(fu[g] @ fu[f]) > .72]; N[f, j] = unit(fn[g].sum(0))
    def look(uv, s):
        n = len(s); c, me, ro = np.zeros((n, 3)), np.zeros(n), np.zeros(n); p = uv['At']; grain = .5 + .5 * np.sin(p[:, 0] * 1.9 + np.sin(p[:, 1] * 5 + p[:, 2] * 3.1) * 1.4)
        for i, k in enumerate(names): m_ = s == i; c[m_], me[m_], ro[m_] = TINT[k]
        return c * (.72 + .5 * grain)[:, None], ro, me, 0, np.ones(n), None
    return dict(P=P, F=F, N=N, UV=dict(At=P[F]), S=S, look=look)

# ---------------------------------------------------------------- goods, made with the weapon kit
ik.SURFACES.update(amber=((1., .50, .08), 0, .1, .75, 0), ice=((.16, .62, 1.), 0, .1, .8, 0), rose=((1., .10, .16), 0, .1, .75, 0), balm=((.20, 1., .30), 0, .1, .6, 0), salve=((.18, .48, .16), 0, .22, 0, 0),
    clay=((.36, .13, .065), 0, .55, 0, 2), linen=((.62, .52, .36), 0, .9, 0, 2), frond=((.50, .44, .03), .0, .34, 0, 0), frondDark=((.20, .27, .02), 0, .4, 0, 0), stem=((.16, .20, .04), 0, .5, 0, 0), shard=((.05, .78, .70), 0, .08, .9, 0))
ik.INDEX = {n: i for i, n in enumerate(ik.SURFACES)}; ik.Maker.add.__globals__['INDEX'] = ik.INDEX; assert len(ik.SURFACES) <= ik.SLOTS
def made(m, charge=.7):
    V, F = m.corners(); P, N = V[:, :3] * (1, -1, 1), V[:, 3:6] * (1, -1, 1); return [dict(P=P, F=F, N=N[F], UV=dict(Detail=V[F, 6:8].astype(float), Material=V[F, 8:10].astype(float), Shade=V[F, 10:12].astype(float)), S=np.zeros(len(F), int), look=ik.surface(charge))]
X, Y, Z = np.eye(3)
def coil(gem, metal='copper', frame='brass'):
    m = Maker(0); t = np.linspace(0, 1, 420); a = t * 2 * np.pi * 5; r = 3.25
    m.tube(np.stack([np.cos(a) * r, np.sin(a) * r, -3.3 + 6.6 * t], 1), .40, metal, 9, dome=True)
    for z, s in ((-4.1, 1), (4.1, -1)):
        m.lathe((0, 0, z), Z, [(-.75, 3.2), (-.62, 4.1), (-.3, 4.4), (.3, 4.4), (.62, 4.1), (.75, 3.2)], 'iron', 40); m.lathe((0, 0, z), Z, [(-.32, 4.35), (-.2, 4.72), (.2, 4.72), (.32, 4.35)], frame, 40, caps=(False, False))
        m.lathe((0, 0, z - .7 * s), Z * -s, [(0, 3.1), (.45, 3.0), (.6, 2.5)], frame, 32)
    for k in range(4): c = k * np.pi / 2 + .4; p = np.array((np.cos(c), np.sin(c), 0)) * 4.25; m.tube([p - Z * 4, p, p + Z * 4], .34, frame, 9)
    m.lathe((0, 0, 0), Z, [(-4, 2.3), (-3, 2.75), (3, 2.75), (4, 2.3)], gem, 28, fill=.0); m.lathe((0, 0, 4.7), Z, [(0, 2.5), (.5, 2.4), (1.2, 1.9), (1.7, 1.1), (1.9, .2)], gem, 30)
    return made(m, 1.)
def salve():
    m = Maker(0); m.lathe((0, 0, 0), Z, [(-4.6, 2.6), (-4.3, 3.4), (-3, 4.5), (-.8, 5.1), (1.2, 4.7), (2.6, 3.7), (3.1, 3.4), (3.5, 3.7), (4, 3.75)], 'glazeTeal', 52, caps=(True, False), crease=60)
    m.lathe((0, 0, 0), Z, [(3.2, 3.5), (4.3, 3.55), (5.1, 2.7), (5.5, 1.2)], 'linen', 40); t = np.linspace(0, 2 * np.pi, 60)[:-1]; m.tube(np.stack([np.cos(t) * 3.78, np.sin(t) * 3.78, 3.25 + .08 * np.sin(t * 3)], 1), .3, 'ochreCord', 8, closed=True, strands=60)
    for k in range(18): c = k * np.pi / 9; w = .28 + .1 * (k % 2); p = np.array((np.cos(c), np.sin(c), 0)); m.tube([p * 3.6 + Z * 3.2, p * 4.35 + Z * 2.5, p * (4.7 + w) + Z * 1.7], [.55, .6, .25], 'linen', 7, flat=.5)
    m.lathe((0, 0, 0), Z, [(-1.5, 5.06), (-1.2, 5.22), (-.4, 5.22), (-.1, 5.06)], 'gold', 52, caps=(False, False)); f = np.radians(-68); d = np.array((np.cos(f), np.sin(f), 0)); m.lathe(d * 4.95 - Z * .8, d, [(0, 1.5), (.35, 1.4), (.6, .9)], 'gold', 26); m.lathe(d * 5.35 - Z * .8, d, [(0, 1.02), (.4, .8), (.6, .3)], 'balm', 22)
    return made(m, .8)
def sunleaf():
    m = Maker(0); stem = bezier([(0, 0, -7), (.3, 0, -2), (-.2, 0, 3), (.1, 0, 5)], 24); m.tube(stem, np.linspace(.42, .22, 24), 'stem', 9, dome=True)
    def leaf(at, d, side, L, w, mat, cup):
        d = unit(d); s = unit(side - d * (side @ d)); n = np.cross(d, s); t = np.linspace(0, 1, 15); wid = w * np.sin(np.pi * t ** .72) ** .9 + .03; R = []
        for k, a in enumerate(t):
            c = at + d * L * a + n * (cup * np.sin(a * 2.6)); u = np.linspace(-1, 1, 9); top = [c + s * wid[k] * v + n * (abs(v) ** 1.5 * wid[k] * .45) for v in u]; bot = [p - n * .09 for p in top[::-1]]; R.append(top + bot)
        m.loft(np.array(R), mat, crease=50); m.tube([at + d * L * a + n * (cup * np.sin(a * 2.6) + .05) for a in t], np.linspace(.17, .04, 15), 'stem', 6)
    for i, (z, L, w) in enumerate(((-3.2, 6.4, 1.75), (-.6, 6.2, 1.7), (2., 5.2, 1.45))):
        for sg in (-1, 1): leaf(np.array((0, 0, z + .5 * (sg > 0))), np.array((sg * .9, -.25, .62 + .1 * i)), np.array((0, -.45, 1.)) if sg < 0 else np.array((0, .45, -1.)), L, w, 'frond' if (i + (sg > 0)) % 2 else 'frondDark', .7 * (1 if sg < 0 else 1))
    leaf(np.array((0, 0, 4.6)), np.array((.12, -.2, 1.)), np.array((1., .1, 0)), 5.2, 1.5, 'frond', .5); return made(m)
def shards():
    m = Maker(0)
    for at, d, L, r in (((0, 0, 0), (.1, 0, 1), 9, 2.1), ((2.3, .4, -.6), (.55, .1, 1), 6, 1.45), ((-2.2, .2, -.8), (-.5, -.1, 1), 5.4, 1.35), ((.6, -1.8, -1.2), (.15, -.5, 1), 4.2, 1.2)):
        m.lathe(at, d, [(-1.2, r * .55), (0, r), (L * .62, r * .86), (L, .02)], 'shard', 6, crease=10)
    m.lathe((0, 0, -1.4), Z, [(-.8, 2.6), (-.2, 3.9), (.4, 3.5), (.8, 2.)], 'iron', 9, crease=20); return made(m, .25)
def salvage():
    m = Maker(0); n = 9; pts = []
    for k in range(n):
        for a, r in ((-.30, 4.5), (-.19, 5.9), (.19, 5.9), (.30, 4.5)): c = (k + a) * 2 * np.pi / n; pts.append((np.cos(c) * r, np.sin(c) * r))
    m.prism(pts, (0, 0, 0), X, Z, -.9, .9, .28, 'copper', inner=(.5, .7)); m.lathe((0, 1.5, 0), -Y, [(0, 3.4), (2.6, 3.4), (2.9, 3.1), (2.9, 2.2), (2.5, 1.9)], 'iron', 40)
    m.lathe((0, 1., 0), -Y, [(0, 1.7), (3.1, 1.7), (3.5, 1.35), (3.7, .8)], 'brass', 6, crease=18)
    for k in range(6): c = k * np.pi / 3 + .3; m.rivet((np.cos(c) * 3.9, -.9, np.sin(c) * 3.9), (0, -1, 0), .42, 'brass')
    return made(m)

def implement(name, az, el, roll, focus, move=0., charge=.55, **k):
    import json; info = json.loads((ik.MESH / 'implements.json').read_text())['pieces'][name]; U = np.eye(4); U[:3, :3] = np.array([[0, 1, 0], [0, 0, 1], [1, 0, 0]], float)
    return shoot([ik.drawable(name, 0, U, move, info['pivot'], ik.surface(charge))], az, el, roll, focus=focus, **k)
up = lambda z: lambda P: P[:, 2] > z
def long(part, az, el, roll, lo, **k):
    """A shaft along +X stood upright, leaning, and cut by the frame below lo."""
    R = np.array([[0, 1, 0], [0, 0, 1], [1, 0, 0]], float); part = dict(part, P=part['P'] @ R.T, N=part['N'] @ R.T); return shoot([part], az, el, roll, focus=up(lo), **k)

JOBS = dict(
    ReedCrown=lambda: shoot(worn((FT, 'SKM_ReedCrown')), 24, 6, gain=1.25),
    ForgeVisor=lambda: shoot(worn((W_, 'SKM_ForgeVisor')), 32, 4, gain=1.5),
    WeaverCoat=lambda: shoot(worn((W_, 'SKM_WeaverCoat'), (W_, 'SKM_WeaverEpaulettes'), pose='relaxed'), 18, 6, fill=.94, gain=1.3),
    FoundryCuirass=lambda: shoot(worn((W_, 'SKM_FoundryCuirass'), (W_, 'SKM_FoundrySpaulders'), pose='relaxed'), 20, 6, fill=.94, gain=1.5),
    CopperGuards=lambda: shoot(worn((FT, 'SKM_SpoolGuards'), keep=lambda c: c[:, 0] > 0), 78, 12, 24, fill=.96, gain=1.3),
    BullGauntlets=lambda: shoot(worn((W_, 'SKM_BullGauntlets'), keep=lambda c: c[:, 0] > 0), 20, 14, 0, fill=.92, gain=1.5),
    ReedGaiters=lambda: shoot(worn((W_, 'SKM_ReedGaiters')), 24, 6, fill=.94, gain=1.25),
    FurnaceGreaves=lambda: shoot(worn((W_, 'SKM_FurnaceGreaves')), 24, 6, fill=.94, gain=1.5),
    ReedCharm=lambda: shoot(worn((W_, 'SKM_ReedCharm')), 192, 6, fill=.94, gain=1.25),
    HoundMantle=lambda: shoot(worn((SK, 'SKM_SeekerMantle')), 206, 26, fill=.98, gain=1.5),
    ArcSpear=lambda: long(solid(baked()['SM_Spear']), 24, 0, 42, 84, fill=1.0, gain=1.2),
    HunterBow=lambda: shoot([solid(stout(baked()['SM_Bow'])), *bowstring()], 8, 0, -38, fill=1.02, gain=1.5),
    ShockMaul=lambda: implement('Maul', 62, 8, 38, up(28), fill=.9, gain=1.3),
    PulseStaff=lambda: implement('Sling', 12, 4, 36, up(40), fill=.92, gain=1.15),
    MenderStaff=lambda: implement('Mender', 14, 4, 34, up(40), move=1., fill=.92, gain=1.15),
    FocusCoil=lambda: shoot(coil('amber'), 20, 22, 24, gain=1.2), FrostCoil=lambda: shoot(coil('ice', 'steel'), 20, 22, 24, gain=1.2),
    TearCoil=lambda: shoot(coil('rose', 'iron'), 20, 22, 24, gain=1.25), MendingCoil=lambda: shoot(coil('balm', 'gold', 'gold'), 20, 22, 24, gain=1.15),
    HealingSalve=lambda: shoot(salve(), 22, 16, gain=1.3), Sunleaf=lambda: shoot(sunleaf(), 8, 8, 12, gain=1.25),
    Shards=lambda: shoot(shards(), 10, 12, gain=1.1), Salvage=lambda: shoot(salvage(), 24, 14, gain=1.2))
def stout(m, k=2.1):
    """Thickens the limbs for a small picture, keeping their line."""
    for i, (x, y, z) in enumerate(m.v):
        t = abs(z) / 70; c = -1.5 + 5.5 * math.sin(t * math.pi * .8) - 21 * t ** 3 + 46.8 * max(0, t - .88); m.v[i] = (c + (x - c) * k, y * k, z)
    return m
def bowstring():
    b = baked(); m = type(b['SM_Bow'])(); limb = lambda z: (-1.5 + 5.5 * math.sin(z / 70 * math.pi * .8) - 21 * (z / 70) ** 3 + 46.8 * max(0, z / 70 - .88), 0, z); x, _, z = limb(68.5)
    m.tube('string', [(x, 0, -z), (-34, 0, 0), (x, 0, z)], .75, 7); m.tube('wood', [(-34, 0, 0), (0, 0, 0), (34, 0, 0)], 1.35, 8); m.tube('steel', [(33, 0, 0), (35, 0, 0), (50, 0, 0)], [1.2, 4.4, .05], 8)
    return [solid(m)]
if __name__ == '__main__':
    for n in sys.argv[1:] or JOBS: save(n, JOBS[n]())
