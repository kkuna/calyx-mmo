"""Builds the near-camera meadow: seed heads, fine blades and wildflowers. No outside inputs, about 2 seconds.

blender --background --factory-startup --python-exit-code 1 --python scripts/meadow_build.py

Output: assets/meadow/mesh/*.reach, one file per LOD, in the format of reach_build.py. Centimetres in Unreal axes.
Colours stay inside the ranges Repaint() in EmeraldReach.cpp looks for. See design/meadow.md.
Every plant draws from its own random stream, so a head stands in the same place in all three LODs.
Flowers lean towards +X, which the layout turns to the sun.
"""
import math, os, sys
import numpy as np
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__)); sys.path.insert(0, HERE); import reach_build as R
R.MESH = os.path.join(os.path.dirname(HERE), 'assets', 'meadow', 'mesh'); os.makedirs(R.MESH, exist_ok=True)
UP, DEEP, LEAF, WARM, STRAW, unit, lerp, blade = R.UP, R.DEEP, R.LEAF_, R.WARM, R.STRAW, R.unit, R.lerp, R.blade
SAGE, FRESH, GREEN = (.45, .52, .20), (.37, .50, .16), np.array((.33, .43, .155))

def rng(*key): return np.random.default_rng(key)
def flat(a): return np.array((math.cos(a), math.sin(a), 0.))
def frame(n):
    """Two directions across n."""
    u = np.cross(n, UP if abs(n[2]) < .9 else (1., 0, 0)); u = unit(u); return u, np.cross(n, u)
def put(m, p, n, c, a, t):
    """Points, normals, colours, wind and triangles of one small part. One normal, colour or wind may serve all points."""
    p = np.asarray(p, float); n = np.broadcast_to(np.asarray(n, float), p.shape); k = len(p)
    t = [(i, j, q) if np.dot(np.cross(p[j] - p[i], p[q] - p[i]), n[i] + n[j] + n[q]) >= 0 else (i, q, j) for i, j, q in t]  # the side that faces the light is the front
    c = np.broadcast_to(np.asarray(c, float), (k, 3)); a = np.broadcast_to(np.asarray(a, float), (k,)); m.add('plant', p, n, (0, 0), np.column_stack([c, a]), t)
def kite(m, base, tip, side, c0, c1, a, n, belly=.42, cm=None):
    """Two triangles: a seed, a petal or a scale. Widest at belly."""
    base, tip = np.asarray(base), np.asarray(tip); mid = base + (tip - base) * belly; cm = lerp(np.asarray(c0, float), np.asarray(c1, float), .6) if cm is None else cm
    put(m, [base, mid + side, tip, mid - side], n, [c0, cm, c1, cm], a, [(0, 1, 2), (0, 2, 3)])
def thread(m, path, wind, w0, w1, c0, c1, cross=True):
    """A stem along a path. Crossed strips up close, one strip farther out."""
    path = np.asarray(path, float); k = len(path); q = np.linspace(0, 1, k)[:, None]; d = unit(path[-1] - path[0]); s1 = unit(np.cross(d, (.31, .95, .1))); col = lerp(np.asarray(c0, float), np.asarray(c1, float), q)
    for s in (s1, np.cross(d, s1))[:2 if cross else 1]:
        w = lerp(w0, w1, q); p = np.stack([path - s * w, path + s * w], 1).reshape(-1, 3); t = [x for i in range(k - 1) for x in ((2 * i, 2 * i + 1, 2 * i + 3), (2 * i, 2 * i + 3, 2 * i + 2))]
        put(m, p, UP, np.repeat(col, 2, 0), np.repeat(wind, 2), t)

# ------------------------------------------------------------------------------------------- seed heads
class Culm:
    """One flowering stem. at(q) runs from root to where the head begins at 1, and on into the nodding head."""
    def __init__(s, g, r, H, lean, nod):
        a = g.random() * 6.283; s.b = flat(a) * r * math.sqrt(g.random()); s.d = flat(a + g.normal(0, .7)); s.H, s.lean, s.nod = H, lean, nod; s.tone = g.uniform(.88, 1.07); s.spin = g.random() * 6.283
    def at(s, q): return s.b + s.d * s.H * (s.lean * q ** 1.8 + s.nod * max(q - 1, 0) ** 1.5) + UP * s.H * (q - .5 * s.lean * s.lean * q - .9 * s.nod * max(q - .96, 0) ** 1.7)
    def wind(s, q): return min(1., .92 * q ** 1.5)
    def stem(s, m, lod, top, c1): k = (5, 3, 2)[lod]; qs = np.linspace(0, top, k); thread(m, [s.at(q) for q in qs], [s.wind(q) for q in qs], (.25, .36, .6)[lod], (.14, .26, .45)[lod], DEEP, c1, lod == 0)
GOLD, PALE, RUST = np.array((.76, .65, .39)), np.array((.86, .77, .53)), np.array((.66, .50, .33))

def panicle(m, c, g, lod, size, c0, c1):
    """Bent grass: hair-fine branches in an open cone, a few small seeds on each."""
    c0, c1 = c0 * c.tone, np.minimum(c1 * c.tone, .97); L = size / c.H; c.stem(m, lod, 1 + L * (.9 if lod == 0 else .35), GOLD * .86)
    if lod == 2: k = flat(c.spin); kite(m, c.at(1), c.at(1 + L), k * 2.1, c0, c1, 1, UP, .38); return
    n = (9, 6)[lod]
    for i in range(n):
        f = i / n; an = c.spin + i * 2.4; p = c.at(1 + L * .82 * f); o = flat(an); l = size * (.38 * (1 - f) ** .8 + .12) * g.uniform(.8, 1.15); e = p + o * l * .74 + UP * l * g.uniform(.38, .66); a = c.wind(1 + L * f); s = np.array((-o[1], o[0], 0)); col = lerp(c0, c1, .25 + .75 * f)
        if lod: kite(m, lerp(p, e, .18), e + o * 1.2, s * .95 + UP * .4, c0, col, a, unit(UP + o * .4), .6); continue
        put(m, [p - UP * .13, p + UP * .13, e], UP, [GOLD * .8, GOLD * .8, c0], a, [(0, 1, 2)])
        for j, q in enumerate((.48, .76, 1.)):
            b = lerp(p, e, q) - UP * .25; d = unit(o * g.uniform(.3, .9) + UP * g.uniform(.1, .9) + s * (-.75, .75, 0)[j]); w = unit(np.cross(d, (UP, o, s)[(i + j) % 3] + .1 * d[::-1])); kite(m, b, b + d * g.uniform(2.3, 3.2), w * .50, c0 * .94, np.minimum(col * g.uniform(.95, 1.08), .97), a, unit(UP + o * .5))
    p = c.at(1 + L * .78); kite(m, p, c.at(1 + L) + UP * .8, flat(c.spin) * (.42, .8)[lod], c0, c1, 1, UP)

def spike(m, c, g, lod, size, c0, c1):
    """Foxtail and brome: a slim nodding spike with a ragged, bristled edge."""
    c0, c1 = c0 * c.tone, np.minimum(c1 * c.tone, .97); L = size / c.H; c.stem(m, lod, 1.0 + L * .1, GOLD * .84); k1 = flat(c.spin); k2 = np.array((-k1[1], k1[0], 0))
    if lod == 2: kite(m, c.at(1), c.at(1 + L * 1.1), k1 * 1.5, c0, c1, 1, UP, .45); return
    qs = (0, .22, .55, 1.) if lod == 0 else (0, .4, 1.); wide = (.36, .68, .56, .06) if lod == 0 else (.4, .92, .1)
    for k in (k1, k2):
        p = [x for q, w in zip(qs, wide) for x in (c.at(1 + L * q) - k * w, c.at(1 + L * q) + k * w)]; col = [lerp(c0 * .9, c1 * .95, q) for q in qs for _ in (0, 1)]; put(m, p, unit(UP + k * .2), col, 1, [x for i in range(len(qs) - 1) for x in ((2 * i, 2 * i + 1, 2 * i + 3), (2 * i, 2 * i + 3, 2 * i + 2))])
    for i in range((13, 4)[lod]): # scales with long bristles, closing towards the tip
        f = (i + .3) / (13, 4)[lod]; an = c.spin + i * 2.4; o = flat(an); q = 1 + L * f * .93; p = c.at(q); ax = unit(c.at(q + .02) - p); d = unit(ax + o * g.uniform(.34, .6) * (1 - .45 * f)); s = np.cross(d, o); s = unit(s + .01) * (.42, .7)[lod]; l = (3.5 - 1.0 * f) * g.uniform(.85, 1.2) * (1, 1.5)[lod]
        put(m, [p - s, p + s, p + d * l + o * .2], unit(UP + o * .5), [lerp(c0, c1, f) * .96, lerp(c0, c1, f) * .96, np.minimum(c1 * 1.08, .98)], 1, [(0, 1, 2)])

def oat(m, c, g, lod, size, c0, c1):
    """Wild oat: a few husks hanging from threads, pale enough to catch the sun."""
    c0, c1 = c0 * c.tone, np.minimum(c1 * c.tone, .97); L = size / c.H; c.stem(m, lod, 1 + L * (.95 if lod == 0 else .6), GOLD * .9)
    if lod == 2: kite(m, c.at(1 + L * 1.05), c.at(1 + L * .1), flat(c.spin) * 2.0, c0, c1, 1, UP, .6); return
    n = (10, 6)[lod]
    for i in range(n):
        f = i / n; an = c.spin + i * 2.4; o = flat(an); p = c.at(1 + L * f); l = size * (.30 * (1 - f) + .10) * g.uniform(.8, 1.2); e = p + o * l + UP * l * .42; drop = unit(o * g.uniform(.15, .55) - UP); h = (3.6, 4.8)[lod] * g.uniform(.85, 1.15); s = np.array((-o[1], o[0], 0)); a = c.wind(1 + L * f)
        if lod == 0: put(m, [p - UP * .12, p + UP * .12, e], UP, GOLD * .86, a, [(0, 1, 2)])
        tw = unit(s * math.cos(i * 1.9) + o * math.sin(i * 1.9)); kite(m, e, e + drop * h, tw * (.72, 1.05)[lod], c0, c1, a, unit(UP + o * .45), .4)
        if lod == 0: put(m, [e + drop * h * .5 - tw * .1, e + drop * h * .5 + tw * .1, e + drop * h * 1.5 + o * .9], UP, c1, a, [(0, 1, 2)]) # its bristle

def seeds(seed, lod, heads, blades, tall):
    """heads: (shape, count, height range, head length, root colour, tip colour). The mixed heights keep a stand from ending in a level line."""
    m = R.Mesh(); i = 0
    for shape, n, (lo, hi), size, c0, c1 in heads:
        keep = n if lod < 2 else max(1, round(n * .72))
        for j in range(n):
            i += 1; g = rng(seed, 1, i); H = lerp(lo, hi, ((j + g.random()) / n) ** .85); c = Culm(g, 15, H, g.uniform(.05, .24), g.uniform(.15, .85)); sz = size * g.uniform(.78, 1.18)
            if j < keep: shape(m, c, g, lod, sz, c0, c1)
    step = (1, 2, 4)[lod]
    for k in range(0, blades, step):
        g = rng(seed, 2, k); a = g.random() * 6.283; b = flat(a) * 15 * math.sqrt(g.random()); tip = np.array((WARM, STRAW, LEAF, WARM, SAGE)[g.integers(5)]) * g.uniform(.88, 1.06); blade(m, g, b, a + g.normal(0, .8), tall * g.uniform(.5, 1.15), g.uniform(.25, 1.0), g.uniform(.5, .85) * (1, 1.7, 3.4)[lod], DEEP, tip, (3, 2, 1)[lod], curl=g.uniform(0, .22))
    return m

# ------------------------------------------------------------------------------------------- blades
def sward(seed, lod, n, tall, tips, spread=15.5, wisps=2):
    """Mixed blades: long arching ones, a short green understorey, a little straw and a wisp or two gone to seed."""
    m = R.Mesh()
    for k in range(0, n, (1, 3, 6)[lod]):
        g = rng(seed, 3, k); long = g.random() < .58 or lod == 2; a = g.random() * 6.283; b = flat(a) * spread * math.sqrt(g.random()); dry = g.random() < .13; tip = np.array(STRAW if dry else tips[g.integers(len(tips))]) * g.uniform(.86, 1.08)
        h = tall * (g.uniform(.72, 1.22) if long else g.uniform(.3, .62)); segs = (3 if long else 2, 2, 1)[lod]; w = (g.uniform(.5, .82) if long else g.uniform(.6, .95)) * (1, 2.0, 3.6)[lod]
        blade(m, g, b, a + g.normal(0, .8), h, g.uniform(.3, 1.15) if long else g.uniform(.15, .8), w, DEEP, tip, segs, curl=g.uniform(0, .3) if long else 0)
    for k in range(wisps if lod < 2 else 0): g = rng(seed, 4, k); c = Culm(g, 10, tall * g.uniform(1.0, 1.25), g.uniform(.12, .3), 1.); spike(m, c, g, lod, 7.5, np.array(WARM), np.array(STRAW))
    return m

# ------------------------------------------------------------------------------------------- flowers
def bloom(g, i, n, spread, H, lean=.16):
    """Where head i of n stands and which way it looks: mostly up and sunward, a few turned aside, none quite flat."""
    a = i * 2.4 + g.random() * .7; b = flat(a) * spread * math.sqrt((i + .4) / n); top = b + flat(a + g.normal(0, .6)) * H * g.uniform(.3, 1.) * lean + flat(0) * H * .07 + UP * H; tilt = math.radians(g.uniform(24, 62)); az = g.normal(0, .85); face = unit(flat(az) * math.sin(tilt) + UP * math.cos(tilt)); return b, top, face
def stem(m, b, top, face, lod, c1=GREEN, w=.24):
    """Bends over just under the flower, so the head sits on the stem instead of through it."""
    if lod == 2: return
    knee = top - face * 1.6 - UP * 1.2; mid = lerp(b, knee, .55) + unit(b - top + UP * .01) * (1, 1, 0) * .8; path = [b, mid, knee, top] if lod == 0 else [b, top]; q = np.array([0, .5, .92, 1.] if lod == 0 else [0, 1.]); thread(m, path, q ** 1.5, w * (1, 1.5)[lod], w * (.75, 1.3)[lod], DEEP, c1, lod == 0)
def dome(m, c, n, r, h, sides, c0, c1):
    u, v = frame(n); ring = [c + (u * math.cos(x) + v * math.sin(x)) * r for x in np.arange(sides) / sides * 6.283]; put(m, [c + n * h] + ring, [unit(n + UP * .6)] + [unit(unit(p - c) * .7 + n * .5 + UP * .5) for p in ring], [c1] + [c0] * sides, 1, [(0, 1 + k, 1 + (k + 1) % sides) for k in range(sides)])
def basal(m, key, n, h, w, lod, tip=LEAF, r=5):
    for k in range(0, n, (1, 2, 3)[lod]): g = rng(key, 9, k); a = k * 2.4 + g.random(); blade(m, g, flat(a) * r * g.random(), a, h * g.uniform(.6, 1.15), g.uniform(.5, 1.1), w * g.uniform(.8, 1.2) * (1, 1.5, 2.2)[lod], DEEP, np.array(tip) * g.uniform(.9, 1.08), (2, 2, 1)[lod])

def daisy(seed, lod, n, H):
    m = R.Mesh(); basal(m, seed, 7, 15, 1.0, lod)
    for i in range(n):
        g = rng(seed, 5, i); h = H * g.uniform(.58, 1.18); b, c, f = bloom(g, i, n, 12, h); stem(m, b, c, f, lod); u, v = frame(f); white = np.array((.94, .92, .85)) * g.uniform(.93, 1.02); r = 4.3 * g.uniform(.8, 1.12); cup = g.uniform(-.18, .34); spin = g.random() * 6.283
        if lod == 2: put(m, [c + (u * math.cos(x) + v * math.sin(x)) * r * .92 for x in spin + np.arange(4) * 1.571], unit(f + UP), white * .96, 1, [(0, 1, 2), (0, 2, 3)]); dome(m, c + f * .25, f, 1.5, .5, 3, (.90, .68, .16), (.95, .76, .22)); continue
        k_ = (12, 6)[lod]
        for k in range(k_): # separate petals, so light and grass show between them
            x = spin + k / k_ * 6.283 + g.normal(0, .07); o = u * math.cos(x) + v * math.sin(x); s = -u * math.sin(x) + v * math.cos(x); l = r * g.uniform(.86, 1.08); e = c + o * l + f * l * (cup + g.normal(0, .07)); kite(m, c + o * .7, e, s * (.98, 1.75)[lod], white * (.90, .88, .80), white, 1, unit(f + UP * .8 + o * .25), .68, white * .97)
        dome(m, c + f * .12, f, 1.45, .75, (6, 4)[lod], (.86, .61, .13), (.96, .78, .24))
    return m

def poppy(seed, lod, n, H):
    """Four crumpled petals in two pairs round a dark eye. Some are goblets, some wide open. R of the petals runs 148 to 218, as Repaint() expects."""
    m = R.Mesh(); basal(m, seed, 7, 17, 1.15, lod, SAGE, 6); P0, P1 = np.array((.58, .17, .10)), np.array((.855, .34, .18))
    for i in range(n):
        g = rng(seed, 6, i); h = H * g.uniform(.6, 1.15); b, c, f = bloom(g, i, n, 11, h, .2); stem(m, b, c, f, lod, GREEN * 1.05, .23); u, v = frame(f); r = 5.0 * g.uniform(.78, 1.12); open_ = g.uniform(.12, 1.); rise = lerp(1.0, .30, open_); spin = g.random() * 6.283
        ray = lambda x: u * math.cos(x) + v * math.sin(x)
        if lod == 2:
            rim = [c + ray(spin + k * 1.571) * r * .84 + f * r * rise * .7 for k in range(4)]; put(m, [c] + rim, unit(f * .7 + UP), [P0 * 1.1] + [P1 * .96, P1, P1 * .9, P1], 1, [(0, k + 1, (k + 1) % 4 + 1) for k in range(4)]); continue
        for k in range(4):
            x = spin + k * 1.571 + g.normal(0, .1); inner = k % 2; w = .98 - .12 * inner; tone = g.uniform(.90, 1.02); rows = []; wave = g.normal(0, .055, 4); reach = (1.05, .93)[inner]
            for q, rad, up, ts in ((.55, .62, .50, (-1, 0, 1)), (1., 1., 1., (-.92, -.34, .34, .92))): rows.append([c + ray(x + t * w) * r * rad * reach * (1 - .13 * q * t * t) * (1 + wave[j] * q) + f * r * rise * (up * (1 - .10 * inner) + (1.3 * wave[3 - j] if q == 1 else 0)) for j, t in enumerate(ts)])
            e = [c] + rows[0] + rows[1]; nn = [unit(f + UP * .6)] + [unit(f * .7 + UP * .6 - ray(x + t * w) * .55 * rise) for ts in ((-1, 0, 1), (-.92, -.34, .34, .92)) for t in ts]; mid = lerp(P0, P1, .52) * tone; lip = np.minimum(P1 * tone, (.855, 1, 1)); col = [P0] + [mid * .96, mid * 1.05, mid * .96] + [lip * .95, lip, lip * .98, lip * .92]
            if lod: put(m, [e[0], e[4], (e[5] + e[6]) / 2 + (e[5] - e[0]) * .06, e[7]], [nn[0], nn[4], nn[5], nn[7]], [P0, lip * .95, lip, lip * .92], 1, [(0, 1, 2), (0, 2, 3)])
            else: put(m, e, nn, col, 1, [(0, 1, 2), (0, 2, 3), (1, 4, 5), (1, 5, 2), (2, 5, 6), (2, 6, 3), (3, 6, 7)])
        dome(m, c + f * .35, f, 1.15, 1.0, (6, 4)[lod], (.15, .14, .11), (.36, .38, .19))
    for k in range(2 if lod == 0 else 0): # one nodding bud and one green seed cup
        g = rng(seed, 7, k); a = 1.9 + k * 2.6; b = flat(a) * 6; t = b + flat(a) * 5 + UP * H * (.66, .98)[k]; thread(m, [b, lerp(b, t, .6) + UP * 2, t], [0, .5, .95], .22, .17, DEEP, GREEN); f = (-UP if k == 0 else UP); dome(m, t, f, 1.05, 2.3 if k == 0 else .5, 5, GREEN * 1.1, (.46, .50, .24)); dome(m, t, -f, 1.05, 1.0 if k == 0 else 2.0, 5, GREEN * 1.1, GREEN)
    return m

def bell(seed, lod, spires, H):
    """Larkspur. Small hooded florets, loose at the foot and closing to buds, on spires of clearly different heights."""
    m = R.Mesh(); V0, V1, BUD = np.array((.58, .43, .82)), np.array((.45, .35, .74)), np.array((.42, .44, .42))
    for i in range(spires):
        g = rng(seed, 8, i); h = H * (1.10, .84, .60, .96, .46)[i] * g.uniform(.92, 1.06); a = i * 2.4 + g.random(); b = flat(a) * (3 + 7 * g.random()); d = flat(a + g.normal(0, .5)); lean = g.uniform(.05, .20); bow = g.uniform(-.05, .09); at = lambda q: b + d * h * (lean * q + bow * q * q) + UP * h * q; foot = g.uniform(.34, .44); hue = g.uniform(-.045, .055); tone = np.array((1 + hue, 1 - hue * .4, 1)) * g.uniform(.93, 1.05)
        qs = np.linspace(0, 1, (4, 3, 2)[lod]); thread(m, [at(q) for q in qs], qs ** 1.5, (.30, .36, .5)[lod], .14, DEEP, GREEN, lod == 0); n = round((26, 10, 5)[lod] * (h / H) ** .7)
        for k in range(n):
            q = (k + .2) / n; z = foot + (1 - foot) * q; an = a + k * 2.4 + g.normal(0, .15); o = flat(an); s = np.array((-o[1], o[0], 0)); grow = (1 - q) ** .62; l = (3.3 * grow + .9) * g.uniform(.84, 1.16) * (1, 1.6, 2.3)[lod]; p = at(z); col = lerp(V0, V1, q ** .8) * tone * g.uniform(.91, 1.08); col = lerp(col, BUD, R.smooth(.80, 1, q)); wind = z ** 1.5; nn = unit(UP + o * .7); deep = col * .74; lite = np.minimum(col * 1.18, 1)
            if lod: kite(m, p - UP * l * .25, p + o * l * .95 + UP * l * .12, s * l * .60 + UP * l * .22, col * .84, lite, wind, nn, .62); continue
            lip = p + o * l; put(m, [p, p + o * l * .55 + UP * l * .48 + s * l * .46, lip + UP * l * .10, p + o * l * .55 + UP * l * .48 - s * l * .46], nn, [deep, lite, col, lite], wind, [(0, 1, 2), (0, 2, 3)]) # hood
            if q < .84: put(m, [p + o * l * .3, lip - UP * l * .52 + s * l * .44, lip - UP * l * .52 - s * l * .44], unit(UP * .8 + o), [deep, np.minimum(lite * 1.05, 1), lite], wind, [(0, 1, 2)]) # lip
    for k in range(0, 9, (1, 2, 4)[lod]): g = rng(seed, 9, k); a = k * 2.4; blade(m, g, flat(a) * 4 * g.random(), a, g.uniform(13, 27), g.uniform(.7, 1.15), 1.5 * (1, 1.5, 2.2)[lod], DEEP, np.array((.36, .46, .19)) * g.uniform(.9, 1.1), (2, 2, 1)[lod])
    return m

def butter(seed, lod, n, H):
    m = R.Mesh(); basal(m, seed, 6, 13, 1.1, lod)
    for i in range(n):
        g = rng(seed, 10, i); b, c, f = bloom(g, i, n, 12, H * g.uniform(.55, 1.2), .24); stem(m, b, c, f, lod, GREEN, .19); u, v = frame(f); r = 2.9 * g.uniform(.82, 1.14); cup = g.uniform(.25, .75); y = np.array((.96, .80, .22)) * g.uniform(.93, 1.02); spin = g.random() * 6.283; ray = lambda x: u * math.cos(x) + v * math.sin(x)
        if lod == 2: put(m, [c + ray(spin + k * 2.094) * r * 1.15 + f * r * .4 for k in range(3)], unit(f + UP), y, 1, [(0, 1, 2)]); continue
        for k in range(5 if lod == 0 else 4): w = 6.283 / (5 if lod == 0 else 4); o = ray(spin + k * w); s = ray(spin + k * w + 1.571); kite(m, c, c + o * r + f * r * cup, s * r * (.52, .66)[lod] + f * r * .05, y * (.84, .74, .5), y, 1, unit(f + UP - o * .3), .70, y * .97)
        if lod == 0: dome(m, c + f * .3, f, .7, .5, 4, (.80, .58, .10), (.90, .72, .16))
    return m

G1, G2 = [LEAF, LEAF, WARM, SAGE, FRESH], [LEAF, FRESH, WARM, WARM, SAGE]
MIX = {
    'SeedA': lambda l: seeds(21, l, [(panicle, 6, (44, 84), 22, RUST, GOLD), (spike, 3, (36, 70), 10.5, GOLD, PALE)], 22, 45),
    'SeedB': lambda l: seeds(22, l, [(spike, 8, (38, 82), 12.5, GOLD, PALE), (panicle, 1, (78, 84), 20, RUST, GOLD)], 22, 48),
    'SeedC': lambda l: seeds(23, l, [(oat, 6, (46, 84), 21, GOLD, PALE), (spike, 3, (34, 62), 9.5, RUST, GOLD)], 22, 50),
    'BladeA': lambda l: sward(31, l, 42, 41, G1, 15.5, 1), 'BladeB': lambda l: sward(32, l, 42, 37, G2, 17, 2),
    'DaisyA': lambda l: daisy(41, l, 7, 37), 'DaisyB': lambda l: daisy(42, l, 5, 33),
    'PoppyA': lambda l: poppy(51, l, 5, 45), 'PoppyB': lambda l: poppy(52, l, 4, 40),
    'BellA': lambda l: bell(61, l, 4, 62), 'BellB': lambda l: bell(62, l, 5, 58), 'Butter': lambda l: butter(71, l, 8, 31) }
if __name__ == '__main__':
    for name, make in MIX.items():
        for lod in range(3): make(lod).save('SM_Meadow' + name, lod)
    print('MEADOW BUILD COMPLETE', len(MIX), 'meshes', flush=True)
