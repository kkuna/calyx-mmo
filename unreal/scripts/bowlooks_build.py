"""Builds the three looks of the Hunter Bow: Common, Rare (the common shape, refinished and dressed) and Epic. Uncommon is the common look with the parts
under its dye mask turned green by the material. Everything is made here from curves and painted by rule, with no Blender process, network or credits:

"C:/Program Files/Blender Foundation/Blender 5.3/5.3/python/bin/python.exe" scripts/bowlooks_build.py [Common] [Rare] [Epic]

Writes assets/hunterbow/mesh and tex, which bowlooks_import.py reads. Same input, same bytes. The reasons are in art/bow-looks.md.
Bow space: centimetres, grip at the origin, +X towards the target, +Z up the limbs. The game draws the string from (-15.5, 0, 66) to (-15.5, 0, -66).
Modelling is right-handed. Unreal's Y is turned over once, in write().
"""
import sys; from pathlib import Path; sys.path.insert(0, str(Path(__file__).parent))
import hashlib, json, struct
import numpy as np
import wardrobe_kit as wk
from implements_kit import bezier
from wardrobe_kit import mix, smooth, unit, write_png

ROOT = Path(__file__).resolve().parents[1]; OUT = ROOT / 'assets/hunterbow'
SIZE, OVER, EDGE = 1024, 2, 4  # sheet, samples each way in a texel, empty texels round each patch
NOCK, TIP = 66., 70.           # where the string meets the limb, and the end of the present bow
TAU = 2 * np.pi
COPPER, BRASS = np.array((.60, .25, .10)), np.array((.62, .40, .15))
CLOTH = dict(Common=(.26, .175, .085), Rare=(.011, .048, .150), Epic=(.072, .019, .138))  # linear: undyed cord, then the blue and violet of the gear screen
HIDE = dict(Common=(.100, .054, .029), Rare=(.011, .043, .125), Epic=(.062, .018, .115))
PAINT = ((19, 33),)            # cm from the grip on both limbs: bare wood on the common bow, worn green paint on the uncommon one

def noise(p, seed=0):
    """Smooth value noise over points, 0 to 1."""
    p = np.asarray(p, float); i = np.floor(p).astype(np.int64); f = p - i; f = f * f * (3 - 2 * f); out = 0
    for c in range(8):
        o = np.array([c & 1, c >> 1 & 1, c >> 2 & 1]); q = i + o; h = (q[..., 0] * 73856093 ^ q[..., 1] * 19349663 ^ q[..., 2] * 83492791 ^ seed * 2654435761) & 0xffffffff
        h = ((h ^ h >> 13) * 1274126177) & 0xffffffff; out = out + ((h ^ h >> 16) & 0xffff) / 65535. * np.prod(np.where(o, f, 1 - f), -1)
    return out

# ---------------------------------------------------------------- the line of the bow
class Line:
    """The middle of a limb from grip to tip, its depth and its width, by height. The lower limb mirrors it.
    Each level of detail bends at its own few heights. Limb and wraps all follow that bent line, so a wrap never sinks into the limb. Paint uses the smooth one."""
    def __init__(s, x, depth, width, *knots): s.P = bezier([(a, 0., z) for z, a in x], 400); s.d, s.w, s.knots, s.level = np.array(depth, float).T, np.array(width, float).T, [np.array(k, float) for k in knots], None
    def bent(s, z, xs, ys): z = np.abs(z); return np.interp(z, xs, ys) if s.level is None else np.interp(z, s.knots[s.level], np.interp(s.knots[s.level], xs, ys))
    def x(s, z): return s.bent(z, s.P[:, 2], s.P[:, 0])
    def at(s, z, y=0.): z = np.asarray(z, float); return np.stack([s.x(z), np.broadcast_to(y, z.shape) * 1., z], -1)
    def depth(s, z): return s.bent(z, *s.d)
    def width(s, z): return s.bent(z, *s.w)
    def rows(s, z0, z1, more=((), (), ())):
        """For each level, every bend between two heights and both ends, as shares of the way."""
        lo, hi = min(z0, z1), max(z0, z1); return [np.unique(np.round([0, 1, *more[i], *((z - z0) / (z1 - z0) for k in s.knots[i] for z in (k, -k) if lo + .25 < z < hi - .25)], 5)) for i in range(3)]
# The present bow's line up to 55 cm. Beyond it the limb runs to the string's end, so that the string leaves from the nock, and then turns forward.
PLAIN = Line([(0, -1.4), (12, .1), (24, 1.1), (36, .9), (46, -1.5), (54, -6.2), (60, -10.8), (64, -13.6), (66, -14.55), (68, -14.7), (70, -14.1)],
    [(0, 1.65), (9, 1.6), (16, 1.35), (40, 1.1), (60, .85), (66, .8), (70, .5)], [(0, 1.5), (9, 1.6), (18, 2.25), (34, 2.25), (52, 1.6), (62, 1.0), (70, .55)],
    (0, 9, 15, 20, 27, 34, 40, 45, 50, 54, 58, 61, 64, 66, 68, 70), (0, 14, 28, 40, 49, 57, 64, 66, 70), (0, 22, 42, 55, 66, 70))
# Bends further forward past the grip and whips forward again behind the nock.
SWEPT = Line([(0, -1.4), (10, -.4), (20, 2.6), (30, 4.6), (40, 3.4), (48, -1.2), (55, -7.2), (60, -11.6), (64, -14.4), (66, -14.82), (68, -13.1), (70, -9.8)],
    [(0, 1.7), (9, 1.6), (18, 1.5), (24, 1.2), (48, 1.15), (60, 1.0), (66, .95), (68, .7), (70, .15)], [(0, 1.5), (9, 1.6), (17, 2.3), (24, 2.5), (48, 2.0), (56, 1.5), (64, 1.25), (67, 1.3), (70, .2)],
    (0, 10, 15, 19.5, 23, 27, 31.5, 36, 40.5, 45, 49, 52, 56, 60, 63, 65.2, 66, 66.8, 68.5, 70), (0, 12, 19.5, 26, 32, 38, 44, 49, 55, 60, 64, 66, 68, 70), (0, 19.5, 30, 40, 49, 58, 65, 70))
LINES = (PLAIN, SWEPT)

# ---------------------------------------------------------------- pieces
class Tube:
    """A squared-off oval swept along a path. t runs from 0 to 1. rows lists t for the three levels. key names its patch of the sheet: pieces that share one share the paint."""
    def __init__(s, key, mat, path, depth, width, rows, sides, caps=(False, False), power=2.3, dense=1.): s.key, s.mat, s.path, s.depth, s.width, s.rows, s.sides, s.caps, s.power, s.dense = key, mat, path, depth, width, rows, sides, caps, power, dense
    def frame(s, t):
        t = np.asarray(t, float); e = 1e-3; T = unit(s.path(np.clip(t + e, 0, 1)) - s.path(np.clip(t - e, 0, 1))); side = unit(np.array((0, 1., 0)) - T * T[..., 1:2]) * np.where(T[..., 2:] < 0, -1, 1); return s.path(t), unit(np.cross(side, T)), side
    def skin(s, t, a):
        """Points at t (n) and turns a (m): an n x m grid, and where they sit across the piece."""
        C, out, side = s.frame(t); c, q = np.cos(a * TAU), np.sin(a * TAU); k = 2 / s.power; u, v = np.sign(c) * np.abs(c) ** k, np.sign(q) * np.abs(q) ** k
        return C[:, None] + out[:, None] * (u * s.depth(t)[:, None])[..., None] + side[:, None] * (v * s.width(t)[:, None])[..., None], u, v
    def run(s):
        """Length over the surface, by t."""
        t = np.unique(np.concatenate([np.linspace(0, 1, 160), s.rows[0]])); C = s.path(t); return t, np.append(0, np.cumsum(np.linalg.norm(np.diff(C, axis=0), axis=1) + .8 * np.abs(np.diff(s.depth(t)))))
    def girth(s): t = np.linspace(0, 1, 24); P, _, _ = s.skin(t, np.linspace(0, 1, 33)); return np.linalg.norm(np.diff(P, axis=1), axis=2).sum(1).max()
    def grid(s, level):
        for line in LINES: line.level = None
        tt, L = s.run()
        for line in LINES: line.level = level
        t = np.array(s.rows[level], float); m = s.sides[level]; a = np.arange(m + 1) / m; P, _, _ = s.skin(t, a[:-1]); u = np.interp(t, tt, L) / L[-1]; n = len(t); V = P.reshape(-1, 3); U = []; F = []
        for i in range(n - 1):
            for j in range(m): q = [(i, j), (i, j + 1), (i + 1, j + 1), (i + 1, j)]; v = [r * m + c % m for r, c in q]; w = [(u[r], a[c]) for r, c in q]; F += [(v[0], v[1], v[2]), (v[0], v[2], v[3])]; U += [(w[0], w[1], w[2]), (w[0], w[2], w[3])]
        for on, i, end in ((s.caps[0], 0, 0.), (s.caps[1], n - 1, 1.)):
            if on:
                V = np.vstack([V, P[i].mean(0)]); c = len(V) - 1
                for j in range(m): x, y = i * m + j, i * m + (j + 1) % m; e = (c, x, y) if i else (c, y, x); w = (end, (a[j] + a[j + 1]) / 2), (u[i], a[j]), (u[i], a[j + 1]); F.append(e); U.append((w[0], w[1], w[2]) if i else (w[0], w[2], w[1]))
        F, U = np.array(F), np.array(U); T = V[F]; keep = np.linalg.norm(np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]), axis=1) > 1e-4
        for line in LINES: line.level = None
        return V, F[keep], U[keep]

def even(n, a=0., b=1.): return np.linspace(a, b, n)
def sleeve(key, mat, line, z0, z1, rise, sides, lip=.3, swell=0., **more):
    """Something laid round the limb between two heights: a wrap, a band, a cap. Its ends turn down onto the limb. swell thickens the middle."""
    k = lip / abs(z1 - z0); rows = line.rows(z0, z1, ((k, 1 - k), (k, 1 - k), () if rise < .45 else (k, 1 - k)))
    up = lambda t: rise * np.interp(t, [0, k, 1 - k, 1], [-.15, 1, 1, -.15] if line.level != 2 or rise >= .45 else [1, 1, 1, 1]) + swell * np.sin(np.pi * np.clip(t, 0, 1)) ** 1.5; z = lambda t: mix(z0, z1, np.asarray(t, float))
    return Tube(key, mat, lambda t: line.at(z(t)), lambda t: line.depth(z(t)) + up(t), lambda t: line.width(z(t)) + up(t), rows, sides, **more)
def cord(key, mat, points, r, rows, sides, **more):
    P = bezier(points, 200); t = np.linspace(0, 1, 200); r = np.array(r, float); get = lambda x: np.stack([np.interp(x, t, P[:, i]) for i in range(3)], -1); rad = lambda x: np.interp(x, np.linspace(0, 1, len(r)), r); return Tube(key, mat, get, rad, rad, rows, sides, power=2., **more)

def tassel(at, out, long, size=1., seed=3):
    """Hangs towards the foot: a knot, a copper ring and loose strands. Further off a few thicker strands, then one."""
    rng = np.random.default_rng(seed); at = np.array(at, float); o = np.array(out, float); q = np.cross(o, (0, 0, 1.)); p = lambda d, r=0., s=0.: at + o * r + q * s - np.array((0, 0, d)); made = []
    knot = [p(-1.6, -.9), p(-.2, .25), p(1.1, .5), p(2.5, .55), p(3.1, .55)]; made.append((cord('knot', 'knot', knot, [.28 * size, .55 * size, .88 * size, .72 * size, .5 * size], (even(5), even(4), even(3)), (5, 4, 4)), (0, 1)))
    for level, n in ((0, 6), (1, 4), (2, 1)):
        for i in range(n):
            a = i * 2.39996; r = np.sqrt((i + .5) / n) * (n > 1); L = long * rng.uniform(.82, 1.06); fat = (1, 1.6, 4.2)[level] * size; spread = lambda f: (.35 + .65 * f) * r * 1.5 * size
            made.append((cord('strand', 'wool', [p(2.7 + L * f, .55 + .25 * f + np.cos(a) * spread(f), np.sin(a) * spread(f) + rng.uniform(-.3, .3) * f) for f in (0, .35, .7, 1)], [.34 * fat, .46 * fat, .42 * fat, .05], (even(4), even(3), even(4)), (3, 3, 4)), (level,)))
    return made

def parts(look):
    """Every piece of a look, with the levels it appears at."""
    made = []; add = lambda *pieces, levels=(0, 1, 2): made.extend((p, levels) for p in pieces); line = SWEPT if look == 'Epic' else PLAIN; fine = look != 'Common'
    if look != 'Epic':
        for n, a, b in (('a', 0., 65.), ('b', -65., 0.)):  # two halves, met under the grip, so the sheet can hold them at twice the scale
            zs = lambda t, a=a, b=b: mix(a, b, np.asarray(t, float))  # its end stays inside the nock
            add(Tube('stave' + n, 'wood', lambda t, zs=zs: line.at(zs(t)), lambda t, zs=zs: line.depth(zs(t)), lambda t, zs=zs: line.width(zs(t)), line.rows(a, b), (12 if look == 'Common' else 10, 7, 5), power=2.7))
    add(sleeve('grip', 'hide', line, -11, 11, .42, (12, 8, 6), swell=.25))
    for s in (1, -1):
        n = 'ab'[s < 0]; S = lambda key, mat, a, b, rise, sides, **more: sleeve(key + n, mat, line, s * a, s * b, rise, sides, **more)
        if look == 'Common':
            add(S('whip', 'cord', 11, 14.5, .32, (10, 7, 5)), S('bind', 'cord', 46, 61, .30, (10, 7, 5)))
            if s < 0: add(S('mend', 'strip', 35, 42, .28, (10, 6, 5)), levels=(0, 1))
        if look == 'Rare':
            add(S('ring', 'copper', 11, 13.4, .5, (8, 7, 5)), S('mid', 'cord', 20.8, 33.2, .32, (10, 7, 5)), S('bind', 'cord', 47, 60.5, .32, (10, 7, 5)), S('crown', 'copper', 60.3, 62.8, .46, (8, 6, 5)), S('root', 'copper', 44.8, 47.2, .46, (8, 6, 5)))
            add(S('lift', 'copper', 19, 21, .46, (8, 6, 5)), S('drop', 'copper', 33, 35, .46, (8, 6, 5)), levels=(0, 1))
        if look != 'Epic':  # the nock: horn, later copper, with a groove for the string at its exact height
            h = np.array((62.2, 62.7, 64.4, 65.5, 66, 66.5, 67.7, 69.2, 70)); k = (h - h[0]) / (h[-1] - h[0]); r = np.array((-.1, .30, .36, .38, .15, .38, .42, .30, .0)); up = lambda t: np.interp(t, k, r); hz = lambda t, s=s: s * mix(h[0], h[-1], np.asarray(t, float))
            add(Tube('nock' + n, 'nock', lambda t, hz=hz: line.at(hz(t)), lambda t, hz=hz: line.depth(hz(t)) + up(t), lambda t, hz=hz: line.width(hz(t)) + up(t), (k, k[[0, 1, 4, 6, 8]], k[[0, 1, 6, 8]]), (10, 6, 5), caps=(False, True), power=2.1))
        if look == 'Epic':
            # Each limb forks round an arc rod and closes again under the tip.
            part = lambda z: 4.3 * np.sin(np.pi * np.clip((np.abs(z) - 19) / 31, 0, 1)) ** .75; z = lambda t, s=s: s * mix(18.5, 50.5, np.asarray(t, float))
            for y in (1, -1): add(Tube(f'limb{n}{"lr"[y < 0]}', 'limb', lambda t, z=z, y=y: line.at(z(t), y * (part(z(t)) + .55)), lambda t, z=z: line.depth(z(t)) * .92, lambda t, z=z: np.interp(t, (0, .2, .5, .8, 1), (.95, .95, 1.15, .9, .8)), line.rows(s * 18.5, s * 50.5), (6, 5, 3), power=2.2))
            tz = lambda t, s=s: s * mix(48.5, TIP, np.asarray(t, float)); cut = lambda t, tz=tz: .28 * np.exp(-((np.abs(tz(t)) - NOCK) / .5) ** 2)
            add(Tube('tip' + n, 'tip', lambda t, tz=tz: line.at(tz(t)), lambda t, tz=tz: line.depth(tz(t)) - cut(t), lambda t, tz=tz: line.width(tz(t)) - cut(t), line.rows(s * 48.5, s * TIP), (8, 6, 4), caps=(True, True)))
            add(Tube('rod' + n, 'light', lambda t, s=s: line.at(s * mix(19, 49.5, np.asarray(t, float))), lambda t: 0 * np.asarray(t, float) + .52, lambda t: 0 * np.asarray(t, float) + .62, [np.append(r[:-1:2], 1.) if i == 0 else r for i, r in enumerate(line.rows(s * 19, s * 49.5))], (4, 4, 3), power=2.))
            add(S('fork', 'copper', 15.8, 20.6, .5, (10, 7, 5)), S('heel', 'copper', 47.6, 51.2, .75, (10, 7, 5)), S('bind', 'cord', 51, 62.3, .34, (8, 6, 5)), S('crown', 'copper', 62, 64.2, .5, (8, 6, 5)), S('ring', 'copper', 10.8, 13, .48, (8, 6, 4)))
            for y in (1, -1): x = float(line.x(20)); add(cord(f'horn{n}{"lr"[y < 0]}', 'horn', [(x + .6, 2.0 * y, 17.5 * s), (x + 2.4, 4.6 * y, 21 * s), (x + 3.2, 6.9 * y, 26 * s), (x + 3.0, 7.9 * y, 32 * s)], [.75, .68, .48, .06], (even(5), even(4), even(3)), (5, 4, 3)))
    if look == 'Epic':
        rz = lambda t: mix(-19.5, 19.5, np.asarray(t, float)); add(Tube('riser', 'riser', lambda t: line.at(rz(t)), lambda t: line.depth(rz(t)), lambda t: line.width(rz(t)), line.rows(-19.5, 19.5), (10, 7, 5)))
    if fine:
        y = 2.2 if look == 'Rare' else 2.6
        for z, side, long in ((44.5, 1, 15), (-15.5 if look == 'Rare' else -47.5, 1, 13)): made.extend(tassel((float(line.x(z)) + .4, y * side, z), (.25, .97 * side, 0), long, 1.1, 5 + int(abs(z))))
    return made

# ---------------------------------------------------------------- paint
def wound(s, a, pitch): f = s / pitch + a; i = np.floor(f); return f - i, i
def paint(look, mat, g):
    """Colour (linear), metal, roughness, relief in centimetres, light and dye for each sample of a patch. g holds p, s (cm along), a (turns round), u v (place across), c (cm round) and ends (cm to the nearer end)."""
    p, s, a, u, v, c = (g[k] for k in 'psauvc'); q = np.stack([u * 1.3, v * 1.8, s], -1); big, fine, speck = noise(p * .35, 3), noise(p * 2.2, 5), noise(p * 9, 7); z = np.abs(p[..., 2]); one = np.ones_like(s)
    flat = lambda rgb, k=one: np.asarray(rgb)[None, None] * k[..., None]; metal, glow, dye, high = 0 * one, 0 * one, 0 * one, 0 * one; rough = .8 * one
    if mat in ('wood', 'riser', 'limb', 'tip'):
        grain = noise(q * (4.5, 5.5, .16), 21); fibre = noise(q * (13, 16, .5), 22); rings = .5 + .5 * np.sin((u * 7 + 2.2 * noise(q * (1.2, 1.5, .07), 23) + v * v * 2) * TAU * .9); edge = smooth(.72, .97, np.maximum(np.abs(u) * .96, np.abs(v)))
    if mat == 'wood' and look == 'Common':
        sap = smooth(-.1, .55, u + .35 * (grain - .5)); col = mix(flat((.060, .031, .017)), flat((.150, .088, .045)), sap[..., None]) * (.55 + .5 * grain + .25 * fibre + .18 * rings)[..., None]
        dirt = smooth(.52, .8, noise(p * (.5, .5, .16), 31)) * .5; worn = edge * smooth(.35, .65, noise(p * (1, 1, .35), 32)); col = col * (1 - dirt)[..., None] * (1 + .55 * worn)[..., None]
        nick = smooth(.80, .86, noise(q * (1.5, 1.9, 1.1), 33)) * smooth(.3, .6, big); col *= (1 - .5 * nick)[..., None]; high = .035 * grain + .02 * fibre - .09 * nick; rough = .78 - .12 * worn + .12 * dirt
        h = z + 1.8 * (noise(p * (1.6, 1.6, .5), 34) - .5); chips = smooth(.14, .20, noise(q * (2.2, 2.6, .28), 35)) * (1 - .7 * worn); dye = sum(smooth(x, x + .4, h) * smooth(y + .4, y, h) for x, y in PAINT) * chips
    elif mat in ('wood', 'riser', 'limb', 'tip'):
        col = flat((.050, .019, .012) if look == 'Rare' else (.040, .017, .016), .6 + .8 * grain + .35 * fibre); rough = .34 + .14 * fine; high = .006 * grain
        line_ = lambda d, w: smooth(w, w * .45, np.abs(d))
        if mat == 'wood':  # lacquer, two copper lines along each limb and a row of blue triangles on both faces
            w = g['wide']; y = np.abs(v) * w; field = smooth(13.8, 14.2, z) * smooth(62, 61.6, z); inlay = line_(y - w * .72, .13) * field; f, i = np.modf((z - 36.) / 2.1); k = (z > 36.) & (z < 44.4); tri = k * smooth(.05, -.05, y - w * .52 * (1 - f)) * (f > .06)
            col = mix(col, flat(COPPER), inlay[..., None]); metal = inlay * .95; rough = mix(rough, .3, inlay); col = mix(col, flat((.02, .11, .33)), tri[..., None]); rough = mix(rough, .22, tri); high = high - .03 * tri + .02 * inlay
        if mat == 'limb':  # a steel spine in dark wood, with a copper edge
            spine = smooth(.55, .30, np.abs(v)) * (np.abs(u) > .5); lip = smooth(.80, .90, np.abs(v)); col = mix(col, flat((.155, .16, .175), .8 + .3 * big + .15 * fine), spine[..., None]); col = mix(col, flat(COPPER, .8 + .3 * fine), lip[..., None]); metal = np.maximum(spine, lip); rough = mix(mix(rough, .50 + .1 * fine, spine), .40, lip); high = high + .05 * spine + .05 * lip
        if mat == 'tip': bare = smooth(64, 64.4, z); col = mix(col, flat((.50, .515, .54), .75 + .3 * big + .2 * fine), bare[..., None]); metal = bare; rough = mix(rough, .30 + .12 * fine, bare); high = high - .05 * bare * smooth(.6, .4, np.abs(z - NOCK))
        if mat == 'riser': inlay = smooth(.12, .05, np.abs(np.abs(v) - .7)); col = mix(col, flat(COPPER), inlay[..., None]); metal = inlay; rough = mix(rough, .3, inlay)
    elif mat == 'cord':
        f, i = wound(s, a, .46); ridge = np.sqrt(np.clip(1 - (2 * f - 1) ** 2, 0, 1)); twist = .5 + .5 * np.sin((c * 2.6 + f * 1.4) * TAU); tone = .78 + .44 * noise(np.stack([i * .9, c * .05, 0 * s], -1), 41)
        col = flat(CLOTH[look], (.34 + .72 * ridge) * (.82 + .22 * twist) * tone); rough = .9 * one; high = .085 * ridge + .016 * twist; dye = one
        if look == 'Common': grime = smooth(.45, .8, noise(p * .6, 42)); col *= (1 - .42 * grime)[..., None]
    elif mat in ('hide', 'strip'):
        f, i = wound(s, a, 2.1 if mat == 'hide' else 3.4); lap = smooth(0, .12, f) * smooth(1., .9, f); pore = noise(p * 11, 51); tone = .8 + .4 * noise(np.stack([i * .9, c * .08, 0 * s], -1), 52); base = HIDE[look] if mat == 'hide' else (.20, .125, .07)
        rub = smooth(.45, .75, noise(p * .55, 53)); col = flat(base, (.45 + .6 * lap) * tone * (.82 + .3 * pore) * (1 + .35 * rub)); rough = .68 - .14 * rub + .1 * pore; high = .10 * f * smooth(1., .88, f) + .018 * pore; dye = one * (mat == 'hide')
        if mat == 'hide' and look != 'Common': stitch = smooth(.10, .05, np.abs(f - .2)) * (np.modf(c * 1.1)[0] < .4) * (i % 2 == 0); col = mix(col, flat((.34, .20, .07)), (stitch * .7)[..., None]); high = high + .03 * stitch
    elif mat in ('copper', 'horn'):
        dent = noise(p * 2.6, 61); tarnish = smooth(.55, .85, noise(p * .9, 62)) * .35; rim = smooth(.55, .25, np.minimum(g['ends'], 9)) * (mat == 'copper'); col = flat(COPPER, (.72 + .42 * dent) * (1 - tarnish) * (1 + .25 * rim)); metal = one * .97; rough = .30 + .2 * tarnish + .1 * fine; high = .05 * dent + .035 * rim
        if mat == 'copper': groove = smooth(.10, .03, np.abs(g['ends'] - .62)); col *= (1 - .6 * groove)[..., None]; high = high - .04 * groove
    elif mat == 'nock':
        if look == 'Common': band = noise(p * (1.4, 1.4, .8), 71); col = mix(flat((.07, .05, .036)), flat((.42, .34, .22)), smooth(.35, .75, band + .2 * v)[..., None]) * (.8 + .3 * fine)[..., None]; rough = .46 + .2 * fine; high = .012 * fine
        else: col = flat(COPPER, .75 + .4 * noise(p * 2.6, 61)); metal = one * .97; rough = .28 + .12 * fine; high = .04 * noise(p * 2.6, 61)
        col = col * (1 - .55 * smooth(.7, .3, np.abs(z - NOCK)))[..., None]
    elif mat in ('wool', 'knot'):
        hair = .5 + .5 * np.sin((a * 9 + .25 * np.sin(s * 2)) * TAU); t = g['t']; ochre = np.array((.42, .20, .045)); dip = smooth(.72, .78, t + .05 * fine) if mat == 'wool' else one; col = mix(flat(CLOTH[look]), flat(ochre), dip[..., None]) * ((.55 + .45 * hair) * (.75 + .5 * fine))[..., None]; rough = .92 * one; high = .03 * hair
    elif mat == 'light': col = flat((.012, .26, .30)); rough = .3 * one; glow = one * smooth(0, .8, g['ends'])
    return col, metal, rough, high, glow, dye

def bake(look, pieces, place, shade):
    R = SIZE * OVER; hi = np.zeros((R, R, 10)); hit = np.zeros((R, R), bool)
    for key, (x, y, w, h) in place.items():
        piece = next(p for p, lv in pieces if p.key == key and 0 in lv); W, H = w * OVER, h * OVER; uu = (np.arange(-EDGE * OVER // 2, W + EDGE * OVER // 2) + .5) / W; aa = (np.arange(-EDGE * OVER // 2, H + EDGE * OVER // 2) + .5) / H; tt, L = piece.run(); s = np.clip(uu, 0, 1) * L[-1]; t = np.interp(s, L, tt)
        P, u, v = piece.skin(t, aa); P = P.transpose(1, 0, 2); n = P.shape[:2]; ring = np.linalg.norm(np.diff(piece.skin(t[::8], np.linspace(0, 1, 33))[0], axis=1), axis=2).sum(1); girth = np.interp(np.arange(len(t)), np.arange(len(t))[::8], ring); S = np.broadcast_to(s, n); A = np.broadcast_to(aa[:, None], n)
        got = paint(look, piece.mat, dict(p=P, s=S, a=A, u=np.broadcast_to(u[:, None], n), v=np.broadcast_to(v[:, None], n), c=A * girth, t=np.broadcast_to(t, n), ends=np.minimum(S, L[-1] - S), wide=np.broadcast_to(piece.width(t), n))); col, metal, rough, high, glow, dye = got
        # Relief becomes slope. Across the sheet is along the piece, down the sheet is round it.
        dx = -np.gradient(high, axis=1) * W / L[-1]; dy = -np.gradient(high, axis=0) * H / np.maximum(girth, .2); k = np.sqrt(1 + dx * dx + dy * dy); ao = shade(piece, t, aa)
        y0, x0 = y * OVER - EDGE * OVER // 2, x * OVER - EDGE * OVER // 2; box = np.s_[y0:y0 + n[0], x0:x0 + n[1]]; hi[box] = np.concatenate([np.clip(col, 0, 1), np.stack([glow, ao, np.clip(rough, .06, 1), np.clip(metal, 0, 1), dx / k, dy / k, np.clip(dye, 0, 1)], -1)], -1); hit[box] = True
    cells = lambda a: a.reshape(SIZE, OVER, SIZE, OVER, -1); wgt = hit.reshape(SIZE, OVER, SIZE, OVER).sum((1, 3)); low = (cells(hi) * cells(hit)).sum((1, 3)) / np.maximum(wgt, 1)[..., None]; full = wgt > 0; used = full.mean()
    for _ in range(16):  # bleed outwards, so smaller mips never pick up the background
        pad, cnt = np.zeros_like(low), np.zeros(full.shape)
        for d in ((0, 1), (0, -1), (1, 0), (-1, 0)): f = np.roll(full, d, (0, 1)); pad += np.roll(low, d, (0, 1)) * f[..., None]; cnt += f
        go = ~full & (cnt > 0); low[go] = pad[go] / cnt[go][:, None]; full = full | go
    low[~full] = low[full].mean(0) * (1, 1, 1, 0, 1, 1, 1, 0, 0, 0); c = low[..., :3]; srgb = np.where(c <= .0031308, c * 12.92, 1.055 * np.clip(c, 1e-9, None) ** (1 / 2.4) - .055); xy = low[..., 7:9]; z = np.sqrt(np.clip(1 - (xy ** 2).sum(-1, keepdims=True), .01, 1)); (OUT / 'tex').mkdir(parents=True, exist_ok=True)
    for kind, a in dict(Color=np.concatenate([srgb, low[..., 3:4]], -1), Surface=np.concatenate([low[..., 4:7], 1 - low[..., 9:]], -1), Normal=np.concatenate([xy * .5 + .5, z * .5 + .5], -1)).items(): write_png(OUT / f'tex/T_HunterBow_{look}_{kind}.png', a)
    return used

# ---------------------------------------------------------------- putting it together
def pack(pieces):
    """One scale for the whole bow, as large as fits. Long sides lie along the sheet."""
    first = {}
    for p, lv in pieces:
        if 0 in lv: first.setdefault(p.key, p)
    size = {k: (p.run()[1][-1] * p.dense, p.girth() * p.dense) for k, p in first.items()}; order = sorted(size, key=lambda k: (-round(size[k][1], 3), k))
    def lay(scale):
        spots, x, y, row = {}, EDGE, EDGE, 0
        for k in order:
            w, h = (max(6, int(np.ceil(v * scale))) for v in size[k])
            if w + 2 * EDGE > SIZE: return None
            if x + w + EDGE > SIZE: x, y, row = EDGE, y + row + EDGE, 0
            if y + h + EDGE > SIZE: return None
            spots[k] = (x, y, w, h); x += w + EDGE; row = max(row, h)
        return spots
    for scale in np.arange(24, 2, -.1):
        if got := lay(scale): return got, scale

def corners(V, F, crease=48.):
    """Normals for every corner: the faces round it that do not turn away by more than the crease."""
    T = V[F]; n = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]); un = unit(n); at = [[] for _ in V]; N = np.zeros((len(F), 3, 3)); lim = np.cos(np.radians(crease))
    for i, f in enumerate(F): [at[v].append(i) for v in f]
    for i, f in enumerate(F):
        for j, v in enumerate(f): k = np.array(at[v]); N[i, j] = unit(n[k[un[k] @ un[i] > lim]].sum(0))
    return N

def write(look, level, pieces, place):
    rows = []
    for p, lv in pieces:
        if level not in lv: continue
        V, F, U = p.grid(level); x, y, w, h = place[p.key]; UV = (U * (w, h) + (x, y)) / SIZE; rows.append(np.concatenate([V[F] * (1, -1, 1), corners(V, F) * (1, -1, 1), UV], -1).reshape(-1, 8))
    A = np.round(np.concatenate(rows), 4) + 0.; key, back = np.unique(A, axis=0, return_inverse=True); I = back.reshape(-1, 3); blob = struct.pack('<4sII', b'SPR1', len(key), len(I)) + key.astype('<f4').tobytes() + I.astype('<u4').tobytes(); (OUT / 'mesh').mkdir(parents=True, exist_ok=True); (OUT / f'mesh/{look}.lod{level}.imp').write_bytes(blob)
    T = key[I]; face = np.cross(T[:, 1, :3] - T[:, 0, :3], T[:, 2, :3] - T[:, 0, :3]); right = ((face * T[:, :, 3:6].sum(1)).sum(1) < 0).mean()
    return dict(triangles=len(I), vertices=len(key), min=[round(float(x), 3) for x in key[:, :3].min(0)], max=[round(float(x), 3) for x in key[:, :3].max(0)], facing=round(float(right), 4), sha256=hashlib.sha256(blob).hexdigest())

def make(look):
    pieces = parts(look); place, scale = pack(pieces); levels = [write(look, i, pieces, place) for i in range(3)]
    # Shade in the corners, from the near mesh.
    near = [(p, *p.grid(0)[:2]) for p, lv in pieces if 0 in lv]; off = np.cumsum([0] + [len(V) for _, V, _ in near]); P = np.concatenate([V for _, V, _ in near]); F = np.concatenate([f + o for (_, _, f), o in zip(near, off)]); n = np.zeros_like(P); T = P[F]; fn = np.cross(T[:, 1] - T[:, 0], T[:, 2] - T[:, 0]); [np.add.at(n, F[:, i], fn) for i in range(3)]; dark = np.clip(wk.occlusion(P, unit(n), [(P, F)], far=6., cell=.4, rays=32), 0, 1); index = {id(p): o for (p, _, _), o in zip(near, off)}
    def shade(p, t, a): r = np.array(p.rows[0], float); m = p.sides[0]; D = dark[index[id(p)]:][:len(r) * m].reshape(len(r), m); D = np.stack([np.interp(t, r, D[:, j]) for j in range(m)], 0); f = a % 1 * m; i = np.floor(f).astype(int) % m; f = (f - np.floor(f))[:, None]; return D[i] * (1 - f) + D[(i + 1) % m] * f
    used = bake(look, pieces, place, shade); (OUT / f'mesh/{look}.json').write_text(json.dumps(dict(units='cm, Unreal axes', stride=8, sheet=SIZE, levels=levels, texelsPerCm=round(float(scale), 1)), indent=1) + '\n', newline='\n')
    print('BOWLOOKS', look, [f['triangles'] for f in levels], 'facing', [f['facing'] for f in levels], 'box', levels[0]['min'], levels[0]['max'], f'sheet used {used:.0%}, {scale:.1f} texels to a cm', flush=True)

if __name__ == '__main__':
    for name in sys.argv[1:] or ('Common', 'Rare', 'Epic'): make(name)
