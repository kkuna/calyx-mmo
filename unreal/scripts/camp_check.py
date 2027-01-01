# Checks Sunreach's layout on paper: reads the tables in SunreachCamp.cpp, next to this file or in the module, and the plan in SunreachTown.h.
# The workshop's pieces, the brush blocks and the route are copied in below: update them if those move. No engine needed.
import math, os, re, sys
HERE = os.path.dirname(os.path.abspath(__file__)); SRC = os.path.join(HERE, '..', 'Calyx', 'Source', 'Calyx')
cpp = os.path.join(HERE, 'SunreachCamp.cpp'); cpp = cpp if os.path.exists(cpp) else os.path.join(SRC, 'SunreachCamp.cpp')
text = open(cpp, encoding='utf-8').read(); text = text[text.index('// >>> layout'):text.index('// <<< layout')]
num = r'(-?[\d.]+)f?'; bad = []
def check(ok, what): print('ok  ' if ok else 'BAD ', what); ok or bad.append(what)
# ---- EmeraldReach.cpp Height, the plan of the town and the distance to a strip of ground all come from the script that models it
import camp_build as T
height = T.height
check(all(abs(height(x, y) - z) < .1 for x, y, z in ((330, -3280, 144.9), (530, -3220, 120.2), (530, -2430, 3.8), (-20, -2360, 4.7))), 'ground agrees with the workshop\'s baked heights')
# ---- shapes on the ground plan: (name, kind, x, y, half x, half y, yaw, low, high, stops)
sites = [tuple(map(float, m)) for m in re.findall(r'\{ %s, %s, %s \},  ' % (num, num, num), text[:text.index('enum class EShape')])]; SITE = dict(zip(('Forge', 'Stash', 'Rest', 'Stair'), sites)); assert len(sites) == 4
def place(site, x, y): X, Y, a = SITE[site]; a = math.radians(a); return X + x * math.cos(a) - y * math.sin(a), Y + x * math.sin(a) + y * math.cos(a)
camp = []
for m in re.finditer(r'\{ (\w+), EShape::(\w+), EStops::(\w+), (\w+), ' + ', '.join([num] * 8) + r' \},\s*(?://\s*(.*))?', text):
    site, shape, stops, own = m.groups()[:4]; x, y, lo, hi, hx, hy, yaw, pitch = map(float, m.groups()[4:12]); px, py = place(site, x, y); g = height(px, py) if own == 'true' else height(*SITE[site][:2])
    camp.append((m.group(13) or 'awning post', shape, px, py, hx, hy, SITE[site][2] + yaw, g + lo, g + hi, stops))
check(len(camp) == text.count(', EShape::') - text.count('{ SunreachTown::') + 1, '%d solids read' % len(camp))
town = []
def site(name, x, y): X, Y, a = T.BUILDINGS[name][:3]; a = math.radians(a); return X + x * math.cos(a) - y * math.sin(a), Y + x * math.sin(a) + y * math.cos(a)
for m in re.finditer(r'\{ SunreachTown::(\w+), EShape::(\w+), EStops::(\w+), ' + ', '.join([num] * 7) + r' \}', text):
    name, shape, stops = m.groups()[:3]; x, y, lo, hi, hx, hy, yaw = map(float, m.groups()[3:]); px, py = site(name, x, y); g = height(*T.BUILDINGS[name][:2]); town.append((name, shape, px, py, hx, hy, T.BUILDINGS[name][2] + yaw, g + lo, g + hi, stops))
check(len(town) == text.count('{ SunreachTown::') - 1, '%d solids read from the town' % len(town)); check({s[0] for s in town} == set(T.NAMES), 'every building is solid')
for ax, ay, bx, by_, stone in T.FENCES: town.append(('fence', 'Box', (ax + bx) / 2, (ay + by_) / 2, math.hypot(bx - ax, by_ - ay) / 2, 16 if stone else 6, math.degrees(math.atan2(by_ - ay, bx - ax)), -50, 100, 'Everything'))
for x, y in T.LAMPS: town.append(('lamp', 'Round', x, y, 7, 7, 0, 0, 270, 'NotCamera'))
def shop(u, v): return 200 + v * 100, -2850 - u * 100
W = [(n, 'Box', *shop(u, v), hv * 100, hu * 100, -t * 57.29578, lo, hi, 'Everything') for n, u, v, hu, hv, t, lo, hi in (('terrace', 0, 0, 2.5, 2.2, 0, -125, 165), ('loose stone A', 4.3, 1.3, .85, .7, .4, 100, 240), ('loose stone B', 3.7, 3.3, 1, .55, -.35, 75, 180), ('loose stone C', -4.2, 3.3, .75, .5, .9, -41, 54))]
W += [('stair', 'Box', 250, -2482, 115, 118, 0, -40, 165, 'Everything'), ('drum', 'Round', 420 - 440, -2360, 40, 40, 0, -40, 67, 'Everything')]
W += [('lodge board', 'Box', -408, -2616, 24, 78, 42, 0, 250, 'Everything'), ('old gate', 'Box', 154, -1835, 62, 44, 8, 0, 350, 'Everything'), ('old gate', 'Box', 504, -1786, 60, 44, 8, 0, 118, 'Everything'), ('boulder', 'Round', -560, -1890, 125, 125, 0, 0, 180, 'Everything'), ('old wall', 'Box', 870, -1640, 225, 32, 24, 0, 180, 'Everything'),
    ('oak over the stash', 'Round', -640, -3400, 46, 46, 0, 0, 300, 'Everything'), ('oak behind the yard', 'Round', 1650, -3480, 41, 41, 0, 0, 300, 'Everything')]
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
solid = [s for s in camp + town if s[9] != 'Camera']
for s in town: # nothing of the town may stand in what was there before, or in a station
    if s[9] == 'Camera' or s[0] == 'fence': continue
    near = min((gap(s, t), t[0]) for t in W + [c for c in camp if c[9] != 'Camera']); near[0] > 0 or check(False, '%s at (%.0f, %.0f) stands in %s by %.0f cm' % (s[0], s[2], s[3], near[1], -near[0]))
check(True, 'the town was compared with the terrace, the stations, the old gate and the oaks')
for s in camp:
    near = min((gap(s, t), t[0]) for t in W); o = outline(s); check(near[0] > 0, '%-36s clear of %s by %.0f cm' % (s[0], near[1], near[0]))
    check(min(p[0] for p in o) > -345 and max(p[0] for p in o) < 745 and min(p[1] for p in o) > -3400 and max(p[1] for p in o) < -2170, '%-36s inside the strip the meadow leaves bare' % s[0])
# ---- the cart. Its bed is 100 cm wide and a guard walks beside it; RoadCart.cpp keeps the corners of its route
cart = open(os.path.join(SRC, 'RoadCart.cpp'), encoding='utf-8').read(); cart = [tuple(map(float, m)) for m in re.findall(r'\{ (-?\d+), (-?\d+) \}', cart[cart.index('const FVector2D Road[] = {'):cart.index('};', cart.index('const FVector2D Road[] = {'))])]; check(len(cart) > 20, '%d corners of the cart road read' % len(cart))
def spline(P, n=12):
    for i in range(len(P)):
        a, b, c, d = P[i - 1], P[i], P[(i + 1) % len(P)], P[(i + 2) % len(P)]
        for k in range(n): t = k / n; yield tuple(.5 * (2 * b[q] + (c[q] - a[q]) * t + (2 * a[q] - 5 * b[q] + 4 * c[q] - d[q]) * t * t + (3 * b[q] - a[q] - 3 * c[q] + d[q]) * t ** 3) for q in (0, 1))
d = min((gap_point(p, s), s[0], p) for p in spline(cart) for s in town if s[9] != 'Camera'); check(d[0] > 150, 'the cart passes %s with %.0f cm from its middle, at (%.0f, %.0f)' % (d[1], d[0], *d[2]))
# ---- routes, arrivals and stands. A Seeker's capsule is 38 cm; the loom needs its own 170 cm
def along(a, b): n = int(math.dist(a, b) / 5) + 1; return [(a[0] + (b[0] - a[0]) * k / n, a[1] + (b[1] - a[1]) * k / n) for k in range(n + 1)]
ROUTE = [(317, -1610), (330, -1830), (303, -2010), (200, -2260), (200, -2618), (176, -2840), (200, -2570), (206, -2225), (312, -1950), (330, -1645), (200, -2618), (200, -2260)]
LOOP = [(450, -2030), (815, -2075), (1120, -2240), (866, -2365), (812, -2535), (685, -2538), (564, -2557), (555, -2640), (801, -2170), (422, -2200), (215, -2225), (-95, -2240), (-343, -2531)] # CalyxRouteCheck's walk round the stations
d = min((gap_point(p, s), s[0], p) for a, b in zip(LOOP, LOOP[1:]) for p in along(a, b) for s in town if s[9] != 'Camera'); check(d[0] > 52, 'the walk round the stations passes %s with %.0f cm, at (%.0f, %.0f)' % (d[1], d[0], *d[2]))
LANE = [(-2600, -2215), (-1960, -2255), (-1400, -2260), (-700, -2290), (-100, -2222), (250, -2240), (640, -2212), (950, -2230), (1660, -2345), (2100, -2200)]
d = min((gap_point(p, s), s[0], p) for a, b in zip(LANE, LANE[1:]) for p in along(a, b) for s in solid + W); check(d[0] > 85, 'the lane is open from gate to gate: %.0f cm to %s at (%.0f, %.0f)' % (d[0], d[1], *d[2]))
d = min((gap_point(p, s), s[0], p) for a, b in zip(ROUTE, ROUTE[1:]) for p in along(a, b) for s in solid); check(d[0] > 52 + 8, 'the checked route passes %s with %.0f cm to spare from its centre line' % (d[1], d[0]))
d = min((gap_point((160, -2905), s), s[0]) for s in camp); check(d[0] > 170, 'loom range is empty: nearest is %s at %.0f cm' % (d[1], d[0]))
pts = re.search(r'Arrivals\[\] = \{(.*?)\n\};', text, re.S).group(1); seats = [tuple(map(float, m)) for m in re.findall(r'\{ %s, %s \}' % (num, num), pts)]; check(len(seats) == 20, '%d arrivals' % len(seats))
d = min((gap_point(p, s), p, s[0]) for p in seats for s in solid + W); check(d[0] > 38 + 10, 'tightest arrival %s is %.0f cm from %s' % (d[1], d[0], d[2]))
check(min(math.dist(p, (160, -2905)) for p in seats) > 540, 'nobody arrives already at the loom'); check(max(height(*p) for p in seats) - min(height(*p) for p in seats) < 40, 'arrivals stand on level ground')
check(min(math.dist(a, b) for i, a in enumerate(seats) for b in seats[:i]) > 80, 'arrivals do not touch each other'); print('     arrival heights %.1f to %.1f, seat 0 at Z %.1f, yaw %.1f' % (min(height(*p) for p in seats), max(height(*p) for p in seats), height(*seats[0]) + 95, math.degrees(math.atan2(-2360 - seats[0][1], 3400 - seats[0][0]))))
stand = {n: place(n, *map(float, re.search(n + r'Stand\(%s, %s\)' % (num, num), text).groups())) for n in ('Stash', 'Forge')}
for n, p in stand.items(): d = min((gap_point(p, s), s[0]) for s in solid + W); check(d[0] > 38 + 5, '%s stand (%.0f, %.0f, %.0f) is %.0f cm from %s' % (n, *p, height(*p), d[0], d[1]))
# ---- a body can walk from the stair's foot to both stands and the fire: flood fill at 10 cm with a 52 cm body, as the navmesh uses
blocks = solid + W; start = (250, -2250); seen = {(0, 0)}; todo = [(0, 0)]
_near = {}
def free(p): # only what stands within reach of a 2 m square
    k = (p[0] // 200, p[1] // 200)
    if k not in _near: _near[k] = [s for s in blocks if gap_point((k[0] * 200 + 100, k[1] * 200 + 100), s) < 200]
    return all(gap_point(p, s) > 52 for s in _near[k])
while todo:
    i, j = todo.pop()
    for q in ((i + 1, j), (i - 1, j), (i, j + 1), (i, j - 1)):
        p = (start[0] + q[0] * 10, start[1] + q[1] * 10)
        if q not in seen and -2300 < p[0] < 1900 and -3400 < p[1] < -1500 and free(p): seen.add(q); todo.append(q)
for n, p in dict(stand, Fire=(620, -2250), Arrival=seats[0], **{'the ' + n: site(n, *p) for n, p in dict(Hall=(330, 0), House=(270, -72), Bunks=(260, 0), Trader=(180, -30), Well=(-130, 0), Garden=(190, 0), Tower=(200, -30)).items()}, **{'the hunting ground by the wicket': (-1200, -1700), 'the hunting ground by the old gate': (330, -1640), 'the road past the tower': (1130, -1750)}).items(): d = min(math.hypot(start[0] + i * 10 - p[0], start[1] + j * 10 - p[1]) for i, j in seen); check(d < 30, 'navmesh body gets within %.0f cm of %s' % (d, n))
# ---- light. The workshop's shadowed bounce must still reach the loom, and no shadow may fall on the stand, the stair or the arrivals
A, B = (500, -2300, 540), (165, -2915, 285)
for s in camp:
    hit = [k for k in range(101) if gap_point((A[0] + (B[0] - A[0]) * k / 100, A[1] + (B[1] - A[1]) * k / 100), s) < 40 and s[7] < A[2] + (B[2] - A[2]) * k / 100 < s[8] + 40]; hit and check(False, s[0] + ' blocks the loom\'s light')
c, d_ = math.cos(math.radians(58)), math.sin(math.radians(58)); t = math.tan(math.radians(37))
for s in camp + town:
    if any(gap_point((160 - c * L, -2905 - d_ * L), s) < 0 and s[8] > height(160, -2905) + L * t for L in range(0, 1400, 10)): check(False, '%s shades the loom' % s[0])
print('%d problems' % len(bad)); sys.exit(bool(bad))
