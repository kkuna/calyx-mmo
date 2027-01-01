"""What the looks of the Pulse Staff and the Mender Staff share: surfaces, palette sheets, wraps, bands and tassels.

Everything else comes from implements_kit.py, which made the present staffs. Nothing here changes the implements' own files.
A look picks its surfaces by name. Uncommon is the common mesh read from the second bank of the palette, where the dyed surfaces are green.
"""
import sys; from pathlib import Path; sys.path.insert(0, str(Path(__file__).parent))
import implements_kit as K
from implements_kit import *
from implements_build import FACTS, helix

LOOKS = ('Common', 'Rare', 'Epic')       # the meshes
BANKS = 2                                # palette banks: as built, and Uncommon's
FOLDER = dict(PulseStaff='pulsestaff', MenderStaff='menderstaff'); PLAIN = dict(PulseStaff='Sling', MenderStaff='Mender')
def art(staff): return ROOT / 'assets' / FOLDER[staff]

# Colour, metal, rough, glow, kind, crackle, planish, grain, heat, as in implements_kit. Dyes stay near a third of full brightness, or they look like plastic tape in the sun.
GREEN, BLUE, VIOLET = (.022, .088, .028), (.012, .058, .180), (.085, .021, .160)
MINE = dict(
    hornOld=((.270, .200, .115), 0, .74, 0, 6), ironOld=((.088, .078, .070), .6, .62, 0, 3, 0, .9, 0, .4), linen=((.205, .148, .085), 0, .92, 0, 2), linenCord=((.235, .170, .092), 0, .9, 0, 7), hideOld=((.150, .088, .052), 0, .76, 0, 1),
    blueCloth=(BLUE, 0, .86, 0, 2), blueHide=(BLUE, 0, .6, 0, 1), violetCloth=(VIOLET, 0, .84, 0, 2), violetHide=(VIOLET, 0, .58, 0, 1), violetCord=(tuple(.8 * c for c in VIOLET), 0, .84, 0, 7), blueCord=(tuple(.8 * c for c in BLUE), 0, .84, 0, 7),
    ivory=((.60, .53, .385), 0, .36, 0, 6), blackIron=((.030, .030, .034), .8, .38, 0, 3, 0, .8, 0, 0), arc=((.05, .80, .66), 0, .14, .34, 0),
    leafOld=((.300, .238, .118), 0, .62, 0, 6), leafOldPale=((.390, .320, .175), 0, .62, 0, 6), bronzeOld=((.150, .098, .046), .65, .58, 0, 3, 0, .6), leafBlue=((.010, .060, .26), 0, .58, 0, 0, .15), leafBluePale=((.022, .110, .34), 0, .58, 0, 0, .15),
    leafViolet=((.095, .015, .22), 0, .56, 0, 0, .15), leafVioletPale=((.150, .035, .29), 0, .56, 0, 0, .15))
# What Uncommon's dye reaches: cloth, cord and hide, and the leaves. Metal, horn and light stay.
DYED = dict(linen=((*GREEN,), 0, .9, 0, 2), linenCord=((.017, .066, .021), 0, .88, 0, 7), hideOld=((.020, .074, .025), 0, .68, 0, 1), leafOld=((.010, .115, .038), 0, .62, 0, 0, .3), leafOldPale=((.022, .165, .054), 0, .62, 0, 0, .3))
SURFACES.update(MINE); INDEX.update({n: i for i, n in enumerate(SURFACES)})
assert len(SURFACES) <= SLOTS
_plain = K.palette
def bank(i):
    """The palette of bank 0, as built, or of bank 1, dyed green."""
    keep = {n: SURFACES[n] for n in DYED}
    try:
        if i: SURFACES.update(DYED)
        return _plain()
    finally: SURFACES.update(keep)
def sheets(staff): write_png(art(staff) / 'tex' / f'T_{staff}_Palette.png', np.vstack([bank(i) for i in range(BANKS)]))

# ---------------------------------------------------------------- wraps, bands and tassels
def along(path, rad):
    """A tapering limb as a function of 0 to 1: place, direction and radius."""
    F = np.asarray(path, float); u = np.linspace(0, 1, len(F)); T = unit(np.gradient(F, axis=0)); rad = np.broadcast_to(rad, len(F))
    return lambda v: (np.stack([np.interp(v, u, F[:, c]) for c in range(3)], -1), unit(np.stack([np.interp(v, u, T[:, c]) for c in range(3)], -1)), np.interp(v, u, rad))
def sleeve(s, limb, a, b, mat, turns=5, proud=.3, flat=.74, sides=(10, 6, 4), **more):
    """Cloth wound round a limb between a and b: overlapping turns near by, a plain sleeve further off."""
    if s.level: v = np.linspace(a, b, s.q(0, 3, 2)); P, _, r = limb(v); r = r + proud
    else:
        v = np.linspace(a, b, turns * 3 + 1); P, _, r = limb(v); f = np.arange(len(v)) % 3; r = r + proud * np.choose(f, (.35, 1.1, .85)); r[[0, -1]] -= proud * .5
    s.tube(P, r, mat, s.q(*sides), up=Z, flat=flat, caps=(False, False), crease=50, wear=0., **more)
def band(s, limb, v, wide, mat, proud=.3, flat=.78, sides=(11, 7, 5), **more):
    p, d, r = limb(v); w = wide / 2; rows = [(-w, r), (-w + .12, r + proud), (w - .12, r + proud), (w, r)] if s.level == 0 else [(-w, r - .1), (0, r + proud), (w, r - .1)] if s.level == 1 else [(-w, r + proud), (w, r + proud)]; s.lathe(p, d, rows, mat, s.q(*sides), flat=flat, up=Z, caps=(False, False), **more)
def tassel(s, at, out, length, mat, knot, strands=6, spread=.16, down=(-1, 0, 0), thick=.34):
    """Loose strands under a bound knot, hanging towards the foot. One tapered lock from seven metres."""
    at, d, o = np.asarray(at, float), unit(down), unit(out); side = np.cross(d, o)
    s.lathe(at, d, [(-.35, .3), (0, .62), (.7, .66), (1., .5)], knot, s.q(7, 5, 3), caps=(True, False)) if s.level < 2 else None
    if s.level: t = np.array((.7, length * .55, length)); return s.tube(at + d * t[:, None] + o * (spread * .6 * t)[:, None], (.55, .95, .5), mat, s.q(0, 4, 3), up=side, flat=1.25, caps=(False, True))
    for j in range(strands):
        a = j * 2 * np.pi / strands; w = o * np.cos(a) + side * np.sin(a); L = length * (.86 + .14 * np.cos(j * 2.4)); t = np.linspace(.6, L, 4)
        s.tube(at + d * t[:, None] + w * (.3 + .07 * t + .012 * t ** 2)[:, None] + o * (spread * t)[:, None], np.array((.8, 1.05, 1, .35)) * thick, mat, 4, caps=(False, True), strands=1)

# ---------------------------------------------------------------- files
def save(staff, look, level, A, T): K.MESH = art(staff) / 'mesh'; return K.save(look, level, A, T)
def use(staff, dyed=False): K.MESH = art(staff) / 'mesh'; K.palette = lambda: bank(int(dyed))  # previews read a staff's own meshes and bank
