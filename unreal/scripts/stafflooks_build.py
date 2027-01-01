"""Builds the looks of the Pulse Staff and the Mender Staff: Common, Rare and Epic meshes and one palette sheet each. No Blender process, GPU or network.

"C:/Program Files/Blender Foundation/Blender 5.3/5.3/python/bin/python.exe" scripts/stafflooks_build.py PulseStaff [Common Rare Epic]
Same input, same bytes. Uncommon is the common mesh with the green bank of the palette. Axes, joints and mounts are those of implements_build.py
(design/implements.md), so a look can take the place of SM_Implement_Sling or SM_Implement_Mender. The reasons are in
art/pulse-staff-looks.md and art/mender-staff-looks.md.
"""
from stafflooks_kit import *

# ---------------------------------------------------------------- the Pulse Staff
SLING = 75.5
def sway(x): return np.stack([x, np.interp(x, (-80, -50, -14, 14, 34, 50, 60), (.5, -.55, 0, 0, .35, 0, 0)), x * 0], -1)
def pulse(s, look):
    q, flat = s.q, .86; common, rare, epic = (look == n for n in LOOKS)
    wood, metal, trim = ('bogwood', 'ironOld', 'ironOld') if common else ('bogwood', 'blackIron', 'copper')
    cloth, cord, hide = dict(Common=('linen', 'linenCord', 'hideOld'), Rare=('blueCloth', 'ochreCord', 'blueHide'), Epic=('violetCloth', 'violetCord', 'violetHide'))[look]
    k = q(26, 12, 6); P = bezier(sway(np.array((-74.5, -50, -14, 14, 34, 50, 55.))), k); t = np.linspace(0, 1, k); knots = (lambda u: .16 * np.exp(-((u - .21) / .018) ** 2) + .14 * np.exp(-((u - .30) / .015) ** 2)) if s.level == 0 else (lambda u: u * 0)
    s.tube(P, 1.3 + .42 * smooth(.55, 1, t) + knots(t), wood, q(12, 8, 5), caps=(True, False))
    # Grips under both fists, as on the present staff.
    wound(s, -14, 14, 1.3, hide, 2.3, .3); wound(s, 28, 42, 1.56, hide, 2.3, .3)
    if common:
        for a, b in ((-15.6, -13.6), (13.6, 15.6), (26.6, 28.4), (41.6, 43.4)): s.binding(a, b, 1.42 if b < 20 else 1.66, cord, .2, sway, q(9, 6, 5))
    else:
        for a, b in ((-15.8, -13.7), (13.7, 15.8), (26.4, 28.3), (41.6, 43.6)): ring(s, a, b, 1.5 if b < 20 else 1.68, trim)
    foot(s, look, cloth, cord, metal, trim)
    # The socket and its three charge rings, which fill with the charge at every quality.
    s.lathe((0, 0, 0), X, [(46, 1.75), (46.4, 2.3), (47.6, 2.35), (48, 2.05), (51, 2.15), (54, 2.9), (57.5, 3.45), (59.2, 3.3), (59.6, 2.6), (61, 2.1), (61.4, 1.2)][::q(1, 1, 2)], metal, q(18, 10, 6), flat=flat)
    s.lathe((0, 0, 0), X, [(57.2, 3.45), (57.6, 3.85), (58.6, 3.85), (59., 3.4)], trim, q(18, 10, 6), flat=flat, caps=(False, False))
    if not common: s.lathe((0, 0, 0), X, [(46.1, 2.2), (46.6, 2.6), (47.3, 2.6), (47.8, 2.2)], trim, q(18, 10, 6), flat=flat, caps=(False, False))
    if epic: s.lathe((0, 0, 0), X, [(47.75, 2.1), (47.95, 2.42), (48.75, 2.42), (48.95, 2.1)], 'arc', q(18, 10, 6), flat=flat, caps=(False, False), wear=0.)
    for i, x in enumerate((50., 52., 54.)): r = np.interp(x, (48, 51, 54, 57.5), (2.05, 2.15, 2.9, 3.45)); s.lathe((0, 0, 0), X, [(x - .3, r - .05), (x - .18, r + .17), (x + .18, r + .24), (x + .3, r + .05)], 'volt', q(18, 10, 5), flat=flat, caps=(False, False), fill=.25 + .25 * i, wear=0.)
    (lyre if epic else fork)(s, look, cloth, cord, metal, trim)
    # The stone is the charge. It is the same at every quality, and it turns against the cage.
    gem = [(-6.6, .05), (-3.6, 1.95), (-.9, 2.75), (1.6, 2.6), (4.2, 1.6), (7.2, .05)]; s.lathe((SLING, 0, 0), X, gem, 'volt', q(8, 7, 5), crease=8, caps=(False, False), wear=0., joint=(SPIN, -1.))
    for x, d in ((SLING - 6., -1), (SLING + 6.6, 1)): s.lathe((x, 0, 0), X * d, [(-.5, .75), (.2, .62), (1.5, .35), (6.6 if d < 0 else 5.6, .22)], 'ironOld' if common else 'copperDeep', q(8, 5, 3), joint=(SPIN, -1.), caps=(False, False))
    return s

def ring(s, a, b, r, mat, at=sway, proud=.42):
    """A plain metal band on the shaft."""
    p = at(np.array((a + b) / 2)); rows = [(a, r - .1), (a + .18, r + proud * .9), (p[0], r + proud), (b - .18, r + proud * .9), (b, r - .1)] if s.level == 0 else [(a, r - .1), (a + .3, r + proud), (b - .3, r + proud), (b, r - .1)] if s.level == 1 else [(a, r + proud), (b, r + proud)]
    s.lathe((0, *p[1:]), X, rows, mat, s.q(12, 7, 5), caps=(False, False))
def wound(s, a, b, r, mat, pitch=2., proud=.34, at=sway):
    """Hide or cloth wound on the shaft: overlapping turns near by, a plain sleeve further off."""
    if s.level == 0: return s.wrap(a, b, r, mat, pitch, 10, proud, at)
    x = np.linspace(a, b, s.q(0, 4, 2)); s.loft(at(x)[:, None] + s.disc(np.full(len(x), r + proud * .8), s.q(0, 8, 5)), mat, crease=60, caps=(False, False))

def foot(s, look, cloth, cord, metal, trim):
    """What shows below the fist in hand, and below her hip with the staff on her back."""
    q = s.q; base = (-74.5, .3, 0)
    if look == 'Epic':
        # Three ivory claws round an iron point: an outline of its own at this end too.
        s.lathe(base, -X, [(-5.6, 1.4), (-5.2, 2.0), (-3.6, 2.15), (-3.1, 1.75), (-1.2, 1.7), (.6, 1.3), (2.4, .8), (3.5, .25)], metal, q(12, 8, 5)); s.lathe(base, -X, [(-5.5, 1.95), (-5.2, 2.4), (-4.4, 2.45), (-4.0, 2.05)], trim, q(14, 8, 5), caps=(False, False))
        for j in range(3):
            a = j * 2 * np.pi / 3 + np.pi / 2; o = np.array((0, np.cos(a), np.sin(a))); C = bezier([np.add(base, X * x + o * r) for x, r in ((4.6, 1.6), (2.6, 3.1), (-.4, 3.5), (-2.6, 2.5))], q(8, 5, 2)); s.tube(C, np.interp(np.linspace(0, 1, len(C)), (0, .3, 1), (.62, .74, .12)), 'ivory', q(7, 5, 3), caps=(False, True))
        s.lathe((0, .15, 0), X, [(-67.9, 1.55), (-67.7, 1.95), (-66.5, 1.95), (-66.3, 1.55)], 'arc', q(14, 8, 5), caps=(False, False), wear=0.)
    else: s.lathe(base, -X, [(-3.4, 1.35), (-3.1, 1.75), (-1.9, 1.75), (-1.6, 1.5), (.4, 1.45), (1.1, 1.75), (2.2, 1.6), (3.3, .9), (3.5, .5)], metal if look == 'Common' else trim, q(12, 8, 5))
    wound(s, -65, -50, 1.36, cloth, 1.9)
    if look == 'Common':
        for a, b in ((-66.4, -64.6), (-50.4, -48.6)): s.binding(a, b, 1.48, cord, .2, sway, q(9, 6, 5))
    else:
        ring(s, -66.2, -64.4, 1.5, trim); ring(s, -50.6, -48.4, 1.5, trim)
        for j in range(3 if s.level < 2 else 2): a = j * 2 * np.pi / (3 if s.level < 2 else 2) + .4; o = np.array((0, np.cos(a), np.sin(a))); tassel(s, sway(np.array(-50.6)) + o * 2.1, o, 8.5, cloth, trim, strands=4, spread=.10)

def fork(s, look, cloth, cord, metal, trim):
    """The present head: two tusks of unequal length, and a cage of swept wire between them."""
    q = s.q; rare = look == 'Rare'; horn = 'ivory' if rare else 'hornOld'; tips = []
    forks = ((1, [(55.5, 2., 0), (60.5, 6.6, 0), (67, 10., 0), (75, 11.2, 0), (83, 10.2, 0), (90.5, 7.0, 0), (94.5, 3.9, 0)]), (-1, [(55.5, 2., 0), (60., 6.4, 0), (66, 9.6, 0), (73, 10.8, 0), (80, 10.1, 0), (86., 7.9, 0), (89.4, 5.6, 0)]))
    for y, path in forks:
        n = q(22, 12, 6); F = bezier(path, n) * (1, y, 1); u = np.linspace(0, 1, n); rad = np.interp(u, (0, .12, .45, .8, 1), (1.5, 2.05, 1.75, 1.15, .62)); s.tube(F, rad, horn, q(12, 7, 5), up=Z, flat=.74, caps=(True, False), crease=70); limb = along(F, rad)
        band(s, limb, .1, 1.5, metal)
        # Cloth on both tusks, where the camera sees it over her shoulder, in hand and on the back.
        for a, b in ((.17, .41), (.62, .80)):
            sleeve(s, limb, a, b, cloth, turns=5 if a < .5 else 4)
            if rare and s.level < 2: band(s, limb, a, .9, trim, .48); band(s, limb, b, .9, trim, .48)
            elif s.level == 0: band(s, limb, a, .7, cord, .36); band(s, limb, b, .7, cord, .36)
        p, d, r = limb(1.); s.lathe(p, d, [(-1.9, r + .2), (-1.7, r + .38), (-.4, r + .3), (.2, r * .8), (1.5, .28), (2.1, .1)], trim, q(10, 7, 4)); s.lathe(p + d * .2, d, [(-.32, r + .12), (0, r + .32), (.32, r + .02)], 'volt', q(10, 7, 4), caps=(False, False), fill=.9, wear=0.); tips.append(p - d * 1.3)
        if s.level == 0:  # the vein that shows the charge runs over the cloth, not under it
            over = lambda v: .36 * max(smooth(.13, .17, v) - smooth(.41, .45, v), smooth(.58, .62, v) - smooth(.80, .84, v)); V = np.array([limb(v)[0] + np.array((-limb(v)[1][1], limb(v)[1][0], 0)) * y * (limb(v)[2] + over(v)) for v in np.linspace(.13, .93, 20)]); s.tube(V, .16, 'volt', 4, fill=np.linspace(.3, .88, 20), wear=0.)
        if rare: p, _, r = limb(.47); tassel(s, p + np.array((0, y * (r + .2), 0)), (0, y, 0), 10.5, cloth, trim, strands=5, spread=.02)
    bulge = lambda t: .75 + 5.0 * np.sin(np.pi * np.clip(t, 0, 1) ** .92) ** .8; cage = dict(joint=(SPIN, 1.)); n = q(22, 12, 7); w = ('copper', 'brass') if rare else ('ironOld', 'ironOld')
    for i in range(q(6, 6, 4)): s.tube(helix((0, 0, 0), X, (62.2, 88.4), bulge, .62, n, i * 2 * np.pi / q(6, 6, 4)), q(.3, .34, .5) * (1 - .25 * np.abs(np.linspace(-1, 1, n))), w[i % 2], q(5, 4, 3), caps=(False, False), **cage)
    for x, r in ((62.4, 1.25), (88.2, 1.1)): s.lathe((x, 0, 0), X, [(-.9, r * .6), (-.6, r), (.6, r), (.9, r * .6)], trim, q(14, 8, 5), **cage)
    if s.level < 2: r = float(bulge(np.array(.5))) + .05; th = np.linspace(0, 2 * np.pi, q(32, 16), endpoint=False); s.tube(np.stack([th * 0 + 75.3, np.cos(th) * r, np.sin(th) * r], 1), .24, w[0], q(6, 4), True, **cage)
    hub = np.array((90.1, 0, 0)); s.lathe(hub, X, [(-1., 1.3), (-.8, 1.75), (.5, 1.7), (1.2, 1.1), (1.6, .9), (2.2, .35)], 'leatherDark', q(12, 8, 5))
    if rare: s.lathe(hub, X, [(-.75, 1.7), (-.5, 1.95), (-.2, 1.95), (0, 1.7)], trim, q(12, 8, 5), caps=(False, False))
    for p, y in zip(tips, (1, -1)): s.braid(bezier([p, mix(p, hub, .5) + (-1.2, 0, 0), hub + (-.1, 1.5 * y, 0)], 8), Z, (cord, 'hemp' if look == 'Common' else 'blueCord', cord), .25, 2.2); s.tube(helix(p, unit(p - hub), (-.7, .7), .95, 2.5, 20), .24, cord, 4, strands=2) if s.level == 0 else None

def lyre(s, look, cloth, cord, metal, trim):
    """Epic: horns that close on the drum and flare again, a tine on each, two short prongs across them, and a drum of plain hoops."""
    q = s.q
    for y in (1, -1):
        n = q(22, 12, 7); F = bezier([(55.5, 2., 0), (59.5, 6.4, 0), (65, 9.3, 0), (71.5, 9.9, 0), (78.5, 8.5, 0), (84, 7.1, 0), (89, 8.2, 0), (94, 11.6, 0)], n) * (1, y, 1); u = np.linspace(0, 1, n); rad = np.interp(u, (0, .1, .4, .72, .9, 1), (1.5, 2.0, 1.75, 1.2, .9, .55)); s.tube(F, rad, 'ivory', q(12, 7, 5), up=Z, flat=.74, caps=(True, False), crease=70); limb = along(F, rad)
        band(s, limb, .09, 1.5, metal); sleeve(s, limb, .14, .38, cloth, turns=5); band(s, limb, .135, .8, trim, .46); band(s, limb, .385, .8, trim, .46)
        band(s, limb, .72, 2.0, metal, .36); p, d, r = limb(1.); s.lathe(p, d, [(-2.6, r + .42), (-2.3, r + .5), (-.2, r + .25), (1.1, .3), (1.9, .08)], metal, q(10, 7, 4)); s.lathe(p - d * 2.9, d, [(-.32, r + .42), (0, r + .6), (.32, r + .42)], 'volt', q(10, 7, 4), caps=(False, False), fill=.9, wear=0.)
        if s.level == 0: V = np.array([limb(v)[0] + np.array((-limb(v)[1][1], limb(v)[1][0], 0)) * y * limb(v)[2] for v in np.linspace(.41, .88, 14)]); s.tube(V, .16, 'volt', 4, fill=np.linspace(.3, .88, 14), wear=0.)
        # A tine leaves each horn above its wrap.
        m = q(10, 6, 4); H = bezier([(70.5, 10., 0), (74.5, 11.6, 0), (79.5, 12.6, 0), (84.5, 12.3, 0)], m) * (1, y, 1); s.tube(H, np.interp(np.linspace(0, 1, m), (0, .15, 1), (1.3, 1.05, .12)), 'ivory', q(9, 6, 4), up=Z, flat=.78, caps=(False, True)); band(s, along(H, .95), .3, .8, trim, .3)
        # Short prongs in front and behind, so the head has an outline from the side as well.
        H = bezier([(56, 1.6), (60, 4.7), (65, 5.9), (70.5, 5.6)], m); H = np.stack([H[:, 0], H[:, 0] * 0, H[:, 1] * y], 1); s.tube(H, np.interp(np.linspace(0, 1, m), (0, .3, 1), (1.1, .95, .12)), metal, q(8, 5, 4), up=Y, flat=1.2, caps=(False, True))
    # The drum: three standing hoops, a belt and a tilted ring. It turns as one.
    cage = dict(joint=(SPIN, 1.)); th = np.linspace(0, 2 * np.pi, q(36, 18, 10), endpoint=False); O = np.array((SLING, 0, 0))
    for i in range(q(3, 3, 2)):
        a = i * np.pi / q(3, 3, 2) + .3; o, e = np.array((0, np.cos(a), np.sin(a))), np.array((0, -np.sin(a), np.cos(a))); H = O + X * (np.cos(th) * 9.2)[:, None] + o * (np.sin(th) * 5.3)[:, None]; s.tube(H, q(.36, .38, .5), trim if i else 'brass', q(6, 4, 3), True, up=e, flat=1.5, **cage)
    if s.level < 2:
        s.tube(O + np.stack([th * 0, np.cos(th) * 5.55, np.sin(th) * 5.55], 1), .42, metal, q(6, 4), True, up=X, flat=1.5, **cage); g = np.radians(24); s.tube(O + np.stack([np.sin(g) * np.cos(th) * 5.1, np.cos(g) * np.cos(th) * 5.1, np.sin(th) * 5.1], 1), .24, 'brass', q(5, 4), True, **cage)
    for x, r, a, b in ((65.2, 1.25, -4., 1.), (85.4, 1.05, -1., 1.6)): s.lathe((x, 0, 0), X, [(a, r * .6), (-.6, r * .7), (-.5, r), (.5, r), (b, r * .6)], trim, q(10, 7, 4), **cage)
    # A yoke across the horns carries the upper bearing and a point that keeps the staff's full length.
    s.tube(bezier([(83.6, 7.1, 0), (86.6, 4.6, 0), (88, 0, 0), (86.6, -4.6, 0), (83.6, -7.1, 0)], q(16, 9, 4)), .62, metal, q(8, 5, 3), up=Z, flat=1.15)
    s.lathe((88, 0, 0), X, [(-1.3, .9), (-1., 1.6), (.7, 1.6), (1.1, 1.1), (2.0, .95), (3.6, 1.25), (5.2, .8), (8.2, .06)][::q(1, 1, -2)][::q(1, 1, -1)], metal, q(10, 7, 4)); s.lathe((88, 0, 0), X, [(1.05, 1.05), (1.2, 1.4), (1.9, 1.4), (2.05, 1.0)], 'arc', q(12, 8, 4), caps=(False, False), wear=0.)

# ---------------------------------------------------------------- the Mender Staff
MEND = 62.
def bow(x): return np.stack([x, x * 0, np.interp(x, (-80, -46, -14, 14, 36, 50, 60), (.6, -.7, 0, 0, .3, 0, 0))], -1)
def mender(s, look):
    q = s.q; C = np.array((MEND, 0, 0)); common, rare, epic = (look == n for n in LOOKS); metal = dict(Common='bronzeOld', Rare='copper', Epic='gold')[look]; dark = dict(Common='bronzeOld', Rare='copperDeep', Epic='goldDeep')[look]
    cloth, cord, hide = dict(Common=('linen', 'linenCord', 'hideOld'), Rare=('blueCloth', 'ochreCord', 'blueHide'), Epic=('violetCloth', 'violetCord', 'violetHide'))[look]; leaf, pale = dict(Common=('leafOld', 'leafOldPale'), Rare=('leafBlue', 'leafBluePale'), Epic=('leafViolet', 'leafVioletPale'))[look]
    k = q(28, 12, 6); s.tube(bezier(bow(np.array((-75., -46, -14, 14, 36, 50, 54))), k), np.interp(np.linspace(0, 1, k), (0, .3, .5, 1), (1.02, 1.16, 1.12, 1.24)), 'ash', q(12, 8, 5), caps=(True, False))
    wound(s, -13, 13, 1.14, hide, 2.2, .32, bow)
    for a, b in ((-14.8, -12.7), (12.7, 14.8)):
        if common: s.binding(a, b, 1.3, cord, .2, bow, q(9, 6, 5))
        else: ring(s, a, b, 1.35, metal, bow, .36)
    # Split reeds along the shaft where the other hand goes, bound at both ends.
    if s.level < 2:
        for j in range(q(9, 6)): a = j * 2 * np.pi / q(9, 6); m = bow(np.linspace(25, 42, 6)); s.tube(m + np.array((0, np.cos(a), np.sin(a))) * np.interp(np.linspace(0, 1, 6), (0, .15, .5, .85, 1), (1.06, 1.2, 1.25, 1.2, 1.06))[:, None], .33, 'reed' if j % 3 else cloth, q(5, 4))
    else: s.loft(bow(np.array((25, 42.)))[:, None] + s.disc((1.5, 1.5), 6), 'reed', crease=60)
    for a, b in ((24.6, 27.2), (32.2, 34.8), (39.8, 42.4)):
        if common or a == 32.2: s.binding(a, b, 1.46 if a != 32.2 else 1.56, cord, .2, bow, q(9, 7, 5))
        else: ring(s, a, b, 1.5, metal, bow, .36)
    if s.level < 2: n = q(34, 14); [s.tube(bow(np.linspace(43, 53, n)) + helix((0, 0, 0), X, (0, 0), lambda t: 1.3 + .5 * t, 1.25, n, g), .2, metal, q(5, 3)) for g in (0, np.pi)]
    crook(s, look, cloth, cord, metal, dark, leaf)
    # The cup, its sepals, the ring and the beacon. The beacon is the same pale green at every quality: it is what says healer.
    s.lathe((0, 0, 0), X, [(49.4, 1.3), (49.8, 1.85), (50.5, 1.85), (50.9, 1.5), (52.4, 1.7), (54.4, 2.3), (55.6, 2.15), (56.2, 1.3), (57.4, .9)], dark, q(16, 9, 5)); N = 5 if s.level < 2 else 3
    for j in range(N):
        a = j * 2 * np.pi / N + np.pi / 2; out = np.array((0, np.cos(a), np.sin(a))); side = np.cross(out, X); t = np.linspace(0, 1, q(7, 4, 3)); w = 1.35 * np.sin(np.pi * np.clip(t * .86 + .14, 0, 1)) ** .8; o = np.vstack([np.stack([t * 6.4, -w], 1), np.stack([t[::-1] * 6.4, w[::-1]], 1)[1:]]); s.prism(o, (50.4, 0, 0) + out * 1.95, X, side, 0, .28, .1, leaf if j % 2 == 0 else pale, inner=(.5,), warp=lambda Q: (.034 * Q[:, 0] ** 2 + .05 * Q[:, 0]) - .16 * Q[:, 1] ** 2)
    if epic: s.lathe((0, 0, 0), X, [(47.5, 1.3), (47.7, 1.85), (48.8, 1.85), (49., 1.3)], 'arc', q(14, 8, 5), caps=(False, False), wear=0.)
    if rare:
        for j in range(3 if s.level < 2 else 2): a = j * 2 * np.pi / (3 if s.level < 2 else 2) + .5; o = np.array((0, np.cos(a), np.sin(a))); tassel(s, np.array((50.2, 0, 0)) + o * 2.2, o, 5.6, cloth, metal, strands=4, spread=.1)
    th = np.linspace(0, 2 * np.pi, q(52, 26, 12), endpoint=False); s.tube(C + np.stack([np.cos(th) * 5.05, np.sin(th) * 5.05, th * 0], 1), .5, metal, q(7, 5, 4), True); s.lathe(C, Z, [(-.95, 3.75), (-.8, 4.2), (.8, 4.2), (.95, 3.75), (.6, 3.35), (-.6, 3.35), (-.95, 3.75)], dark, q(34, 18, 8), caps=(False, False))
    for j in range(q(8, 4, 0)): a = np.pi + j * 2 * np.pi / q(8, 4, 1); d = np.array((np.cos(a), np.sin(a), 0)); s.tube(C + d * np.array((3.9, 5.2))[:, None], .26, metal, q(6, 4, 3), caps=(False, False))
    s.tube([(56.2, 0, 0), (57.6, 0, 0)], (1.05, .75), metal, q(10, 6, 4))
    lens = [(-2.1, .05), (-1.95, 1.25), (-1.35, 2.45), (-.45, 3.4), (.45, 3.4), (1.35, 2.45), (1.95, 1.25), (2.1, .05)]; s.lathe(C, Z, lens, 'bloom', q(8, 8, 6), crease=9, caps=(False, False), wear=0.)
    if s.level == 0:
        for j in range(6):
            a = j * np.pi / 3 + np.pi / 6; d = np.array((np.cos(a), np.sin(a), 0))
            for z in (-1, 1): s.tube([C + d * 3.9 + Z * z * .7, C + d * 3.5 + Z * z * 1.05, C + d * 2.75 + Z * z * 1.55], (.3, .26, .14), metal, 4)
    (wings if epic else fan)(s, C, metal, leaf, pale); return s

def crook(s, look, cloth, cord, metal, dark, leaf):
    """The foot. Epic ends in a bud of four leaves, the others in the present ferrule."""
    q = s.q; base = (-75, 0, .5)
    if look == 'Epic':
        s.lathe(base, -X, [(-6.2, 1.15), (-5.9, 1.9), (-4.9, 1.95), (-4.5, 1.5), (-1.5, 1.35), (1.2, .9), (3.1, .1)], dark, q(10, 7, 5)); s.lathe((0, 0, .3), X, [(-67.7, 1.2), (-67.5, 1.75), (-66.5, 1.75), (-66.3, 1.2)], 'arc', q(14, 8, 5), caps=(False, False), wear=0.)
        for j in range(4 if s.level < 2 else 3):
            a = j * 2 * np.pi / (4 if s.level < 2 else 3) + np.pi / 4; out = np.array((0, np.cos(a), np.sin(a))); side = np.cross(out, -X); t = np.linspace(0, 1, q(7, 4, 3)); w = 1.5 * np.sin(np.pi * np.clip(t * .9 + .1, 0, 1)) ** .8; o = np.vstack([np.stack([t * 7.2, -w], 1), np.stack([t[::-1] * 7.2, w[::-1]], 1)[1:]]); s.prism(o, np.add(base, X * 4.9 + out * 1.7), -X, side, 0, .3, .1, leaf, inner=(.5,) if s.level < 2 else (), warp=lambda Q: 1.6 * np.sin(np.pi * np.clip(Q[:, 0] / 7.2, 0, 1)) - 1.1 * np.clip(Q[:, 0] / 7.2, 0, 1) ** 2 - .16 * Q[:, 1] ** 2)
    else: s.lathe(base, -X, [(-5, 1.12), (-4.7, 1.45), (-4.1, 1.45), (-3.8, 1.2), (.4, 1.15), (.9, 1.4), (1.5, 1.3), (3., .35), (3.1, .1)], metal, q(12, 8, 5))
    wound(s, -65, -50, 1.2, cloth, 1.9, .42, bow)
    if look == 'Common':
        for a, b in ((-66.6, -64.6), (-50.4, -48.4)): s.binding(a, b, 1.42, cord, .2, bow, q(9, 6, 5))
    else:
        ring(s, -66.2, -64.4, 1.42, metal, bow); ring(s, -50.6, -48.4, 1.42, metal, bow)
        for j in range(3 if s.level < 2 else 2): a = j * 2 * np.pi / (3 if s.level < 2 else 2) + .4; o = np.array((0, np.cos(a), np.sin(a))); tassel(s, bow(np.array(-50.6)) + o * 2.0, o, 8.5, cloth, metal, strands=4, spread=.10)

def fan(s, C, metal, leaf, pale, FANS=4, REACH=np.radians(112)):
    """The present nine leaves. Modelled open. Folded they stack."""
    q = s.q
    for i in range(-FANS, FANS + 1):
        k = abs(i) / FANS; a = REACH * i / FANS; shut = np.radians(2.6) * i; turn = dict(joint=(FAN, -(a - shut))); d, e = np.array((np.cos(a), np.sin(a), 0)), np.array((-np.sin(a), np.cos(a), 0)); L = 13.6 - 3.2 * k ** 1.3; W = 2.75 - .35 * k; o = C + Z * (i * .40); m = q(12, 7, 4); t = np.linspace(0, 1, m); w = W * np.sin(np.pi * t ** .82 * .985 + .015) ** .78 * (1 - .12 * t); w[0], w[-1] = .42, .04
        pts = np.vstack([np.stack([6.1 + t * L, -w], 1), np.stack([6.1 + t[::-1] * L, w[::-1]], 1)[1:]]); dish = lambda Q: .0385 * Q[:, 1] ** 2 + .0048 * (Q[:, 0] - 6.1) ** 2 - .035 * (Q[:, 0] - 6.1); blade(s, o, d, e, pts, dish, leaf if i % 2 == 0 else pale, metal, np.stack([np.linspace(4.9, 6.1 + L * .93, q(9, 5, 3)), np.zeros(q(9, 5, 3))], 1), turn)
        if s.level == 0:
            for f, r in ((.24, .62), (.42, .74), (.60, .7)):
                for y in (-1, 1): h = np.interp(f + .16, t, w) * r; v = np.array([(6.1 + L * f, 0), (6.1 + L * (f + .07), h * .5 * y), (6.1 + L * (f + .17), h * y)]); s.tube(o + v[:, :1] * d + v[:, 1:] * e + Z * dish(v)[:, None], (.17, .165, .13), metal, 4, **turn)
        if i < FANS: g = a + REACH / FANS / 2; petal(s, C + Z * ((i + .5) * .40), g, 4.3, metal, dict(joint=(FAN, -(g - np.radians(2.6) * (i + .5)))))
def blade(s, o, d, e, pts, dish, mat, metal, mid, turn):
    """An enamel leaf with a metal rim and a rib."""
    q = s.q; s.prism(pts, o, d, e, -.12, .12, .05, mat, inner=(.34, .7) if s.level == 0 else (.5,) if s.level == 1 else (), warp=dish, wear=0., fill=lambda Q: np.clip(np.clip(1.05 - .11 * (Q[:, 0] - 6.1), 0, 1) * .62 + .5 * np.exp(-(Q[:, 1] / .55) ** 2) * np.clip(1.3 - .1 * (Q[:, 0] - 6.1), 0, 1), 0, 1), **turn)
    on = lambda Q: o + Q[:, :1] * d + Q[:, 1:] * e + Z * dish(Q)[:, None]
    if s.level < 2: s.tube(on(pts), q(.235, .25), metal, q(5, 4), True, **turn)
    s.tube(on(mid), np.interp(np.linspace(0, 1, len(mid)), (0, .12, .3, 1), (.56, .54, .3, .12)), metal, q(6, 4, 3), up=Z, **turn)
def petal(s, o, g, long, mat, turn):
    """A small pointed petal in the gap between two leaves."""
    d, e = np.array((np.cos(g), np.sin(g), 0)), np.array((-np.sin(g), np.cos(g), 0)); t = np.linspace(0, 1, s.q(7, 4, 3)); w = np.interp(t, (0, .45, .7, 1), (.55, .95, .78, .04)); s.prism(np.vstack([np.stack([5.1 + t * long, -w], 1), np.stack([5.1 + t[::-1] * long, w[::-1]], 1)[1:]]), o, d, e, -.1, .1, .05, mat, inner=(.5,) if s.level == 0 else (), warp=lambda Q: -.16 * np.abs(Q[:, 1]) ** 1.5 + .012 * (Q[:, 0] - 5.1) ** 2, **turn)

def wings(s, C, metal, leaf, pale, FANS=3, REACH=np.radians(104), SHUT=np.radians(4.2)):
    """Epic: seven broad blades whose tips sweep outwards, with ivory thorns between them. Open it is a pair of wings, folded a lily."""
    q = s.q
    for i in range(-FANS, FANS + 1):
        y = np.sign(i); a = REACH * i / FANS; turn = dict(joint=(FAN, -(a - SHUT * i))); d, e = np.array((np.cos(a), np.sin(a), 0)), np.array((-np.sin(a), np.cos(a), 0)); L = (13.7, 13.3, 13.6, 11.4)[abs(i)]; o = C + Z * (i * .5); m = q(14, 8, 5); t = np.linspace(0, 1, m); w = np.interp(t, (0, .18, .5, .68, .86, 1), (.45, 1.0, 2.55, 2.75, 1.3, .04)); hook = y * 3.1 * t ** 2.6
        pts = np.vstack([np.stack([6.1 + t * L, hook - w], 1), np.stack([6.1 + t[::-1] * L, (hook + w)[::-1]], 1)[1:]]); dish = lambda Q: .0048 * (Q[:, 0] - 6.1) ** 2 - .035 * (Q[:, 0] - 6.1) + .03 * (Q[:, 1] - np.interp(Q[:, 0], 6.1 + t * L, hook)) ** 2
        u = np.linspace(0, .94, q(9, 5, 3)); mid = np.stack([np.where(u > 0, 6.1 + u * L, 4.9), y * 3.1 * u ** 2.6], 1); blade(s, o, d, e, pts, dish, leaf if i % 2 == 0 else pale, metal, mid, turn)
        if s.level == 0:
            for f in (.34, .52):
                for z in (-1, 1): h = np.interp(f + .14, t, w) * .7 * z; c = lambda f: y * 3.1 * f ** 2.6; v = np.array([(6.1 + L * f, c(f)), (6.1 + L * (f + .07), c(f + .07) + h * .5), (6.1 + L * (f + .16), c(f + .16) + h)]); s.tube(o + v[:, :1] * d + v[:, 1:] * e + Z * dish(v)[:, None], (.17, .165, .13), metal, 4, **turn)
        if i < FANS: g = a + REACH / FANS / 2; petal(s, C + Z * ((i + .5) * .5), g, 8.2, 'ivory', dict(joint=(FAN, -(g - SHUT * (i + .5)))))

STAFFS = dict(PulseStaff=pulse, MenderStaff=mender)
def main(a):
    for staff in [n for n in STAFFS if n in a] or STAFFS:
        folder = art(staff) / 'mesh'; folder.mkdir(parents=True, exist_ok=True); sheets(staff); path = folder / f'{FOLDER[staff]}.json'; table = json.loads(path.read_text()) if path.is_file() else dict(units='cm, Unreal axes', slots=SLOTS, banks=BANKS, stride=STRIDE, looks={})
        for look in [n for n in LOOKS if n in a] or LOOKS:
            h = hashlib.sha256(); rows = []
            for level in range(3): A, T = STAFFS[staff](Maker(level), look).corners(); h.update(save(staff, look, level, A, T)); rows.append(dict(triangles=len(T), vertices=len(A), min=A[:, :3].min(0).round(2).tolist(), max=A[:, :3].max(0).round(2).tolist()))
            table['looks'][look] = dict(levels=rows, sha256=h.hexdigest()); print(f'{staff} {look:7}', [r['triangles'] for r in rows], rows[0]['min'], rows[0]['max'], h.hexdigest()[:12], flush=True)
        table['looks'] = {n: table['looks'][n] for n in LOOKS if n in table['looks']}; path.write_text(json.dumps(table, indent=1) + '\n', newline='\n')
if __name__ == '__main__': import hashlib; main(sys.argv[1:])
