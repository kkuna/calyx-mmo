# Checks the camp's layout on paper: reads the tables in SunreachCamp.cpp, next to this file or in the module.
# The workshop's pieces, the brush blocks and the route are copied in below: update them if those move. No engine needed.
import math, os, re, sys
HERE = os.path.dirname(os.path.abspath(__file__)); SRC = os.path.join(HERE, '..', 'Calyx', 'Source', 'Calyx')
cpp = os.path.join(HERE, 'SunreachCamp.cpp'); cpp = cpp if os.path.exists(cpp) else os.path.join(SRC, 'SunreachCamp.cpp')
text = open(cpp, encoding='utf-8').read(); text = text[text.index('// >>> layout'):text.index('// <<< layout')]
num = r'(-?[\d.]+)f?'; bad = []
def check(ok, what): print('ok  ' if ok else 'BAD ', what); ok or bad.append(what)
# ---- EmeraldReach.cpp Height, for ground more than 24 m from the creek
def smooth(a, b, x): t = min(max((x - a) / (b - a), 0), 1); return t * t * (3 - 2 * t)
def hash_(a, b=0): h = ((a & 0xffffffff) * 374761393 + (b & 0xffffffff) * 668265263 + 1274126177) & 0xffffffff; h = ((h ^ (h >> 13)) * 1274126177) & 0xffffffff; h ^= h >> 16; return (h & 0xffffff) / 16777216.
def noise(x, y):
    X, Y = math.floor(x), math.floor(y); u, v = x - X, y - Y; u, v = u * u * (3 - 2 * u), v * v * (3 - 2 * v); l = lambda a, b, t: a + (b - a) * t
    return l(l(hash_(X, Y), hash_(X + 1, Y), u), l(hash_(X, Y + 1), hash_(X + 1, Y + 1), u), v)
def height(x, y):
    r = math.hypot(x, y); v = y - 3000 * smooth(2500, 9000, x); a = abs(v); s = (2500 * smooth(2600, 8200, a) + 4200 * smooth(8000, 19000, a)) * (1 + .22 * math.sin(x * .00071 + (1.3 if v > 0 else 4.1)))
    return smooth(2150, 3300, r) * (s + 900 * smooth(2600, 9000, -x) + 120 * (noise(x * .0011, y * .0011) - .35) + 34 * (noise(x * .0047, y * .0047) - .5) + 420 * (noise(x * .00042 + 7, y * .00042 + 3) - .3) * smooth(4500, 9000, r) + 14)
check(all(abs(height(x, y) - z) < .1 for x, y, z in ((330, -3280, 144.9), (530, -3220, 120.2), (530, -2430, 3.8), (-20, -2360, 4.7))), 'ground agrees with the workshop\'s baked heights')
# ---- shapes on the ground plan: (name, kind, x, y, half x, half y, yaw, low, high, stops)
sites = [tuple(map(float, m)) for m in re.findall(r'\{ %s, %s, %s \},  ' % (num, num, num), text[:text.index('enum class EShape')])]; SITE = dict(zip(('Forge', 'Stash', 'Rest', 'Stair'), sites)); assert len(sites) == 4
def place(site, x, y): X, Y, a = SITE[site]; a = math.radians(a); return X + x * math.cos(a) - y * math.sin(a), Y + x * math.sin(a) + y * math.cos(a)
camp = []
for m in re.finditer(r'\{ (\w+), EShape::(\w+), EStops::(\w+), (\w+), ' + ', '.join([num] * 8) + r' \},\s*(?://\s*(.*))?', text):
    site, shape, stops, own = m.groups()[:4]; x, y, lo, hi, hx, hy, yaw, pitch = map(float, m.groups()[4:12]); px, py = place(site, x, y); g = height(px, py) if own == 'true' else height(*SITE[site][:2])
    camp.append((m.group(13) or 'awning post', shape, px, py, hx, hy, SITE[site][2] + yaw, g + lo, g + hi, stops))
check(len(camp) == text.count('EShape::') , '%d solids read' % len(camp))
def shop(u, v): return 200 + v * 100, -2850 - u * 100
W = [(n, 'Box', *shop(u, v), hv * 100, hu * 100, -t * 57.29578, lo, hi, 'Everything') for n, u, v, hu, hv, t, lo, hi in (('terrace', 0, 0, 2.5, 2.2, 0, -125, 165), ('loose stone A', 4.3, 1.3, .85, .7, .4, 100, 240), ('loose stone B', 3.7, 3.3, 1, .55, -.35, 75, 180), ('loose stone C', -4.2, 3.3, .75, .5, .9, -41, 54))]
W += [('stair', 'Box', 250, -2482, 115, 118, 0, -40, 165, 'Everything'), ('drum', 'Round', 420 - 440, -2360, 40, 40, 0, -40, 67, 'Everything')]
W += [('brush block', 'Box', -125, -2097, 50, 50, 0, 0, 60, 'Everything'), ('brush block', 'Box', -330, -1963, 50, 50, 0, 0, 60, 'Everything')]
def outline(s, n=24):
    _, kind, x, y, hx, hy, yaw = s[:7]; a = math.radians(yaw); c, d = math.cos(a), math.sin(a)
    if kind == 'Round': return [(x + hx * math.cos(k * 2 * math.pi / n), y + hx * math.sin(k * 2 * math.pi / n)) for k in range(n)]
    return [(x + p * c - q * d, y + p * d + q * c) for p, q in ((hx, hy), (-hx, hy), (-hx, -hy), (hx, -hy))]
def gap_point(p, s):
    _, kind, x, y, hx, hy, yaw = s[:7]; dx, dy = p[0] - x, p[1] - y
    if kind == 'Round': return math.hypot(dx, dy) - hx
    a = math.radians(yaw); u, v = abs(dx * math.cos(a) + dy * math.sin(a)) - hx, abs(-dx * math.sin(a) + dy * math.cos(a)) - hy
    return math.hypot(max(u, 0), max(v, 0)) if u > 0 or v > 0 else max(u, v)
def dense(s): o = outline(s); return [(a[0] + (b[0] - a[0]) * k / 20, a[1] + (b[1] - a[1]) * k / 20) for a, b in zip(o, o[1:] + o[:1]) for k in range(20)]
def gap(s, t): return min(min(gap_point(p, t) for p in dense(s)), min(gap_point(p, s) for p in dense(t)))
solid = [s for s in camp if s[9] != 'Camera']
for s in camp:
    near = min((gap(s, t), t[0]) for t in W); o = outline(s); check(near[0] > 0, '%-36s clear of %s by %.0f cm' % (s[0], near[1], near[0]))
    check(min(p[0] for p in o) > -345 and max(p[0] for p in o) < 745 and min(p[1] for p in o) > -3400 and max(p[1] for p in o) < -2170, '%-36s inside the strip the meadow leaves bare' % s[0])
# ---- routes, arrivals and stands. A Seeker's capsule is 38 cm; the loom needs its own 170 cm
def along(a, b): n = int(math.dist(a, b) / 5) + 1; return [(a[0] + (b[0] - a[0]) * k / n, a[1] + (b[1] - a[1]) * k / n) for k in range(n + 1)]
ROUTE = [(317, -1610), (330, -1830), (303, -2010), (200, -2260), (200, -2618), (176, -2840), (200, -2570), (206, -2225), (312, -1950), (330, -1645), (200, -2618), (200, -2260)]
d = min((gap_point(p, s), s[0]) for a, b in zip(ROUTE, ROUTE[1:]) for p in along(a, b) for s in solid); check(d[0] > 52 + 8, 'the checked route passes %s with %.0f cm to spare from its centre line' % (d[1], d[0]))
d = min((gap_point((160, -2905), s), s[0]) for s in camp); check(d[0] > 170, 'loom range is empty: nearest is %s at %.0f cm' % (d[1], d[0]))
pts = re.search(r'Arrivals\[\] = \{(.*?)\n\};', text, re.S).group(1); seats = [tuple(map(float, m)) for m in re.findall(r'\{ %s, %s \}' % (num, num), pts)]; check(len(seats) == 20, '%d arrivals' % len(seats))
d = min((gap_point(p, s), p, s[0]) for p in seats for s in solid + W); check(d[0] > 38 + 10, 'tightest arrival %s is %.0f cm from %s' % (d[1], d[0], d[2]))
check(min(math.dist(a, b) for i, a in enumerate(seats) for b in seats[:i]) > 80, 'arrivals do not touch each other'); print('     arrival heights %.1f to %.1f, seat 0 at Z %.1f, yaw %.1f' % (min(height(*p) for p in seats), max(height(*p) for p in seats), height(*seats[0]) + 95, math.degrees(math.atan2(-2740 - seats[0][1], 230 - seats[0][0]))))
stand = {n: place(n, *map(float, re.search(n + r'Stand\(%s, %s\)' % (num, num), text).groups())) for n in ('Stash', 'Forge')}
for n, p in stand.items(): d = min((gap_point(p, s), s[0]) for s in solid + W); check(d[0] > 38 + 5, '%s stand (%.0f, %.0f, %.0f) is %.0f cm from %s' % (n, *p, height(*p), d[0], d[1]))
# ---- a body can walk from the stair's foot to both stands and the fire: flood fill at 6 cm with a 52 cm body, as the navmesh uses
blocks = solid + W; free = lambda p: all(gap_point(p, s) > 52 for s in blocks); start = (250, -2250); seen = {(0, 0)}; todo = [(0, 0)]
while todo:
    i, j = todo.pop()
    for q in ((i + 1, j), (i - 1, j), (i, j + 1), (i, j - 1)):
        p = (start[0] + q[0] * 6, start[1] + q[1] * 6)
        if q not in seen and -500 < p[0] < 900 and -3100 < p[1] < -1900 and free(p): seen.add(q); todo.append(q)
for n, p in dict(stand, Fire=(620, -2250)).items(): d = min(math.hypot(start[0] + i * 6 - p[0], start[1] + j * 6 - p[1]) for i, j in seen); check(d < 30, 'navmesh body gets within %.0f cm of %s' % (d, n))
# ---- light. The workshop's shadowed bounce must still reach the loom, and no shadow may fall on the stand, the stair or the arrivals
A, B = (500, -2300, 540), (165, -2915, 285)
for s in camp:
    hit = [k for k in range(101) if gap_point((A[0] + (B[0] - A[0]) * k / 100, A[1] + (B[1] - A[1]) * k / 100), s) < 40 and s[7] < A[2] + (B[2] - A[2]) * k / 100 < s[8] + 40]; hit and check(False, s[0] + ' blocks the loom\'s light')
c, d_ = math.cos(math.radians(58)), math.sin(math.radians(58)); t = math.tan(math.radians(37))
for s in camp:
    for what, p in [('the loom', (160, -2905))] + [('arrival %d' % i, q) for i, q in enumerate(seats)]:
        if any(gap_point((p[0] - c * L, p[1] - d_ * L), s) < 0 and s[8] > height(*p) + L * t for L in range(0, 900, 10)): check(False, '%s shades %s' % (s[0], what))
print('%d problems' % len(bad)); sys.exit(bool(bad))
