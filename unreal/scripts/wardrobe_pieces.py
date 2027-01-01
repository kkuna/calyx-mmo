"""The eight new pieces themselves. Heights and lengths are centimetres on the Seeker; wardrobe_build.py holds the tools and writes the files.

Round the body, angles run 0 at her left side, 90 straight back, 180 at her right, -90 ahead.
"""
from wardrobe_build import *
Z = np.array((0., 0, 1)); X = np.array((1., 0, 0))
lerp = lambda a, keys: np.interp(a, [k[0] for k in keys], [k[1] for k in keys])

class Shop:
    """One piece at one level of detail, with the hulls it is laid on."""
    def __init__(s, me, woven, fine): s.me, s.c, s.m = me, woven, Make(fine); s.fine = fine
    def n(s, k): return s.m.count(k, 3)
    _hulls = {}
    def hull(s, key):
        h = Shop._hulls
        if key in h: return h[key]
        q = s.me; P = q.P
        if key == 'trunk': v = Hull(P[q.trunk], (0, -3, 0), Z, X, 52, 150)
        elif key == 'fall':  # the trunk again, but nothing below the hips tucks back in, so a skirt hangs
            v = Hull(P[q.trunk], (0, -3, 0), Z, X, 52, 150, soft=(2.2, 1.6)); i = int((104 - v.lo) / v.step); R = v.R[:i][::-1]; v.R[:i] = np.maximum(np.maximum.accumulate(np.maximum(R, v.R[i]), 0), R)[::-1]; v.R = blur(v.R, 2, 1.5, True)
        elif key == 'strap': k = q.trunk & (P[:, 2] > 122) & (P[:, 0] > 2); v = Hull(P[k], (0, -1, 131), X, (0, -1, 0), 6, 19, soft=(1, 1), wide=(1, 1))
        elif key == 'shoulder': a, b = at('upperarm_l'), at('lowerarm_l'); k = (P[:, 0] > 11) & (P[:, 2] > 112) & (q.share('lowerarm', 'hand', 'neck', 'head') < .4); v = Hull(P[k], a, b - a, (.82, 0, .58), -7, 17, far=17, soft=(2.4, 1.6))
        elif key == 'forearm': a, b = at('lowerarm_l'), at('hand_l'); k = (P[:, 0] > 20) & (q.share('lowerarm', 'hand', 'upperarm') > .5) & (q.share('index', 'middle', 'ring', 'pinky', 'thumb') < .2); v = Hull(P[k], a, b - a, (.8836, .3424, .3195), -1, 27, far=13, soft=(2, 1.6))
        elif key == 'hand': a, b = at('hand_l'), at('middle_01_l'); palm = at('middle_03_l') - b; k = (P[:, 0] > 20) & (q.share('hand', 'middle_meta', 'index_meta', 'ring_meta', 'pinky_meta') > .4); v = Hull(P[k], a, b - a, -palm, -1, 9, far=9, soft=(1.4, 1.6))
        elif key == 'calf': a, b = at('calf_l'), at('foot_l'); k = (P[:, 0] > 1) & (q.legs > .5) & (P[:, 2] > 6) & (P[:, 2] < 66); v = Hull(P[k], a, b - a, X, -10, 38, far=15, soft=(2, 1.4))
        elif key == 'thigh': a, b = at('thigh_l'), at('calf_l'); k = (P[:, 0] > 1) & (q.legs > .5) & (P[:, 2] > 40) & (P[:, 2] < 90); v = Hull(P[k], a, b - a, X, 8, 46, far=17, soft=(2, 1.4))
        h[key] = v; return v
    def limb(s, key, k, bones):
        """Mean weights of the clothes at each distance along a limb."""
        h = s.hull(key); q = s.me; p = (q.P - h.o) @ h.A; near = np.linalg.norm(q.P - h.o - h.A * p[:, None], axis=1) < 14; side = q.P[:, 0] > 1; use = near & side & (q.share(*bones) > .6); ks = np.atleast_1d(np.asarray(k, float)); col = [i for i, n in enumerate(NAMES) if n.startswith(bones) and n.endswith('_l') and 'hand_g' not in n]; W = np.zeros((len(ks), len(NAMES)))
        for i, x in enumerate(ks): g = np.exp(-((p[use] - x) / 2.2) ** 2 / 2) + 1e-9; W[i, col] = g @ q.W[use][:, col]
        return W / W.sum(1, keepdims=True)
    def rim(s, path, W, look=('forge', 'copper'), r=.36, closed=False, sides=6, K=(0, 0)): s.m.tube(path, r, W, look, sides, closed, K)
    def round(s, G, W, look=('forge', 'copper'), r=.36, lift=0.):
        """A rolled edge all the way round a plate."""
        W = np.broadcast_to(W, (*G.shape[:2], len(NAMES))); e = lambda A: np.concatenate([A[0], A[1:, -1], A[-1, -2::-1], A[-2:0:-1, 0]]); s.rim(e(G) + lift, e(W), look, r, True)
    def plate(s, h, k, a, off, W, metal, thick=.32, heat=None, rim='copper', r=.34, glow=0., crease=50.):
        """A forged plate on a hull from grids of distance and angle."""
        G = h.on(k, a, off); I, Q = np.mgrid[0:k.shape[0], 0:k.shape[1]]; u, v = Q / (k.shape[1] - 1), I / (k.shape[0] - 1); K = np.dstack([np.zeros_like(u) if heat is None else np.minimum(heat, 1.) * np.ones_like(u), np.full_like(u, glow)]); top = s.m.sheet(G, h.out(a), W, s.m.cell(metal, u, v), FORGE, thick, K, crease=crease)
        if rim: s.round(top, W, ('forge', rim), r)
        return top
    def weave(s, name, style, G, out, W, thick=.3, K=(0, 0), emblem=None, trim=(1, 1, 1, 0)): return s.m.sheet(G, out, W, s.c.uv(name, style, G, emblem, trim), WEAVE, thick, K, rim=.6)
    def mirror(s):
        """Everything so far is her left. Adds the right."""
        m = s.m; n = m.n
        for P, W, K, F, U, S, C in list(zip(m.P, m.W, m.K, m.F, m.U, m.S, m.C)): m.P.append(P * (-1, 1, 1)); m.W.append(W[:, MIRROR]); m.K.append(K); m.F.append(F[:, ::-1] + n); m.U.append(U[:, ::-1]); m.S.append(S); m.C.append(C)
        m.n = 2 * n
    def skirt(s, name, style, a0, a1, top, length, cut, leg, emblem=None, off=.5, flare=2.6, sway=.42, pleat=.45, cols=16, rows=26, thick=.3, hinge=(5, 30)):
        """A cloth panel hung from the waist. Its hem is slashed, and the nearer thigh pushes it along."""
        h = s.hull('fall'); u, v = grid(0, 1, s.n(rows), s.n(cols)); drop = v * lerp(u, cut) * length; a = mix(a0, a1, u); z = top - drop; f = (drop / length) ** 1.25; p = h.on(z, a, off + flare * f + pleat * smooth(.05, .3, v) * np.sin(np.radians(a) * 26)); x = h.on(z, a, 0)[..., 0]; l = leg * smooth(*hinge, drop); side = smooth(-5, 5, x); W = s.me.ring(z) * (1 - l)[..., None]; W = W + only(thigh_l=.75, thigh_twist_01_l=.25) * (l * side)[..., None] + only(thigh_r=.75, thigh_twist_01_r=.25) * (l * (1 - side))[..., None]; K = np.dstack([sway * f ** 1.2, np.full_like(f, (a0 % 97) / 97) + drop / 90]); s.weave(name, style, p, h.out(a), W, thick, K, emblem); return p, W

# ---------------------------------------------------------------- chest, woven
NECK = [(-118, 107.5), (-104, 114), (-88, 122.5), (-70, 132), (-52, 141), (-42, 141.5), (-22, 133.5), (0, 130), (30, 131)]
BACK = [(24, 131), (40, 138.5), (52, 142.3), (70, 141.8), (90, 140.5), (110, 141.8), (128, 142.3), (140, 138.5), (156, 131)]
def weaver_coat(s):
    h, me = s.hull('trunk'), s.me; under = lambda z: .1 + .32 * smooth(135, 130, z)  # thin enough at the shoulders to pass beneath the mantle's yoke
    u, v = grid(0, 1, s.n(28), s.n(34)); a = mix(24, 156, u); z = mix(lerp(a, BACK), 104, v); G = h.on(z, a, under(z) + .1); s.weave('coat back', 'mantle', G, h.out(a), me.ride(G), .27, emblem=(0, .215, .092), trim=(1, 0, 1, 1)); s.rim(h.on(z, a, under(z) + .34)[0], me.ride(G[0]), ('loom', 'ochre'), .26)
    for name, sign, extra in (('coat right', -1, 0.), ('coat left', 1, .36)):  # her left side laps over the right
        b = mix(30, -118, u); z = mix(lerp(b, NECK), 104, v); a = b if sign > 0 else 180 - b; G = h.on(z, a, under(z) + extra * smooth(-36, -60, b)); s.weave(name, 'mantle', G, h.out(a), me.ride(G), .27, trim=(0, 0, 1, 1)); E = h.on(z, a, under(z) + extra * smooth(-36, -60, b) + .24)[0]; s.rim(E, me.ride(E), ('loom', 'ochre'), .26)
    q = s.hull('strap')
    for sign in (1, -1):
        u, v = grid(0, 1, s.n(20), s.n(8)); t = mix(-16, -164, v); k = mix(12, 18, u); G = q.on(k, t, .14) * (sign, 1, 1); s.weave('coat strap', 'plain', G, q.out(t) * (sign, 1, 1), me.ride(G), .24, trim=(1, 0, 1, 0))
    cut = [(0, .86), (.22, .95), (.34, .87), (.62, 1), (.78, .9), (1, .8)]
    s.skirt('skirt back', 'longTail', 24, 93, 106, 47, cut, .62, (0, .36, .05), .75); s.skirt('skirt back', 'longTail', 156, 87, 106, 47, cut, .62, (0, .36, .05), .42)
    front = [(0, .78), (.3, .92), (.44, .84), (.75, 1), (1, .9)]
    for a0, a1 in ((20, -58), (160, 238)): s.skirt('skirt front', 'shortTail', a0, a1, 106, 39, front, .97, None, .75, 2.2, .12, .35, 14, 22, hinge=(3, 17))
    # The sash: woven cloth between two reed plaits, closed by a copper spool on her left hip, its cords falling behind.
    u, v = grid(0, 1, s.n(6), s.n(52)); a = mix(-62, 302, u); z = mix(111.5, 103.6, v); G = h.on(z, a, .95); s.weave('sash', 'sash', G, h.out(a), me.ring(z), .3, trim=(1, 1, 1, 1)); a = np.linspace(-62, 298, 90)
    for z in (111.3, 103.9): P = h.on(z, a, 1.1); s.m.braid(P, h.out(a), np.repeat(me.ring([z]), 90, 0), [('loom', 'ivory'), ('loom', 'ivory'), ('loom', 'petrol')], .36, 3.4)
    p, d, w = h.on(107.6, -62, 1.2), h.out(np.float64(-62)), me.ring(107.6); s.m.turned(p, d, [(0, 3.2), (.5, 3.25), (.85, 2.8), (.75, 2.35), (.5, 2.2)], w, ('loom', 'copper'), 22); s.m.turned(p, d, [(.5, 2.3), (.95, 1.9), (1.15, 1.1), (1.2, 0)], w, ('loom', 'enamel'), 18); s.m.turned(p, d, [(1.1, .75), (1.5, .5), (1.6, 0)], w, ('loom', 'pale'), 10)
    f = s.hull('fall')
    for a, l, c in ((40, 23, 'ochre'), (45, 17, 'petrol'), (35, 14, 'ivory')):
        t = np.linspace(0, 1, s.n(10)); z = 104 - t * l; P = f.on(z, a + 3 * np.sin(t * 2.4), 1.7 + 1.5 * t); W = me.ring(z) * (1 - .45 * t)[:, None] + only(thigh_l=1) * (.45 * t)[:, None]; s.m.tube(P, .3, W, ('loom', c), 6, K=np.stack([1.3 * t ** 1.5, t * 0], 1)); s.m.turned(P[-1] + (0, 0, .6), (0, 0, -1), [(0, .35), (.4, .62), (3.4, .66), (4.1, .3), (4.2, 0)], W[-1], ('loom', 'rush'), 8, K=(1.3, 0)); s.m.turned(P[-1] + (0, 0, .9), (0, 0, -1), [(-.1, .36), (0, .55), (.7, .55), (.8, .36)], W[-1], ('loom', 'copper'), 8, K=(1.3, 0))

def weaver_epaulettes(s):
    """Two tiers of split reed over a woven cap. The hound mantle takes their place."""
    h = s.hull('shoulder'); share = lambda k: (only(clavicle_l=1) * (1 - smooth(-5, 2.5, k))[..., None] * .55 + only(upperarm_l=.7, upperarm_twist_01_l=.3) * (1 - .55 * (1 - smooth(-5, 2.5, k)))[..., None])
    u, v = grid(0, 1, s.n(10), s.n(22)); a = mix(-84, 84, u); cut = .84 + .16 * np.abs(np.sin(u * np.pi * 4)); k = mix(-4.4, 9.4, v * np.where(v > .5, mix(1, cut, smooth(.5, 1, v)), 1)); s.weave('cap', 'mantle', h.on(k, a, .5 + 1.1 * v ** 2), h.out(a), share(k), .28, trim=(1, 1, 1, 0))
    for tier, (n, k0, k1, lift, wide) in enumerate(((19, -2.4, 8.6, 1.15, 78), (15, -4.9, 2.6, 2.1, 66))):
        for i, a in enumerate(np.linspace(-wide, wide, n if s.fine >= 1 else n * 2 // 3)):
            long = k1 + 1.5 * np.cos(np.radians(a) * 1.1) - (i % 2) * 1.1; t = np.linspace(0, 1, 7 if s.fine >= 1 else 4); k = mix(k0, long, t); P = h.on(k, a, lift + 1.9 * t ** 2.4); dark = i % 3 == 1; s.m.tube(P, np.interp(t, (0, .15, .75, 1), (.5, .66, .6, .22)) * (1.05 if tier == 0 else .95), share(k), ('loom', 'petrol' if dark else 'ivory'), 7, flat=.55, up=h.out(np.full(len(t), a)), K=np.stack([.12 * t ** 2, t * 0], 1))
            if dark: d = unit(P[-1] - P[-2]); s.m.turned(P[-1] - d * 1.5, d, [(0, .5), (1.1, .46), (1.5, .3), (1.9, 0)], share(np.array([long]))[0], ('loom', 'copper'), 7)
        a = np.linspace(-wide - 3, wide + 3, 40)
        for k in ((k0 + .9, k0 + 4.2) if tier == 0 else (k0 + .7,)): t = (k - k0) / (k1 - k0); s.m.braid(h.on(k, a, lift + .55 + 1.9 * t ** 2.4), h.out(a), np.repeat(share(np.array([k])), 40, 0), ('loom', 'ochre'), .3, 2.7)
    for a in (-wide - 3, wide + 3): p = h.on(-4.2, a, 2.5); s.m.turned(p, h.out(np.float64(a)), [(-.4, 1.1), (.35, 1.1), (.6, .7), (.62, 0)], share(np.array([-4.2]))[0], ('loom', 'copper'), 12)
    s.mirror(); q = s.hull('trunk'); u, v = grid(0, 1, s.n(12), s.n(24)); a = mix(42, 138, u); z = mix(150.5 - 1.5 * np.abs(u - .5) * 2, lerp(a, BACK) - 1.6, v); G = q.on(z, a, .1); s.weave('yoke', 'mantle', G, q.out(a), s.me.ride(G), .22, trim=(0, 0, 0, 1))  # the coat's upper back, which the mantle's own yoke covers

# ---------------------------------------------------------------- chest, forged
def louvres(s, h, ks, a, off, W, half=6., r=.34):
    """Hooded slots with a little of the furnace behind them. half is their reach in degrees either way."""
    for k, w in zip(ks, W): t = np.linspace(-1, 1, 5 if s.fine >= 1 else 3); s.m.tube(h.on(k, a + t * half, off + .1), .24 * (1 - .5 * t ** 2), w, ('forge', 'copper'), 5, K=(0, 1)); s.m.tube(h.on(k + .55 * np.sign(ks[1] - ks[0]) * -1, a + t * half * 1.15, off + .32), r * (1 - .35 * t ** 2), w, ('forge', 'steel'), 6, K=(.35, 0))
def foundry_cuirass(s):
    h, f, me = s.hull('trunk'), s.hull('fall'), s.me; W = me.ring
    u, v = grid(0, 1, s.n(24), s.n(38)); a = mix(30, 150, u); z = mix(lerp(a, [(30, 125.5), (46, 132), (70, 133.4), (90, 131.6), (110, 133.4), (134, 132), (150, 125.5)]), 106.5, v); spine = np.exp(-((a - 90) / 5.5) ** 2); wing = np.exp(-((np.abs(a - 90) - 33) / 13) ** 2) * smooth(109, 121, z); back = s.plate(h, z, a, .5 + .85 * spine + .35 * wing, W(z), 'iron', .34, heat=.75 * smooth(.62, 1, v) + .5 * smooth(.14, 0, np.minimum(u, 1 - u)))
    zs = np.linspace(108, 131, s.n(14))
    for a0 in (64, 116): s.rim(h.on(zs, a0 + (a0 - 90) * .1 * np.sin((zs - 108) / 23 * np.pi), .5 + .35 * np.exp(-((26 - 33) / 13) ** 2) * smooth(109, 121, zs) + .4), W(zs), ('forge', 'steel'), .4)
    for a0 in (76, 104): louvres(s, h, (112.5, 115.3, 118.1, 120.9), a0, .92, W([112.5, 115.3, 118.1, 120.9]), 7)
    for a0 in np.append(np.linspace(36, 84, 6), np.linspace(96, 144, 6)): z = float(lerp(a0, [(30, 125.5), (46, 132), (70, 133.4), (90, 131.6), (110, 133.4), (134, 132), (150, 125.5)])) - 1.4; s.m.rivet(h.on(z, a0, 1.02), h.out(np.float64(a0)), W(z))
    u, v = grid(0, 1, s.n(24), s.n(38)); a = mix(-30, -150, u); tip = [(-150, 126), (-132, 134.5), (-116, 133), (-90, 127.5), (-64, 133), (-48, 134.5), (-30, 126)]; z = mix(lerp(a, tip), 106.5, v); keel = np.exp(-((a + 90) / 7) ** 2) * smooth(127, 112, z); top = s.plate(h, z, a, .5 + .8 * keel, W(z), 'iron', .34, heat=.75 * smooth(.62, 1, v))
    for sgn in (-1, 1): t = np.linspace(0, 1, s.n(14)); s.rim(h.on(mix(124.5, 109.5, t), -90 + sgn * mix(34, 9, t ** .8), .98 + .3 * t), W(mix(124.5, 109.5, t)), ('forge', 'steel'), .36)
    for a0 in np.linspace(-142, -38, 11): z = float(lerp(a0, tip)) - 1.4; s.m.rivet(h.on(z, a0, 1.), h.out(np.float64(a0)), W(z))
    # A watch glass over the heart of the plate, lit like a furnace door.
    p, d, w = h.on(120, -90, 1.15), h.out(np.float64(-90)), W(120.); s.m.turned(p, d, [(-.4, 2.3), (.3, 2.3), (.6, 1.9), (.35, 1.5)], w, ('forge', 'copper'), 20); s.m.turned(p, d, [(.1, 1.55), (.45, 1.0), (.55, 0)], w, ('forge', 'copper'), 16, K=(0, .8))
    for c in (0, 180):  # leather at the sides, drawn in by two straps
        u, v = grid(0, 1, s.n(10), s.n(12)); a = mix(c - 36, c + 36, u); z = mix(125 - 2.5 * np.cos((u - .5) * np.pi), 107, v); s.plate(h, z, a, .12, W(z), 'leather', .3, rim=None)
        for z0 in (111.5, 117.5): a1 = np.linspace(c - 40, c + 40, s.n(12)); z1 = np.full_like(a1, z0); uu, vv = np.meshgrid(a1, (1., -1.)); s.plate(h, z0 + vv, uu, .62, W(z0 + vv), 'leather', .28, rim=None); s.m.turned(h.on(z0, c, .9), h.out(np.float64(c)), [(0, 1.25), (.35, 1.2), (.4, .8), (.1, .7)], W(z0), ('forge', 'copper'), 4)
    q = s.hull('strap')
    for sign in (1, -1):
        u, v = grid(0, 1, s.n(18), s.n(6)); t = mix(-8, -172, v); k = mix(12, 17, u); G = q.on(k, t, .12) * (sign, 1, 1); s.m.sheet(G, q.out(t) * (sign, 1, 1), me.ride(G), s.m.cell('leather', u, v), FORGE, .26)
        for t0 in (-14, -166): p = q.on(14.5, t0, .5) * (sign, 1, 1); s.m.rivet(p, q.out(np.float64(t0)) * (sign, 1, 1), me.ride(p[None])[0], 'copper', .8)
    # Three lames over the hips, the highest outermost, then a dyed skirt beneath them.
    for i, (z0, z1, off) in enumerate(((109.2, 102.6, 1.5), (104, 97.2, 1.1), (98.6, 91.6, .75))):
        for a0, a1 in ((-82, 88), (262, 92)):
            u, v = grid(0, 1, s.n(7), s.n(34)); a = mix(a0, a1, u); z = mix(z0, z1, v) - 1.1 * smooth(.45, 0, u) * v; l = .1 * i; w = W(z) * (1 - l) + (only(thigh_l=1) if a0 < 0 else only(thigh_r=1)) * l; lame = h if i == 0 else f; G = s.plate(lame, z, a, off + .55 * v ** 1.5, w, 'iron', .3, heat=.8 * smooth(.35, 1, v), rim=None); s.rim(G[-1], w[-1], r=.34); s.rim(G[:, 0], w[:, 0], r=.3); s.rim(G[:, -1], w[:, -1], r=.3)
            for b in np.linspace(a0, a1, 8)[1:-1:2]: s.m.rivet(lame.on(z0 - 1.3, b, off + .32), lame.out(np.float64(b)), w[0, 0], 'steel')
    tooth = [(0, .9), (.125, 1), (.25, .9), (.375, 1), (.5, .9), (.625, 1), (.75, .9), (.875, 1), (1, .9)]
    for a0, a1 in ((30, 91), (150, 89)): s.skirt('kilt back', 'mantle', a0, a1, 97, 31, tooth, .6, None, .25 if a0 < 90 else .0, 1.9, .3, .5, 18, 18)
    for a0, a1 in ((28, -52), (152, 232)): s.skirt('kilt side', 'mantle', a0, a1, 97, 27, tooth, .97, None, .15, 1.8, .1, .4, 18, 18, hinge=(-3, 11))
    u, v = grid(0, 1, 4, s.n(52)); a = mix(-88, 272, u); z = mix(110.8, 107, v); s.plate(h, z, a, 1.8, W(z), 'leather', .34, rim=None); p, d = h.on(108.9, -90, 2.05), h.out(np.float64(-90)); s.m.turned(p, d, [(0, 3.), (.5, 2.9), (.65, 2.3), (.25, 2.1)], W(108.9), ('forge', 'copper'), 6, .8); s.m.turned(p, d, [(0, 1.5), (.7, 1.2), (.9, 0)], W(108.9), ('forge', 'steel'), 6)

def foundry_spaulders(s):
    """Three sliding lames over a dyed sleeve cape. The hound mantle takes their place."""
    h = s.hull('shoulder'); W = lambda k: only(clavicle_l=1) * (.45 * (1 - smooth(-5, 3, k)))[..., None] + only(upperarm_l=.7, upperarm_twist_01_l=.3) * (1 - .45 * (1 - smooth(-5, 3, k)))[..., None]
    u, v = grid(0, 1, s.n(10), s.n(24)); a = mix(-88, 88, u); cut = .86 + .14 * np.abs(np.sin(u * np.pi * 4)); k = mix(5.5, 15.5, v * cut); s.weave('sleeve', 'mantle', h.on(k, a, .55 + .9 * v), h.out(a), W(k), .28, K=np.dstack([.06 * v, u]), trim=(1, 1, 1, 0))
    for i, (k0, k1, off, wide) in enumerate(((-6, 2.4, 2.2, 78), (.9, 6.9, 1.65, 84), (5.4, 11, 1.15, 88))):
        u, v = grid(0, 1, s.n(9), s.n(26)); a = mix(-wide, wide, u); k = mix(k0, k1, v) + 1.3 * np.cos(np.radians(a) * 1.1) * v; w = np.repeat(W(k).mean((0, 1))[None], 1, 0)[0]; w = np.broadcast_to(w, (*k.shape, len(NAMES))); ridge = .5 * np.exp(-(a / 9) ** 2); G = s.plate(h, k, a, off + 1.1 * v ** 2 + ridge, w, 'iron', .34, heat=.85 * smooth(.3, 1, v), rim=None); s.rim(G[-1], w[-1], r=.42); s.rim(G[:, 0], w[:, 0], r=.32); s.rim(G[:, -1], w[:, -1], r=.32)
        if i == 0: s.rim(G[0], w[0], ('forge', 'steel'), .4)
        for b in (-62, -38, 38, 62): s.m.rivet(h.on(k0 + 1.7, b, off + .36), h.out(np.float64(b)), w[0, 0], 'steel' if i else 'copper', .5)
    k = np.linspace(-6, 3.4, s.n(9)); s.m.tube(h.on(k, 0, 2.9 + 1.1 * smooth(-6, 3, k)), .55, np.broadcast_to(W(np.array([-2.]))[0], (len(k), len(NAMES))), ('forge', 'copper'), 8); s.mirror()
    q = s.hull('trunk'); u, v = grid(0, 1, s.n(14), s.n(26)); a = mix(48, 132, u); z = mix(148.6 - 2.2 * np.abs(u * 2 - 1) ** 2, 134.6 + 1.6 * np.abs(u * 2 - 1), v); G = q.on(z, a, 0); R = s.me.ride(G); s.plate(q, z, a, .3 + .4 * np.exp(-((a - 90) / 6) ** 2), R, 'iron', .3, heat=.7 * smooth(.5, 1, v) + .3 * smooth(.25, 0, v), r=.3)  # a back plate above the cuirass
    for b in (56, 72, 108, 124): s.m.rivet(q.on(146., b, .62), q.out(np.float64(b)), s.me.ride(q.on(146., b, 0.)[None])[0], 'copper')
    for b in (66, 114): z = np.linspace(137, 145, s.n(8)); P = q.on(z, b, .66); s.rim(P, s.me.ride(P), ('forge', 'steel'), .3)

# ---------------------------------------------------------------- arms
def bull_gauntlets(s):
    """A bell cuff, a run of bellows at the wrist and hooves for knuckles, from what the Bellow Bull leaves behind."""
    h = s.hull('forearm'); W = lambda k: s.limb('forearm', np.ravel(k), ('lowerarm', 'hand')).reshape(*np.shape(k), -1); rigid = lambda k, like: np.broadcast_to(W(np.array([k]))[0], (*like.shape, len(NAMES)))
    u, v = grid(0, 1, s.n(14), s.n(26)); a = mix(-84, 84, u); k = mix(6.2, 17.2, v) + 1.2 * np.cos(np.radians(a)) * v; keel = np.exp(-(a / 10) ** 2); G = s.plate(h, k, a, .95 + .6 * keel + .5 * v ** 3, rigid(12., k), 'iron', .36, heat=.8 * smooth(.55, 1, v))
    a = mix(96, 264, u); k = mix(7, 16.8, v); s.plate(h, k, a, .55, rigid(12., k), 'leather', .32, rim=None)
    for k0 in (9, 12, 15):  # laces across the gap
        for c in (90, -90): t = np.linspace(-13, 13, 5); s.m.tube(h.on(k0 + .05 * t, c + t, 1.15), .2, rigid(12., t), ('forge', 'cord'), 5)
    u, v = grid(0, 1, s.n(9), s.n(30)); a = mix(-112, 112, u); k = mix(1.2, 7.6, v); flare = smooth(1, 0, v); G = s.plate(h, k + 1.6 * flare * smooth(70, 112, np.abs(a)), a, 1.5 + 2.1 * flare ** 1.6, rigid(3.6, k), 'iron', .36, heat=.55 * flare); mid = h.on(np.full(s.n(30), 4.6), np.linspace(-108, 108, s.n(30)), 2.2 + 2.1 * .47 ** 1.6); s.rim(mid, rigid(3.6, mid[:, 0]), ('forge', 'steel'), .34)
    u, v = grid(0, 1, s.n(4), s.n(34)); a = mix(-178, 178, u); k = mix(6.8, 10.4, v); s.weave('cuff', 'sash', h.on(k, a, .62 + 1.15 * smooth(150, 84, np.abs(a))), h.out(a), W(k), .3, trim=(0, 1, 0, 1))
    n = 6 if s.fine >= 1 else 4; rows = n * 4 + 1 if s.fine >= 1 else n * 2 + 1; u, v = grid(0, 1, rows, s.n(32)); a = mix(-180, 180, u); k = mix(16.6, 24.6, v); wave = .5 + .5 * np.cos(v * n * 2 * np.pi); G = h.on(k, a, .5 + .95 * wave); s.m.sheet(G, h.out(a), W(k), s.m.cell('leather', u, v * .8 + .1), FORGE, .25, crease=70)
    for i in range(n + 1): b = np.linspace(-180, 180, s.n(30), endpoint=False); kk = np.full(len(b), 16.6 + 8 * i / n); s.rim(h.on(kk, b, 1.62), W(kk), ('forge', 'copper' if i in (0, n) else 'steel'), .3 if i in (0, n) else .2, True)
    g = s.hull('hand'); w = only(hand_l=1); u, v = grid(0, 1, s.n(9), s.n(14)); a = mix(-62, 62, u); k = mix(-.4, 6.2, v); s.plate(g, k, a, .5 + .35 * np.exp(-(a / 14) ** 2), np.broadcast_to(w, (*k.shape, len(NAMES))), 'iron', .3, heat=.7 * v, r=.27)
    for a0 in (-42, -14, 14, 42): p = g.on(7.2, a0, .55); d = g.out(np.float64(a0)); s.m.turned(p, d + g.A * .5, [(-.5, 1.), (.35, .95), (.95, .55), (1.1, 0)], w, ('forge', 'ceramic'), 9)
    for a0, size in ((58, 1.), (-58, .8)):  # two horn stubs sweep back from the cuff, clear of the shield's bracket
        t = np.linspace(0, 1, 9 if s.fine >= 1 else 5); base = h.on(6.4, a0, 1.9); d = h.out(np.float64(a0)); P = base + d * (4.2 * np.sin(t * 1.35) * size)[:, None] - h.A * (6.2 * t ** 1.5 * size)[:, None]; s.m.tube(P, np.interp(t, (0, .2, 1), (1.25, 1.1, .12)) * size, rigid(3.6, t), ('forge', 'ceramic'), 9); s.m.turned(base - d * .6, unit(P[1] - P[0]), [(0, 1.9 * size), (.9, 1.75 * size), (1.3, 1.45 * size), (1.35, 1.2 * size)], rigid(3.6, t)[0], ('forge', 'copper'), 12)
    for b in (-70, -45, -22, 22, 45, 70): s.m.rivet(h.on(7.6, b, 1.35), h.out(np.float64(b)), rigid(12., np.zeros(1))[0], 'copper')
    s.mirror()

# ---------------------------------------------------------------- legs
def reed_gaiters(s):
    """Woven wraps under standing reeds, held by three plaits. Round the calf 0 is outward, 90 ahead, -90 behind."""
    h = s.hull('calf'); W = lambda k: s.limb('calf', np.ravel(k), ('calf', 'foot', 'thigh')).reshape(*np.shape(k), -1); u, v = grid(0, 1, s.n(20), s.n(34)); a = mix(-178, 178, u); k = mix(6, 31, v); s.weave('gaiter', 'mantle', h.on(k, a, .35), h.out(a), W(k), .28, trim=(0, 1, 0, 1))
    u, v = grid(0, 1, s.n(9), s.n(44)); a = mix(-178, 178, u); cut = .72 + .28 * np.abs(np.sin(u * np.pi * 5)); k = mix(4.6, 15, v * cut); s.weave('fold', 'mantle', h.on(k, a, .85 + 1.35 * v ** .8), h.out(a), W(k), .3, K=np.dstack([.05 * v, u]), trim=(0, 1, 0, 1)); b = np.linspace(-180, 180, 50)
    n = 28 if s.fine >= 1 else 18
    for i in range(n):
        a0 = -180 + 360 * (i + .5) / n; t = np.linspace(0, 1, 7 if s.fine >= 1 else 5); long = 33.2 - 1.8 * (i % 2); k = mix(13.4, long, t); dark = i % 4 == 2; P = h.on(k, a0, .98 + .9 * t ** 5 + .25 * (1 - t) ** 3); s.m.tube(P, np.interp(t, (0, .08, .85, 1), (.4, .68, .62, .25)) * (36 / n * .78), W(k), ('loom', 'petrol' if dark else 'rush' if i % 4 == 0 else 'ivory'), 6, flat=.6, up=h.out(np.full(len(t), a0)))
    for k0, c in ((15.8, 'ochre'), (22.6, 'ivory'), (29.4, 'ochre')): kk = np.full(50, k0); s.m.braid(h.on(kk, b, 1.45), h.out(b), W(kk), ('loom', c), .36, 3.1)
    kk = np.full(50, 5.2); s.m.braid(h.on(kk, b, 1.15), h.out(b), W(kk), [('loom', 'ivory'), ('loom', 'ochre'), ('loom', 'petrol')], .34, 3.1)
    for a0, l in ((-34, 15), (-46, 11)): t = np.linspace(0, 1, s.n(9)); k = 5.4 + t * l; P = h.on(k, a0 - 4 * t, 2.1 + 1.2 * np.sin(t * 2.2)); w = np.broadcast_to(W(np.array([8.]))[0], (len(t), len(NAMES))); s.m.tube(P, .26, w, ('loom', 'ochre'), 6, K=np.stack([.5 * t ** 1.4, t * 0], 1)); d = h.A; s.m.turned(P[-1] - d * .5, d, [(0, .4), (.3, .68), (3.2, .7), (3.9, .3), (4., 0)], w[-1], ('loom', 'rush'), 8, K=(.5, 0)); s.m.turned(P[-1] - d * .6, d, [(-.1, .36), (0, .62), (.7, .62), (.8, .36)], w[-1], ('loom', 'copper'), 8, K=(.5, 0))
    p, d, w = h.on(5.6, -38, 1.5), h.out(np.float64(-38)), W(np.array([5.6]))[0]; s.m.turned(p, d, [(0, 1.9), (.5, 1.9), (.75, 1.55), (.5, 1.3)], w, ('loom', 'copper'), 16); s.m.turned(p, d, [(.4, 1.35), (.8, .9), (.95, 0)], w, ('loom', 'enamel'), 12); s.mirror()

def furnace_greaves(s):
    h, t_ = s.hull('calf'), s.hull('thigh'); W = lambda k: s.limb('calf', np.ravel(k), ('calf', 'foot', 'thigh')).reshape(*np.shape(k), -1); rigid = lambda w, like: np.broadcast_to(w, (*like.shape, len(NAMES))); shin = W(np.array([16.]))[0]
    u, v = grid(0, 1, s.n(22), s.n(24)); a = mix(14, 166, u); k = mix(4.5, 33.5, v) + 1.8 * np.cos(np.radians(a - 90)) * (v - .5); keel = np.exp(-((a - 90) / 9) ** 2); s.plate(h, k, a, .75 + .85 * keel + 1. * smooth(.8, 1, v), rigid(shin, k), 'iron', .36, heat=.9 * smooth(.5, 1, v))
    a = mix(-24, -156, u); k = mix(7, 29.5, v) - 1.6 * np.cos(np.radians(a + 90)) * (1 - v); s.plate(h, k, a, .6 + .55 * np.exp(-((a + 90) / 9) ** 2), rigid(shin, k), 'iron', .34, heat=.9 * smooth(.5, 1, v))
    for a0 in (-66, -114): louvres(s, h, (19, 16, 13), a0, .98, [shin] * 3, 13, .36)
    for k0 in (11, 18.5, 26):  # straps and buckles at the seams
        for c in (-5, 185): uu, vv = np.meshgrid(np.linspace(c - 24, c + 24, s.n(8)), (-.9, .9)); s.plate(h, k0 + vv, uu, 1.1, rigid(shin, uu), 'leather', .26, rim=None); s.m.turned(h.on(k0, c, 1.3), h.out(np.float64(c)), [(0, 1.1), (.35, 1.05), (.4, .7), (.1, .6)], shin, ('forge', 'copper'), 4)
    for a0 in (40, 64, 116, 140): s.m.rivet(h.on(6.8, a0, 1.1), h.out(np.float64(a0)), shin)
    joint = only(thigh_twist_02_l=.25, thigh_l=.25, calf_l=.5); u, v = grid(0, 1, s.n(14), s.n(20)); a = mix(8, 172, u); k = mix(-7.5, 5.6, v); dome = np.sin(np.pi * np.clip(v, 0, 1)) ** .7; s.plate(h, k, a, .7 + 1.5 * dome * np.sin(np.pi * u) ** .6, rigid(joint, k), 'iron', .36, heat=.5 * dome * smooth(.5, 0, np.abs(u - .5)))
    u, v = grid(0, 1, s.n(9), s.n(10)); a = mix(-34, 24, u); out = np.sin(np.pi * mix(.12, .88, v)) * smooth(0, .6, u) ; k = mix(-5.2, 3.8, v); s.plate(h, k, a, .9 + 1.5 * (1 - u) * np.sin(np.pi * v), rigid(joint, k), 'steel', .32, heat=.5 * (1 - u)); p = h.on(-.8, 10, 2.4); s.m.turned(p, h.out(np.float64(10)), [(-.6, 1.6), (.4, 1.6), (.75, 1.1), (.8, 0)], joint, ('forge', 'copper'), 14)
    th = lambda k: s.limb('thigh', np.ravel(k), ('thigh',)).reshape(*np.shape(k), -1)
    for i, (k0, k1, off) in enumerate(((13.5, 23, 1.25), (21.5, 31.5, .85))): u, v = grid(0, 1, s.n(10), s.n(18)); a = mix(-66, 62, u); k = mix(k0, k1, v) + 1.4 * np.cos(np.radians(a)) * (v - .4); w = rigid(th(np.array([(k0 + k1) / 2]))[0], k); G = s.plate(t_, k, a, off + .3 * v, w, 'iron', .32, heat=.8 * smooth(.45, 1, v)); [s.m.rivet(t_.on(k0 + 1.5, b, off + .4), t_.out(np.float64(b)), w[0, 0], 'steel') for b in (-46, -16, 16, 44)]
    u, v = grid(0, 1, s.n(4), s.n(34)); a = mix(-178, 178, u); k = mix(30, 34.2, v); s.weave('garter', 'sash', t_.on(k, a, .5), t_.out(a), th(k), .3, trim=(0, 1, 0, 1))
    for a0, l, x in ((-58, 12, 0), (-70, 9, .3)): u, v = grid(0, 1, s.n(10), 4); a = a0 + (u - .5) * 17 * (1 + .25 * v); k = 32 + v * l * (1 - .14 * u); w = rigid(th(np.array([33.]))[0], k); s.weave('garter tail', 'ribbon', t_.on(np.minimum(k, 45.5), a, 1. + x + 1.2 * np.sin(v * 2)), t_.out(a), w, .24, K=np.dstack([.3 * v ** 1.3, u * .1 + x]))
    p = t_.on(32, -62, .9); s.m.turned(p, t_.out(np.float64(-62)), [(-.3, 1.3), (.5, 1.2), (.9, .7), (.95, 0)], th(np.array([32.]))[0], ('forge', 'copper'), 10); s.mirror()

# ---------------------------------------------------------------- head and back
class Skull(Hull):
    """The outline of every head and hairline in the game, by height angle and bearing. Tied hair behind is left out, and the helm stays above it."""
    def __init__(s):
        P = [sprinkle(d['P'], d['F'], .5)[0] for d in (read_fbx(ROOT / f'assets/kin/import/SKM_Kin{n}_LOD1.fbx') for n in ('Head_Broad', 'Head_Long', 'Head_Square', 'Head_Almond', 'Head_Heart', 'Hair_Crop'))]; b = load_body(); q = b['P'][b['W'][:, J['head']] > .8]; P = np.vstack([*P, q[q[:, 1] < 9]]); P = np.vstack([P, P * (-1, 1, 1)]); s.o = np.array((0, -.8, 168.)); d = P - s.o; r = np.linalg.norm(d, axis=1); el, az = np.degrees(np.arcsin(d[:, 2] / r)), np.degrees(np.arctan2(d[:, 1], d[:, 0])); s.lo, s.step, s.turn = -24, 4, 6; R = np.full((29, 60), -np.inf); i = np.round((el + 24) / 4).astype(int); m = (i >= 0) & (i < 29); np.maximum.at(R, (i[m], np.round(az[m] / 6).astype(int) % 60), r[m]); R[~np.isfinite(R)] = np.nan
        for _ in range(40): R = np.where(np.isnan(R), widest(R, 1, 1), R)
        R[-1] = R[-1].max(); s.R = blur(widest(R, 1, 1), 1, 1, True)
    def dir(s, e, a): e, a = np.broadcast_arrays(np.radians(np.asarray(e, float)), np.radians(np.asarray(a, float))); return np.stack([np.cos(e) * np.cos(a), np.cos(e) * np.sin(a), np.sin(e)], -1)
    def out(s, a): return s.dir(0., a)
    def on(s, e, a, off=0.): e, a = np.broadcast_arrays(np.asarray(e, float), np.asarray(a, float)); return s.o + s.dir(e, a) * (s.reach(e, a) + off)[..., None]
def forge_visor(s):
    """A smith's half helm with its mask tipped up, so her face and any hairstyle stay in view."""
    h = Shop._hulls.setdefault('skull', None) or Skull(); Shop._hulls['skull'] = h; w = only(head=1); edge = lambda a: 31 + 9 * np.cos(np.radians(2 * (np.asarray(a) - 90))) + 3.5 * np.sin(np.radians(a))  # height angle of the rim: high at brow and nape, low over the ears
    full = lambda like: np.broadcast_to(w, (*like.shape, len(NAMES))); u, v = grid(0, 1, s.n(13), s.n(46)); a = mix(-90, 270, u); e = mix(edge(a), 89.6, v ** .9); G = h.on(e, a, .95); K = np.dstack([.75 * smooth(.35, 0, v), u * 0]); s.m.sheet(G, h.dir(e, a), full(u), s.m.cell('iron', np.abs(u * 4 % 2 - 1) * .9 + .05, v * .9 + .05), FORGE, .34, K); b = np.linspace(-90, 270, s.n(54), endpoint=False); s.rim(h.on(edge(b), b, 1.25), full(b), r=.42, closed=True)
    for a0 in (-35, 35, 145, 215): e = np.linspace(float(edge(a0)), 80, s.n(9)); s.rim(h.on(e, a0, 1.32), full(e), ('forge', 'copper'), .32)
    for a0 in np.arange(-78, 270, 24): s.m.rivet(h.on(edge(a0) + 7, a0, 1.25), h.dir(edge(a0) + 7, a0), w, 'steel')
    # A low comb from brow to nape.
    t = np.linspace(0, 1, s.n(22)); ang = mix(52, 133, t); tall = 2.5 * np.sin(np.pi * mix(.06, .94, t)) ** .7; line = lambda off: np.stack([h.on(min(x, 180 - x), -90. if x < 90 else 90., o) for x, o in zip(ang, np.broadcast_to(off, t.shape))]); G = np.stack([line(1.), line(1. + tall * .55), line(1. + tall)], 1); uu, vv = np.meshgrid(np.linspace(0, 1, 3), t); G = G - X * .2; s.m.sheet(G, X, full(vv), s.m.cell('steel', vv, uu), FORGE, .4, np.dstack([.4 * uu, uu * 0]), rim=1.); s.rim(line(1.1 + tall), full(t), r=.42)
    # Dyed wool under the rim, knotted behind her left ear.
    u, v = grid(0, 1, 4, s.n(44)); a = mix(-90, 270, u); e = edge(a) + mix(2, -9.5, v); s.weave('brow', 'sash', h.on(e, a, .42), h.dir(e, a), full(u), .36, trim=(0, 1, 0, 1)); knot = h.on(edge(48) - 4, 48, 1.1); s.m.turned(knot, h.out(np.float64(48)), [(-.5, 1.2), (.4, 1.15), (.9, .6), (1., 0)], w, ('forge', 'copper'), 10)
    for dx, l, lag in ((.2, 13, 0.), (1.5, 9.5, .3)): u, v = grid(0, 1, s.n(11), 4); d = h.out(np.float64(48)); side = np.cross(Z, d); P = knot + d * (.5 + lag + 1.1 * np.sin(v * 2.2))[..., None] + side * ((u - .5) * 2.5 * (1 + .3 * v) + dx * v * 1.2)[..., None] - Z * (v * l * (1 - .16 * u))[..., None]; s.weave('brow tail', 'ribbon', P, d, full(u), .22, K=np.dstack([.16 * v ** 1.4, u * .1 + lag]))
    for sgn in (1, -1):  # cheek of the helm: flared plates either side of the tied hair
        u, v = grid(0, 1, s.n(8), s.n(10)); a = 90 - sgn * mix(38, 78, u); e = mix(edge(a) + 1, edge(a) - 27 + 8 * np.abs(u - .45), v); G = h.on(e, a, 1.05 + 1.5 * v ** 1.6); top = s.m.sheet(G, h.dir(e, a), full(u), s.m.cell('iron', u, v), FORGE, .32, np.dstack([.8 * smooth(.3, 1, v), v * 0])); s.round(top, full(u), r=.32); hinge = h.on(edge(0) + 4, 0. if sgn > 0 else 180., 1.1); s.m.turned(hinge, X * sgn, [(-.5, 2.3), (.5, 2.3), (.85, 1.8), (.6, 1.3), (1.05, .9), (1.15, 0)], w, ('forge', 'copper'), 20)
    # The mask, modelled over her eyes and swung up on those hinges.
    o = h.on(edge(0) + 4, 0., 0.) * (0, 1, 1); R = spin(X, -64); u, v = grid(0, 1, s.n(11), s.n(30)); a = mix(-158, -22, u); r = 11.4 + .55 * np.sin(v * np.pi) + .8 * np.exp(-((a + 90) / 12) ** 2); q = np.stack([np.cos(np.radians(a)) * r * .93, np.sin(np.radians(a)) * r, -mix(-.4, 9.6 - 3.2 * np.abs(u - .5) * 2, v)], -1); out = np.stack([np.cos(np.radians(a)), np.sin(np.radians(a)), a * 0], -1) @ R.T; G = q @ R.T + o; top = s.m.sheet(G, out, full(u), s.m.cell('iron', u, v), FORGE, .34, np.dstack([.9 * smooth(.45, 1, v), v * 0])); s.round(top, full(u), r=.36); i = int(top.shape[0] * .5); cols = slice(int(top.shape[1] * .14), int(top.shape[1] * .86) + 1); N = unit(out[i, cols]); line_ = top[i, cols] + N * .1; s.m.tube(line_, .5, full(line_[:, 0]), ('forge', 'copper'), 6, K=(0, 1), up=N, flat=.5)
    for d in (-1, 1): j = i + d * max(1, int(top.shape[0] * .13)); s.rim(top[j, cols] + N * .1, full(line_[:, 0]), ('forge', 'steel'), .36)
    for c, x in ((0, 0.), (-1, 180.)): e = np.stack([h.on(edge(0) + 4, x, 1.5), mix(h.on(edge(0) + 4, x, 1.9), top[1, c], .5), top[1, c]]); s.m.tube(e, .5, full(e[:, 0]), ('forge', 'steel'), 6)

def reed_charm(s):
    """A half sun of split reeds across her shoulder blades, over cape, coat or cuirass and inside the bow's sling."""
    h, me = s.hull('trunk'), s.me; away = lambda z: 1.75 - .5 * smooth(136, 146, z); c = 148.5
    def spot(r, f, off): f = np.radians(f); z = c - r * np.cos(f); k = h.reach(z, 90.) + 3; a = 90 - np.degrees(r * np.sin(f) / k); return z, a, off + away(z)
    def on(r, f, off): z, a, o = spot(np.asarray(r, float), np.asarray(f, float), off); return h.on(z, a, o)
    W = lambda r, f: me.ring(np.minimum(spot(np.asarray(r, float), np.asarray(f, float), 0.)[0], 149)); u, v = grid(0, 1, s.n(10), s.n(30)); f = mix(-66, 66, u); r = mix(6.5, 17 - 1.6 * np.abs(np.sin(u * np.pi * 5)), v); G = on(r, f, -.45); s.weave('charm', 'mantle', G, h.out(spot(r, f, 0.)[1]), W(r, f), .28); n = 23 if s.fine >= 1 else 15
    for i in range(n):
        f = mix(-62, 62, i / (n - 1)); t = np.linspace(0, 1, 8 if s.fine >= 1 else 5); r = mix(6.8, 20.5 - 1.6 * (i % 2) - 3. * abs(f / 62) ** 2, t); dark = i % 3 == 1; P = on(r, f, .25 + .9 * t ** 3); a = spot(r, f, 0.)[1]; s.m.tube(P, np.interp(t, (0, .1, .8, 1), (.35, .55, .74, .28)) * (23 / n) ** .6, W(r, f), ('loom', 'petrol' if dark else 'ivory'), 7, flat=.55, up=h.out(a), K=np.stack([.16 * t ** 2, t * 0], 1))
        if dark: d = unit(P[-1] - P[-2]); s.m.turned(P[-1] - d * .6, d, [(0, .36), (.3, .62), (2.6, .66), (3.2, .3), (3.3, 0)], W(r[-1:], f)[0], ('loom', 'rush'), 8, K=(.18, 0)); s.m.turned(P[-1] - d * .8, d, [(-.1, .4), (0, .6), (.7, .6), (.8, .4)], W(r[-1:], f)[0], ('loom', 'copper'), 8, K=(.18, 0))
    f = np.linspace(-66, 66, 60)
    for r, look, x in ((7.6, ('loom', 'ochre'), .75), (12.4, [('loom', 'ivory'), ('loom', 'ochre'), ('loom', 'petrol')], .85), (16.2, ('loom', 'ochre'), 1.15)): s.m.braid(on(r, f, x), h.out(spot(r, f, 0.)[1]), W(r, f), look, .33, 2.9)
    p, w = on(7.4, 0., 1.1), W(np.array([7.4]), 0.)[0]; d = h.out(np.float64(90)); s.m.turned(p, d, [(-.6, 3.1), (.4, 3.15), (.75, 2.7), (.55, 2.25)], w, ('loom', 'copper'), 26); s.m.turned(p, d, [(.2, 2.3), (.75, 1.8), (.95, 1.1), (1., .9)], w, ('loom', 'enamel'), 20); s.m.turned(p, d, [(.85, .95), (1.2, .6), (1.3, 0)], w, ('loom', 'glow'), 10)
    q = s.hull('strap')
    for sign in (1, -1):  # cords over both shoulders, meeting in a toggle below the scarf
        t = np.linspace(-150, -52, s.n(16)); P = q.on(np.interp(t, (-150, -52), (13.2, 12.4)), t, 1.15) * (sign, 1, 1); e = P[-1] - h.o; f = np.linspace(0, 1, s.n(10))[1:]; P = np.vstack([P, h.on(mix(e[2], 127., f) - 1.2 * np.sin(f * np.pi), mix(np.degrees(np.arctan2(e[1], e[0])), -90 + sign * 2, f), 1.)]); s.m.tube(P, .36, me.ride(P), ('loom', 'ochre'), 7)
    p = h.on(126.6, -90, 1.2); s.m.turned(p, h.out(np.float64(-90)), [(-.3, 1.5), (.4, 1.5), (.7, 1.1), (.5, .8), (.8, 0)], me.ring(126.6), ('loom', 'copper'), 16)
    for name, f0, l, wide, lag in (('streamer long', 15., 44, 4.6, 0.), ('streamer short', 27., 33, 3.8, .3)):  # two dyed streamers on her left, away from the quiver
        u, v = grid(0, 1, s.n(20), 5); z0, a0, _ = spot(14.5, f0, 0.); z = z0 - v * l * (1 - .1 * u); a = a0 + (.5 - u) * wide * 3.6 * (1 + .3 * v); G = s.hull('fall').on(z, a, 1.45 + lag + 1.9 * smooth(0, .5, v)); hang = smooth(.25, 1, v)[..., None]; s.weave(name, 'longTail' if l > 40 else 'shortTail', G, h.out(a), me.ring(z) * (1 - hang) + me.ring(118.) * hang, .24, K=np.dstack([.7 * v ** 1.4, lag + v * .6]))

MAKERS = dict(ForgeVisor=forge_visor, WeaverCoat=weaver_coat, WeaverEpaulettes=weaver_epaulettes, FoundryCuirass=foundry_cuirass, FoundrySpaulders=foundry_spaulders, BullGauntlets=bull_gauntlets, ReedGaiters=reed_gaiters, FurnaceGreaves=furnace_greaves, ReedCharm=reed_charm)
