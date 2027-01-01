"""Builds the ranges beyond the Emerald Reach. Everything is made here from numbers; no outside inputs.

blender --background --factory-startup --python-exit-code 1 --python scripts/vista_build.py -- [carve ranges forest rocks tex fall mist dress]

Run vista_layout.py first. Groups run in the order given; ranges, forest and mist read what carve leaves in assets/vista/work.
Output: assets/vista/mesh/*.reach, assets/vista/tex/*.png, assets/vista/forest.bin, and the table in ReachVista.cpp (dress).
Units are metres while carving, centimetres in the files. Axes are Unreal's: X forward, Y right, Z up.
"""
import math, os, re, sys, time
import numpy as np
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); ART = os.path.join(ROOT, 'assets', 'vista'); WORK = os.path.join(ART, 'work'); sys.path.insert(0, HERE)
import reach_build as R
R.MESH, R.TEX = os.path.join(ART, 'mesh'), os.path.join(ART, 'tex')
for d in (R.MESH, R.TEX, WORK): os.makedirs(d, exist_ok=True)
T0 = time.time(); smooth, unit, lerp, mix = R.smooth, R.unit, R.lerp, R.mix
N, HALF = 2048, 2000.; CELL = 2 * HALF / N
EYE = np.array((-14., 0., 2.2))
SUN = -np.array((math.cos(math.radians(-37)) * math.cos(math.radians(58)), math.cos(math.radians(-37)) * math.sin(math.radians(58)), math.sin(math.radians(-37)))) # towards the sun, as in EmeraldReach.cpp
def say(s): print(f'VISTA {s}  {time.time()-T0:.1f}s', flush=True)
def axis(): return (np.arange(N) + .5) * CELL - HALF
def sample(F, x, y):
    """Bilinear lookup of a carved grid at metres x, y."""
    u, v = np.clip((x + HALF) / CELL - .5, 0, N - 1.001), np.clip((y + HALF) / CELL - .5, 0, N - 1.001); i, j = u.astype(int), v.astype(int); a, b = u - i, v - j
    if F.ndim == 3: a, b = a[..., None], b[..., None]
    return (F[j, i] * (1 - a) + F[j, i + 1] * a) * (1 - b) + (F[j + 1, i] * (1 - a) + F[j + 1, i + 1] * a) * b
PERM = np.random.default_rng(77).random((256, 256))
def vn(x, y):
    i, j = np.floor(x).astype(int), np.floor(y).astype(int); u, v = x - i, y - j; u = u * u * u * (u * (u * 6 - 15) + 10); v = v * v * v * (v * (v * 6 - 15) + 10); p = lambda a, b: PERM[a & 255, b & 255]
    return lerp(lerp(p(i, j), p(i + 1, j), u), lerp(p(i, j + 1), p(i + 1, j + 1), u), v)
def fbm(x, y, oct=5, gain=.5):
    out, amp, tot = 0, 1, 0
    for k in range(oct): out = out + amp * vn(x, y); tot += amp; x, y, amp = x * 1.62 - y * 1.18 + 13.7, x * 1.18 + y * 1.62 + 5.1, amp * gain # each octave is turned, so no grid shows
    return out / tot
def ridged(x, y, oct=5):
    out, amp, w, tot = 0, 1, 1, 0
    for k in range(oct): v = (1 - np.abs(2 * vn(x, y) - 1)) ** 1.7; out = out + v * amp * w; w = np.clip(v * 1.5, 0, 1); tot += amp; x, y, amp = x * 1.62 - y * 1.18 + 3.3, x * 1.18 + y * 1.62 + 8.8, amp * .5
    return out / tot

# ------------------------------------------------------------------------------------------- where the mountains stand
# bearing from the hunter (degrees, right is positive), distance, the angle its top reaches above the horizon, half width across
# the view and along it (metres), and how cliffy it is. The ring sits at bearing 4.6 and its top reaches 13.5 degrees.
PEAKS = [
    # the landmark left of the ring: one high shouldered mesa, stepping down to the gap
    (-11.8, 760, 12.9, 100, 130, 1.), (-7.9, 735, 10.4, 78, 104, 1.), (-16, 800, 11.4, 92, 140, 1.), (-4.6, 700, 7.9, 70, 100, .9), (-20, 860, 16.0, 120, 170, 1.), (-27, 900, 20.0, 150, 200, 1.),
    (-10.2, 742, 13.6, 46, 62, 1.), (-13.9, 772, 12.7, 48, 64, 1.), (-6.2, 716, 9.6, 40, 54, 1.), (-18.4, 815, 13.4, 56, 74, 1.), # towers that break its rim
    # low forested spurs, closing in from both sides of the valley floor
    (-6, 410, 3.9, 120, 60, .25), (-1.5, 520, 3.5, 85, 70, .3), (10.5, 440, 4.4, 110, 62, .25), (4.5, 620, 3.0, 90, 70, .35),
    # right of the gap, seen through and over the arches
    (13.5, 840, 10.4, 84, 120, .95), (18.5, 800, 15.0, 105, 140, 1.), (25, 860, 17.5, 130, 170, 1.), (32, 820, 19.5, 150, 180, 1.),
    # the far range that closes the valley, pale and low behind the ring
    (-1.5, 1560, 7.0, 190, 170, 1.), (3.6, 1680, 5.6, 170, 170, 1.), (8.2, 1540, 7.6, 170, 180, 1.), (-6, 1480, 8.0, 200, 190, 1.), (12.5, 1500, 9.4, 190, 190, 1.),
    # all the way round, with a wide gap behind the hunter
    (-42, 820, 21, 170, 200, 1.), (-58, 900, 22.5, 190, 220, 1.), (-76, 860, 19.5, 170, 200, 1.), (-95, 930, 21.5, 210, 220, 1.), (-114, 900, 18.5, 180, 210, 1.), (-132, 1000, 17, 190, 220, 1.), (-148, 1150, 12.5, 180, 220, 1.),
    (-160, 620, 4.2, 150, 90, .3), (176, 1450, 7.5, 240, 190, 1.), (166, 1380, 9.0, 200, 190, 1.), (-171, 1400, 9.5, 220, 190, 1.), (160, 700, 4.5, 150, 90, .3), (150, 1050, 13.5, 190, 220, 1.),
    (46, 860, 21, 170, 200, 1.), (62, 900, 19.5, 180, 210, 1.), (80, 860, 22.0, 180, 200, 1.), (100, 940, 20, 200, 220, 1.), (118, 900, 20.5, 180, 210, 1.), (134, 980, 17.0, 190, 220, 1.) ]
def macro(X, Y):
    """Broad shapes only. Returns height and how hard the rock is."""
    wx, wy = 46 * (fbm(X / 190 + 3, Y / 190, 4) - .5), 46 * (fbm(X / 190, Y / 190 + 40, 4) - .5); H, best, hard = (np.zeros_like(X) for _ in range(3)); g = np.random.default_rng(5)
    for b, d, e, w, l, c in PEAKS:
        a = math.radians(b); cx, cy = EYE[0] + d * math.cos(a), d * math.sin(a); far = 3.6 * max(w, l) + 60; i0, i1, j0, j1 = (int(np.clip((q + HALF) / CELL, 0, N)) for q in (cx - far, cx + far, cy - far, cy + far)); box = np.s_[j0:j1, i0:i1] # nothing of it is left further out
        dx, dy = X[box] + 2 * wx[box] - cx, Y[box] + 2 * wy[box] - cy; along, across = dx * math.cos(a) + dy * math.sin(a), -dx * math.sin(a) + dy * math.cos(a); tilt = g.uniform(-.35, .35); across, along = across + tilt * along, along - tilt * across
        top = d * math.tan(math.radians(e)); r = np.sqrt((across / w) ** 2 + (along / l) ** 2); r = r * (1 + .30 * (vn(np.arctan2(along, across) * 1.9 + 7 + b, np.full_like(r, b * 1.3)) - .5))
        # a broken crown, steep shoulders, then a long apron
        h = top * ((1 - .17 * smooth(0, .55, r)) * (1 - smooth(.42, 1.12, r)) * .50 + .50 * np.exp(-(r / 1.5) ** 2 * 1.05)) if c > .5 else top * np.exp(-r ** 2 * .9); h = np.maximum(h, 0); hard[box] = np.where(h > best[box], c, hard[box]); best[box] = np.maximum(best[box], h); H[box] += h ** 6 # joins neighbours softly, and leaves level ground level
    return H ** (1 / 6), hard
LAYERS = np.cumsum(np.random.default_rng(12).uniform(9, 27, 60)) - 20 # tops of the sandstone beds
def bedded(Z, amount):
    """Hard beds stand as cliffs, soft ones weather back to slopes. Keeps the overall height."""
    i = np.clip(np.searchsorted(LAYERS, Z) - 1, 0, len(LAYERS) - 2); lo, hi = LAYERS[i], LAYERS[i + 1]; t = np.clip((Z - lo) / (hi - lo), 0, 1); hard = np.random.default_rng(13).uniform(.52, .80, len(LAYERS))[i]
    s = np.where(t < hard, t / hard * .22, .22 + .78 * smooth(0, 1, (t - hard) / (1 - hard))); return lerp(Z, lo + s * (hi - lo), amount)
def erode(Z, soft, drops, steps, seed, wet=3.2):
    """Rain: every drop runs downhill, cuts while it speeds up and leaves its load where the slope eases."""
    g = np.random.default_rng(seed); z = Z.ravel().copy(); laid = np.zeros(N * N); flow = np.zeros(N * N); k = soft.ravel(); want = np.flatnonzero(Z.ravel() > 6); busy = np.zeros(N * N)
    for batch in range(drops):
        at = want[g.integers(0, len(want), 160000)]; x, y = at % N + g.random(len(at)) - .5, at // N + g.random(len(at)) - .5; vx = np.zeros(len(at)); vy = vx.copy(); load = vx.copy(); water = np.ones(len(at)); speed = vx + .6
        for s in range(steps):
            live = (x > 2) & (x < N - 3) & (y > 2) & (y < N - 3)
            if not live.all(): x, y, vx, vy, load, water, speed = (q[live] for q in (x, y, vx, vy, load, water, speed))
            i, j = x.astype(int), y.astype(int); u, v = x - i, y - j; a = j * N + i; z00, z10, z01, z11 = z[a], z[a + 1], z[a + N], z[a + N + 1]; h = (z00 * (1 - u) + z10 * u) * (1 - v) + (z01 * (1 - u) + z11 * u) * v
            gx, gy = (z10 - z00) * (1 - v) + (z11 - z01) * v, (z01 - z00) * (1 - u) + (z11 - z10) * u; vx, vy = vx * .25 - gx * .75, vy * .25 - gy * .75; l = np.sqrt(vx * vx + vy * vy) + 1e-6; vx, vy = vx / l, vy / l; x, y = x + vx, y + vy
            i2, j2 = np.clip(x.astype(int), 0, N - 2), np.clip(y.astype(int), 0, N - 2); u2, v2 = x - i2, y - j2; b = j2 * N + i2; h2 = (z[b] * (1 - u2) + z[b + 1] * u2) * (1 - v2) + (z[b + N] * (1 - u2) + z[b + N + 1] * u2) * v2; dh = h2 - h
            cap = np.maximum(-dh, .012) * speed * water * wet; over = load > cap; up = dh > 0; drop = np.where(up, np.minimum(dh, load), np.where(over, (load - cap) * .10, 0)); cut = np.where(~up & ~over, np.minimum((cap - load) * .22 * k[a], -dh * .55), 0); np.add.at(busy, a, 1); ch = (drop - cut) / busy[a]; busy[a] = 0; load = load - ch # drops sharing a cell share the work, or they would dig and heap without limit
            w = [(1 - u) * (1 - v), u * (1 - v), (1 - u) * v, u * v]
            for q, o in zip(w, (0, 1, N, N + 1)): np.add.at(z, a + o, ch * q)
            np.add.at(laid, a, np.maximum(drop, 0)); np.add.at(flow, a, water); speed = np.minimum(np.sqrt(np.maximum(speed * speed - dh * .9, .04)), 4); water *= .975
    return z.reshape(N, N), laid.reshape(N, N), flow.reshape(N, N)
def blur(F, n=1):
    for _ in range(n): F = (F + np.roll(F, 1, 0) + np.roll(F, -1, 0)) / 3; F = (F + np.roll(F, 1, 1) + np.roll(F, -1, 1)) / 3
    return F
def settle(Z, limit, rounds):
    """Loose stone slides until it lies at its own angle. limit is the steepest drop between cells, per cell."""
    for _ in range(rounds):
        move = np.zeros_like(Z)
        for ax, s in ((0, 1), (0, -1), (1, 1), (1, -1)): d = Z - np.roll(Z, s, ax); m = np.maximum(d - limit, 0) * .2; move -= m; move += np.roll(m, -s, ax)
        Z = Z + move
    return Z
def ground():
    """The valley's own height in metres on the carved grid, where it is known (inside 190 m)."""
    a = np.fromfile(os.path.join(WORK, 'near.bin'), '<f4').reshape(761, 761, 2)[..., 0].astype(float) / 100; ax = axis(); X, Y = np.meshgrid(ax, ax); u, v = np.clip((X + 190) / .5, 0, 759.9), np.clip((Y + 190) / .5, 0, 759.9); i, j = u.astype(int), v.astype(int); u, v = u - i, v - j
    return (a[j, i] * (1 - u) + a[j, i + 1] * u) * (1 - v) + (a[j + 1, i] * (1 - u) + a[j + 1, i + 1] * u) * v
def outer(X, Y):
    """Carries the height at 185 m outwards, so the slopes flow into the ranges."""
    r = np.hypot(X, Y); th = np.arctan2(Y, X); ring = np.fromfile(os.path.join(WORK, 'ring.bin'), '<f4').reshape(41, 1440)[35].astype(float) / 100; t = (th / (2 * np.pi) * 1440) % 1440; i = t.astype(int); f = t - i; return ring[i % 1440] * (1 - f) + ring[(i + 1) % 1440] * f
def carve():
    ax = axis(); X, Y = np.meshgrid(ax, ax); rr = np.hypot(X, Y); H, hard = macro(X, Y); say('blocked out')
    H = H * (1 + (.40 * (ridged(X / 150 + 9, Y / 150 + 2, 5) - .42) + .15 * (ridged(X / 74 + 4, Y / 74 + 7, 4) - .42) * smooth(.3, .9, hard)) * smooth(8, 60, H)) + 15 * (fbm(X / 62, Y / 62, 4) - .5) * smooth(10, 70, H)
    warp = 9 * (fbm(X / 260, Y / 260 + 9, 3) - .5) + .030 * X - .022 * Y # the beds dip a little and are never quite level
    Z = bedded(H + warp, .96 * smooth(.3, .9, hard) * smooth(16, 46, H)) - warp; say('bedded')
    floor = outer(X, Y); Z = Z + floor * np.exp(-np.maximum(rr - 185, 0) / 95) * smooth(170, 200, rr); soft = lerp(1., .55, hard)
    Z, laid, flow = erode(Z, soft, 7, 90, 21); say('rained')
    Z2 = bedded(Z + warp, .66 * smooth(.3, .9, hard) * smooth(20, 50, Z)) - warp; loose = smooth(.02, .5, blur(laid, 1)); Z = lerp(Z2, Z, loose); Z = lerp(Z, settle(Z, .62 * CELL, 24), .25 + .75 * loose)
    Z, l2, f2 = erode(Z, soft * .8, 2, 60, 22, 2.2); laid += l2; flow += f2; say('rained again')
    near = ground(); t = smooth(178, 215, rr); Z = np.where(rr < 186, near, 0) * (1 - t) + np.where(rr < 186, near * t, Z * t + floor * (1 - t)) # exactly the valley's height where the two meet
    Z = np.minimum(Z, blur(Z, 14) + 7.5) # weathers needles off the skyline
    gy, gx = np.gradient(Z, CELL); slope = np.hypot(gx, gy); nz = 1 / np.sqrt(1 + slope ** 2); Nn = np.stack([-gx * nz, -gy * nz, nz], -1)
    # light the mesh cannot work out for itself at this distance: how much sky each place sees, and the mountains' own shade
    sky = np.zeros_like(Z); dirs = 12
    for k in range(dirs):
        a = k * 2 * np.pi / dirs; best = np.full_like(Z, -.2)
        for s in (2, 4, 8, 15, 27, 48): best = np.maximum(best, (np.roll(Z, (-round(s * math.sin(a)), -round(s * math.cos(a))), (0, 1)) - Z) / (s * CELL))
        sky += 1 - np.maximum(best, 0) / np.sqrt(1 + best ** 2)
    sky /= dirs; sd = SUN[:2] / np.linalg.norm(SUN[:2]); rise = SUN[2] / np.linalg.norm(SUN[:2]); shade = np.zeros_like(Z)
    for s in np.unique(np.round(np.geomspace(2, 260, 46)).astype(int)): shade = np.maximum(shade, smooth(-.03, .07, (np.roll(Z, (-round(s * sd[1]), -round(s * sd[0])), (0, 1)) - Z) / (s * CELL) - rise))
    sun = 1 - blur(shade, 1); say('lit')
    np.savez(os.path.join(WORK, 'carved.npz'), Z=Z.astype('f4'), N=Nn.astype('f4'), slope=slope.astype('f4'), laid=laid.astype('f4'), flow=flow.astype('f4'), hard=hard.astype('f4'), sky=sky.astype('f4'), sun=sun.astype('f4'), warp=warp.astype('f4')); say(f'carved, highest {Z.max():.0f} m')
def carved(): d = np.load(os.path.join(WORK, 'carved.npz')); return {k: d[k] for k in d.files}

def paint(c):
    """Albedo of every carved cell, shade included. Alpha says how much bare rock shows."""
    ax = axis(); X, Y = np.meshgrid(ax, ax); Z, slope = c['Z'], c['slope']; j, j2, j3 = fbm(X / 130, Y / 130, 4), fbm(X / 34 + 9, Y / 34, 4), fbm(X / 420 + 5, Y / 420, 3)
    beds = Z + c['warp']; i = np.clip(np.searchsorted(LAYERS, beds) - 1, 0, 58); g = np.random.default_rng(14); t = g.random(60)[i]; fine = vn(beds * .42, X * .004) * .6 + vn(beds * 1.3, Y * .006) * .4
    tan_, rose, cream, grey = np.array((.46, .375, .265)), np.array((.43, .315, .225)), np.array((.60, .510, .375)), np.array((.33, .315, .285)) # linear
    rock = mix(np.broadcast_to(tan_, Z.shape + (3,)), rose, smooth(.55, .8, t)); rock = mix(rock, cream, smooth(.30, .12, t)); rock = mix(rock, grey, .55 * smooth(.45, .7, j2 * .6 + j * .4)); rock = rock * (.66 + .62 * fine)[..., None]
    streak = smooth(.45, .8, vn(X * .11, Y * .11)) * smooth(1.2, 2.4, slope); rock = rock * (1 - .38 * streak)[..., None]
    wood, glade, heath, scree = np.array((.040, .066, .022)), np.array((.135, .150, .046)), np.array((.20, .155, .062)), np.array((.36, .31, .235))
    green = mix(np.broadcast_to(glade, Z.shape + (3,)), heath, smooth(.48, .72, j)); dense = smooth(.34, .55, j * .55 + j2 * .30 + j3 * .25) * smooth(1.35, .85, slope) * smooth(215, 125, Z); green = mix(green, wood, .88 * dense)
    bare = smooth(1.0, 1.5, slope + .9 * (j2 - .5)); loose = smooth(.25, 1.6, c['laid']) * smooth(.42, .60, slope) * smooth(.45, .62, j2 * .5 + j * .5) * (1 - bare); col = mix(green, scree, .75 * loose); col = mix(col, rock, bare)
    col = col * (1 - .25 * smooth(40, 320, c['flow']) * (1 - bare))[..., None]
    facing = np.clip(c['N'] @ SUN, 0, 1); ambient = .24; lit = (ambient + facing * c['sun']) / (ambient + facing); shade = lerp(.42, 1., smooth(.30, .95, c['sky'])) * lit
    return np.concatenate([col * shade[..., None], bare[..., None]], -1), dense * (1 - bare) * (1 - loose), shade
EYES = [(-14, 0, 2.2), (0, 0, 2.2), (46, 0, 2.5), (-46, 0, 2.5), (0, 46, 2.5), (0, -46, 2.5), (33, -33, 6), (33, 33, 6), (-33, 33, 6), (-33, -33, 6)]
HORIZONS = []
def seen(P, Z, slack):
    """Which points can be seen from anywhere a Seeker walks. Keeps, for each eye, the highest ground passed along every bearing."""
    A = 2880; r = np.concatenate([np.arange(4, 180, 2.), np.geomspace(180, 2050, 760)]); ok = np.zeros(len(P), bool)
    if not HORIZONS:
        RR, TH = np.meshgrid(r, np.arange(A) * 2 * np.pi / A, indexing='ij')
        for e in EYES: HORIZONS.append(np.maximum.accumulate((sample(Z, e[0] + RR * np.cos(TH), e[1] + RR * np.sin(TH)) - e[2]) / RR, 0))
    for e, top in zip(EYES, HORIZONS):
        p = P - np.array(e); d = np.hypot(p[:, 0], p[:, 1]); t = (np.round(np.arctan2(p[:, 1], p[:, 0]) / (2 * np.pi) * A).astype(int)) % A; i = np.clip(np.searchsorted(r, d * .996) - 1, 0, len(r) - 1); ok |= p[:, 2] + slack >= top[i, t] * d
    return ok

def ranges():
    import bpy
    c = carved(); Z = c['Z'].astype(float); col, _, _ = paint(c); say('painted')
    A, seam = 2800, math.radians(150); r = np.concatenate([np.linspace(155, 190, 14), np.geomspace(192, 1900, 1150)]); th = seam + np.linspace(0, 2 * np.pi * (1 + 1.5 / A), A + 2); RR, TH = np.meshgrid(r, th, indexing='ij'); X, Y = RR * np.cos(TH), RR * np.sin(TH); H = sample(Z, X, Y)
    H = H - lerp(3.2, .12, smooth(155, 170, RR)) * (RR < 172) # tucked under the ground mesh, which ends at 172 m
    P = np.stack([X, Y, H], -1); vis = seen(P.reshape(-1, 3), Z, 1.2).reshape(H.shape); say(f'{vis.mean():.0%} can be seen')
    i = np.arange(H.size).reshape(H.shape); q = np.stack([i[:-1, :-1], i[1:, :-1], i[1:, 1:], i[:-1, 1:]], -1); v = vis.copy()
    for _ in range(3): v = v | np.roll(v, 1, 0) | np.roll(v, -1, 0); v[:, 1:] |= v[:, :-1]; v[:, :-1] |= v[:, 1:] # a margin behind every crest
    q = q[v[:-1, :-1] | v[1:, :-1] | v[1:, 1:] | v[:-1, 1:]]; u, q = np.unique(q, return_inverse=True); q = q.reshape(-1, 4)
    # thin it out by how it looks from the meadow: bearing, height angle and log of distance keep screen shapes true
    flat = np.stack([TH, H / RR, np.log(RR)], -1).reshape(-1, 3)[u] * 100; me = bpy.data.meshes.new('r'); me.vertices.add(len(flat)); me.vertices.foreach_set('co', flat.astype('f4').ravel()); tri = np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]]); me.loops.add(len(tri) * 3); me.loops.foreach_set('vertex_index', tri.ravel().astype('i4')); me.polygons.add(len(tri)); me.polygons.foreach_set('loop_start', np.arange(0, len(tri) * 3, 3, dtype='i4')); me.update()
    o = bpy.data.objects.new('r', me); bpy.context.scene.collection.objects.link(o); m = o.modifiers.new('d', 'DECIMATE'); m.ratio = min(1, BUDGET / len(tri)); m.use_collapse_triangulate = True; say(f'{len(tri)} triangles to thin'); ev = o.evaluated_get(bpy.context.evaluated_depsgraph_get()).to_mesh(); p = np.zeros(len(ev.vertices) * 3, 'f4'); ev.vertices.foreach_get('co', p); p = p.reshape(-1, 3).astype(float) / 100; t = np.zeros(len(ev.polygons) * 3, 'i4'); ev.loops.foreach_get('vertex_index', t); t = t.reshape(-1, 3)
    rr = np.exp(p[:, 2]); P = np.stack([rr * np.cos(p[:, 0]), rr * np.sin(p[:, 0]), p[:, 1] * rr], -1); C = sample(col, P[:, 0], P[:, 1]); Nn = unit(sample(c['N'], P[:, 0], P[:, 1]).astype(float)); f = np.cross(P[t[:, 1]] - P[t[:, 0]], P[t[:, 2]] - P[t[:, 0]]); t = np.where(f[:, 2:] < 0, t[:, [0, 2, 1]], t)
    C[:, :3] = np.clip(C[:, :3], 0, 1) ** (1 / 2.2); m = R.Mesh(); m.add('range', P * 100, Nn, P[:, :2] / 60, C, t); m.save('SM_VistaRanges')
BUDGET = 420000

# ------------------------------------------------------------------------------------------- woods, far enough away to be simple
def fir(seed, H, tiers, points):
    g = np.random.default_rng(seed); m = R.Mesh(); dark, tip = np.array((.030, .047, .016)), np.array((.110, .135, .038)); up = np.array((0, 0, 1.))
    for k in range(tiers): # each tier is a ragged skirt with drooping points
        f = k / (tiers - 1); z = H * (.11 + .78 * f ** .94); rad = H * .165 * (1 - .87 * f) * g.uniform(.84, 1.14); rise = H * (1.15 / tiers) * (1 - .25 * f); n = 2 * max(4, round(points * (1 - .5 * f))); a = np.arange(n) * 2 * np.pi / n + g.random() * 6.28 + g.normal(0, .9 / n, n); r = rad * np.where(np.arange(n) % 2, g.uniform(.40, .62, n), g.uniform(.74, 1.22, n)); off = g.normal(0, H * .006, 2)
        p = np.stack([np.cos(a) * r + off[0], np.sin(a) * r + off[1], z - .26 * r + g.uniform(-.016, .016, n) * H], -1); p = np.concatenate([p, [(off[0] * .5, off[1] * .5, min(H, z + rise))]]); nn = unit(np.concatenate([np.stack([np.cos(a), np.sin(a), np.full(n, .55)], -1), [up]])); c = np.zeros((n + 1, 4)); c[:n, :3] = np.where((np.arange(n) % 2)[:, None], dark, tip) * (.60 + .5 * f); c[n, :3] = dark * (.7 + .9 * f); i = np.arange(n); m.add('canopy', p, nn, (0, 0), np.clip(c, 0, 1) ** (1 / 2.2), np.stack([i, (i + 1) % n, np.full(n, n)], -1))
    return m
def broad(seed, H, lumps, sub):
    import bmesh
    g = np.random.default_rng(seed); m = R.Mesh(); b = bmesh.new(); bmesh.ops.create_icosphere(b, subdivisions=sub, radius=1); b.verts.ensure_lookup_table(); v = np.array([x.co[:] for x in b.verts]); t = np.array([[x.index for x in f.verts] for f in b.faces]); b.free()
    for k in range(lumps):
        a = k * 2.4 + g.random(); out = .25 * (k / lumps) ** .5; s = g.uniform(.15, .22, 3) * (1.9 if lumps < 4 else 1.25) * (1 - .25 * k / lumps); c = np.array((math.cos(a) * out, math.sin(a) * out, .72 - .36 * (k / lumps) + g.uniform(-.05, .05))); p = v * g.uniform(.68, 1.26, (len(v), 1)) * s + c; lit = smooth(.30, .88, p[:, 2] + .10 * v[:, 2])[:, None] * g.uniform(.7, 1.1, (len(v), 1)); col = np.array((.040, .055, .016)) * (1 - lit) + np.array((.165, .165, .040)) * lit
        m.add('canopy', p * H, unit(v * .7 + unit(p - (0, 0, .45)) + (0, 0, .25)), (0, 0), np.concatenate([np.clip(col, 0, 1) ** (1 / 2.2), np.zeros((len(v), 1))], -1), t)
    return m
WOODS = 5200
def forest():
    fir(1, 1500, 5, 6).save('SM_VistaFirA'); fir(2, 1850, 6, 6).save('SM_VistaFirB'); broad(3, 1050, 3, 2).save('SM_VistaBroad'); fir(4, 1600, 13, 10).save('SM_VistaFirNear'); broad(5, 1100, 6, 2).save('SM_VistaBroadNear')
    c = carved(); Z = c['Z'].astype(float); _, dense, shade = paint(c); g = np.random.default_rng(31); step = 5.6; n = int(1050 / step); i, j = np.meshgrid(np.arange(-n, n), np.arange(-n, n)); x, y = ((i + g.random(i.shape)) * step).ravel(), ((j + g.random(i.shape)) * step).ravel(); r = np.hypot(x, y)
    ok = (r > 186) & (r < 1050) & (sample(dense, x, y) > .16 + .5 * g.random(len(x))) & (sample(c['slope'], x, y) < 1.15); x, y, r = x[ok], y[ok], r[ok]; z = sample(Z, x, y); ok = seen(np.stack([x, y, z + 9], -1), Z, .5); x, y, z, r = x[ok], y[ok], z[ok], r[ok]; say(f'{len(x)} trees can be seen')
    if len(x) > WOODS: w = (1 / (150 + r)) ** 1.1; pick = np.sort(g.choice(len(x), WOODS, False, w / w.sum())); x, y, z, r = x[pick], y[pick], z[pick], r[pick]
    low = smooth(70, 20, z); kind = np.where(g.random(len(x)) < .05 + .34 * low * (fbm(x / 90, y / 90, 3) > .5), 2, g.integers(0, 2, len(x))); near = r < 330; kind = np.where(near, np.where(kind == 2, 4, 3), kind); say(f'{near.sum()} of them near'); size = g.uniform(.62, 1.12, len(x)) * (1 + .22 * smooth(500, 900, r)) * lerp(1., .72, smooth(90, 210, z)) # the far ones stand for more than one
    np.stack([x * 100, y * 100, z * 100 - 60, 360 * g.random(len(x)), size, g.random(len(x)), sample(shade, x, y), kind], -1).astype('<f4').tofile(os.path.join(ART, 'forest.bin')); say(f'{len(x)} trees kept')

# ------------------------------------------------------------------------------------------- outcrops for the near slopes
def ledge(seed, half, depth, beds):
    """Jointed sandstone beds breaking out of a hillside. Faces +X, the downhill side; runs along Y. Flat-shaded, so broken faces stay crisp."""
    g = np.random.default_rng(seed); n = 150; a = np.sort((np.arange(n) + g.uniform(-.35, .35, n)) * 2 * np.pi / n); ca, sa = np.cos(a), np.sin(a); e = (np.abs(ca) ** 2.7 + np.abs(sa) ** 2.7) ** (-1 / 2.7); m = R.Mesh(); z = -230.; base = 1 + .30 * (vn(a * 1.7 + seed, a * 0 + seed) - .5) + .16 * (vn(a * 5 + seed, a * 0 + 4) - .5); rings, col = [], []
    for k in range(beds):
        tall = g.choice([26, 40, 66, 104]) * g.uniform(.85, 1.2) if k else 260; cuts = np.sort(g.random(g.integers(7, 19)) * 2 * np.pi); who = np.searchsorted(cuts, a) % len(cuts); step = g.uniform(-.17, .09, len(cuts))[who] * (1 if k else .5) + g.uniform(-.10, .05) - .05 * max(0, k - 1); low = np.where(g.random(len(cuts)) < .25, g.uniform(.3, .7, len(cuts)), 1)[who] if k == beds - 1 else 1; tone = np.clip(g.uniform(.3, .72) + .20 * (g.random(len(cuts))[who] - .5), 0, 1); rough = g.normal(0, .010, n)
        for f, in_, sh in ((0, .05, .40), (.07, .012, .85), (.50, 0, 1), (.93, .006, 1), (1, .022, 1)):
            q = e * (base + step + rough + g.normal(0, .005, n) - in_); rings.append(np.stack([ca * q * depth, sa * q * half, z + tall * f * low + 10 * np.sin(a * 2 + seed) + g.normal(0, 1.5, n)], -1)); col.append(np.stack([np.full(n, sh), np.full(n, .2 if f < .9 else .9), tone, 0 * a], -1))
        z += tall * .985
    for f in (.84, .58, .28, .02): rings.append(np.concatenate([rings[beds * 5 - 1][:, :2] * f, (rings[beds * 5 - 1][:, 2] * f + (z + 12) * (1 - f) + g.normal(0, 3, n) * (f > .1))[:, None]], -1)); col.append(np.tile((1, 1, .5, 0), (n, 1)))
    P, C = np.concatenate(rings), np.concatenate(col); k = len(rings); i = np.arange(k * n).reshape(k, n); q = np.stack([i[:-1], np.roll(i, -1, 1)[:-1], np.roll(i, -1, 1)[1:], i[1:]], -1).reshape(-1, 4); t = np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]]); t = t[P[t][:, :, 2].max(1) > -228]; fn = np.cross(P[t[:, 1]] - P[t[:, 0]], P[t[:, 2]] - P[t[:, 0]]); ok = np.linalg.norm(fn, axis=1) > 1e-3; t, fn = t[ok], unit(fn[ok])
    v = P[t].reshape(-1, 3); m.add('ledge', v, np.repeat(fn, 3, 0), v[:, [1, 2]] / 200, C[t].reshape(-1, 4), np.arange(len(v)).reshape(-1, 3)); return m
def rocks():
    for n, a in dict(LedgeA=(1, 560, 250, 6), LedgeB=(2, 400, 230, 7), LedgeC=(3, 760, 280, 5)).items(): ledge(*a).save('SM_Vista' + n)

# ------------------------------------------------------------------------------------------- water and mist
def fall():
    """Replaces SM_ReachFall in the same frame: origin on the pool, Y towards the span, so the hunter sees -Y."""
    m = R.Mesh(); top = 1700 + 95 + 672; g = np.random.default_rng(4)
    for k, (wid, push, dx, a0) in enumerate(((86, 0, 0, .72), (60, -26, 34, .62), (52, 20, -40, .58), (34, -44, 58, .5), (118, 34, 8, .30))): # a broken curtain: the last one is the veil of fine drops behind it
        s = np.linspace(0, 1, 40); x = np.linspace(-1, 1, 9); S, X = np.meshgrid(s, x, indexing='ij'); z = top * (1 - S ** 1.55 * .999); sway = 15 * S * np.sin(S * 6 + 2 * k) + 7 * np.sin(S * 15 + k); wd = wid * (.50 + .95 * S ** .8) * (1 + .10 * np.sin(S * 11 + 3 * k)); p = np.stack([dx * S + X * wd + sway, 78 - 120 * S ** .5 - push * S + 12 * np.sin(S * 8 + X * 2.5 + k), z], -1)
        al = a0 * (1 - np.abs(X) ** 2.6) * smooth(0, .035, S) * (1 - .30 * S); tear = np.clip(.12 + .80 * S ** 1.25 + .30 * np.abs(X) ** 2, 0, 1); i = np.arange(S.size).reshape(S.shape); q = np.stack([i[:-1, :-1], i[:-1, 1:], i[1:, 1:], i[1:, :-1]], -1).reshape(-1, 4)
        m.add('fall', p, (0, -1, .25), np.stack([X * wid / 240 + k * .37, S ** .72 * 3.4 + k * .21], -1).reshape(-1, 2), np.stack([al, tear, np.full_like(S, (k * .37) % 1), 0 * S], -1).reshape(-1, 4), np.concatenate([q[:, [0, 2, 1]], q[:, [0, 3, 2]]]))
    for k in range(11): # spray that hangs where it lands. B is each puff's own moment
        big = k > 6; s = g.uniform(230, 360) if big else g.uniform(120, 200); c = np.array((g.uniform(-170, 170), g.uniform(-230, 10), s * (.55 if big else .42) + g.uniform(0, 60))); v = np.array([(-1, 0, -1), (1, 0, -1), (1, 0, 1), (-1, 0, 1)]) * s * (1, 1, .68); v[:, 1] += g.uniform(-20, 20, 4); m.add('spray', v + c, (0, -1, .3), [(0, 1), (1, 1), (1, 0), (0, 0)], (.15 if big else .30, .5, g.random(), 1), [(0, 1, 2), (0, 2, 3)])
    m.save('SM_VistaFall')
def mist():
    """Thin banks lying between one ridge and the next. R is how much there is."""
    c = carved(); Z = c['Z'].astype(float); m = R.Mesh()
    for b0, b1, d, tall, k in ((-17, 11, 300, 16, .30), (-9, 24, 395, 22, .34), (-24, 6, 560, 34, .42), (-3, 36, 660, 40, .42), (-12, 20, 1080, 74, .50), (-26, 30, 1330, 96, .46), (158, 206, 560, 30, .34), (150, 212, 1000, 74, .46)):
        u = np.linspace(0, 1, 33); v = np.linspace(0, 1, 7); U, V = np.meshgrid(u, v, indexing='ij'); th = np.radians(lerp(b0, b1, U)); x, y = EYE[0] + d * np.cos(th), d * np.sin(th); low = np.minimum(blur1(sample(Z, x[:, 0], y[:, 0]), 5), 40)[:, None]; z = low - 5 + V * tall * (1 + .25 * np.sin(U * 9 + b0)); a = k * smooth(0, .22, U) * smooth(1, .78, U) * (1 - V) ** 1.1 * smooth(0, .06, V + .03); i = np.arange(U.size).reshape(U.shape); q = np.stack([i[:-1, :-1], i[1:, :-1], i[1:, 1:], i[:-1, 1:]], -1).reshape(-1, 4)
        m.add('mist', np.stack([x, y, z], -1) * 100, np.stack([-np.cos(th), -np.sin(th), 0 * U], -1).reshape(-1, 3), np.stack([U * (b1 - b0) * d / 9000, V * tall / 90], -1).reshape(-1, 2), np.stack([a, V, 0 * U, 0 * U], -1).reshape(-1, 4), np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]]))
    m.save('SM_VistaMist')
def blur1(a, n):
    for _ in range(n): a = (np.concatenate([a[:1], a[:-1]]) + a + np.concatenate([a[1:], a[-1:]])) / 3
    return a

# ------------------------------------------------------------------------------------------- what stands on the near slopes and the aqueduct
KINDS = ('LedgeA', 'LedgeB', 'LedgeC', 'BoulderA', 'BoulderB', 'Block', 'Bush', 'Fern', 'GrassA', 'GrassSeed', 'PineA', 'PineB', 'IvyWall', 'IvyHang')
REACH = 5000. # cm. Nothing stands on the ground nearer than this; a Seeker can walk to 4850
def dress():
    """Works out every row of the table in ReachVista.cpp and writes it there."""
    import json
    g = np.random.default_rng(61); near = np.fromfile(os.path.join(WORK, 'near.bin'), '<f4').reshape(761, 761, 2).astype(float); kinds = json.load(open(os.path.join(WORK, 'layout.json')))['kinds']; P = np.fromfile(os.path.join(WORK, 'places.bin'), '<f4').reshape(-1, 10).astype(float); rows = []
    trees = P[(P[:, 0] >= kinds.index('OakA')) & (P[:, 0] <= kinds.index('PineB')), 1:3]; crags = P[P[:, 0] == kinds.index('Crag'), 1:3]; Zc = carved()['Z'].astype(float)
    def look(x, y): # height and creek distance, as the ground mesh has them
        u, v = np.clip((np.asarray(x) + 19000) / 50, 0, 759.9), np.clip((np.asarray(y) + 19000) / 50, 0, 759.9); i, j = u.astype(int), v.astype(int); a, b = (u - i)[..., None], (v - j)[..., None]; return (near[j, i] * (1 - a) + near[j, i + 1] * a) * (1 - b) + (near[j + 1, i] * (1 - a) + near[j + 1, i + 1] * a) * b
    def height(x, y): return float(look(x, y)[0])
    def fall_line(x, y): gx, gy = (height(x + 150, y) - height(x - 150, y)) / 300, (height(x, y + 150) - height(x, y - 150)) / 300; return math.degrees(math.atan2(-gy, -gx)), math.hypot(gx, gy)
    def clear(x, y, gap, span=520):
        qx, qy = x - 5200, y; along, back = qx * .5 - qy * .8660254, qx * .8660254 + qy * .5
        return math.hypot(x, y) > REACH + gap and look(x, y)[1] > 560 + gap and not (abs(back) < span + gap and -6900 < along < 7900) and np.hypot(trees[:, 0] - x, trees[:, 1] - y).min() > min(gap, 330)
    def put(kind, x, y, z, yaw=None, wide=1., tall=None, pitch=0., roll=0.): rows.append((KINDS.index(kind), x, y, z, (g.random() * 360 if yaw is None else yaw) % 360, pitch, roll, wide * 100, (wide if tall is None else tall) * 100))
    def inview(x, y, z): return seen(np.array([(x, y, z)]) / 100, Zc, .8)[0]
    def hill(x, y): return -50 < math.degrees(math.atan2(y, x)) < -22 and math.hypot(x, y) < 9500 # the bare one left of the ring, in every opening shot
    # beds of sandstone breaking out along the contours, in broken runs, with what has fallen from them lying below
    taken = []; seats = []
    for level in (380, 620, 900, 1230, 1600, 2000, 2450, 3000, 3600):
        for b in np.arange(0, 360, .7):
            a = math.radians(b); r = np.arange(5600, 15500, 40.); h = look(r * math.cos(a), r * math.sin(a))[:, 0] + 190 * (vn(np.array(a * 9), np.array(level * .01)) - .5); c = np.flatnonzero((h[:-1] < level) & (h[1:] >= level))
            if not len(c): continue
            x, y = r[c[0]] * math.cos(a), r[c[0]] * math.sin(a)
            if float(vn(np.array(x / 1500 + 3.7), np.array(y / 1500 + level * .013))) < (.26 if hill(x, y) else .43) or not clear(x, y, 300, 420): continue
            if any(math.hypot(x - q[0], y - q[1]) < q[2] for q in taken) or np.hypot(crags[:, 0] - x, crags[:, 1] - y).min() < 700: continue
            yaw, steep = fall_line(x, y)
            if steep < .16 or not inview(x, y, height(x, y) + 220): continue
            k = int(g.integers(0, 3)); s = (.34 + (.46 if hill(x, y) else .74) * g.random() ** 1.4) * (.85 + .25 * min(1, r[c[0]] / 12000)); seats.append((x, y, yaw, k, s)); taken.append((x, y, (900, 680, 1120)[k] * s * g.uniform(.95, 1.5)))
    for x, y, yaw, k, s in seats:
        put(('LedgeA', 'LedgeB', 'LedgeC')[k], x, y, height(x, y) - (140, 190, 110)[k] * s, yaw + g.uniform(-11, 11), s, s * g.uniform(.8, 1.15), g.uniform(-4, 3), g.uniform(-4, 4)); f = math.radians(yaw); dx, dy = math.cos(f), math.sin(f)
        for _ in range(g.integers(1, 5)): # talus
            d, e = (260 + 560 * g.random() ** 1.6) * s, g.normal(0, 260) * s; u, v = x + dx * d - dy * e, y + dy * d + dx * e; t = g.uniform(.16, .42) if g.random() < .75 else g.uniform(.45, .8)
            if clear(u, v, 90): put(('BoulderA', 'BoulderB')[g.integers(0, 2)], u, v, height(u, v) - 24 * t, None, t, t * g.uniform(.7, 1), g.uniform(-18, 18), g.uniform(-14, 14))
        for _ in range(g.integers(0, 3)): # brush roots along the foot and the back edge
            d, e = (g.uniform(-420, -240) if g.random() < .5 else g.uniform(270, 420)) * s, g.uniform(-420, 420) * s; u, v = x + dx * d - dy * e, y + dy * d + dx * e
            if clear(u, v, 70): put('Bush', u, v, height(u, v) - 12, None, g.uniform(.45, 1.05), g.uniform(.45, .95))
    say(f'{len(seats)} ledges')
    n0 = len(rows); tries = 0
    while len(rows) < n0 + 1000 and tries < 40000: # the open slopes: tussocks in drifts, a few young pines
        tries += 1; a, r = math.radians(g.uniform(-72, -14)) if g.random() < .30 else math.radians(g.uniform(-50, -22)) if g.random() < .55 else g.random() * 2 * math.pi, 5150 + 6900 * g.random() ** 1.25; x, y = r * math.cos(a), r * math.sin(a); z = height(x, y)
        if z < 130 or float(vn(np.array(x / 780), np.array(y / 780 + 31))) < (.30 if hill(x, y) else .47) + .12 * g.random() or not clear(x, y, 60, 300) or not inview(x, y, z + 60): continue
        q = g.random()
        if q < .035 and clear(x, y, 330, 800): t = g.uniform(.22, .48); put(('PineA', 'PineB')[g.integers(0, 2)], x, y, z - 10, None, t, t * g.uniform(.9, 1.15))
        elif q < .22: t = g.uniform(.35, .8); put('Bush', x, y, z - 10, None, t, t * g.uniform(.7, 1))
        elif q < .34: t = g.uniform(1.1, 1.8); put('Fern', x, y, z - 4, None, t, t * .8)
        else: t = g.uniform(1.5, 2.5); put('GrassSeed' if q < .74 else 'GrassA', x, y, z - 4, None, t, g.uniform(.9, 1.5))
    say(f'{len(rows) - n0} plants on the open slopes'); n0 = len(rows)
    # the aqueduct. All of it is above 17 m, out of the way of the steps and the ledge Seekers can reach
    def span(s, back): return 5200 + .5 * s + .8660254 * back, -.8660254 * s + .5 * back
    def tier(s, back, z, kind, wide, tall=None, yaw=None, pitch=0., roll=0.): x, y = span(s, back); put(kind, x, y, z, yaw, wide, tall, pitch, roll)
    g = np.random.default_rng(67); whole = [(-6660, -1950), (3250, 7600)] # where the upper arches still stand
    for lo, hi in whole:
        for s in np.arange(lo, hi, 95.): # growth on the string course, thick in places and absent in others
            if height(*span(s, -240)) > 1550: continue
            d = float(vn(np.array(s / 620 + 9.3), np.array(4.)))
            if d > .52 and g.random() < .78: k = g.random(); tier(s + g.uniform(-40, 40), -178 + g.uniform(-12, 10), 1696, 'Fern' if k < .38 else 'GrassA' if k < .72 else 'Bush', g.uniform(.55, .95) if k < .72 else g.uniform(.26, .44))
            d = float(vn(np.array(s / 540 + 2.1), np.array(8.))) # and along the broken coping
            if d > .56 and g.random() < .62: k = g.random(); tier(s, g.uniform(-122, -84), 2494, 'GrassSeed' if k < .45 else 'Bush', g.uniform(.6, 1.0) if k < .45 else g.uniform(.34, .62))
            if d < .33 and g.random() < .55: tier(s, g.uniform(-128, -92), 2496 + 20 * g.random(), 'Block', g.uniform(.44, .66), g.uniform(.35, .6), 300 + g.uniform(-34, 34), g.uniform(-9, 9), g.uniform(-8, 8)) # coping stones shaken out of line
    for s, z, back, w, t in ((-5720, 1712, -232, 1.25, 1.75), (-4860, 1712, -232, 1.5, 1.2), (-3980, 1712, -230, 1.1, 2.1), (-3560, 1712, -232, 1.35, 1.25), (-2420, 1712, -232, 1.2, 1.6), (-1830, 1712, -232, .9, 1.15), (-5260, 2500, -168, 1.3, 1.5), (-3240, 2500, -168, 1.5, 1.15), (-2560, 2500, -168, .9, 1.7), (3420, 1712, -232, 1.3, 1.5), (4600, 2500, -168, 1.2, 1.6), (5300, 1712, -232, 1.1, 1.3)): tier(s, back, z, 'IvyHang', w, t, 300)
    for s, z, back, w, t in ((-5563, 1700, -168, .55, .95), (-4463, 1700, -168, .62, 1.12), (-3363, 1700, -168, .5, .72), (-2263, 1700, -168, .6, .9), (-5563, 1040, -226, .7, .85), (-3363, 1000, -226, .6, .8), (3530, 1700, -168, .6, 1.0), (4887, 1700, -168, .55, .8)): tier(s, back, z, 'IvyWall', w, t, 300)
    for s, z, back, k, w in ((-4690, 2490, 20, 'PineB', .20), (-2960, 2490, -30, 'PineA', .15), (4010, 2490, 0, 'PineA', .18)): tier(s, back, z, k, w)
    say(f'{len(rows) - n0} pieces on the aqueduct')
    path = os.path.join(ROOT, 'Calyx', 'Source', 'Calyx', 'ReachVista.cpp'); s = open(path, encoding='utf-8').read(); a, b = s.index('// >>> baked'), s.index('// <<< baked'); rows.sort(key=lambda r: r[0]); text = ['{%s}' % ','.join(str(int(round(v))) for v in r) for r in rows]
    assert len(rows) < 2200 and all(abs(v) < 32767 for r in rows for v in r), 'the table stores 16-bit numbers'
    s = s[:a] + '// >>> baked by scripts/vista_build.py -- dress. Edit the script, not the numbers\n' + ''.join('\t' + ', '.join(text[i:i + 6]) + ',\n' for i in range(0, len(text), 6)) + '\t' + s[b:]; open(path, 'w', encoding='utf-8', newline='\n').write(s); say(f'{len(rows)} rows in ReachVista.cpp')

# ------------------------------------------------------------------------------------------- textures
def tex():
    """T_VistaCliff: R sandstone beds and joints, G tree crowns, B loose stone. T_VistaRelief: their slopes, RG cliff and BA crowns. T_VistaFall: R falling water, G its broken edge, B spray."""
    n = 1024; g = np.random.default_rng(3); v, u = np.mgrid[0:n, 0:n] / n; nz = lambda s, a=1.: R.fft_noise(g, n, s, a); wob = .012 * nz(60) + .004 * nz(14)
    tops = np.sort(np.concatenate([[0], np.cumsum(g.uniform(.5, 1.6, 15))])); tops = tops / (tops[-1] + 1.0); y = (v + wob) % 1; i = np.searchsorted(tops, y.ravel(), 'right').reshape(n, n) - 1; lo, hi = tops[i], np.append(tops, 1.)[i + 1]; t = (y - lo) / (hi - lo); out = g.uniform(0, 1, 16)[i]
    count = g.integers(2, 7, 16)[i]; cellu = (u + g.random(16)[i] + .018 * nz(26) + .006 * nz(8)) * count; b = np.floor(cellu).astype(int) % count; fu = cellu % 1; block = g.random((16, 9))[i, b]; joint = np.minimum(fu, 1 - fu) / count; edge = smooth(0, .010, joint); lip = smooth(0, .12, t) * smooth(1, .90, t)
    h = .42 * out + .26 * block * (block > .35) + .20 * lip + .10 * edge + .13 * R.fractal(g, n, 30) * .5 + .05 * nz(3) + .07 * nz(46, .12); h = (h - h.min()) / (h.max() - h.min()); d = R.fft_noise(np.random.default_rng(1), n, 2) * .03
    tone = np.clip(.16 + .78 * h * (.55 + .45 * lip) * (.76 + .24 * edge) + d, 0, 1)
    d1, d2, who = R.cells(np.random.default_rng(6), n, 420); size = np.random.default_rng(7).uniform(.6, 1.1, 420)[who]; r0 = n / math.sqrt(420) * .72; crown = np.sqrt(np.clip(1 - (d1 / (r0 * size)) ** 2, 0, 1)) * (.55 + .45 * size) + .05 * nz(3) + .04 * nz(7); crown = np.clip(crown, 0, 1)
    d1, d2, who = R.cells(np.random.default_rng(8), n, 900); rub = np.clip(smooth(0, 9, d2 - d1) * (.4 + .6 * np.random.default_rng(9).random(900)[who]) + .04 * nz(2), 0, 1)
    def slope(h, k): return np.clip(.5 + k * (np.roll(h, 1, 1) - np.roll(h, -1, 1)), 0, 1), np.clip(.5 + k * (np.roll(h, -1, 0) - np.roll(h, 1, 0)), 0, 1)
    a, b_ = slope(R_blur(h, 1), 2.4), slope(R_blur(crown, 1), 2.4)
    png('T_VistaCliff', np.stack([tone, .12 + .85 * crown, rub], -1)[::-1]); png('T_VistaRelief', np.stack([a[0], 1 - a[1], b_[0]], -1)[::-1], 1 - b_[1][::-1])
    thread = .5 + .22 * (nz(70, .045) + .7 * nz(34, .07) + .45 * nz(16, .12)); clots = .5 + .28 * (nz(13, .5) + .6 * nz(5, .6)); x, y = np.mgrid[0:n, 0:n] / n * 2 - 1; puff = smooth(1, .05, np.hypot(x, y)) ** 1.5 * np.clip(.62 + .30 * R.fractal(np.random.default_rng(5), n, 90, 5), 0, 1.3)
    png('T_VistaFall', np.clip(np.stack([thread * .58 + clots * .42, clots, puff], -1), 0, 1)); say('textures')
def R_blur(F, n): return blur(F, n)
def png(name, rgb, alpha=None):
    import bpy
    h, w = rgb.shape[:2]; a = np.ones((h, w, 4), 'f4'); a[..., :3] = rgb
    if alpha is not None: a[..., 3] = alpha
    im = bpy.data.images.new(name, w, h, alpha=True); im.colorspace_settings.name = 'Non-Color'; im.alpha_mode = 'CHANNEL_PACKED'; im.pixels.foreach_set(a[::-1].ravel()); im.filepath_raw = os.path.join(R.TEX, name + '.png'); im.file_format = 'PNG'; im.save()

if __name__ == '__main__':
    args = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    for a in args or ('carve', 'ranges', 'forest', 'rocks', 'tex', 'fall', 'mist', 'dress'): globals()[a]()
    say('BUILD COMPLETE ' + ' '.join(args))
