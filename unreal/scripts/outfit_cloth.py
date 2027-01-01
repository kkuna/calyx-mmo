"""The Seeker's woven patterns, ported from apps/client/src/entities/seeker/clothTexture.ts. Plain numpy, no Blender.

Patterns are signed distances in cloth metres, so borders keep an even width along slashed hems and the emblem is never stretched.
The sheets hold masks instead of colours. One set of textures therefore serves every dye.
  T_Drape_Pattern  R worked thread, G bone paint, B shade and stitch channels, A fade (0.5 is neutral)
  T_Drape_Cloth    R striped weave, G banded weave, B roughness
  T_Drape_Normal   thread, couching and weave, green pointing down
"""
import numpy as np
SCALE = 1380            # pixels for a metre of cloth
WIDE, TALL = 2048, 1024
mix = lambda a, b, t: a + (b - a) * t
def smooth(a, b, x): t = np.clip((x - a) / (b - a), 0, 1); return t * t * (3 - 2 * t)
stripe = lambda v, at, half, soft: 1 - smooth(half - soft, half + soft, np.abs(v - at))
fract = lambda v: v - np.floor(v)

_L = 128; _R = np.empty(_L * _L); _s = 7
for _i in range(_L * _L): _s = _s * 16807 % 2147483647; _R[_i] = _s / 2147483647
def noise(x, y):
    """The same lattice noise as the original, so the brush wobbles in the same places."""
    ix, iy = np.floor(x).astype(int), np.floor(y).astype(int); fx, fy = x - ix, y - iy; u, v = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
    h = lambda a, b: _R[(b & 127) * _L + (a & 127)]
    return mix(mix(h(ix, iy), h(ix + 1, iy), u), mix(h(ix, iy + 1), h(ix + 1, iy + 1), u), v)

def segment(px, py, ax, ay, bx, by):
    dx, dy = bx - ax, by - ay; t = np.clip(((px - ax) * dx + (py - ay) * dy) / (dx * dx + dy * dy or 1), 0, 1); return np.hypot(px - ax - dx * t, py - ay - dy * t)

def emblem(x0, y0):
    """"The Husk and the Bloom": a broken relay ring sheltering a seed between two sepals, over three falling signal strokes."""
    x = x0 + (noise(x0 * 3.1 + 7, y0 * 3.1) - .5) * .06; y = y0 + (noise(x0 * 3.1, y0 * 3.1 + 19) - .5) * .06; ax = np.abs(x); r = np.hypot(x, y); angle = np.arctan2(ax, -y)
    d = np.where((angle > .36) & (angle < 2.5), np.abs(r - .93) - mix(.085, .045, smooth(.4, 2.5, angle)), 9.)
    seed = (ax / .2 + np.abs(y + .2) / .42 - 1) * .17; core = (ax / .075 + np.abs(y + .2) / .17 - 1) * .068
    for e in (np.maximum(seed, -core), segment(ax, y, 0, .52, .42, .12) - .075, segment(ax, y, .42, .12, .44, -.38) - .068 * (1 - .45 * smooth(.1, -.4, y)), segment(ax, y, .44, -.38, .27, -.62) - .036,
              (ax / .075 + np.abs(y + .97) / .2 - 1) * .07, segment(ax, y, 0, .76, 0, 1.3) - .055 * (1 - .6 * smooth(.8, 1.3, y)), segment(ax, y, .24, .62, .24, 1.08) - .046 * (1 - .6 * smooth(.7, 1.1, y))): d = np.minimum(d, e)
    return d

def paint(chart):
    """chart: style, w, h in pixels, minX and height in metres, outline [(x, y, trimmed)], emblem (x, y, radius) or None."""
    style, w, h, minX, height = (chart[k] for k in ('style', 'w', 'h', 'minX', 'height')); px = 1 / SCALE; soft = px * .9; width = w * px; x = minX + (np.arange(w) + .5) * px; y = (np.arange(h) + .5) * px; x, y = np.meshgrid(x, y)
    K = 1.3; REACH = .075 * K; d = np.full_like(x, REACH); o = chart['outline']; mid = minX + width / 2; along = np.zeros_like(x)  # where a pixel lies along its nearest edge: across for the hem, down for the sides
    for p, q in zip(o, o[1:] + o[:1]):
        if not p[2]: continue
        i0, i1 = [int(np.clip((v - minX) * SCALE, 0, w)) for v in (min(p[0], q[0]) - REACH, max(p[0], q[0]) + REACH)]; j0, j1 = [int(np.clip(v * SCALE, 0, h)) for v in (min(p[1], q[1]) - REACH, max(p[1], q[1]) + REACH)]; s = np.s_[j0:j1, i0:i1]
        if i1 > i0 and j1 > j0: e = segment(x[s], y[s], p[0], p[1], q[0], q[1]); near = e < d[s]; along[s] = np.where(near, x[s] if abs(q[0] - p[0]) * 2 > abs(q[1] - p[1]) else y[s], along[s]); d[s] = np.where(near, e, d[s])
    cloud, grit = noise(x * 13, y * 9), noise(x * 46 + 5, y * 31); kept = 1 - .55 * smooth(.5, .82, grit * .6 + cloud * .4 + .12 * (1 - smooth(0, .03, d)))
    M = dict(thread=np.zeros_like(x), pale=np.zeros_like(x), shade=np.zeros_like(x)); up = np.zeros_like(x)
    def lay(k, t, high=0.):
        nonlocal up; t = np.clip(t, 0, 1)
        for n in M: M[n] = mix(M[n], 1. if n == k else 0., t)
        up = mix(up, high, t)
    lay('shade', .5 * smooth(.3, 1.05, y / height + (cloud - .5) * .3) + .16 * cloud)
    if style == 'mantle':
        e = d / K; lay('shade', stripe(e, .045, .019, soft) * .85); run = np.abs(fract(along / (.03 * K)) - .5) * 2; k = (e - .031) / .026
        lay('pale', np.where((k > 0) & (k < 1), smooth(.02, .2, (1 - k) * .9 - run) * .8 * kept, 0)); lay('thread', stripe(e, .0665, .0022, soft) * .9 * kept, 1)
    elif style == 'longTail':
        v = height - y
        for at in (.155, .167, .315, .327): lay('thread', stripe(v, at, .0028, soft) * .9 * kept, 1)
        run = np.abs(fract(x / .024 + .5) - .5) * 2; k = (v - .338) / .034; lay('pale', np.where((k > 0) & (k < 1), smooth(.02, .2, 1 - k - run) * .78 * kept, 0))
    elif style == 'shortTail':
        lay('shade', .75); v = fract((y - np.abs(x - mid) * .9) / .062); fade = smooth(.03, .05, y); lay('thread', stripe(v, .5, .065, .03) * .85 * kept * fade, 1); lay('pale', stripe(v, .7, .03, .02) * .65 * kept * fade)
    elif style == 'sash':
        v = height - y
        for at in (.05, .062, .1, .24, .252): lay('thread', stripe(v, at, .0034, soft) * .9 * kept, 1)
        lay('pale', (1 - smooth(.85, 1.05, np.abs(x - mid) / .011 + np.abs(v - .08) / .0135)) * .9 * kept)
    elif style == 'ribbon': lay('thread', stripe(fract(y / .075), .5, .11, .03) * .75 * kept, 1)
    elif style == 'strap':  # the quiver's stitched strips: paired running stitches and a lozenge at each end
        dash = smooth(.28, .34, fract(y / .013)) * (1 - smooth(.86, .92, fract(y / .013))); lay('pale', stripe(np.abs(x - mid), .0052, .0011, soft) * dash * .9, 1)
    wide = {'ribbon': .0045, 'sash': .006, 'strap': .0026}.get(style, .0095 * 1.1); lay('shade', np.where(d < .03, (1 - smooth(wide + .002, wide + .002 + soft * 2, d)) * .9, 0)); lay('thread', np.where(d < .03, (1 - smooth(wide, wide + soft, d)) * kept * (.86 + .14 * np.sin((x + y) * 900)), 0), 1)
    clear = np.ones_like(x)
    if chart['emblem']:
        ex, ey, r = chart['emblem']; a, b = (x - ex) / r, (y - ey) / r; clear = smooth(1.12, 1.4, np.maximum(np.hypot(a, b), np.maximum(np.abs(a) * 1.6, np.where(b > 0, b * .82, 0)))); e = emblem(a, b) * r; worn = smooth(.16, .34, noise(x * 210, y * 46) * .7 + noise(x * 60, y * 60) * .5)
        lay('shade', (1 - smooth(.0005, .006, e)) * .6); lay('pale', (1 - smooth(-soft, soft, e)) * mix(.68, 1, worn), .5)
    # Two further weaves. A dye chooses how strongly each shows. The bound edges and the emblem's field stay plain.
    field = smooth(.012, .02, d / K) * clear; q = fract(x / .052 + .5) - .5; s1 = np.maximum(stripe(q, -.13, .075, .02), stripe(q, .17, .03, .02)); b = fract(y / .088 + .2); zig = np.abs(fract(x / .022) - .5) * .22; s2 = np.maximum(stripe(b - zig, .42, .055, .015), np.maximum(stripe(b, .2, .022, .015), stripe(b, .75, .022, .015)))
    free = np.clip(1 - M['thread'] - M['pale'], 0, 1); s1, s2 = (s * field * kept * free if style != 'strap' else s * 0 for s in (s1, s2))
    tone = .86 + .26 * cloud + (grit - .5) * .14; u, v = x * SCALE, y * SCALE; twill = np.sin((u + v) * 2 * np.pi / 6) * .5 + .5; twill = twill * (.6 + .4 * np.sin((u - v) * 2 * np.pi / 6)); ridge = .5 + .5 * np.sin((x * .7 - y) * 2 * np.pi / .0032)
    rough = np.clip(.93 - .2 * M['thread'] - .12 * M['pale'] + (grit - .5) * .08, 0, 1); H = twill * .35 + up * (1.1 + .5 * ridge)
    return np.dstack([M['thread'], M['pale'], M['shade'], tone * .5]), np.dstack([s1, s2, rough]), H

def sheets(charts):
    """Paints every chart into its place. Rows run down, as in the cloth."""
    A, B, H = np.zeros((TALL, WIDE, 4)), np.zeros((TALL, WIDE, 3)), np.zeros((TALL, WIDE)); A[..., 3] = .5; B[..., 2] = .9
    for c in charts: s = np.s_[c['y']:c['y'] + c['h'], c['x']:c['x'] + c['w']]; A[s], B[s], H[s] = paint(c)
    gx, gy = np.gradient(H, axis=1) * 1.3, np.gradient(H, axis=0) * 1.3; L = np.sqrt(gx * gx + gy * gy + 1)
    return A, B, np.dstack([.5 - gx / L / 2, .5 - gy / L / 2, .5 + .5 / L])  # rows run down here, so this green already points down
