"""Builds the Shock-Maul, the Elemental Sling and the Mender's Staff: one mesh each, three levels of detail, no Blender process, GPU or network.

"C:/Program Files/Blender Foundation/Blender 5.3/5.3/python/bin/python.exe" scripts/implements_build.py [sheets] [Maul] [Sling] [Mender]
Without arguments it makes everything. Same input, same bytes. design/implements.md explains the axes, joints and mounts.
"""
import sys; from pathlib import Path; sys.path.insert(0, str(Path(__file__).parent))
import hashlib
from implements_kit import *

def helix(at, axis, x, r, turns, n, start=0.):
    """Points winding about an axis. r may vary along it."""
    z = unit(axis); a = unit(np.cross(z, X) if abs(z[0]) < .9 else np.cross(z, Y)); b = np.cross(z, a); t = np.linspace(0, 1, n); g = start + t * turns * 2 * np.pi; r = r(t) if callable(r) else r; return np.asarray(at, float) + z * np.interp(t, np.linspace(0, 1, len(x)), x)[:, None] + (a * np.cos(g)[:, None] + b * np.sin(g)[:, None]) * np.reshape(r, (-1, 1))
def chips(P, base, deep, seed):
    """Bevel widths for a knocked-about ceramic edge: mostly neat, here and there a bite."""
    g = np.random.default_rng(seed); bite = np.clip(g.random(len(P)) - .84, 0, 1) / .16; return base * (.96 + .08 * g.random(len(P))) + deep * bite ** 1.5

# ---------------------------------------------------------------- the Shock-Maul
MAUL = 85.7  # the middle of its head along the shaft
def maul(s):
    q, C = s.q, np.array((MAUL, 0, 0)); fine = s.level == 0
    # Iron-bound bog oak, octagonal where no hand goes.
    x = np.array((-30, -28, -12, 14, 22, 51, 54, 74)); r = np.array((2.05, 2.15, 1.82, 1.82, 1.82, 1.82, 2.2, 2.3)); s.loft(np.stack([x, x * 0, x * 0], 1)[:, None] + s.disc(r, q(8, 8, 6)), 'bogwood', crease=30)
    s.lathe((-30, 0, 0), -X, [(-3.2, 2.2), (-3., 2.65), (-.6, 2.65), (0, 2.3), (.5, 2.3), (1., 3.1), (3.2, 3.25), (4.6, 2.3), (6., .9), (6.3, .5)], 'iron', q(12, 8, 6)); s.lathe((-30, 0, 0), -X, [(.05, 2.55), (.3, 2.75), (.55, 2.55)], 'brass', q(14, 8, 6), caps=(False, False))
    s.wrap(-11, 14, 1.82, 'leatherDark', 1.75, q(14, 9)); s.wrap(23, 51, 1.82, 'oxbloodHide', 1.9, q(14, 9))
    for a, b in ((-12.4, -10.6), (13.6, 15.4), (21.4, 23.2), (50.6, 52.6)): s.binding(a, b, 1.95, 'ochreCord', .2, sides=q(12, 8, 6))
    for y in (-1, 1):  # two langets carry the shock down into the wood
        s.prism(rounded([(53.5, -1.1), (76, -1.5), (76, 1.5), (53.5, 1.1)], (1, 0, 0, 1), q(4, 2, 1)), (0, 2.05 * y, 0), X, -Z * y, -.2, .5, .16, 'iron', fill=0.)
        for k in (56, 62.5, 69): s.rivet((k, 2.52 * y, 0), (0, y, 0), .55)
    s.prism(box2(3.7, 3.7, 1.35), (0, 0, 0), Y, Z, 68.6, 75.2, .4, 'iron', q(2, 1, 1), 1.08); s.lathe((68.6, 0, 0), X, [(-.5, 2.5), (-.3, 3.6), (.6, 4.05), (1.1, 3.7)], 'brass', q(16, 8, 6), caps=(True, False))
    # Three windows under the head count the charge.
    if s.level < 2:
        for i, k in enumerate((70.9, 72.3, 73.7)):
            for y in (-1, 1): s.prism(box2(.34, 1.25), (k, 3.86 * y + .02 * i * y, 0), X, -Z * y, -.1, .16, .1, 'ember', fill=.3 + .3 * i)
    # A frame of four bars round an open window, so the coil shows from either side.
    for dx, hx in ((-9.4, 2.3), (9.1, 2.0)): s.prism(box2(hx, 4.7, .8), C + X * dx, X, Y, -9., 10., .45, 'iron', q(2, 1, 1), fill=.05)
    s.prism(box2(12.1, 7.3, 2.2, .5, q(2, 1, 0)), C, X, Y, -9.3, -7.1, .5, 'iron', q(2, 1, 1), fill=.06, inner=(.86,) if fine else ()); s.prism(box2(11.2, 6.5, 2.0, .5, q(2, 1, 0)), C, X, Y, 8.3, 10.3, .45, 'iron', q(2, 1, 1), fill=.08, inner=(.84,) if fine else ())
    for dx in (-8.9, 8.9):
        for y in (-5.75, 5.75):
            s.tube(np.array([C + (dx, y, z) for z in (-7.3, -6.4, 7.6, 8.5)]), (.72, .55, .55, .72), 'steel', q(8, 6, 4), caps=(False, False), fill=.25)
            if s.level < 2: s.prism(ring2(.95, 6), C + (dx, y * .93, 0), X, Y, 10.1, 11.05, .18, 'brass'); s.prism(ring2(1.05, 6), C + (dx, y, 0), X, Y, -7.2, -6.5, .15, 'brass')
    s.prism([(-1.9, -3.1), (1.9, -3.1), (2.6, 0), (1.9, 3.1), (-1.9, 3.1), (-2.6, 0)], C + X * 11, Z, Y * -1, -.3, 1.3, .5, 'iron', 1, .8)  # a hard cap on the crown
    # The coil. Its core always smoulders and the windings take the heat with the charge.
    n, t = q(108, 44, 20), q(6.5, 6.5, 6.5); wire = helix(C, Z, (-6.1, 7.3), 5.05, t, n); deep = np.sin(np.linspace(0, np.pi, n)); s.tube(wire, .74, 'copper', q(9, 6, 4), fill=.38 + .3 * deep, wear=.3)
    s.lathe(C, Z, [(-7.3, 3.1), *((z, 3.35 if i % 2 else 2.9) for i, z in enumerate(np.linspace(-6, 7, q(13, 7, 2)))), (8.5, 3.1)], 'ember', q(14, 9, 6), caps=(False, False), wear=0.)
    for z, d in ((-7.2, 1), (8.4, -1)): s.lathe(C + Z * z, Z * d, [(-.3, 5.9), (.3, 5.9), (.7, 5.2), (.75, 3.6), (1.3, 3.5)], 'copperDeep', q(18, 10, 6), caps=(False, False), fill=.5)
    # The impact block slides on four pins into the frame. Four teeth, glazed once and chipped since, with the coil's light between them.
    ram = dict(joint=(RAM, 1.)); o = resample(box2(10.7, 7.9, 2.7), q(1.5, 4, 99)); s.prism(o, C, X, Y, -18.4, -11.2, chips(o, .5, q(.9, .5, 0), 3), 'porcelain', q(2, 1, 1), .97, **ram)
    for i, (dx, y) in enumerate(((-5.25, -3.85), (5.25, -3.85), (5.25, 3.85), (-5.25, 3.85))): o = resample(box2(4.55, 3.2, 1.25), q(1.1, 3, 99)); s.prism(o, C + (dx, y, 0), X, -Y, 17.9, 23.2, chips(o, .62, q(1., .5, 0), 10 + i), 'porcelain', q(2, 1, 1), .86, fill=lambda Q: .75 * smooth(21.2, 18.2, Q[:, 2]), **ram); s.lathe(C + (dx, y, -23.2), -Z, [(-.3, 1.3), (.12, 1.3), (.2, 1.1), (.05, .8), (.05, .3)], 'copper', q(14, 8, 5), caps=(False, True), **ram)
    s.prism(box2(9.6, 6.9, 2.2), C, X, Y, -18.75, -18.2, .1, 'ember', fill=.34, wear=0., **ram); s.prism(box2(11., 8.15, 2.75), C, X, Y, -11.5, -10.35, .25, 'iron', fill=.1, **ram); s.prism(box2(10.95, 8.15, 2.75), C, X, Y, -16.9, -15.7, .2, 'brass', **ram)
    for dx in (-7.2, 7.2):
        for y in (-4.6, 4.6): s.lathe(C + (dx, y, 0), Z, [(-12, .95), (-9, .95)], 'steel', q(10, 6, 4), caps=(False, False))
    if s.level < 2:
        for y in (-1, 1):
            for i, dx in enumerate(np.linspace(-6.4, 6.4, 5)): u = -1 if i % 2 else 1; s.prism([(-1.35, -1.2 * u), (1.35, -1.2 * u), (0, 1.2 * u)][::u], C + (dx, 7.84 * y, -13.6), X, -Z * y, -.12, .16, .08, 'glazeRed' if i % 2 == 0 else 'glazeTeal', **ram)
    # Cooling fins behind, tempered by use, and a blunt iron beak to balance the block.
    s.lathe(C, Z, [(10, 2.9), (19, 2.5)], 'copperDeep', q(12, 8, 5), caps=(False, False), fill=.6)
    for i in range(5): k = i / 4; z = 11.5 + 1.62 * i; s.prism(box2(9.7 - 2.9 * k, 5.9 - 1.5 * k, 1.9 - .5 * k), C, X, Y, z, z + .74, .2, 'steel', fill=.9 - .62 * k, inner=(.8,) if fine else ())
    s.prism(box2(5.2, 3.6, 1.2), C, X, Y, 19.4, 21, .35, 'iron', q(2, 1, 1)); s.prism(box2(4.1, 2.8, .9), C, X, Y, 20.9, 24.4, .5, 'iron', q(2, 1, 1), .34)
    # A feed pipe from the frame down into the grip.
    for y in (-1, 1): s.tube(bezier([(77.4, 2.5 * y, 8.6), (73, 2.9 * y, 7.4), (66, 2.4 * y, 4.), (59, 1.6 * y, 2.55), (52, 1.2 * y, 1.9)], q(20, 9, 4)), .46, 'copper', q(8, 5, 3), caps=(False, False), fill=np.linspace(.5, 0, q(20, 9, 4)))
    s.binding(57.4, 59.6, 2.35, 'tealCord', .22, sides=q(12, 8, 6)); return s

# ---------------------------------------------------------------- the Elemental Sling
SLING = 75.5  # the middle of its focus
def sling(s):
    q = s.q; sway = lambda x: np.stack([x, np.interp(x, (-80, -50, -14, 14, 34, 50, 60), (.5, -.55, 0, 0, .35, 0, 0)), x * 0], -1); line = lambda a, b, n: sway(np.linspace(a, b, n))
    k = q(26, 12, 6); P = bezier(sway(np.array((-74.5, -50, -14, 14, 34, 50, 55.))), k); t = np.linspace(0, 1, k); knots = (lambda u: .16 * np.exp(-((u - .21) / .018) ** 2) + .14 * np.exp(-((u - .30) / .015) ** 2)) if s.level == 0 else (lambda u: u * 0); s.tube(P, 1.3 + .42 * smooth(.55, 1, t) + knots(t), 'bogwood', q(12, 8, 5), caps=(True, False))
    s.lathe((-74.5, .3, 0), -X, [(-3.4, 1.35), (-3.1, 1.75), (-1.9, 1.75), (-1.6, 1.5), (.4, 1.45), (1.1, 1.75), (2.2, 1.6), (3.3, .9), (3.5, .5)], 'copper', q(12, 8, 5)); s.wrap(-14, 14, 1.3, 'petrol', 1.55, q(12, 8), .3); s.wrap(28, 42, 1.33, 'leather', 1.5, q(12, 8), .3, lambda x: sway(x))
    for a, b, m in ((-15.6, -13.6, 'ochreCord'), (13.6, 15.6, 'ochreCord'), (26.6, 28.4, 'tealCord'), (41.6, 43.4, 'tealCord')): s.binding(a, b, 1.42, m, .18, sway, q(10, 8, 5))
    # A verdigris socket with a stack of charge rings.
    s.lathe((0, 0, 0), X, [(46, 1.75), (46.4, 2.3), (47.6, 2.35), (48, 2.05), (51, 2.15), (54, 2.9), (57.5, 3.45), (59.2, 3.3), (59.6, 2.6), (61, 2.1), (61.4, 1.2)], 'verdigris', q(18, 10, 6), flat=.86); s.lathe((0, 0, 0), X, [(57.2, 3.45), (57.6, 3.85), (58.6, 3.85), (59., 3.4)], 'brass', q(18, 10, 6), flat=.86, caps=(False, False)); s.lathe((0, 0, 0), X, [(46.1, 2.2), (46.6, 2.6), (47.3, 2.6), (47.8, 2.2)], 'brass', q(18, 10, 6), flat=.86, caps=(False, False))
    for i, x in enumerate((50., 52., 54.)): r = np.interp(x, (48, 51, 54, 57.5), (2.05, 2.15, 2.9, 3.45)); s.lathe((0, 0, 0), X, [(x - .3, r - .05), (x - .18, r + .17), (x + .18, r + .24), (x + .3, r + .05)], 'volt', q(18, 10, 5), flat=.86, caps=(False, False), fill=.25 + .25 * i, wear=0.)
    # Two tusks make the fork, one a hand shorter than the other, both bound in copper and tipped with an electrode.
    forks = ((1, [(55.5, 2., 0), (60.5, 6.6, 0), (67, 10., 0), (75, 11.2, 0), (83, 10.2, 0), (90.5, 7.0, 0), (94.5, 3.9, 0)]), (-1, [(55.5, 2., 0), (60., 6.4, 0), (66, 9.6, 0), (73, 10.8, 0), (80, 10.1, 0), (86., 7.9, 0), (89.4, 5.6, 0)])); tips = []
    for y, path in forks:
        n = q(26, 12, 6); F = bezier(path, n) * (1, y, 1); u = np.linspace(0, 1, n); rad = np.interp(u, (0, .12, .45, .8, 1), (1.5, 2.05, 1.75, 1.15, .62)); s.tube(F, rad, 'bone', q(12, 7, 5), up=Z, flat=.74, caps=(True, False), crease=70)
        T = unit(np.gradient(F, axis=0)); at = lambda v: (np.array([np.interp(v, u, F[:, c]) for c in range(3)]), unit(np.array([np.interp(v, u, T[:, c]) for c in range(3)])), np.interp(v, u, rad))
        for v, w, m in ((.1, 1.5, 'verdigris'), (.3, .7, 'copper'), (.56, .6, 'copper'), (.78, .9, 'brass')) if s.level < 2 else ((.1, 1.5, 'verdigris'),): p, d, r = at(v); s.lathe(p, d, [(-w / 2, r), (-w / 2 + .12, r + .24), (w / 2 - .12, r + .24), (w / 2, r)], m, q(14, 8, 5), flat=.78, up=Z, caps=(False, False))
        p, d, r = at(1.); s.lathe(p, d, [(-1.9, r + .2), (-1.7, r + .38), (-.4, r + .3), (.2, r * .8), (1.5, .28), (2.1, .1)], 'copper', q(10, 7, 4), caps=(True, True), fill=.0); s.lathe(p + d * .2, d, [(-.32, r + .12), (0, r + .32), (.32, r + .02)], 'volt', q(10, 7, 4), caps=(False, False), fill=.9, wear=0.); tips.append(p - d * 1.3)
        if s.level == 0:  # a raised copper vein runs up the inside of each tusk
            V = np.array([at(v)[0] + np.array((-at(v)[1][1], at(v)[1][0], 0)) * y * (at(v)[2] * 1.) for v in np.linspace(.13, .93, 20)]); s.tube(V, .16, 'volt', 5, fill=np.linspace(.3, .88, 20), wear=0.)
    # The focus hangs in a cage of swept wire. Cage and stone turn against each other.
    c = np.array((SLING, 0, 0)); bulge = lambda t: .75 + 5.0 * np.sin(np.pi * np.clip(t, 0, 1) ** .92) ** .8; cage = dict(joint=(SPIN, 1.)); n = q(26, 12, 7)
    for i in range(q(6, 6, 4)): s.tube(helix((0, 0, 0), X, (62.2, 88.4), bulge, .62, n, i * 2 * np.pi / q(6, 6, 4)), q(.3, .34, .5) * (1 - .25 * np.abs(np.linspace(-1, 1, n))), 'copper' if i % 2 else 'brass', q(6, 4, 3), caps=(False, False), **cage)
    for x, r in ((62.4, 1.25), (88.2, 1.1)): s.lathe((x, 0, 0), X, [(-.9, r * .6), (-.6, r), (.6, r), (.9, r * .6)], 'brass', q(14, 8, 5), **cage)
    if s.level < 2:
        ringr = float(bulge(np.array(.5))) + .05; th = np.linspace(0, 2 * np.pi, q(36, 16), endpoint=False); s.tube(np.stack([th * 0 + 75.3, np.cos(th) * ringr, np.sin(th) * ringr], 1), .24, 'copper', q(6, 4), True, **cage)
    gem = [(-6.6, .05), (-3.6, 1.95), (-.9, 2.75), (1.6, 2.6), (4.2, 1.6), (7.2, .05)]; s.lathe(c, X, gem, 'volt', q(8, 7, 5), crease=8, caps=(False, False), wear=0., joint=(SPIN, -1.))
    for x, d in ((SLING - 6., -1), (SLING + 6.6, 1)): s.lathe((x, 0, 0), X * d, [(-.5, .75), (.2, .62), (1.5, .35), (6.6 if d < 0 else 5.6, .22)], 'copperDeep', q(8, 5, 3), joint=(SPIN, -1.), caps=(False, False))
    # And the sling itself: a hide cradle on plaited cords from tip to tip, in which the cage's upper bearing turns.
    hub = np.array((90.1, 0, 0)); s.lathe(hub, X, [(-1., 1.3), (-.8, 1.75), (.5, 1.7), (1.2, 1.1), (1.6, .9), (2.2, .35)], 'leatherDark', q(12, 8, 5)); s.lathe(hub, X, [(-.75, 1.7), (-.5, 1.95), (-.2, 1.95), (0, 1.7)], 'brass', q(12, 8, 5), caps=(False, False))
    for p, y in zip(tips, (1, -1)): s.braid(bezier([p, mix(p, hub, .5) + (-1.2, 0, 0), hub + (-.1, 1.5 * y, 0)], 8), Z, ('ochreCord', 'tealCord', 'ochreCord'), .25, 2.2); s.tube(helix(p, unit(p - hub), (-.7, .7), .95, 3, q(26, 10)) , .2, 'ochreCord', q(5, 3), strands=2) if s.level < 2 else None
    return s

# ---------------------------------------------------------------- the Mender's Staff
MEND, FANS, REACH = 62., 4, np.radians(112)  # the beacon's place, leaves to a side, how far the fan opens either way
def mender(s):
    q = s.q; C = np.array((MEND, 0, 0)); bow = lambda x: np.stack([x, x * 0, np.interp(x, (-80, -46, -14, 14, 36, 50, 60), (.6, -.7, 0, 0, .3, 0, 0))], -1); k = q(28, 12, 6)
    s.tube(bezier(bow(np.array((-75., -46, -14, 14, 36, 50, 54))), k), np.interp(np.linspace(0, 1, k), (0, .3, .5, 1), (1.02, 1.16, 1.12, 1.24)), 'ash', q(12, 8, 5), caps=(True, False))
    s.lathe((-75, 0, .5), -X, [(-5, 1.12), (-4.7, 1.45), (-4.1, 1.45), (-3.8, 1.2), (.4, 1.15), (.9, 1.4), (1.5, 1.3), (3., .35), (3.1, .1)], 'gold', q(12, 8, 5)); s.wrap(-13, 13, 1.14, 'leatherLight', 1.4, q(12, 8), .32)
    for a, b in ((-14.6, -12.7), (12.7, 14.6)): s.binding(a, b, 1.3, 'ochreCord', .17, sides=q(10, 8, 5))
    # Split reeds lie along the shaft where the other hand goes, bound at both ends.
    if s.level < 2:
        for j in range(q(9, 6)): a = j * 2 * np.pi / q(9, 6); m = bow(np.linspace(25, 42, 7)); s.tube(m + np.array((0, np.cos(a), np.sin(a))) * np.interp(np.linspace(0, 1, 7), (0, .15, .5, .85, 1), (1.06, 1.2, 1.25, 1.2, 1.06))[:, None], .33, 'reed' if j % 3 else 'petrol', q(6, 4), dome=s.level == 0)
    else: s.loft(bow(np.array((25, 42.)))[:, None] + s.disc((1.5, 1.5), 6), 'reed', crease=60)
    for a, b in ((24.6, 27.2), (32.6, 34.4), (39.8, 42.4)): s.binding(a, b, 1.46 if a != 32.6 else 1.56, 'tealCord' if a == 32.6 else 'ochreCord', .17, bow, q(10, 8, 5))
    # A gold tendril climbs from the reeds to the cup.
    n = q(40, 16); [s.tube(bow(np.linspace(43, 53, n)) + helix((0, 0, 0), X, (0, 0), lambda t: 1.3 + .5 * t, 1.25, n, g), .2, 'gold', q(6, 4), dome=s.level == 0) for g in (0, np.pi)] if s.level < 2 else None
    # The calyx: five sepals hold the ring.
    s.lathe((0, 0, 0), X, [(49.4, 1.3), (49.8, 1.85), (50.5, 1.85), (50.9, 1.5), (52.4, 1.7), (54.4, 2.3), (55.6, 2.15), (56.2, 1.3), (57.4, .9)], 'goldDeep', q(16, 9, 6))
    for j in range(5 if s.level < 2 else 3):
        a = j * 2 * np.pi / (5 if s.level < 2 else 3) + np.pi / 2; out = np.array((0, np.cos(a), np.sin(a))); side = np.cross(X, out); t = np.linspace(0, 1, q(7, 4, 3)); w = 1.35 * np.sin(np.pi * np.clip(t * .86 + .14, 0, 1)) ** .8; o = np.vstack([np.stack([t * 6.4, -w], 1), np.stack([t[::-1] * 6.4, w[::-1]], 1)[1:]]); s.prism(o, (50.4, 0, 0) + out * 1.95, X, side, 0, .28, .1, 'leaf' if j % 2 == 0 else 'leafPale', inner=(.5,), warp=lambda Q: (.034 * Q[:, 0] ** 2 + .05 * Q[:, 0]) - .16 * Q[:, 1] ** 2)
    th = np.linspace(0, 2 * np.pi, q(56, 26, 12), endpoint=False); hoop = lambda r, z=0.: C + np.stack([np.cos(th) * r, np.sin(th) * r, th * 0 + z], 1)
    s.tube(hoop(5.05), .5, 'gold', q(8, 5, 4), True); s.lathe(C, Z, [(-.95, 3.75), (-.8, 4.2), (.8, 4.2), (.95, 3.75), (.6, 3.35), (-.6, 3.35), (-.95, 3.75)], 'goldDeep', q(36, 18, 10), caps=(False, False))
    for j in range(q(8, 4, 2)): a = np.pi + j * 2 * np.pi / q(8, 4, 2); d = np.array((np.cos(a), np.sin(a), 0)); s.tube(C + d * np.array((3.9, 5.2))[:, None], .26, 'gold', q(6, 4, 3), caps=(False, False))
    s.tube([(56.2, 0, 0), (57.6, 0, 0)], (1.05, .75), 'gold', q(10, 6, 4))
    # The beacon is a cut lens, alike from ahead and behind. Claws hold it.
    lens = [(-2.1, .05), (-1.95, 1.25), (-1.35, 2.45), (-.45, 3.4), (.45, 3.4), (1.35, 2.45), (1.95, 1.25), (2.1, .05)]; s.lathe(C, Z, lens, 'bloom', q(8, 8, 6), crease=9, caps=(False, False), wear=0.)
    if s.level == 0:
        for j in range(6):
            a = j * np.pi / 3 + np.pi / 6; d = np.array((np.cos(a), np.sin(a), 0))
            for z in (-1, 1): s.tube([C + d * 3.9 + Z * z * .7, C + d * 3.5 + Z * z * 1.05, C + d * 2.75 + Z * z * 1.55], (.3, .26, .14), 'gold', 5)
    # Nine enamel leaves ride the ring and open round the beacon. Modelled open; folded they stack like a fan.
    for i in range(-FANS, FANS + 1):
        k = abs(i) / FANS; a = REACH * i / FANS; shut = np.radians(2.6) * i; fan = dict(joint=(FAN, -(a - shut))); d, e = np.array((np.cos(a), np.sin(a), 0)), np.array((-np.sin(a), np.cos(a), 0)); L = 13.6 - 3.2 * k ** 1.3; W = 2.75 - .35 * k; o = C + Z * (i * .40); m = q(13, 7, 4); t = np.linspace(0, 1, m); w = W * np.sin(np.pi * t ** .82 * .985 + .015) ** .78 * (1 - .12 * t); w[0], w[-1] = .42, .04
        pts = np.vstack([np.stack([6.1 + t * L, -w], 1), np.stack([6.1 + t[::-1] * L, w[::-1]], 1)[q(1, 1, 1):]]); dish = lambda Q: .11 * (Q[:, 1] / 1.) ** 2 * .35 + .0048 * (Q[:, 0] - 6.1) ** 2 - .035 * (Q[:, 0] - 6.1)
        s.prism(pts, o, d, e, -.12, .12, .05, 'leaf' if i % 2 == 0 else 'leafPale', inner=(.34, .7) if s.level == 0 else (.5,) if s.level == 1 else (), warp=dish, wear=0., fill=lambda Q: np.clip(1.05 - .11 * (Q[:, 0] - 6.1), 0, 1) * .62 + .5 * np.exp(-(Q[:, 1] / .55) ** 2) * np.clip(1.3 - .1 * (Q[:, 0] - 6.1), 0, 1), **fan)
        on = lambda Q, z: o + Q[:, :1] * d + Q[:, 1:] * e + Z * (dish(Q) + z)[:, None]; s.tube(on(pts, 0.), q(.235, .25, .2), 'gold', q(6, 4, 3), True, **fan) if s.level < 2 else None; mid = np.stack([np.linspace(4.9, 6.1 + L * .93, q(10, 5, 3)), np.zeros(q(10, 5, 3))], 1); grow = np.interp(np.linspace(0, 1, len(mid)), (0, .12, .3, 1), (.56, .54, .3, .12)); s.tube(on(mid, 0.), grow, 'gold', q(6, 4, 3), up=Z, flat=1., **fan)
        if s.level == 0:
            for f, r in ((.24, .62), (.42, .74), (.60, .7)):
                for y in (-1, 1): h = np.interp(f + .16, t, w) * r; v = np.array([(6.1 + L * f, 0), (6.1 + L * (f + .07), h * .5 * y), (6.1 + L * (f + .17), h * y)]); s.tube(on(v, 0.), (.17, .165, .13), 'gold', 4, **fan)
        if i < FANS:  # small gold petals fill the gaps at the ring
            g = a + REACH / FANS / 2; d, e = np.array((np.cos(g), np.sin(g), 0)), np.array((-np.sin(g), np.cos(g), 0)); t = np.linspace(0, 1, q(7, 4, 3)); w = np.interp(t, (0, .45, .7, 1), (.55, .95, .78, .04)); s.prism(np.vstack([np.stack([5.1 + t * 4.3, -w], 1), np.stack([5.1 + t[::-1] * 4.3, w[::-1]], 1)[1:]]), C + Z * ((i + .5) * .40), d, e, -.1, .1, .05, 'gold', inner=(.5,) if s.level == 0 else (), warp=lambda Q: -.16 * np.abs(Q[:, 1]) ** 1.5 + .012 * (Q[:, 0] - 5.1) ** 2, joint=(FAN, -(g - np.radians(2.6) * (i + .5))))
    return s

def hang(head, along, x, z):
    """A mount from where a point of the shaft should be. Unreal's mesh space in the bind pose: +X her left, +Y ahead."""
    x = unit(x); z = np.array(z, float); z = unit(z - x * (z @ x)); return dict(at=(np.array(head, float) - x * along).round(3).tolist(), x=x.round(4).tolist(), z=z.round(4).tolist())
# On her back, riding spine_05: with the quiver off and with it on. Sling and staff lie beside the quiver as the spear does, so one place serves both. The maul has to pass over it. The sling's hoop rides behind her right shoulder, below the jaw, so the camera sees her whole head however she turns.
STOW = dict(Maul=dict(clear=hang((-2, -25.5, 138), MAUL, (-.42, 0, .9), (.9, 0, .42)), quiver=hang((-8, -31, 134), MAUL, (-.39, .075, .92), (.92, 0, .39))), Sling=dict(clear=hang((-33, -23.5, 138), SLING, (-.695, .05, .719), (0, -1, 0))), Mender=dict(clear=hang((-13, -19.5, 152), MEND, (-.375, .053, .927), (0, -1, 0))))
for mounts in STOW.values(): mounts.setdefault('quiver', mounts['clear'])
WEAPONS = dict(Maul=maul, Sling=sling, Mender=mender)
# Everything code needs to know, in the right-handed model. Places are along X unless they are points. Left is where the other hand may go: least, usual, most.
FACTS = dict(
    Maul=dict(pivot=0., butt=-36.3, left=(14, 35, 46), radius=1.95, strike=(MAUL, 0, -23.2), glow=(MAUL, 0, 0), move='ram, cm', limit=1.1, stow=STOW['Maul']),
    Sling=dict(pivot=0., butt=-78., left=(29, 35, 41), radius=1.6, strike=(SLING, 0, 0), glow=(SLING, 0, 0), move='turns', limit=0., stow=STOW['Sling']),
    Mender=dict(pivot=MEND, butt=-78.1, left=(27, 34, 40), radius=1.45, strike=(MEND, 0, 0), glow=(MEND, 0, 0), move='0 folded, 1 open', limit=1., stow=STOW['Mender']))

def main(a):
    if not a or 'sheets' in a: sheets(); print('sheets')
    path = MESH / 'implements.json'; table = json.loads(path.read_text()) if path.is_file() else dict(units='cm, Unreal axes', tile=TILE, slots=SLOTS, stride=STRIDE, pieces={})
    for name in [n for n in WEAPONS if not a or n in a]:
        h = hashlib.sha256(); rows = []
        for level in range(3): A, T = WEAPONS[name](Maker(level)).corners(); h.update(save(name, level, A, T)); rows.append(dict(triangles=len(T), vertices=len(A), min=A[:, :3].min(0).round(2).tolist(), max=A[:, :3].max(0).round(2).tolist()))
        f = FACTS[name]; turn = lambda p: [round(float(v), 3) for v in np.array(p) * (1, -1, 1)]; table['pieces'][name] = dict(f, strike=turn(f['strike']), glow=turn(f['glow']), levels=rows, sha256=h.hexdigest()); print(f'{name:7}', [(r['triangles'], r['vertices']) for r in rows], rows[0]['min'], rows[0]['max'], h.hexdigest()[:12], flush=True)
    table['pieces'] = {n: table['pieces'][n] for n in WEAPONS if n in table['pieces']}; path.write_text(json.dumps(table, indent=1) + '\n', newline='\n')
if __name__ == '__main__': main(sys.argv[1:])
