"""Draws docs/images/world-plan.png and prints the walking times quoted in docs/09-world-plan.md.

Coordinates are metres from today's world origin: east, north. In Unreal, X = east * 100 and Y = -north * 100.
Two steps, because Blender's Python has numpy and the system one has Pillow:

    <blender>/5.3/python/bin/python.exe scripts/world_plan_map.py land
    python scripts/world_plan_map.py
"""
from pathlib import Path
import math
import sys

OUT = Path(__file__).resolve().parents[2] / "docs" / "images" / "world-plan.png"
LAND = Path(__file__).resolve().parents[1] / "cache" / "world-plan-land.rgb"
JOG = 5.5                                   # CalyxCharacter.cpp, MaxWalkSpeed
WEST, EAST, SOUTH, NORTH = -450, 990, -500, 860
PX = 1.5

REGIONS = {
    "reach": [(-345, 20), (-300, 130), (-215, 185), (-90, 150), (20, 190), (120, 175), (225, 130), (300, 45), (305, -60),
              (235, -125), (190, -235), (60, -285), (-80, -215), (-215, -190), (-325, -95)],
    "redrock": [(335, 35), (440, 75), (560, 60), (690, 85), (800, 30), (870, -90), (865, -240), (790, -370), (640, -430),
                (500, -400), (400, -310), (365, -170), (325, -70)],
    "frost": [(-205, 335), (-90, 320), (70, 365), (215, 350), (340, 400), (460, 455), (480, 590), (400, 690), (230, 735),
              (50, 725), (-110, 680), (-215, 580), (-250, 440)],
    "crater": [(590, 480), (665, 385), (790, 365), (885, 440), (915, 570), (860, 690), (740, 735), (630, 690), (575, 600)],
}
BASE = {"reach": 4, "redrock": 18, "frost": 88, "crater": 104}

ROADS = {
    # name: (points, kind)
    "East road": ([(17, 23), (34, 44), (81, 52), (108, 53), (150, 30), (215, -5), (290, -22), (345, -35), (400, -70), (455, -140), (520, -205)], "road"),
    "Foundry road": ([(520, -205), (565, -150), (600, -95), (640, -50)], "road"),
    "Vault cut": ([(640, -50), (700, -95), (745, -130), (800, -165)], "trail"),
    "Raider loop": ([(520, -205), (560, -290), (640, -345), (725, -310), (770, -235), (800, -165)], "trail"),
    "Freight road": ([(-20, 22), (-30, 0), (-49, -1), (-62, 6), (-76, 4), (-90, -2), (-107, 3)], "road"),
    "High road": ([(-107, 3), (-165, 25), (-225, 75), (-268, 150), (-262, 225), (-225, 280), (-185, 345), (-140, 400), (-75, 425)], "road"),
    "Ice road": ([(-75, 425), (10, 430), (85, 455), (150, 520), (215, 580), (305, 600)], "trail"),
    "Titan walk": ([(-75, 425), (-95, 500), (-60, 570), (30, 625), (130, 655), (225, 640), (305, 600)], "trail"),
    "Storm crossing": ([(305, 600), (380, 560), (450, 545), (530, 570), (600, 575), (655, 545)], "trail"),
    "Crater floor": ([(655, 545), (700, 565), (755, 555)], "trail"),
    "Ash stair": ([(700, 420), (712, 330), (690, 235), (705, 150), (665, 50), (640, -50)], "late"),
    "Meadow path": ([(-31, -6), (-51, -17), (-67, -20), (-86, -22), (-106, -31), (-120, -50), (-134, -72), (-180, -95), (-240, -40), (-225, 75)], "trail"),
    "Ridge path": ([(-31, 17), (-51, 27), (-76, 32), (-93, 22), (-107, 3)], "trail"),
    "Lake path": ([(28, -2), (35, -60), (30, -120), (62, -165), (130, -150), (180, -80), (215, -5)], "trail"),
    "Dish steps": ([(-15, 30), (-22, 60), (-52, 92)], "trail"),
    "Surveyor's hill": ([(34, 44), (60, 95), (130, 120), (175, 85), (150, 30)], "trail"),
}
# Past Sunreach it is the creek that is already there: in under the north bank, past Relay 1, out to the southeast.
RIVER = [(95, 455), (70, 405), (58, 345), (72, 285), (48, 225), (55, 165), (38, 100), (27, 72), (23, 60), (30, 36), (34, 17), (33, 3), (32, -7),
         (33, -17), (38, -24), (47, -30), (60, -33), (74, -58), (72, -105), (84, -150), (85, -185)]
LAKE = [(40, -185), (80, -170), (125, -185), (140, -220), (105, -250), (55, -245), (30, -215)]
TITAN = [(-35, 700), (30, 742), (110, 768), (190, 762), (265, 738), (318, 700)]
# Hills that stand alone: east, north, height, radius.
KNOLLS = [(-52, 92, 13, 34), (130, 120, 17, 52)]
AQUEDUCT = [(45, 5), (105, -38), (170, -62), (240, -58), (310, -42), (390, -20), (480, -18), (560, -35), (622, -45)]

# east, north, label, symbol, label side
PLACES = [
    (-52, 92, "The Dish", "ruin", "n"), (-3, 23, "Sunreach", "town", "n"), (40, 0, "Relay 1", "relay", "e"), (-107, 3, "West Depot", "fight", "s"),
    (-225, 75, "Broken Overpass", "ruin", "w"), (-180, -95, "Sower Fields", "herd", "s"), (62, -200, "Reed Lake", "herd", "s"),
    (130, 120, "Surveyor's Hill", "fight", "n"), (290, -22, "Aqueduct Gate", "ruin", "s"),
    (520, -205, "Sunk Street", "town2", "w"), (560, -290, "Relay 2", "relay", "w"), (640, -50, "Foundry", "fight", "n"),
    (725, -310, "Raider Yard", "fight", "s"), (800, -165, "Forge-Vault Alpha", "vault", "n"),
    (-75, 425, "Snowshed Camp", "town2", "n"), (-60, 570, "Relay 3", "relay", "w"), (150, 520, "Frozen Channel", "fight", "s"),
    (305, 600, "Cradle Bunker 09", "vault", "n"), (450, 545, "Storm Crossing", "fight", "s"),
    (655, 545, "Relay 4", "relay", "w"), (755, 555, "Transmitter", "boss", "n"),
]


def length(points):
    return sum(math.dist(a, b) for a, b in zip(points, points[1:]))


def clock(metres):
    s = int(round(metres / JOG / 5) * 5)
    return f"{s // 60}:{s % 60:02d}"


def area(poly):
    return abs(sum(a[0] * b[1] - b[0] * a[1] for a, b in zip(poly, poly[1:] + poly[:1]))) / 2


def smooth(points, steps=10, closed=False):
    """Catmull-Rom through the points."""
    p = [points[-1], *points, points[0], points[1]] if closed else [points[0], *points, points[-1]]
    out = []
    for i in range(1, len(p) - 2):
        a, b, c, d = p[i - 1:i + 3]
        for k in range(steps):
            t = k / steps
            out.append(tuple(.5 * (2 * b[j] + (c[j] - a[j]) * t + (2 * a[j] - 5 * b[j] + 4 * c[j] - d[j]) * t * t
                                   + (3 * b[j] - a[j] - 3 * c[j] + d[j]) * t ** 3) for j in (0, 1)))
    return out if closed else out + [tuple(points[-1])]


W, H = int((EAST - WEST) * PX), int((NORTH - SOUTH) * PX)


def at(p):
    return (p[0] - WEST) * PX, (NORTH - p[1]) * PX


COARSE = 4                                  # distances are smooth, so measure every fourth pixel


def enlarge(a, curve=False):
    """Stretch a coarse grid over the whole image."""
    def axis(n, size):
        t = np.linspace(0, n - 1.001, size)
        i = t.astype(int)
        f = t - i
        return i, (f * f * (3 - 2 * f) if curve else f)
    y, fy = axis(a.shape[0], H)
    x, fx = axis(a.shape[1], W)
    rows = a[y] * (1 - fy[:, None]) + a[y + 1] * fy[:, None]
    return rows[:, x] * (1 - fx) + rows[:, x + 1] * fx


def gap(points, closed=False):
    """Metres from each coarse pixel to a line. Negative inside a closed one."""
    e, n = np.meshgrid(np.linspace(WEST, EAST, W // COARSE), np.linspace(NORTH, SOUTH, H // COARSE))
    pts = smooth(points, 5, closed)
    best, inside = np.full(e.shape, 1e18), np.zeros(e.shape, bool)
    for a, b in zip(pts, pts[1:] + pts[:1] if closed else pts[1:]):
        dx, dy = b[0] - a[0], b[1] - a[1]
        t = np.clip(((e - a[0]) * dx + (n - a[1]) * dy) / (dx * dx + dy * dy + 1e-9), 0, 1)
        best = np.minimum(best, (e - a[0] - t * dx) ** 2 + (n - a[1] - t * dy) ** 2)
        if closed and a[1] != b[1]:
            inside ^= ((a[1] > n) != (b[1] > n)) & (e < dx * (n - a[1]) / dy + a[0])
    return np.sqrt(best) * np.where(inside, -1, 1)


def fade(d, blur):
    t = np.clip(.5 - d / (4 * blur), 0, 1)
    return enlarge(t * t * (3 - 2 * t))


def mask(poly, blur):
    return fade(gap(poly, True), blur)


def line(points, width, blur):
    return fade(gap(points) - width / 2, blur)


def noise(cell, seed):
    rng = np.random.default_rng(seed)
    return enlarge(rng.random((int(H / PX / cell) + 3, int(W / PX / cell) + 3)), True)


def perlin(cell, seed, bend=None):
    """Gradient noise from about -1 to 1. Bend shifts where it is read, in metres, which breaks up the grid."""
    rng = np.random.default_rng(seed)
    turn = rng.random((int((NORTH - SOUTH + 400) / cell) + 3, int((EAST - WEST + 400) / cell) + 3)) * 2 * np.pi
    x = np.broadcast_to(np.linspace(200, 200 + EAST - WEST, W)[None], (H, W))
    y = np.broadcast_to(np.linspace(200, 200 + NORTH - SOUTH, H)[:, None], (H, W))
    if bend is not None:
        x, y = x + bend[0], y + bend[1]
    x, y = x / cell, y / cell
    i, j = np.floor(x).astype(int), np.floor(y).astype(int)
    u, v = x - i, y - j
    dot = lambda a, b: np.cos(turn[j + b, i + a]) * (u - a) + np.sin(turn[j + b, i + a]) * (v - b)
    f, g = u ** 3 * (u * (u * 6 - 15) + 10), v ** 3 * (v * (v * 6 - 15) + 10)
    top = dot(0, 0) * (1 - f) + dot(1, 0) * f
    return 1.5 * (top * (1 - g) + (dot(0, 1) * (1 - f) + dot(1, 1) * f) * g)


def relief():
    soft = {k: mask(v, 15) for k, v in REGIONS.items()}
    inside = np.clip(sum(soft.values()), 0, 1)
    passes = np.clip(sum(line(pts, 24, 9) for pts, _ in ROADS.values()) * 1.25, 0, 1)
    open_ground = np.clip(np.maximum(inside, passes), 0, 1)
    wide = {k: mask(v, 130) for k, v in REGIONS.items()}
    total = sum(wide.values()) + 1e-4
    floor = sum(BASE[k] * wide[k] for k in wide) / total
    bend = 34 * perlin(120, 2), 34 * perlin(120, 4)
    ridged, keep = 0, 1
    for cell, size, seed in ((190, 1, 3), (95, .5, 7), (48, .25, 11), (24, .12, 19), (12, .05, 29)):
        crest = np.clip(1 - np.abs(perlin(cell, seed, bend)) * 1.5, 0, 1) ** 2
        ridged, keep = ridged + size * crest * keep, np.clip(crest * 1.5, .15, 1)
    north = np.linspace(1, 0, H)[:, None]
    hill = (62 + 88 * north) * ridged + 20
    z = floor + hill * (1 - open_ground) ** 1.35
    z += open_ground * (5 * noise(60, 5) + 2.5 * noise(20, 6))
    # Mesas step, the crater is a bowl, the river has cut a bed.
    mesa = soft["redrock"] * 22 * (1 - passes) * sum(1 / (1 + np.exp(-(perlin(85, 23, bend) - t) * 26)) for t in (.12, .4))
    z += mesa
    yy, xx = np.mgrid[0:H, 0:W]
    cx, cy = at((755, 555))
    r = np.hypot(xx - cx, yy - cy) / PX
    z += 52 * np.exp(-((r - 178) / 26) ** 2) * (1 - passes) - 30 * np.exp(-(r / 110) ** 2)
    for e, n, up, wide in KNOLLS:
        kx, ky = at((e, n))
        z += up * np.exp(-((np.hypot(xx - kx, yy - ky) / PX / wide * 1.5) ** 2))
    z -= 9 * line(RIVER, 12, 5)
    return z, soft, passes, r


def paint():
    z, soft, passes, r = relief()
    gy, gx = np.gradient(z, 1 / PX)
    shade = np.clip((1 + .95 * (gx * .66 + gy * .66)) / np.sqrt(1 + .55 * (gx ** 2 + gy ** 2)), .25, 1.7)
    col = lambda h: np.array([int(h[i:i + 2], 16) for i in (0, 2, 4)], float)
    grain = noise(6, 31)[..., None]
    yy = np.linspace(1, 0, H)[:, None, None]
    wild = col("5d6f4c") * (1 - yy) + col("8f9aa0") * yy
    east = np.clip((np.linspace(WEST, EAST, W)[None, :, None] - 170) / 300, 0, 1) * np.clip((.62 - yy) / .2, 0, 1)
    img = wild * (1 - east) + col("a2684a") * east
    tint = {"reach": ("7f9a4e", "a5ad5e"), "redrock": ("c57a4c", "dba471"), "frost": ("dde6ea", "f5f7f6"), "crater": ("4b434b", "6b5557")}
    for k, (a, b) in tint.items():
        g = noise(38, BASE[k])[..., None]
        m = np.clip(soft[k] * 1.35 - .15, 0, 1)[..., None]
        img = img * (1 - m) + (col(a) * (1 - g) + col(b) * g) * m
    snow = np.clip((z - 118) / 45, 0, 1)[..., None] * np.clip((yy - .45) / .18, 0, 1)
    img = img * (1 - snow) + col("f3f5f6") * snow
    woods = (np.clip(soft["reach"] * 2, 0, 1) * np.clip(1.15 - soft["reach"], 0, 1) * (noise(13, 41) > .47))[..., None] * .55
    img = img * (1 - woods) + col("3e5a37") * woods
    img *= (shade[..., None] * .72 + .3) * (.95 + .1 * grain)
    veins = (np.abs(noise(46, 77) - .5) < .012) & (soft["crater"] > .75)
    img[veins] = col("e0483d")
    LAND.write_bytes(np.clip(img, 0, 255).astype(np.uint8).tobytes())


def font(name, size):
    return ImageFont.truetype(f"C:/Windows/Fonts/{name}.ttf", size)


def text(d, xy, s, f, fill="#fffaf0", edge="#1d221e", w=3, anchor="mm"):
    d.text(xy, s, font=f, fill=fill, stroke_width=w, stroke_fill=edge, anchor=anchor)


def spaced(d, xy, s, f, gap, fill, edge):
    w = sum(d.textlength(c, font=f) + gap for c in s) - gap
    x = xy[0] - w / 2
    for c in s:
        d.text((x, xy[1]), c, font=f, fill=fill, stroke_width=4, stroke_fill=edge, anchor="lm")
        x += d.textlength(c, font=f) + gap


def draw():
    img = Image.frombytes("RGB", (W, H), LAND.read_bytes())
    d = ImageDraw.Draw(img)
    path = lambda p: [at(q) for q in smooth(p)]
    d.line(path(RIVER), fill="#d3e7df", width=12, joint="curve")
    d.line(path(RIVER), fill="#3f9aa6", width=8, joint="curve")
    d.polygon([at(p) for p in smooth(LAKE, closed=True)], fill="#3f9aa6", outline="#cfe6df", width=2)
    pts = path(AQUEDUCT)
    d.line(pts, fill="#3c3a35", width=3)
    step = 0
    for a, b in zip(pts, pts[1:]):
        step += math.dist(a, b)
        if step > 15:
            step = 0
            d.rectangle((b[0] - 4, b[1] - 4, b[0] + 4, b[1] + 4), fill="#e5dfcf", outline="#3c3a35")
    for points, kind in ROADS.values():
        p = path(points)
        if kind == "road":
            d.line(p, fill="#4a3c2b", width=11, joint="curve")
            d.line(p, fill="#f0dfb4", width=6, joint="curve")
        else:
            on, run = True, 0
            for a, b in zip(p, p[1:]):
                n = max(1, int(math.dist(a, b) / 2))
                for i in range(n):
                    run += math.dist(a, b) / n
                    if run > (11 if on else 8):
                        run, on = 0, not on
                    if on:
                        x, y = a[0] + (b[0] - a[0]) * i / n, a[1] + (b[1] - a[1]) * i / n
                        c = "#ff7a5c" if kind == "late" else "#f7ead0"
                        d.ellipse((x - 3.6, y - 3.6, x + 3.6, y + 3.6), fill="#3a3128")
                        d.ellipse((x - 2.3, y - 2.3, x + 2.3, y + 2.3), fill=c)
    # The Titan lies along Frostveil's crest.
    d.line(path(TITAN), fill="#2e353b", width=15, joint="curve")
    for i, p in enumerate(smooth(TITAN, 3)):
        x, y = at(p)
        d.line((x, y, x + (i - 8) * 2.2, y + 30 - abs(i - 8) * 1.5), fill="#2e353b", width=6)
    hx, hy = at((-50, 692))
    d.polygon([(hx - 26, hy + 8), (hx - 12, hy - 14), (hx + 20, hy - 12), (hx + 24, hy + 10), (hx - 4, hy + 18)], fill="#2e353b")
    d.ellipse((hx - 9, hy - 4, hx - 1, hy + 4), fill="#68d6dc")
    # Today's playable ground.
    a, b = at((-84, 48.5)), at((0, -48.5))
    r = 48.5 * PX
    d.rounded_rectangle((a[0] - r, a[1], b[0] + r, b[1]), radius=r, outline="#ffd34d", width=4)
    small, name, big = font("seguisb", 19), font("seguisb", 23), font("georgiab", 40)
    note = font("segoeui", 19)
    text(d, (a[0] - r - 6, a[1] - 3), "Finished ground", small, "#ffd34d", anchor="rs")
    for p, s, f, e, sub in (((-150, -262), "EMERALD REACH", "#f4f7d8", "#34481f", "Levels 1–6"), ((600, -462), "REDROCK RUINS", "#ffe3c4", "#6a2f19", "Levels 6–12"),
                            ((60, 822), "FROSTVEIL RIDGE", "#ffffff", "#3d5566", "Levels 12–17"), ((742, 800), "SIGNAL CRATER", "#ffd5cc", "#3a2023", "Levels 17–20")):
        x, y = at(p)
        spaced(d, (x, y), s, big, 5, f, e)
        text(d, (x, y + 36), sub, name, f, e)
    text(d, at((120, 690)), "The Titan", name, "#ffffff", "#2e353b")
    mark = {"town": "#ffd34d", "town2": "#ffe9a3", "relay": "#55dbe0", "fight": "#ff8a5c", "ruin": "#e5dfcf", "herd": "#b6dd7a", "vault": "#b9a2ff", "boss": "#ff4b47"}
    for e, n, label, kind, side in PLACES:
        x, y = at((e, n))
        q = 15 if kind in ("town", "boss") else 10
        if kind in ("relay", "vault"):
            d.polygon([(x, y - q - 3), (x + q + 1, y + q - 2), (x - q - 1, y + q - 2)], fill=mark[kind], outline="#1d221e", width=3)
        elif kind in ("town", "town2"):
            d.polygon([(x - q, y + q), (x - q, y - 2), (x, y - q - 3), (x + q, y - 2), (x + q, y + q)], fill=mark[kind], outline="#1d221e", width=3)
        else:
            d.ellipse((x - q, y - q, x + q, y + q), fill=mark[kind], outline="#1d221e", width=3)
        off = {"n": (0, -q - 17, "mm"), "s": (0, q + 16, "mm"), "e": (q + 9, 0, "lm"), "w": (-q - 9, 0, "rm")}[side]
        text(d, (x + off[0], y + off[1]), label, font("seguisb", 29) if kind == "town" else name, anchor=off[2])
    for p, s in (((84, 300), "Meltwater"), ((200, -82), "Old aqueduct"), ((-300, 250), "High road"), ((150, 66), "East road"), ((762, 200), "Ash stair")):
        text(d, at(p), s, font("segoeuii", 20), "#fff6dd")
    # Key, scale and north.
    box = (24, H - 318, 372, H - 24)
    shade = Image.new("RGBA", img.size)
    ImageDraw.Draw(shade).rounded_rectangle(box, 10, fill=(24, 29, 26, 225))
    img.paste(shade, (0, 0), shade)
    rows = [("relay", "Relay tower, fast travel"), ("town2", "Settlement or shelter"), ("fight", "Main hunt"), ("herd", "Peaceful work, gathering"), ("ruin", "Ruin to cross"), ("vault", "Group dungeon"), ("boss", "Story end and raid")]
    for i, (kind, s) in enumerate(rows):
        x, y = 52, H - 292 + i * 27
        if kind in ("relay", "vault"):
            d.polygon([(x, y - 9), (x + 10, y + 8), (x - 10, y + 8)], fill=mark[kind])
        elif kind == "town2":
            d.polygon([(x - 9, y + 8), (x - 9, y - 1), (x, y - 9), (x + 9, y - 1), (x + 9, y + 8)], fill=mark[kind])
        else:
            d.ellipse((x - 8, y - 8, x + 8, y + 8), fill=mark[kind])
        d.text((78, y), s, font=note, fill="#f4efe2", anchor="lm")
    y = H - 100
    d.line((40, y, 64, y), fill="#f0dfb4", width=6)
    d.text((78, y), "Road", font=note, fill="#f4efe2", anchor="lm")
    for i in range(3):
        d.ellipse((170 + i * 11, y - 3, 176 + i * 11, y + 3), fill="#f7ead0")
        d.ellipse((262 + i * 11, y - 3, 268 + i * 11, y + 3), fill="#ff7a5c")
    d.text((208, y), "Trail", font=note, fill="#f4efe2", anchor="lm")
    d.text((300, y), "Later", font=note, fill="#f4efe2", anchor="lm")
    y = H - 62
    d.line((40, y, 40 + 200 * PX, y), fill="#f4efe2", width=4)
    for i in range(3):
        d.line((40 + i * 100 * PX, y - 7, 40 + i * 100 * PX, y + 7), fill="#f4efe2", width=4)
    d.text((40, y + 21), "200 m, about 35 seconds on foot", font=note, fill="#f4efe2", anchor="lm")
    x, y = W - 62, 74
    d.polygon([(x, y - 40), (x + 15, y + 12), (x, y + 2), (x - 15, y + 12)], fill="#fffaf0", outline="#1d221e", width=3)
    text(d, (x, y + 34), "N", font("georgiab", 30))
    OUT.parent.mkdir(exist_ok=True)
    img.save(OUT, optimize=True)
    print(OUT, img.size, f"{OUT.stat().st_size / 1e6:.1f} MB")


def measure():
    L = {k: length(smooth(v[0])) for k, v in ROADS.items()}
    print({k: round(v) for k, v in L.items()})
    upto = lambda name, p: length(smooth(ROADS[name][0][:ROADS[name][0].index(p) + 1]))
    town = 20                                # from the middle of the lane to either gate
    gate = town + upto("East road", (345, -35))
    street = town + L["East road"]
    snow = town + L["Freight road"] + L["High road"]
    bunker = snow + L["Ice road"]
    sender = bunker + L["Storm crossing"] + L["Crater floor"]
    for n, m in (("Relay 1", town + math.dist((17, 23), (40, 0))), ("West Depot", town + L["Freight road"]), ("Redrock border", gate), ("Sunk Street", street),
                 ("Foundry", street + L["Foundry road"]), ("Forge-Vault Alpha", street + L["Foundry road"] + L["Vault cut"]), ("Snowshed Camp", snow),
                 ("Bunker 09", bunker), ("Transmitter by Frostveil", sender),
                 ("Transmitter by Ash stair", street + L["Foundry road"] + L["Ash stair"] + math.dist((700, 420), (755, 555)))):
        print(f"{n:26} {m:6.0f} m  {clock(m)}")
    for k, p in REGIONS.items():
        xs, ys = zip(*p)
        print(f"{k:8} {max(xs) - min(xs)} x {max(ys) - min(ys)} m  {area(p) / 1e4:.1f} ha")
    print("all", round(sum(map(area, REGIONS.values())) / 1e4, 1), "ha; today", round((math.pi * 48.5 ** 2 + 84 * 97) / 1e4, 2), "ha")


if __name__ == "__main__":
    if sys.argv[1:] == ["land"]:
        import numpy as np
        paint()
    else:
        from PIL import Image, ImageDraw, ImageFont
        measure()
        draw()
