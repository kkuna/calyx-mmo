"""Procedural trim sheets for the salvage-weaver's shade. Original motifs, no image inputs.

Every material is a horizontal strip that tiles along U. Geometry picks a strip by name, so the whole
workshop draws with two materials: `cloth` (double sided) and `hard` (timber, fibre and metal).
Colours are authored in sRGB, rows run top to bottom.
"""
import numpy as np

W = 1024
CELL = 4  # one woven block: fine enough for a curve, coarse enough to show it was counted in threads

MADDER, MADDER_DEEP = (0.655, 0.335, 0.245), (0.47, 0.225, 0.17)
OCHRE, SAND, CREAM = (0.775, 0.595, 0.35), (0.80, 0.715, 0.57), (0.875, 0.81, 0.68)
REED, UMBER = (0.345, 0.415, 0.365), (0.245, 0.185, 0.15)

CLOTH = [('madder', 256), ('ochre', 256), ('sand', 256), ('reed', 128), ('border', 192), ('teeth', 96),
         ('tapestry', 512), ('sign', 224), ('stitch', 64), ('plain', 64)]
HARD = [('timber', 224), ('bench', 128), ('carved', 64), ('rope', 64), ('basket', 96), ('winding', 96), ('copper', 80),
        ('iron', 48), ('ceramic', 80), ('leather', 48), ('clay', 32), ('yarn', 64)]


def layout(strips):
    """name -> (v at the strip's first row, v at its last row), Blender's V-up convention."""
    total, row, out = sum(h for _, h in strips), 0, {}
    for name, h in strips:
        out[name] = (1 - (row + 2.5) / total, 1 - (row + h - 2.5) / total)
        row += h
    return out


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def noise(rng, h, su, sv):
    """Periodic gaussian noise, unit deviation; su and sv are feature sizes in pixels."""
    fu, fv = np.fft.fftfreq(W)[None, :], np.fft.fftfreq(h)[:, None]
    keep = np.exp(-2 * np.pi ** 2 * ((fu * su) ** 2 + (fv * sv) ** 2))
    n = np.fft.ifft2(np.fft.fft2(rng.standard_normal((h, W))) * keep).real
    return (n - n.mean()) / (n.std() + 1e-9)


def grid(h):
    return np.meshgrid(np.arange(W) + 0.5, np.arange(h) + 0.5)


def flat(h, color):
    return np.broadcast_to(np.array(color, float), (h, W, 3)).copy()


def put(rgb, mask, color):
    m = np.asarray(mask, float)[..., None]
    rgb[:] = rgb * (1 - m) + np.array(color) * m


# ------------------------------------------------------------------------------------------------ cloth


def woven(rng, rgb, thread=4, worn=1.0):
    """Lay real-looking yarn into a flat design: over-under relief, slubs, uneven dye and rubbed knuckles."""
    h = rgb.shape[0]
    x, y = grid(h)
    i, j = np.floor(x / thread), np.floor(y / thread)
    fx, fy = np.sin(np.pi * (x / thread % 1)), np.sin(np.pi * (y / thread % 1))
    over = (i + j) % 2
    relief = np.where(over > 0, fy * (0.62 + 0.38 * fx), fx * (0.62 + 0.38 * fy))
    slub = noise(rng, h, 60, 1.2) * 0.022 + noise(rng, h, 1.2, 50) * 0.016
    dye = noise(rng, h, 70, 45) * 0.035 + noise(rng, h, 14, 14) * 0.016
    tone = 0.80 + 0.24 * relief + slub + dye
    rubbed = smooth(0.9, 2.2, noise(rng, h, 34, 20)) * relief * 0.30 * worn
    out = rgb * tone[..., None]
    out = out * (1 - rubbed[..., None]) + np.array(CREAM) * rubbed[..., None]
    return out, relief * 0.55 + slub * 3


def stitches(rgb, height, v, pitch=32, long=19, wide=5.5, color=CREAM, slant=0.0, phase=0.0):
    """Raised running stitches along U at row `v`, each pulled slightly into the cloth at its ends."""
    x, y = grid(rgb.shape[0])
    u = (x + phase) % pitch - pitch / 2
    d = np.hypot(np.maximum(np.abs(u) - long / 2 + wide / 2, 0), y - v - u * slant)
    body = smooth(wide / 2 + 0.7, wide / 2 - 0.7, d)
    shade = smooth(wide / 2 + 4, wide / 2, d) * (1 - body)
    rgb *= (1 - 0.5 * shade)[..., None]
    put(rgb, body, np.array(color))
    rgb *= (1 - body * 0.35 * np.clip((y - v - u * slant) / wide + 0.5, 0, 1))[..., None]
    height += body * 1.5 - shade * 0.5


def cells(rows, cols):
    c, r = np.meshgrid(np.arange(cols), np.arange(rows))
    return c, r


def blow(art):
    return np.kron(art, np.ones((CELL, CELL, 1)))


def paint(rows, cols, color):
    return np.broadcast_to(np.array(color, float), (rows, cols, 3)).copy()


def split_ring(art, cu, cv, r, ring, seed, core=0.62):
    """The valley sign: a machine collar broken open around a seed."""
    c, row = cells(*art.shape[:2])
    du, dv = c + 0.5 - cu, row + 0.5 - cv
    d, a = np.hypot(du, dv), np.arctan2(-dv, du)
    gap = (np.abs(a - 1.18) < 0.25) | (np.abs(a + 1.72) < 0.20)
    put(art, (d < r) & (d > r * core) & ~gap, ring)
    # The seed is a leaning almond, two arcs meeting.
    lean = du * 0.90 + dv * 0.43, dv * 0.90 - du * 0.43
    put(art, np.hypot(np.abs(lean[0]) + r * 0.34, lean[1]) < r * 0.52, seed)


def pulses(art, top, bottom, start, end, gap, color, lengths, seed=None):
    """The relay's rhythm kept as a tally: bars of uneven length, some capped with a seed stitch."""
    c, r = cells(*art.shape[:2])
    u = c - start
    beat = np.floor(u / gap).astype(int)
    size = np.take(np.array(lengths), beat % len(lengths)) * (bottom - top)
    on = (c >= start) & (c < end) & (u % gap < max(1, gap // 2))
    put(art, on & (r < bottom) & (r >= bottom - size), color)
    if seed is not None:
        cap = on & (r < bottom - size - 1) & (r >= bottom - size - 1 - max(1, gap // 2))
        put(art, cap & (r >= top), seed)


def reeds(art, cu, base, tall, spread, colors, flip=1):
    """A bank of stems bending outward from one root, heavier heads on the outer ones."""
    c, r = cells(*art.shape[:2])
    for n, color in zip((-3, -2, -1, 0, 1, 2, 3), colors):
        reach = tall * (1 - 0.085 * abs(n))
        up = (base - (r + 0.5)) * flip
        x = cu + n * 1.3 + n * spread * (np.clip(up, 0, None) / tall) ** 2
        put(art, (up > 0) & (up < reach) & (np.abs(c + 0.5 - x) < 0.95), color)
        head = cu + n * 1.3 + n * spread * (reach / tall) ** 2
        put(art, np.hypot((c + 0.5 - head) / 1.0, (up - reach) / 1.7) < 1.9, color)


def field(rng, color, accent, second, ikat=None):
    """A gore of shade cloth. U runs from mast to hem; the weaver's tallies cross it twice a repeat."""
    rows = 256 // CELL
    art = paint(rows, W // CELL, color)
    c, r = cells(rows, W // CELL)
    if ikat is not None:
        for at, wide in ((9, 3), (rows - 12, 3)):
            put(art, (r >= at) & (r < at + wide), ikat)
    shade = np.array(color) * 0.80
    for start, wide in ((34, 26), (166, 30)):
        u = c - start
        put(art, (u >= 0) & (u < wide), shade)
        put(art, ((u >= 0) & (u < 2)) | ((u >= wide - 2) & (u < wide)), accent)
        size = np.take(np.array([0.9, 0.5, 0.5, 0.75, 0.35, 0.9, 0.6, 0.35]), (r // 4) % 8) * (wide - 8)
        put(art, (r % 4 < 2) & (u >= 4) & (u < 4 + size), second if start == 34 else accent)
    for at, wide in ((104, 1), (107, 3), (112, 1), (232, 1), (235, 1)):
        put(art, (c >= at) & (c < at + wide), accent)
    rgb = blow(art)
    # Warp dyed a hank at a time: long soft streaks that bleed across the motif edges.
    rgb *= (1 + noise(rng, 256, 260, 5) * 0.050)[..., None]
    rgb, height = woven(rng, rgb)
    stitches(rgb, height, 13, color=CREAM)
    stitches(rgb, height, 243, color=CREAM, phase=11)
    return rgb, height


def border(rng):
    rows, cols = 192 // CELL, W // CELL
    art = paint(rows, cols, MADDER)
    c, r = cells(rows, cols)
    for lo, hi, color in ((0, 4, UMBER), (4, 6, OCHRE), (6, 7, UMBER), (41, 42, UMBER), (42, 44, CREAM), (44, 48, UMBER)):
        put(art, (r >= lo) & (r < hi), color)
    for k in range(2):
        reeds(art, k * 128 + 32, 41, 27, 21, (OCHRE, CREAM, REED, OCHRE, REED, CREAM, OCHRE))
        put(art, (np.hypot(c + 0.5 - (k * 128 + 96), r + 0.5 - 24) < 16.6), UMBER)
        split_ring(art, k * 128 + 96, 24, 14.6, CREAM, OCHRE)
        for side in (-1, 1):
            at = k * 128 + 96 + side * 24
            pulses(art, 12, 36, at - 4, at + 5, 4, OCHRE, (0.6, 1.0, 0.45))
    rgb, height = woven(rng, blow(art))
    stitches(rgb, height, 8, pitch=32, color=OCHRE)
    return rgb, height


def teeth(rng):
    """Narrow tally band between field and border."""
    rows, cols = 96 // CELL, W // CELL
    art = paint(rows, cols, CREAM)
    _, r = cells(rows, cols)
    pulses(art, 4, 17, 0, cols, 4, MADDER, (1.0, 0.55, 0.8, 0.55, 0.35, 1.0, 0.7, 0.35))
    for lo, hi, color in ((0, 3, UMBER), (17, 18, UMBER), (18, 22, REED), (22, 24, UMBER)):
        put(art, (r >= lo) & (r < hi), color)
    return woven(rng, blow(art))


def tapestry(rng):
    """The cloth on the loom: the broken relay standing over the valley's ridges, reeds along the creek."""
    rows, cols = 512 // CELL, W // CELL
    art = paint(rows, cols, SAND)
    c, r = cells(rows, cols)
    x = (c + 0.5) / cols * 2 * np.pi
    for lo in range(3, 58, 7):  # wind, carded in as thin uneven lines
        put(art, (np.abs(r - lo - np.round(1.6 * np.sin(x * 2 + lo))) < 1) & (np.sin(x * 3 + lo * 2.3) > -0.2), (0.80, 0.60, 0.40))
    put(art, np.hypot(c + 0.5 - 128, r + 0.5 - 47) < 42, UMBER)
    split_ring(art, 128, 47, 39, CREAM, (0.80, 0.47, 0.27), 0.68)
    ridge = lambda k, a, p: k + a * np.sin(x + p) + a * 0.55 * np.sin(2 * x + p * 2.1) + a * 0.25 * np.sin(5 * x + p)
    for height, size, phase, color, line in ((61, 9, 0.6, OCHRE, CREAM), (76, 8, 2.9, MADDER, OCHRE), (91, 6, 4.6, MADDER_DEEP, MADDER)):
        top = ridge(height, size, phase)
        put(art, r > top, color)
        for step in (4, 8, 12):
            put(art, (np.abs(r - top - step) < 0.8) & (r > top), line)
    put(art, r > 104, REED)
    for k, lo in enumerate((107, 111, 115)):
        put(art, np.abs(r - lo - np.round(1.2 * np.sin(x * 8 + k * 1.9))) < 0.9, CREAM if k == 1 else (0.42, 0.54, 0.50))
    for at in (22, 74, 190, 236):
        reeds(art, at, 119, 24, 8, (OCHRE, CREAM, OCHRE, CREAM, OCHRE, CREAM, OCHRE))
    for lo, hi, color in ((0, 3, UMBER), (119, 120, UMBER), (120, 123, OCHRE), (123, 128, UMBER)):
        put(art, (r >= lo) & (r < hi), color)
    rgb, height = woven(rng, blow(art))
    # Salvaged copper laid beside the weft.
    _, y = grid(512)
    put(rgb, ((np.floor(y / 4) % 9 == 3) & (y > 16) & (y < 400)) * 0.35, (0.80, 0.47, 0.28))
    return rgb, height


def sign(rng):
    """Two pieces cut from one length: the maker's hanging (first half) and a kneeling mat (second)."""
    rows, cols = 224 // CELL, W // CELL
    art = paint(rows, cols, MADDER)
    c, r = cells(rows, cols)
    mid = rows / 2
    for side in (r, rows - 1 - r):
        put(art, side < 3, UMBER)
        put(art, (side >= 3) & (side < 5), OCHRE)
    def across(lo, hi, color):
        put(art, (c >= lo) & (c < hi) & (r >= 5) & (r < rows - 5), color)
    across(0, 6, UMBER); across(6, 9, CREAM); across(9, 11, UMBER)
    across(66, 68, UMBER); across(68, 104, SAND); across(104, 106, UMBER); across(108, 109, OCHRE); across(111, 112, OCHRE)
    put(art, np.hypot(c + 0.5 - 39, r + 0.5 - mid) < 21, UMBER)
    split_ring(art, 39, mid, 19, CREAM, OCHRE)
    tall = np.take(np.array([0.95, 0.55, 0.75, 0.35, 0.95, 0.35, 0.75, 0.55]), ((r - 6) // 6) % 8) * 30
    put(art, (c >= 71) & (c < 71 + tall) & ((r - 6) % 6 < 3) & (r >= 6) & (r < rows - 6), MADDER_DEEP)
    put(art, (c >= 71) & (c < 74) & ((r - 6) % 6 < 3) & (r >= 6) & (r < rows - 6), REED)
    for lo in (116, 121, 127, 134):
        across(lo, lo + 1, CREAM)
    # Mat: wire-wound stripes either side of one long ripple.
    across(140, 256, OCHRE)
    for lo in range(140, 256, 2):
        near = abs(lo - 198) / 58
        if near > 0.62 and (lo // 2) % 3 == 0:
            across(lo, lo + 2, UMBER if (lo // 2) % 2 else MADDER_DEEP)
    d = np.hypot((c + 0.5 - 198) / 1.35, r + 0.5 - mid)
    for n, color in enumerate((MADDER, SAND, REED, SAND, MADDER_DEEP)):
        put(art, (d < 23 - n * 4.4) & (d >= 23 - n * 4.4 - (2.6 if n < 4 else 9)), color)
    rgb, height = woven(rng, blow(art))
    return rgb, height


def stitch(rng):
    rgb, height = woven(rng, flat(64, MADDER_DEEP))
    _, y = grid(64)
    put(rgb, (np.abs(y - 32) < 1.6) * 0.85, (0.08, 0.05, 0.04))
    height -= (np.abs(y - 32) < 2.5) * 1.2
    edge = smooth(8, 2, np.minimum(y, 64 - y))
    rgb *= (1 - 0.35 * edge)[..., None]
    stitches(rgb, height, 32, pitch=42.667, long=50, wide=8, slant=0.75, color=CREAM)
    return rgb, height


def cloth_sheet(seed=7):
    rng = np.random.default_rng(seed)
    parts = {
        'madder': field(rng, MADDER, OCHRE, CREAM),
        'ochre': field(rng, OCHRE, MADDER_DEEP, CREAM, ikat=(0.66, 0.37, 0.18)),
        'sand': field(rng, SAND, MADDER, REED, ikat=OCHRE),
        'border': border(rng), 'teeth': teeth(rng), 'tapestry': tapestry(rng), 'sign': sign(rng), 'stitch': stitch(rng),
    }
    rgb, height = woven(rng, flat(128, REED))
    stitches(rgb, height, 10, color=OCHRE)
    stitches(rgb, height, 118, color=OCHRE)
    parts['reed'] = rgb, height
    parts['plain'] = woven(rng, flat(64, CREAM))
    rgb = np.concatenate([parts[n][0] for n, _ in CLOTH])
    normal = np.concatenate([normals(parts[n][1], 0.85) for n, _ in CLOTH])
    return np.clip(rgb, 0, 1), normal


# ------------------------------------------------------------------------------------------------- hard


def timber(rng, h, pale, dark, knots):
    x, y = grid(h)
    bend, ring = noise(rng, h, 180, 30) * 5, np.zeros((h, W))
    for _ in range(knots):
        ku, kv, size = rng.uniform(0, W), rng.uniform(0.15, 0.85) * h, rng.uniform(7, 13)
        du = (x - ku + W / 2) % W - W / 2
        d = np.hypot(du / 2.1, y - kv)
        bend += np.sign(y - kv) * size * 1.6 * np.exp(-(d / (size * 2.3)) ** 2)
        ring = np.maximum(ring, smooth(size, size * 0.35, d))
    grain = noise(rng, h, 190, 1.5)
    rows = np.clip(y + bend, 0, h - 1).astype(int) % h
    cols = x.astype(int)
    grain = grain[rows, cols]
    fine = noise(rng, h, 46, 0.9)[rows, cols]
    split = smooth(1.55, 2.3, noise(rng, h, 120, 1.6)[rows, cols])
    tone = np.clip(0.5 + grain * 0.20 + fine * 0.09 + noise(rng, h, 90, 30) * 0.13, 0, 1)
    rgb = np.array(dark) * (1 - tone[..., None]) + np.array(pale) * tone[..., None]
    put(rgb, ring * 0.75, np.array(dark) * 0.55)
    put(rgb, split * 0.85, np.array(dark) * 0.28)
    height = grain * 0.5 + fine * 0.3 - split * 3 - ring * 0.8
    return rgb, height, 0.86 - 0.08 * tone, np.zeros((h, W))


def carved(rng):
    """Knife-cut reed chevrons along the bench rail, the offcuts of dye rubbed into them."""
    rgb, height, rough, metal = timber(rng, 64, (0.66, 0.50, 0.34), (0.38, 0.25, 0.16), 0)
    x, y = grid(64)
    saw = np.abs(x % 64 - 32)
    cut = np.zeros((64, W))
    for k in range(3):
        cut = np.maximum(cut, smooth(4.2, 0.8, np.abs(y - 15 - k * 11 - saw * 0.42)))
    cut = np.maximum(cut, smooth(3, 0.5, np.abs(y - 6)))
    cut = np.maximum(cut, smooth(3, 0.5, np.abs(y - 58)))
    put(rgb, cut * 0.85, np.array(MADDER_DEEP) * 0.8)
    return rgb, height - cut * 5, rough, metal


def rope(rng):
    x, y = grid(64)
    lay = np.abs(np.sin(np.pi * (x / 32 + y / 64 * 1.0)))
    fibre = noise(rng, 64, 7, 1.0)
    tone = 0.38 + 0.62 * lay ** 0.7 + fibre * 0.07
    rgb = np.array((0.82, 0.69, 0.50)) * tone[..., None]
    return rgb, lay ** 0.6 * 5 + fibre * 0.4, np.full((64, W), 0.94), np.zeros((64, W))


def basket(rng):
    h = 96
    x, y = grid(h)
    i, j = np.floor(x / 32), np.floor(y / 16)
    over = (i + j) % 2
    fx, fy = np.sin(np.pi * (x / 32 % 1)), np.sin(np.pi * (y / 16 % 1))
    weft = fy ** 0.5 * (0.35 + 0.65 * fx ** 0.6)
    warp = np.clip(np.sin(np.pi * ((x / 32 % 1) * 1.7 - 0.35)), 0, 1) ** 0.5 * 0.75
    relief = np.where(over > 0, weft, np.maximum(warp, 0.2 * fy))
    hue = np.sin(j * 12.9898 + np.floor(x / 256) * 4.1) * 0.5 + 0.5
    base = np.array((0.67, 0.49, 0.28)) * (1 - hue[..., None] * 0.3) + np.array((0.45, 0.27, 0.15)) * hue[..., None] * 0.3
    tone = 0.25 + 0.80 * relief + noise(rng, h, 12, 1.0) * 0.06
    return base * tone[..., None], relief * 6, np.full((h, W), 0.8), np.zeros((h, W))


def winding(rng):
    """Copper wire as the machines wound it, tarnished where the creek reached it."""
    h = 96
    x, y = grid(h)
    wire = np.abs(np.sin(np.pi * y / 12))
    each = np.sin(np.floor(y / 12) * 37.7) * 0.07
    tarnish = smooth(0.5, 1.9, noise(rng, h, 90, 14))
    verdigris = smooth(1.3, 2.3, noise(rng, h, 46, 9)) * (1 - wire * 0.5)
    rgb = np.array((0.93, 0.56, 0.36)) * (0.16 + 0.80 * wire ** 0.8 + each)[..., None]
    put(rgb, tarnish * 0.55, np.array((0.50, 0.27, 0.18)))
    put(rgb, verdigris * 0.7, (0.32, 0.52, 0.45))
    rough = 0.34 + 0.25 * tarnish + 0.35 * (1 - wire) + 0.2 * verdigris
    return rgb, wire ** 0.5 * 5, np.clip(rough, 0, 1), np.clip(1 - verdigris * 0.7, 0, 1)


def plate(rng, h, color, patina, rough, dent):
    hammer = noise(rng, h, 9, 9)
    stain = smooth(0.4, 1.8, noise(rng, h, 40, 18))
    scratch = smooth(2.1, 2.9, noise(rng, h, 26, 0.7))
    rgb = np.array(color) * (0.93 + hammer * 0.06)[..., None]
    put(rgb, stain * 0.6, patina)
    put(rgb, scratch * 0.5, np.clip(np.array(color) * 1.35, 0, 1))
    return rgb, hammer * dent - scratch, np.clip(rough + stain * 0.3 - scratch * 0.1, 0, 1), np.clip(1 - stain * 0.45, 0, 1)


def ceramic(rng):
    """Machine shell: fired white, chipped to dark core along its edges, index marks nobody can read."""
    h = 80
    x, y = grid(h)
    rgb = np.array((0.72, 0.68, 0.59)) * (1 + noise(rng, h, 60, 24) * 0.035)[..., None]
    grime = smooth(0.2, 2.0, noise(rng, h, 50, 12))
    put(rgb, grime * 0.45, (0.50, 0.41, 0.30))
    seam = (np.abs(x % 256 - 128) < 1.6) | (np.abs(y - 58) < 1.3)
    marks = (y > 16) & (y < 27) & (x % 256 > 30) & (x % 256 < 92) & (np.floor(x / 7) % 3 != 1)
    put(rgb, marks * 0.8, REED)
    chip = smooth(1.7, 2.1, noise(rng, h, 13, 8) + smooth(10, 2, np.minimum(y, h - y)) * 1.1)
    put(rgb, seam * 0.8, (0.16, 0.14, 0.13))
    put(rgb, chip, (0.40, 0.335, 0.275))
    return rgb, -chip * 3 - seam * 4.0, 0.40 + 0.35 * np.maximum(chip, grime), np.zeros((h, W))


def leather(rng):
    h = 48
    crease = noise(rng, h, 16, 3)
    rgb = np.array((0.45, 0.275, 0.165)) * (0.95 + crease * 0.10 + noise(rng, h, 60, 20) * 0.08)[..., None]
    height = crease * 0.6
    stitches(rgb, height, 8, pitch=25.6, long=15, wide=4.5)
    stitches(rgb, height, 40, pitch=25.6, long=15, wide=4.5)
    return rgb, height, 0.68 + crease * 0.04, np.zeros((h, W))


def clay(rng):
    rgb = flat(32, (0.68, 0.45, 0.32)) * (1 + noise(rng, 32, 120, 1.5) * 0.06)[..., None]
    return rgb, noise(rng, 32, 120, 1.5) * 0.5, np.full((32, W), 0.82), np.zeros((32, W))


def yarn(rng):
    """Undyed strands; vertex colour carries the dye."""
    x, y = grid(64)
    strand = np.abs(np.sin(np.pi * (y / 8 + 0.25 * np.sin(x / W * np.pi * 8))))
    twist = np.sin(2 * np.pi * (x / 16 + y / 8)) * 0.5 + 0.5
    tone = 0.42 + 0.50 * strand ** 0.7 + 0.10 * twist
    return flat(64, (1, 0.985, 0.95)) * tone[..., None], strand * 4 + twist, np.full((64, W), 0.95), np.zeros((64, W))


def hard_sheet(seed=19):
    rng = np.random.default_rng(seed)
    parts = {
        'timber': timber(rng, 224, (0.745, 0.655, 0.54), (0.42, 0.33, 0.25), 7),
        'bench': timber(rng, 128, (0.77, 0.595, 0.41), (0.45, 0.305, 0.20), 3),
        'carved': carved(rng), 'rope': rope(rng), 'basket': basket(rng), 'winding': winding(rng),
        'copper': plate(rng, 80, (0.80, 0.49, 0.31), (0.33, 0.47, 0.41), 0.36, 1.2),
        'iron': plate(rng, 48, (0.36, 0.34, 0.33), (0.38, 0.19, 0.11), 0.46, 0.8),
        'ceramic': ceramic(rng), 'leather': leather(rng), 'clay': clay(rng), 'yarn': yarn(rng),
    }
    rgb = np.concatenate([parts[n][0] for n, _ in HARD])
    normal = np.concatenate([normals(parts[n][1], 0.5) for n, _ in HARD])
    rough, metal = (np.concatenate([parts[n][k] for n, _ in HARD]) for k in (2, 3))
    orm = np.stack([np.ones_like(rough), np.clip(rough, 0.05, 1), np.clip(metal, 0, 1)], -1)
    return np.clip(rgb, 0, 1), normal, orm


def normals(height, strength):
    """Tangent-space normals, +Y towards the top of the image as glTF expects."""
    du = (np.roll(height, -1, 1) - np.roll(height, 1, 1)) * 0.5 * strength
    dv = np.gradient(height, axis=0) * strength
    n = np.stack([-du, dv, np.ones_like(du)], -1)
    return n / np.linalg.norm(n, axis=-1, keepdims=True) * 0.5 + 0.5
