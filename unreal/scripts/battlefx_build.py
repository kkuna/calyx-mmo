"""Makes the four small meshes and the one texture behind the combat effects, in assets/battlefx. Plain Python, a few seconds.

    python scripts/battlefx_build.py

Original project work, all of it arithmetic. Same numbers in, same bytes out. Shapes are in cm with +X forward and Z up.
  Dome    a lattice of six-sided cells on a 100 cm sphere, open below. Its brightest edges trace six petals
  Ground  a flat disc of radius 100. The shader lays it on the terrain
  Streak  a tape along +X. The shader turns it to the camera and keeps it just behind an arrow
  Burst   30 loose cards. The shader throws them
The last three are placed by their shaders, so their own depth only tells the engine how much room they may need.
"""
import array, heapq, json, math, os, random, struct, zlib
HERE = os.path.dirname(os.path.abspath(__file__)); OUT = os.path.join(os.path.dirname(HERE), 'assets', 'battlefx')
TAU = math.tau
def add(*v): return tuple(map(sum, zip(*v)))
def mul(a, s): return tuple(x * s for x in a)
def dot(a, b): return sum(x * y for x, y in zip(a, b))
def unit(a): return mul(a, 1 / math.sqrt(dot(a, a)))

# ------------------------------------------------------------------ dome
def icosphere(n):
    """Points and triangles of an icosahedron split n ways, with the middle of one face straight up."""
    g = (1 + 5 ** .5) / 2; P = [unit(p) for p in [(-1, g, 0), (1, g, 0), (-1, -g, 0), (1, -g, 0), (0, -1, g), (0, 1, g), (0, -1, -g), (0, 1, -g), (g, 0, -1), (g, 0, 1), (-g, 0, -1), (-g, 0, 1)]]
    F = [(0, 11, 5), (0, 5, 1), (0, 1, 7), (0, 7, 10), (0, 10, 11), (1, 5, 9), (5, 11, 4), (11, 10, 2), (10, 7, 6), (7, 1, 8), (3, 9, 4), (3, 4, 2), (3, 2, 6), (3, 6, 8), (3, 8, 9), (4, 9, 5), (2, 4, 11), (6, 2, 10), (8, 6, 7), (9, 8, 1)]
    z = unit(add(*(P[i] for i in F[0]))); x = unit(add(P[F[0][0]], mul(z, -dot(P[F[0][0]], z)))); y = (z[1] * x[2] - z[2] * x[1], z[2] * x[0] - z[0] * x[2], z[0] * x[1] - z[1] * x[0])
    points, index, tris = [], {}, []
    def at(a, b, c, i, j):
        p = unit(add(mul(P[a], n - i - j), mul(P[b], i), mul(P[c], j))); key = tuple(round(v, 5) + 0. for v in p)
        if key not in index: index[key] = len(points); points.append((dot(p, x), dot(p, y), dot(p, z)))
        return index[key]
    for a, b, c in F:
        for i in range(n):
            for j in range(n - i):
                tris.append((at(a, b, c, i, j), at(a, b, c, i + 1, j), at(a, b, c, i, j + 1)))
                if i + j < n - 1: tris.append((at(a, b, c, i + 1, j), at(a, b, c, i + 1, j + 1), at(a, b, c, i, j + 1)))
    return points, tris

def dome(n=6, floor=-.3):
    """Every cell is a fan. UV0: 1 at its middle falling evenly to 0 on its border, and its own random number.
    UV1: height of the cell's middle, and 1 where the border is part of a petal. UV2: height of the border, and its random number."""
    rng = random.Random(41); cells, tris = icosphere(n); corner = [unit(add(*(cells[i] for i in t))) for t in tris]; near = {}; edges = {}
    for k, t in enumerate(tris):
        for c in t: near.setdefault(c, []).append(k)
        for a, b in ((t[0], t[1]), (t[1], t[2]), (t[2], t[0])): edges.setdefault((min(a, b), max(a, b)), []).append(k)
    links = {}
    for a, b in edges.values(): links.setdefault(a, []).append(b); links.setdefault(b, []).append(a)
    def spot(turn, z): q = math.radians(turn); r = math.sqrt(1 - z * z); return (r * math.cos(q), r * math.sin(q), z)
    def close(p): return max(range(len(corner)), key=lambda i: dot(corner[i], p))
    petal = set()
    def trace(a, b):
        """The lattice edges that best follow the straight way from a to b."""
        start, goal = close(a), close(b); way = unit((a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])); best = {start: (0, None)}; heap = [(0, start)]
        while heap:
            d, i = heapq.heappop(heap)
            if i == goal: break
            for j in links[i]:
                e = d + math.dist(corner[i], corner[j]) * (1 + 6 * abs(dot(corner[j], way)))
                if j not in best or e < best[j][0]: best[j] = (e, i); heapq.heappush(heap, (e, j))
        while best[i][1] is not None: petal.add(frozenset((i, best[i][1]))); i = best[i][1]
    for k in range(6): # a stem rises between two petals, then parts to close both of them in a point
        stem, fork = spot(60 * k, -.25), spot(60 * k, .44); trace(stem, fork)
        for side in (-30, 30): trace(fork, spot(60 * k + side, .86))
    lit = {e: rng.random() for e in sorted((min(s), max(s)) for s in edges.values())}; rows = []; index = []
    for c, p in enumerate(cells):
        ring = []; k = near[c][0]
        while len(ring) < len(near[c]): ring.append(k); k = next(j for j in links[k] if c in tris[j] and j not in ring) if len(ring) < len(near[c]) else k
        seed = rng.random()
        for a, b in zip(ring, ring[1:] + ring[:1]):
            if max(p[2], corner[a][2], corner[b][2]) < floor: continue
            mid = add(corner[a], corner[b])[2] / 2; rib = 1. if frozenset((a, b)) in petal else 0.; index += [(len(rows), len(rows) + 1, len(rows) + 2)]
            for q, e in ((p, 1), (corner[a], 0), (corner[b], 0)): rows.append((*mul(q, 100), *q, 1, 1, 1, 1, e, seed, p[2], rib, mid, lit[(min(a, b), max(a, b))]))
    return rows, index

# ------------------------------------------------------------------ the three that their shaders place
def ground(sectors=96):
    """UV0: distance from the middle, and the turn. Rows crowd together at 1, where the dome's edge stands."""
    radii = (0, .08, .16, .24, .32, .4, .48, .56, .64, .72, .8, .87, .92, .955, .975, .99, 1, 1.012, 1.03, 1.06); rows = []; index = []; w = sectors + 1
    for j, r in enumerate(radii):
        for i in range(w): q = i / sectors * TAU; rows.append((math.cos(q) * r * 100, math.sin(q) * r * 100, (-250, 250)[j % 2], 0, 0, 1, 1, 1, 1, 1, r, i / sectors, 0, 0, 0, 0))
    for j in range(len(radii) - 1):
        for i in range(sectors):
            k = j * w + i
            if j: index.append((k, k + 1, k + w + 1))
            index.append((k, k + w + 1, k + w))
    return rows, index
def streak(parts=36):
    """UV0: along the tape from tail to head, and across it from -1 to 1. A last card sits on the head, marked by UV1.x."""
    rows = []; index = []
    for i in range(parts + 1):
        for s in (-1, 1): rows.append((i / parts * 100, s * 30, (30, -30)[i % 2], 0, 0, 1, 1, 1, 1, 1, i / parts, s, 0, 0, 0, 0))
    for i in range(parts): k = i * 2; index += [(k, k + 1, k + 3), (k, k + 3, k + 2)]
    k = len(rows); index += [(k, k + 1, k + 2), (k, k + 2, k + 3)]
    for x, y in ((-1, -1), (1, -1), (1, 1), (-1, 1)): rows.append((90 + x * 10, y * 30, 0, 0, 0, 1, 1, 1, 1, 1, x, y, 1, 0, 0, 0))
    return rows, index
def burst(cards=30):
    """UV0: the corner, -1 to 1. UV1 and UV2.x: three random numbers. UV2.y: the card's number."""
    rng = random.Random(7); rows = []; index = []
    for c in range(cards):
        z = 1 - 2 * (c + .5) / cards; q = c * 2.39996; r = math.sqrt(1 - z * z); at = (r * math.cos(q) * 130, r * math.sin(q) * 130, z * 130); s = [rng.random() for _ in range(3)]; k = len(rows)
        for x, y in ((-1, -1), (1, -1), (1, 1), (-1, 1)): rows.append((at[0] + x * 20, at[1] + y * 20, at[2], 0, 0, 1, 1, 1, 1, 1, x, y, s[0], s[1], s[2], c))
        index += [(k, k + 1, k + 2), (k, k + 2, k + 3)]
    return rows, index

# ------------------------------------------------------------------ texture
def noise(size=256):
    """Repeats every way. R: soft clouds. G: thin branching veins, brightest along their middle. B: fine grain."""
    def layer(seed, cells):
        g = random.Random(seed); v = [[g.random() for _ in range(cells)] for _ in range(cells)]; s = size // cells; fade = [t * t * (3 - 2 * t) for t in (i / s for i in range(s))]; out = []
        for y in range(size):
            a, b, f = v[y // s], v[(y // s + 1) % cells], fade[y % s]; line = [p + (q - p) * f for p, q in zip(a, b)]
            out += [line[x // s] + (line[(x // s + 1) % cells] - line[x // s]) * fade[x % s] for x in range(size)]
        return out
    def spread(v): lo, hi = min(v), max(v); return [(x - lo) / (hi - lo) for x in v]
    def mix(seed, *cells): return spread([sum(x * .5 ** i for i, x in enumerate(t)) for t in zip(*(layer(seed + k, c) for k, c in enumerate(cells)))])
    soft, grain, a, b = mix(1, 4, 8, 16, 32, 64), mix(11, 32, 64, 128), mix(21, 4, 8, 16, 32), mix(31, 8, 16, 32)
    vein = [max(max(0, 1 - abs(x - .5) * 17) ** 1.5, .7 * max(0, 1 - abs(y - .5) * 13) ** 1.5) for x, y in zip(a, b)]
    raw = bytearray()
    for y in range(size):
        raw.append(0)
        for x in range(size): k = y * size + x; raw += bytes(int(v[k] * 255 + .5) for v in (soft, vein, grain)) + b'\xff'
    def chunk(kind, data): return struct.pack('>I', len(data)) + kind + data + struct.pack('>I', zlib.crc32(kind + data))
    return b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>2I5B', size, size, 8, 6, 0, 0, 0)) + chunk(b'IDAT', zlib.compress(bytes(raw), 9)) + chunk(b'IEND', b'')

def main():
    os.makedirs(OUT, exist_ok=True); blob = bytearray(); info = {}
    for name, (rows, index) in dict(Dome=dome(), Ground=ground(), Streak=streak(), Burst=burst()).items():
        info[name] = dict(offset=len(blob), vertices=len(rows), triangles=len(index), min=[round(min(r[k] for r in rows), 3) for k in range(3)], max=[round(max(r[k] for r in rows), 3) for k in range(3)])
        blob += array.array('f', [v for r in rows for v in r]).tobytes() + array.array('I', [i for t in index for i in t]).tobytes()
        print('%-7s %5d triangles' % (name, len(index)))
    open(os.path.join(OUT, 'battlefx.bin'), 'wb').write(blob); json.dump(dict(row='position 3, normal 3, colour 4, uv0 2, uv1 2, uv2 2', parts=info), open(os.path.join(OUT, 'battlefx.json'), 'w'), indent=1)
    open(os.path.join(OUT, 'T_BattleFxNoise.png'), 'wb').write(noise())
if __name__ == '__main__': main()
