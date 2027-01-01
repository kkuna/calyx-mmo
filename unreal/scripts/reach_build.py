"""Builds every original mesh and texture for the Emerald Reach. No outside inputs.

blender --background --factory-startup --python-exit-code 1 --python scripts/reach_build.py -- [tex_stone tex_earth tex_turf tex_bark tex_leaf stone rocks land plants trees]

Groups are independent, so they can run side by side. Output: assets/reach/mesh/*.reach (one file per
LOD) and assets/reach/tex/*.png. Units are centimetres in Unreal axes: X forward, Y right, Z up.
Triangles are wound anticlockwise as if the axes were right handed; the importer flips them.
"""
import math, os, struct, sys, time
import numpy as np
HERE = os.path.dirname(os.path.abspath(__file__)); ART = os.path.join(os.path.dirname(HERE), 'assets', 'reach')
MESH, TEX, LAY = (os.path.join(ART, d) for d in ('mesh', 'tex', 'layout'))
for d in (MESH, TEX): os.makedirs(d, exist_ok=True)
T0 = time.time()

def smooth(a, b, x): t = np.clip((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)
def unit(v): return v / np.maximum(np.linalg.norm(v, axis=-1, keepdims=True), 1e-9)
def lerp(a, b, t): return a + (b - a) * t

# ------------------------------------------------------------------------------------------- mesh store
class Mesh:
    """Parts are (pos, normal, uv, colour, tris, material). Colour is what the shader reads, 0..1."""
    def __init__(s): s.parts = []
    def add(s, mat, p, n, uv, c, t):
        p = np.asarray(p, float).reshape(-1, 3); k = len(p); c = np.broadcast_to(np.asarray(c, float), (k, 4))
        s.parts.append((mat, p, np.broadcast_to(np.asarray(n, float), (k, 3)), np.broadcast_to(np.asarray(uv, float), (k, 2)), c, np.asarray(t, int).reshape(-1, 3)))
    def merged(s):
        mats = list(dict.fromkeys(p[0] for p in s.parts)); out = []
        for m in mats:
            ps = [p for p in s.parts if p[0] == m]; off = np.cumsum([0] + [len(p[1]) for p in ps[:-1]])
            out.append([m] + [np.concatenate([p[i] for p in ps]) for i in (1, 2, 3, 4)] + [np.concatenate([p[5] + o for p, o in zip(ps, off)])])
        return out
    def save(s, name, lod=0):
        secs = s.merged(); nt = sum(len(x[5]) for x in secs); nv = sum(len(x[1]) for x in secs)
        with open(os.path.join(MESH, f'{name}.lod{lod}.reach'), 'wb') as f:
            f.write(struct.pack('<4sI', b'RCH1', len(secs)))
            for m, p, n, uv, c, t in secs:
                a, b, d = (p[t[:, i]] for i in range(3)); ok = np.linalg.norm(np.cross(b - a, d - a), axis=1) > 1e-4; u, t = np.unique(t[ok], return_inverse=True); t = t.reshape(-1, 3); p, n, uv, c = p[u], n[u], uv[u], c[u]
                assert np.isfinite(p).all() and np.isfinite(n).all() and np.isfinite(uv).all(), name
                f.write(struct.pack('<16sII', m.encode(), len(p), len(t)))
                for x in (p, unit(n), uv, np.clip(c, 0, 1)): f.write(np.ascontiguousarray(x, '<f4').tobytes())
                f.write(np.ascontiguousarray(t, '<u4').tobytes())
        allp = np.concatenate([x[1] for x in secs]); print(f'{name}.lod{lod}: {nv} verts {nt} tris  {allp.min(0).round()} {allp.max(0).round()}  {time.time()-T0:.1f}s', flush=True)

def occlusion(m, rays=20, reach=130, floor=None, sel=None):
    """Ray-cast shade per vertex. Joints, soffits and the foot of a pile go dark."""
    from mathutils.bvhtree import BVHTree
    from mathutils import Vector
    vs, ts, o = [], [], 0
    for _, p, n, uv, c, t in m.parts: vs.append(p); ts.append(t + o); o += len(p)
    V, T = np.concatenate(vs), np.concatenate(ts)
    if floor is not None:
        k = len(V); b = 2000; V = np.concatenate([V, [(-b, -b, floor), (b, -b, floor), (b, b, floor), (-b, b, floor)]]); T = np.concatenate([T, [(k, k+1, k+2), (k, k+2, k+3)]])
    tree = BVHTree.FromPolygons(V.tolist(), T.tolist()); g = np.random.default_rng(4); D = unit(g.normal(size=(rays, 3)))
    for i, (mat, p, n, uv, c, t) in enumerate(m.parts):
        n = unit(n); c = np.array(c); d = unit(n[:, None] * 1.05 + D[None]); q = p + n * 1.2; hit = np.zeros(len(p))
        for k in range(len(p)):
            o_ = Vector(q[k])
            for r in d[k]:
                h = tree.ray_cast(o_, Vector(r), reach)
                if h[0] is not None: hit[k] += 1 - h[3] / reach
        c[:, 0] *= 1 - 0.88 * hit / rays; m.parts[i] = (mat, p, n, uv, c, t)

# ------------------------------------------------------------------------------------------- textures
def fft_noise(g, n, size, aniso=1.0):
    f = np.fft.fftfreq(n); k = np.exp(-2 * np.pi ** 2 * ((f[None] * size * aniso) ** 2 + (f[:, None] * size) ** 2))
    x = np.fft.ifft2(np.fft.fft2(g.standard_normal((n, n))) * k).real; return (x - x.mean()) / (x.std() + 1e-9)
def fractal(g, n, size, octaves=5, gain=0.55): return sum(gain ** i * fft_noise(g, n, size / 2 ** i) for i in range(octaves)) / sum(gain ** (2 * i) for i in range(octaves)) ** .5
def cells(g, n, count):
    """Tiling Worley: distance to the nearest and second nearest point, and the nearest point's number."""
    p = g.random((count, 2)) * n; y, x = np.mgrid[0:n, 0:n] + .5; d1 = np.full((n, n), 1e9); d2 = d1.copy(); who = np.zeros((n, n), int)
    for i, (a, b) in enumerate(p):
        dx, dy = np.abs(x - a), np.abs(y - b); d = np.hypot(np.minimum(dx, n - dx), np.minimum(dy, n - dy)); c = d < d1
        d2 = np.where(c, d1, np.minimum(d2, d)); who[c] = i; d1 = np.where(c, d, d1)
    return d1, d2, who
def normal_map(h, strength):
    dx = (np.roll(h, -1, 1) - np.roll(h, 1, 1)) * strength; dy = (np.roll(h, -1, 0) - np.roll(h, 1, 0)) * strength
    return unit(np.stack([-dx, -dy, np.ones_like(h)], -1)) * .5 + .5  # green down, as Unreal expects
def png(name, rgb, alpha=None):
    import bpy
    h, w = rgb.shape[:2]; a = np.ones((h, w, 1)) if alpha is None else alpha[..., None]; px = np.concatenate([rgb, a], -1)[::-1]
    im = bpy.data.images.new(name, w, h, alpha=True, float_buffer=False); im.colorspace_settings.name = 'Non-Color'; im.alpha_mode = 'CHANNEL_PACKED'
    im.pixels.foreach_set(np.clip(px, 0, 1).astype('f4').ravel()); im.filepath_raw = os.path.join(TEX, name + '.png'); im.file_format = 'PNG'; im.save(); print(name, f'{time.time()-T0:.1f}s', flush=True)
def mix(a, b, t): return np.asarray(a) * (1 - t[..., None]) + np.asarray(b) * t[..., None]

N = 1024
def tex_stone():
    g = np.random.default_rng(1) # dressed limestone: bedding, pits, tool scars, two lichens. 1 tile = 2 m
    bed = fft_noise(g, N, 9, 7); big = fractal(g, N, 90); mid = fractal(g, N, 26); fine = fractal(g, N, 5, 3); d1, d2, who = cells(g, N, 420)
    pits = smooth(8, 1, d1 * (.55 + 1.3 * g.random(420)[who]) + 1.6 * fine) * (g.random(420)[who] > .62); tool = np.sin((np.mgrid[0:N, 0:N][0] * .62 + np.mgrid[0:N, 0:N][1] * .62) * 2 * np.pi * 41 / N + mid * 1.2) * smooth(.1, 1.1, big)
    h = .9 * mid + .35 * fine + .35 * bed + .25 * tool - 2.2 * pits
    c = mix((.60, .565, .485), (.47, .445, .39), smooth(-1.2, 1.4, big)); c = mix(c, (.69, .65, .565), smooth(.5, 2, mid) * .6); c = mix(c, (.55, .46, .345), smooth(.7, 2.1, bed + big * .6) * .55)
    c = mix(c, (.30, .285, .25), np.clip(pits * .7 + smooth(-1, -2.4, h) * .5, 0, 1)); li = smooth(.95, 1.25, fractal(g, N, 34, 5, .7)); c = mix(c, (.70, .70, .60), li * .55); li2 = smooth(1.45, 1.7, fractal(g, N, 22, 5, .7)); c = mix(c, (.66, .53, .22), li2 * .6)
    c *= (1 + .045 * fine)[..., None]; png('T_ReachStone_D', c, np.clip(.84 - .06 * mid + .08 * pits, 0, 1)); png('T_ReachStone_N', normal_map(h, .55))

def tex_earth():
    g = np.random.default_rng(2) # earth: fine soil, gravel, straw. 1 tile = 2.5 m
    big, mid, fine = fractal(g, N, 110), fractal(g, N, 18), fractal(g, N, 3, 3); d1, d2, who = cells(g, N, 1500); r = 3 + 9 * g.random(1500) ** 3; on = g.random(1500) > .5
    dome = np.sqrt(np.clip(1 - (d1 / r[who]) ** 2, 0, 1)) * on[who]; h = .6 * mid + .35 * fine + .5 * big + 2.1 * dome
    c = mix((.41, .315, .215), (.55, .445, .32), smooth(-1.5, 1.5, big + mid * .4)); c = mix(c, (.31, .235, .165), smooth(.4, 1.8, -mid) * .6); tone = g.random(1500)[who]; c = mix(c, np.stack([.50 + .16 * tone, .47 + .15 * tone, .42 + .14 * tone], -1), smooth(.15, .5, dome))
    y, x = np.mgrid[0:N, 0:N]
    for i in range(520): # dry stems and bits of leaf
        a, L, w = g.random() * np.pi, 8 + 26 * g.random(), .8 + 1.1 * g.random(); cx, cy = g.random(2) * N; b = int(L + 4); ys, xs = np.mgrid[-b:b, -b:b]; u, v = xs * np.cos(a) + ys * np.sin(a), -xs * np.sin(a) + ys * np.cos(a) + .012 * (xs * np.cos(a) + ys * np.sin(a)) ** 2
        m = smooth(w + .8, w - .4, np.abs(v)) * smooth(L, L - 3, np.abs(u)); iy, ix = (ys + int(cy)) % N, (xs + int(cx)) % N; col = np.array([(.68, .58, .38), (.60, .47, .27), (.48, .38, .22)][i % 3]); c[iy, ix] = c[iy, ix] * (1 - m[..., None]) + col * m[..., None]; h[iy, ix] += m * .9
    c *= (1 + .05 * fine)[..., None]; png('T_ReachEarth_D', c, np.clip(.93 - .14 * dome, 0, 1)); png('T_ReachEarth_N', normal_map(h, .5))

def tex_turf():
    g = np.random.default_rng(3) # turf seen between the clumps: layered short blades over thatch
    c = np.broadcast_to(np.array((.16, .17, .08)), (N, N, 3)).copy(); h = fractal(g, N, 30) * .3
    for i in range(15000):
        a, L, w = g.random() * 2 * np.pi, 9 + 18 * g.random(), .9 + .9 * g.random(); cx, cy = g.integers(0, N, 2); b = int(L / 2 + 3); ys, xs = np.mgrid[-b:b, -b:b]; u, v = xs * np.cos(a) + ys * np.sin(a), -xs * np.sin(a) + ys * np.cos(a)
        m = (smooth(w + .7, w - .3, np.abs(v)) * smooth(L / 2, L / 2 - 3, np.abs(u)))[..., None]; q = i / 15000; dry = g.random() < .22; col = np.array((.52, .46, .24) if dry else (.30 + .10 * g.random(), .37 + .09 * g.random(), .13)) * (.45 + .6 * q) * (.85 + .3 * (u[..., None] / L + .5))
        iy, ix = (ys + cy) % N, (xs + cx) % N; c[iy, ix] = c[iy, ix] * (1 - m) + col * m; h[iy, ix] = lerp(h[iy, ix], 2.4 * q, m[..., 0])
    png('T_ReachTurf_D', c, np.full((N, N), .9)); png('T_ReachTurf_N', normal_map(h, .4))

def tex_bark():
    g = np.random.default_rng(5) # bark: split ridges. U wraps the trunk
    w = fft_noise(g, N, 30); y, x = np.mgrid[0:N, 0:N]; ridge = sum(a * np.abs(np.transpose(fft_noise(g, N, s, 5.5))) for s, a in ((7, 1), (3.5, .6))); ridge = ridge / ridge.std(); fine = fractal(g, N, 4, 3); h = np.minimum(ridge, 1.7) * 1.3 + fine * .25
    c = mix((.15, .125, .10), (.44, .385, .315), smooth(.2, 1.9, h)); c = mix(c, (.40, .44, .30), smooth(.9, 1.9, w) * .5); png('T_ReachBark_D', c * (1 + .06 * fine)[..., None], np.full((N, N), .9)); png('T_ReachBark_N', normal_map(h, 1.0))

    g = np.random.default_rng(6) # R broad, G medium, B fine, A streaks for falling water
    M = 512; ch = [smooth(-2, 2, fractal(g, M, s, 4)) for s in (70, 24, 7)]; st = smooth(-.3, 1.9, fft_noise(g, M, 3, 1) * 0 + np.transpose(fft_noise(g, M, 2.2, 26)) * .8 + np.transpose(fft_noise(g, M, 8, 9)) * .7); png('T_ReachMacro', np.stack(ch, -1), st)
    rip = fractal(g, M, 26, 4, .5); png('T_ReachRipple_N', normal_map(rip, 1.5))

def leaf(D, Nn, A, Z, cx, cy, ang, L, W, col, z, serr=0.0, droop=.35, point=1.3):
    """Paints one leaf into an atlas cell, nearest on top, with its own curl and midrib."""
    b = int(L + 3); x0, x1, y0, y1 = max(0, int(cx) - b), min(D.shape[1], int(cx) + b), max(0, int(cy) - b), min(D.shape[0], int(cy) + b)
    if x1 <= x0 or y1 <= y0: return
    ys, xs = np.mgrid[y0:y1, x0:x1] + .5; dx, dy = xs - cx, ys - cy; ca, sa = math.cos(ang), math.sin(ang); u, v = (dx * ca + dy * sa) / L, (-dx * sa + dy * ca)
    t = np.clip(u, 0, 1); half = W * (np.sin(np.pi * t ** .8) ** .8) * (1 - .25 * t ** point) * (1 + serr * np.sin(t * 46)); m = (u > 0) & (u < 1) & (np.abs(v) < half); m &= z > Z[y0:y1, x0:x1]
    if not m.any(): return
    s = np.clip(v / np.maximum(half, .5), -1, 1); rib = np.exp(-(v / 1.5) ** 2) + .45 * np.exp(-((np.abs(s) * .55 - (t * 7 % 1)) / .09) ** 2) * (t < .9)
    shade = (.80 + .22 * t - .14 * np.abs(s) + .07 * np.sign(v))[..., None]; c = np.array(col) * shade; c = c + np.array((.11, .12, .05)) * np.clip(rib, 0, 1)[..., None] * .75
    nx, ny = -np.sign(v) * .28 - s * .25, (t - .4) * droop; n = np.stack([ny * ca - nx * sa, ny * sa + nx * ca, np.ones_like(t)], -1); n = unit(n)
    D[y0:y1, x0:x1][m] = c[m]; Nn[y0:y1, x0:x1][m] = n[m]; A[y0:y1, x0:x1][m] = 1; Z[y0:y1, x0:x1][m] = z
def stem(D, Nn, A, Z, p, w0, w1, col, z):
    for (ax, ay), (bx, by), i in zip(p[:-1], p[1:], range(len(p))):
        n = int(math.hypot(bx - ax, by - ay)) + 1; w = lerp(w0, w1, i / max(1, len(p) - 2))
        for k in range(n):
            x, y = lerp(ax, bx, k / n), lerp(ay, by, k / n); r = int(w + 2); ys, xs = np.mgrid[int(y) - r:int(y) + r, int(x) - r:int(x) + r]; ok = (np.hypot(xs - x, ys - y) < w) & (ys >= 0) & (xs >= 0) & (ys < D.shape[0]) & (xs < D.shape[1]); D[ys[ok], xs[ok]] = col; A[ys[ok], xs[ok]] = 1; Nn[ys[ok], xs[ok]] = (0, 0, 1); Z[ys[ok], xs[ok]] = z
def tex_leaf():
    """2048 atlas of four sprigs, each growing up from the middle of its cell's bottom edge: oak, pine, ivy, hazel."""
    S = 1024; cells_ = []
    for kind in range(4):
        g = np.random.default_rng(20 + kind); D = np.zeros((S, S, 3)); n = np.zeros((S, S, 3)); n[..., 2] = 1; A = np.zeros((S, S)); Z = np.full((S, S), -1.)
        def up(x, y): return x, S - y
        if kind in (0, 3): # twigs fanning from a stem, leaves all along them
            tips = []
            for i in range(11 if kind == 0 else 8):
                t = .12 + .8 * i / 10; side = 1 if i % 2 else -1; L = (430 if kind == 0 else 400) * (1 - .55 * t) * g.uniform(.85, 1.1); a = math.pi / 2 - side * g.uniform(.62, 1.05) * (1 - .35 * t); bx, by = S / 2 + 18 * math.sin(t * 5), 20 + 820 * t
                pts = [(bx + math.cos(a) * L * q, by + math.sin(a) * L * q + 20 * q * q) for q in np.linspace(0, 1, 5)]; stem(D, n, A, Z, [up(*q) for q in pts], 5, 2, (.28, .22, .14), .05 * i); tips.append((pts, a))
            stem(D, n, A, Z, [up(S / 2 + 18 * math.sin(q * 5), 880 * q) for q in np.linspace(0, 1, 9)], 8, 3, (.28, .22, .14), .6); tips.append(([(S / 2 + 18 * math.sin(q * 5), 880 * q) for q in np.linspace(.3, 1, 5)], math.pi / 2))
            for pts, a in tips:
                for k in range(24 if kind == 0 else 11):
                    q = (k + g.random()) / (24 if kind == 0 else 11); j = min(3, int(q * 4)); fx, fy = (lerp(pts[j][m], pts[j + 1][m], q * 4 - j) for m in (0, 1)); al = a + (1 if k % 2 else -1) * g.uniform(.35, 1.15) * (1.1 - .6 * q); L = g.uniform(74, 112) * (.62 if kind == 0 else 1.1); hue = g.random()
                    col = np.array((.26, .335, .11)) * (1 - hue) + np.array((.42, .45, .16)) * hue if kind == 0 else np.array((.235, .375, .12)) * (1 - hue) + np.array((.40, .50, .17)) * hue
                    leaf(D, n, A, Z, *up(fx, fy), -al, L, L * (.31 if kind == 0 else .37), col, g.random() + .1, .10 if kind == 0 else .05)
        elif kind == 1: # pine: side shoots with needles
            shoots = [((S / 2, 0), math.pi / 2, 900)] + [((S / 2, 90 + 74 * i), math.pi / 2 - (1 if i % 2 else -1) * g.uniform(.75, .98), 455 * (1 - .062 * i) * g.uniform(.9, 1.08)) for i in range(11)]
            for (bx, by), a, L in shoots:
                pts = [(bx + math.cos(a) * L * q, by + math.sin(a) * L * q + 26 * q * q) for q in np.linspace(0, 1, 5)]; stem(D, n, A, Z, [up(*q) for q in pts], 6, 3, (.30, .22, .14), .3)
                for k in range(int(L / 3.1)):
                    q = k / (L / 3.1); j = min(3, int(q * 4)); fx, fy = (lerp(pts[j][m], pts[j + 1][m], q * 4 - j) for m in (0, 1)); hue = g.random(); al = a + (1 if k % 2 else -1) * g.uniform(.35, .95)
                    leaf(D, n, A, Z, *up(fx, fy), -al, g.uniform(60, 92), 3.6, np.array((.155, .265, .125)) * (1 - hue) + np.array((.285, .385, .165)) * hue, g.random(), 0, .1)
        else: # ivy: lobed leaves layered like shingles
            for k in range(8):
                x = S * (.5 + .36 * math.sin(k * 2.4)); stem(D, n, A, Z, [up(lerp(S / 2, x, q) + 30 * math.sin(q * 7 + k), q * (900 - 40 * k)) for q in np.linspace(0, 1, 8)], 5, 2, (.27, .22, .14), 0)
            for k in range(125):
                fx, fy = S / 2 + (S * .43) * (g.random() * 2 - 1) * math.sin(math.pi * min(1, .25 + g.random() * .6)), 40 + 890 * g.random(); L = g.uniform(48, 84); z = 1 - fy / S + .3 * g.random(); hue = g.random(); col = np.array((.155, .27, .105)) * (1 - hue) + np.array((.30, .405, .15)) * hue; a0 = -math.pi / 2 + g.uniform(-.7, .7)
                for da, l in ((0, 1), (.85, .74), (-.85, .74), (1.75, .5), (-1.75, .5)): leaf(D, n, A, Z, *up(fx, fy), -(a0 + da), L * l, L * .25 * (1 if da == 0 else .9), col, z + (.001 if da == 0 else 0), 0)
        for _ in range(9): # bleed colour past the edge so mips do not pull in black
            e = A == 0 if _ == 0 else (D.sum(-1) == 0); R = sum(np.roll(D, s, ax) for s in (1, -1, 2, -2) for ax in (0, 1)); W = sum((np.roll(D, s, ax).sum(-1) > 0) * 1. for s in (1, -1, 2, -2) for ax in (0, 1)); e &= W > 0; D[e] = R[e] / W[e][:, None]
        D[D.sum(-1) == 0] = D[A > 0].mean(0); cells_.append((D, n * np.array((1, 1, 1)) * .5 + .5, A))
    tile = lambda i: np.concatenate([np.concatenate([cells_[0][i], cells_[1][i]], 1), np.concatenate([cells_[2][i], cells_[3][i]], 1)], 0)
    png('T_ReachLeaf_D', tile(0), tile(2)); png('T_ReachLeaf_N', tile(1))

# ------------------------------------------------------------------------------------------- masonry
CORNER = np.array([(i, j, k) for i in (0, 1) for j in (0, 1) for k in (0, 1)])
def _topology():
    """24 vertices: for each corner one per axis. Faces, edges and corners of a chamfered block."""
    idx = lambda c, a: (c[0] * 4 + c[1] * 2 + c[2]) * 3 + a; P = lambda c, a: np.array([(c[b] * 2 - 1) * (1 if b == a else .8) for b in range(3)]); tris = []
    def face(ids, pts):
        n = np.cross(pts[1] - pts[0], pts[2] - pts[0]); mid = sum(pts) / len(pts)
        if n @ mid < 0: ids = ids[::-1]
        for i in range(1, len(ids) - 1): tris.append((ids[0], ids[i], ids[i + 1]))
    for a in range(3):
        b, c = [x for x in range(3) if x != a]
        for s in (0, 1):
            cs = []
            for u, v in ((0, 0), (1, 0), (1, 1), (0, 1)): q = [0] * 3; q[a] = s; q[b] = u; q[c] = v; cs.append(tuple(q))
            face([idx(q, a) for q in cs], [P(q, a) for q in cs])
        for u in (0, 1):
            for v in (0, 1): # the chamfer along axis a
                lo = [0] * 3; lo[b] = u; lo[c] = v; hi = lo.copy(); hi[a] = 1; lo, hi = tuple(lo), tuple(hi); face([idx(lo, b), idx(lo, c), idx(hi, c), idx(hi, b)], [P(lo, b), P(lo, c), P(hi, c), P(hi, b)])
    for c in CORNER: face([idx(c, a) for a in range(3)], [P(c, a) for a in range(3)])
    return np.array(tris)
TOPO = _topology()
def blocks(m, H, chamfer, tone, moss, g, mat='stone', jitter=1.3, chip=.18, lean=0.0, skip=None):
    """H is (N, 8, 3): corners ordered x, y, z low to high. Each block gets its own wear."""
    H = np.array(H, float).reshape(-1, 8, 3); N = len(H)
    if not N: return
    mid = H.mean(1, keepdims=True); H = H + g.normal(0, jitter, H.shape) * .6 + g.normal(0, jitter, (N, 1, 3)) * np.array((.4, 1.3, .2))
    if lean: a = g.normal(0, lean, (N, 3)); R = H - mid; H = mid + R + np.cross(a[:, None], R)
    c = np.broadcast_to(np.asarray(chamfer, float), (N,))[:, None] * (.75 + .6 * g.random((N, 8))) * np.where(g.random((N, 8)) < chip, 2.6, 1)
    out = np.zeros((N, 8, 3, 3)); nor = np.zeros((N, 8, 3, 3)); G = H.reshape(N, 2, 2, 2, 3)
    for k, (i, j, l) in enumerate(CORNER):
        nb = [G[:, 1 - i, j, l], G[:, i, 1 - j, l], G[:, i, j, 1 - l]]; here = G[:, i, j, l]; d = [unit(q - here) * np.minimum(c[:, k:k + 1], np.linalg.norm(q - here, axis=-1, keepdims=True) * .42) for q in nb]
        for a in range(3):
            b, e = [x for x in range(3) if x != a]; out[:, k, a] = here + d[b] + d[e]; f = np.cross(nb[b] - here, nb[e] - here); s = np.sign((f * (here - nb[a])).sum(-1, keepdims=True)); nor[:, k, a] = unit(f * s)
    P = out.reshape(N, 24, 3); Q = nor.reshape(N, 24, 3)
    ax = np.abs(Q).argmax(-1); off = g.random((N, 1, 2)) * 3; uv = np.where((ax == 0)[..., None], P[..., [1, 2]], np.where((ax == 1)[..., None], P[..., [0, 2]], P[..., [0, 1]])) / 200 + off
    col = np.ones((N, 24, 4)); col[..., 1] = np.clip(np.asarray(moss(P)) * (.35 + .9 * np.clip(Q[..., 2], 0, 1)), 0, 1); col[..., 2] = np.broadcast_to(np.asarray(tone, float).reshape(-1, 1), (N, 24)); col[..., 3] = 0
    T = TOPO if skip is None else TOPO[~np.isin(TOPO, skip).all(1)]
    m.add(mat, P.reshape(-1, 3), Q.reshape(-1, 3), uv.reshape(-1, 2), col.reshape(-1, 4), (T[None] + (np.arange(N) * 24)[:, None, None]).reshape(-1, 3))
def box(x0, x1, y0, y1, z0, z1, x0t=None, x1t=None):
    x0t = x0 if x0t is None else x0t; x1t = x1 if x1t is None else x1t
    return [(x0, y0, z0), (x0t, y0, z1), (x0, y1, z0), (x0t, y1, z1), (x1, y0, z0), (x1t, y0, z1), (x1, y1, z0), (x1t, y1, z1)]
def quad(p, y0, y1):
    """Prism from four XZ corners: low-left, high-left, low-right, high-right."""
    (a, b, c, d) = p; return [(a[0], y0, a[1]), (b[0], y0, b[1]), (a[0], y1, a[1]), (b[0], y1, b[1]), (c[0], y0, c[1]), (d[0], y0, d[1]), (c[0], y1, c[1]), (d[0], y1, d[1])]

class Masonry:
    def __init__(s, seed, keep=None, holes=.012, moss=.5): s.g = np.random.default_rng(seed); s.m = Mesh(); s.keep = keep or (lambda x, z: np.ones_like(x, bool)); s.holes = holes; s.moss = moss; s.B = []; s.core = []
    def put(s, H, tone=None): s.B.append((H, s.g.normal(.5, .17) if tone is None else tone))
    def course(s, lo, hi, z0, z1, D, out=0.0, size=92):
        """One course between lo(z) and hi(z), front and back leaves meeting at a shifting seam."""
        seam = s.g.uniform(-.3, .3) * D
        for y0, y1, side in ((-D - out, seam, 0), (seam, D + out, 1)):
            a, b = min(lo(z0), lo(z1)), max(hi(z0), hi(z1)); n = max(1, round((b - a) / (size * s.g.uniform(.85, 1.15)))); e = a + (b - a) * np.cumsum(np.concatenate([[0], w := s.g.uniform(.65, 1.35, n)])) / w.sum()
            for x0, x1 in zip(e[:-1], e[1:]):
                l0, l1, r0, r1 = max(x0, lo(z0)), max(x0, lo(z1)), min(x1, hi(z0)), min(x1, hi(z1))
                if min(r0 - l0, r1 - l1) < 6: continue
                j = .9; s.put(box(l0 + j, r0 - j, y0, y1, z0 + j, z1 - j, l1 + j, r1 - j))
        s.core.append(box(lo(z0) + 7, hi(z0) - 7, -D + 7, D - 7, z0 - 1, z1 + 1, lo(z1) + 7, hi(z1) - 7))
    def rows(s, lo, hi, z0, z1, D, h=50, out=0.0, size=92):
        n = max(1, round((z1 - z0) / h)); e = z0 + (z1 - z0) * np.cumsum(np.concatenate([[0], w := s.g.uniform(.82, 1.2, n)])) / w.sum()
        for a, b in zip(e[:-1], e[1:]): s.course(lo, hi, a, b, D(.5 * (a + b)) if callable(D) else D, out, size)
    def ring(s, cx, cz, R, W, D, n, out=5.0, keep=lambda a: True):
        for i in range(n):
            a0, a1 = math.pi * i / n, math.pi * (i + 1) / n
            if not keep((a0 + a1) / 2): continue
            p = lambda r, a: (cx - math.cos(a) * r, cz + math.sin(a) * r); q = .8 / R; cuts = [-D - out, -D * s.g.uniform(.2, .45), D * s.g.uniform(.2, .45), D + out]; r1 = R + W * s.g.uniform(.94, 1.1)
            for y0, y1 in zip(cuts[:-1], cuts[1:]): s.put(quad([p(R, a0 + q), p(r1, a0 + q), p(R, a1 - q), p(r1, a1 - q)], y0 + .8, y1 - .8), s.g.normal(.6, .13))
    def finish(s, name, chamfer=3.2, base=0, rays=16, floor=None, jitter=1.2):
        H = np.array([b[0] for b in s.B], float); tone = np.array([b[1] for b in s.B]); c = H.mean(1); ok = s.keep(c[:, 0], c[:, 2]) & (s.g.random(len(H)) > s.holes); edge = ok & ~(s.keep(c[:, 0] + 75, c[:, 2] + 40) & s.keep(c[:, 0] - 75, c[:, 2] + 40))
        streak = lambda P: np.clip(s.moss * (.35 + .8 * smooth(base + 420, base, P[..., 2])) + .25 * np.sin(P[..., 0] * .013 + P[..., 2] * .003) * s.moss, 0, 1)
        blocks(s.m, H[ok & ~edge], chamfer, tone[ok & ~edge], streak, s.g, jitter=jitter); blocks(s.m, H[edge], chamfer * 1.5, tone[edge], streak, s.g, jitter=jitter * 2.2, chip=.5, lean=.05)
        K = np.array(s.core, float); k = K.mean(1); K = K[s.keep(k[:, 0], k[:, 2]) | np.zeros(len(K), bool)]
        if len(K):
            # the packed core behind the facing stones, clipped back wherever the facing has gone
            L = []
            for b in K:
                xs = np.arange(b[:, 0].min(), b[:, 0].max() + 1, 60.); z0, z1 = b[0, 2], b[1, 2]
                for x in xs:
                    lo0, lo1, hi0, hi1 = max(x, b[0, 0]), max(x, b[1, 0]), min(x + 60, b[4, 0]), min(x + 60, b[5, 0])
                    if min(hi0 - lo0, hi1 - lo1) > 2 and s.keep(np.array([x + 30 + 45, x + 30 - 45]), np.array([z1 + 30] * 2)).all(): L.append(box(lo0, hi0, b[0, 1], b[2, 1], z0, z1, lo1, hi1))
            if L: blocks(s.m, np.array(L), .5, .12, lambda P: np.zeros(P.shape[:2]), s.g, jitter=0, chip=0)
        occlusion(s.m, rays, 130, floor); s.m.save(name); return s.m

def jag(seed, edge):
    """Keeps masonry left of edge(z), broken along the joints."""
    g = np.random.default_rng(seed); k = g.uniform(-60, 60, 400)
    return lambda x, z: np.asarray(x) < np.vectorize(edge)(np.asarray(z, float)) + k[(np.asarray(z) / 48).astype(int) % 400]
def lower(name, seed, keep=None, arch=lambda a: True, holes=.01, moss=.5):
    s = Masonry(seed, keep, holes, moss); R, W, Z, H, B = 392, 74, 900, 1700, 550; batter = lambda z: 212 + 26 * smooth(900, -100, z); X = lambda z: 0 if z - Z >= R + W else (R + W if z <= Z else math.sqrt((R + W) ** 2 - (z - Z) ** 2))
    for sg in (-1, 1):
        pier = ((lambda z: -B), (lambda z: -R)) if sg < 0 else ((lambda z: R), (lambda z: B))
        s.rows(*pier, -420, 50, lambda z: batter(z), 58, 26, 110); s.rows(*pier, 50, Z - 36, batter, 52); s.course(*pier, Z - 36, Z, 212, 17, 110)
        sp = ((lambda z: -B), (lambda z: -X(z))) if sg < 0 else ((lambda z: X(z)), (lambda z: B)); s.rows(*sp, Z, Z + R + W, 206, 50)
    s.rows(lambda z: -B, lambda z: B, Z + R + W, H - 86, 206, 50); s.course(lambda z: -B, lambda z: B, H - 86, H - 44, 206, 13, 120); s.course(lambda z: -B, lambda z: B, H - 44, H, 206, 30, 130)
    s.ring(0, Z, R, W, 206, 25, 7, arch); return s.finish(name, rays=14)
def upper(name, seed, keep=None, arch=lambda a, c: True, holes=.02, cap=.9):
    s = Masonry(seed, keep, holes, .62); R, W, Z, B, D = 178, 44, 330, 550, 150; X = lambda z: 0 if z - Z >= R + W else (R + W if z <= Z else math.sqrt((R + W) ** 2 - (z - Z) ** 2))
    for cx in (-275, 275):
        for sg in (-1, 1):
            lo, hi = ((lambda z, c=cx: c - 275), (lambda z, c=cx: c - R)) if sg < 0 else ((lambda z, c=cx: c + R), (lambda z, c=cx: c + 275)); s.rows(lo, hi, 0, Z - 26, D, 46, 0, 80); s.course(lo, hi, Z - 26, Z, D, 11)
            lo, hi = ((lambda z, c=cx: c - 275), (lambda z, c=cx: c - X(z))) if sg < 0 else ((lambda z, c=cx: c + X(z)), (lambda z, c=cx: c + 275)); s.rows(lo, hi, Z, Z + R + W, D, 46, 0, 80)
        s.ring(cx, Z, R, W, D, 15, 5, lambda a, c=cx: arch(a, c))
    full = (lambda z: -B), (lambda z: B); s.rows(*full, 552, 640, D, 44); s.course(*full, 640, 676, D, 22, 120)
    for y in (-1, 1): # the channel walls and their coping
        x = -B
        while x < B - 5:
            w = min(s.g.uniform(75, 125), B - x); y0, y1 = sorted((y * 84, y * 150))
            for z0, z1 in ((677, 724), (725, 770)): s.put(box(x + 1, x + w - 1, y0, y1, z0, z1))
            if s.g.random() < cap: y0, y1 = sorted((y * 76, y * 162)); s.put(box(x + 1, x + w - 1, y0, y1, 771, 798 + s.g.uniform(-3, 3)))
            x += w
    return s.finish(name, rays=14)
def stone():
    import multiprocessing  # noqa: F401  (kept single process; groups already run side by side)
    lower('SM_ReachLowerA', 1); lower('SM_ReachLowerB', 2, holes=.03, moss=.72)
    lower('SM_ReachLowerBroken', 3, jag(3, lambda z: 560 if z < -200 else -300 if z < 880 else -290 + 190 * smooth(900, 1280, z) - 330 * smooth(1330, 1690, z)) if False else (lambda f=jag(3, lambda z: -250 if z < 900 else -250 + 130 * smooth(900, 1230, z) - 300 * smooth(1350, 1690, z)): (lambda x, z: f(x, z) | (np.asarray(x) > 380) & (np.asarray(z) < 130 + 40 * np.sin(np.asarray(x)))))(), lambda a: a < 1.02, .02, .7)
    upper('SM_ReachUpperA', 4); upper('SM_ReachUpperB', 5, holes=.035, cap=.55); upper('SM_ReachUpperBroken', 6, jag(6, lambda z: 210 - 420 * smooth(120, 760, z)), lambda a, c: c < 0 or a < .9, .03, .6)
    s = Masonry(7, lambda x, z: np.asarray(z) < 172 - 82 * smooth(-60, 225, np.asarray(x)) + 26 * np.sin(np.asarray(x) * .045), .02, .75); s.rows(lambda z: -228, lambda z: 228, -70, 190, 30, 33, 0, 62); s.finish('SM_ReachWall', 2.6, 0, 24, 0, .9)
    s = Masonry(8, None, .01, .7); R, W, Z = 118, 34, 205 # the gate: one pier whole, its arch stopping in the air
    s.rows(lambda z: -236, lambda z: -R, -70, Z - 20, 40, 35, 0, 60); s.course(lambda z: -240, lambda z: -R + 5, Z - 20, Z, 40, 6, 70); s.rows(lambda z: R, lambda z: 232, -70, 118, 40, 35, 0, 60)
    X = lambda z: 0 if z - Z >= R + W else math.sqrt(max(0, (R + W) ** 2 - (z - Z) ** 2)); s.rows(lambda z: -232, lambda z: -X(z), Z, Z + 150, 36, 34, 0, 58); s.ring(0, Z, R, W, 36, 15, 4, lambda a: a < 1.95); s.finish('SM_ReachGate', 2.6, 0, 24, 0, .9)
    g = np.random.default_rng(9); m = Mesh(); H = [] # a fallen bay, biggest stones lowest
    for i in range(95):
        r = 250 * math.sqrt(g.random()); a = g.random() * 6.283; z = max(0, 165 * (1 - r / 250) * g.random() ** .6); h = np.array((g.uniform(26, 58), g.uniform(22, 40), g.uniform(18, 28))) * (1.15 - .35 * z / 165); q, _ = np.linalg.qr(np.eye(3) + g.normal(0, .42, (3, 3))); q *= np.sign(np.diag(q))[None]; rz = g.random() * 6.283; c, s_ = math.cos(rz), math.sin(rz); q = np.array([(c, -s_, 0), (s_, c, 0), (0, 0, 1)]) @ q; H.append((CORNER * 2 - 1) * h @ q.T + (math.cos(a) * r, math.sin(a) * r * .75, z + 12))
    blocks(m, H, 3.6, g.normal(.5, .18, len(H)), lambda P: np.full(P.shape[:2], .8), g, jitter=2, chip=.4); occlusion(m, 24, 120, 0); m.save('SM_ReachRubble')
    g = np.random.default_rng(10); m = Mesh(); H = []; x = -125 # flagstones, tops a finger above the earth
    while x < 120:
        w = g.uniform(52, 82); y = -95 + g.uniform(-14, 14)
        while y < 80:
            l = g.uniform(48, 86)
            if g.random() > .16: H.append([(px + g.uniform(-6, 6), py + g.uniform(-6, 6), pz) for px in (x + 2, x + w - 2) for py in (y + 2, y + l - 2) for pz in (-16, g.uniform(.2, 1.8))])
            y += l
        x += w
    blocks(m, H, 2.4, g.normal(.42, .14, len(H)), lambda P: np.full(P.shape[:2], .10), g, jitter=.25, chip=.35); m.save('SM_ReachPaver')

# ------------------------------------------------------------------------------------------- rocks
def lump(seed, cuts, size, res, rough, strata=0.0, moss=.6, squash=0.0):
    """A cube sphere pulled onto random planes, then weathered. Gives flat faces that meet in broken edges."""
    g = np.random.default_rng(seed); P, T, o = [], [], 0; u = np.tan(np.linspace(-1, 1, res) * math.pi / 4)
    for a in range(3):
        for s in (-1, 1):
            U, V = np.meshgrid(u, u, indexing='ij'); q = np.zeros((res, res, 3)); q[..., a] = s; q[..., (a + 1) % 3] = U; q[..., (a + 2) % 3] = V; P.append(q.reshape(-1, 3)); i = np.arange(res * res).reshape(res, res); a_, b_, c_, d_ = i[:-1, :-1].ravel(), i[1:, :-1].ravel(), i[1:, 1:].ravel(), i[:-1, 1:].ravel(); t = np.concatenate([np.stack([a_, b_, c_], 1), np.stack([a_, c_, d_], 1)]); T.append((t if s > 0 else t[:, ::-1]) + o); o += res * res
    d = unit(np.concatenate(P)); T = np.concatenate(T); n = unit(g.normal(size=(cuts, 3)) * (1, 1, .8)); off = g.uniform(.58, .92, cuts); k = d @ n.T; r = np.where(k > .05, off / np.maximum(k, .05), 9); r = np.sort(r, 1); r = np.minimum(r[:, 0], 1.02) - .035 * np.exp(-((r[:, 1] - r[:, 0]) / .05) ** 2)
    def nz(p, f, s): # summed sines at irregular angles: cheap, seamless, good enough for weathering
        h = np.random.default_rng(s); w = unit(h.normal(size=(14, 3))) * f * h.uniform(.6, 1.6, (14, 1)); return np.sin(p @ w.T + h.uniform(0, 6.28, 14)).sum(1) / 3.7
    p = d * r[:, None]; r = r * (1 + rough * (nz(p, 4, 1) * .5 + nz(p, 9, 2) * .3 + nz(p, 21, 3) * .17)); p = d * r[:, None] * size
    if strata: z = p[:, 2] + 12 * nz(d, 3, 7); b = np.floor(z / strata); f = z / strata - b; h = np.random.default_rng(seed + 1).uniform(-1, 1, 99)[(b.astype(int)) % 99]; p[:, :2] *= (1 + .085 * h + .07 * smooth(.16, 0, f) * -1)[:, None]
    fn = np.cross(p[T[:, 1]] - p[T[:, 0]], p[T[:, 2]] - p[T[:, 0]]); key = np.round(d, 5); _, inv = np.unique(key, axis=0, return_inverse=True); inv = inv.ravel(); acc = np.zeros((inv.max() + 1, 3)); [np.add.at(acc, inv[T[:, i]], fn) for i in range(3)]; N = unit(acc[inv])
    if squash: p[:, 2] = np.where(p[:, 2] < 0, p[:, 2] * squash, p[:, 2])
    fa = np.abs(unit(fn)).argmax(1); m = Mesh(); cav = nz(p / size, 7, 5) # split by dominant axis so the texture never smears
    for a in range(3):
        t = T[fa == a]
        if not len(t): continue
        q, t = np.unique(t, return_inverse=True); t = t.reshape(-1, 3); c = np.ones((len(q), 4)); c[:, 1] = np.clip(moss * smooth(.25, .85, N[q, 2] + .22 * cav[q]), 0, 1); c[:, 2] = .5 + .12 * cav[q]; c[:, 3] = 0; m.add('rock', p[q], N[q], p[q][:, [(a + 1) % 3, (a + 2) % 3]] / 200, c, t)
    return m
def rocks():
    for name, seed, cuts, size, res, rough, kw in (('SM_ReachBoulderA', 3, 22, (118, 96, 88), 36, .05, dict(squash=.5)), ('SM_ReachBoulderB', 12, 15, (128, 104, 66), 34, .055, dict(squash=.6, moss=.85)), ('SM_ReachCrag', 25, 17, (620, 430, 560), 64, .06, dict(strata=74, moss=.75))):
        m = lump(seed, cuts, np.array(size), res, rough, **kw); occlusion(m, 14, size[2] * .8, 0 if 'Boulder' in name else None); m.save(name)
    g = np.random.default_rng(31); m = Mesh(); h = np.array((58, 42, 40)); blocks(m, [(CORNER * 2 - 1) * h * g.uniform(.94, 1.03, (8, 3))], 7, .5, lambda P: np.full(P.shape[:2], .8), g, jitter=1, chip=.5)
    sm = lump(31, 7, np.array((72, 54, 52)), 22, .035, moss=.8); pos = []
    for mat, p, n, uv, c, t in sm.parts: # the same weathering, clamped to a dressed block
        q = np.sign(p) * np.minimum(np.abs(p), h * (1 - .03 * np.sin(p[:, [1, 2, 0]] * .11))); pos.append(('stone', q, n, uv, c, t))
    for i, (mat, p, n, uv, c, t) in enumerate(pos): # fresh normals, hard where the faces turn
        f = unit(np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]])); acc = np.zeros_like(p); [np.add.at(acc, t[:, k], f) for k in range(3)]; pos[i] = (mat, p, unit(acc + 1e-6), uv, c, t)
    sm.parts = pos; occlusion(sm, 16, 60, -34); sm.save('SM_ReachBlock')

# ------------------------------------------------------------------------------------------- land
def land():
    a = np.fromfile(os.path.join(LAY, 'ground.bin'), '<f4'); n = int(a[0]); ax = a[1:n + 1]; d = a[n + 1:].reshape(n, n, 3).astype(float); X, Y = np.meshgrid(ax, ax); Z, worn, creek = d[..., 0], d[..., 1], d[..., 2]; gx = np.gradient(Z, ax, axis=1); gy = np.gradient(Z, ax, axis=0); N = unit(np.stack([-gx, -gy, np.ones_like(Z)], -1)); R = np.hypot(X, Y)
    g = np.random.default_rng(1); steep = smooth(.78, 1.15, np.hypot(gx, gy)); wet = smooth(520, 300, creek) * smooth(2000, 2400, R); col = np.stack([worn, steep, wet, np.zeros_like(Z)], -1); i = np.arange(n * n).reshape(n, n); q = np.stack([i[:-1, :-1], i[:-1, 1:], i[1:, 1:], i[1:, :-1]], -1); keep = R[:-1, :-1] < 17200; q = q[keep]
    m = Mesh(); m.add('ground', np.stack([X, Y, Z], -1), N.reshape(-1, 3), np.stack([X, Y], -1).reshape(-1, 2) / 250, col.reshape(-1, 4), np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]])); m.save('SM_ReachGround')
    # mountains: a polar sheet that leaves the ground mesh at 155 m and climbs to three separate ranges
    ring = np.fromfile(os.path.join(LAY, 'ring.bin'), '<f4').reshape(12, 720).astype(float); inner = 15500 + np.arange(12) * 250.; r = np.concatenate([inner, np.geomspace(18600, 260000, 150)]); th = np.arange(720) * math.pi / 360; RR, TH = np.meshgrid(r, th, indexing='ij'); X, Y = RR * np.cos(TH), RR * np.sin(TH)
    perm = np.random.default_rng(77).random((256, 256))
    def vn(x, y): xi, yi = np.floor(x).astype(int), np.floor(y).astype(int); u, v = x - xi, y - yi; u = u * u * (3 - 2 * u); v = v * v * (3 - 2 * v); p = lambda a, b: perm[a & 255, b & 255]; return lerp(lerp(p(xi, yi), p(xi + 1, yi), u), lerp(p(xi, yi + 1), p(xi + 1, yi + 1), u), v)
    def ridged(s, off, oct=6): # sharp crests whose detail fades in the valleys
        x, y = X / s + off, Y / s + off * 1.7; x, y = x + .5 * vn(x * .9 + 5, y * .9), y + .5 * vn(x * .9, y * .9 + 9); out, amp, w = 0, .5, 1
        for k in range(oct): v = (1 - np.abs(2 * vn(x, y) - 1)) ** 2 * w; w = np.clip(v * 1.7, 0, 1); out = out + v * amp; x, y, amp = x * 2.03 + 3.1, y * 2.03 + 7.7, amp * .5
        return out
    bear = np.degrees(np.arctan2(Y, X + 1400)); notch = 1 - np.exp(-((bear + 4) / 15) ** 2) * .80 # the valley runs out to the north, so the far range shows through the break
    edge = ring[-1][None] * np.exp(-np.clip(RR - 18250, 0, None) / 9000); near = smooth(17500, 42000, RR) * smooth(95000, 48000, RR) * (2500 + 9500 * ridged(26000, 3.3)) * notch; mid = smooth(60000, 105000, RR) * smooth(190000, 120000, RR) * (4000 + 27000 * ridged(52000, 8.1)) * (1 - .62 * np.exp(-((bear - 3) / 9) ** 2)); far = smooth(140000, 205000, RR) * (9000 + 62000 * ridged(88000, 1.9)) * (1 + .35 * np.exp(-((bear + 5) / 8) ** 2))
    Z = edge + near + mid + far; Z[:12] = ring; Z[:2] -= np.array([260, 120])[:, None] # tuck the seam under the ground sheet
    P = np.stack([X, Y, Z], -1); dr, dt = np.gradient(P, axis=0), (np.roll(P, -1, 1) - np.roll(P, 1, 1)); N = unit(np.cross(dr, dt)); N *= np.sign(N[..., 2:]); slope = N[..., 2]; alt = Z / 60000
    wood, grass, rock_, scree = np.array((.245, .30, .165)), np.array((.43, .44, .24)), np.array((.50, .475, .43)), np.array((.60, .57, .51)); j = vn(X / 5200, Y / 5200); j2 = vn(X / 1500, Y / 1500)
    c = mix(grass, wood, smooth(.38, .60, j * .7 + j2 * .3 + .10 * (1 - slope)) * smooth(.62, .30, alt + .12 * (j2 - .5))); c = mix(c, rock_, smooth(.80, .60, slope + .10 * (j2 - .5)) + 0 * slope); c = mix(c, scree, smooth(.42, .75, alt + .2 * (j - .5)) * .8); hollow = np.clip((Z - (np.roll(Z, 3, 1) + np.roll(Z, -3, 1)) / 2) / (RR * .012), -1, 1); c = c * (1 + .18 * hollow)[..., None]
    a_, b_ = np.arange(len(r) - 1), np.arange(720); A, B = np.meshgrid(a_, b_, indexing='ij'); v = lambda a, b: (a * 720 + b % 720).ravel(); q = np.stack([v(A, B), v(A + 1, B), v(A + 1, B + 1), v(A, B + 1)], -1); m = Mesh(); m.add('mountain', P, N.reshape(-1, 3), np.stack([X, Y], -1).reshape(-1, 2) / 8000, np.concatenate([c, np.zeros(c.shape[:2] + (1,))], -1).reshape(-1, 4), np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]])); m.save('SM_ReachMountains')
    # creek surface, only where there is water to see
    w = np.fromfile(os.path.join(LAY, 'water.bin'), '<f4').reshape(520, 320, 2).astype(float); X, Y = np.meshgrid((np.arange(320) - 60) * 60., (np.arange(520) - 260) * 60.); depth = -95 - w[..., 1]; on = (w[..., 0] < 620) & (np.hypot(X, Y) > 2150); i = np.arange(520 * 320).reshape(520, 320); q = np.stack([i[:-1, :-1], i[:-1, 1:], i[1:, 1:], i[1:, :-1]], -1)[on[:-1, :-1] & on[1:, 1:]]; u, t = np.unique(q, return_inverse=True); t = t.reshape(-1, 4); X, Y = X.ravel()[u], Y.ravel()[u]; dep = np.clip(depth.ravel()[u] / 100, 0, 1); fall = np.exp(-(np.hypot(X - 4009, Y - 1483) / 260) ** 2)
    m = Mesh(); m.add('water', np.stack([X, Y, np.full_like(X, -95)], -1), (0, 0, 1), np.stack([X, Y], -1) / 300, np.stack([dep, fall, 0 * dep, 0 * dep], -1), np.concatenate([t[:, [0, 1, 2]], t[:, [0, 2, 3]]])); m.save('SM_ReachWater')
    # the leak: three overlapping sheets leaving the channel and breaking up on the way down. Y is towards the span
    m = Mesh(); top = 1700 + 95 + 672
    for k, (wid, push, dx) in enumerate(((95, 0, 0), (62, -22, 34), (48, 16, -42))):
        s = np.linspace(0, 1, 36); x = np.linspace(-1, 1, 7); S, XX = np.meshgrid(s, x, indexing='ij'); z = top * (1 - S ** 1.6 * .999); y = 78 - 120 * S ** .5 - push * S + 10 * np.sin(S * 9 + XX * 2 + k); wd = wid * (.55 + .75 * S); p = np.stack([dx * S + XX * wd + 6 * np.sin(S * 13 + k), y, z], -1); i = np.arange(36 * 7).reshape(36, 7); q = np.stack([i[:-1, :-1], i[:-1, 1:], i[1:, 1:], i[1:, :-1]], -1).reshape(-1, 4); al = (1 - XX ** 4) * smooth(0, .03, S) * (1 - .35 * S)
        m.add('fall', p, (0, -1, .25), np.stack([XX * .5 + k * .37, S * 5.2], -1).reshape(-1, 2), np.stack([al, S, 0 * S, 0 * S], -1).reshape(-1, 4), np.concatenate([q[:, [0, 2, 1]], q[:, [0, 3, 2]]]))
    for k in range(7): # mist at the foot; A marks it for the shader
        g2 = np.random.default_rng(k); s = g2.uniform(140, 260); c = np.array((g2.uniform(-150, 150), g2.uniform(-190, -20), g2.uniform(30, 150))); v = np.array([(-1, 0, -1), (1, 0, -1), (1, 0, 1), (-1, 0, 1)]) * s * (1, 1, .7); m.add('fall', v + c, (0, -1, .3), [(0, 1), (1, 1), (1, 0), (0, 0)], (.45, .5, 0, 1), [(0, 1, 2), (0, 2, 3)])
    m.save('SM_ReachFall')
    m = Mesh(); g = np.random.default_rng(8) # crows. Colour: R wing phase, A how far along the wing
    for k in range(9):
        a = k * 2.4; r0 = 900 + 260 * (k % 4); c = np.array((math.cos(a) * r0, math.sin(a) * r0, g.uniform(-420, 420))); f = np.array((-math.sin(a), math.cos(a), 0)); s = np.array((math.cos(a), math.sin(a), .12)); up = np.array((0, 0, 1.)); z = 1.25; ph = k / 9; B = [f * 26, s * 5, f * -22 - s * 8, f * -22 + s * 8, -s * 5]; m.add('bird', np.array(B) * z + c, up, (0, 0), [(.5 if 0 else ph, 0, 0, 0)] * 5, [(0, 4, 1), (4, 2, 3), (4, 3, 1)])
        for sg in (1, -1): W = np.array([f * 11 + s * sg * 4, f * -9 + s * sg * 4, f * 13 + s * sg * 30, f * -10 + s * sg * 28, f * -4 + s * sg * 62]); t = [(0, 1, 3), (0, 3, 2), (2, 3, 4)]; m.add('bird', W * z + c, up, (0, 0), [(ph, 0, 0, w_) for w_ in (0, 0, .42, .42, 1)], t if sg < 0 else [x[::-1] for x in t])
    m.save('SM_ReachBirds')
    m = Mesh(); k = 170; c = np.stack([g.uniform(-900, 900, k), g.uniform(-900, 900, k), 30 + 330 * g.random(k) ** 1.5], -1); s = g.uniform(.5, 1.3, k) # seeds on the air: each quad carries its own phase
    for q in range(k): u = unit(g.normal(size=3)); v = unit(np.cross(u, g.normal(size=3))); m.add('mote', [c[q] + (u * x + v * y) * s[q] for x, y in ((-1, -1), (1, -1), (1, 1), (-1, 1))], (0, 0, 1), [(0, 0), (1, 0), (1, 1), (0, 1)], (g.random(), g.random(), g.random(), 1), [(0, 1, 2), (0, 2, 3)])
    m.save('SM_ReachMotes')

# ------------------------------------------------------------------------------------------- meadow. Colour RGB is the plant's own, A is how far the wind moves it
UP = np.array((0, 0, 1.))
def blade(m, g, base, ang, H, bend, w, root, tip, segs=3, fold=.0, curl=0.0):
    t = np.linspace(0, 1, segs + 1); d = np.array((math.cos(ang), math.sin(ang), 0)); s = np.array((-math.sin(ang), math.cos(ang), 0)); p, n, c = [], [], []
    for k, q in enumerate(t):
        o = np.array(base) + d * bend * q ** 2 * H + UP * H * (q - .22 * bend * q * q - curl * q ** 3); ww = w * (1 - q ** 2.2) * (1 if q else .7); nn = unit(d * .45 * (q - .2) + UP); col = np.append(lerp(np.array(root), np.array(tip), q ** .85), q ** 1.6)
        for sg in ((-1, 1) if k < segs else (0,)): p.append(o + s * sg * ww); n.append(unit(nn + s * sg * .25)); c.append(col)
    tr = []; [tr.extend([(2 * k, 2 * k + 1, 2 * k + 3), (2 * k, 2 * k + 3, 2 * k + 2)]) for k in range(segs - 1)]; k = 2 * (segs - 1); tr.append((k, k + 1, k + 2)); m.add('plant', p, n, (0, 0), np.array(c), tr)
def fan(m, c, nrm, r, col, sides, mid=None, cup=0.0, wind=1.0, inner=.0, notch=0.0, twist=0.0):
    """A disc or a ring of petals facing nrm."""
    nrm = unit(np.array(nrm, float)); u = unit(np.cross(nrm, (.3, .9, .1))); v = np.cross(nrm, u); a = np.arange(sides) / sides * 2 * math.pi + twist; rr = r * (1 - notch * (np.arange(sides) % 2)); p = [np.array(c)] + [np.array(c) + (u * math.cos(x) + v * math.sin(x)) * q + nrm * cup * r for x, q in zip(a, rr)]; col = np.append(col, wind); mid = col if mid is None else np.append(mid, wind)
    m.add('plant', p, unit(nrm + UP), (0, 0), np.array([mid] + [col] * sides), [(0, 1 + k, 1 + (k + 1) % sides) for k in range(sides)])
def stalk(m, a, b, w, c0, c1, w0=.0, w1=1.0):
    a, b = np.array(a, float), np.array(b, float)
    for s in ((1, 0, 0), (0, 1, 0)): s = np.array(s) * w; m.add('plant', [a - s, a + s, b + s * .7, b - s * .7], UP, (0, 0), [(*c0, w0), (*c0, w0), (*c1, w1), (*c1, w1)], [(0, 1, 2), (0, 2, 3)])
DEEP, LEAF_, WARM, STRAW = (.175, .235, .09), (.405, .50, .175), (.535, .55, .225), (.72, .64, .385)
def clump(seed, n, h, spread, w, tips, segs=3, bend=(.25, .85), heads=0, hh=70):
    g = np.random.default_rng(seed); m = Mesh()
    for i in range(n):
        r = spread * math.sqrt(g.random()); a = g.random() * 6.283; c = tips[g.integers(len(tips))]; out = a + g.normal(0, .6); k = g.uniform(.55, 1.1); blade(m, g, (math.cos(a) * r, math.sin(a) * r, 0), out, h * k, g.uniform(*bend), w * g.uniform(.8, 1.2), DEEP, np.array(c) * g.uniform(.9, 1.08), segs)
    for i in range(heads):
        a = i * 2.4 + g.random(); r = spread * .6 * g.random(); b = np.array((math.cos(a) * r, math.sin(a) * r, 0)); H = hh * g.uniform(.78, 1.12); tip = b + np.array((math.cos(a), math.sin(a), 0)) * H * g.uniform(.10, .26) + UP * H; stalk(m, b, tip, .28, DEEP, STRAW, 0, .9); d = unit(tip - b + np.array((math.cos(a), math.sin(a), 0)) * 9); L = g.uniform(11, 16)
        for s in (unit(np.cross(d, UP)), unit(np.cross(d, np.cross(d, UP)))): m.add('plant', [tip - d, tip + d * L * .35 + s * 1.25, tip + d * L, tip + d * L * .35 - s * 1.25], unit(UP + s * .2), (0, 0), [(.56, .48, .27, .9), (.74, .65, .40, 1), (.82, .74, .50, 1), (.74, .65, .40, 1)], [(0, 1, 2), (0, 2, 3)])
    return m
def fern(seed, fronds, pairs):
    g = np.random.default_rng(seed); m = Mesh()
    for i in range(fronds):
        a = i * 6.283 / fronds + g.uniform(-.25, .25); d = np.array((math.cos(a), math.sin(a), 0)); s = np.array((-d[1], d[0], 0)); L = g.uniform(44, 64); arch = lambda q: d * L * q * (.55 + .45 * q) + UP * L * (1.0 * q - .82 * q * q); hue = g.random(); c0, c1 = np.array((.19, .29, .105)), lerp(np.array((.36, .48, .17)), np.array((.48, .54, .20)), hue)
        for k in range(pairs):
            q = .14 + .86 * k / pairs; p = arch(q); f = unit(arch(q + .04) - p); w = L * .30 * math.sin(math.pi * min(1, q * .86 + .16)) ** .8; h = L * .86 / pairs * .62; col = lerp(c0, c1, q)
            for sg in (-1, 1): t = p + s * sg * w + f * w * .35 - UP * w * .22; m.add('plant', [p - f * h, t, p + f * h], unit(UP * 1.2 - f * .2 + s * sg * .25), (0, 0), [(*col, q * .6), (*(col * 1.12), q * .7), (*col, q * .6)], [(0, 1, 2)] if sg < 0 else [(0, 2, 1)])
    return m
def flowers(kind, lod):
    g = np.random.default_rng({'daisy': 3, 'bell': 4, 'butter': 5, 'poppy': 6}[kind]); m = Mesh(); GR = (.33, .43, .155); n = {'daisy': 6, 'bell': 3, 'butter': 8, 'poppy': 4}[kind]; sp = {'daisy': 12, 'bell': 9, 'butter': 12, 'poppy': 10}[kind]
    for i in range(5 if not lod else 2): a = g.random() * 6.283; blade(m, g, (math.cos(a) * 5, math.sin(a) * 5, 0), a, g.uniform(13, 24), g.uniform(.4, .9), 1.1 if not lod else 2, DEEP, LEAF_, 2)
    for i in range(n):
        a = i * 2.4 + g.random() * .5; r = sp * math.sqrt((i + .4) / n); b = np.array((math.cos(a) * r, math.sin(a) * r, 0)); H = {'daisy': 31, 'bell': 62, 'butter': 27, 'poppy': 43}[kind] * g.uniform(.72, 1.12); lean = np.array((math.cos(a + .6), math.sin(a + .6), 0)) * H * .16; top = b + lean + UP * H
        if not lod or kind == 'bell': stalk(m, b, top, .32, DEEP, GR)
        face = unit(UP + np.array((-.35, g.uniform(-.5, .2), 0)) + lean * .03)
        if kind == 'daisy':
            fan(m, top, face, 4.1, np.array((.93, .91, .84)) * g.uniform(.94, 1.02), 16 if not lod else 6, (.86, .83, .70), .10, notch=.26 if not lod else 0); fan(m, top + face * .6, face, 1.45, (.90, .68, .16), 6 if not lod else 4, (.95, .76, .22), -.15)
        elif kind == 'butter':
            for k in range(1): fan(m, top, face, 2.9, (.95, .80, .24), 10 if not lod else 5, (.84, .62, .12), .42, notch=.2 if not lod else 0)
        elif kind == 'poppy':
            fan(m, top, face, 4.9, np.array((.86, .33, .17)) * g.uniform(.93, 1.05), 8 if not lod else 5, (.58, .16, .10), .42, notch=.12); fan(m, top + face * .7, face, 1.1, (.17, .15, .12), 5, (.30, .30, .16), 0)
        else: # spires, open at the bottom and still in bud at the tip
            k_ = 17 if not lod else 7
            for k in range(k_):
                q = k / k_; z = .42 + .58 * q; p = b + (top - b) * z; an = k * 2.4; o = unit(np.array((math.cos(an), math.sin(an), -.25 + .5 * q))); s = (3.9 * (1 - q) ** .7 + .9) * (1 if not lod else 1.7); col = lerp(np.array((.60, .47, .80)), np.array((.47, .41, .70)), q) * g.uniform(.94, 1.06); e1 = unit(np.cross(o, UP)); e2 = np.cross(o, e1); e = p + o * s; m.add('plant', [p, e + e1 * s * .5, e + e2 * s * .5, e - e1 * s * .5, e - e2 * s * .5], unit(o * .6 + UP), (0, 0), [(*(col * .72), z)] + [(*np.minimum(col * 1.16, 1), z)] * 4, [(0, 1, 2), (0, 2, 3), (0, 3, 4), (0, 4, 1)])
            for k in range(0 if lod else 5): an = k * 1.3; blade(m, g, b, an, 20, .9, 2.3, DEEP, (.36, .46, .19), 2)
    return m
def plants():
    G = [LEAF_, LEAF_, WARM, (.45, .52, .20)]
    for name, lods in {
        'SM_ReachGrassA': (clump(1, 30, 43, 15, .92, G + [STRAW], 3), clump(1, 14, 43, 15, 1.7, G, 2), clump(1, 7, 42, 16, 3.3, [LEAF_, WARM], 1)),
        'SM_ReachGrassSeed': (clump(2, 20, 46, 14, .85, [WARM, STRAW, LEAF_], 3, heads=7, hh=78), clump(2, 9, 46, 14, 1.7, [WARM, STRAW], 2, heads=5, hh=78), clump(2, 5, 46, 15, 3.2, [WARM, STRAW], 1, heads=3, hh=78)),
        'SM_ReachGrassShort': (clump(3, 30, 19, 16, .85, G, 2, (.4, 1.0)), clump(3, 11, 19, 16, 2.0, G, 1, (.4, 1.0))),
        'SM_ReachFern': (fern(4, 9, 17), fern(4, 7, 8), fern(4, 5, 4)),
        **{f'SM_Reach{k.capitalize()}': (flowers(k, 0), flowers(k, 1)) for k in ('daisy', 'bell', 'butter', 'poppy')}}.items():
        for i, m in enumerate(lods): m.save(name, i)
    for lod, n in ((0, 26), (1, 10)): # clover and plantain, the low green between the grass
        g = np.random.default_rng(7); m = Mesh()
        for i in range(n):
            a = g.random() * 6.283; r = 17 * math.sqrt(g.random()); z = g.uniform(3, 9); c = np.array((math.cos(a) * r, math.sin(a) * r, z)); col = lerp(np.array((.25, .375, .135)), np.array((.40, .50, .20)), g.random()); s = g.uniform(2.2, 3.7) * (1 if not lod else 1.9); f = unit(UP + g.normal(0, .22, 3))
            if lod: fan(m, c, f, s, col, 4, col * .8, .1, .25)
            else:
                for k in range(3): b = a + k * 2.094; fan(m, c + np.array((math.cos(b), math.sin(b), 0)) * s * .62, f, s * .66, col, 5, col * .78, .12, .25)
        m.save('SM_ReachClover', lod)

# ------------------------------------------------------------------------------------------- trees and ivy. Leaf colour: R depth in the crown, G hue, A wind
def tube(m, path, rad, sides, col=(1, .3, .5, 0), vlen=160):
    path = np.array(path, float); n = len(path); d = unit(np.gradient(path, axis=0)); ref = np.array((.2, .97, .1)); P, N, U = [], [], []; L = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(path, axis=0), axis=1))]); a = np.linspace(0, 2 * math.pi, sides + 1); wrap = max(1, round(2 * math.pi * max(rad) / 120))
    for i in range(n): u = unit(np.cross(ref, d[i])); w = np.cross(d[i], u); o = np.cos(a)[:, None] * u + np.sin(a)[:, None] * w; P.append(path[i] + o * rad[i]); N.append(o); U.append(np.stack([a / 6.2832 * wrap, np.full_like(a, L[i] / vlen)], -1))
    i = np.arange(n * (sides + 1)).reshape(n, -1); q = np.stack([i[:-1, :-1], i[:-1, 1:], i[1:, 1:], i[1:, :-1]], -1).reshape(-1, 4); c = np.array([(*col[:3], col[3] * (k / (n - 1)) ** 2) for k in range(n) for _ in range(sides + 1)]); m.add('bark', np.concatenate(P), np.concatenate(N), np.concatenate(U), c, np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]]))
CELL = {'oak': (0, 0), 'pine': (1, 0), 'ivy': (0, 1), 'hazel': (1, 1)}
def card(m, cell, base, up, side, size, nrm, col, droop=.15, wide=.5, two=True):
    """A sprig growing from base along up. Bent across the middle so it never reads as a flat sheet."""
    cx, cy = CELL[cell]; f = np.cross(side, up); rows = (0, .5, 1) if two else (0, 1); P, U = [], []
    for q in rows:
        for s in (-1, 1): P.append(np.array(base) + up * size * q + side * s * size * wide - f * size * droop * (q - .5) ** 2 * 4 * (-1) - UP * size * droop * q * q); U.append(((cx + .5 + s * .49) / 2, (cy + 1 - .995 * q) / 2))
    t = []; [t.extend([(2 * k, 2 * k + 1, 2 * k + 3), (2 * k, 2 * k + 3, 2 * k + 2)]) for k in range(len(rows) - 1)]; m.add('leaf', P, nrm, U, [(*col[:3], col[3] * (.35 + .65 * q)) for q in rows for _ in (0, 1)], t)
def oak(seed, H, spread, lod, lobes):
    g = np.random.default_rng(seed); m = Mesh(); lean = g.normal(0, 55, 2); R = H * .030; fork = .34 * H; sd = (12, 7, 5)[lod]; tr = lambda q: np.array((lean[0] * q ** 2 + 16 * math.sin(q * 5), lean[1] * q ** 2 + 14 * math.sin(q * 4 + 1), q * H * .86)); q = np.array((-.03, 0, .025, .07, .18, .34, .55, .78, 1)); tube(m, [tr(x) for x in q], R * np.array((2.3, 1.85, 1.35, 1.08, .92, .80, .52, .28, .08)), sd); tips = []
    for i in range(lobes):
        q = .36 + .58 * (i / lobes) ** .9; b = tr(q); a = i * 2.4 + g.uniform(-.4, .4); el = lerp(.28, 1.15, (i / lobes) ** 1.3) + g.uniform(-.1, .12); L = spread * (1.06 - .46 * (i / lobes)) * g.uniform(.82, 1.12); d = np.array((math.cos(a) * math.cos(el), math.sin(a) * math.cos(el), math.sin(el))); s = np.array((-math.sin(a), math.cos(a), 0)); wob = g.uniform(-.16, .16); pth = [b + d * L * x + s * L * wob * math.sin(x * 4) + UP * L * .10 * x * x for x in (0, .25, .5, .75, 1)]; r0 = R * .46 * (1.1 - .6 * i / lobes)
        tube(m, pth, r0 * np.array((1.1, .8, .56, .34, .12)), (7, 5, 3)[lod])
        for j in range(7): x = .34 + .66 * (j + .5) / 7; k = min(3, int(x * 4)); p = lerp(np.array(pth[k]), np.array(pth[k + 1]), x * 4 - k); an = a + (1 if j % 2 else -1) * g.uniform(.5, 1.25); l2 = L * g.uniform(.24, .42) * (1.15 - .4 * x); d2 = np.array((math.cos(an), math.sin(an), g.uniform(.05, .65))); e = p + unit(d2) * l2; (tube(m, [p, lerp(p, e, .5) + UP * 5, e], r0 * np.array((.34, .2, .06)), 4) if lod == 0 else None); tips += [(lerp(p, e, .55), 1), (e, 1.1)]
        tips.append((pth[-1], 1.25))
    tips.append((tr(1), 1.3)); C = np.array([t[0] for t in tips]); mid = C.mean(0) - UP * H * .05; ext = np.abs(C - mid).max(0) + 60; per, size = ((13, 92), (6, 140), (3, 205))[lod]
    for c, k in tips:
        for _ in range(per):
            o = unit(g.normal(size=3) * (1, 1, .72) + unit(c - mid) * .75); p = c + o * g.uniform(.05, 1.0) * 84 * k; up = unit(o + UP * .25 + g.normal(0, .35, 3)); side = unit(np.cross(up, g.normal(size=3))); dep = np.linalg.norm((p - mid) / ext); nrm = unit(unit((p - mid) / ext) * 1.1 + o * .55 + UP * .25); card(m, 'oak', p - up * size * .3, up, side, size * g.uniform(.78, 1.2), nrm, (np.clip(.46 + .66 * smooth(.25, 1.05, dep) * (.72 + .28 * smooth(-1, 1, (p - mid)[2] / ext[2])), 0, 1), g.random(), .5, .6), .14, .5, lod < 2)
    return m
def pine(seed, H, lod, bare):
    g = np.random.default_rng(seed); m = Mesh(); R = H * .0165; bend = g.normal(0, 40, 2); tr = lambda q: np.array((bend[0] * math.sin(q * 2.6), bend[1] * math.sin(q * 2.1), q * H)); q = np.array((-.02, 0, .03, .15, .4, .7, 1)); tube(m, [tr(x) for x in q], R * np.array((1.9, 1.6, 1.2, 1, .76, .42, .05)), (10, 6, 4)[lod]); rings = 25; size0 = (1, 1.28, 1.7)[lod]; step = (1, 1, 2)[lod]
    for i in range(0, rings, 1):
        t = bare + (1 - bare) * (i / rings) ** .88; L = H * .225 * (1 - ((t - bare) / (1 - bare)) ** 1.25) ** .85 * (.55 + .45 * smooth(bare - .02, bare + .16, t)) + 26
        for j in range(6 if t < .8 else 4):
            if lod == 2 and (i + j) % 2: continue
            if g.random() < .12 * (t < .6): continue
            a = j * 6.283 / (6 if t < .8 else 4) + i * .7 + g.uniform(-.25, .25); l = L * g.uniform(.58, 1.2); rise = lerp(-.16, .55, t ** 1.6); d = np.array((math.cos(a), math.sin(a), 0)); b = tr(t) + UP * g.uniform(-34, 34); pt = lambda x: b + d * l * x + UP * l * (rise * x - .18 * x * x + .12 * x ** 3); s = np.array((-d[1], d[0], 0))
            if lod < 2: tube(m, [pt(0), pt(.5), pt(1)], R * np.array((.30, .2, .05)) * (1.2 - t), (5, 3)[lod])
            n = max(1, round(l / (62 * size0)))
            for k in range(n):
                x = (k + .55) / n; p = pt(x)
                for sg in (-1, 1) if k < n - 1 else (0,): an = unit(d * (1 if sg == 0 else .62) + s * sg * .85 + UP * (.10 + .2 * t)); sz = g.uniform(92, 126) * size0 * (1.1 - .42 * t); roll = g.uniform(.35, .95) * (1 if (i + j + k) % 2 else -1); side = unit(np.cross(an, UP) * math.cos(roll) + UP * math.sin(roll)); card(m, 'pine', p - an * 14, unit(an - UP * .12), side, sz, unit(UP * .85 + d * .6 * x + an * .25), (np.clip(.46 + .60 * x * (.6 + .5 * t), 0, 1), g.random(), .5, .45), .12, .46, lod == 0)
    for k in range(3): card(m, 'pine', tr(.95), UP, unit(np.array((math.cos(k * 2.1), math.sin(k * 2.1), 0))), 125, UP, (1, .6, .5, .5), 0, .34)
    return m
def trees():
    for name, f in (('SM_ReachOakA', lambda l: oak(11, 1280, 590, l, 20)), ('SM_ReachOakB', lambda l: oak(14, 1060, 600, l, 17)), ('SM_ReachPineA', lambda l: pine(21, 1750, l, .24)), ('SM_ReachPineB', lambda l: pine(25, 1420, l, .12))):
        for l in range(3): f(l).save(name, l)
    for lod, n, sz in ((0, 74, 66), (1, 30, 98), (2, 14, 138)):
        g = np.random.default_rng(41); m = Mesh()
        if lod == 0: [tube(m, [(0, 0, -5), (math.cos(a) * 22, math.sin(a) * 22, 45), (math.cos(a) * 52, math.sin(a) * 52, 105)], (3, 2, .6), 4) for a in np.arange(6) * 1.05]
        for i in range(n): o = unit(g.normal(size=3) * (1, 1, .8) + UP * .35); r = g.uniform(.45, 1); p = o * (92, 88, 84) * r + UP * 42; p[2] = max(p[2], 6); up = unit(o + UP * .5 + g.normal(0, .3, 3)); card(m, 'hazel', p - up * sz * .4, up, unit(np.cross(up, g.normal(size=3))), sz * g.uniform(.8, 1.2), unit(o + UP * .45), (np.clip(.25 + .8 * r * smooth(-10, 95, p[2]), 0, 1), g.random(), .5, .5), .15, .5, lod == 0)
        m.save('SM_ReachBush', lod)
    for lod, n, k in ((0, 150, 1), (1, 52, 1.65)): # ivy lies on a wall in the XZ plane, facing -Y
        g = np.random.default_rng(51); m = Mesh()
        for i in range(n): z = 640 * g.random() ** 1.5; w = 165 * (1 - .62 * (z / 640)) * (1 + .3 * math.sin(z * .021)); x = g.uniform(-1, 1) * w + 30 * math.sin(z * .011); up = unit(np.array((g.normal(0, .5), -.22, 1))); s = unit(np.cross(np.array((0, -1, g.uniform(-.1, .2))), up)); card(m, 'ivy', (x, -6 - 15 * g.random(), z - 20), up, s, 78 * k * g.uniform(.75, 1.2), unit(np.array((g.normal(0, .25), -1, .45))), (.45 + .55 * g.random(), g.random(), .5, .15), -.1, .5, lod == 0)
        m.save('SM_ReachIvyWall', lod); g = np.random.default_rng(52); m = Mesh()
        for i in range(9 if not lod else 7): # strands hanging from a ledge
            x0 = -150 + 300 * i / 8 + g.uniform(-16, 16); L = g.uniform(110, 330) * (1 - .35 * abs(x0) / 150); c = int(L / (40 * k)) + 1
            for j in range(c): z = -L * j / c; up = unit(np.array((g.normal(0, .22), g.normal(-.15, .2), -1))); s = unit(np.cross(np.array((g.normal(0, .5), -1, 0)), up)); card(m, 'ivy', (x0 + 9 * math.sin(z * .03 + i), -8 - 8 * g.random(), z + 24), up, s, 62 * k * g.uniform(.8, 1.15) * (1 - .35 * j / c), unit(np.array((g.normal(0, .3), -1, .35))), (.5 + .5 * g.random(), g.random(), .5, .15 + .85 * (j / c)), 0, .5, lod == 0)
        m.save('SM_ReachIvyHang', lod)

if __name__ == '__main__':
    args = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
    for a in args or ('tex_stone', 'tex_earth', 'tex_turf', 'tex_bark', 'tex_leaf', 'stone', 'rocks', 'land', 'plants', 'trees'): globals()[a]()
    print('REACH BUILD COMPLETE', *args, f'{time.time()-T0:.1f}s', flush=True)
