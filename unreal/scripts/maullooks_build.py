"""Builds the looks of the Shock-Maul: Common, Rare and Epic meshes and one palette sheet. No Blender process, GPU, network or credits.

"C:/Program Files/Blender Foundation/Blender 5.3/5.3/python/bin/python.exe" scripts/maullooks_build.py [Common Rare Epic]
Same input, same bytes. Uncommon is the common mesh with the green bank of the palette. Axes, joint, grips, striking face and mounts are those of
implements_build.py (design/implements.md), so a look can take the place of SM_Implement_Maul. The reasons are in art/maul-looks.md.
"""
import hashlib
import implements_kit as K
from implements_kit import *
from implements_build import FACTS, MAUL, chips, helix

NAME = 'ShockMaul'; LOOKS = ('Common', 'Rare', 'Epic'); BANKS = 2; OUT = ROOT / 'assets/shockmaul'
# Colour, metal, rough, glow, kind, crackle, planish, grain, heat, as in implements_kit. Dyes are dark: full daylight in the meadow lifts them by about a stop.
GREEN, BLUE, VIOLET = (.020, .080, .026), (.011, .050, .155), (.074, .019, .140)
def dyes(name, c): return {name + 'Cloth': (c, 0, .86, 0, 2), name + 'Hide': (tuple(.85 * k for k in c), 0, .6, 0, 1), name + 'Cord': (tuple(.8 * k for k in c), 0, .84, 0, 7), name + 'Glaze': (tuple(1.1 * k for k in c), 0, .24, 0, 0, .8)}
SURFACES.update(
    ironOld=((.085, .066, .052), .55, .66, 0, 3, 0, .9, 0, .3), steelOld=((.150, .138, .128), .7, .55, 0, 3, 0, .5, 0, .7), copperOld=((.150, .070, .036), .6, .58, 0, 3, 0, .5, 0, .6), clay=((.345, .285, .195), 0, .58, 0, 0, 1), clayBand=((.235, .180, .112), 0, .66, 0, 0, .8),
    linen=((.205, .148, .085), 0, .92, 0, 2), linenCord=((.235, .170, .092), 0, .9, 0, 7), hideOld=((.130, .076, .045), 0, .76, 0, 1), blackIron=((.030, .030, .034), .8, .38, 0, 3, 0, .8, 0, 0), arc=((.05, .80, .66), 0, .14, .34, 0), **dyes('blue', BLUE), **dyes('violet', VIOLET))
INDEX.update({n: i for i, n in enumerate(SURFACES)}); assert len(SURFACES) <= SLOTS
# What Uncommon's dye reaches: cloth, cord, hide and the painted band on the block. Iron, clay and light stay.
DYED = dict(linen=(GREEN, 0, .9, 0, 2), linenCord=(tuple(.8 * k for k in GREEN), 0, .88, 0, 7), hideOld=(tuple(.85 * k for k in GREEN), 0, .68, 0, 1), clayBand=((.018, .076, .026), 0, .56, 0, 0, .9))
_plain = K.palette
def bank(i):
    """The palette as built, or dyed green."""
    keep = {n: SURFACES[n] for n in DYED}
    try:
        if i: SURFACES.update(DYED)
        return _plain()
    finally: SURFACES.update(keep)
def use(dyed=False): K.MESH = OUT / 'mesh'; K.palette = lambda: bank(int(dyed))  # previews read our own meshes and bank

# ---------------------------------------------------------------- cloth, bands and tassels
def wound(s, a, b, r, mat, pitch=2., proud=.34, sides=10):
    """Cloth or hide on the shaft: overlapping turns near by, a plain sleeve further off."""
    if s.level == 0: return s.wrap(a, b, r, mat, pitch, sides, proud)
    x = np.linspace(a, b, s.q(0, 3, 2)); s.loft(np.stack([x, x * 0, x * 0], 1)[:, None] + s.disc(np.full(len(x), r + proud * .8), s.q(0, 8, 6)), mat, crease=60, caps=(False, False))
def ring(s, a, b, r, mat, proud=.42, at=(0, 0, 0), axis=X, sides=(14, 8, 6), **more):
    rows = [(a, r - .1), (a + .18, r + proud * .9), ((a + b) / 2, r + proud), (b - .18, r + proud * .9), (b, r - .1)] if s.level == 0 else [(a, r - .1), (a + .3, r + proud), (b - .3, r + proud), (b, r - .1)] if s.level == 1 else [(a, r + proud), (b, r + proud)]
    s.lathe(at, axis, rows, mat, s.q(*sides), caps=(False, False), **more)
def tassel(s, at, out, length, mat, knot, strands=5, spread=.1, down=(-1, 0, 0), thick=.42):
    """Loose strands under a bound knot, hanging towards the foot. One tapered lock from seven metres."""
    at, d, o = np.asarray(at, float), unit(down), unit(out); side = np.cross(d, o)
    if s.level < 2: s.lathe(at, d, [(-.4, .35), (0, .72), (.8, .76), (1.2, .55)], knot, s.q(7, 5), caps=(True, False))
    if s.level: t = np.array((.7, length * .55, length)); return s.tube(at + d * t[:, None] + o * (spread * .6 * t)[:, None], (.65, 1.1, .5), mat, s.q(0, 4, 3), up=side, flat=1.25, caps=(False, True))
    for j in range(strands): a = j * 2 * np.pi / strands; w = o * np.cos(a) + side * np.sin(a); t = np.linspace(.7, length * (.86 + .14 * np.cos(j * 2.4)), 4); s.tube(at + d * t[:, None] + w * (.35 + .08 * t + .012 * t ** 2)[:, None] + o * (spread * t)[:, None], np.array((.8, 1.05, 1, .35)) * thick, mat, 4, caps=(False, True), strands=1)

# ---------------------------------------------------------------- the maul
def maul(s, look):
    q, C = s.q, np.array((MAUL, 0, 0)); fine = s.level == 0; common, rare, epic = (look == n for n in LOOKS)
    iron, trim, fins, coil, clay, glaze = ('ironOld', 'ironOld', 'steelOld', 'copperOld', 'clay', 'clayBand') if common else ('iron', 'copper', 'steel', 'copper', 'porcelain', 'blueGlaze' if rare else 'violetGlaze')
    cloth, hide, cord = ('linen', 'hideOld', 'linenCord') if common else ('blueCloth', 'blueHide', 'ochreCord') if rare else ('violetCloth', 'violetHide', 'violetCord')
    # Bog oak, octagonal where no hand goes.
    x = np.array((-30, -28, -12, 14, 22, 51, 54, 74)); r = np.array((2.05, 2.15, 1.82, 1.82, 1.82, 1.82, 2.2, 2.3)); s.loft(np.stack([x, x * 0, x * 0], 1)[:, None] + s.disc(r, q(8, 8, 6)), 'bogwood', crease=30)
    s.wrap(-11, 14, 1.82, hide, 2., q(11, 8)); s.wrap(23, 51, 1.82, hide, 2.4, q(11, 7))
    for a, b in ((-12.4, -10.6), (13.6, 15.4), (21.4, 23.2), (50.6, 52.6)): s.binding(a, b, 1.95, cord, .2, sides=q(10, 8, 6)) if common else ring(s, a, b, 1.9, trim)
    foot(s, look, iron, trim, cloth, cord)
    for y in (-1, 1):  # two langets carry the shock down into the wood
        s.prism(rounded([(53.5, -1.1), (76, -1.5), (76, 1.5), (53.5, 1.1)], (1, 0, 0, 1), q(3, 2, 1)), (0, 2.05 * y, 0), X, -Z * y, -.2, .5, .16, iron, fill=0.)
        for k in (65.6, 67.6): s.rivet((k, 2.52 * y, 0), (0, y, 0), .55, trim)
        # The feed pipe from the frame down into the grip.
        n = q(16, 8, 4); s.tube(bezier([(77.4, 2.5 * y, 8.6), (73, 2.9 * y, 7.4), (66, 2.4 * y, 4.), (59, 1.6 * y, 2.55), (52, 1.2 * y, 1.9)], n), .46, coil, q(7, 5, 3), caps=(False, False), fill=np.linspace(.5, 0, n))
    wound(s, 55.4, 63.6, 3.2, cloth, 2.05, .4, 12); ring(s, 54.2, 55.6, 2.6, trim, 1.1); ring(s, 63.4, 64.8, 2.9, trim, .95)
    s.prism(box2(3.7, 3.7, 1.35), (0, 0, 0), Y, Z, 68.6, 75.2, .4, iron, q(2, 1, 1), 1.08); s.lathe((68.6, 0, 0), X, [(-.5, 2.5), (-.3, 3.6), (.6, 4.05), (1.1, 3.7)], trim, q(16, 8, 6), caps=(True, False))
    if s.level < 2:  # three windows under the head count the charge, at every quality
        for i, k in enumerate((70.9, 72.3, 73.7)):
            for y in (-1, 1): s.prism(box2(.34, 1.25), (k, 3.86 * y + .02 * i * y, 0), X, -Z * y, -.1, .16, .1, 'ember', fill=.3 + .3 * i)
    # A frame round an open window, so the coil shows from either side. Epic's bars are bowed outwards like a drum.
    if epic:
        for d in (-1, 1): z = np.linspace(-8.6, 9.6, q(9, 5, 3)); B = np.stack([d * (9.3 + 1.85 * np.sin(np.pi * np.linspace(0, 1, len(z)))) - .2, z * 0, z], 1); s.tube(C + B, 2.5, iron, q(8, 6, 4), up=X, flat=.52, caps=(False, False), fill=.05, crease=45)
    else:
        for dx, hx in ((-9.4, 2.3), (9.1, 2.0)): s.prism(box2(hx, 4.7, .8), C + X * dx, X, Y, -9., 10., .45, iron, q(2, 1, 1), fill=.05)
    for lo, hi, hx, hy, c in ((-9.3, -7.1, 12.1, 7.3, 2.2), (8.3, 10.3, 11.2, 6.5, 2.0)): s.prism(box2(hx, hy, c, .5, q(2, 1, 0)), C, X, Y, lo, hi, .48, iron, q(2, 1, 1), fill=.07, inner=(.86,) if fine else ())
    for dx in (-8.9, 8.9):
        for y in (-5.75, 5.75):
            s.tube(np.array([C + (dx, y, z) for z in (-7.3, -6.4, 7.6, 8.5)]), (.72, .55, .55, .72), fins, q(7, 5, 4), caps=(False, False), fill=.25)
            if s.level < 2: s.prism(ring2(.95, 6), C + (dx, y * .93, 0), X, Y, 10.1, 11.05, .18, trim)
    crown = [(-1.9, -3.1), (1.9, -3.1), (2.6, 0), (1.9, 3.1), (-1.9, 3.1), (-2.6, 0)]; s.prism(crown, C + X * 11, Z, -Y, -.3, 1.3, .5, trim if rare else iron, 1, .8)
    # The coil. Its core always smoulders and the windings take the heat with the charge.
    n = q(88, 42, 20); wire = helix(C, Z, (-6.1, 7.3), 5.05, 6.5, n); s.tube(wire, .74, coil, q(8, 6, 4), fill=.38 + .3 * np.sin(np.linspace(0, np.pi, n)), wear=.3)
    s.lathe(C, Z, [(-7.3, 3.1), *((z, 3.35 if i % 2 else 2.9) for i, z in enumerate(np.linspace(-6, 7, q(13, 7, 2)))), (8.5, 3.1)], 'ember', q(12, 9, 6), caps=(False, False), wear=0.)
    for z, d in ((-7.2, 1), (8.4, -1)): s.lathe(C + Z * z, Z * d, [(-.3, 5.9), (.3, 5.9), (.7, 5.2), (.75, 3.6), (1.3, 3.5)], 'copperOld' if common else 'copperDeep', q(16, 10, 6), caps=(False, False), fill=.5)
    block(s, look, C, clay, glaze, iron, trim)
    for dx in (-7.2, 7.2):
        for y in (-4.6, 4.6): s.lathe(C + (dx, y, 0), Z, [(-12, .95), (-9, .95)], fins, q(8, 6, 4), caps=(False, False))
    back(s, look, C, cloth, cord, iron, trim, fins)
    return s

def foot(s, look, iron, trim, cloth, cord):
    """What shows below the right fist, and above her hip with the maul on her back."""
    q = s.q; at = (-30, 0, 0)
    if look == 'Epic':  # an eight-sided point with three steel fins round it
        s.lathe(at, -X, [(-2.2, 2.3), (-1.9, 2.95), (-.2, 3.0), (.1, 2.5), (1.2, 2.45), (1.5, 2.9), (2.6, 2.8), (4.6, 1.7), (6.3, .3)], iron, q(8, 8, 6), crease=20); ring(s, .25, 1.05, 2.45, 'arc', .28, at, -X, wear=0.)
        for j in range(3): a = j * 2 * np.pi / 3 + np.pi / 2; o = np.array((0, np.cos(a), np.sin(a))); s.prism([(-2.0, 2.2), (-.4, 4.6), (2.2, 4.9), (4.8, 3.3), (3.4, 1.8)][::-1], at, -X, o, -.34, .34, .2, 'steel', fill=.5)
    else:
        s.lathe(at, -X, [(-3.2, 2.2), (-3., 2.65), (-.6, 2.65), (0, 2.3), (.5, 2.3), (1., 3.1), (3.2, 3.25), (4.6, 2.3), (6., .9), (6.3, .5)], iron, q(12, 8, 6)); ring(s, .05, .55, 2.5, trim, .3, at, -X)
    wound(s, -26.4, -14.4, 2.0, cloth, 2., .42, 11); ring(s, -27.6, -26.0, 2.2, trim) if look != 'Common' else s.binding(-27.4, -25.9, 2.2, cord, .2, sides=q(10, 8, 6)); ring(s, -14.8, -13.3, 1.95, trim) if look != 'Common' else s.binding(-14.9, -13.4, 2.1, cord, .2, sides=q(10, 8, 6))
    if look != 'Common':
        for j in range(2): o = np.array((0, (-1, 1)[j] * .8, .6)); tassel(s, (-15.4, *(unit(o)[1:] * 2.9)), o, 10., cloth, trim, 5, .1)

def block(s, look, C, clay, glaze, iron, trim):
    """The ceramic block slides on four pins into the frame. The coil's light shows between its teeth. Its face stays at -23.2."""
    q = s.q; ram = dict(joint=(RAM, 1.))
    if look == 'Epic':  # flared like an anvil, with three bars for a face
        o = resample(box2(8.9, 6.7, 2.2), q(1.7, 4, 99)); s.prism(o, C, X, -Y, 11.2, 18.0, chips(o, .5, q(.3, .2, 0), 3), clay, q(2, 1, 1), 1.17, **ram); s.prism(box2(9.9, 7.1, 2.4), C, X, Y, -18.5, -17.9, .1, 'ember', fill=.34, wear=0., **ram)
        for i, (dx, hx) in enumerate(((-7.35, 2.6), (0, 3.0), (7.35, 2.6))): o = resample(box2(hx, 7.7, 1.1), q(1.5, 4, 99)); s.prism(o, C + X * dx, X, -Y, 17.7, 23.2, chips(o, .55, q(.3, .2, 0), 20 + i), clay, q(2, 1, 1), .84, fill=lambda Q: .75 * smooth(21.2, 18.0, Q[:, 2]), **ram)
        s.prism(box2(10.0, 7.55, 2.45), C, X, Y, -16.9, -15.7, .2, trim, **ram); s.prism(box2(9.6, 7.3, 2.4), C, X, Y, -11.6, -10.35, .25, iron, fill=.1, **ram)
    else:
        bite = (1.3, .8, 0) if look == 'Common' else (.5, .3, 0); o = resample(box2(10.7, 7.9, 2.7), q(1.5, 4, 99)); s.prism(o, C, X, Y, -18.4, -11.2, chips(o, .5, q(*bite), 3), clay, q(2, 1, 1), .97, **ram)
        for i, (dx, y) in enumerate(((-5.25, -3.85), (5.25, -3.85), (5.25, 3.85), (-5.25, 3.85))):
            o = resample(box2(4.55, 3.2, 1.25), q(1.1, 3, 99)); s.prism(o, C + (dx, y, 0), X, -Y, 17.9, 23.2, chips(o, .62, q(*bite), 10 + i), clay, q(2, 1, 1), .86, fill=lambda Q: .75 * smooth(21.2, 18.2, Q[:, 2]), **ram)
            if look == 'Rare': s.lathe(C + (dx, y, -23.2), -Z, [(-.3, 1.3), (-.02, 1.3), (-.02, .8), (-.1, .3)], 'copper', q(12, 8, 5), caps=(False, True), **ram)
        s.prism(box2(9.6, 6.9, 2.2), C, X, Y, -18.75, -18.2, .1, 'ember', fill=.34, wear=0., **ram); s.prism(box2(11., 8.15, 2.75), C, X, Y, -11.5, -10.35, .25, iron, fill=.1, **ram); s.prism(box2(10.95, 8.15, 2.75), C, X, Y, -16.9, -15.7, .2, trim, **ram)
    # A glazed girdle round the block. On the common maul it is bare slip, on the uncommon one green. The weavers' triangles start at Rare.
    if look == 'Epic': s.prism(box2(9.35, 7.1, 2.3), C, X, -Y, 12.1, 15.3, .12, glaze, 1, 1.075, **ram)
    else: s.prism(box2(10.83, 8.03, 2.5), C, X, Y, -15.3, -12.1, .12, glaze, **ram)
    if look != 'Common' and s.level < 2:
        lean, out = (.168, 7.34) if look == 'Epic' else (0., 8.01)  # the flared block's sides lean outwards
        for y in (-1, 1):
            for i, dx in enumerate(np.linspace(-5.6, 5.6, 5)): u = -1 if i % 2 else 1; s.prism([(-1.2, -1.05 * u), (1.2, -1.05 * u), (0, 1.05 * u)][::u], C + (dx, out * y, -13.7), X, unit((0, lean * y, -1)) * y, -.12, .14, .07, 'porcelain' if look == 'Rare' else 'copper', **ram)

def back(s, look, C, cloth, cord, iron, trim, fins):
    """Behind the frame, where the player looks: a drum of wound cloth, then cooling fins and a beak, or Epic's two steel crescents."""
    q = s.q; glaze = dict(Common='clayBand', Rare='blueGlaze', Epic='violetGlaze')[look]; oval = dict(up=X, flat=1.42); lap = np.array((0., .12, .95, 1.22)); up = np.array((.0, .42, .30, .0)); R = 5.3; a, b = 10.9, 16.9
    s.lathe(C, Z, [(z0 + t * (b - a) / 5 / 1.22, R + h) for z0 in np.linspace(a, b, 6)[:-1] for t, h in zip(lap[:3], up)] + [(b, R)] if s.level == 0 else [(a, R + .3), (b, R + .3)], cloth, q(20, 12, 8), caps=(True, True), crease=65, **oval)
    for z0, z1 in ((10.2, 11.3), (16.4, 17.5)): ring(s, z0, z1, R, trim, .62, C, Z, (20, 12, 8), **oval)
    if look == 'Common':
        if s.level == 0: s.tube([C + (x, y, z) for x, y, z in ((-7.4, -2.2, 11.6), (-3, -5.55, 13.2), (3, -5.6, 14.9), (7.5, -2., 16.2))], .3, cord, 5, caps=(False, False), strands=2)
    else: tassel(s, C + (-8.1, 0, 14), -X, 9.5, cloth, trim, 6, .0); [tassel(s, C + (-5.2, 4.6 * y, 14.6), (0, y, 0), 9., cloth, trim, 5, .03) for y in (-1, 1)]
    if look != 'Epic':
        # In hand the player looks straight at this end: a glazed plate wider than the fins, and the drum's rim round it.
        for z, k in ((17.9, 1.), (19.0, .93)): s.prism(box2(6.9 * k, 4.9 * k, 1.6), C, X, Y, z, z + .6, .2, fins, fill=.85 * k - .2, inner=(.8,) if s.level == 0 else ())
        if look == 'Rare' and s.level < 2: s.prism(box2(7.7, 5.6, 1.9), C, X, Y, 19.85, 20.5, .2, trim)
        s.prism(box2(7.1, 5.0, 1.7), C, X, Y, 20.1, 21.0, .25, glaze, q(2, 1, 1)); s.lathe(C, Z, [(17.2, 2.9), (20.4, 2.7)], 'copperOld' if look == 'Common' else 'copperDeep', q(10, 8, 5), caps=(False, False), fill=.6); s.prism(box2(3.7, 2.5, .9), C, X, Y, 20.9, 24.4, .5, trim if look == 'Rare' else iron, q(2, 1, 1), .36); return
    # Epic: a horned iron hub. One crescent sweeps to the crown and a longer one to the shaft, with a turquoise stone in the fork.
    s.prism(box2(6.9, 4.8, 1.6), C, X, Y, 17.3, 19.2, .4, glaze, q(2, 1, 1), .86); n = q(16, 9, 5); u = np.linspace(0, 1, n)
    for path, big in (([(2.2, 0, 17.6), (7.2, 0, 19.0), (10.6, 0, 21.2), (11.9, 0, 24.3)], 1.), ([(-2.2, 0, 17.6), (-7.6, 0, 19.6), (-12.2, 0, 21.0), (-16.8, 0, 19.8), (-19.6, 0, 15.8)], 1.12)):
        P = bezier(path, n); s.tube(C + P, big * np.interp(u, (0, .25, .6, 1), (1.9, 2.25, 1.6, .12)), fins, q(8, 6, 4), up=Y, flat=.5, caps=(False, True), crease=35, fill=np.interp(u, (0, .3, 1), (.12, .35, .8)))
        m = int(n * .3); d = unit(P[m + 1] - P[m - 1]); s.lathe(C + P[m], d, [(-.7, 2.2 * big), (-.5, 2.6 * big), (.5, 2.55 * big), (.7, 2.1 * big)], trim, q(12, 8, 5), up=Y, flat=.56, caps=(False, False))
    s.lathe(C, Z, [(19.0, 2.5), (19.3, 2.9), (20.0, 2.8), (20.3, 2.2)], trim, q(14, 8, 6), caps=(False, False)); s.lathe(C, Z, [(19.6, 2.1), (20.9, 1.95), (22.0, 1.3), (22.6, .1)], 'arc', q(8, 8, 5), crease=12, caps=(False, False), wear=0.)

def main(a):
    folder = OUT / 'mesh'; folder.mkdir(parents=True, exist_ok=True); (OUT / 'tex').mkdir(exist_ok=True); write_png(OUT / 'tex' / f'T_{NAME}_Palette.png', np.vstack([bank(i) for i in range(BANKS)])); path = folder / 'shockmaul.json'; table = json.loads(path.read_text()) if path.is_file() else dict(looks={}); table.update(units='cm, Unreal axes', slots=SLOTS, banks=BANKS, stride=STRIDE); K.MESH = folder
    for look in [n for n in LOOKS if n in a] or LOOKS:
        h = hashlib.sha256(); rows = []
        for level in range(3): A, T = maul(Maker(level), look).corners(); h.update(save(look, level, A, T)); rows.append(dict(triangles=len(T), vertices=len(A), min=A[:, :3].min(0).round(2).tolist(), max=A[:, :3].max(0).round(2).tolist()))
        table['looks'][look] = dict(levels=rows, sha256=h.hexdigest()); print(f'MAULLOOKS {look:7}', [r['triangles'] for r in rows], rows[0]['min'], rows[0]['max'], h.hexdigest()[:12], flush=True)
    table['looks'] = {n: table['looks'][n] for n in LOOKS if n in table['looks']}; path.write_text(json.dumps(table, indent=1) + '\n', newline='\n')
if __name__ == '__main__': main(sys.argv[1:])
