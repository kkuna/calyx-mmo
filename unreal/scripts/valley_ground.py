"""Shapes the ground of the whole valley from the points that draw docs/images/world-plan.png.

    python scripts/reach_layout.py --old          once the C++ layout of the first region has changed
    <blender>/5.3/python/bin/python.exe scripts/valley_ground.py ground
    python scripts/reach_layout.py
    python scripts/planting_check.py              where the woods and the old fields are, for the ground's colours
    <blender>/5.3/python/bin/python.exe scripts/valley_ground.py mesh
    python scripts/local_runtime.py valley_import.py
    python scripts/check_navigation.py --bake

When only colours changed, run the last three without `ground`, with valley_colour_import.py in place of valley_import.py and no bake.

`ground` writes Calyx/Content/Hunt/Valley/Valley.ground: a height every 2 m, how far inside the walkable ground each point is, how far from
a road, the walls behind the closing banks, and the roads themselves. CalyxValley.h reads it. `mesh` turns it into assets/valley/mesh.
In here distances are metres east and north, as on the map. See design/valley.md.
"""
from pathlib import Path
import hashlib
import json
import math
import struct
import sys
import time

import numpy as np

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parent))
import world_plan_map as M

UNREAL = Path(__file__).resolve().parents[1]
LAYOUT = UNREAL / "assets/reach/layout"
WORK = UNREAL / "assets/valley/work"
MESH = UNREAL / "assets/valley/mesh"
OUT = UNREAL / "Calyx/Content/Hunt/Valley/Valley.ground"
T0 = time.time()

STEP = 2
COLS, ROWS = (M.EAST - M.WEST) // STEP + 1, (M.NORTH - M.SOUTH) // STEP + 1
M.np, M.PX, M.W, M.H, M.COARSE = np, 1 / STEP, COLS, ROWS, 2
E, N = np.meshgrid(np.linspace(M.WEST, M.EAST, COLS), np.linspace(M.NORTH, M.SOUTH, ROWS))

KEPT, JOINED = 50, 56                       # CalyxValley.h: today's ground is untouched this far from its middle line
PASS = 11                                   # half the width of the way through a ridge
BANK = 9                                    # how high the ground steps up where the valley closes
WALL = -5                                   # the invisible wall stands this far behind the foot of that bank
HALF = {"road": 2.6, "trail": 1.5, "late": 2.0}   # half the trodden width
GRADE = {"road": .17, "trail": .30, "late": .34}  # steepest climb along it
SHOULDER = {"road": 11, "trail": 8, "late": 9}
# Level ground for what will stand there: east, north, radius.
PADS = [(520, -205, 34), (640, -50, 36), (560, -290, 14), (725, -310, 30), (800, -165, 24), (-75, 425, 30), (-60, 570, 14), (305, 600, 24),
        (655, 545, 14), (755, 555, 34), (-225, 75, 12), (-180, -95, 40), (290, -22, 14), (450, 545, 22), (150, 520, 20)]
# Water height down the river, at its points on the map. It drops over a fall where it leaves Frostveil and another where it enters the Reach.
FALLS = [(95, 455, 86.5), (70, 405, 85), (58, 345, 83.5), (63, 325, 62), (72, 285, 48), (48, 225, 32), (52, 192, 24), (54, 184, 7), (55, 165, 5.5),
         (38, 100, 1.2), (27, 72, -.5), (23, 60, -.95), (60, -33, -.95), (74, -58, -1.1), (84, -150, -1.5), (85, -185, -1.6)]
LAKE_WATER = -1.6
CREST = 186                                 # the ridge the Titan lies on


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def spine(e, n):
    """Metres from the line WestReach.h draws through today's ground."""
    return np.hypot(e - np.clip(e, -84, 0), n)


def nearest(pts, e=E, n=N):
    """Distance to a line, and how far along it the closest point is."""
    best, along, run = np.full(e.shape, 1e18), np.zeros(e.shape), 0.
    for a, b in zip(pts, pts[1:]):
        dx, dy = b[0] - a[0], b[1] - a[1]
        size = math.hypot(dx, dy)
        if size < 1e-6:
            continue
        t = np.clip(((e - a[0]) * dx + (n - a[1]) * dy) / size ** 2, 0, 1)
        d = (e - a[0] - t * dx) ** 2 + (n - a[1] - t * dy) ** 2
        on = d < best
        best, along = np.where(on, d, best), np.where(on, run + t * size, along)
        run += size
    return np.sqrt(best), along


def close(pts, far=90.):
    """The same over the whole map, but only worked out within this far of the line."""
    best, along, run = np.full(E.shape, 1e9), np.zeros(E.shape), 0.
    for a, b in zip(pts, pts[1:]):
        i0, i1 = int((min(a[0], b[0]) - far - M.WEST) / STEP), int((max(a[0], b[0]) + far - M.WEST) / STEP) + 2
        j0, j1 = int((M.NORTH - max(a[1], b[1]) - far) / STEP), int((M.NORTH - min(a[1], b[1]) + far) / STEP) + 2
        box = np.s_[max(j0, 0):max(j1, 0), max(i0, 0):max(i1, 0)]
        d, t = nearest([a, b], E[box], N[box])
        on = d < best[box]
        best[box], along[box] = np.where(on, d, best[box]), np.where(on, run + t, along[box])
        run += math.dist(a, b)
    return best, along


def inside(poly):
    """Metres inside a region. Negative outside."""
    pts = M.smooth(poly, 6, True)
    d, _ = close(pts + pts[:1], 200.)
    odd = np.zeros(E.shape, bool)
    for a, b in zip(pts, pts[1:] + pts[:1]):
        if a[1] != b[1]:
            odd ^= ((a[1] > N) != (b[1] > N)) & (E < (b[0] - a[0]) * (N - a[1]) / (b[1] - a[1]) + a[0])
    return np.where(odd, d, -d)


def sample(field, e, n):
    x, y = (np.asarray(e, float) - M.WEST) / STEP, (M.NORTH - np.asarray(n, float)) / STEP
    i, j = np.clip(x.astype(int), 0, COLS - 2), np.clip(y.astype(int), 0, ROWS - 2)
    u, v = x - i, y - j
    return (field[j, i] * (1 - u) + field[j, i + 1] * u) * (1 - v) + (field[j + 1, i] * (1 - u) + field[j + 1, i + 1] * u) * v


def even(points, gap=4.):
    """The drawn curve, with a point every few metres."""
    p = np.array(M.smooth(points, 20))
    run = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(p, axis=0).T))])
    s = np.linspace(0, run[-1], max(2, int(round(run[-1] / gap)) + 1))
    return np.stack([np.interp(s, run, p[:, 0]), np.interp(s, run, p[:, 1])], -1)


def grade_roads(z):
    """One height for every point of every road: as the land lies, but smooth, shared where roads meet, and never too steep."""
    lines, node, where = {}, {}, []

    def key(p):
        k = (round(p[0], 1), round(p[1], 1))
        if k not in node:
            node[k] = len(where)
            where.append(p)
        return node[k]
    for name, (points, kind) in M.ROADS.items():
        p = even(points)
        for drawn in points[1:-1]:          # where another road joins this one, both need a point in the same place
            if any(drawn in q for other, (q, _) in M.ROADS.items() if other != name):
                p[np.hypot(p[:, 0] - drawn[0], p[:, 1] - drawn[1]).argmin()] = drawn
        lines[name] = (p, [key(q) for q in p], kind)
    where = np.array(where)
    k = len(where)
    land, A, b = sample(z, *where.T), np.zeros((k, k)), np.zeros(k)
    pinned = spine(*where.T) < 53
    w = np.where(pinned, 400., .012)
    A[np.arange(k), np.arange(k)] += w
    b += w * land
    for p, ids, _ in lines.values():
        for i, j, l in zip(ids, ids[1:], ids[2:]):
            for x, cx in ((i, 1), (j, -2), (l, 1)):
                for y, cy in ((i, 1), (j, -2), (l, 1)):
                    A[x, y] += cx * cy
        for i, j in zip(ids, ids[1:]):
            A[i, i] += .03; A[j, j] += .03; A[i, j] -= .03; A[j, i] -= .03
    h = np.linalg.solve(A, b)
    links = [(i, j, math.dist(p[a], p[a + 1]) * GRADE[kind]) for p, ids, kind in lines.values() for a, (i, j) in enumerate(zip(ids, ids[1:]))]
    for _ in range(3000):
        worst = 0
        for i, j, most in links:
            over = abs(h[j] - h[i]) - most
            if over > 1e-3:
                worst = max(worst, over)
                up, down = (j, i) if h[j] > h[i] else (i, j)
                share = .5 if pinned[up] == pinned[down] else 0. if pinned[up] else 1.
                h[up] -= over * share
                h[down] += over * (1 - share)
        if worst < .01:
            break
    return {name: (p, h[ids], kind) for name, (p, ids, kind) in lines.items()}


def contour(field, level):
    """Closed lines where a field crosses a level, from marching squares."""
    f, seg = field - level, {}
    for j, i in zip(*np.nonzero((np.minimum.reduce([f[:-1, :-1], f[1:, :-1], f[:-1, 1:], f[1:, 1:]]) < 0)
                                & (np.maximum.reduce([f[:-1, :-1], f[1:, :-1], f[:-1, 1:], f[1:, 1:]]) >= 0))):
        c = [(j, i), (j, i + 1), (j + 1, i + 1), (j + 1, i)]
        cuts = []
        for a, b in zip(c, c[1:] + c[:1]):
            if (f[a] < 0) != (f[b] < 0):
                t = f[a] / (f[a] - f[b])
                cuts.append((min(a, b), max(a, b), (M.WEST + STEP * (a[1] + t * (b[1] - a[1])), M.NORTH - STEP * (a[0] + t * (b[0] - a[0])))))
        for a, b in zip(cuts[::2], cuts[1::2]):
            seg.setdefault(a[:2], []).append((b[:2], a[2], b[2]))
            seg.setdefault(b[:2], []).append((a[:2], b[2], a[2]))
    lines, used = [], set()
    for start in seg:
        if start in used:
            continue
        at, line = start, [seg[start][0][1]]
        used.add(start)
        while True:
            step = next((s for s in seg[at] if s[0] not in used), None)
            if step is None:
                break
            at = step[0]
            used.add(at)
            line.append(step[2])
        lines.append(line + line[:1])
    return [l for l in lines if M.length(l) > 20]


def thin(line, slack):
    """Douglas-Peucker."""
    p = np.array(line)
    keep, todo = {0, len(p) - 1}, [(0, len(p) - 1)]
    while todo:
        a, b = todo.pop()
        if b - a < 2:
            continue
        d = p[b] - p[a]
        q = p[a + 1:b] - p[a]
        size = np.hypot(*d)
        off = np.abs(q[:, 0] * d[1] - q[:, 1] * d[0]) / size if size > 1e-6 else np.hypot(*q.T)
        k = int(off.argmax())
        if off[k] > slack or size > 60:
            k = k if off[k] > slack else (b - a) // 2 - 1
            keep.add(a + 1 + k)
            todo += [(a, a + 1 + k), (a + 1 + k, b)]
    return p[sorted(keep)]


def repose(z, steepest):
    """Lets the land slide until nothing is steeper than this. It takes the saw teeth off the crests."""
    z = z.copy()
    for _ in range(160):
        before = z.copy()
        for axis in (0, 1):
            for way in (1, -1):
                side = np.roll(z, way, axis)
                if axis:
                    side[:, 0 if way > 0 else -1] = 1e9
                else:
                    side[0 if way > 0 else -1] = 1e9
                z = np.minimum(z, side + steepest * STEP)
        if np.abs(before - z).max() < .05:
            break
    return z


def ground():
    WORK.mkdir(parents=True, exist_ok=True)
    OUT.parent.mkdir(parents=True, exist_ok=True)
    old = np.fromfile(LAYOUT / "old.bin", "<f4").reshape(ROWS, COLS).astype(float) / 100
    z, soft, _, _ = M.relief()
    z += 9 * M.line(M.RIVER, 12, 5)         # the map's shallow bed. It gets a real one below
    d = spine(E, N)

    # ---- where people can go
    rough = M.perlin(46, 61)
    edge = np.full(E.shape, -1e9)
    for poly in M.REGIONS.values():
        edge = np.maximum(edge, inside(poly) + 5 * rough)
    lines = {name: even(points) for name, (points, _) in M.ROADS.items()}
    gaps = {name: close([tuple(q) for q in p]) for name, p in lines.items()}
    for name in M.ROADS:
        edge = np.maximum(edge, PASS - gaps[name][0])   # the Ash stair too. CalyxValley.cpp shuts a gate at each end of it
    edge = np.maximum(edge, 66 - d)

    # ---- the land
    # The ridges between regions stay low enough to see the Titan and the beam over them. They tower only round the outside.
    wide = {k: M.mask(v, 130) for k, v in M.REGIONS.items()}
    floor = sum(M.BASE[k] * wide[k] for k in wide) / (sum(wide.values()) + 1e-4)
    out = np.clip(-edge, 0, 260)
    most = 12 + .2 * out + .55 * np.clip(out - 85, 0, None) + 1.3 * np.clip(edge, 0, 400)   # the same cap on both sides of the edge, or the crests come out as teeth
    over = np.clip(z - floor - 8, 0, None)
    z = np.minimum(z, floor + 8 + most * np.tanh(over / most))
    gap, _ = close(M.smooth([(e, n + 26) for e, n in M.TITAN]), 130)
    crest = CREST - 1.25 * np.clip(gap - 14, 0, None) + 9 * M.perlin(34, 91)
    z = np.maximum(z, np.where(edge < 0, crest, 0))
    z = z * smooth(50, 80, d) + old * (1 - smooth(50, 80, d))
    z += (repose(z, 1.15 + .35 * np.clip(M.perlin(70, 47), -1, 1)) - z) * smooth(56, 66, d)
    z += BANK * (.8 + .5 * np.clip(M.perlin(30, 83), -1, 1)) * smooth(0, -8, edge)
    for e, n, r in PADS:
        far = np.hypot(E - e, N - n)
        level = z[far < r * .6].mean()
        z += (level - z) * (1 - smooth(r * .7, r * 1.5, far))

    def water_bed(z):
        pts = M.smooth(M.RIVER, 10)
        gap, along = close(pts)
        stops = [float(nearest(pts, np.array([float(e)]), np.array([float(n)]))[1][0]) for e, n, _ in FALLS]
        top = np.interp(along, stops, [w for *_, w in FALLS])
        bank = np.where(gap < 3.2, top - .95, top - .95 + (gap - 3.2) * (.36 + 1.5 * smooth(6, 45, gap)))
        keep = smooth(50, 58, d)
        z = np.where(bank < z, bank * keep + z * (1 - keep), z)
        into = -inside(M.LAKE)
        shore = np.where(into < 0, LAKE_WATER - .25 - 1.0 * smooth(0, -18, into), LAKE_WATER - .25 + into * .16 + 1.6 * np.clip(into - 50, 0, None))
        return np.minimum(z, shore), gap, top, into
    z, river, water, lake = water_bed(z)
    natural = z.copy()

    # ---- roads are cut and filled
    roads = grade_roads(z)
    near, height, half, reach = np.full(E.shape, 1e9), np.zeros(E.shape), np.zeros(E.shape), np.ones(E.shape)
    for name, (p, h, kind) in roads.items():
        gap, along = close([tuple(q) for q in p])
        run = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(p, axis=0).T))])
        on = gap < near
        near = np.where(on, gap, near)
        height = np.where(on, np.interp(along, run, h), height)
        half, reach = np.where(on, HALF[kind], half), np.where(on, SHOULDER[kind], reach)
    w = (1 - smooth(half + .8, half + .8 + reach, near)) * smooth(50, 54, d)
    z = z * (1 - w) + height * w
    z = np.where(d < 49, old, z)

    # ---- what the game reads
    shut = np.clip(np.round(edge * 2), -120, 120).astype(np.int8)
    walls = [thin(l, .9) for l in contour(edge, WALL)]
    with OUT.open("wb") as f:
        f.write(struct.pack("<4s2i", b"VLY1", COLS, ROWS))
        f.write(np.clip(np.round(z * 100) + 4000, 0, 65535).astype("<u2").tobytes())
        f.write(shut.tobytes())
        f.write(np.clip(np.round(near * 4), 0, 240).astype(np.uint8).tobytes())
        f.write(struct.pack("<i", len(roads)))
        for name, (p, h, kind) in roads.items():
            f.write(struct.pack("<32sii", name.encode(), kind == "late", len(p)))
            f.write((p * (100, -100)).astype("<f4").tobytes())
        pieces = np.concatenate([np.concatenate([l[:-1], l[1:]], 1) for l in walls]) * (100, -100, 100, -100)
        f.write(struct.pack("<i", len(pieces)))
        f.write(pieces.astype("<f4").tobytes())
    np.savez(WORK / "ground.npz", z=z, edge=edge, near=near, half=half, river=river, water=water, lake=lake, **{"soft_" + k: v for k, v in soft.items()})

    # ---- and what a person should check
    gy, gx = np.gradient(z, STEP)
    steep = np.degrees(np.arctan(np.hypot(gx, gy)))
    for name, (p, h, kind) in roads.items():
        run = np.hypot(*np.diff(p, axis=0).T)
        out = spine(*p.T) > 56
        print(f"{name:16} {run.sum():5.0f} m  {h.min():6.1f} to {h.max():6.1f} m  steepest {np.abs(np.diff(h) / run)[out[1:]].max(initial=0) * 100:3.0f}%  "
              f"ground under it {sample(steep, *p.T)[out].max(initial=0):3.0f} degrees  least room {sample(edge, *p.T).min():4.1f} m")
    for k, poly in M.REGIONS.items():
        on = (inside(poly) > 0) & (d > 56)
        print(f"{k:8} {np.percentile(z[on], 5):5.1f} to {np.percentile(z[on], 95):5.1f} m, {100 * (steep[on] < 42).mean():.0f}% of it walkable")
    print(f"walkable {(edge > 0).sum() * STEP ** 2 / 1e4:.1f} ha, highest {z.max():.0f} m, {len(pieces)} walls over {np.hypot(*(pieces[:, 2:] - pieces[:, :2]).T).sum() / 1e5:.1f} km, "
          f"{OUT.stat().st_size / 1e6:.1f} MB, {time.time() - T0:.0f} s")
    picture(z, edge, near)


def picture(z, edge, near):
    """A plain shaded map in assets/valley/work, to look at before importing anything."""
    gy, gx = np.gradient(z, STEP)
    shade = np.clip((1 + .95 * (gx * .66 + gy * .66)) / np.sqrt(1 + .55 * (gx ** 2 + gy ** 2)), .2, 1.6)
    img = np.stack([shade * 120] * 3, -1)
    img[np.degrees(np.arctan(np.hypot(gx, gy))) > 43] *= (1.3, .7, .6)
    img[edge < 0] *= .6
    img[near < 2.5] = (240, 220, 160)
    (WORK / "ground.ppm").write_bytes(f"P6 {COLS} {ROWS} 255\n".encode() + np.clip(img, 0, 255).astype(np.uint8).tobytes())


TILE = 64                                   # cells along one side of a piece: 128 m, the size the plan streams in later


def paint(z, steep, near, half, river, edge, soft):
    """What the 2 m ground is made of. RGB is its colour, A is how much of it is the first region's own turf."""
    hexes = lambda *h: [np.array([int(x[i:i + 2], 16) / 255 for i in (0, 2, 4)]) for x in h]
    g1, g2 = M.noise(38, 4)[..., None], M.noise(11, 9)[..., None]
    north = np.linspace(1, 0, ROWS)[:, None, None]
    east = (smooth(170, 430, E) * smooth(-120, 60, 330 - N))[..., None]
    wild, dry = hexes("5d6f4c", "9a6a4b")
    cold, = hexes("8f9aa0")
    c = wild * (1 - north) + cold * north
    c = c * (1 - east) + dry * east
    rock = np.broadcast_to(hexes("7d776b")[0], c.shape) * (1 - east) + hexes("8a5138")[0] * east
    track = np.broadcast_to(hexes("8b7a5c")[0], c.shape)
    for k, (a, b, stone, way) in {"reach": ("71823f", "8d8f4c", "7d776b", "8b7a5c"), "redrock": ("b87450", "cf9a6c", "8c4a30", "dcb588"),
                                 "frost": ("d7dfe3", "eef1f2", "77818a", "a7a198"), "crater": ("433d43", "5c4b4d", "2b272c", "85726c")}.items():
        a, b, stone, way = hexes(a, b, stone, way)
        m = np.clip(soft[k] * 1.35 - .15, 0, 1)[..., None]
        c = c * (1 - m) + (a * (1 - g1) + b * g1) * m
        rock, track = rock * (1 - m) + stone * m, track * (1 - m) + way * m
    snow = (smooth(95, 150, z) * smooth(.5, .68, 1 - (N * -1 + M.NORTH) / (M.NORTH - M.SOUTH)))[..., None]
    c = c * (1 - snow) + hexes("eef1f2")[0] * snow
    cliff = smooth(33, 46, steep)[..., None]
    c = c * (1 - cliff) + rock * (.85 + .3 * g2) * cliff
    bed = (1 - smooth(3.5, 7, river))[..., None] * (1 - snow)
    c = c * (1 - bed) + c * (.5, .48, .42) * bed
    way = (1 - smooth(half - .2, half + 1.8, near + 1.1 * (g2[..., 0] - .5)))[..., None]
    c = c * (1 - way) + track * (.92 + .16 * g2) * way
    turf = np.clip(soft["reach"] * 1.6 - .2, 0, 1)[..., None] * (1 - cliff) * (1 - bed) * (1 - way)
    # Under the planted woods lies old litter, and the old fields are straw between the rows. ReachPlanting.inl says where, so the ground
    # changes with the plants. Both keep some turf, so neither ends in a line.
    planted = WORK / "planting.bin"
    if planted.exists():
        shade, field = (np.fromfile(planted, "<f4").reshape(ROWS, COLS, 2)[..., k][..., None] * turf for k in (0, 1))
        # The first region's own ground fades its litter out before its edge, so this starts from nothing there too.
        past = np.hypot(np.maximum(np.maximum(-140 - E, E - 60), 0), np.maximum(np.abs(N) - 60, 0))
        ragged = (.55 + .9 * g2) * smooth(0, 7, past)[..., None]
        for amount, tone, most in ((shade, "6a5c40", .72), (field, "98874d", .50)):
            m = np.clip(amount * ragged, 0, 1) * most
            c, turf = np.where(m > 0, c * (1 - m / most) + hexes(tone)[0] * (.9 + .2 * g1) * (m / most), c), turf * (1 - m)
    else:
        print("No planting.bin: run planting_check.py first, or the ground under the woods stays turf")
    # The import turns these colours into light, and the valley's material does it a second time. So rock that should throw back 12 percent
    # of the light gave 2, and every shaded bank was nearly black. Undone here for the Reach. The other three regions were judged by eye
    # as they are: to change them too, take the pow() out of M_ValleyGround and M_ScanValley, and these two lines with it.
    here = np.clip(soft["reach"] * 1.35 - .15, 0, 1)[..., None]
    c = np.clip(c, 0, 1) * (1 - here) + np.clip(c, 0, 1) ** (1 / 2.2) * here
    return np.concatenate([c, turf], -1)


def mesh():
    import reach_build as B
    MESH.mkdir(parents=True, exist_ok=True)
    marks = lambda: {f.name.split(".")[0]: hashlib.md5(f.read_bytes()).hexdigest() for f in MESH.glob("*.reach")}
    before = marks()
    for f in MESH.glob("*.reach"):
        f.unlink()
    d = np.load(WORK / "ground.npz")
    z, edge, near, half, river, water = (d[k] for k in ("z", "edge", "near", "half", "river", "water"))
    z = np.round(z * 100)                   # as the file has it
    gy, gx = np.gradient(z / 100, STEP)
    steep = np.degrees(np.arctan(np.hypot(gx, gy)))
    col = paint(z / 100, steep, near, half, river, edge, {k: d["soft_" + k] for k in M.REGIONS})
    P = np.stack([E * 100, -N * 100, z], -1)
    normal = B.unit(np.stack([-gx, -gy, np.ones_like(z)], -1))

    # ---- the valley, in pieces 128 m wide, with a hole for the first region
    B.MESH, drawn, solid = str(MESH), 0, 0
    patch = (E[:-1, :-1] >= -140) & (E[:-1, :-1] < 60) & (N[:-1, :-1] <= 60) & (N[:-1, :-1] > -60)
    for tj in range(0, ROWS - 1, TILE):
        for ti in range(0, COLS - 1, TILE):
            j1, i1 = min(tj + TILE, ROWS - 1), min(ti + TILE, COLS - 1)
            box = np.s_[tj:j1 + 1, ti:i1 + 1]
            ids = np.arange((j1 - tj + 1) * (i1 - ti + 1)).reshape(j1 - tj + 1, -1)
            q = np.stack([ids[:-1, :-1], ids[:-1, 1:], ids[1:, 1:], ids[1:, :-1]], -1)
            on = ~patch[tj:j1, ti:i1]
            if not on.any():
                continue
            p, n, c = P[box].reshape(-1, 3), normal[box].reshape(-1, 3), col[box].reshape(-1, 4)
            q = q[on]
            name = f"{ti // TILE:02d}_{tj // TILE:02d}"
            m = B.Mesh()
            m.add("valley", p, n, p[:, :2] / 250, c, np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]]))
            # An apron hangs from every open side, so no crack of sky shows where two pieces or two grids meet.
            sides = np.concatenate([q[:, [k, (k + 1) % 4]] for k in range(4)])
            pairs, count = np.unique(np.sort(sides, 1), axis=0, return_counts=True)
            single = {tuple(x) for x in pairs[count == 1].tolist()}
            lone = np.array([s for s in sides.tolist() if tuple(sorted(s)) in single])
            k = len(lone)
            m.add("valley", np.concatenate([p[lone[:, 0]], p[lone[:, 1]], p[lone[:, 1]] - (0, 0, 70), p[lone[:, 0]] - (0, 0, 70)]),
                  np.concatenate([n[lone[:, 0]], n[lone[:, 1]], n[lone[:, 1]], n[lone[:, 0]]]), (0, 0),
                  np.concatenate([c[lone[:, 0]], c[lone[:, 1]], c[lone[:, 1]], c[lone[:, 0]]]),
                  np.concatenate([np.stack([np.arange(k) + a * k for a in t], -1) for t in ((1, 0, 3), (1, 3, 2))]))
            m.save("SM_ValleyGround_" + name)
            drawn += 1
            near_by = edge[box] > -14
            q = q[near_by.ravel()[q].any(1)]
            if len(q):
                m = B.Mesh()
                m.add("valley", p, n, (0, 0), (0, 0, 0, 0), np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]]))
                m.save("SM_WalkValley_" + name)
                solid += 1

    # ---- ranges from the valley's outer edge to 2.5 km
    hw, hh, cx, cy = (M.EAST - M.WEST) / 2, (M.NORTH - M.SOUTH) / 2, (M.EAST + M.WEST) / 2, (M.NORTH + M.SOUTH) / 2
    t = np.linspace(0, 4, 721)[:-1]
    side, along = t.astype(int), (t % 1) * 2 - 1
    ux, uy = np.choose(side, [along, np.ones(720), -along, -np.ones(720)]), np.choose(side, [-np.ones(720), along, np.ones(720), -along])
    s = np.concatenate([[1, 1.01, 1.025, 1.05], np.geomspace(1.08, 3.6, 60)])[:, None]
    e, n = cx + ux * hw * s, cy + uy * hh * s
    rim = sample(z, cx + ux * hw, cy + uy * hh)[None] / 100
    off = np.hypot(e - cx - ux * hw, n - cy - uy * hh)
    rng = np.random.default_rng(5).random((64, 64))

    def vn(x, y):
        i, j = np.floor(x).astype(int), np.floor(y).astype(int)
        u, v = x - i, y - j
        u, v = u * u * (3 - 2 * u), v * v * (3 - 2 * v)
        at = lambda a, b: rng[(j + b) & 63, (i + a) & 63]
        return (at(0, 0) * (1 - u) + at(1, 0) * u) * (1 - v) + (at(0, 1) * (1 - u) + at(1, 1) * u) * v
    high, size, keep = 0, .5, 1
    for o in range(5):
        k = 2 ** o / 420
        crest = (1 - np.abs(2 * vn(e * k + 7.3 * o + 30, n * k + 3.1 * o + 30) - 1)) ** 2
        high, keep, size = high + size * crest * keep, np.clip(crest * 1.6, .1, 1), size * .5
    upland = smooth(-500, 860, n)
    peaks = 70 + 70 * upland + (150 + 260 * upland) * high * (.55 + .9 * smooth(0, 1500, off))
    h = rim * (1 - smooth(0, 220, off)) + peaks * smooth(0, 220, off)
    F = np.stack([e * 100, -n * 100, h * 100], -1)
    nn = B.unit(np.cross(np.gradient(F, axis=0), np.roll(F, -1, 1) - np.roll(F, 1, 1)))
    nn *= np.sign(nn[..., 2:])
    flat = nn[..., 2]
    hx = lambda x: np.array([int(x[i:i + 2], 16) / 255 for i in (0, 2, 4)])
    mixed = lambda a, b, w: a * (1 - w[..., None]) + b * w[..., None]
    c = mixed(hx("5d6f4c"), hx("8f9aa0"), upland)
    c = mixed(c, hx("9a6a4b"), smooth(250, 800, e) * smooth(250, -50, n))
    c = mixed(c, hx("77736a"), smooth(.86, .70, flat))
    c = mixed(c, hx("eef1f2"), smooth(170, 250, h + 60 * upland) * smooth(.55, .75, flat))
    ids = np.arange(len(s) * 720).reshape(len(s), 720)
    q = np.stack([ids[:-1], ids[1:], np.roll(ids, -1, 1)[1:], np.roll(ids, -1, 1)[:-1]], -1).reshape(-1, 4)
    a, b_, c_ = (F.reshape(-1, 3)[q[0, k]] for k in range(3))
    if np.cross(b_ - a, c_ - a)[2] < 0:
        q = q[:, ::-1]
    m = B.Mesh()
    m.add("valley", F, nn.reshape(-1, 3), F.reshape(-1, 3)[:, :2] / 250, np.concatenate([c, np.zeros(c.shape[:2] + (1,))], -1).reshape(-1, 4), np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]]))
    m.save("SM_ValleyRanges")

    # ---- water: the river above and below the first region, and the lake
    m, pts = B.Mesh(), np.array(M.smooth(M.RIVER, 10))
    stops = [float(nearest(pts.tolist(), np.array([float(a)]), np.array([float(b)]))[1][0]) for a, b, _ in FALLS]
    run = np.concatenate([[0], np.cumsum(np.hypot(*np.diff(pts, axis=0).T))])
    fine = np.arange(0, run[-1], 2.)
    x, y, top = np.interp(fine, run, pts[:, 0]), np.interp(fine, run, pts[:, 1]), np.interp(fine, stops, [w for *_, w in FALLS])
    dx, dy = np.gradient(x), np.gradient(y)
    l = np.hypot(dx, dy)
    foam = np.clip(np.abs(np.gradient(top, fine)) * 1.6 - .12, 0, 1)
    keep = (spine(x, y) > 55) & ~((x > -140) & (x < 60) & (np.abs(y) < 60)) & (inside_points(M.LAKE, x, y) < 6)
    across = np.array([-5.5, -2.5, 0, 2.5, 5.5])
    pos = np.stack([(x[:, None] - dy[:, None] / l[:, None] * across) * 100, -(y[:, None] + dx[:, None] / l[:, None] * across) * 100, np.repeat(top[:, None] * 100, 5, 1)], -1)
    deep = np.broadcast_to([0, .8, 1, .8, 0], pos.shape[:2])
    ids = np.arange(len(x) * 5).reshape(-1, 5)
    q = np.stack([ids[:-1, :-1], ids[:-1, 1:], ids[1:, 1:], ids[1:, :-1]], -1)[keep[:-1] & keep[1:]].reshape(-1, 4)
    m.add("water", pos, (0, 0, 1), pos.reshape(-1, 3)[:, :2] / 300, np.stack([deep, np.repeat(foam[:, None], 5, 1), 0 * deep, 0 * deep], -1).reshape(-1, 4), face_up(pos.reshape(-1, 3), q))
    rim_ = np.array(M.smooth(M.LAKE, 8, True))
    mid = rim_.mean(0)
    rings = np.array([0, .6, .9, 1.06])
    pos = np.stack([np.stack([(mid[0] + (rim_[:, 0] - mid[0]) * r) * 100, -(mid[1] + (rim_[:, 1] - mid[1]) * r) * 100, np.full(len(rim_), LAKE_WATER * 100)], -1) for r in rings])
    ids = np.arange(len(rings) * len(rim_)).reshape(len(rings), -1)
    q = np.stack([ids[:-1], ids[1:], np.roll(ids, -1, 1)[1:], np.roll(ids, -1, 1)[:-1]], -1).reshape(-1, 4)
    deep = np.repeat(np.array([1, 1, .7, 0])[:, None], len(rim_), 1).ravel()
    m.add("water", pos, (0, 0, 1), pos.reshape(-1, 3)[:, :2] / 300, np.stack([deep, 0 * deep, 0 * deep, 0 * deep], -1), face_up(pos.reshape(-1, 3), q))
    m.save("SM_ValleyWater")
    shapes(B)
    first_region(B)
    size = sum(f.stat().st_size for f in MESH.glob("*.reach"))
    after, todo = marks(), WORK / "changed.txt"           # what valley_colour_import.py has to bring in
    changed = {k for k in before.keys() | after.keys() if before.get(k) != after.get(k)}
    todo.write_text("\n".join(sorted(changed | set(todo.read_text().split() if todo.exists() else []))))
    print(len(changed), "pieces differ from the last time")
    print(f"{drawn} pieces drawn, {solid} solid, {size / 1e6:.0f} MB in assets/valley/mesh, {time.time() - T0:.0f} s")


def inside_points(poly, e, n):
    """Metres inside a closed line for a list of points. Only its sign and the first few metres matter."""
    pts = M.smooth(poly, 6, True)
    d, _ = nearest(pts + pts[:1], e, n)
    odd = np.zeros(e.shape, bool)
    for a, b in zip(pts, pts[1:] + pts[:1]):
        if a[1] != b[1]:
            odd ^= ((a[1] > n) != (b[1] > n)) & (e < (b[0] - a[0]) * (n - a[1]) / (b[1] - a[1]) + a[0])
    return np.where(odd, d, -d)


def face_up(p, q):
    """Two triangles for every four corners, turned the way the ground's are."""
    a, b, c = p[q[:, 0]], p[q[:, 1]], p[q[:, 2]]
    under = np.cross(b - a, c - a)[:, 2] < 0
    q = np.where(under[:, None], q[:, ::-1], q)
    return np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]])


def shapes(B):
    """A box, a drum and a cone, one metre each way about their middles. They stand in for every landmark. See CalyxValley.cpp."""
    m = B.Mesh()
    for axis in range(3):
        for sign in (-1, 1):
            u, v, w = np.zeros(3), np.zeros(3), np.zeros(3)
            w[axis], u[(axis + 1) % 3], v[(axis + 2) % 3] = sign, sign, 1
            m.add("mark", [(w - u - v) * 50, (w + u - v) * 50, (w + u + v) * 50, (w - u + v) * 50], w, [(0, 0), (1, 0), (1, 1), (0, 1)], (1, 1, 1, 1), [(0, 1, 2), (0, 2, 3)])
    m.save("SM_ValleyBox")
    a = np.arange(24) * 2 * np.pi / 24
    ring = np.stack([np.cos(a), np.sin(a), 0 * a], -1)
    for name, tip in (("SM_ValleyDrum", 1.), ("SM_ValleyCone", .04)):
        m, nxt = B.Mesh(), (np.arange(24) + 1) % 24
        lo, hi = ring * 50 - (0, 0, 50), ring * 50 * tip + (0, 0, 50)
        k = np.arange(24)
        out = B.unit(ring + (0, 0, 1 - tip if tip < 1 else 0) * np.array([0, 0, .5]))
        m.add("mark", np.concatenate([lo, hi]), np.concatenate([out, out]), (0, 0), (1, 1, 1, 1), np.concatenate([np.stack([k, nxt, nxt + 24], -1), np.stack([k, nxt + 24, k + 24], -1)]))
        for p, up in ((hi, 1), (lo, -1)):
            m.add("mark", np.concatenate([p, [p.mean(0)]]), (0, 0, up), (0, 0), (1, 1, 1, 1), np.stack([k, nxt, 0 * k + 24] if up > 0 else [nxt, k, 0 * k + 24], -1))
        m.save(name)


def first_region(B):
    """The finer ground round Sunreach and the creek in it, from the C++ layout. The valley's pieces leave a hole of exactly this shape."""
    B.MESH = str(UNREAL / "assets/reach/mesh")
    a = np.fromfile(LAYOUT / "ground.bin", "<f4")
    nx, ny = int(a[0]), int(a[1])
    ax, ay = a[2:nx + 2], a[nx + 2:nx + ny + 2]
    d = a[nx + ny + 2:].reshape(ny, nx, 3).astype(float)
    X, Y = np.meshgrid(ax, ay)
    Z, worn, creek = d[..., 0], d[..., 1], d[..., 2]
    gx, gy = np.gradient(Z, ax, axis=1), np.gradient(Z, ay, axis=0)
    wet = smooth(520, 300, creek) * smooth(2000, 2400, np.hypot(X, Y))
    # Under trees, for the scanned ground only: M_ReachGround does not read alpha. It ends before the valley's pieces begin, which carry no such thing.
    kinds = json.loads((LAYOUT / "layout.json").read_text())["kinds"]
    places = np.fromfile(LAYOUT / "places.bin", "<f4").reshape(-1, 10)
    open_ = np.ones_like(Z)
    for k, x, y, size in places[:, [0, 1, 2, 7]]:
        if kinds[int(k)] in ("PineA", "PineB", "OakA", "OakB"):
            wide = (430 if kinds[int(k)].startswith("Pine") else 560) * size
            j, i = np.s_[np.searchsorted(ay, y - wide):np.searchsorted(ay, y + wide)], np.s_[np.searchsorted(ax, x - wide):np.searchsorted(ax, x + wide)]
            open_[j, i] *= 1 - .85 * smooth(wide, wide * .35, np.hypot(X[j, i] - x, Y[j, i] - y))
    woods = (1 - open_) * smooth(0, 700, np.minimum(np.minimum(X - ax[0], ax[-1] - X), np.minimum(Y - ay[0], ay[-1] - Y)))
    i = np.arange(nx * ny).reshape(ny, nx)
    q = np.stack([i[:-1, :-1], i[:-1, 1:], i[1:, 1:], i[1:, :-1]], -1).reshape(-1, 4)
    m = B.Mesh()
    m.add("ground", np.stack([X, Y, Z], -1), np.stack([-gx, -gy, np.ones_like(Z)], -1).reshape(-1, 3), np.stack([X, Y], -1).reshape(-1, 2) / 250,
          np.stack([worn, smooth(.78, 1.15, np.hypot(gx, gy)), wet, woods], -1).reshape(-1, 4), np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]]))
    m.save("SM_ReachGround")
    w = np.fromfile(LAYOUT / "water.bin", "<f4").reshape(520, 320, 2).astype(float)
    X, Y = np.meshgrid((np.arange(320) - 60) * 60., (np.arange(520) - 260) * 60.)
    on = (w[..., 0] < 620) & (np.hypot(X, Y) > 2150)
    i = np.arange(520 * 320).reshape(520, 320)
    q = np.stack([i[:-1, :-1], i[:-1, 1:], i[1:, 1:], i[1:, :-1]], -1)[on[:-1, :-1] & on[1:, 1:]]
    X, Y, deep = X.ravel(), Y.ravel(), np.clip((-95 - w[..., 1]) / 100, 0, 1).ravel()
    fall = np.exp(-(np.hypot(X - 4009, Y - 1483) / 260) ** 2)
    m = B.Mesh()
    m.add("water", np.stack([X, Y, np.full_like(X, -95)], -1), (0, 0, 1), np.stack([X, Y], -1) / 300, np.stack([deep, fall, 0 * deep, 0 * deep], -1), np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]]))
    m.save("SM_ReachWater")


if __name__ == "__main__":
    {"ground": ground, "mesh": mesh}[sys.argv[1]]()
