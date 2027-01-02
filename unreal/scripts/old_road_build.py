"""The Old World's road under the Broken Overpass: 130 m of the High road with its asphalt, rail, barriers, signs and car shells.

Called by landmarks_build.py, which writes its table beside the overpass's and the gate's:

    blender -b --factory-startup --python-exit-code 1 --python scripts/landmarks_build.py -- road table

Everything here is made from numbers and stays in Git. Where scripts/fab_road_import.py has brought in the scans, CalyxLandmarks.cpp
draws those in the same places: SM_OldRoadCarA becomes SM_ScanRoadCarA, and so on. SM_ScanRoad... names in the table have no generated
twin and are only drawn when the scans are there, so nothing solid may be one of them. See design/old-road.md.

The frame is the overpass's. Most places are given along the road instead: y as in the frame, and t to the right of the road's middle.
"""
import math, struct
import numpy as np

HALF = 380.                    # half the old asphalt. Today's track is 260
ENDS = 6500.                   # the stretch runs this far both ways from the deck


class Line:
    """The middle of the High road in the overpass's frame, from the points the game reads."""
    def __init__(s, L, site):
        raw = L._raw; o = 12 + L._cols * L._rows * 4; n, = struct.unpack_from('<i', raw, o); o += 4; got = {}
        for _ in range(n):
            name, _late, m = struct.unpack_from('<32sii', raw, o); o += 40; got[name.rstrip(b'\0').decode()] = np.frombuffer(raw, '<f4', m * 2, o).reshape(m, 2).astype(float); o += m * 8
        local = lambda p: np.stack([(p - site.at) @ site.X, (p - site.at) @ site.Y], 1); p = local(got['High road']); p = p[np.abs(p[:, 1]) < 9500]; p = p[np.argsort(p[:, 1])]
        s.y, s.x = p[:, 1], p[:, 0]; s.path = local(got['Meadow path'])
    def mid(s, y): h = 120.; return (np.interp(y - h, s.y, s.x) + np.interp(y, s.y, s.x) + np.interp(y + h, s.y, s.x)) / 3
    def at(s, y, t):
        """A point t to the right of the middle (+X is right) and the way the road runs there, in degrees."""
        d = (s.mid(y + 50) - s.mid(y - 50)) / 100; k = np.hypot(d, 1); return s.mid(y) + t / k, y - t * d / k, np.degrees(np.arctan2(1, d))
    def off_path(s, x, y):
        """How far from the trodden Meadow path, which joins under the deck."""
        best = np.full(np.shape(x), 1e9); q = s.path[np.hypot(*s.path.T) < 4000]
        for a, b in zip(q[:-1], q[1:]): u = b - a; f = np.clip(((x - a[0]) * u[0] + (y - a[1]) * u[1]) / (u @ u), 0, 1); best = np.minimum(best, np.hypot(x - a[0] - f * u[0], y - a[1] - f * u[1]))
        return best


def plates(x, y, size, seed):
    """Cracked ground: for every point the plate it lies on, a number of that plate's own, and how far it is from the plate's edge."""
    i, j = np.floor(x / size).astype(int), np.floor(y / size).astype(int); d1 = np.full(x.shape, 1e9); d2 = d1.copy(); who = np.zeros(x.shape); ox, oy = np.zeros(x.shape), np.zeros(x.shape)
    def h(a, b, k): v = np.sin(a * 127.1 + b * 311.7 + k * 74.7 + seed) * 43758.5453; return v - np.floor(v)
    for a in range(-1, 2):
        for b in range(-1, 2):
            px, py = (i + a + .12 + .76 * h(i + a, j + b, 1)) * size, (j + b + .12 + .76 * h(i + a, j + b, 2)) * size; d = np.hypot(x - px, y - py); c = d < d1
            d2 = np.where(c, d1, np.minimum(d2, d)); d1 = np.where(c, d, d1); who = np.where(c, h(i + a, j + b, 3), who); ox, oy = np.where(c, x - px, ox), np.where(c, y - py, oy)
    return who, ox, oy, (d2 - d1) / 2


def crust(L, S, way):
    """The old surface where it still comes through the dirt: broken plates, 3 cm proud, that dive under the ground where they end."""
    smooth, nz = L.smooth, L.nz; ys = np.arange(-ENDS, ENDS + 1, 10.); ts = np.unique(np.concatenate([np.arange(-430, 431, 10.), [-9, -7, 7, 9, -337, -335, -323, -321, 321, 323, 335, 337]])); Y, T = np.meshgrid(ys, ts, indexing='ij')
    X, Yw, _ = way.at(Y, T); flat = np.stack([X.ravel(), Yw.ravel(), 0 * X.ravel()], -1); n = lambda f, seed: nz(flat, f, seed).reshape(X.shape); a = np.abs(T)
    cover = -.50 + .98 * smooth(150, 300, a) - 2.4 * smooth(HALF - 70, HALF + 30, a + 34 * n(90, 3) + 12 * n(25, 4)) + .62 * n(330, 1) + .38 * n(95, 2) + .14 * n(28, 5)
    cover += .30 * smooth(1000, 300, np.abs(Y)) - 1.8 * smooth(ENDS - 900, ENDS - 50, np.abs(Y) + 200 * n(260, 6)) - 1.3 * smooth(330, 150, way.off_path(X, Yw))   # drier under the deck, worn away where the Meadow path joins
    who, ox, oy, edge = plates(X + 16 * n(70, 7), Yw + 16 * n(70, 8), 210, 1); loose = smooth(.75, .1, cover); tip = np.sin(who * 71.) * ox + np.cos(who * 71.) * oy
    split = smooth(8, 3, edge) * smooth(.45, .8, loose + .35 * n(200, 13)); lift = 3.0 + 2.2 * loose * who + .022 * loose * tip   # whole where it is thick, in loose plates towards its edges
    z = np.where(cover > 0, lift - 7.5 * split, np.maximum(lift * (1 + cover * 4) + cover * 45, -16)); z = np.where((cover > 0) & (cover < .05), np.minimum(z, lift), z)
    ground = S.under(X, Yw); P = np.stack([X, Yw, ground + z], -1); du, dv = np.gradient(P, axis=0), np.gradient(P, axis=1); N = L.unit(np.cross(dv, du)); N *= np.sign(N[..., 2:]); G = np.stack([X, Yw, ground], -1); up = L.unit(np.cross(np.gradient(G, axis=1), np.gradient(G, axis=0))); up *= np.sign(up[..., 2:]); N = L.unit(N * .45 + up * .55)   # a flat road with low edges, not a row of pillows
    col = np.ones(X.shape + (4,)); col[..., 0] = np.clip(1 - .55 * split - .35 * smooth(1.5, -3, z), .3, 1); col[..., 1] = np.clip(.10 + .45 * smooth(270, 370, a) + .3 * split + .12 * n(120, 10), 0, 1)
    col[..., 2] = np.clip(.52 - .22 * smooth(.35, 0, cover) - .10 * smooth(240, 120, a) + .08 * n(150, 11), 0, 1)   # low is dusty
    dash = (np.mod(Y, 750) < 300) & (a < 8); col[..., 3] = np.where(dash | ((a > 322) & (a < 336)), np.clip(.60 + .5 * n(140, 12), 0, 1), 0)
    r, c = X.shape; i = np.arange(r * c).reshape(r, c); q = np.stack([i[:-1, :-1], i[1:, :-1], i[1:, 1:], i[:-1, 1:]], -1).reshape(-1, 4); q = q[z.ravel()[q].max(1) > -4.5]
    t = np.concatenate([q[:, [0, 1, 2]], q[:, [0, 2, 3]]]); p = P.reshape(-1, 3); f = np.cross(p[t[:, 1]] - p[t[:, 0]], p[t[:, 2]] - p[t[:, 0]]); t = np.where(f[:, 2:] < 0, t[:, ::-1], t)
    m = L.R.Mesh(); m.add('asphalt', p, N.reshape(-1, 3), np.stack([Y.ravel(), T.ravel()], -1) / 400, col.reshape(-1, 4), t); m.save('SM_OldRoadCrust'); print('crust: %.0f%% of the old road shows' % (100 * (cover > 0)[:, np.abs(ts) < HALF].mean()))


def rusty(L, k, name, left=.35, rays=12, floor=None):
    """Saves a piece made with the town's toolbox as plain rusted steel: no copper and no tint, only shade. left is how much paint or zinc holds on."""
    m = k.into(L.R.Mesh()); m.parts = [('rust', p, n, uv, np.broadcast_to((1., .35, .5, left), (len(p), 4)).copy(), t) for _, p, n, uv, c, t in m.parts]; L.R.occlusion(m, rays, 70, floor); m.save(name)


def shell(L, name, seed, van):
    """A plain car body for PCs without the scan: a pressed steel tub on its sills, a bonnet, posts and a roof. Nose along +X, sills at 0."""
    k = L.Kit(seed); W = lambda x: 86 - 14 * (abs(x) / 228) ** 4; tail = -228 if van else -140
    belt = lambda x: 62 + 20 * L.smooth(225, 70, x) + (0 if x > 0 else 4) - 10 * L.smooth(-205, -228, x); arch = lambda x: 34 * max(0, 1 - ((x - 140) / 40) ** 2) ** .5 + 34 * max(0, 1 - ((x + 138) / 40) ** 2) ** .5
    xs = np.linspace(-228, 228, 39); dent = lambda x, z: 3.5 * math.sin(x * .031 + seed) * math.sin(z * .07 + seed)
    for s in (-1, 1): k.grid('iron', [[((x, s * (W(x) + dent(x, z) - 9 * (1 - f) ** 3 - 7 * f ** 6), z), (0, s, 0), (x / 100, f), (.5, .3, .2), None) for x in xs for z in ((lambda lo, hi: lo + (hi - lo) * f)(arch(x), belt(x)),)] for f in np.linspace(0, 1, 8)])
    for lo, hi in ((72, 228), (-228, tail)):
        if hi > lo: k.grid('iron', [[((x, y * (W(x) - 7), belt(x) + 5 * (1 - y * y) - 5 * (abs(y) < .6) * (seed % 2)), (0, 0, 1), (x / 100, y), (.5, .3, .2), None) for y in np.linspace(-1, 1, 9)] for x in np.linspace(lo, hi, 9)])
    for x in (-228, 228): k.grid('iron', [[((x + (4 if x > 0 else -4) * (1 - y * y), y * (W(x) - 3), 12 + (belt(x) - 12) * f), (x, 0, 0), (y, f), (.45, .27, .18), None) for y in np.linspace(-1, 1, 7)] for f in np.linspace(0, 1, 4)])
    k.grid('iron', [[((x, y * 78, 14), (0, 0, 1), (x / 100, y), (.4, .24, .16), None) for y in (-1, 0, 1)] for x in np.linspace(-200, 200, 9)])
    back = -205 if van else -98; roof = lambda x, y: 128 + (8 if van else 0) - 7 * y * y - .0006 * (x + 30) ** 2
    k.grid('iron', [[((x, y * 62, roof(x, y) - 5 * math.exp(-((x + 40) ** 2 + (y * 62 - 15) ** 2) / 900)), (0, 0, 1), (x / 100, y), (.5, .3, .2), None) for y in np.linspace(-1, 1, 7)] for x in np.linspace(back, 22, 11)])
    for s in (-1, 1):
        for foot, top in ((84, 20), (-22, -24), (tail if not van else -214, back)) + (((-118, -116),) if van else ()): k.pole('iron', (foot, s * 77, belt(foot) - 3), (top, s * 61, roof(top, 1) + 1), 4.2, 3.4, 6)
        k.tube('iron', [(back, s * 62, roof(back, 1)), (-40, s * 63, roof(-40, 1)), (22, s * 62, roof(22, 1))], [3.2], 6)
    rusty(L, k, name, .12, 14)


def metal(L):
    turn = L.turn; shell(L, 'SM_OldRoadCarA', 30, False); shell(L, 'SM_OldRoadCarB', 31, True)
    for name, sides, wide, high, bend in (('SM_OldRoadSignA', 4, 58, 232, 0), ('SM_OldRoadSignB', 8, 42, 236, 26)):  # a plate on a post. It faces +Y, and nothing on it can be read any more
        k = L.Kit(34 + sides); lean = lambda z: bend * max(0, (z - 90) / 150) ** 2
        k.tube('iron', [(0, lean(z), z) for z in (-40, 0, 90, 150, 200, high + 30)], [3.1], 7); rim = [(math.cos(a) * wide, math.sin(a) * wide) for a in (2 * math.pi * (i + (.5 if sides == 8 else 0)) / sides for i in range(sides + 1))]
        skew = lambda u, v: (u, 4.2 + lean(high + v) + 5 * math.sin(u * .05) * (abs(v) / wide) ** 2 - .0016 * u * u * (sides == 4), high + v)
        for o in (-1, 1): k.grid('iron', [[((lambda q: (q[0], q[1] + o * .35, q[2]))(skew(u * r, v * r)), (0, o, 0), (u / 50, v / 50), (.5, .3, .2), None) for u, v in rim] for r in (.02, .35, .7, .93, 1)])
        rusty(L, k, name, .8 if sides == 4 else .65)
    def foot(p): p = p.copy(); t = (p[:, 2] + 43) / 86; p[:, 1] *= np.interp(t, (0, .16, .40, 1), (1, .97, .48, .32)); return p
    for name, half, torn, seed in (('SM_OldRoadBlockA', 108, (0, 0), 66), ('SM_OldRoadBlockB', 92, (26, 48), 67)):
        m = L.R.Mesh(); k = L.Kit(seed); L.cast(m, (half, 30, 43), (0, 0, 43), seed=seed, res=18, edge=3, chip=13, warp=foot, torn=torn, moss=.62, tone=.6, stain=.12)
        if torn[1]: L.bars(k, half - 34, (-7, 7), 52, 1, (20, 46)); k.into(m)
        L.R.occlusion(m, 16, 90, 0); m.save(name)


def road(L, build):
    S = L.ROAD; way = Line(L, L.OVER); g = np.random.default_rng(91)
    if build: crust(L, S, way); metal(L)
    S.put('SM_OldRoadCrust', 0, 0, 0); deg = math.degrees; under = lambda x, y: float(S.under(x, y))
    def along(x, y, yaw, half): c, s = math.cos(math.radians(yaw)) * half, math.sin(math.radians(yaw)) * half; a, b = under(x - c, y - s), under(x + c, y + s); return (a + b) / 2, deg(math.atan2(b - a, 2 * half))
    # ---- guard rail down the right-hand side as one walks north. + whole, b bent, a space is a gap. Each letter is four metres
    for i, c in enumerate('b+ ++b   +b ++    b+ + b  ++ b'):
        y = -5900 + 400 * i; x, y_, yaw = map(float, way.at(y, 408)); z, pitch = along(x, y_, yaw, 190)
        if c == ' ': continue
        S.put('SM_OverpassRail' + 'Bent' * (c == 'b'), x, y_, z - 5, yaw, pitch, float(g.uniform(-5, 9))); S.box((x, y_, z + 32), (200, 9, 38), yaw, pitch, step=False, camera=False)
    # ---- the shells, sunk to their sills: y, t, turn from the road, mesh, how deep
    def sit(mesh, y, t, turn, deep, long, high, cabin, extra=0.):
        x, y_, yaw = map(float, way.at(y, t)); yaw += turn; z, pitch = along(x, y_, yaw, 150); _, roll = along(x, y_, yaw + 90, 75); S.put(mesh, x, y_, z - deep, yaw, pitch, roll + extra)
        c, s = math.cos(math.radians(yaw)), math.sin(math.radians(yaw)); up = (high - deep) / 2; S.box((x, y_, z + up - 12), (long, 86, up + 12), yaw, pitch, roll, step=False); S.box((x + c * cabin[0], y_ + s * cabin[0], z - deep + 105 + math.tan(math.radians(pitch)) * cabin[0]), (cabin[1], 66, 30), yaw, pitch, roll, step=False)
        return lambda a, b, h=None: (x + c * a - s * b, y_ + s * a + c * b, h)
    cars = [sit('SM_OldRoadCarA', 3060, -640, 190, 17, 222, 84, (-38, 92)), sit('SM_OldRoadCarB', -1010, 700, -62, 15, 226, 88, (-85, 120), 3), sit('SM_OldRoadCarA', -3560, -560, 12, 20, 222, 84, (-38, 92), -4)]
    def drop(mesh, x, y, yaw=0., pitch=0., roll=0., up=0., scale=1.): S.put(mesh, x, y, under(x, y) + up, yaw, pitch, roll, scale)
    # ---- concrete barriers somebody set out once. None of them on the track
    for mesh, y, t, turn, half, pitch, roll in (('SM_OldRoadBlockA', 1420, -455, 14, 108, 0, 0), ('SM_OldRoadBlockB', 1690, -500, 41, 88, 2, -7), ('SM_OverpassBarrier', -2050, -470, -9, 150, 0, 5)):
        x, y_, yaw = map(float, way.at(y, t)); yaw += turn; z, p = along(x, y_, yaw, half); z -= 7; S.put(mesh, x, y_, z, yaw, p + pitch, roll); S.box((x, y_, z + 12), (half, 31, 14), yaw, p + pitch, roll); S.box((x, y_, z + 46), (half, 15, 38), yaw, p + pitch, roll)
    # ---- signs: y, t, which way it faces from the road, its lean
    for mesh, y, t, turn, pitch, roll in (('SM_OldRoadSignA', 2380, 500, -96, 4, -7), ('SM_OldRoadSignB', -2620, -500, 82, -6, 4)):
        x, y_, yaw = map(float, way.at(y, t)); S.put(mesh, x, y_, under(x, y_) - 4, yaw + turn, pitch, roll); S.box((x, y_, under(x, y_) + 90), (5, 5, 95), step=False, camera=False)
    # ---- what came off the cars and lies about them, where there are scans. Nobody can trip over it
    for car, mesh, a, b, yaw, pitch, roll, up, k in ((0, 'Door', 60, 150, 20, 0, 4, 2, 1), (0, 'Hood', 290, 40, 75, -8, 6, 2, .86), (0, 'Tyre', -150, 175, 0, 0, 8, -4, .52), (0, 'Clutch', 210, 130, 0, 9, 0, 1, 1), (1, 'Boot', -300, -60, 130, 4, -9, 1, 1), (1, 'Fender', 120, -165, 30, 0, 12, 0, .95), (1, 'Tyre', -150, -190, 40, 62, 0, 14, .52),
                                                     (1, 'Door', -60, 170, 200, 3, 0, 2, 1), (2, 'Panel', 10, -160, 60, 0, 0, 2, 1), (2, 'Door', -140, 165, 100, -5, 3, 1, 1), (2, 'Tyre', 285, 60, 10, 5, 0, -3, .52), (2, 'Tyre', 262, 118, 70, -4, 9, -6, .52)):
        x, y, _ = cars[car](a, b); yaw_ = float(way.at(y, 0)[2]) + yaw; _, p = along(x, y, yaw_, 50); _, r = along(x, y, yaw_ + 90, 50); drop('SM_ScanRoad' + mesh, x, y, yaw_, p + pitch, r + roll, up, k)
    for y, t, yaw, pitch in ((1130, -395, 30, 0), (-1620, 455, 200, 84)): x, y_, _ = map(float, way.at(y, t)); drop('SM_ScanRoadCone', x, y_, yaw, pitch, 0, -3 if pitch < 45 else 14)
    for i in range(74):  # broken asphalt along the edges: mostly small, a few as long as an arm
        y = float(g.uniform(-5900, 5900)); t = float(g.choice((-1, 1)) * g.uniform(300, 480)); x, y_, _ = map(float, way.at(y, t))
        if float(way.off_path(np.array(x), np.array(y_))) < 260: continue
        k = float(g.uniform(1.3, 2.4) if g.random() < .7 else g.uniform(2.8, 4.6)); drop('SM_ScanRoadChunk%d' % g.integers(0, 5), x, y_, float(g.uniform(0, 360)), float(g.uniform(-14, 14)), float(g.uniform(-14, 14)), -.6 * k, k)
    # ---- what grows there. A sapling through a bonnet and one through a boot, bushes against the doors, grass in the cracks
    x, y, _ = cars[0](138, 12); drop('SM_ReachOakA', x, y, 40, 0, 0, -8, .25); x, y, _ = cars[2](-175, -20); drop('SM_ReachPineB', x, y, 10, 2, 3, -8, .17)
    for car, a, b, k in ((0, -235, 60, .55), (0, 60, -118, .6), (1, 215, 70, .7), (1, -120, 128, .5), (2, 228, -60, .6), (2, -60, -125, .65)): x, y, _ = cars[car](a, b); drop('SM_ReachBush', x, y, float(g.uniform(0, 360)), up=-14, scale=k)
    for car in cars:
        for _ in range(26): a, b = float(g.uniform(-250, 260)), float(g.choice((-1, 1)) * g.uniform(84, 150)); x, y, _ = car(a, b); drop('SM_Reach' + ('GrassA', 'GrassSeed', 'GrassShort', 'Fern')[g.integers(0, 4)], x, y, float(g.uniform(0, 360)), up=-2, scale=float(g.uniform(.6, 1.05)))
    for _ in range(620):  # along the asphalt's ragged edges, thinner towards the track
        y = float(g.uniform(-6300, 6300)); side = float(g.choice((-1, 1))); t = side * float(g.triangular(200, 385, 440)); x, y_, _ = map(float, way.at(y, t))
        if float(way.off_path(np.array(x), np.array(y_))) < 230 or g.random() < .45 * (abs(t) < 300): continue
        drop('SM_Reach' + ('GrassShort' if g.random() < .5 else 'GrassA' if g.random() < .55 else 'Clover' if g.random() < .5 else 'GrassSeed'), x, y_, float(g.uniform(0, 360)), up=-1, scale=float(g.uniform(.45, .9)))
