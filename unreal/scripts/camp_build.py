"""Models Sunreach from the plan in SunreachTown.h: writes assets/camp/mesh/SM_Sunreach*.lod0.reach. Plain Python, a few seconds.

Everything wears the workshop's and the relay's own materials, one part per material. Solid parts are for Nanite. The cloth that
stirs and the lamplight go into SM_SunreachStir, which casts nothing. Then run camp_import.py in the editor, or camp_preview.py to look.
"""
import math, os, random, re, struct, sys
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); OUT = os.path.join(ROOT, 'assets', 'camp', 'mesh')
SRC = os.path.join(ROOT, 'Calyx', 'Source', 'Calyx')

# ---------------------------------------------------------------- the plan and the ground
_plan = open(os.path.join(SRC, 'SunreachTown.h'), encoding='utf-8').read().split('// >>> town layout')[1].split('// <<< town layout')[0]
_num = lambda s: [float(x) for x in re.findall(r'-?\d+\.?\d*', re.sub(r'(?<=\d)f', '', s))]
NAMES = [n.strip() for n in re.search(r'enum EBuilding : int32 \{(.*?)\}', _plan).group(1).split(',')][:-1]
def _table(name): return [l.split('//')[0] for l in re.search(name + r'\[[^\]]*\] = \{(.*?)\n?\};', _plan, re.S).group(1).split('\n')]
BUILDINGS = {n: tuple(_num(r)) for n, r in zip(NAMES, re.findall(r'\{([^{}]*)\}', '\n'.join(_table('Buildings'))))}
FENCES = [(*_num(a), b == 'true') for a, b in re.findall(r'\{([^{}]*?), (true|false) \}', '\n'.join(_table('Fences')))]
LAMPS = [tuple(_num(a)) for a in re.findall(r'\{([^{}]*)\}', '\n'.join(_table('Lamps')))]
TREADS = [tuple(_num(a)) for a in re.findall(r'\{([^{}]*)\}', '\n'.join(_table('Treads')))]

def _smooth(a, b, x): t = min(max((x - a) / (b - a), 0), 1); return t * t * (3 - 2 * t)
def _hash(a, b=0): h = ((a & 0xffffffff) * 374761393 + (b & 0xffffffff) * 668265263 + 1274126177) & 0xffffffff; h = ((h ^ (h >> 13)) * 1274126177) & 0xffffffff; h ^= h >> 16; return (h & 0xffffff) / 16777216.
def _noise(x, y):
    X, Y = math.floor(x), math.floor(y); u, v = x - X, y - Y; u, v = u * u * (3 - 2 * u), v * v * (3 - 2 * v); l = lambda a, b, t: a + (b - a) * t
    return l(l(_hash(X, Y), _hash(X + 1, Y), u), l(_hash(X, Y + 1), _hash(X + 1, Y + 1), u), v)
def segment(x, y, ax, ay, bx, by):
    dx, dy = bx - ax, by - ay; t = min(max(((x - ax) * dx + (y - ay) * dy) / (dx * dx + dy * dy), 0), 1); return math.hypot(x - ax - dx * t, y - ay - dy * t)
_CREEK = ((600, -15000), (1300, -9000), (2300, -6000), (3050, -3600), (3380, -1700), (3330, -300), (3180, 700), (3300, 1700))
def height(x, y):
    """EmeraldReach.cpp Height, for anywhere in the settlement. camp_check.py compares the two."""
    r = math.hypot(x, y); v = y - 3000 * _smooth(2500, 9000, x); a = abs(v); s = (2500 * _smooth(2600, 8200, a) + 4200 * _smooth(8000, 19000, a)) * (1 + .22 * math.sin(x * .00071 + (1.3 if v > 0 else 4.1)))
    px, py = x + 70 * math.sin(y * .0043), y + 70 * math.sin(x * .0051 + 1); c = min(segment(px, py, *_CREEK[i], *_CREEK[i + 1]) for i in range(len(_CREEK) - 1))
    lumps = 120 * (_noise(x * .0011, y * .0011) - .35) + 34 * (_noise(x * .0047, y * .0047) - .5) + 420 * (_noise(x * .00042 + 7, y * .00042 + 3) - .3) * _smooth(4500, 9000, r)
    cut = 1 - _smooth(210, 640, c); return _smooth(2150, 3300, r) * (_smooth(330, 2400, c) * (s + 900 * _smooth(2600, 9000, -x) + lumps) - 190 * cut + 14 * (1 - cut))

# ---------------------------------------------------------------- materials: a strip of a texture sheet, and how many cm it repeats over
BAND = dict(grey=('frame', .005, .212, 130), warm=('frame', .226, .343, 130), carved=('frame', .351, .403, 110), rope=('frame', .411, .464, 34), wicker=('frame', .473, .559, 150), wire=('frame', .566, .652, 60),
    copper=('frame', .661, .729, 110), iron=('frame', .739, .777, 80), enamel=('frame', .786, .855, 210), leather=('frame', .863, .902, 110), clay=('frame', .909, .934, 60), yarn=('frame', .943, .995, 50),
    red=('cloth', .015, .110, 250), ochre=('cloth', .150, .225, 250), teal=('cloth', .385, .428, 250), patch=('cloth', .006, .371, 430), stone=('stone', 0, 1, 100), glow=('glow', 0, 1, 100), sway=('sway', .702, .758, 60))
WHITE, SAND, SOOT, EARTH = (.98, .98, .98), (.46, .36, .21), (.17, .13, .085), (.10, .07, .045)
RUST, GOLD, CREAM, LAKE = (.66, .17, .10), (.95, .62, .22), (.98, .97, .92), (.14, .38, .46)
LAMP, DUSK = (.34, .17, .05), (.11, .055, .020)
def dim(c, k): return tuple(min(x * k, 1) for x in c[:3]) + tuple(c[3:])
def add(a, b): return (a[0] + b[0], a[1] + b[1], a[2] + b[2])
def sub(a, b): return (a[0] - b[0], a[1] - b[1], a[2] - b[2])
def mul(a, k): return (a[0] * k, a[1] * k, a[2] * k)
def dot(a, b): return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]
def cross(a, b): return (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
def unit(a): n = math.sqrt(dot(a, a)) or 1; return (a[0] / n, a[1] / n, a[2] / n)
def mix(a, b, t): return tuple(x + (y - x) * t for x, y in zip(a, b))
def turn(yaw=0, pitch=0, roll=0):
    """Columns X, Y, Z of a rotation, in Unreal's sense: yaw from X to Y, pitch lifts X, roll drops +Y."""
    y, p, r = map(math.radians, (yaw, pitch, roll)); cy, sy, cp, sp, cr, sr = math.cos(y), math.sin(y), math.cos(p), math.sin(p), math.cos(r), math.sin(r)
    return ((cp * cy, cp * sy, sp), (sr * sp * cy - cr * sy, sr * sp * sy + cr * cy, -sr * cp), (-(cr * sp * cy + sr * sy), cy * sr - cr * sp * sy, cr * cp))
def axes(x=None, z=None):
    """A rotation with this X, and Z as near this as it can be."""
    x = unit(x); y = unit(cross(z, x)); return (x, y, cross(x, y))
def by(R, v): return (R[0][0] * v[0] + R[1][0] * v[1] + R[2][0] * v[2], R[0][1] * v[0] + R[1][1] * v[1] + R[2][1] * v[2], R[0][2] * v[0] + R[1][2] * v[1] + R[2][2] * v[2])
SRGB = lambda v: 0. if v <= 0 else 1. if v >= 1 else v * 12.92 if v <= .0031308 else 1.055 * v ** (1 / 2.4) - .055

class Craft:
    """One building, in its own frame. Grid is the only thing that makes triangles."""
    def __init__(s, x, y, yaw=0, seed=1):
        s.x, s.y, s.yaw = x, y, yaw; s.base = height(x, y); s.R0 = turn(yaw); s.parts = {}; s.dice = random.Random(seed); s.damp = .3; s.put()
    def roll(s, a, b): return s.dice.uniform(a, b)
    def put(s, at=(0, 0, 0), R=None): s.R = R or turn(); s.T = at; s.floor = None; return s
    def stand(s, x, y, yaw=0):
        """Standing on the ground under the piece."""
        s.put((x, y, s.under(x, y)), turn(yaw)); s.floor = s.T[2]; return s
    def under(s, x, y): w = by(s.R0, (x, y, 0)); return height(s.x + w[0], s.y + w[1]) - s.base
    def grid(s, part, rows, loop=False, alpha=1.):
        """Rows of (point, outward, uv, colour, normal or None). Smooth where no normal is given."""
        nv, nu = len(rows), len(rows[0]); Q = []
        for row in rows:
            for p, o, uv, c, n in row: p = add(by(s.R, p), s.T); Q.append((p, by(s.R, o), uv, c, by(s.R, n) if n else None))
        N = [[0., 0., 0.] for _ in Q]; facing = 0; quads = []
        for j in range(nv - 1):
            for i in range(nu - 1):
                a = j * nu + i; b, d = a + 1, a + nu; c = d + 1; f = cross(sub(Q[c][0], Q[a][0]), sub(Q[d][0], Q[b][0])); quads.append((a, b, c, d))
                facing += sum(dot(f, Q[k][1]) for k in (a, b, c, d))
                for k in (a, b, c, d): m = N[k]; m[0] += f[0]; m[1] += f[1]; m[2] += f[2]
        if loop:
            for j in range(nv): a, b = N[j * nu], N[j * nu + nu - 1]; t = [x + y for x, y in zip(a, b)]; N[j * nu] = t; N[j * nu + nu - 1] = list(t)
        flip = -1 if facing < 0 else 1; P = s.parts.setdefault(part, ([], [], [], [], [])); first = len(P[0])
        for (p, o, uv, c, n), m in zip(Q, N):
            n = n or (unit(mul(m, flip)) if dot(m, m) > 1e-12 else unit(o)); z = p[2] - (s.floor if s.floor is not None else s.ground(p))
            k = 1 if part in ('sway', 'glow') else .58 + .42 * _smooth(0, 18, z)
            P[0].append(by(s.R0, p)); P[1].append(by(s.R0, n)); P[2].append(uv); P[3].append((*(SRGB(min(x, 1) * k) for x in c[:3]), c[3] if len(c) > 3 else alpha))
        for a, b, c, d in quads:
            for t in ((a, b, c), (a, c, d)):
                e = cross(sub(Q[t[1]][0], Q[t[0]][0]), sub(Q[t[2]][0], Q[t[0]][0]))
                if dot(e, e) > 1e-6: P[4].append((first + t[0], first + t[1], first + t[2]) if flip > 0 else (first + t[0], first + t[2], first + t[1]))
    _g = {}
    def ground(s, p):
        k = (round(p[0] / 40), round(p[1] / 40)); g = s._g.get((id(s), k))
        if g is None: g = s._g[(id(s), k)] = s.under(k[0] * 40, k[1] * 40)
        return g
    def quad(s, band, pts, out, tint, along=0, grain=None):
        """Four corners round a flat face. The grain follows the first edge, or the second with along=1."""
        part, lo, hi, span = BAND[band]; n = unit(cross(sub(pts[1], pts[0]), sub(pts[3], pts[0]))); n = n if dot(n, out) > 0 else mul(n, -1)
        u = unit(sub(pts[1], pts[0]) if not along else sub(pts[3], pts[0])); v = cross(n, u); us = [dot(p, u) for p in pts]; vs = [dot(p, v) for p in pts]; wide = max(vs) - min(vs) or 1
        take = min(wide / span, hi - lo); v0 = lo + (hi - lo - take) * s.roll(0, 1); u0 = s.roll(0, 1)
        uv = [(s.damp, u0) if part == 'stone' else (u0 + a / span, v0 + take * (b - min(vs)) / wide) for a, b in zip(us, vs)]
        q = [(p, n, t, tint, n) for p, t in zip(pts, uv)]; s.grid(part, [[q[0], q[1]], [q[3], q[2]]])
    def block(s, band, c, h, tint=WHITE, edge=.8, R=None, hide=''):
        """A box. Its edges are taken off unless edge is 0. hide names faces nobody sees: one of x X y Y z Z."""
        part, lo, hi, span = BAND[band]; R = R or turn(); bevel = min(edge, min(h) * .45); long = max(range(3), key=lambda k: h[k]); u0, v0 = s.roll(0, 1), s.roll(0, 1); worn = dim(tint, 1.25)
        def corner(p, out, ax, col, n=None):
            if part == 'stone': uv = (s.damp, v0)
            else:
                one, two = (ax + 1) % 3, (ax + 2) % 3; al = long if long != ax else one if h[one] >= h[two] else two; ac = 3 - ax - al; take = min(2 * h[ac] / span, hi - lo)
                uv = (u0 + p[al] / span, lo + (hi - lo - take) * v0 + take * (.5 + .5 * p[ac] / h[ac]))
            return (add(c, by(R, p)), by(R, out), uv, col, n and by(R, n))
        inn = [x - bevel for x in h]
        for ax in range(3):
            one, two = (ax + 1) % 3, (ax + 2) % 3
            for sg in (-1, 1):
                if ('xyz' if sg < 0 else 'XYZ')[ax] in hide: continue
                out = [0, 0, 0]; out[ax] = sg; rows = []
                for j in (-1, 1):
                    row = []
                    for i in (-1, 1): p = [0, 0, 0]; p[ax] = sg * h[ax]; p[one] = i * inn[one]; p[two] = j * inn[two]; row.append(corner(p, out, ax, tint, out))
                    rows.append(row)
                s.grid(part, rows)
                if bevel <= 0: continue
                for ot in (-1, 1):
                    lean = [0, 0, 0]; lean[one] = sg; lean[two] = ot; rows = []
                    for j in (0, 1):
                        row = []
                        for i in (-1, 1): p = [0, 0, 0]; p[ax] = i * inn[ax]; p[one] = sg * (inn if j else h)[one]; p[two] = ot * (h if j else inn)[two]; row.append(corner(p, lean, one, worn))
                        rows.append(row)
                    s.grid(part, rows)
        for k in range(8 if bevel > 1.5 else 0): # the corners, where they are big enough to see
            sg = [1 if k >> i & 1 else -1 for i in range(3)]; tip = lambda t: corner([sg[i] * (h[i] if i == t else inn[i]) for i in range(3)], sg, 0, worn); s.grid(part, [[tip(0), tip(1)], [tip(2), tip(2)]])
    def tube(s, band, path, radii, sides=8, tint=WHITE, caps=True):
        part, lo, hi, span = BAND[band]; last = len(path) - 1; rad = lambda k: radii[min(k, len(radii) - 1)]; al, sd, run = [], [], [0]
        for k in range(last + 1):
            d = unit(sub(path[min(k + 1, last)], path[max(k - 1, 0)])); x = sd[-1] if k else ((0, 0, 1) if abs(d[2]) < .9 else (1, 0, 0)); x = unit(sub(x, mul(d, dot(d, x)))); al.append(d); sd.append(x)
            if k: run.append(run[-1] + math.dist(path[k], path[k - 1]))
        u0 = s.roll(0, 1); take = min(2 * math.pi * rad(0) / span, hi - lo); v0 = lo + (hi - lo - take) * s.roll(0, 1)
        def spoke(i, k): a = 2 * math.pi * (i % sides) / sides; return add(mul(sd[k], math.cos(a)), mul(cross(al[k], sd[k]), math.sin(a)))
        s.grid(part, [[(add(path[k], mul(spoke(i, k), rad(k))), spoke(i, k), (s.damp, v0) if part == 'stone' else (u0 + run[k] / span, v0 + take * i / sides), tint, spoke(i, k)) for i in range(sides + 1)] for k in range(last + 1)], True)
        for k in (0, last) if caps else ():
            if rad(k) < .8: continue
            o = mul(al[k], 1 if k else -1); fit = min(1 / span, (hi - lo) * .48 / rad(k))
            s.grid(part, [[(add(path[k], mul(spoke(i, k), r)), o, (s.damp, v0) if part == 'stone' else (u0 + math.cos(2 * math.pi * i / sides) * r * fit, (lo + hi) / 2 + math.sin(2 * math.pi * i / sides) * r * fit), dim(tint, 1.1), o) for i in range(sides + 1)] for r in (0, rad(k))], True)
    def pole(s, band, a, b, r0, r1=None, sides=8, tint=WHITE, bend=0):
        r1 = r0 if r1 is None else r1
        if not bend: return s.tube(band, [a, b], [r0, r1], sides, tint)
        d = unit(sub(b, a)); x = unit(cross(d, (0, 0, 1) if abs(d[2]) < .9 else (1, 0, 0))); y = cross(d, x); off = add(mul(x, s.roll(-1, 1)), mul(y, s.roll(-1, 1)))
        s.tube(band, [add(mix(a, b, k / 5), mul(off, math.sin(k / 5 * math.pi) * bend)) for k in range(6)], [(r0 + (r1 - r0) * k / 5) * (1 + .05 * math.sin(k * 2.3 + off[0] * 5)) for k in range(6)], sides, tint)
    def coil(s, c, axis, r, turns=3, thick=.9, band='rope', tint=WHITE):
        d = unit(axis); x = unit(cross(d, (0, 0, 1) if abs(d[2]) < .9 else (1, 0, 0))); y = cross(d, x)
        s.tube(band, [add(c, add(add(mul(x, math.cos(k * .7854) * r), mul(y, math.sin(k * .7854) * r)), mul(d, thick * 1.9 * (k / 8 - turns / 2)))) for k in range(turns * 8 + 1)], [thick], 5, tint, False)
    def lathe(s, band, line, sides=14, tint=WHITE, at=(0, 0, 0), R=None):
        part, lo, hi, span = BAND[band]; R = R or turn(); turns = max(1, round(2 * math.pi * max(l[0] for l in line) / span)); u0, mossy = s.roll(0, 1), s.roll(0, 1)
        nrm = lambda k: unit((line[k + 1][1] - line[k][1], line[k][0] - line[k + 1][0], 0))
        for k in range(len(line) - 1):
            long = math.dist(line[k], line[k + 1])
            if long < .01: continue
            mine = nrm(k); ends = [mine, mine]
            if k and dot(nrm(k - 1), mine) > .6: ends[0] = unit(add(nrm(k - 1), mine))
            if k + 2 < len(line) and dot(nrm(k + 1), mine) > .6: ends[1] = unit(add(nrm(k + 1), mine))
            take = min(long / span, hi - lo); rows = []
            for j in (0, 1):
                row = []
                for i in range(sides + 1):
                    a = 2 * math.pi * (i % sides) / sides; c, d = math.cos(a), math.sin(a); n = by(R, (c * ends[j][0], d * ends[j][0], ends[j][1])); r, z = line[k + j]
                    row.append((add(at, by(R, (c * r, d * r, z))), n, (s.damp, mossy) if part == 'stone' else (u0 + turns * i / sides, hi - take * j), tint, n))
                rows.append(row)
            s.grid(part, rows, True)
    def save(s, name, parts=None):
        keep = {k: v for k, v in s.parts.items() if (parts is None or k in parts) and v[4]}; os.makedirs(OUT, exist_ok=True)
        with open(os.path.join(OUT, name + '.lod0.reach'), 'wb') as f:
            f.write(struct.pack('<4sI', b'RCH1', len(keep)))
            for k, (p, n, uv, c, t) in keep.items():
                f.write(struct.pack('<16sII', k.encode(), len(p), len(t)))
                for a in (p, n, uv, c): flat = [x for v in a for x in v]; f.write(struct.pack('<%df' % len(flat), *flat))
                flat = [x for v in t for x in v]; f.write(struct.pack('<%dI' % len(flat), *flat))
        n = sum(len(v[4]) for v in keep.values()); print('%-24s %6d triangles  %s' % (name, n, ' '.join(keep))); return n

# ---------------------------------------------------------------- shared pieces
def shingles(m, a, b, c, d, band='grey', tint=WHITE, step=25, wide=(13, 24), thick=1.8, patch=None, lift=3.5, jag=3.):
    """Rows of split boards from the eave a-b up to the ridge d-c. Each row lies on the one below."""
    up = math.dist(mix(a, b, .5), mix(d, c, .5)); rows = max(1, round(up / step)); n = unit(cross(sub(b, a), sub(d, a))); n = n if n[2] > 0 else mul(n, -1)
    for r in range(rows):
        t0, t1 = r / rows, min(1, (r + 1.55) / rows); L0, R0, L1, R1 = mix(a, d, t0), mix(b, c, t0), mix(a, d, t1), mix(b, c, t1); long = math.dist(L0, R0); at = -m.roll(0, wide[0])
        while at < long - 2:
            w = m.roll(*wide); x0, x1 = max(at, 0) / long, min(at + w - .7, long) / long; at += w
            if x1 - x0 < 2.5 / long: continue
            drop = m.roll(-jag, jag) / up; hi = lift + m.roll(-.5, 1.2); col = dim(tint, m.roll(.62, 1.12)); bd = band
            if patch and m.roll(0, 1) < patch[1]: bd, col = patch[0], dim(WHITE, m.roll(.55, .9))
            p = [add(mix(L0, R0, x0), mul(sub(L0, L1), drop)), add(mix(L0, R0, x1), mul(sub(L0, L1), drop)), mix(L1, R1, x1), mix(L1, R1, x0)]
            top = [add(q, mul(n, hi + thick if k < 2 else .6)) for k, q in enumerate(p)]; low = [add(q, mul(n, hi if k < 2 else -.6)) for k, q in enumerate(p)]
            m.quad(bd, top, n, col, 1); m.quad(bd, [top[0], top[1], low[1], low[0]], sub(L0, L1), dim(col, .6)); s0 = sub(L0, R0)
            m.quad(bd, [top[0], top[3], low[3], low[0]], s0, dim(col, .7)); m.quad(bd, [top[1], top[2], low[2], low[1]], mul(s0, -1), dim(col, .7))
    m.quad('grey', [add(a, mul(n, -2)), add(b, mul(n, -2)), add(c, mul(n, -2)), add(d, mul(n, -2))], mul(n, -1), (.16, .13, .10)) # the boards seen from below
def plates(m, a, b, c, d, step=62, wide=(52, 84), copper=.35, tint=WHITE):
    """Old-World casing plates lapped like slates."""
    shingles(m, a, b, c, d, 'enamel', tint, step, wide, .9, ('copper', copper), 2.2, 2.)
def courses(m, pts, lo, hi, thick=14, tint=SAND, row=24, size=(34, 62), out=1, top=None):
    """Roughly coursed stone along a line of points, from lo to hi. The line's left side is out when out is 1."""
    n = max(1, round((hi - lo) / row)); h = (hi - lo) / n
    for (ax, ay), (bx, by_) in zip(pts, pts[1:]):
        long = math.hypot(bx - ax, by_ - ay); ux, uy = (bx - ax) / long, (by_ - ay) / long; R = axes((ux, uy, 0), (0, 0, 1))
        for k in range(n):
            at = 0; m.damp = .36 - .22 * k / n
            while at < long - 1:
                w = m.roll(*size); w = long - at if long - at - w < size[0] * .6 else w; z = lo + h * (k + .5); mid = at + w / 2; at += w; g = m.roll(-1.6, 2.2)
                m.block('stone', (ax + ux * mid, ay + uy * mid, z), (w / 2 - .5, thick / 2 + g, h / 2 - .4), dim(tint, m.roll(.68, 1.12)), 2.4, R)
def planks(m, a, b, lo, hi, out, band='grey', tint=WHITE, wide=(15, 22), thick=2.2, top=None, gaps=()):
    """Upright boards from a to b. top(t) gives a sloping head. gaps are (from, to, above, below) in cm along the wall: openings."""
    long = math.hypot(b[0] - a[0], b[1] - a[1]); u = ((b[0] - a[0]) / long, (b[1] - a[1]) / long, 0); R = axes(u, (0, 0, 1)); at = 0
    while at < long - 1:
        w = m.roll(*wide); w = long - at if long - at - w < 9 else w; mid = at + w / 2; head = top(mid / long) if top else hi; col = dim(tint, m.roll(.70, 1.08)); at += w; g = m.roll(0, 1.2); runs = [(lo, head)]
        for g0, g1, z0, z1 in gaps:
            if g0 - w * .35 < mid < g1 + w * .35: runs = [(lo, z0), (z1, head)]
        for z0, z1 in runs:
            if z1 - z0 > 3: m.block(band, add((a[0] + u[0] * mid, a[1] + u[1] * mid, (z0 + z1) / 2), mul(out, g)), (w / 2 - .25, thick, (z1 - z0) / 2), col, .5, R)
def beam(m, a, b, w=9, h=9, band='warm', tint=WHITE, edge=1.3, up=(0, 0, 1)):
    d = sub(b, a); long = math.sqrt(dot(d, d)); R = axes(d, up if abs(dot(unit(d), up)) < .95 else (1, 0, 0)); m.block(band, mix(a, b, .5), (long / 2, w, h), tint, edge, R)
def door(m, at, yaw, w, h, band='warm', tint=WHITE):
    """A boarded door in a frame, its face at the local origin looking along +X."""
    R0, T0 = m.R, m.T; m.R = turn(yaw); m.T = at
    for k in range(5): m.block(band, (-4, -w / 2 + w * (k + .5) / 5, h / 2), (2, w / 10 - .3, h / 2 - 1), dim(tint, m.roll(.6, .8)), .5)
    for z in (h * .2, h * .78): m.block('iron', (-1.4, 0, z), (.7, w * .46, 3), WHITE, .3)
    m.lathe('copper', [(4.2, 0), (4.2, 1), (2.6, 1.6), (.05, 1.6)], 10, WHITE, (-1.6, w * .34, h * .47), axes((0, 0, 1), (1, 0, 0)))
    for sg in (-1, 1): m.block('carved', (0, sg * (w / 2 + 7), h / 2 + 2), (6, 7, h / 2 + 4), WHITE, 1)
    m.block('carved', (1, 0, h + 9), (7, w / 2 + 19, 8), WHITE, 1); m.block('stone', (6, 0, -2), (17, w / 2 + 8, 4), dim(SAND, .8), 2); m.R, m.T = R0, T0
def window(m, at, yaw, w, h, shutters=True, lit=DUSK, paint='teal'):
    R0, T0 = m.R, m.T; m.R = turn(yaw); m.T = at
    m.block('glow', (-5, 0, 0), (.6, w / 2, h / 2), lit, 0)
    for k in (-1, 0, 1): m.block('warm', (-2.5, k * w / 2 * .98, 0), (2.4, 1.8 if k == 0 else 3.5, h / 2 + 3), dim(WHITE, .75), .5)
    for z in (-1, 0, 1): m.block('warm', (-2.2, 0, z * h / 2), (2.6 if z else 2.1, w / 2 + 3, 1.6 if z == 0 else 3.4), dim(WHITE, .75), .5)
    m.block('warm', (3, 0, -h / 2 - 4), (6, w / 2 + 9, 2), dim(WHITE, .9), .6)
    for sg in (-1, 1) if shutters else ():
        for k in range(3): m.block('warm', (2.4, sg * (w / 2 + 6 + w * .16 * (k + .5)), 0), (1.3, w * .08 - .2, h / 2 + 3), dim((.30, .52, .50) if paint == 'teal' else (.80, .34, .22), m.roll(.8, 1.05)), .4)
        for z in (-.3, .3): m.block('iron', (3.9, sg * (w / 2 + 6 + w * .24), z * h), (.5, w * .22, 1.3), WHITE, .2)
    m.R, m.T = R0, T0
def lantern(m, at, size=1., hang=14):
    x, y, z = at; k = size; L = lambda ls: [(r * k, h * k) for r, h in ls]
    m.tube('iron', [(x, y, z + hang), (x, y, z - 2)], [.5], 5, WHITE, False)
    m.lathe('copper', L([(9, -14), (9.4, -13), (5.5, -7), (1.8, -3), (1.5, 0), (.05, 1)]), 12, WHITE, at); m.lathe('glow', L([(.05, -33), (5.2, -33), (6, -24), (5, -14)]), 12, LAMP, at); m.lathe('copper', L([(.05, -38), (7, -37), (7.6, -34.5), (6.6, -33), (.05, -32.8)]), 12, WHITE, at)
    for a in range(4): d = turn(90 * a + 45)[0]; m.pole('iron', add(at, (d[0] * 6.9 * k, d[1] * 6.9 * k, -34 * k)), add(at, (d[0] * 6.9 * k, d[1] * 6.9 * k, -13.4 * k)), .55, None, 5)
def barrel(m, x, y, r=24, h=66, water=False, lid=True):
    m.stand(x, y, m.roll(0, 360)); m.tube('grey', [(0, 0, -8), (0, 0, h * .18), (0, 0, h * .5), (0, 0, h * .82), (0, 0, h)], [r * .88, r * .97, r * 1.04, r * .97, r * .88], 16, dim(WHITE, m.roll(.68, .85)), False)
    for z in (.14, .36, .64, .88): w = r * (.90 + .14 * math.sin(z * math.pi)) + .4; m.lathe('iron', [(w, -2), (w + 1, -2), (w + 1, 2), (w, 2)], 16, WHITE, (0, 0, h * z))
    m.lathe('warm', [(r * .88, h), (r * .80, h), (r * .78, h - 4)], 16, dim(WHITE, .7)); m.lathe('iron' if water else 'grey', [(r * .80, h - 4), (.05, h - 4)], 14, (.22, .34, .38) if water else dim(WHITE, .6)); m.put()
def crate(m, x, y, h=(26, 22, 20), yaw=0, z=None, band='grey'):
    if z is None: m.stand(x, y, yaw)
    else: m.put((x, y, z), turn(yaw))
    a, b, c = h; col = m.roll(.7, .95)
    for k in range(3): z0 = c * (2 * k + 1) / 3; m.block(band, (0, 0, z0), (a, b, c / 3 - .4), dim(WHITE, col * m.roll(.9, 1.1)), .6)
    for sx in (-1, 1):
        for sy in (-1, 1): m.block('warm', (sx * (a - 2), sy * (b - 2), c), (3.4, 3.4, c + .6), dim(WHITE, .7), .6)
    m.put()
def sack(m, x, y, s=1., z=None, tint=(.75, .66, .50)):
    if z is None: m.stand(x, y, m.roll(0, 360))
    else: m.put((x, y, z), turn(m.roll(0, 360)))
    m.lathe('ochre', [(13 * s, -2), (17 * s, 5 * s), (17.5 * s, 16 * s), (14 * s, 28 * s), (5 * s, 35 * s), (4 * s, 37 * s), (7 * s, 43 * s), (.05, 42 * s)], 12, tint); m.coil((0, 0, 36 * s), (0, 0, 1), 4.6 * s, 2, .7); m.put()
def basket(m, x, y, r=18, h=26, fill=None, z=None):
    if z is None: m.stand(x, y)
    else: m.put((x, y, z))
    m.lathe('wicker', [(r * .76, 0), (r * .9, h * .3), (r, h * .7), (r * .97, h)], 16, WHITE); m.lathe('rope', [(r * .95, h - 1.5), (r * 1.05, h), (r, h + 2), (r * .9, h + 1), (r * .88, h - 6)], 16)
    m.lathe('wicker', [(r * .9, h - 6), (.05, h - 5)], 12, dim(WHITE, .3))
    for k in range(9 if fill else 0):
        a, q = k * 2.4, r * .78 * math.sqrt((k + .5) / 9); m.lathe('yarn', [(.05, -4.6), (3.4, -3.2), (4.6, 0), (3.4, 3.2), (.05, 4.6)], 8, dim(fill, m.roll(.75, 1.15)), (q * math.cos(a), q * math.sin(a), h - 2.5 + m.roll(0, 2)), turn(m.roll(0, 360), m.roll(-40, 40)))
    m.put()
def logs(m, x, y, yaw, long=46, rows=4, wide=6):
    m.stand(x, y, yaw)
    for r in range(rows):
        for k in range(wide - (r % 2)): q = m.roll(5.2, 6.6); yy = (k - (wide - 1 - r % 2) / 2) * 12.8; m.pole('warm' if (r + k) % 3 == 0 else 'grey', (-long + m.roll(-2, 2), yy, 6 + r * 11), (long + m.roll(-2, 2), yy, 6 + r * 11), q, q * .95, 7, dim(WHITE, m.roll(.65, .95)))
    for sx in (-.6, .6):
        for sy in (-1, 1): m.pole('grey', (sx * long, sy * (wide * 6.4 + 3), -10), (sx * long, sy * (wide * 6.4 + 2), rows * 11 + 10), 2.2, 1.8, 6, dim(WHITE, .7))
    m.put()
def spokes(m, at, R, r=38):
    """A spare cart wheel."""
    R0, T0 = m.R, m.T; m.T = add(by(R0, at), T0); m.R = R; m.lathe('warm', [(r - 5, -3.4), (r, -3.6), (r, 3.6), (r - 5, 3.4), (r - 5, -3.4)], 26, dim(WHITE, .8)); m.lathe('iron', [(r, -3.8), (r + 1.3, -3.8), (r + 1.3, 3.8), (r, 3.8)], 26); m.lathe('grey', [(.05, -8), (7, -8), (8.4, 0), (7, 8), (.05, 8)], 12, dim(WHITE, .8))
    for k in range(10): d = turn(36 * k)[0]; m.pole('warm', mul(d, 7), mul(d, r - 4), 2.1, 1.7, 6, dim(WHITE, .85))
    m.R, m.T = R0, T0
RING = lambda r, n, a0=0, a1=360: [(r * math.cos(math.radians(a0 + (a1 - a0) * k / n)), r * math.sin(math.radians(a0 + (a1 - a0) * k / n))) for k in range(n + 1)]
def mark(m, at, R, r=34, band='copper'):
    """The broken ring and the seed, Sunreach's own sign, cut from Old-World plate."""
    R0, T0 = m.R, m.T; m.T = add(by(R0, at), T0); m.R = R
    for a0, a1 in ((15, 155), (205, 350)):
        arc = [(math.cos(math.radians(a0 + (a1 - a0) * k / 10)), math.sin(math.radians(a0 + (a1 - a0) * k / 10))) for k in range(11)]
        for z in (-1.8, 1.8): m.grid('frame', [[((c * q, s_ * q, z), (0, 0, z), (c * q / 110 + .3, .695 + s_ * q / 1100), dim(WHITE, .95), (0, 0, 1 if z > 0 else -1)) for c, s_ in arc] for q in (r * .74, r)])
        for q, o in ((r * .74, -1), (r, 1)): m.grid('frame', [[((c * q, s_ * q, z), (c * o, s_ * o, 0), (k * .05, .70 + z * .004), dim(WHITE, .7), (c * o, s_ * o, 0)) for k, (c, s_) in enumerate(arc)] for z in (-1.8, 1.8)])
    m.lathe(band, [(.05, -2.6), (r * .17, -1.4), (r * .17, 1.4), (.05, 2.6)], 6, (.95, .62, .40)); m.block('copper', (0, 0, 0), (r * .36, r * .10, 2), WHITE, .9, turn(35)); m.R, m.T = R0, T0
def banner(m, at, yaw, w, h, field, shapes=(), trim=GOLD):
    """Cloth hung from its top edge, facing +X. Alpha is how far it sways."""
    R0, T0 = m.R, m.T; m.T = add(by(R0, at), T0); m.R = tuple(by(R0, v) for v in turn(yaw))
    def p(y, z, off, c): d = min(max(-z / h, 0), 1.2); return ((1.9 * d * math.sin(y * .115 + z * .045) + off, y * (1 - .05 * d), z), (1, 0, 0), (.702 + .056 * (y / w + .5), .715 + .17 * min(d, 1)), (*c, .30 * d), (1, 0, 0))
    s = lambda y: -h - (9 if abs(y) < w * .26 else 0)
    m.grid('sway', [[p(w * (i / 6 - .5), s(w * (i / 6 - .5)) * j / 8, 0, dim(field, 1 - .1 * (i & 1))) for i in range(7)] for j in range(9)])
    for y0, y1, z0, z1, c in [(-w / 2, w / 2, -h * .88, -h * .96, trim), (-w / 2, w / 2, -2, -7, trim), *shapes]:
        for o in (-.8, .8): m.grid('sway', [[p(y0 + (y1 - y0) * i / 3, z, o, c) for i in range(4)] for z in (z0, z1)])
    m.R, m.T = R0, T0

# ---------------------------------------------------------------- the buildings
def hall(m):
    """The Seekers' Lodge. A long low roof with a smoke louvre and crossed horns: the biggest thing in the lane."""
    D, L, H = 180, 330, 262
    courses(m, [(D, -L), (D, L), (-D, L), (-D, -L), (D, -L)], -70, 30, 22, SAND, 24)
    wall = lambda a, b, out, **k: planks(m, a, b, 30, H, out, 'grey', (.80, .74, .68), **k)
    wall((D - 6, -L + 6), (D - 6, L - 6), (1, 0, 0), gaps=((253, 395, 30, 245), (78, 158, 105, 190), (490, 570, 105, 190))); wall((-D + 6, L - 6), (-D + 6, -L + 6), (-1, 0, 0))
    ridge, eave = 560, 232
    for sg in (-1, 1):
        planks(m, (-D + 6, sg * (L - 6)), (D - 6, sg * (L - 6)), 30, H, (0, sg, 0), 'grey', (.80, .74, .68), top=lambda t: min(ridge - 18, H + (ridge - 20 - H) * (1 - abs(2 * t - 1)) * 1.06)); window(m, (0, sg * (L + 1), 360), 90 * sg, 52, 46, False)
        for x in (-D + 4, -60, 60, D - 4): beam(m, (x, sg * (L + 2), 26), (x, sg * (L + 2), H if abs(x) > 100 else H + 150), 8, 7, 'warm', dim(WHITE, .78))
        for z in (36, H): beam(m, (-D - 9, sg * (L + 5), z), (D + 17, sg * (L + 5), z), 7.6, 10, 'warm', dim(WHITE, .82))
    for y in (-L + 4, -165, -78, 78, 165, L - 4): beam(m, (D + 2, y, 26), (D + 2, y, H), 7, 8, 'warm', dim(WHITE, .8))
    beam(m, (D + 3, -L - 10, H), (D + 3, L + 10, H), 9, 9, 'carved'); beam(m, (D + 3, -L, 36), (D + 3, -78, 36), 6, 8, 'warm', dim(WHITE, .8)); beam(m, (D + 3, 78, 36), (D + 3, L, 36), 6, 8, 'warm', dim(WHITE, .8))
    for y in (-37, 37): door(m, (D - 2, y, 30), 0, 70, 206)
    for y in (-208, 208): window(m, (D + 2, y, 148), 0, 72, 78)
    # roof: one long slope behind, and in front it kicks out over the porch
    E, Q = L + 48, [(0, ridge), (D + 42, eave + 34), (D + 138, eave - 8)]; col = (.66, .58, .50)
    shingles(m, (Q[1][0], -E, Q[1][1]), (Q[1][0], E, Q[1][1]), (0, E, ridge), (0, -E, ridge), 'grey', col, 27, patch=('copper', .012)); shingles(m, (Q[2][0], -E, Q[2][1]), (Q[2][0], E, Q[2][1]), (Q[1][0], E, Q[1][1] + 4), (Q[1][0], -E, Q[1][1] + 4), 'grey', col, 27, patch=('copper', .02))
    shingles(m, (-D - 52, E, eave + 18), (-D - 52, -E, eave + 18), (0, -E, ridge), (0, E, ridge), 'grey', col, 27)
    beam(m, (0, -E - 6, ridge + 6), (0, E + 6, ridge + 6), 11, 6, 'grey', (.62, .55, .48), 2)
    for sg in (-1, 1):
        y = sg * (E + 3); beam(m, (D + 46, y, eave + 30), (-26, y, ridge + 46), 3.4, 11, 'carved', WHITE, 1); beam(m, (-D - 58, y, eave + 12), (26, y, ridge + 46), 3.4, 11, 'carved', WHITE, 1); beam(m, (D + 144, y, eave - 12), (D + 38, y, eave + 34), 3.2, 9, 'carved', WHITE, 1); mark(m, (0, y + sg * 5, ridge - 42), axes((1, 0, 0), (0, sg, 0)), 30)
    # the smoke louvre
    for sg in (-1, 1): shingles(m, (sg * 62, -66 * sg, ridge + 22), (sg * 62, 66 * sg, ridge + 22), (0, 66 * sg, ridge + 74), (0, -66 * sg, ridge + 74), 'grey', col, 22)
    for y in (-56, 0, 56):
        for x in (-36, 36): m.pole('grey', (x, y, ridge - 40), (x, y, ridge + 44), 4, 3.6, 7, dim(WHITE, .7))
    m.block('grey', (0, 0, ridge + 14), (30, 52, 12), (.14, .11, .09), 1); beam(m, (0, -70, ridge + 78), (0, 70, ridge + 78), 7, 5, 'grey', (.62, .55, .48), 1.5)
    # the porch
    for y in (-L + 10, -112, 112, L - 10):
        m.block('stone', (262, y, -14), (17, 17, 28), dim(SAND, m.roll(.8, 1)), 3); m.pole('warm', (262, y, 12), (262, y, 212), 9.5, 8, 10, dim(WHITE, .9), 1); m.coil((262, y, 190), (0, 0, 1), 9.4, 5); m.coil((262, y, 30), (0, 0, 1), 10.4, 3)
        for s_ in (-1, 1): beam(m, (262, y + s_ * 3, 168), (262, y + s_ * 40, 208), 4, 5, 'warm', dim(WHITE, .8))
    beam(m, (262, -L - 30, 219), (262, L + 30, 219), 9, 9, 'carved')
    for k in range(7): x = 190 + 13.4 * k; beam(m, (x, -L + 2 + m.roll(-3, 3), 7), (x, L - 2 + m.roll(-3, 3), 7), 6.4, 3, 'grey', dim(WHITE, m.roll(.68, .92)), .8)
    beam(m, (283, -L, 0), (283, L, 0), 4, 11, 'warm', dim(WHITE, .7)); m.block('stone', (306, 0, -6), (18, 62, 8), dim(SAND, .85), 3)
    for y in (-222, 205): # benches against the wall
        m.block('warm', (205, y, 52), (17, 62, 3), dim(WHITE, .92), 1)
        for e in (-48, 48): m.block('grey', (205, y + e, 30), (13, 4, 20), dim(WHITE, .7), 1)
    for k in range(5): m.pole('warm', (197 + k % 2 * 3, -L + 30 + k * 11, 10), (188, -L + 36 + k * 11, 196 + 5 * (k % 3)), 1.5, 1.2, 6); m.lathe('iron', [(1.4, 0), (4.2, 6), (.05, 30)], 6, WHITE, (188, -L + 36 + k * 11, 192 + 5 * (k % 3)))
    lantern(m, (262, -58, 196)); lantern(m, (262, 58, 196)); barrel(m, 318, L - 30, 22, 60); sack(m, 322, L - 78); crate(m, 320, -L + 22, yaw=8); crate(m, 318, -L + 24, (20, 18, 15), -14, m.under(318, -L + 24) + 41); m.put()
    for y in (-165, 165): banner(m, (275, y, 205), 0, 46, 112, LAKE, [(-14, 14, -38, -42, CREAM), (-3, 3, -26, -72, CREAM), (-14, 14, -62, -66, CREAM)])

def house(m):
    """Nell's. Stone below, timber above, a steep gable of salvaged plate towards the lane, and the forge's big chimney."""
    D, W = 150, 170; lo = -95
    courses(m, [(D, -W), (D, W), (-D, W), (-D, -W), (D, -W)], lo, 172, 24, dim(SAND, .95), 27, (38, 70)); m.block('stone', (0, 0, 40), (D - 12, W - 12, 130), dim(SOOT, .8), 0)
    H, top, eave = 405, 720, 372; J = D + 22 # the upper floor leans out over the door
    for k in range(7): beam(m, (D - 30, -W + 12 + (2 * W - 24) * k / 6, 180), (J + 14, -W + 12 + (2 * W - 24) * k / 6, 180), 6, 8, 'warm', dim(WHITE, .75))
    head = lambda t: min(top - 26, H + (top - 24 - H) * (1 - abs(2 * t - 1)) * 1.04)
    planks(m, (J, -W), (J, W), 188, H, (1, 0, 0), 'warm', (.86, .78, .70), top=head, gaps=((60, 128, 246, 336), (212, 280, 246, 336))); planks(m, (-D, W), (-D, -W), 172, H, (-1, 0, 0), 'warm', (.8, .72, .64), top=head)
    for sg in (-1, 1): planks(m, (-D, sg * W), (J, sg * W), 180, H - 18, (0, sg, 0), 'warm', (.82, .74, .66)); window(m, (0, sg * (W + 4), 290), 90 * sg, 58, 72, True, DUSK, 'red'); beam(m, (-D - 6, sg * (W + 2), 184), (J + 8, sg * (W + 2), 184), 8, 9, 'carved')
    for y in (-W, W): beam(m, (J + 3, y, 176), (J + 3, y, H + 6), 9, 8, 'warm', dim(WHITE, .7))
    for z in (186, H): beam(m, (J + 4, -W - 8, z), (J + 4, W + 8, z), 8, 9, 'carved')
    beam(m, (J + 5, 0, H), (J + 5, 0, top - 40), 7, 6, 'warm', dim(WHITE, .7))
    for sg in (-1, 1): beam(m, (J + 5, sg * 90, H + 6), (J + 5, sg * 8, H + 132), 6, 5, 'warm', dim(WHITE, .7)); window(m, (J + 4, sg * 75, 290), 0, 62, 84, True, DUSK, 'red')
    mark(m, (J + 12, 0, H + 176), axes((0, 1, 0), (1, 0, 0)), 27); door(m, (D + 19, -72, -20), 0, 92, 178); window(m, (D + 21, 74, 82), 0, 60, 62, False, LAMP)
    for k in range(3): m.block('stone', (D + 30 + 26 * k, -72, -40 - 20 * k), (22, 66 - 4 * k, 17), dim(SAND, m.roll(.75, .95)), 2.6)
    F, B, e = J + 44, -D - 34, W + 46
    for sg in (-1, 1):
        plates(m, (F if sg > 0 else B, sg * e, eave), (B if sg > 0 else F, sg * e, eave), (B if sg > 0 else F, 0, top), (F if sg > 0 else B, 0, top), 58, (48, 80), .30)
        for x in (F + 2, B - 2): beam(m, (x, sg * (e + 6), eave - 8), (x, -sg * 10, top + 18), 3.6, 11, 'warm', (.62, .30, .20), 1)
    beam(m, (B - 4, 0, top + 7), (F + 4, 0, top + 7), 9, 5, 'copper', dim(WHITE, .85), 1.5)
    # the chimney stands outside the east wall, down to its own footing
    y = -W - 44; courses(m, [(26, y - 40), (26, y + 40), (-74, y + 40), (-74, y - 40), (26, y - 40)], lo, 330, 22, dim(SAND, .9), 27, (34, 60)); m.block('stone', (-24, y, 110), (40, 30, 220), dim(SOOT, .7), 0)
    courses(m, [(6, y - 24), (6, y + 30), (-54, y + 30), (-54, y - 24), (6, y - 24)], 330, 775, 20, dim(SAND, .8), 25, (26, 44)); m.block('stone', (-24, y + 3, 779), (42, 38, 7), dim(SAND, .7), 3); m.block('stone', (-24, y + 3, 781), (18, 15, 6), dim(SOOT, .3), 1)
    for sg in (-1, 1): m.pole('iron', (-24 + sg * 26, y + 3, 782), (-24 + sg * 20, y + 3, 806), 1.5)
    m.lathe('copper', [(44, 804), (45, 806), (18, 822), (.05, 828)], 4, dim(WHITE, .9), (-24, y + 3, 0), turn(45)); m.lathe('copper', [(.05, 812), (44, 804)], 4, dim(WHITE, .3), (-24, y + 3, 0), turn(45))
    logs(m, 20, W + 42, 0, 60, 5, 4); barrel(m, D + 40, W - 18, 25, 70, True); crate(m, D + 46, 30, (28, 22, 16), 90)
    for k in range(4): m.stand(D + 46 + k * 7 % 11, 24 + k * 8); m.block('iron', (0, 0, 36 + k), (9, 7, 6), dim(WHITE, m.roll(.3, .6)), 2.4, turn(k * 50, 15)) # coal
    m.put()

def bunks(m):
    """The bunkhouse. A ring of wattle under a cone of patched canvas, its poles crossed at the smoke hole."""
    r, H, n = 186, 208, 12; courses(m, RING(r + 4, 16), -40, 26, 22, SAND, 30)
    for k in range(n):
        a0, a1 = 360 / n * k - 15, 360 / n * (k + 1) - 15; mid = (a0 + a1) / 2; d = turn(a0)[0]; m.pole('warm', (d[0] * r, d[1] * r, 10), (d[0] * r, d[1] * r, H + 8), 6.5, 5.6, 8, dim(WHITE, .85), .8); m.coil((d[0] * r, d[1] * r, H - 10), (0, 0, 1), 6.8, 4)
        if k == 0: continue # the way in
        pts = [(math.cos(math.radians(a0 + (a1 - a0) * i / 6)), math.sin(math.radians(a0 + (a1 - a0) * i / 6))) for i in range(7)]
        for z0, z1, c in ((26, 92, .95), (92, 150, .82), (150, H, .9)): m.grid('frame', [[((c_ * (r - 3 + 2 * (i % 2)), s_ * (r - 3 + 2 * (i % 2)), z), (c_, s_, 0), (k * .37 + i * 16.2 / 150, .473 + .086 * j), dim(WHITE, c * .95), None) for i, (c_, s_) in enumerate(pts)] for j, z in ((0, z0), (1, z1))])
        for z in (30, 96, 152): p, q = pts[0], pts[-1]; m.pole('grey', (p[0] * (r + 1), p[1] * (r + 1), z), (q[0] * (r + 1), q[1] * (r + 1), z + 2), 2.4, 2.2, 6, dim(WHITE, .7))
        if k in (3, 9): window(m, (*mul(turn(mid)[0], r + 4)[:2], 122), mid, 46, 42, False, LAMP)
    d0 = r * math.cos(math.radians(15)); m.block('grey', (d0 - 14, 0, 100), (3, 44, 100), (.06, .05, .04), 0)
    for sg in (-1, 1): m.grid('cloth', [[((d0 - 4 + 4 * math.sin(i * 1.9), sg * (12 + 33 * i / 6) + (sg * 10 * (1 - j / 5)) * (i == 0), 202 - 190 * j / 5), (1, 0, 0), (i * .035, .385 + .043 * j / 5), dim(WHITE, .9 - .12 * (i % 2)), None) for i in range(7)] for j in range(6)]) # door curtain, parted
    beam(m, (d0, -56, 206), (d0, 56, 206), 6, 8, 'carved'); m.block('stone', (r + 16, 0, 2), (26, 46, 8), dim(SAND, .85), 3)
    # roof: sixteen gores that sag between the poles
    R, top, seg = 250, 452, 16; rows = []
    for j in range(9):
        t = j / 8; row = []
        for i in range(seg * 4 + 1):
            a = 2 * math.pi * i / (seg * 4); s_ = math.sin(math.pi * (i % 4) / 4); q = R + (24 - R) * t; q += s_ * (-3 if j else 2); z = 190 + (top - 190) * t ** 1.13 - s_ * 9 * math.sin(math.pi * min(t + .15, 1)) + (7 * s_ if j == 0 else 0)
            row.append(((math.cos(a) * q, math.sin(a) * q, z), (math.cos(a), math.sin(a), 1), (4 * i / (seg * 4), .371 - .365 * t), dim(WHITE, .95 - .08 * s_), None))
        rows.append(row)
    m.grid('cloth', rows, True)
    for k in range(seg): d = turn(360 / seg * k)[0]; m.pole('rope', (d[0] * R, d[1] * R, 193), (d[0] * 26, d[1] * 26, top + 3), 1.3, 1.1, 5); m.pole('grey', (d[0] * 200, d[1] * 200, 205), (d[0] * (R + 9), d[1] * (R + 9), 184), 2.6, 2.2, 6, dim(WHITE, .8))
    for k in range(6): d = turn(60 * k + 12)[0]; m.pole('grey', (d[0] * 34, d[1] * 34, top - 22), (-d[0] * 26 + d[1] * 8, -d[1] * 26 - d[0] * 8, top + 84 + 9 * (k % 3)), 3.2, 2.2, 7, dim(WHITE, .85))
    m.coil((0, 0, top + 30), (0, 0, 1), 11, 5, 1.3); m.lathe('leather', [(44, top - 14), (30, top + 6), (18, top + 16)], 16, WHITE)
    lantern(m, (d0 + 26, 62, 176), 1, 12); m.pole('iron', (d0 - 6, 62, 190), (d0 + 28, 62, 190), 1.2)
    for y, w in ((-96, 'teal'), (-122, 'red')): m.stand(r + 26, y); m.tube(w, [(0, -16, 9), (0, 16, 9)], [9, 9], 10) # airing bedrolls
    m.stand(r + 26, -109); m.tube('ochre', [(0, -17, 26), (0, 17, 26)], [8.5], 10); sack(m, r + 40, 104, .9); m.put()

def trader(m):
    """Road goods under one sheet of plate that tips towards the back. Open along the lane."""
    for y in (-160, 0, 160):
        for x, top in ((92, 282), (-88, 226)): m.block('stone', (x, y, -6), (13, 13, 16), dim(SAND, .85), 2.4); m.pole('grey', (x, y, 4), (x, y, top), 7.2, 6.2, 9, dim(WHITE, .9), 1); m.coil((x, y, top - 14), (0, 0, 1), 7.4, 4)
        beam(m, (122, y, 296), (-118, y, 222), 5, 7, 'warm', dim(WHITE, .8))
    for x, z in ((92, 286), (-88, 231)): beam(m, (x, -178, z), (x, 178, z), 6, 8, 'carved')
    plates(m, (-132, 192, 226), (-132, -192, 226), (130, -192, 309), (130, 192, 309), 66, (56, 88), .22); planks(m, (-90, 158), (-90, -158), 0, 222, (-1, 0, 0), 'grey', (.78, .72, .66))
    for sg in (-1, 1): planks(m, (-88, sg * 160), (-6, sg * 160), 0, 226, (0, sg, 0), 'grey', (.78, .72, .66), top=lambda t: 226 + 22 * t)
    # counter, and what the last cart brought
    for k in range(3): m.block('warm', (74 + 13 * (k - 1), -38, 92), (6.3, 108, 2.4), dim(WHITE, m.roll(.85, 1)), .8)
    planks(m, (84, -140), (84, 64), 2, 88, (1, 0, 0), 'warm', (.8, .7, .6)); 
    for y, c in ((-120, (.75, .30, .10)), (-82, (.60, .58, .20)), (-44, (.72, .16, .12))): basket(m, 74, y, 15, 15, c, 94.5)
    for k, (w, y) in enumerate((('red', 6), ('ochre', 24), ('teal', 42))): m.put(); m.tube(w, [(56, y, 103), (96, y, 103)], [8.2], 12); 
    m.put()
    for z in (70, 128, 184):
        m.block('grey', (-62, 0, z), (20, 150, 2), dim(WHITE, .85), .7)
        for k in range(9):
            y = -132 + 33 * k + m.roll(-3, 3); f = (k + int(z)) % 4
            if f == 0: m.lathe('clay', [(7, 0), (11, 8), (11, 16), (6.5, 24), (7.5, 28), (5, 28)], 12, dim(WHITE, m.roll(.6, 1)), (-60, y, z + 2))
            elif f == 1: crate(m, -62, y, (12, 12, 9), m.roll(-8, 8), z + 2, 'warm')
            elif f == 2: basket(m, -62, y, 12, 17, None, z + 2)
            else: m.put(); m.tube(('red', 'ochre', 'teal')[k % 3], [(-76, y, z + 9), (-46, y, z + 9)], [7], 10)
    for y in (-150, 150): m.block('grey', (-62, y, 100), (18, 3, 100), dim(WHITE, .7), .8)
    for k, y in enumerate((-120, -92, 96, 120)): m.coil((92, y, 240 - 6 * (k % 2)), (1, .2, 0), 12 - k % 2 * 3, 3, 1.4, 'wire' if k % 2 else 'rope'); m.pole('iron', (92, y, 276), (92, y, 250), .7)
    lantern(m, (110, 40, 268), 1.1); barrel(m, 112, 128, 23, 64); barrel(m, 64, 128, 22, 60); sack(m, 128, 84); sack(m, 138, 108, .85); sack(m, 24, 124, 1); crate(m, 122, -150, (24, 22, 20), 12); m.put(); spokes(m, (98, -188, 40), turn(10, 0, 78), 38)
    for y in (-78, 84): banner(m, (134, y, 300), 0, 128, 30, RUST if y < 0 else GOLD, (), CREAM)

def tower(m):
    """The watch. Stone foot, splayed legs, a copper cap, and the lamp that answers the Relay."""
    courses(m, [(112, -112), (112, 112), (-112, 112), (-112, -112), (112, -112)], -40, 150, 24, SAND, 27, (40, 72)); m.block('stone', (0, 0, 60), (100, 100, 86), dim(SAND, .7), 2); door(m, (126, -30, 4), 0, 78, 128)
    F = 436; leg = lambda sx, sy, z: (sx * (104 - 14 * (z - 140) / 300), sy * (104 - 14 * (z - 140) / 300), z)
    for sx in (-1, 1):
        for sy in (-1, 1): m.pole('grey', leg(sx, sy, 138), leg(sx, sy, F), 9, 8, 10, dim(WHITE, .92), 1); m.pole('grey', (sx * 102, sy * 102, F), (sx * 96, sy * 96, 640), 6.5, 5.6, 9, dim(WHITE, .92), .8); m.coil(leg(sx, sy, 290), (0, 0, 1), 9.6, 5); m.coil((sx * 96, sy * 96, 628), (0, 0, 1), 6.8, 4)
    for s_ in (-1, 1):
        for a, b in (((1, s_), (-1, s_)), ((s_, 1), (s_, -1))): beam(m, leg(*a, 292), leg(*b, 292), 5, 6, 'warm', dim(WHITE, .8)); m.pole('grey', leg(*a, 160), leg(*b, 284), 4, 3.6, 7, dim(WHITE, .8)); m.pole('grey', leg(*a, 300), leg(*b, 424), 4, 3.6, 7, dim(WHITE, .8))
    for x in (-90, 0, 90): beam(m, (x, -146, F - 4), (x, 146, F - 4), 7, 8, 'warm', dim(WHITE, .78))
    for k in range(13): beam(m, (-142 + 284 * (k + .5) / 13, -144 + m.roll(-3, 3), F + 7), (-142 + 284 * (k + .5) / 13, 144 + m.roll(-3, 3), F + 7), 10.4, 3, 'grey', dim(WHITE, m.roll(.7, .95)), .8)
    for x0, y0, x1, y1 in ((138, -138, 138, 138), (-138, 138, -138, -138), (-138, -138, 40, -138), (138, 138, -138, 138)):
        for z in (F + 50, F + 92): beam(m, (x0, y0, z), (x1, y1, z), 3.2, 4.4, 'warm', dim(WHITE, .9))
        for k in range(8): p = mix((x0, y0, 0), (x1, y1, 0), k / 7); beam(m, (p[0], p[1], F + 8), (p[0], p[1], F + 92), 3, 3, 'warm', dim(WHITE, .75), .8)
    for s_ in (-1, 1): beam(m, (-112, s_ * 98, 644), (112, s_ * 98, 644), 6, 7, 'carved'); beam(m, (s_ * 98, -112, 644), (s_ * 98, 112, 644), 6, 7, 'carved')
    c = [(160, -160), (160, 160), (-160, 160), (-160, -160)]
    for k in range(4): a, b = c[k], c[(k + 1) % 4]; shingles(m, (*a, 630), (*b, 630), (b[0] * .03, b[1] * .03, 812), (a[0] * .03, a[1] * .03, 812), 'copper', dim(WHITE, .82), 30, (26, 40), 1, None, 2, 1.5); m.pole('copper', (*a, 636), (0, 0, 818), 3.4, 2.6, 7, dim(WHITE, .7))
    m.lathe('copper', [(9, 806), (10, 814), (4, 826), (6, 834), (4, 842), (.05, 872)], 12)
    m.lathe('copper', [(.05, F + 10), (24, F + 10), (20, F + 20), (9, F + 30), (9, F + 64), (16, F + 72), (30, F + 80), (30, F + 84), (.05, F + 84)], 16, dim(WHITE, .8)); m.lathe('glow', [(20, F + 84), (23, F + 100), (20, F + 118)], 16, LAMP); m.lathe('copper', [(28, F + 118), (29, F + 121), (12, F + 136), (.05, F + 142)], 16, WHITE)
    for k in range(6): d = turn(60 * k)[0]; m.pole('iron', (d[0] * 25, d[1] * 25, F + 83), (d[0] * 25, d[1] * 25, F + 119), 1.1, None, 6)
    for s_ in (-1, 1): m.pole('grey', (150 + 22, 74 + s_ * 20, -10), (146, 74 + s_ * 20, F + 96), 3.2, 2.8, 7, dim(WHITE, .85)) # ladder
    for k in range(17): z = 18 + 25.5 * k; x = 171 - 25 * z / (F + 90); m.pole('warm', (x, 52, z), (x, 96, z), 1.9, None, 6, dim(WHITE, .9))
    m.lathe('copper', [(4, 0), (5, 8), (11, 20), (14, 26), (12.6, 26), (.05, 14)], 14, WHITE, (110, -60, 600)); m.pole('iron', (110, -60, 604), (104, -60, 640), .9); logs(m, -40, -150, 0, 44, 3, 3); m.put()

def well(m):
    for k, (r, lo, hi, n) in enumerate(((54, -24, 22, 10), (53, 22, 46, 9), (53, 46, 68, 10))):
        pts = RING(r, n, 17 * k, 360 + 17 * k); courses(m, pts, lo, hi, 20, dim(SAND, .95), hi - lo, (60, 70))
    m.lathe('stone', [(44, 60), (44, 10), (.05, 10)], 18, dim(SOOT, .5)); m.lathe('iron', [(43, 26), (.05, 26)], 18, (.12, .20, .22)); m.damp = .12
    for k in range(9): a = 40 * k; d = turn(a)[0]; m.block('stone', (d[0] * 53, d[1] * 53, 73), (15, 19.5, 5.5), dim(SAND, m.roll(.85, 1.15)), 2.4, turn(a))
    for sg in (-1, 1): m.pole('warm', (0, sg * 64, -18), (0, sg * 64, 214), 6.4, 5.6, 9, dim(WHITE, .9), .6); m.coil((0, sg * 64, 196), (0, 0, 1), 6.6, 4); beam(m, (-52, sg * 64, 206), (52, sg * 64, 206), 4, 5, 'warm', dim(WHITE, .8)); beam(m, (64, sg * 84, 200), (-6, sg * 84, 262), 2.6, 6, 'carved', WHITE, .8); beam(m, (-64, sg * 84, 200), (6, sg * 84, 262), 2.6, 6, 'carved', WHITE, .8)
    for sg in (-1, 1): shingles(m, (sg * 66, -82 * sg, 204), (sg * 66, 82 * sg, 204), (0, 82 * sg, 262), (0, -82 * sg, 262), 'grey', (.66, .58, .50), 21, (11, 19), 1.5)
    beam(m, (0, -88, 265), (0, 88, 265), 5, 4, 'grey', (.6, .53, .46)); m.pole('warm', (0, -72, 138), (0, 72, 138), 6, 6, 10, dim(WHITE, .85)); m.coil((0, -6, 138), (0, 1, 0), 7.2, 8, 1.2); m.tube('iron', [(0, 72, 138), (0, 84, 138), (16, 84, 124), (16, 98, 124)], [1.4], 6)
    m.tube('rope', [(7, 2, 138), (7, 2, 104)], [1.1], 5, WHITE, False); m.lathe('grey', [(.05, 74), (11, 74), (13.5, 98), (12, 98), (10.5, 78)], 12, dim(WHITE, .85), (7, 2, 0)); m.lathe('iron', [(12.9, 90), (14, 90), (14, 93), (13, 93)], 12, WHITE, (7, 2, 0)); m.tube('iron', [(7, -11, 97), (7, -8, 106), (7, 2, 110), (7, 12, 106), (7, 15, 97)], [.7], 5)
    barrel(m, -22, -96, 20, 46, True); m.put()

def gate(m, half, east):
    """Two whole trunks and a beam. The west one carries the town's sign, the east one is high enough for the cart."""
    top = 452 if east else 424
    for sg in (-1, 1):
        y = sg * half; z = m.under(0, y); m.stand(0, y); courses(m, [(36, -36), (36, 36), (-36, 36), (-36, -36), (36, -36)], -40, 58, 20, SAND, 32, (34, 44)); m.block('stone', (0, 0, 62), (40, 40, 7), dim(SAND, .95), 3); m.put((0, 0, 0))
        m.tube('grey', [(0, y, z + 40), (1, y + 1, z + 160), (-1, y, 300), (0, y, top + 46)], [20, 18, 17, 15], 14, dim(WHITE, .9)); m.lathe('copper', [(17, top + 40), (18, top + 47), (10, top + 58), (.05, top + 74)], 12, WHITE, (0, y, 0))
        for h in (z + 92, top - 26): m.coil((0, y, h), (0, 0, 1), 19, 6, 1.4)
        beam(m, (0, y - sg * 14, top - 92), (0, y - sg * 92, top - 8), 7, 8, 'warm', dim(WHITE, .8)); lantern(m, (0, y - sg * 58, top - 74), 1.25, 30)
    beam(m, (0, -half - 52, top), (0, half + 52, top), 12, 14, 'carved', WHITE, 2); beam(m, (0, -half - 34, top + 36), (0, half + 34, top + 36), 8, 9, 'warm', dim(WHITE, .8), 2)
    for sg in (-1, 1): shingles(m, (sg * 46, -(half + 62) * sg, top + 46), (sg * 46, (half + 62) * sg, top + 46), (0, (half + 62) * sg, top + 84), (0, -(half + 62) * sg, top + 84), 'grey', (.66, .58, .50), 22, (13, 22), 1.6)
    beam(m, (0, -half - 66, top + 88), (0, half + 66, top + 88), 6, 5, 'grey', (.6, .53, .46), 1.5)
    if not east:
        mark(m, (0, 0, top - 66), axes((0, 1, 0), (1, 0, 0)), 42)
        for sg in (-1, 1): m.pole('iron', (0, sg * 22, top - 12), (0, sg * 22, top - 34), 1)
    m.put()

def garden(m):
    """Beans, roots and cabbages, fenced against whatever grazes at night."""
    post = lambda x, y, h=92: (m.stand(x, y), m.pole('grey', (0, 0, -16), (m.roll(-2, 2), m.roll(-2, 2), h), 4.6, 3.8, 8, dim(WHITE, .85), .6), m.put())
    X, Y = 128, 158; runs = [((X, -Y), (X, -42)), ((X, 42), (X, Y)), ((X, Y), (-X, Y)), ((-X, Y), (-X, -Y)), ((-X, -Y), (X, -Y))]
    for a, b in runs:
        n = max(1, round(math.dist(a, b) / 105)); pts = [mix((*a, 0), (*b, 0), k / n)[:2] for k in range(n + 1)]
        for p in pts: post(*p)
        for p, q in zip(pts, pts[1:]):
            for z in (34, 74): m.pole('grey', (*p, m.under(*p) + z), (*q, m.under(*q) + z), 3, 2.6, 6, dim(WHITE, .8), 1.2)
            k = max(2, round(math.dist(p, q) / 13))
            for i in range(k): r = mix((*p, 0), (*q, 0), (i + .5) / k); g = m.under(r[0], r[1]); m.pole('warm', (r[0], r[1], g - 4), (r[0] + m.roll(-1.5, 1.5), r[1] + m.roll(-1.5, 1.5), g + m.roll(74, 92)), 1.5, 1.2, 5, dim(WHITE, m.roll(.6, .9)))
    leaf = lambda c, d, up, w, col: m.grid('frame', [[(add(add(c, mul(d, up * t)), (-d[1] * w * s_ * math.sin(math.pi * (t * .8 + .15)), d[0] * w * s_ * math.sin(math.pi * (t * .8 + .15)), up * (.55 * t - .5 * t * t) + 2)), (0, 0, 1), (.1 + s_ * .05, .95 + .03 * t), dim(col, .7 + .4 * t), None) for s_ in (-1, 0, 1)] for t in (0, .35, .7, 1)])
    for r in range(4):
        x = -90 + 60 * r; pts = [(x, -128 + 32 * k, m.under(x, -128 + 32 * k)) for k in range(9)]; m.damp = .02
        m.grid('stone', [[((x + 20 * math.cos(a), p[1], p[2] - 3 + 15 * math.sin(a) + m.roll(-1, 1)), (math.cos(a), 0, math.sin(a)), (.02, .5), dim(EARTH, m.roll(.8, 1.1)), None) for a in (0, .8, 1.57, 2.34, 3.14)] for p in pts])
        for k in range(8 if r != 1 else 5):
            y = -112 + (32 if r != 1 else 56) * k; z = m.under(x, y) + 11
            if r == 1: # beans up their poles
                for a in range(3): d = turn(120 * a)[0]; m.pole('warm', (x + d[0] * 17, y + d[1] * 17, z - 6), (x - d[0] * 3, y - d[1] * 3, z + 128), 1.3, 1, 5, dim(WHITE, .8))
                for a in range(16): d = turn(a * 73)[0]; h = z + 12 + 6.6 * a; q = 16 * (1 - a / 19); leaf((x + d[0] * q, y + d[1] * q, h), d, 9, 5, (.20, .36, .09))
            else:
                for a in range(9 if r != 3 else 6): d = turn(a * 137)[0]; leaf((x, y + m.roll(-1, 1), z), d, (17 - a * .9) if r != 3 else 15, 7.5 if r != 3 else 3, ((.24, .42, .20), None, (.34, .46, .16), (.16, .34, .08))[r])
    basket(m, 150, 70, 17, 22, (.72, .36, .10)); m.stand(150, -66); m.pole('warm', (0, 0, 0), (-16, 0, 112), 1.8, 1.6, 7); m.block('iron', (2, 0, 6), (1, 9, 8), WHITE, .3); m.put()

def dyer(m):
    """Two racks of wet cloth and the vats it came from."""
    for x, zt in ((-36, 232), (34, 208)):
        for y in (-88, 0, 88): m.stand(x, y); m.pole('grey', (0, 0, -18), (0, 0, zt), 5, 4, 8, dim(WHITE, .9), 1); m.put()
        m.pole('grey', (x, -102, zt - 8), (x, 102, zt - 6), 3.4, 3, 8, dim(WHITE, .9), 1.5)
        for y in (-88, 0, 88): m.coil((x, y, zt - 7), (1, 0, 1), 5.6, 3)
    for x, z, y, w, h, c in ((-36, 224, -45, 74, 150, RUST), (-36, 224, 44, 70, 128, GOLD), (34, 200, -46, 66, 118, LAKE), (34, 200, 40, 52, 104, CREAM)): banner(m, (x + 4, y, z), 0, w, h, c, (), dim(c, .6))
    for x, y, c in ((74, -72, (.50, .10, .05)), (80, -2, (.06, .24, .28))): m.stand(x, y); m.tube('grey', [(0, 0, -8), (0, 0, 20), (0, 0, 52)], [26, 28.5, 30], 16, dim(WHITE, .75), False); m.lathe('warm', [(30, 52), (27.5, 53), (27, 44), (.05, 44)], 16, dim(WHITE, .5)); m.lathe('iron', [(27, 46), (.05, 46)], 16, c); [m.lathe('copper', [(r, z - 2), (r + 1.2, z - 2), (r + 1.2, z + 2), (r, z + 2)], 16, dim(WHITE, .8)) for r, z in ((28, 12), (29.8, 42))]; m.pole('warm', (6, 4, 24), (24, 15, 96), 2, 1.7, 7); m.put()
    basket(m, 76, 52, 18, 22, (.55, .12, .07)); basket(m, 66, 92, 16, 20, (.80, .50, .14)); m.put()

def fences(m):
    for ax, ay, bx, by_, stone in FENCES:
        ax, bx, ay, by_ = ax - m.x, bx - m.x, ay - m.y, by_ - m.y; long = math.hypot(bx - ax, by_ - ay); at = lambda t: (ax + (bx - ax) * t, ay + (by_ - ay) * t)
        if stone:
            n = max(1, round(long / 58))
            for k in range(n):
                p, q = at(k / n), at((k + 1) / n); mid = at((k + .5) / n); m.stand(*mid, math.degrees(math.atan2(by_ - ay, bx - ax))); w = long / n / 2; R0 = m.R
                for r in range(3): off = m.roll(.3, .7) * 2 * w - w if r % 2 else None; m.damp = .34 - .08 * r; z = -6 + 22 * r + (8 if r else 0); hh = 15 if r == 0 else 11; cuts = [-w, w] if off is None else [-w, off * .6, w]; [m.block('stone', ((c0 + c1) / 2 + m.roll(-2, 2), m.roll(-2, 2), z), ((c1 - c0) / 2 - .4, 15 - 1.8 * r + m.roll(-1, 1.5), hh), dim(SAND, m.roll(.62, 1.05)), 3, turn(m.roll(-3, 3))) for c0, c1 in zip(cuts, cuts[1:])]
                m.block('stone', (0, 0, 61), (w + 1, 17, 4.6), dim(SAND, m.roll(.75, 1.05)), 2.4, turn(m.roll(-3, 3), m.roll(-2, 2)))
        else:
            n = max(1, round(long / 150)); pts = [at(k / n) for k in range(n + 1)]
            for p in pts: m.stand(*p); m.pole('grey', (0, 0, -20), (m.roll(-3, 3), m.roll(-3, 3), 108), 6.4, 5.2, 9, dim(WHITE, .88), 1); m.put()
            for p, q in zip(pts, pts[1:]):
                for z in (38, 82): m.pole('grey', (*p, m.under(*p) + z + m.roll(-4, 4)), (*q, m.under(*q) + z + m.roll(-4, 4)), 4.4, 3.6, 7, dim(WHITE, m.roll(.75, .95)), 2)
                for e in (p, q): m.coil((*e, m.under(*e) + 82), (0, 0, 1), 7.4, 3)
    m.put()

def lamps(m):
    for k, (x, y) in enumerate(LAMPS):
        x -= m.x; y -= m.y; side = 1 if y + m.y < -2270 else -1; m.stand(x, y); m.block('stone', (0, 0, 0), (13, 13, 11), dim(SAND, .9), 3, turn(20 * k)); m.pole('grey', (0, 0, -10), (0, 0, 268), 5.6, 4.6, 9, dim(WHITE, .9), 1); m.pole('warm', (0, -6 * side, 252), (0, 46 * side, 256), 2.8, 2.4, 7); m.pole('warm', (0, 0, 214), (0, 28 * side, 252), 2, None, 6)
        m.coil((0, 0, 252), (0, 0, 1), 5.8, 4); m.lathe('copper', [(5.2, 264), (6, 269), (.05, 282)], 8); lantern(m, (0, 40 * side, 238), 1.25, 16)
    m.put()

MAKE = dict(Hall=hall, House=house, Bunks=bunks, Trader=trader, Tower=tower, Well=well, WestGate=lambda m: gate(m, 250, False), EastGate=lambda m: gate(m, 310, True), Garden=garden, Dyer=dyer)
MIDDLE = (0., -2250.)
def main():
    only = sys.argv[1:]; total = 0; stir = Craft(*MIDDLE); pieces = [(n, Craft(*BUILDINGS[n][:3], seed=11 + i), MAKE[n]) for i, n in enumerate(NAMES)] + [('Fences', Craft(*MIDDLE, seed=31), fences), ('Lamps', Craft(*MIDDLE, seed=37), lamps)]
    for name, m, make in pieces:
        if only and name not in only: continue
        make(m); total += m.save('SM_Sunreach' + name, ('frame', 'cloth', 'stone')); off = (m.x - stir.x, m.y - stir.y, m.base - stir.base)
        for part in ('sway', 'glow'): # gathered into one mesh that never casts a shadow
            if part in m.parts: P = stir.parts.setdefault(part, ([], [], [], [], [])); k = len(P[0]); p, n, uv, c, t = m.parts[part]; P[0].extend(add(v, off) for v in p); P[1].extend(n); P[2].extend(uv); P[3].extend(c); P[4].extend(tuple(i + k for i in v) for v in t)
    if not only: total += stir.save('SM_SunreachStir', ('sway', 'glow'))
    print('%d triangles in all' % total)
if __name__ == '__main__': main()
