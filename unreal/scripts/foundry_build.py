"""Builds the Redrock bellows yard. Everything is made here from numbers; no outside inputs.

blender --background --factory-startup --python-exit-code 1 --python scripts/foundry_build.py -- [tex land cliffs far hall bellows pipes gate ruins rocks plants]

Groups are independent and can run side by side. Afterwards run foundry_place.py, which scatters the loose pieces and bakes ../Calyx/Source/Calyx/FoundryYard.cpp.
Output: assets/foundry/mesh/*.reach and assets/foundry/tex/*.png. See design/foundry.md.
"""
import math, os, sys, time
import numpy as np
sys.dont_write_bytecode = True; sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from foundry_kit import *
import foundry_kit as K
T0 = time.time(); N = 1024
def say(s): print(f'FOUNDRY {s}  {time.time()-T0:.1f}s', flush=True)
def half(c): return c * (.5 / c.reshape(-1, 3).mean(0)) # detail textures average to one half, so the vertex colour stays the true albedo

# ------------------------------------------------------------------------------------------- textures
def tex():
    F, fr, png, nm, cells = R.fft_noise, R.fractal, R.png, R.normal_map, K.cells; Y, X = np.mgrid[0:N, 0:N]
    g = np.random.default_rng(1) # sandstone: 4 m. Cross-bedded laminae, wind pits, hairline joints
    warp = fr(g, N, 90) * 16; lam = F(g, N, 2.2, 40); lam = np.take_along_axis(lam, ((Y + warp.astype(int)) % N), 0); bed = np.take_along_axis(F(g, N, 9, 26), ((Y + (warp * 1.4).astype(int)) % N), 0); big, mid, fine = fr(g, N, 80), fr(g, N, 20), fr(g, N, 2.5, 3)
    d1, d2, who = cells(g, N, 900); pit = smooth(9, 2, d1 * (.6 + 1.4 * g.random(900)[who]) + 1.5 * fine) * (g.random(900)[who] > .66) * smooth(-.2, .9, big); e1, e2, _ = cells(g, N, 34); crack = smooth(2.6, .5, (e2 - e1) + 1.8 * mid + 1.2) * smooth(-.3, .7, fr(g, N, 60))
    h = .8 * bed + .5 * lam + .55 * mid + .28 * fine - 2.3 * pit - 1.6 * crack; c = np.full((N, N, 3), .5) * (1 + .085 * bed + .075 * lam + .10 * mid + .06 * fine + .05 * big)[..., None]; c = mix(c, (.23, .18, .17), np.clip(pit * .6 + crack * .55, 0, 1)); c = mix(c, (.66, .60, .52), smooth(1.0, 2.2, bed + .5 * lam) * .5)
    png('T_FoundryRock_D', half(c), np.clip(.5 + .16 * h, 0, 1)); png('T_FoundryRock_N', nm(h, .55))
    g = np.random.default_rng(11) # dressed stone: 4 m. The same rock cut and weathered: grains, pecked tool marks, spalls and only a ghost of its beds
    big, mid, fine, grit = fr(g, N, 120), fr(g, N, 28), fr(g, N, 5, 4), fr(g, N, 1.6, 2); bed = np.take_along_axis(F(g, N, 11, 60), ((Y + (fr(g, N, 120) * 20).astype(int)) % N), 0); d1, d2, who = cells(g, N, 3600); peck = smooth(6.5, 1.5, d1 + 1.2 * fine) * (g.random(3600)[who] > .45) * smooth(-.8, .6, mid); e1, e2, w2 = cells(g, N, 150); spall = (g.random(150)[w2] > .80) * smooth(0, 7, e2 - e1 + 4 * mid); d1, _, who = cells(g, N, 420); pit = smooth(8, 2, d1 + 2 * fine) * (g.random(420)[who] > .7)
    h = .20 * bed + .55 * mid + .40 * fine + .22 * grit - .75 * peck - 1.3 * spall - 1.7 * pit; c = np.full((N, N, 3), .5) * (1 + .09 * big + .09 * mid + .07 * fine + .05 * grit + .035 * bed)[..., None]; c = mix(c, (.40, .36, .34), peck * .30); c = mix(c, (.60, .54, .49), spall * .45); c = mix(c, (.25, .20, .19), pit * .6)
    png('T_FoundryBlock_D', half(c), np.clip(.5 + .16 * h, 0, 1)); png('T_FoundryBlock_N', nm(h, .55))
    g = np.random.default_rng(2) # trodden ground: 3 m. Dust over grit, scattered chips, a faint crust
    big, mid, fine = fr(g, N, 110), fr(g, N, 22), fr(g, N, 2.2, 3); d1, d2, who = cells(g, N, 2200); r = 2.5 + 9 * g.random(2200) ** 3.2; on = g.random(2200) > .45; dome = np.sqrt(np.clip(1 - (d1 / r[who]) ** 2, 0, 1)) * on[who]; rip = F(g, N, 9, 1.8); e1, e2, _ = cells(g, N, 260); crust = smooth(2.2, .4, e2 - e1 + .8 * mid + .6) * smooth(.3, 1.3, fr(g, N, 70))
    h = .55 * mid + .3 * fine + .25 * rip + 2.2 * dome - 1.1 * crust; tone = g.random(2200)[who]; c = np.full((N, N, 3), .5) * (1 + .10 * big + .09 * mid + .07 * fine + .05 * rip)[..., None]; c = mix(c, np.stack([.40 + .28 * tone, .36 + .28 * tone, .34 + .28 * tone], -1), smooth(.2, .5, dome) * .85); c = mix(c, (.30, .27, .26), np.clip(crust * .5 + smooth(.9, 2.2, -mid) * .2, 0, 1))
    png('T_FoundryEarth_D', half(c), np.clip(.5 + .14 * h, 0, 1)); png('T_FoundryEarth_N', nm(h, .5))
    g = np.random.default_rng(3) # beaten copper: 2 m. Overlapping hammer marks; alpha is where verdigris takes hold first
    d1, d2, who = cells(g, N, 1500); dent = (d1 / 15) ** 2; mid, fine = fr(g, N, 30), fr(g, N, 3, 4); scr = np.abs(np.transpose(F(g, N, 1.1, 60))) * smooth(.3, 1.2, fr(g, N, 40)); h = .9 * np.minimum(dent, 1.6) + .22 * fine + .3 * mid; hold = np.clip(.5 + .20 * fr(g, N, 44, 6, .7) + .10 * (1 - np.minimum(dent, 1)) + .05 * fine, 0, 1)
    c = np.full((N, N, 3), .5) * (1 + .08 * mid + .06 * fine + .05 * (g.random(1500)[who] - .5) * 2 + .07 * scr)[..., None]; png('T_FoundryCopper_D', half(c), hold); png('T_FoundryCopper_N', nm(h, .8))
    g = np.random.default_rng(4) # sawn timber, 1.5 m across and 3 m along. Silvered grain, checks, a few knots
    wob = np.transpose(F(g, N, 26, 5)) * 9
    for _ in range(9): a, b = g.random(2) * N; dx, dy = (X - a + N / 2) % N - N / 2, (Y - b + N / 2) % N - N / 2; q = np.hypot(dx * 1.0, dy * .42); wob = wob + 26 * np.sign(dx) * np.exp(-(q / 30) ** 2)
    grain = np.sin((X + wob) * 2 * np.pi * 46 / N + 2 * np.transpose(F(g, N, 40, 3))); fib = np.transpose(F(g, N, 1.3, 46)); chk = np.transpose(F(g, N, 1.6, 70)); chk = smooth(2.0, 2.9, chk + .5 * np.transpose(F(g, N, 20, 6))); mid = fr(g, N, 60); h = .5 * grain + .8 * fib - 3.2 * chk
    c = np.full((N, N, 3), .5) * (1 + .11 * grain + .13 * fib + .09 * mid)[..., None]; c = mix(c, (.60, .58, .56), smooth(0, 1.6, mid) * .4); c = mix(c, (.16, .13, .11), chk * .8); png('T_FoundryTimber_D', half(c), np.clip(.5 + .15 * h, 0, 1)); png('T_FoundryTimber_N', nm(h, .55))
    g = np.random.default_rng(5) # hide: 2 m. Pebbled grain, long creases, rubbed and cracked
    d1, d2, _ = cells(g, N, 5200); peb = np.minimum(d2 - d1, 5) / 5; e1, e2, _ = cells(g, N, 90); cr = smooth(5, .5, e2 - e1 + 2.2 * fr(g, N, 16)); long = F(g, N, 3, 22); mid, big, fine = fr(g, N, 26), fr(g, N, 100), fr(g, N, 2.5, 3); h = .5 * peb + .9 * long + .5 * mid - 1.5 * cr; rub = smooth(.5, 1.7, mid * .6 + long * .6)
    c = np.full((N, N, 3), .5) * (1 + .12 * big + .10 * mid + .07 * fine + .05 * peb)[..., None]; c = mix(c, (.74, .66, .56), rub * .45); c = mix(c, (.24, .19, .17), cr * .55); png('T_FoundryHide_D', half(c), np.clip(.5 + .15 * h, 0, 1)); png('T_FoundryHide_N', nm(h, .6)); court()

def court():
    """One picture of the whole court, 64 m across: what has been dragged, spilled, paved and swept. Colour is albedo, alpha fades it out at the edge."""
    S = 64.; fr = R.fractal; g = np.random.default_rng(6); px = (np.arange(N) + .5) / N * S - S / 2; X, Y = np.meshgrid(px, px); rr = np.hypot(X, Y); big, mid, fine = fr(g, N, 90), fr(g, N, 24), fr(g, N, 5, 4); streak = R.fft_noise(g, N, 11, 2.4)
    c = mix(np.broadcast_to(np.array((.680, .505, .375)), (N, N, 3)), (.580, .400, .295), smooth(-.9, 1.1, big + .4 * mid)); c = mix(c, (.775, .630, .475), smooth(.5, 1.9, mid * .7 + streak * .5 - .5 * big) * .75); c = mix(c, (.505, .345, .265), smooth(21, 8, rr) * (.30 + .18 * mid)); h = .25 * mid + .12 * fine
    wear = np.zeros((N, N)); ridge = np.zeros((N, N))
    for pts, w, k in TRACKS: # a pair of wheel ruts each, deep in the middle and thrown up at the sides
        P = spline(pts); T = unit(np.gradient(P, axis=0)); M = np.stack([-T[:, 1], T[:, 0]], 1)
        for sd in (-1, 1):
            L = P + M * sd * w / 2; d = np.full((N, N), 99.)
            for a in range(0, len(L) - 1): # distance to the line, near it only
                i0, i1 = ((np.minimum(L[a], L[a + 1]) - 1.2 + S / 2) / S * N).astype(int), ((np.maximum(L[a], L[a + 1]) + 1.2 + S / 2) / S * N).astype(int) + 1; i0, i1 = np.clip(i0, 0, N), np.clip(i1, 0, N)
                if (i1 <= i0).any(): continue
                b = np.s_[i0[1]:i1[1], i0[0]:i1[0]]; v = L[a + 1] - L[a]; t = np.clip(((X[b] - L[a, 0]) * v[0] + (Y[b] - L[a, 1]) * v[1]) / (v @ v), 0, 1); d[b] = np.minimum(d[b], np.hypot(X[b] - L[a, 0] - t * v[0], Y[b] - L[a, 1] - t * v[1]))
            d = d + .05 * fine + .05 * mid; fade = k * smooth(-1.7, .2, big + .7 * mid + .5); wear = np.maximum(wear, smooth(.24, .07, d) * fade); ridge = np.maximum(ridge, np.exp(-((d - .33) / .09) ** 2) * fade)
    c = mix(c, (.405, .270, .210), wear * .72); c = mix(c, (.785, .635, .490), ridge * .42); h = h - 1.5 * wear + .9 * ridge
    stage = np.array([np.interp(np.degrees(np.arctan2(Y, X)), *zip(*[(-60, 30), (-46, 27), (0, 24), (46, 27), (60, 30)]))])[0]; ash = smooth(stage - 3, stage + 6, rr + 1.3 * mid) * smooth(66, 30, np.abs(np.degrees(np.arctan2(Y, X)))); c = mix(c, (.275, .215, .195), ash * .62) # soot and clinker raked out of the furnace
    for _ in range(26): a, q = g.random() * 6.283, 27 * math.sqrt(g.random()); w = g.uniform(.5, 2.1); d = np.hypot(X - q * math.cos(a), (Y - q * math.sin(a)) * g.uniform(.7, 1.4)) + .5 * mid + .2 * fine; c = mix(c, [(.33, .24, .21), (.78, .64, .49), (.48, .30, .225), (.44, .40, .33)][_ % 4], smooth(w, w * .2, d) * .42) # old spills
    c *= (1 + .035 * fine + .03 * streak)[..., None]; R.png('T_FoundryCourt_D', c, smooth(31.5, 28.5, rr + .5 * mid)); R.png('T_FoundryCourt_N', R.normal_map(h, .9))
def spline(pts, n=40):
    P = np.array(pts, float); P = np.concatenate([[2 * P[0] - P[1]], P, [2 * P[-1] - P[-2]]]); t = np.linspace(0, 1, n, endpoint=False)[:, None]; out = [.5 * (2 * b + (c - a) * t + (2 * a - 5 * b + 4 * c - d) * t ** 2 + (3 * b - a - 3 * c + d) * t ** 3) for a, b, c, d in zip(P[:-3], P[1:-2], P[2:-1], P[3:])]; return np.concatenate(out + [P[-2:-1]])
# wheel tracks: points, gauge, how deep. The first one draws the eye from the gate to the furnace
TRACKS = [([(-33, .2), (-22, .3), (-10, -.9), (2, -.5), (14, .4), (31, 0)], 1.7, 1.), ([(-24, .2), (-13, 2.8), (0, 8.5), (11, 15), (21, 19.5)], 1.6, .8), ([(-25, 0), (-14, -3.5), (-1, -11), (9, -18.5), (16, -25)], 1.6, .75), ([(-12, -27), (-7, -16), (3, -6), (15, 0), (30, 1)], 1.5, .45)]

# ------------------------------------------------------------------------------------------- land and rock
def ground():
    th = np.linspace(0, 2 * np.pi, 513)[:-1]; r = np.concatenate([np.linspace(0, 28, 41)[1:], np.arange(28.5, 48, .45), np.geomspace(48.6, 196, 74)]); RR, TH = np.meshgrid(r, th, indexing='ij'); X, Y = RR * np.cos(TH), RR * np.sin(TH); Z = land(X, Y); P = np.concatenate([[[0, 0, 0]], np.stack([X, Y, Z], -1).reshape(-1, 3)]); m, k = len(r), 512
    a, b = np.meshgrid(np.arange(m - 1), np.arange(k), indexing='ij'); v = lambda a, b: (1 + a * k + b % k).ravel(); T = np.concatenate([np.stack([v(a, b), v(a + 1, b), v(a + 1, b + 1)], -1), np.stack([v(a, b), v(a + 1, b + 1), v(a, b + 1)], -1), np.stack([np.zeros(k, int), 1 + np.arange(k), 1 + (np.arange(k) + 1) % k], -1)]); n = normals(P, T); n *= np.sign(n[:, 2:]); x, y, z = P.T
    q = fbm3(at(x, y, 0 * x, (.09, .09, 0)), 4); f = vn3(at(x, y, 0 * x, (.6, .6, 0))); rr = np.hypot(x, y); c = mix(np.broadcast_to(np.array((.670, .490, .360)), (len(P), 3)), (.560, .380, .280), smooth(.35, .65, q)); c = mix(c, (.770, .625, .465), smooth(.5, .8, f * .5 + q * .6) * .8); c = mix(c, (.680, .565, .360), smooth(40, 90, rr) * smooth(.42, .6, q) * .55)
    steep = smooth(.90, .72, n[:, 2]); c = mix(c, MAROON * 1.25, steep * .6); m_ = Kit(); m_.put('ground', P, n, P[:, :2] / 3, c, T, np.clip(steep, 0, 1)); m_.write('SM_FoundryGround')
def shade_field(P, n, far):
    """How open each point is, read straight from the field the rock was carved from."""
    o = 1.
    for d, w in ((.7, .30), (1.9, .38), (4.5, .32)): q = P + n * d + UP * d * .25; o = o - w * np.clip(1.0 + K.rock(*q.T, far) / (d * .8), 0, 1) ** 1.3
    return np.clip(o, 0, 1)
def cliffs():
    lo, hi = (-104, -84, -1.2), (76, 84, 46); parts = carve(lambda x, y, z: K.rock(x, y, z), lo, hi, .46); say(f'carved {len(parts)} blocks')
    high = carve(lambda x, y, z: K.rock(x, y, z), (-106, -60, 44.2), (-10, 86, 136), .95); say('carved the high wall'); split(parts, 'SM_FoundryCliff', False, 8); split(high, 'SM_FoundryHigh', False, 1)
def split(parts, name, far, count):
    """By bearing, so each piece has tight bounds of its own."""
    P, T = weld(parts); g = land(*P[:, :2].T) if not far else land(*P[:, :2].T); under = (P[:, 2] < g - .9)[T].all(1); T = T[~under]; n = normals(P, T); c = np.zeros((len(P), 3)); used = np.unique(T); c[used] = paint_rock(P[used], n[used], shade_field(P[used], n[used], far), far); mid = P[T].mean(1); b = ((np.degrees(np.arctan2(mid[:, 1], mid[:, 0])) + 180 + 180 / count) % 360 / (360 / count)).astype(int) % count
    for i in range(count):
        t = T[b == i]
        if len(t) < 50: continue
        u, t = np.unique(t, return_inverse=True); m = Kit(); m.put('rock', P[u], n[u], P[u][:, :2] / 4, c[u], t.reshape(-1, 3)); m.write(f'{name}{i}')
def far():
    parts = carve(lambda x, y, z: K.rock(x, y, z, True), (-190, -190, -2), (190, 190, 74), 1.45); say('carved the far rim'); split(parts, 'SM_FoundryFar', True, 6)

# ------------------------------------------------------------------------------------------- the furnace hall
def brick(P, n, tone, soot=None):
    """Dressed redrock. Every stone keeps its own bed; rain has washed rust and verdigris down the face."""
    x, y, z = P.T; k = len(P) // 24; who = np.repeat(np.random.default_rng(int(abs(P[0].sum() * 1000)) % 99991).random(k), 24) if len(P) % 24 == 0 else tone; c = mix(mix(np.broadcast_to(TERRA, P.shape), SALMON, smooth(.35, .75, tone)), MAROON * 1.12, smooth(.34, .08, tone) * .75); c = mix(c, CREAM * .96, (who > .93) * .7); c *= (.92 + .16 * vn3(at(x, y, z, (.5, .5, .5))))[:, None]
    big = fbm3(at(x, y, z, (.10, .10, .16)) + 6.1, 3); c = mix(c, CREAM * .93, smooth(.52, .72, big) * .42); c = mix(c, MAROON * 1.1, smooth(.46, .30, big) * .40)
    run = vn3(at(x, y, z, (.8, .8, .05)) + 2.2) * .65 + vn3(at(x, y, z, (2.4, 2.4, .11)) + 5) * .35; c = mix(c, VARNISH * 1.1, smooth(.50, .78, run) * smooth(.6, .2, np.abs(n[:, 2])) * .62); c = mix(c, SAND, smooth(.5, .9, n[:, 2]) * .6); c = mix(c, SAND * .9, smooth(1.6, .1, z - (STAGE if x.mean() > 32 else 0)) * .35)
    return c if soot is None else mix(c, (.135, .105, .10), np.clip(soot(P), 0, 1))
def wall(u0, u1, z0, z1, D, seed, h=.95, size=1.9, keep=None, batter=0., arches=(), course=()):
    """Coursed stones in the wall's own frame: x along, y through, z up. Arches are (centre, spring height, radius, ring)."""
    M = R.Masonry(seed, keep, .012); lo, hi = (lambda z: u0 * 100 + batter * z), (lambda z: u1 * 100 - batter * z); D *= 100
    cuts = sorted([(c, s, r, w) for c, s, r, w in arches]); z = z0 * 100; top = z1 * 100; g = M.g
    while z < top - 20:
        dz = min(h * 100 * g.uniform(.82, 1.2), top - z); dz = dz if top - z - dz > 30 else top - z; edge = [lo]; a = z / 100; b = (z + dz) / 100
        for c, s, r, w in cuts:
            f = lambda q, c=c, s=s, r=r, w=w: 0. if q / 100 >= s + r + w else r if q / 100 <= s else math.sqrt(max(0, (r + w) ** 2 - (q / 100 - s) ** 2))
            if min(f(z), f(z + dz)) <= 0 and a >= s + r + w - .6: continue
            if b < s - r * 3: continue
            edge += [(lambda q, f=f, c=c: (c - f(q)) * 100), (lambda q, f=f, c=c: (c + f(q)) * 100)]
        edge.append(hi); out = next((o for l, o in course if abs(l - a) < h * .55), 0.)
        for l, r_ in zip(edge[::2], edge[1::2]):
            if r_(z) - l(z) > 12 and r_(z + dz) - l(z + dz) > 2: M.course(l, r_, z, z + dz, D, out * 100, size * 100)
        z += dz
    for c, s, r, w in cuts: M.ring(c * 100, s * 100, r * 100, w * 100, D, max(9, int(r * 4.6)), 9, lambda a: True)
    H = np.array([b[0] for b in M.B], float) / 100; mid = H.mean(1)
    ok = M.g.random(len(H)) > M.holes
    if keep: ok &= keep(mid[:, 0], mid[:, 2])
    return H[ok], M
def place(H, origin, yaw):
    """Wall frame to the yard: along turns to face, through goes away from the court."""
    a = math.radians(yaw); al, th = np.array((-math.sin(a), math.cos(a), 0)), np.array((math.cos(a), math.sin(a), 0)); H = np.asarray(H); return np.asarray(origin) + H[..., :1] * al + H[..., 1:2] * th + H[..., 2:] * UP
def ragged(seed, f, step=1.6, amount=.9):
    g = np.random.default_rng(seed); k = g.uniform(-amount, amount, 400); return lambda x, z: np.asarray(z) < np.vectorize(f)(np.asarray(x, float)) + k[(np.asarray(x) / step).astype(int) % 400]
def kiln(m, c, H, rb, seed, top=None, hoops=()):
    """A bottle kiln: coursed rings, a belly, a drawn-in shoulder and a neck."""
    g = np.random.default_rng(seed); prof = lambda z: rb * np.interp(z / H, (0, .12, .34, .52, .68, .82, .95, 1.), (1, 1.05, 1.02, .80, .55, .43, .40, .47)); z = STAGE - 1; B = []
    while z < H:
        dz = g.uniform(.85, 1.2); r0, r1 = prof(z), prof(min(z + dz, H)); n = max(9, int(2 * math.pi * r0 / 1.8)); a0 = g.random() * 6.283; e = np.cumsum(g.uniform(.7, 1.3, n)); e = a0 + e / e[-1] * 2 * math.pi; e = np.concatenate([[e[-1] - 2 * math.pi], e])
        for a, b in zip(e[:-1], e[1:]):
            if top and z + dz > top(((a + b) / 2) % (2 * math.pi)) + g.uniform(-.5, .5): continue
            if g.random() < .012: continue
            s = .009 / r0 * 2; p = lambda r, t, h: (c[0] + r * math.cos(t), c[1] + r * math.sin(t), h); w = .62; j = g.normal(0, .025); B.append([p(r + j, t, h) for (i, t) in ((0, a + s), (1, b - s)) for r, h in ((r0 - w, z + .01), (r1 - w, z + dz - .01), (r0, z + .01), (r1, z + dz - .01))])
        z += dz
    sooty = lambda P: smooth(H * .80, H, P[:, 2]) * .6 * (.5 + .7 * vn3(P * .4)) if not top else 0 * P[:, 2]; m.stones(B, lambda P, n, t: brick(P, n, t * .9 + .02, sooty), .06, .024, seed=seed, pack=1)
    for h in hoops: ring(m, (c[0], c[1], h), prof(h) + .09, .34, .10, seed)
    zs = np.linspace(STAGE - 1, min(H, 99 if not top else min(top(a) for a in np.linspace(0, 6.2, 30))) - .3, 22); m.tube([(c[0], c[1], h) for h in zs], [prof(h) - .5 for h in zs], 'stone', (.10, .075, .07), 24) # what shows between the joints, and the dark down the neck
def ring(m, c, r, tall, thick, seed=1, dark=False):
    """A copper band round something upright, riveted and streaked."""
    a = np.linspace(0, 2 * np.pi, 41); pr = [(0, -tall / 2), (thick, -tall / 2), (thick, tall / 2), (0, tall / 2)]; d = np.stack([np.cos(a), np.sin(a), 0 * a], -1)
    for (r0, z0), (r1, z1) in zip(pr[:-1], pr[1:]): p = np.concatenate([np.array(c) + d * (r + r0) + UP * z0, np.array(c) + d * (r + r1) + UP * z1]); n = unit(np.concatenate([d, d]) * (z1 - z0) + UP * (r0 - r1)); uv = np.stack([np.tile(a * r / 2, 2), np.repeat((z0, z1), 41) / 2], 1); i = np.arange(40); m.put('copper', p, n, uv, COPPER, np.concatenate([np.stack([i, i + 1, i + 42], 1), np.stack([i, i + 42, i + 41], 1)]), .62 + .25 * vn3(p * .9 + seed))
    for t in a[:-1:2]: stud(m, np.array(c) + np.array((math.cos(t), math.sin(t), 0)) * (r + thick), (math.cos(t), math.sin(t), 0), .055)
def stud(m, p, n, r, mat='copper', col=None, a=.45):
    n = unit(np.array(n, float)); u = unit(np.cross(n, (.31, .2, .93))); v = np.cross(n, u); t = np.arange(6) * math.pi / 3; rim = np.array(p) + (u * np.cos(t)[:, None] + v * np.sin(t)[:, None]) * r; q = np.concatenate([rim, rim * .0 + np.array(p) + (rim - p) * .55 + n * r * .55, [np.array(p) + n * r * .7]]); N_ = np.concatenate([unit(rim - p + n * .3), unit(rim - p + n * 1.4), [n]]); T = [x for i in range(6) for x in ((i, (i + 1) % 6, 6 + (i + 1) % 6), (i, 6 + (i + 1) % 6, 6 + i), (6 + i, 6 + (i + 1) % 6, 12))]; m.put(mat, q, N_, q[:, 1:], COPPER if col is None else col, T, a)
COPPER, IRON, WOOD, OLDWOOD, OXHIDE, ROPE = (np.array(c) for c in ((.80, .49, .335), (.315, .225, .185), (.530, .400, .290), (.62, .545, .455), (.590, .355, .235), (.70, .56, .38)))
def patina(k=.35, seed=0):
    """Verdigris gathers on top, under joints and in the lee of things. The belly of a pipe stays brown."""
    return lambda P, n: np.clip(k + .30 * n[:, 2] + .55 * (fbm3(P * (.5, .5, .22) + seed, 3) - .5) + .35 * smooth(.5, .8, vn3(P * (1.6, 1.6, .15) + seed)), 0, 1)
HALL = (42.6, 0, 0)
_s = np.cumsum(np.random.default_rng(77).uniform(3.6, 7.2, 24)); STAGE_CUTS = np.concatenate([[-66.], -66 + 132 * _s / _s[-1]]) # where the kerb's long stones meet, in degrees
def hall():
    m = Kit(); D = 2.5; f0 = lambda P: smooth(7.5, 1.4, np.hypot(P[:, 1], np.maximum(P[:, 2] - 10.5, 0)) - 3.4) * .85 * (.55 + .8 * vn3(P * .35)) * smooth(37, 41, P[:, 0]) # soot licks out of the mouth
    keep = ragged(5, lambda u: np.interp(u, (-30, -27.5, -25.5, -23, -19.5, -15, -10.5, -9.2, -4, 0, 3, 5.5, 8.5, 10.5, 13.5, 17, 20, 24, 29), (6, 8, 12.5, 13.2, 18.4, 21.2, 22.0, 28.8, 29.4, 28.6, 26.6, 24.6, 23.2, 20.6, 17.2, 19.6, 18.4, 15, 11)), 2.9, .8); W = [(-22.4, 13.0, 1.45, .6), (-18.2, 13.0, 1.45, .6), (-14.0, 13.0, 1.45, .6), (14.0, 13.0, 1.45, .6), (18.2, 13.0, 1.45, .6)]
    H, M = wall(-29, 29, -.6, 29.6, D, 41, 1.42, 3.3, keep, 0, [(0, 9.4, 6.1, 1.7)] + W, [(11.4, .32), (19.9, .55), (27.4, .45)]); m.stones(place(H, HALL, 0), lambda P, n, t: brick(P, n, t, f0), .075, .03, .4, 41, pack=1); say(f'facade {len(H)} stones')
    for i, (u, w, top, d) in enumerate(((-9.3, 1.6, 25.6, 2.3), (9.3, 1.6, 24.8, 2.3), (-25.0, 1.5, 12.8, 2.0), (24.8, 1.5, 16.2, 2.0))): # stepped buttresses. The two by the mouth stand like gateposts
        for a, b, k in ((-.6, top * .40, 1.), (top * .40, top * .76, .74), (top * .76, top, .5)): H, _ = wall(u - w * (.82 + .18 * k), u + w * (.82 + .18 * k), a, b, d * k, 50 + i, 1.35, 2.4, None, .006); m.stones(place(H, (HALL[0] - D - d * k + .25, 0, 0), 0), lambda P, n, t: brick(P, n, t * .85 + .14, f0), .085, .03, .45, 60 + i, pack=1)
        if top > 15: c = HALL[0] - D - d * .5 + .2; m.beam((c, u - w * .78, top + .12), (c, u + w * .78, top + .12), .36, d * 1.15, UP, COPPER, mat='copper', alpha=.72)
    # the stage in front, hugging the court: two courses of long stones with a kerb
    e = [(math.radians(a), stage_edge(a)) for a in STAGE_CUTS]; g = np.random.default_rng(7); B = []; top = []
    for (a0, r0), (a1, r1) in zip(e[:-1], e[1:]):
        for z0, z1, out in ((-.5, 1.02, .14), (1.04, 1.66, 0), (1.68, STAGE, .20)):
            if z1 == STAGE and g.random() < .16: continue
            k = 2 if z1 < 1.9 and g.random() < .55 else 1; cut = [0, g.uniform(.38, .62), 1] if k == 2 else [0, 1]
            for s0, s1 in zip(cut[:-1], cut[1:]): q = lambda s, d, z: ((lerp(r0, r1, s) - out + d) * math.cos(lerp(a0, a1, s)), (lerp(r0, r1, s) - out + d) * math.sin(lerp(a0, a1, s)), z); s0, s1 = s0 + .006, s1 - .006; B.append([q(s, d, z) for d in (g.uniform(-.10, .10), 1.5) for s in (s0, s1) for z in (z0, z1 + (g.uniform(-.12, .03) if z1 == STAGE else 0))])
        for d in np.arange(1.5, 17, 1.35): # flags behind the kerb
            if g.random() < .07: continue
            q = lambda s, d, z: ((lerp(r0, r1, s) + d) * math.cos(lerp(a0, a1, s)), (lerp(r0, r1, s) + d) * math.sin(lerp(a0, a1, s)), z); top.append([q(s, d + k, z) for k in (.02, 1.33) for s in (.008, .992) for z in (STAGE - .6, STAGE + g.uniform(-.06, .03))])
    top = [b for b in top if np.mean([p[0] for p in b]) < 40.3]; m.stones(B, lambda P, n, t: brick(P, n, t, f0), .07, .03, .5, 8, .008, pack=0); m.stones(top, lambda P, n, t: mix(brick(P, n, t), (.20, .15, .135), .45 * smooth(13, 3, np.abs(P[:, 1]))), .035, .015, .4, 9)
    # inside the mouth: side walls, a soot-black chamber, and the shut copper flower that fed the fire
    for s in (-1, 1): H, _ = wall(0, 6.5, STAGE - .5, 10, .5, 70 + s, 1.3, 2.4); m.stones(place(H, (HALL[0] + D - .2, s * 6.7, 0), 90), lambda P, n, t: brick(P, n, t, lambda P: .78 + .2 * vn3(P)), .05, .02, .3, 71)
    c = np.array((HALL[0] + 1.3, 0, 8.7)); m.tube([c + (d, 0, 0) for d in (-.5, .1, .15, .8)], [6.2, 6.2, 5.3, 5.2], 'copper', COPPER * .8, 48, lambda P, n: np.clip(.45 + .5 * (fbm3(P * .8, 3) - .5) + .2 * n[:, 2], 0, 1), False); m.tube([c + (.5, 0, 0), c + (5, 0, 0)], [5.4, 4.6], 'stone', (.06, .045, .042), 32)
    V = [[c + (d, math.cos(t) * r, math.sin(t) * r) for t in (a + .006, a + 2 * math.pi / 22 - .006) for d in (-.35, .55) for r in (6.1, 8.4)] for a in np.arange(22) * 2 * math.pi / 22]; m.stones(V, lambda P, n, t: brick(P, n, t, lambda P: .55 + .25 * vn3(P)), .07, .03, .4, 72)
    for i in range(10): # ten petals. Three have dropped off and lie on the stage
        if i in (1, 4, 8): continue
        petal(m, c + (.25, 0, 0), i * 2 * math.pi / 10 + .12, 5.25, .80, (.30, .06, .42, .12, .55, .10, .34, .05, .2, .16)[i], i)
    petal(m, np.array((32.6, 2.9, STAGE + .22)), 1.1, 4.4, .80, 0, 20, flat=True); petal(m, np.array((33.9, -4.4, STAGE + .30)), 4.0, 4.4, .80, 0, 21, flat=True)
    for s in (-1, 1): # a copper string course, broken at the mouth
        for a, b in ((11.2, 14.6), (14.8, 18.4), (18.6, 22.6)): m.beam((HALL[0] - D - .44, s * a, 11.35), (HALL[0] - D - .44, s * b, 11.35 - .07 * (b > 20)), .50, .12, UP, COPPER, mat='copper', alpha=.66)
    m.write('SM_FoundryHall', 14, 3.2)
    m = Kit(); kiln(m, (55, -15), 43, 6.9, 81, None, (11, 21.6, 29, 38.6)); kiln(m, (61, 2.5), 39, 6.2, 82, None, (20, 27, 35)); kiln(m, (54.5, 18.5), 46, 7.0, 83, lambda a: 26 + 3.2 * math.sin(a + 2.2) + 1.1 * math.sin(3 * a), (12, 21.5)); m.write('SM_FoundryKilns', 10, 2.5); say('kilns')
def stage_edge(a): return 29.75 + .25 * math.cos(math.radians(a * 3)) + 1.2 * float(smooth(54, 66, abs(a)))
def petal(m, c, a, L, w, lean, seed, flat=False):
    """One beaten copper leaf, ribbed down the middle. Upright in the mouth, or lying where it fell."""
    t = np.linspace(0, 1, 13); s = np.linspace(-1, 1, 7); T, S = np.meshgrid(t, s, indexing='ij'); r = L * (1 - T * .93); half_ = w * np.maximum(np.sin(np.pi * (1 - T * .97) ** .8) ** .7, .02) * 1.35 * (1 - .22 * (1 - T)) * 1.0; half_ = np.minimum(half_, r * .33 + .03)
    rad, tan = (np.array((0, math.cos(a), math.sin(a))), np.array((0, -math.sin(a), math.cos(a)))) if not flat else (np.array((math.cos(a), math.sin(a), 0)), np.array((-math.sin(a), math.cos(a), 0))); out = np.array((-1., 0, 0)) if not flat else UP; d = .16 * (1 - S ** 2) + lean * T * L * .5 - .05 * np.abs(S) + (.10 * np.sin(T * 9 + seed) if flat else 0)
    P = np.asarray(c) + rad * r[..., None] + tan * (S * half_)[..., None] + out * d[..., None]; i = np.arange(13 * 7).reshape(13, 7); q = np.stack([i[:-1, :-1], i[:-1, 1:], i[1:, 1:], i[1:, :-1]], -1).reshape(-1, 4); tr = np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]]); p = P.reshape(-1, 3); n = normals(p, tr); n *= np.sign(n @ out)[:, None]; uv = np.stack([S * .5, T * L / 2], -1).reshape(-1, 2); al = np.clip(.42 + .6 * (fbm3(p * .9 + seed, 3) - .5) + .2 * (np.abs(S).ravel() > .8), 0, 1)
    m.put('copper', p, n, uv, COPPER, tr, al); m.put('copper', p - out * .05, -n, uv, COPPER * .7, tr, al); m.tube([P[k, 3] + out * .03 for k in range(0, 12)], np.linspace(.07, .03, 12), 'copper', COPPER * .9, 6, .5)

# ------------------------------------------------------------------------------------------- the bellows
NOZZLE, BROAD, LONG = {-1: (34.9, -7.4), 1: (34.7, 7.6)}, {-1: (27.4, -22.2), 1: (27.1, 21.8)}, 16.6
def bellows(side, angle, torn, seed, name):
    """A pair of plank boards hinged at the nozzle, with hide folded between them. side is -1 left of the furnace, 1 right."""
    m = Kit(); g = np.random.default_rng(seed); z0 = STAGE + 1.75; O = np.array((*NOZZLE[side], z0)); A = unit(np.array((*BROAD[side], 0)) - (*NOZZLE[side], 0)); W = np.array((-A[1], A[0], 0)) * (1 if (-A[1]) < 0 else -1); beta = math.radians(angle); L = LONG; hinge = 1.1 # W looks at the court
    def half_w(s): return .6 + 3.75 * smooth(.02, .74, s) ** .85
    wide = float(half_w(.84)); s = np.linspace(.075, .84, 34); ph = np.linspace(0, np.pi / 2, 17)[1:]; side_pts = np.concatenate([np.stack([s * L, half_w(s)], 1), np.stack([L * (.84 + .16 * np.sin(ph)), wide * np.cos(ph)], 1)]); rim = np.concatenate([side_pts, (side_pts * (1, -1))[::-1][1:]]); tan = unit(np.gradient(rim, axis=0)); nrm = np.stack([tan[:, 1], -tan[:, 0]], 1); nrm *= np.sign((nrm * (rim - (L * .5, 0))).sum(1))[:, None]
    roll = math.radians(-7 * side if torn else 0)
    def lift(a, w, v, up=0.):
        """From the board's own plan to the yard, v of the way from the lower board to the upper."""
        b = beta * v; q = np.asarray(a, float) - hinge; w = np.asarray(w, float); tip = w * np.sin(roll * v) * smooth(0, L, a); return O + A * (hinge + q * np.cos(b) - up * np.sin(b))[..., None] + UP * (q * np.sin(b) + up * np.cos(b) + tip)[..., None] + W * w[..., None]
    gap = lambda a: np.maximum(np.asarray(a) - hinge, 0) * math.tan(beta); folds = 6; V = np.linspace(0, 1, folds * 10 + 1); tri = 1 - np.abs((V * folds % 1) * 2 - 1); tri[-1] = 0; ridge = tri ** .8 # 0 in the valleys by each board, 1 on the ribs
    amp = np.minimum(.95, .22 + gap(rim[:, 0]) * .13); k = len(rim); wr = lambda P: (fbm3(P * (1.1, 1.1, 1.1) + seed, 3) - .5); P = np.zeros((k, len(V), 3))
    for j, v in enumerate(V): off = amp * (ridge[j] - .62) - .12; q = rim + nrm * off[:, None]; P[:, j] = lift(q[:, 0], q[:, 1], v)
    sagv = np.sin(np.pi * V)[None] * (.10 if not torn else .30) * smooth(1, 9, rim[:, 0])[:, None]; P[..., 2] -= sagv * (.4 + ridge[None]); n3 = (nrm[:, :1] * A + nrm[:, 1:] * W)[:, None]; P = P + n3 * ((wr(P) * .30 * (.3 + 1.2 * (1 - np.abs(2 * ridge - 1))))[..., None])
    i = np.arange(k * len(V)).reshape(k, -1); q = np.stack([i[:-1, :-1], i[1:, :-1], i[1:, 1:], i[:-1, 1:]], -1); p = P.reshape(-1, 3); arc = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(rim, axis=0), axis=1))]); uv = np.stack(np.broadcast_arrays(arc[:, None] / 2, V[None] * folds * .62), -1).reshape(-1, 2); hole = np.zeros(q.shape[:2], bool)
    if torn:
        a_, v_ = np.meshgrid(arc[:-1], V[:-1], indexing='ij'); ns = fbm3(np.stack([a_ * .42, v_ * 3.1, 0 * a_ + seed], -1), 3); c0 = arc[-1] * (.25 if side > 0 else .28); hole = (np.hypot((a_ - c0) / 3.6, (v_ - .55) / .36) + 2.2 * (ns - .5) < .78) | (np.hypot((a_ - arc[-1] * .47) / 2.0, (v_ - .42) / .30) + 2.2 * (ns - .5) < .62) | (ns > .71)
    qs = q[~hole].reshape(-1, 4); t = np.concatenate([qs[:, [0, 1, 2]], qs[:, [0, 2, 3]]]); n = normals(p, t); face = np.broadcast_to(n3, P.shape).reshape(-1, 3); n = np.where((n * face).sum(1)[:, None] < -.2, -n, n); rd = np.broadcast_to(ridge[None], (k, len(V))).ravel(); gr = fbm3(p * .55 + seed, 4)
    c = mix(np.broadcast_to(OXHIDE, p.shape), (.760, .555, .400), smooth(.45, .95, rd) * .8); c = mix(c, (.235, .135, .105), smooth(.42, .0, rd) * .72); c = mix(c, (.68, .50, .36), smooth(.50, .72, gr) * .45); c = mix(c, SAND, smooth(.5, .9, n[:, 2]) * .4); m.put('hide', p, n, uv, c, t); inner = p - face * .035; m.put('hide', inner, -n, uv, c * .45, t[:, ::-1])
    for j in range(folds): # a steamed rib behind every fold's edge
        v = (j + .5) / folds; off = amp * .38 - .06; q2 = rim + nrm * off[:, None]; path = lift(q2[:, 0], q2[:, 1], v); path[:, 2] -= (np.sin(np.pi * v) * (.10 if not torn else .30) * 1.4 * smooth(1, 9, rim[:, 0])); gone = torn and j in (3, 5); cut = [(0, len(path))] if not gone else [(0, 15), (31, len(path))]
        for a, b in cut: m.tube(path[a:b:2], .085, 'timber', WOOD * 1.05, 7)
    for v, sg in ((0., -1), (1., 1)): # the boards: seven planks, battens across, a hide hem nailed all round
        edge = np.linspace(-wide, wide, 8)
        for j in range(7):
            w0, w1 = edge[j] + .012, edge[j + 1] - .012
            if torn and v == 1 and j in (2,): continue
            def span(w): w = abs(w); a0 = float(np.interp(w, half_w(s), s * L)) if w > half_w(s[0]) else s[0] * L; return a0, L * (.84 + .16 * math.sqrt(max(0, 1 - min(1, w / wide) ** 2)))
            (a0, b0), (a1, b1) = span(w0), span(w1); short = torn and v == 1 and j in (3, 5); b0, b1 = (b0 * .62 + g.uniform(-.4, .4), b1 * .58 + g.uniform(-.4, .4)) if short else (b0, b1); cuts = np.linspace(0, 1, 7); tint = WOOD * g.uniform(.82, 1.12) if g.random() > .35 else OLDWOOD * g.uniform(.85, 1.02)
            for u_, out_, shade in ((.30 * sg, sg, 1.), (.0, -sg, .55)):
                q2 = np.concatenate([lift(lerp(a0, b0, cuts), np.full(7, w0), v, u_), lift(lerp(a1, b1, cuts), np.full(7, w1), v, u_)]); nn = UP * math.cos(beta * v) * out_ - A * math.sin(beta * v) * out_; uv2 = np.stack([np.repeat((j * .37, j * .37 + (w1 - w0) / 1.5), 7), np.concatenate([lerp(a0, b0, cuts), lerp(a1, b1, cuts)]) / 3 + j * .21], 1); r = np.arange(6); m.put('timber', q2, nn, uv2, tint * shade, np.concatenate([np.stack([r, r + 1, r + 8], 1), np.stack([r, r + 8, r + 7], 1)]))
            for w, a, b, sd in ((w0, a0, b0, -1), (w1, a1, b1, 1)): q2 = np.concatenate([lift(lerp(a, b, cuts), np.full(7, w), v, 0), lift(lerp(a, b, cuts), np.full(7, w), v, .30 * sg)]); r = np.arange(6); m.put('timber', q2, W * sd, np.stack([np.repeat((0, .2), 7), np.tile(lerp(a, b, cuts) / 3, 2)], 1), tint * .75, np.concatenate([np.stack([r, r + 1, r + 8], 1), np.stack([r, r + 8, r + 7], 1)]))
            q2 = np.stack([lift(b0, w0, v, 0), lift(b1, w1, v, 0), lift(b1, w1, v, .30 * sg), lift(b0, w0, v, .30 * sg)]); m.put('timber', q2, A, [(0, 0), (.6, 0), (.6, .2), (0, .2)], tint * .9, [(0, 1, 2), (0, 2, 3)])
        for f in (.24, .44, .64, .83): # iron-dark timber battens with copper ends
            hw = float(half_w(f)) + .12
            if torn and v == 1 and f == .64: continue
            a, b = lift(f * L, -hw, v, .42 * sg), lift(f * L, hw, v, .42 * sg); m.beam(a, b, .46, .24, A, WOOD * .72); e = (b - a) * .09
            for p0, p1 in ((a - e * .15, a + e), (b - e, b + e * .15)): m.beam(p0, p1, .52, .30, A, COPPER, mat='copper', alpha=.55)
            for x in np.linspace(-hw * .8, hw * .8, 7): stud(m, lift(f * L, x, v, .55 * sg), UP * sg, .06)
        hem = lift(rim[:, 0] + nrm[:, 0] * .05, rim[:, 1] + nrm[:, 1] * .05, v, .13 * sg); hem = hem if not (torn and v) else hem[:30]; m.tube(hem[::1], .17, 'hide', OXHIDE * .8, 8, uvk=1.2)
        for x in range(1, len(hem) - 1, 1): stud(m, hem[x] + (nrm[x, 0] * A + nrm[x, 1] * W) * .16, nrm[x, 0] * A + nrm[x, 1] * W, .065)
    nz = lambda a: O + A * a; pts = [nz(a) for a in (2.1, 1.6, 1.0, .2, -1.2, -1.25, -1.5, -1.55, -2.3)]; m.tube(pts, [.98, .98, .92, .72, .55, .72, .72, .50, .50], 'copper', COPPER, 24, patina(.38, seed), True, .05) # the copper snout and its flange
    for a in np.arange(0, 6.28, .7): stud(m, nz(-1.55) + (np.cross(A, UP) * math.cos(a) + UP * math.sin(a)) * .62, -A, .06)
    m.tube([nz(a) for a in (1.62, 1.9)], 1.06, 'copper', COPPER * .85, 24, .6)
    # cradle: stone footings, sleepers and struts, darker than the boards so the mouth of the fold reads first
    fl = STAGE; B = []
    for f in (.22, .52, .80):
        for w in (-.62, .62): c = O + A * f * L + W * w * float(half_w(f)) * 1.1; B.append([c * (1, 1, 0) + A * a + W * b + UP * z for a in (-.62, .62) for b in (-.55, .55) for z in (fl - .3, fl + .72)])
        h = float(half_w(f)) * 1.15; a, b = O + A * f * L - W * h, O + A * f * L + W * h; m.beam((*a[:2], fl + .98), (*b[:2], fl + .98), .50, .48, UP, WOOD * .66)
    for w in (-.58, .58): a, b = O + A * L * .10 + W * w * 2.4, O + A * L * .93 + W * w * 3.4; m.beam((*a[:2], z0 - .58), (*b[:2], z0 - .58), .42, .40, UP, WOOD * .7)
    m.stones(B, lambda P, n, t: brick(P, n, t), .07, .02, .5, seed)
    # the lifting gear at the broad end: two raked posts, a walking beam, ropes down to the board and a basket of stone behind
    c = O + A * (L + 2.3); c[2] = fl; top = 17.6 if not torn else 13.5; X = []
    for w in (-1, 1): a, b = c + W * w * 2.6 + A * .5, c + W * w * .62 + UP * (top - fl); b = b if not (torn and w > 0) else lerp(a, b, .58); X.append((a, b)); m.beam(a, b, .62, .56, A, WOOD * .88, wb=.46); m.beam(a - UP * .5, a + unit(b - a) * 1.2, .74, .68, A, COPPER * .9, mat='copper', alpha=.6); m.beam(c + W * w * 2.5 + A * 2.7, lerp(c + W * w * 2.6 + A * .5, c + W * w * .62 + UP * (top - fl), .55 if not (torn and w > 0) else .4), .36, .34, A, WOOD * .8)
    for f, h in ((.26, 1.), (.56, .9)) if not torn else ((.26, 1.),): m.beam(lerp(c + W * 2.6 + A * .5, c + W * .62 + UP * (top - fl), f) + W * .5, lerp(c - W * 2.6 + A * .5, c - W * .62 + UP * (top - fl), f) - W * .5, .40, .34, UP, WOOD * .8)
    piv = c + UP * (top - fl); lug = lift(L * .86, 0., 1., .5)
    if not torn:
        tip = np.array((lug[0], lug[1], 0)) + UP * (piv[2] + .9); d = unit(piv + UP * .25 - tip); tail = piv + UP * .25 + d * 4.6; m.beam(tip - d * .4, tail, .78, .52, UP, WOOD * .95, wb=.60); m.tube([piv - W * 1.3 + UP * .1, piv + W * 1.3 + UP * .1], .26, 'copper', COPPER, 14, .45)
        for f in (.04, .33, .62, .93): q0 = lerp(tip, tail, f); m.beam(q0 - d * .17, q0 + d * .17, .90, .64, UP, COPPER, mat='copper', alpha=.58)
        for w in (-.16, .16): m.tube([tip + W * w, lerp(tip, lug, .5) + W * w * 1.5, lug + W * w * 4], .06, 'hide', ROPE, 7, uvk=.5)
        bk = tail - UP * 4.3
        for w, a in ((-.7, -.7), (-.7, .7), (.7, -.7), (.7, .7)): m.tube([tail - d * .2, bk + W * w + A * a + UP * .8], .05, 'hide', ROPE, 6, uvk=.5)
        H = [[bk + W * (w + dw) + A * (a + da) + UP * (z + dz) for da in (-.36, .36) for dw in (-.36, .36) for dz in (-.3, .3)] for z in (-.5, .12) for w in (-.38, .38) for a in (-.38, .38)]; m.stones(H, lambda P, n, t: brick(P, n, t), .08, .05, .6, 5, .1)
        for z in (-.85, -.1, .55): q0 = [bk + W * w + A * a + UP * z for w, a in ((-.86, -.86), (.86, -.86), (.86, .86), (-.86, .86))]; [m.beam(q0[e], q0[(e + 1) % 4], .2, .12, UP, WOOD * .8) for e in range(4)]
    else:
        a = c + W * -2.2 + A * 1.2 + UP * 5.2; m.beam(a, lift(L * .60, 1.6, 1, .9) - UP * .2, .74, .52, UP, WOOD * .9); m.tube([lug, lug + UP * -.9 + A * .7, lug + A * .9 - UP * 2.6, c + UP * .15 - A * .3, c + UP * .1 + W * 1.6], .06, 'hide', ROPE, 7, uvk=.5) # the beam came down across its own board
        for j in range(5): a0 = g.uniform(0, 6.28); q0 = O + A * g.uniform(4, 11) + W * g.uniform(3.9, 4.6); q0[2] = fl + .12; m.beam(q0 - np.array((math.cos(a0), math.sin(a0), .03)) * 1.1, q0 + np.array((math.cos(a0), math.sin(a0), .05)) * 1.2, .42, .12, UP if 0 else np.array((-math.sin(a0), math.cos(a0), 0)), OLDWOOD * .9)
    m.tube([lug - A * .0 - UP * .1, lug + UP * .25, lug + UP * .5], .16, 'copper', COPPER * .8, 10, .5); m.write(name, 12, 2.4, None, .30)
def bellow_pair(): bellows(-1, 35, False, 11, 'SM_FoundryBellows'); bellows(1, 20, True, 12, 'SM_FoundryBellowsTorn')

# ------------------------------------------------------------------------------------------- copper pipes
def pipe(m, pts, r, seed, turn=None, joints=True, k=.35, straps=(), caps=True):
    P = bend(pts, turn or r * 2.1); m.tube(P, r, 'copper', lambda p: np.clip(COPPER * (.80 + .36 * vn3(p * .7 + seed))[:, None], 0, 1), 26, patina(k, seed), caps, .045, seed=seed); L = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(P, axis=0), axis=1))]); g = np.random.default_rng(seed); s = g.uniform(.5, 1.6)
    while joints and s < L[-1] - .3: # lapped sleeves every few metres, with a riveted collar
        i = min(np.searchsorted(L, s), len(P) - 1); i = max(i, 1); d = unit(P[i] - P[i - 1]); c = P[i - 1] + d * (s - L[i - 1]); m.tube([c - d * .22, c - d * .2, c + d * .2, c + d * .22], [r, r * 1.10, r * 1.10, r], 'copper', COPPER * .82, 26, .58 + .2 * g.random(), False); u = unit(np.cross(d, UP if abs(d[2]) < .9 else (1, 0, 0))); v = np.cross(d, u); [stud(m, c + (u * math.cos(a) + v * math.sin(a)) * r * 1.10, u * math.cos(a) + v * math.sin(a), .05) for a in np.arange(0, 6.28, .52)]; s += g.uniform(3.2, 4.6)
    return P
def pipes():
    m = Kit(); f = HALL[0] - 2.5; st = STAGE
    n = {s: np.array((*NOZZLE[s], st + 1.75)) - unit(np.array((*BROAD[s], 0)) - (*NOZZLE[s], 0)) * 2.2 for s in (-1, 1)}
    pipe(m, [n[-1], n[-1] + (.9, 1.5, 0), (37.4, -6.2, st + 1.75), (38.9, -6.6, st + 1.75), (38.9, -6.6, 5.2), (38.9, -6.6, 12.6), (38.7, -3.6, 16.9), (38.7, 3.6, 16.9), (38.9, 6.6, 12.6), (38.9, 6.6, 7.4)], .60, 1, 2.2) # over the mouth like a yoke
    pipe(m, [n[1] + (1.5, -1.0, -1.25), (37.9, 5.6, st + .65), (39.1, 6.5, st + .9), (38.9, 6.6, 5.4)], .60, 2, 1.0); pipe(m, [(38.4, -12.2, st + .2), (38.4, -12.2, 14.6), (38.4, -12.2, 23.4), (42.5, -12.6, 24.6), (50.2, -13.6, 24.6)], .88, 3, 2.4) # up and over the wall into the first kiln
    pipe(m, [(38.2, 12.6, st + .2), (38.2, 12.6, 9.4), (38.2, 21.2, 11.4), (38.2, 21.2, 23.0), (41.5, 20.6, 26.4), (48.0, 11.0, 30.4), (57.5, 4.5, 28.5)], 1.12, 4, 3.2) # the great vent, still bridging to the middle kiln
    pipe(m, [(38.7, -15.6, st + .2), (38.7, -15.6, 9.8), (38.7, -27.2, 9.8), (38.7, -27.2, 5.0)], .42, 5, 1.1); pipe(m, [(38.8, 27.0, st), (38.8, 27.0, 13.6), (41, 27.8, 15.6)], .48, 6, 1.2)
    for y, zs in ((-12.2, (6.5, 13.6, 20.5)), (21.2, (14.2, 19.6)), (12.6, (6.2,)), (6.6, (9.6,)), (-6.6, (9.6,))): # straps back to the stone
        for z in zs: [m.beam((f + .3, y + s * 1.2, z), (38.0, y + s * 1.2, z), .30, .09, UP, IRON, mat='copper', alpha=.25) for s in (-1, 1)]; m.beam((37.05, y - 1.3, z), (37.05, y + 1.3, z), .30, .09, UP, IRON, mat='copper', alpha=.3)
    # taps and wheels, all within reach of whoever worked the fire
    for y, z in ((-6.6, st + 4.0), (6.6, st + 4.3), (-12.2, st + 2.2)): wheel(m, np.array((37.7 if abs(y) < 7 else 36.9, y, z)), np.array((-1., 0, 0)), .55)
    m.write('SM_FoundryPipes', 10, 2.2)
    # what has fallen: a length of the great vent on the right of the court, open at both ends, and its elbow on the stage
    m = Kit(); a, b = np.array((13.6, 27.9, 1.02)), np.array((5.6, 30.9, 1.10)); hollow(m, [a, lerp(a, b, .33) - UP * .02, lerp(a, b, .66), b], 1.28, 7); c = np.array((29.0, 11.0, st + .62)); hollow(m, bend([c + (1.5, 1.9, 0), c, c + (-.3, -2.0, .05)], 1.1), .66, 8); m.write('SM_FoundryFallen', 14, 2.)
def hollow(m, P, r, seed):
    P = np.array(P); pipe(m, P, r, seed, joints=True, k=.48, caps=False) if len(P) < 5 else m.tube(P, r, 'copper', COPPER, 26, patina(.45, seed), False, .07, seed=seed); m.tube(P, r - .07, 'copper', COPPER * .5, 26, .5, False, .05, seed=seed); inv = m.parts[-1]; m.parts[-1] = (inv[0], inv[1], -inv[2], inv[3], inv[4], inv[5])
    for e, d in ((0, P[0] - P[1]), (-1, P[-1] - P[-2])): d = unit(d); m.tube([P[e] - d * .2, P[e] - d * .18, P[e], P[e] + d * .01], [r, r * 1.16, r * 1.16, r - .07], 'copper', COPPER * .85, 26, .62, False)
def wheel(m, c, n, r):
    u = unit(np.cross(n, UP)); v = np.cross(u, n); a = np.linspace(0, 2 * np.pi, 21); m.tube([c + (u * math.cos(x) + v * math.sin(x)) * r for x in a], .05, 'copper', COPPER * .9, 8, .35, False); m.tube([c, c - n * .8], .07, 'copper', COPPER * .8, 8, .5)
    for x in np.arange(0, 6.2, 1.2566): m.tube([c, c + (u * math.cos(x) + v * math.sin(x)) * r], .035, 'copper', COPPER * .9, 6, .4, False)

# ------------------------------------------------------------------------------------------- the way back
def gate():
    """Two leaning stones, a mended copper hoop and a dial let into the floor: the same broken circle the relays carry, made by hand."""
    m = Kit(); g = np.random.default_rng(5); x = -30.1
    for s, H, lean in ((-1, 5.5, .07), (1, 4.7, .11)): # monoliths, roughly squared
        b = np.array((x, s * 2.95, -.6)); k = 6; z = np.linspace(0, H + .6, k + 1); w = np.interp(z / z[-1], (0, .8, 1), (.72, .56, .40)); off = np.cumsum(g.normal(0, .035, (k + 1, 2)), 0); H8 = [[b + (i * w[q] * .82 + off[q, 0], j * w[q] + off[q, 1] + s * lean * z[q], z[q] + (.25 * j * s if q == k else 0)) for i in (-1, 1) for j in (-1, 1) for q in (a, a + 1)] for a in range(k)]
        m.stones(H8, lambda P, n, t: mix(brick(P, n, t * .3 + .45), CREAM, smooth(.45, .7, vn3(P * (.4, .4, 2.2))) * .35), .09, .012, .5, 9 + s); top = b + (0, s * lean * 2.2, 2.3)
        for h in (1.55, 3.3): c = np.array((x, s * (2.95 + lean * (h + .6)), h)); [m.beam(c + (dx, -s * .0 - .74, 0) if dy is None else c + (-.64, dy, 0), c + (dx, .74, 0) if dy is None else c + (.64, dy, 0), .26, .07, UP, COPPER, mat='copper', alpha=.55) for dx, dy in ((-.66, None), (.66, None), (0, -.72), (0, .72))]
    c = np.array((x - .05, 0, 2.02)); a = np.linspace(math.radians(118), math.radians(118 + 318), 60); P = c + np.stack([0 * a, np.cos(a) * 2.28, np.sin(a) * 2.28], -1); m.tube(P, .17, 'copper', lambda p: np.clip(COPPER * (.85 + .3 * vn3(p * 2))[:, None], 0, 1), 14, patina(.30, 3), True, .05) # the hoop is open at the crown
    Q = c + np.stack([0 * a - .0, np.cos(a) * 1.93, np.sin(a) * 1.93], -1); m.tube(Q[3:-3], .055, 'copper', COPPER, 8, .15)
    for t in np.linspace(.04, .96, 11): i = int(t * 59); d = unit(P[i] - c); tn = np.cross(d, (1, 0, 0)); m.beam(P[i] - tn * .11, P[i] + tn * .11, .44, .44, d, COPPER * .9, mat='copper', alpha=.68); m.beam(P[i] - d * .05, P[i] - d * .42, .09, .07, tn, IRON, mat='copper', alpha=.2)
    for t, k in ((.12, 9), (.52, 12), (.88, 8)): # cord where somebody has mended it
        i = int(t * 59)
        for j in range(k): p0 = P[min(59, i)] + unit(P[min(59, i + 1)] - P[i - 1]) * (j - k / 2) * .07; d = unit(p0 - c); tn = np.array((1., 0, 0)); w = np.linspace(0, 2 * np.pi, 9); m.tube([p0 + (d * math.cos(q) + tn * math.sin(q)) * .20 for q in w], .035, 'hide', (.60, .17, .12), 5, cap=False)
    for s in (-1, 1): m.tube([c + (0, s * 2.28 * .94, .9), (x, s * 2.95, 3.3)], .05, 'hide', ROPE, 6)
    # the dial: two rings of wedges flush with the earth, a copper circle between them and a pointer to the furnace
    B, C = [], []; o = np.array((-27., 0, 0))
    for r0, r1, n, gap in ((.42, 1.10, 9, .012), (1.34, 2.15, 17, .012)):
        for i in range(n):
            if (r0, i) in ((1.34, 5), (1.34, 12)): continue
            a0, a1 = (i + .012 / r1 * 3) * 2 * math.pi / n, (i + 1 - .012 / r1 * 3) * 2 * math.pi / n; z = g.uniform(.004, .014); B.append([o + (r * math.cos(t), r * math.sin(t), h) for t in (a0, a1) for r in (r0 + .01, r1 - .01) for h in (-.25, z)])
    m.stones(B, lambda P, n, t: mix(brick(P, n, t * .5 + .4), CREAM * .9, .35), .022, .002, .3, 14)
    for r0, r1, h in ((1.13, 1.31, .012), (.0, .38, .016)): a = np.linspace(0, 2 * np.pi, 49); p = np.concatenate([o + np.stack([np.cos(a) * r, np.sin(a) * r, 0 * a + h], -1) for r in (max(r0, .001), r1)]); i = np.arange(48); m.put('copper', p, UP, p[:, :2] / 2, COPPER * 1.05, np.concatenate([np.stack([i, i + 1, i + 50], 1), np.stack([i, i + 50, i + 49], 1)]), np.clip(.30 + .8 * (vn3(p * 2.1) - .5), 0, 1))
    m.put('copper', o + np.array([(1.33, -.17, .015), (2.55, 0, .015), (1.33, .17, .015)]), UP, [(0, 0), (.5, 0), (0, .2)], COPPER, [(0, 1, 2)], .2); m.write('SM_FoundryGate', 20, 1.6, 0.)
    # cloth. Dyed the relays' turquoise, the one cool colour on this side of the yard. It wears the meadow's plant material, whose alpha is wind
    m = Kit()
    for y, z, w, L, col, seed in ((-2.62, 4.75, .62, 2.6, (.13, .47, .47), 1), (2.55, 4.05, .46, 1.8, (.75, .30, .16), 2), (-1.25, 3.86, .22, 1.3, (.80, .64, .40), 3), (1.05, 3.98, .20, 1.05, (.13, .47, .47), 4), (1.45, 3.72, .16, .8, (.72, .25, .15), 5)):
        u, v = np.meshgrid(np.linspace(-.5, .5, 9), np.linspace(0, 1, 26)); tail = np.where(v > .8, np.abs(u) * 0, 0); wd = w * (1 - .12 * v); px = x + .30 + .16 * np.sin(v * 5 + seed) * v + .10 * np.sin(u * 7 + seed + v * 3); p = np.stack([px, y + u * wd + .10 * v * math.sin(seed), z - v * L * (1 - .10 * np.abs(u) * (v > .9))], -1); i = np.arange(26 * 9).reshape(26, 9); q = np.stack([i[:-1, :-1], i[:-1, 1:], i[1:, 1:], i[1:, :-1]], -1); frayed = (np.arange(25)[:, None] >= 22) & (g.random((1, 8)) > .55); q = q[~np.broadcast_to(frayed, q.shape[:2])]
        t = np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]]); pp = p.reshape(-1, 3); n = normals(pp, t); n *= np.sign(n[:, :1] + 1e-9); uu, vv = u.ravel(), v.ravel(); c = np.broadcast_to(np.array(col), pp.shape).copy(); band = (np.abs(vv - .10) < .03) | (np.abs(vv - .17) < .012) | (np.abs(vv - .78) < .03) | ((np.abs(vv - .46) < .17) & (np.abs(np.hypot(uu * wd.ravel() / .36, (vv - .46) * L / .36) - .62) < .17)) & (w > .4); c[band] = (.86, .76, .58); c *= (.86 + .2 * vn3(pp * 3) - .12 * (np.abs(uu) > .44))[:, None]; m.put('plant', pp, n, (0, 0), c, t, np.clip(vv, 0, 1) ** 1.5 * .55)
    m.write('SM_FoundryCloth')

# ------------------------------------------------------------------------------------------- ruins round the court, and what lies in its floor
RUINS = [ # bearing, distance, length, top heights along it, half thickness, arches
    (-70.5, 31.0, 9.0, (2.5, 3.1, 4.6, 5.2, 3.4), .62, ()), (-54.5, 30.9, 8.4, (4.0, 7.4, 8.2, 7.6, 5.0), .70, ((.3, 3.6, 1.5, .55),)), (-84.5, 31.3, 7.0, (2.2, 2.6, 2.4, 3.3, 2.5), .60, ()),
    (64.5, 31.1, 7.4, (3.2, 5.4, 6.0, 4.0, 2.6), .66, ()), (88, 31.6, 8.2, (2.4, 2.9, 2.3, 2.8, 2.2), .60, ()), (-154.5, 31.2, 6.4, (2.3, 3.2, 3.8, 3.0, 2.4), .6, ())]
def ruins():
    m = Kit(); g = np.random.default_rng(3)
    for i, (b, r, L, tops, D, arches) in enumerate(RUINS): H, _ = wall(-L / 2, L / 2, -.6, max(tops) + .4, D, 20 + i, .86, 1.95, ragged(i, lambda u: float(np.interp(u / L + .5, np.linspace(0, 1, 5), tops)), 1.1, .35), 0, arches); m.stones(place(H, (r * math.cos(math.radians(b)), r * math.sin(math.radians(b)), 0), b), lambda P, n, t: brick(P, n, t), .065, .028, .5, 30 + i, .012, pack=1)
    m.write('SM_FoundryRuins', 16, 2., 0.)
    # paving: a causeway on the line from the gate to the furnace, coming and going under the dust, and an apron along the stage. Tops stay within 1.5 cm of level
    m = Kit(); B = []; x = -24.4; n2 = lambda x, y: fbm3(np.array([[x * .11, y * .16, 4.4]]), 3)[0]
    while x < 29:
        w = g.uniform(.95, 1.5); y = -2.9 + g.uniform(-.3, .3); mid = -.5 * math.sin((x + 24) * .11)
        while y < 2.7:
            l = g.uniform(.9, 1.9); cx, cy = x + w / 2, y + l / 2 + mid; cover = n2(cx, cy) + .09 * (abs(y + l / 2) / 2.9) ** 2 + .07 * math.exp(-((cx - 2) / 8) ** 2)
            if cover < .605 and math.hypot(cx, cy) < 28.4 and math.hypot(cx + 27, cy) > 3.1: z = g.uniform(.007, .014) - max(0, cover - .52) * .10; tl = g.normal(0, .004, 2); B.append([(px, py + mid, z + (px - cx) * tl[0] + (py + mid - cy) * tl[1] if h else -.3) for px in (x + .012, x + w - .012) for py in (y + .012, y + l - .012) for h in (0, 1)])
            y += l
        x += w
    for a in np.arange(-60, 60, 2.9):
        for k, (r0, r1) in enumerate(((28.1, 29.4), (26.7, 28.05), (25.5, 26.65))):
            if g.random() < (.10, .34, .66)[k]: continue
            a0, a1 = math.radians(a + .05 + k), math.radians(a + 2.85 + k); z = g.uniform(.006, .014) - .003 * k; s = stage_edge(a) - 29.75; B.append([((r + s) * math.cos(t), (r + s) * math.sin(t), h) for r in (r0, r1) for t in (a0, a1) for h in (-.3, z)])
    B = np.array(B); m.stones(B, lambda P, n, t: mix(mix(mix(brick(P, n, t * .7 + .1), CREAM * (.80, .79, .80), .40), (.67, .50, .375), .22 + .25 * vn3(P * .8)), (.27, .20, .18), smooth(21, 29, P[:, 0] + 2 * vn3(P * .5)) * .5), .028, .0025, .45, 15)
    # cart rails: two iron-dark copper strips from the apron towards the middle, breaking off, with a few sleepers showing
    for y in (-.85, .85):
        for a, b in ((28.7, 24.6), (24.5, 20.5), (20.3, 16.9)): m.beam((a, y + .0, -.045), (b, y + g.normal(0, .03), -.047), .13, .12, (0, 1, 0), IRON * 1.1, mat='copper', alpha=.22)
    for x in np.arange(17.3, 28.6, 1.15): m.beam((x, -1.35 + g.uniform(-.1, .1), -.088 + g.uniform(-.006, .004)), (x + g.uniform(-.1, .1), 1.35, -.088), .34, .18, (1, 0, 0), WOOD * .62)
    # a buried gear, its rim just proud of the dust, and a cracked quern beside the left track
    for c, r, teeth, mat in (((9.5, -15.5), 2.0, 22, 'copper'), ((-7.5, 15.8), 1.5, 16, 'copper')):
        a = np.linspace(0, 2 * np.pi, teeth * 4 + 1); sq = np.where((np.arange(len(a)) // 2) % 2 == 0, 1., .90); hz = .012 - .020 * (1 + np.cos(a - 1.9)) * .5; ro, ri = r * sq, r * .74; p = np.concatenate([np.stack([c[0] + np.cos(a) * q, c[1] + np.sin(a) * q, hz], -1) for q in (ro, np.full_like(a, ri))]); i = np.arange(len(a) - 1); k = len(a); m.put(mat, p, UP, p[:, :2] / 2, COPPER * .9, np.concatenate([np.stack([i, i + 1, i + k + 1], 1), np.stack([i, i + k + 1, i + k], 1)]), np.clip(.5 + .7 * (vn3(p * 1.7) - .5), 0, 1))
        for q in range(5): t = q * 1.2566 + .3; d = np.array((math.cos(t), math.sin(t), 0)); m.beam(np.array((*c, -.045)) + d * .3, np.array((*c, -.050)) + d * r * .78, .22, .11, np.cross(d, UP), COPPER * .85, mat='copper', alpha=.55)
    for q in m.parts: q[1][:, 2] = np.where(q[1][:, 2] > .012, .012 + (q[1][:, 2] - .012) * .4, q[1][:, 2]) # nothing for a foot to sink into
    m.write('SM_FoundryPaving', 8, .5)

# ------------------------------------------------------------------------------------------- loose rock and growth, placed many times by foundry_place.py
def rocks():
    for name, seed, cuts, size, res, rough, kw in (('SM_FoundryRockA', 3, 12, (150, 118, 118), 40, .035, dict(strata=34)), ('SM_FoundryRockB', 14, 9, (176, 128, 74), 40, .035, dict(strata=22)), ('SM_FoundryRockC', 27, 14, (70, 58, 44), 20, .05, dict(strata=17))):
        L = R.lump(seed, cuts, np.array(size), res, rough, moss=0, **kw); m = Kit(); z0 = -size[2] * .62
        for _, p, n, uv, c, t in L.parts:
            p = p / 100; l = p[:, 2] * 2.6 + 1.1 * vn3(p * .8 + seed); col = mix(mix(np.broadcast_to(TERRA, p.shape), SALMON, smooth(.4, .6, vn3(np.stack([0 * l, 0 * l, l], -1) + seed))), MAROON * 1.15, smooth(.62, .8, vn3(np.stack([0 * l, 0 * l, l * 1.7], -1) + 9)) * .8); col = mix(col, SAND, smooth(.5, .88, n[:, 2]) * .6); m.put('rock', p, n, uv, col * (.94 + .12 * vn3(p * 3))[:, None], t)
        m.write(name, 20, .9, z0 / 100)
    g = np.random.default_rng(8); m = Kit(); B = [] # a spill of dressed stone
    for i in range(34): q, _ = np.linalg.qr(np.eye(3) + g.normal(0, .45, (3, 3))); q *= np.sign(np.diag(q)); r = 1.9 * math.sqrt(g.random()); a = g.random() * 6.283; c = np.array((r * math.cos(a), r * math.sin(a), .1 + 1.0 * (1 - r / 1.9) * g.random() ** .6)); h = np.array((g.uniform(.35, .7), g.uniform(.25, .42), g.uniform(.18, .3))); B.append([c + q.T @ (h * e) for e in R.CORNER * 2 - 1])
    m.stones(B, lambda P, n, t: brick(P, n, t), .045, .02, .5, 2); m.write('SM_FoundrySpill', 20, 1.1, 0.)
def plants():
    def blades(m, g, n, h, spread, w, root, tips, bend=(.2, .8), segs=3, sway=1.):
        for i in range(n): r, a = spread * math.sqrt(g.random()), g.random() * 6.283; c = np.array(tips[g.integers(len(tips))]) * g.uniform(.9, 1.08); R.blade(m, g, (math.cos(a) * r, math.sin(a) * r, -1), a + g.normal(0, .6), h * g.uniform(.5, 1.1), g.uniform(*bend), w * g.uniform(.8, 1.2), root, c, segs)
    def weed(lod): # rabbitbrush: a dome of fine grey-green stems, each ending in a flat yellow head
        g = np.random.default_rng(41); m = R.Mesh(); n = (46, 20, 9)[lod]; k = (1., 1.7, 2.6)[lod]
        for i in range(n):
            a = i * 2.39996; f = math.sqrt((i + .5) / n); tilt = f * 1.02 + g.normal(0, .07); H = 52 * (1 - .28 * f) * g.uniform(.84, 1.12); d = np.array((math.cos(a) * math.sin(tilt), math.sin(a) * math.sin(tilt), math.cos(tilt))); b = np.array((math.cos(a), math.sin(a), 0)) * 7 * f; top = b + d * H; R.stalk(m, b, top, .34 * k, (.30, .25, .17), (.50, .51, .31), 0, .6)
            for j in range((5, 3, 1)[lod]): q = .35 + .6 * g.random(); R.blade(m, g, b + d * H * q, a + g.normal(0, 1.1), 11 * g.uniform(.7, 1.2), g.uniform(.3, .9), .6 * k, (.37, .39, .25), (.57, .57, .34), 1)
            c = np.array((.86, .655, .185)) * g.uniform(.84, 1.08); R.fan(m, top, unit(d + R.UP * .8), 5.0 * g.uniform(.8, 1.25) * (1 if lod < 2 else 1.5), c, (7, 5, 4)[lod], c * .74, .22, .7, notch=.25 if lod == 0 else 0)
            if lod == 0:
                for j in range(2): e = top + g.normal(0, 3.4, 3) * (1, 1, .5); R.fan(m, e, unit(d + g.normal(0, .3, 3) + R.UP * .8), 2.9, c * 1.05, 5, c * .8, .25, .7)
        return m
    def straw(lod): g = np.random.default_rng(42); m = R.Mesh(); blades(m, g, (30, 13, 6)[lod], 44, 11, (.55, 1.1, 2.3)[lod], (.44, .33, .19), [(.80, .665, .39), (.74, .59, .33), (.69, .57, .34)], (.25, .95), (3, 2, 1)[lod]); return m
    def bloom(lod): # a desert sage: silver rosette, purple spires with the flowers in whorls
        g = np.random.default_rng(43); m = R.Mesh(); n = (9, 6, 4)[lod]; blades(m, g, (22, 10, 5)[lod], 17, 9, (1.5, 2.3, 3.6)[lod], (.33, .36, .27), [(.56, .60, .47), (.50, .56, .42)], (.6, 1.4), 2 if lod < 2 else 1)
        for i in range(n):
            a = i * 2.4 + g.random() * .5; r = 8 * math.sqrt((i + .3) / n); b = np.array((math.cos(a) * r, math.sin(a) * r, 0)); H = 47 * g.uniform(.72, 1.15); top = b + np.array((math.cos(a), math.sin(a), 0)) * H * .24 + R.UP * H; R.stalk(m, b, top, .38 * (1, 1.5, 2)[lod], (.33, .34, .25), (.46, .33, .46), 0, 1); W = (9, 5, 3)[lod]
            for j in range(W):
                q = .38 + .62 * j / W; p = b + (top - b) * q; s = (4.6 * (1 - q) ** .55 + 1.3) * (1, 1.35, 1.9)[lod]; col = lerp(np.array((.60, .33, .74)), np.array((.42, .22, .58)), (q - .38) / .62) * g.uniform(.9, 1.1); e = (5, 4, 3)[lod]
                for w in range(e): an = w * 6.283 / e + j * .7; o = unit(np.array((math.cos(an), math.sin(an), .35))); sd = unit(np.cross(o, R.UP)); tip = p + o * s; m.add('plant', [p, p + o * s * .55 + sd * s * .36, tip - R.UP * s * .15, p + o * s * .55 - sd * s * .36], unit(o + R.UP), (0, 0), [(*(col * .68), q), (*col, q), (*(col * 1.22), q), (*col, q)], [(0, 1, 2), (0, 2, 3)])
        return m
    def cushion(lod): # low purple mat that roots in joints
        g = np.random.default_rng(44); m = R.Mesh(); n = (60, 26, 11)[lod]
        for i in range(n): a = i * 2.39996; f = math.sqrt((i + .5) / n); p = np.array((math.cos(a) * 19 * f, math.sin(a) * 15 * f, 8.5 * (1 - f * f) + g.uniform(-.8, 1.4))); up = unit(np.array((math.cos(a) * f, math.sin(a) * f, .9))); fl = g.random() > .28; c = np.array((.655, .36, .74) if fl else (.44, .48, .32)) * g.uniform(.85, 1.12); R.fan(m, p, up, g.uniform(2.3, 3.3) * (1, 1.5, 2.3)[lod], c, (6, 5, 4)[lod], (.90, .78, .42) if fl and lod == 0 else c * .7, .2, .12, notch=.22 if lod == 0 else 0)
        return m
    def yucca(lod): # a tight blue-grey rosette, the one broad leaf here
        g = np.random.default_rng(45); m = R.Mesh(); n = (44, 24, 12)[lod]
        for i in range(n): a = i * 2.39996; f = i / n; R.blade(m, g, (math.cos(a) * 3, math.sin(a) * 3, 1), a, 58 * (.62 + .4 * (1 - abs(f - .45))), 1.5 * (1 - f) + .14, (2.1, 2.9, 4.2)[lod], (.36, .38, .27), np.array((.55, .60, .46)) if f > .22 else np.array((.66, .53, .34)), 2 if lod < 2 else 1)
        return m
    for name, f in dict(Weed=weed, Straw=straw, Bloom=bloom, Cushion=cushion, Yucca=yucca).items():
        for lod in range(3): f(lod).save('SM_Foundry' + name, lod)

GROUPS = dict(tex=tex, court=court, land=ground, cliffs=cliffs, far=far, hall=hall, bellows=bellow_pair, pipes=pipes, gate=gate, ruins=ruins, rocks=rocks, plants=plants)
if __name__ == '__main__':
    want = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    for k in want or [g for g in GROUPS if g != 'court']: GROUPS[k](); say(k)
