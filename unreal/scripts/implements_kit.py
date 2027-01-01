"""Tools for the Shock-Maul, the Elemental Sling and the Mender's Staff. Plain numpy, run with Blender's own Python and without Blender.

Weapon space is the spear's: centimetres, +X along the shaft to the head, origin in the right fist, -Z the way knuckles and blow travel.
Modelling is right-handed. Unreal's Y is turned over once, in Maker.corners, the way armory_build.py does it.
"""
import json, struct, sys; from pathlib import Path; sys.path.insert(0, str(Path(__file__).parent))
import numpy as np
import wardrobe_kit as wk
from functools import lru_cache
from wardrobe_kit import ROOT, mix, smooth, unit, write_png
ART = ROOT / 'assets/implements'; MESH, TEX, WORK, QA = (ART / n for n in ('mesh', 'tex', 'work', 'qa'))
wk.WORK = WORK  # shrunken copies of other people's sheets stay in our own ignored folder
TILE = 6.       # centimetres of surface to one repeat of the detail sheets, as on the armory
SLOTS = 64
STRIDE = 14     # floats to a vertex: place, normal, detail, (palette, fill), (shade, wear), (joint, amount)
RIGID, RAM, SPIN, FAN = 0, 1, 2, 3

# name: colour, metal, rough, glow, kind, and what it shows of: crackle, planish, wood grain, heat. Kinds are the armory's: 1 hide, 2 cloth, 3 metal, 4 wood, 6 bone, 7 cord, 0 plain.
SURFACES = dict(
    oxblood=((.216, .036, .025), 0, .9, 0, 2), oxbloodHide=((.155, .029, .022), 0, .66, 0, 1), ochreCord=((.397, .22, .056), 0, .84, 0, 7), tealCord=((.030, .150, .150), 0, .82, 0, 7), leather=((.235, .127, .068), 0, .66, 0, 1),
    leatherDark=((.107, .061, .038), 0, .7, 0, 1), leatherLight=((.418, .266, .133), 0, .68, 0, 1), petrol=((.019, .114, .122), 0, .5, 0, 1), hemp=((.434, .323, .162), 0, .9, 0, 7), bone=((.644, .546, .361), 0, .52, 0, 6),
    boneShade=((.392, .296, .159), 0, .66, 0, 6), reed=((.716, .61, .392), 0, .6, 0, 6), bogwood=((.060, .030, .017), 0, .46, 0, 4, 0, 0, 1), ash=((.50, .335, .175), 0, .5, 0, 4, 0, 0, 1), steel=((.30, .315, .325), .92, .33, 0, 3, 0, .35, 0, 1),
    iron=((.060, .060, .064), .85, .44, 0, 3, 0, 1, 0, 1), brass=((.381, .202, .056), .75, .42, 0, 3), verdigris=((.098, .212, .175), .28, .52, 0, 3), copper=((.52, .165, .060), .82, .36, 0, 3, 0, .2, 0, 1), copperDeep=((.156, .051, .022), .7, .48, 0, 3, 0, .3, 0, 1),
    porcelain=((.74, .70, .60), 0, .2, 0, 0, 1), porcelainShade=((.46, .41, .32), 0, .34, 0, 0, 1), glazeRed=((.235, .034, .022), 0, .16, 0, 0, .6), glazeTeal=((.016, .120, .125), 0, .15, 0, 0, .6), gold=((.84, .545, .165), .95, .27, 0, 3, 0, .25),
    goldDeep=((.44, .25, .065), .9, .4, 0, 3, 0, .5), leaf=((.006, .155, .052), .1, .13, 0, 0, .15), leafPale=((.040, .285, .085), .1, .14, 0, 0, .15), ember=((1., .47, .105), 0, .4, 2.4, 0), volt=((.045, .60, 1.), 0, .1, 1.7, 0),
    bloom=((.74, 1., .36), 0, .1, 1.3, 0), conduit=((.028, .745, .624), 0, .28, 1., 0), void=((.007, .005, .004), 0, .95, 0, 1))
INDEX = {n: i for i, n in enumerate(SURFACES)}

def palette():
    """One column for each surface. Rows: root of colour, crackle. Metal, roughness, glow / 4, planish. Fibre, worked metal, hide, wood grain. Rub, green, cord, heat."""
    A = np.zeros((4, SLOTS, 4))
    for i, (name, s) in enumerate(SURFACES.items()):
        rgb, metal, rough, glow, k, crack, planish, grain, heat = (*s, 0, 0, 0, 0)[:9]; green = {'verdigris': .35, 'brass': .7, 'copper': .55, 'copperDeep': .6}.get(name, 0)
        A[0, i] = *np.sqrt(rgb), crack; A[1, i] = metal, rough, glow / 4, planish; A[2, i] = (k in (2, 6)) * (.9 if k == 2 else .3) + (k == 4) * .35, k == 3, k == 1, grain; A[3, i] = {3: .95, 1: .14, 4: .2, 6: .12}.get(k, .1 if crack else 0), green, k == 7, heat
    return A
def craft():
    """Six centimetres again. R and G lean each hammer mark, B is the glaze's crackle, A is long wood grain. Periodic, seeded."""
    N = 1024; rng = np.random.default_rng(41)
    def cells(count, cut):
        p = rng.random((count, 2)) * N; d1, d2 = np.full((N, N), 1e9, np.float32), np.full((N, N), 1e9, np.float32); dy, dx, w = np.zeros((N, N), np.float32), np.zeros((N, N), np.float32), cut
        for y, x in p:
            ys, xs = np.arange(int(y) - w, int(y) + w), np.arange(int(x) - w, int(x) + w); a, b = np.meshgrid(ys - y, xs - x, indexing='ij'); d = np.hypot(a, b).astype(np.float32); s = np.ix_(ys % N, xs % N); o1, o2 = d1[s], d2[s]; hit = d < o1; d2[s] = np.where(hit, o1, np.minimum(o2, d)); d1[s] = np.minimum(o1, d); dy[s] = np.where(hit, a, dy[s]); dx[s] = np.where(hit, b, dx[s])
        return d1, np.minimum(d2, 1e3), dy, dx
    fy, fx = np.meshgrid(np.fft.fftfreq(N) * N, np.fft.fftfreq(N) * N, indexing='ij')
    def band(sx, sy, lo): s = np.fft.fft2(rng.standard_normal((N, N))) * np.exp(-(fx / sx) ** 2 - (fy / sy) ** 2) * (1 - np.exp(-(fx ** 2 + fy ** 2) / lo ** 2)); a = np.fft.ifft2(s).real; return a / a.std()
    d1, d2, dy, dx = cells(190, 130); flat = smooth(0, 9, d2 - d1) * np.clip(d1 / 46, 0, 1); ang = np.maximum(np.hypot(dx, dy), 1e-3); sx, sy = dx / ang * flat, dy / ang * flat  # shallow bowls that meet at soft ridges
    e1, e2, _, _ = cells(330, 120); crack = 1 - smooth(.8, 3.2, e2 - e1); e1, e2, _, _ = cells(1500, 64); crack = np.maximum(crack, (1 - smooth(.4, 2., e2 - e1)) * .45 * np.clip(band(5, 5, 1) * .8 + .4, 0, 1))
    grain = band(70, 2.2, 5) * .7 + band(190, 3.5, 30) * .55; grain = .5 + .5 * np.tanh(grain * .8); return np.dstack([.5 + .5 * sx, .5 - .5 * sy, np.clip(crack, 0, 1), grain])
def sheets(): TEX.mkdir(parents=True, exist_ok=True); write_png(TEX / 'T_Implements_Palette.png', palette()); write_png(TEX / 'T_Implements_Craft.png', craft())

def raster(P2, Zs, F, h, w):
    """wardrobe_kit's raster with the same answers in a fraction of the time: each triangle visits only its own box of pixels."""
    depth, who, bary = np.full(h * w, np.inf), np.full(h * w, -1), np.zeros((h * w, 2), np.float32); T = P2[F]; z3 = Zs[F]; area = (T[:, 1, 0] - T[:, 0, 0]) * (T[:, 2, 1] - T[:, 0, 1]) - (T[:, 2, 0] - T[:, 0, 0]) * (T[:, 1, 1] - T[:, 0, 1]); ok = (np.abs(area) > 1e-9) & np.isfinite(T).all((1, 2)) & (z3.min(1) > 1); lo, hi = np.zeros((len(F), 2), int), np.zeros((len(F), 2), int)
    lo[ok] = np.clip(np.floor(T[ok].min(1) - .5), 0, (w, h)); hi[ok] = np.clip(np.ceil(T[ok].max(1) + .5), 0, (w, h)); size = np.maximum(hi - lo, 0); count = size.prod(1); f = np.nonzero(ok & (count > 0))[0]; total = np.cumsum(count[f]); cuts = np.searchsorted(total, np.arange(400000, total[-1] if len(f) else 0, 400000)); cuts = np.unique(np.concatenate([[0], cuts, [len(f)]]))
    for a, b in zip(cuts, cuts[1:]):
        g = f[a:b]; n = count[g]; i = np.repeat(g, n); k = np.arange(len(i)) - np.repeat(np.cumsum(n) - n, n); wide = size[i, 0]; x, y = lo[i, 0] + k % wide, lo[i, 1] + k // wide; t = T[i]; px, py = x + .5 - t[:, 0, 0], y + .5 - t[:, 0, 1]; b1 = (px * (t[:, 2, 1] - t[:, 0, 1]) - py * (t[:, 2, 0] - t[:, 0, 0])) / area[i]; b2 = (py * (t[:, 1, 0] - t[:, 0, 0]) - px * (t[:, 1, 1] - t[:, 0, 1])) / area[i]
        m = (b1 >= -1e-4) & (b2 >= -1e-4) & (b1 + b2 <= 1.0001); i, b1, b2, q = i[m], b1[m], b2[m], (y * w + x)[m]; z = z3[i, 0] * (1 - b1 - b2) + z3[i, 1] * b1 + z3[i, 2] * b2; m = z < depth[q]; i, b1, b2, q, z = i[m], b1[m], b2[m], q[m], z[m]; o = np.argsort(-z, kind='stable'); q = q[o]; depth[q], who[q] = z[o], i[o]; bary[q, 0], bary[q, 1] = b1[o], b2[o]
    return depth, who, bary
wk.raster = raster
class Sheet:
    """A texture kept as bytes. Only the texels asked for become numbers from 0 to 1, which keeps a dressed figure under 500 MB."""
    def __init__(s, A): s.A = A; s.shape = A.shape
    def __getitem__(s, k): return s.A[k].astype(np.float32) / 255
_read_png = wk.read_png.__wrapped__
@lru_cache(None)
def read_png(path, width): return Sheet((_read_png(path, min(width, 1024)) * 255 + .5).astype(np.uint8))  # 1024 is plenty for a figure 400 pixels tall
wk.read_png = read_png

# ---------------------------------------------------------------- outlines
def ring2(r, n, turn=0.): t = np.arange(n) * 2 * np.pi / n + turn; return np.stack([np.cos(t) * r, np.sin(t) * r], 1)
def rounded(pts, r, n=3):
    """Rounds the corners of a polygon. r is one radius or one for each corner."""
    P = np.array(pts, float); out = []; r = np.broadcast_to(r, len(P))
    for i, p in enumerate(P):
        a, b = unit(P[i - 1] - p), unit(P[(i + 1) % len(P)] - p); half = np.arccos(np.clip(a @ b, -1, 1)) / 2
        if r[i] <= 0 or n < 1 or half > 1.5: out.append(p); continue
        cut = r[i] / np.tan(half); q = np.linspace(0, 1, n + 1)[:, None]; A, B = p + a * cut, p + b * cut; out += list((1 - q) ** 2 * A + 2 * q * (1 - q) * p + q ** 2 * B)
    return np.array(out)
def box2(hx, hy, cut=0., r=0., n=2):
    """A rectangle with its corners cut off at 45 degrees and then rounded."""
    c = [(hx, -hy + cut), (hx, hy - cut), (hx - cut, hy), (-hx + cut, hy), (-hx, hy - cut), (-hx, -hy + cut), (-hx + cut, -hy), (hx - cut, -hy)] if cut else [(hx, -hy), (hx, hy), (-hx, hy), (-hx, -hy)]; return rounded(c, r, n) if r else np.array(c, float)
def resample(P, step):
    """Adds points along long sides, keeping every corner."""
    Q = np.vstack([P, P[:1]]); return np.vstack([a + (b - a) * np.linspace(0, 1, max(1, int(np.ceil(np.linalg.norm(b - a) / step))), endpoint=False)[:, None] for a, b in zip(Q, Q[1:])])
def inset(P, d):
    """Moves every side of an anticlockwise outline inwards by d."""
    e = unit(np.roll(P, -1, 0) - P); n = np.stack([-e[:, 1], e[:, 0]], 1); m = np.roll(n, 1, 0); return P + (n + m) / np.maximum(1 + (n * m).sum(1, keepdims=True), .35) * np.broadcast_to(d, len(P))[:, None]
def bezier(pts, n):
    """Catmull-Rom through the points, evenly walked."""
    P = np.array(pts, float); Q = np.vstack([2 * P[0] - P[1], P, 2 * P[-1] - P[-2]]); t = np.linspace(0, 1, 13)[:-1, None]; C = np.vstack([*(.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t ** 2 + (3 * b - a - 3 * c + d) * t ** 3) for a, b, c, d in zip(Q, Q[1:], Q[2:], Q[3:])), P[-1:]]); L = np.append(0, np.cumsum(np.linalg.norm(np.diff(C, axis=0), axis=1))); s = np.linspace(0, L[-1], n); return np.stack([np.interp(s, L, C[:, i]) for i in range(C.shape[1])], 1)

# ---------------------------------------------------------------- building
X, Y, Z = np.eye(3)
class Maker:
    """One weapon at one level of detail. Level 0 is near, 1 from seven metres, 2 from eighteen."""
    def __init__(s, level): s.level = level; s.P, s.F, s.N, s.U, s.M, s.fill, s.wear, s.J = ([] for _ in range(8)); s.n = 0
    def q(s, *by_level): return by_level[min(s.level, len(by_level) - 1)]
    def add(s, P, F, U, mat, crease=40., fill=0., wear=None, joint=(RIGID, 0.)):
        """F is quads or triangles over P, U the corners in centimetres. mat is a name, or one index for each face. fill and the joint's amount may vary by point."""
        P = np.asarray(P, float); F = np.asarray(F); U = np.asarray(U, float) / TILE; M = np.full(len(F), INDEX[mat]) if isinstance(mat, str) else np.asarray(mat)
        if F.shape[1] == 4: F, U, M = np.vstack([F[:, [0, 1, 2]], F[:, [0, 2, 3]]]), np.vstack([U[:, [0, 1, 2]], U[:, [0, 2, 3]]]), np.tile(M, 2)
        T = P[F]; fn = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]); area = np.linalg.norm(fn, axis=1); ok = area > 1e-6; F, U, M, fn, T = F[ok], U[ok], M[ok], fn[ok] / area[ok, None], T[ok]
        a, b = np.roll(T, -1, 1) - T, np.roll(T, 1, 1) - T; ang = np.arccos(np.clip((unit(a) * unit(b)).sum(2), -1, 1)).ravel(); v = F.ravel(); own = np.repeat(np.arange(len(F)), 3)
        order = np.argsort(v, kind='stable'); count = np.bincount(v, minlength=len(P)); start = np.cumsum(count) - count; k = count[v]; i = np.repeat(np.arange(len(v)), k); j = order[start[v[i]] + np.arange(len(i)) - np.repeat(np.cumsum(k) - k, k)]; near = (fn[own[i]] * fn[own[j]]).sum(1) > np.cos(np.radians(crease)); N = np.stack([np.bincount(i[near], fn[own[j[near]], c] * ang[j[near]], len(v)) for c in range(3)], 1); N = unit(N).reshape(-1, 3, 3)
        if wear is None:  # how far a point stands proud of its neighbours
            vn = unit(np.stack([np.bincount(v, fn[own, c] * ang, len(P)) for c in range(3)], 1)); e = np.vstack([F[:, [0, 1]], F[:, [1, 2]], F[:, [2, 0]]]); d = P[e[:, 0]] - P[e[:, 1]]; rise = (d * vn[e[:, 0]]).sum(1) / np.maximum(np.linalg.norm(d, axis=1), 1e-9); wear = smooth(.13, .5, np.bincount(e[:, 0], rise, len(P)) / np.maximum(np.bincount(e[:, 0], minlength=len(P)), 1))
        kind, amount = joint; s.P.append(P); s.F.append(F + s.n); s.N.append(N); s.U.append(U); s.M.append(M); s.fill.append(np.broadcast_to(np.asarray(fill, float), len(P))); s.wear.append(np.broadcast_to(np.asarray(wear, float), len(P))); s.J.append(np.stack([np.full(len(P), float(kind)), np.broadcast_to(np.asarray(amount, float), len(P))], 1)); s.n += len(P)
    def loft(s, R, mat, turns=None, caps=(True, True), closed=False, **more):
        """Rings of points, each anticlockwise seen from the end the rings run to. turns is how many repeats of the sheet go round."""
        R = np.asarray(R, float); n, m = R.shape[:2]; flat = R.reshape(-1, 3); mid = R.mean(1); run = np.append(0, np.cumsum(np.linalg.norm(np.diff(mid, axis=0), axis=1) + .6 * np.abs(np.diff(np.linalg.norm(R - mid[:, None], axis=2).mean(1))))); wide = np.linalg.norm(np.roll(R, -1, 1) - R, axis=2).sum(1).max(); turns = turns or max(1, round(wide / TILE)); i, j = (x.ravel() for x in np.meshgrid(np.arange(n if closed else n - 1), np.arange(m), indexing='ij')); i2, j2 = (i + 1) % n, (j + 1) % m; F = np.stack([i * m + j, i * m + j2, i2 * m + j2, i2 * m + j], 1); run = np.append(run, run[-1] + np.linalg.norm(mid[0] - mid[-1])); u = lambda k: k / m * turns * TILE; U = np.stack([np.stack([u(a), run[b]], 1) for a, b in ((j, i), (j + 1, i), (j + 1, i + 1), (j, i + 1))], 1)
        V = flat; extra = {k: more[k] for k in ('fill', 'wear') if k in more and np.ndim(more[k])}; amount = more.get('joint', (0, 0.))
        if not closed and any(caps):
            V = np.vstack([flat, mid[0], mid[-1]]); j = np.arange(m); j2 = (j + 1) % m; e = (n - 1) * m; fans = []
            if caps[0]: fans.append(np.stack([np.full(m, n * m), j2, j, j], 1))
            if caps[1]: fans.append(np.stack([np.full(m, n * m + 1), e + j, e + j2, e + j2], 1))
            fans = np.vstack(fans); F = np.vstack([F, fans]); r = np.linalg.norm(V[fans] - mid[0 if caps[0] else -1], axis=2); th = 2 * np.pi * (fans % m) / m; U = np.vstack([U, np.stack([np.cos(th) * r, np.sin(th) * r], 2) * (fans < n * m)[..., None]]); pad = lambda a: np.concatenate([a, a[:1], a[-1:]])
            for k in extra: more[k] = pad(np.asarray(more[k], float))
            if np.ndim(amount[1]): more['joint'] = (amount[0], pad(np.asarray(amount[1], float)))
        s.add(V, F, U, mat, **more)
    def tube(s, path, rad, mat, sides=8, closed=False, flat=1., up=None, caps=(True, True), dome=False, strands=0, **more):
        """A round or flattened section along a path. strands says how many cords twist round it."""
        P = np.asarray(path, float); rad = np.broadcast_to(np.asarray(rad, float), len(P))
        if dome and not closed: e0, e1 = unit(P[0] - P[1]) * rad[0], unit(P[-1] - P[-2]) * rad[-1]; P = np.vstack([P[0] + e0 * .8, P[0] + e0 * .45, P, P[-1] + e1 * .45, P[-1] + e1 * .8]); rad = np.concatenate([[rad[0] * .45, rad[0] * .86], rad, [rad[-1] * .86, rad[-1] * .45]])
        if dome and not closed: more = {k: np.concatenate([np.repeat(v[:1], 2), v, np.repeat(v[-1:], 2)]) if k in ('fill', 'wear') and np.ndim(v) else v for k, v in more.items()}
        T = unit(np.roll(P, -1, 0) - np.roll(P, 1, 0)) if closed else unit(np.gradient(P, axis=0)); ref = np.array((.13, .2, .97)) if up is None else np.asarray(up, float); A = unit(np.broadcast_to(ref, P.shape) - T * (np.broadcast_to(ref, P.shape) * T).sum(1, keepdims=True)); B = np.cross(T, A); t = np.arange(sides) * 2 * np.pi / sides; R = P[:, None] + (A[:, None] * (np.cos(t) * flat)[None, :, None] + B[:, None] * np.sin(t)[None, :, None]) * rad[:, None, None]
        for k in ('fill', 'wear'):
            if k in more and np.ndim(more[k]): more[k] = np.repeat(np.asarray(more[k], float), sides)
        if 'joint' in more and np.ndim(more['joint'][1]): more['joint'] = (more['joint'][0], np.repeat(more['joint'][1], sides))
        s.loft(R, mat, turns=strands / 20 if strands else None, caps=caps, closed=closed, crease=more.pop('crease', 62), **more)
    def lathe(s, at, axis, rows, mat, sides=16, flat=1., up=None, caps=(True, True), **more):
        """Turned about an axis. Rows are (along, radius), from the back to the front."""
        z = unit(axis); a = unit(np.cross(z, (.2, .1, .97) if abs(z[2]) < .9 else X)) if up is None else unit(np.asarray(up, float) - z * (np.asarray(up, float) @ z)); b = np.cross(z, a); t = np.arange(sides) * 2 * np.pi / sides; R = np.array([np.asarray(at, float) + z * o + (a * np.cos(t)[:, None] * flat + b * np.sin(t)[:, None]) * max(r, .012) for o, r in rows])
        for k in ('fill', 'wear'):
            if k in more and np.ndim(more[k]): more[k] = np.repeat(np.asarray(more[k], float), sides)
        s.loft(R, mat, caps=caps, crease=more.pop('crease', 38), **more)
    def prism(s, outline, at, a, b, lo, hi, bevel, mat, soft=1, taper=1., inner=(), warp=None, **more):
        """An outline pushed along a x b from lo to hi with rounded edges: blocks, fins, straps, leaves. inner adds rings across the faces, which warp may then bend. fill may be a function of (a, b, n)."""
        P = np.asarray(outline, float); a, b = np.asarray(a, float), np.asarray(b, float); n = np.cross(a, b); bevel = np.broadcast_to(np.asarray(bevel, float), len(P)); rows = []
        for k in range(soft + 1): g = np.pi / 2 * k / soft; rows.append((1 - np.sin(g), lo, 1 - np.cos(g)))
        side = [(P * 1., inset(P, bevel * f), lo, bevel * h) for f, _, h in rows]; side = [(q, z + d) for _, q, z, d in side] + [(inset(P, bevel * f), hi - bevel * h) for f, _, h in rows[::-1]]; c = P.mean(0)
        side = [(c + (side[0][0] - c) * k, side[0][1]) for k in sorted(inner)] + side + [(c + (side[-1][0] - c) * k, side[-1][1]) for k in sorted(inner)[::-1]]; R = []
        for q, z in side: z = np.broadcast_to(z, len(q)); q = c + (q - c) * (1 + (taper - 1) * (z - lo) / (hi - lo))[:, None]; z = z + (warp(q) if warp else 0); R.append(np.asarray(at, float) + q[:, :1] * a + q[:, 1:] * b + z[:, None] * n)
        R = np.array(R); m = len(P); V = np.vstack([R.reshape(-1, 3), R[0].mean(0), R[-1].mean(0)])
        if warp: V[-2:] = [np.asarray(at, float) + c[0] * a + c[1] * b + (z + warp(c[None])[0]) * n for z in (lo, hi)]
        r = len(R); i, j = (x.ravel() for x in np.meshgrid(np.arange(r - 1), np.arange(m), indexing='ij')); j2 = (j + 1) % m; F = np.stack([i * m + j, i * m + j2, (i + 1) * m + j2, (i + 1) * m + j], 1); j = np.arange(m); j2 = (j + 1) % m; e = (r - 1) * m; F = np.vstack([F, np.stack([np.full(m, r * m), j2, j, j], 1), np.stack([np.full(m, r * m + 1), e + j, e + j2, e + j2], 1)])
        T = V[F]; fn = np.abs(unit(np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0])) @ n); flat = np.stack([(T - at) @ a, (T - at) @ b], 2); more = dict(more, fill=more['fill']((V - at) @ np.stack([a, b, n], 1))) if callable(more.get('fill')) else more; run = np.append(0, np.cumsum(np.linalg.norm(np.roll(P, -1, 0) - P, axis=1))); col = np.minimum(F % m, m - 1); wrap = (F % m == 0) & ((F % m).max(1, keepdims=True) == m - 1) & (m > 2); wall = np.stack([run[np.where(wrap, m, col)], (T - at) @ n], 2); s.add(V, F, np.where((fn > .5)[:, None, None], flat, wall), mat, crease=more.pop('crease', 34 if soft > 1 else 30), **more)
    def wrap(s, x0, x1, r, mat, pitch=1.5, sides=12, proud=.16, at=None, **more):
        """Hide wound round the shaft in overlapping turns. at(x) gives the shaft's middle."""
        at = at or (lambda x: np.stack([x, x * 0, x * 0], 1)); turns = (x1 - x0) / pitch
        if s.level == 2: x = np.array((x0, x1)); return s.loft(at(x)[:, None] + s.disc(np.full(2, r + proud), 7), mat, crease=60, caps=(True, True))
        per = s.q(5, 3); x = np.linspace(x0, x1, int(turns * per) + 1); th = np.arange(sides) / sides; f = np.mod((x - x0)[:, None] / pitch - th[None], 1.); rr = r + proud * (.25 + .95 * np.clip(f / .72, 0, 1) ** .7 - 1.05 * smooth(.74, 1, f)); rr[[0, -1]] = r * .98; s.loft(at(x)[:, None] + s.disc(rr, sides), mat, crease=75, **more)
    def disc(s, r, sides): t = np.arange(sides) * 2 * np.pi / sides; r = np.asarray(r, float); r = r[:, None] if r.ndim == 1 else r; return np.stack(np.broadcast_arrays(0., r * np.cos(t), r * np.sin(t)), -1)
    def rivet(s, p, n, r=.45, mat='brass', **more):
        if s.level < 2: s.lathe(p, n, [(-.1, r), (r * .4, r * .92), (r * .78, r * .5)] if s.level == 0 else [(-.1, r), (r * .7, r * .55)], mat, s.q(8, 5), caps=(False, True), crease=70, **more)
    def braid(s, path, out, mats, r=.3, pitch=2.6, **more):
        """A plait of three cords. Far away it is one."""
        P = np.asarray(path, float)
        if s.level: return s.tube(P, r * 2, mats[0], 5, flat=.7, up=out, strands=3, **more)
        L = np.append(0, np.cumsum(np.linalg.norm(np.diff(P, axis=0), axis=1))); k = np.linspace(0, L[-1], max(6, int(L[-1] / pitch * 7))); Q = np.stack([np.interp(k, L, P[:, i]) for i in range(3)], 1); T = unit(np.gradient(Q, axis=0)); O = unit(np.broadcast_to(out, Q.shape) - T * (np.broadcast_to(out, Q.shape) * T).sum(1, keepdims=True)); S = np.cross(O, T); f = k / pitch * 2 * np.pi
        for j, m in enumerate(mats): p = f + j * 2 * np.pi / 3; s.tube(Q + S * (np.sin(p) * r * 1.4)[:, None] + O * (np.cos(2 * p) * r * .45)[:, None], r, m, 5, strands=2, **more)
    def binding(s, x0, x1, r, mat, cord=.17, at=None, sides=10):
        """Cord wound tightly round the shaft: ribs in the near mesh, a sleeve further off."""
        at = at or (lambda x: np.stack([x, x * 0, x * 0], 1)); n = max(2, int((x1 - x0) / (cord * 2)))
        if s.level == 0: x = np.linspace(x0, x1, n * 2 + 1); rr = np.where(np.arange(n * 2 + 1) % 2, r + cord, r + cord * .25); s.loft(at(x)[:, None] + s.disc(rr, sides), mat, turns=.15, crease=80)
        else: x = np.array((x0, x1)); s.loft(at(x)[:, None] + s.disc(np.full(2, r + cord), s.q(0, 8, 6)), mat, turns=.15, crease=60)

    # ------------------------------------------------------------ finishing
    def joined(s): return dict(P=np.vstack(s.P), F=np.vstack(s.F), N=np.vstack(s.N), U=np.vstack(s.U), M=np.concatenate(s.M), fill=np.concatenate(s.fill), wear=np.concatenate(s.wear), J=np.vstack(s.J))
    def corners(s):
        """One vertex for every different corner, in Unreal's axes, with baked shade. Returns vertices and triangles."""
        d = s.joined(); F = d['F']; v = F.ravel(); n = len(d['P']); N = d['N'].reshape(-1, 3); vn = unit(np.stack([np.bincount(v, N[:, c], n) for c in range(3)], 1)); ao = np.maximum(wk.occlusion(d['P'], vn, [(d['P'], F)], far=5.5, cell=.34, rays=26), 0)
        A = np.hstack([d['P'][v] * (1, -1, 1), N * (1, -1, 1), d['U'].reshape(-1, 2), ((np.repeat(d['M'], 3) + .5) / SLOTS)[:, None], d['fill'][v][:, None], ao[v][:, None], d['wear'][v][:, None], d['J'][v]]).astype(np.float32); A = np.hstack([A[:, :6].round(4), A[:, 6:].round(5)]) + 0.; A, back = np.unique(A, axis=0, return_inverse=True); return A, back.reshape(-1, 3)

def save(name, level, A, T): blob = struct.pack('<4sII', b'IMP1', len(A), len(T)) + A.astype('<f4').tobytes() + T.astype('<u4').tobytes(); MESH.mkdir(parents=True, exist_ok=True); (MESH / f'{name}.lod{level}.imp').write_bytes(blob); return blob
def read(name, level=0):
    b = (MESH / f'{name}.lod{level}.imp').read_bytes(); magic, nv, nt = struct.unpack_from('<4sII', b)
    if magic != b'IMP1' or len(b) != 12 + nv * STRIDE * 4 + nt * 12: raise ValueError(f'{name}.lod{level}.imp is damaged')
    return np.frombuffer(b, '<f4', nv * STRIDE, 12).reshape(nv, STRIDE).astype(float), np.frombuffer(b, '<u4', nt * 3, 12 + nv * STRIDE * 4).reshape(nt, 3).astype(int)

# ---------------------------------------------------------------- the material's joint and surface, as implements_import.py writes them
def moved(P, N, J, move, pivot):
    """Joints in Unreal's weapon space: the ram slides along Z, the cage spins about the shaft, leaves close about Z through the beacon."""
    P, N = P.copy(), N.copy(); k, a = np.round(J[:, 0]), J[:, 1]; P[k == RAM, 2] += a[k == RAM] * move
    for kind, ang, i, j, o in ((SPIN, a * move * 2 * np.pi, 1, 2, 0.), (FAN, a * (move - 1), 0, 1, pivot)):
        m = k == kind; c, s = np.cos(ang[m]), np.sin(ang[m])
        for V, off in ((P, o), (N, 0.)): x, y = V[m, i] - off, V[m, j]; V[m, i], V[m, j] = x * c - y * s + off, x * s + y * c
    return P, N
def temper(h): k = np.array([0, .3, .55, .78, 1.]); c = np.array([(1, 1, 1), (.95, .72, .42), (.55, .32, .34), (.27, .28, .55), (.34, .46, .66)]); return np.stack([np.interp(h, k, c[:, i]) for i in range(3)], 1)
def surface(charge=.35, pulse=0., live=1., eye=None):
    pal = palette(); det, slo = (wk.read_png(ROOT / f'assets/armory/tex/T_Armory_{k}.png', 1024) for k in ('Detail', 'Slope')); cra = wk.read_png(TEX / 'T_Implements_Craft.png', 1024)
    def look(uv, _):
        at, L, W = uv['Detail'], uv['Material'], uv['Shade']; i = np.clip((L[:, 0] * SLOTS).astype(int), 0, SLOTS - 1); T, P, K, B = (pal[r, i] for r in range(4)); D, S, C = (wk.texel(t, at) for t in (det, slo, cra)); ao, wear, fill = np.clip(W[:, 0], 0, 1), np.clip(W[:, 1], 0, 1), np.clip(L[:, 1], 0, 1); col = lambda x: x[:, None]
        rub = np.minimum(wear * B[:, 0] * (.35 + D[:, 1]) * 1.25, 1); green = B[:, 1] * (1 - rub) * np.clip((D[:, 3] * .7 + (1 - ao) * .8 - .66) * 2, 0, .55); c = T[:, :3] ** 2; twist = .5 + .5 * np.sin(2 * np.pi * (at[:, 0] * 20 + at[:, 1] * 24))
        for k, lo, hi, t in ((K[:, 0], .62, 1.2, D[:, 0]), (K[:, 1], .74, 1.2, D[:, 1]), (K[:, 2], .5, 1.24, D[:, 2]), (B[:, 2], .5, 1.25, twist), (K[:, 3], .42, 1.5, C[:, 3])): c = c * (1 + k * (mix(lo, hi, t) - 1))[:, None]
        glaze = T[:, 3]; c = c * (1 + (.4 * D[:, 3] - .2) * (1 - .7 * glaze) - .5 * glaze * C[:, 2] * (1.25 - .6 * ao))[:, None] * (1 - .72 * fill * (glaze > .01))[:, None]; heat = fill * B[:, 3]; top = np.maximum(c.max(1), .02); raw = c / col(top) * col(mix(top, .82, .55)); c = mix(mix(c * temper(heat), raw, col(rub)), np.array((.05, .15, .125)), col(green)); lamp = P[:, 2] > .01; c = np.clip(np.where(col(lamp), c * .16, c) * (.35 + .65 * col(ao)), 0, 1)
        rough = np.clip(P[:, 1] - .12 * rub + .3 * green + (.5 - D[:, 1]) * K[:, 1] * .26 + (.5 - D[:, 2]) * K[:, 2] * .2 + .25 * T[:, 3] * C[:, 2], .08, 1); metal = np.clip(P[:, 0] * (1 - green), 0, 1)
        on = mix(.4, 1, live); wave = (fill - (1 - pulse) * 1.25) / .11; lit = np.where(fill < .01, .5 + .6 * charge + pulse, np.maximum(smooth(fill - .035, fill + .015, charge * 1.04), .12) + 1.6 * np.exp(-wave ** 2) * np.clip(pulse * 4, 0, 1)) * on; hot = np.clip(heat * (.45 + .5 * charge + .3 * pulse) * on, 0, 1) ** 3
        sl = np.stack([(S[:, 0] - .5) * 2.4 * K[:, 0] + (S[:, 1] - .5) * .5 * K[:, 1] + (S[:, 3] - .5) * K[:, 2] + (C[:, 0] - .5) * .42 * P[:, 3], -((.5 - S[:, 2]) * .5 * K[:, 1] - (S[:, 3] - .5) * K[:, 2] + (C[:, 1] - .5) * .42 * P[:, 3])], 1)
        face = np.ones(len(c)) if eye is None else np.abs((unit(uv['Out']) * unit(np.asarray(eye, float) - uv['At'])).sum(1)) ** 2; own = T[:, :3] ** 2; own = mix(own * own * .55, own * 1.15, col(face))
        return c, rough, metal, (own * P[:, 2:3] * col(lit) + np.array((1., .28, .05)) * col(hot) * .25) * 4, ao, sl
    return look
def drawable(name, level=0, place=None, move=0., pivot=0., look=None):
    """A part for wardrobe_kit.picture. place takes Unreal weapon space to Unreal mesh space."""
    A, T = read(name, level); P, N = moved(A[:, :3], A[:, 3:6], A[:, 12:14], move, pivot); M = np.eye(4) if place is None else place; P, N = P @ M[:3, :3].T + M[:3, 3], N @ M[:3, :3].T; flip = (1, -1, 1); return dict(P=P * flip, F=T, N=(N * flip)[T], UV=dict(Detail=A[T, 6:8], Material=A[T, 8:10], Shade=A[T, 10:12], Out=(N * flip)[T], At=(P * flip)[T]), S=np.zeros(len(T), int), look=look or surface())
def sheet(path, rows): write_png(path, np.vstack([np.hstack(r) for r in rows]))
