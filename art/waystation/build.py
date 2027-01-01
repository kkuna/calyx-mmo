"""Builds the salvage-weaver's shade and writes one GLB. See README.md for the command.

Coordinates are the game's own: origin at the middle of the waystation floor, X away from the stair,
Y up, Z towards the low pillar, metres. They are turned into Blender's Z-up frame only when meshes are made.
"""
import json
import math
import os
import struct
import sys

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)

import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree

import textures
from kit import SCALE, V, Build, lerp, quads, spline, tint, unit

ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
args = sys.argv[sys.argv.index('--') + 1:] if '--' in sys.argv else []
OUT = os.path.abspath(args[0]) if args else os.path.join(ROOT, 'apps', 'client', 'public', 'models', 'waystation.glb')
BLEND = os.path.join(ROOT, '.artifacts', 'waystation', 'waystation.blend')

b = Build(4127)
rng, jitter = b.rng, b.jitter

# Dyes for plain yarn and cord, and how dark weathered timber has gone.
MADDER, DEEP, OCHRE = tint(0.70, 0.34, 0.25), tint(0.52, 0.24, 0.19), tint(0.82, 0.62, 0.35)
SAND, REED, CREAM = tint(0.80, 0.71, 0.55), tint(0.40, 0.48, 0.43), tint(0.86, 0.79, 0.65)
HEMP, OLD = tint(0.95), tint(0.90)

PILLAR_A, PILLAR_B = V(-2.0, 0, -1.72), V(-2.0, 0, 1.75)
MAST, EAST = V(2.18, 0, -1.8), V(2.18, 0, 1.25)
UP = V(0, 1, 0)


def pole(points, r0, r1, n=12, sides=9, color=OLD):
    path = spline(points, n)
    path[1:-1] += rng.normal(0, 0.006, (n - 2, 3))
    k = np.linspace(0, 1, n)
    b.tube('timber', path, lerp(r0, r1, k) * (1 + rng.normal(0, 0.035, n)), sides, color * jitter(0.85, 1.05), lobes=0.05)
    return path


# ---------------------------------------------------------------------------------------- the frame


def splinted_pillar(at, top, pole_top, lean, bands):
    """A pole stepped on the broken drum and gripped by four bent staves, the way a limb is set."""
    path = pole([at + V(0, top - 0.42, 0), at + V(0.02, (top + pole_top) / 2, -0.01), at + lean + V(0, pole_top, 0)], 0.078, 0.056, 12)
    for a in (0.5, 2.05, 3.75, 5.3):
        out = V(math.cos(a), 0, math.sin(a))
        low = bands[0] - 0.28 - jitter(0, 0.14)
        stave = spline([at + out * 0.405 + V(0, low, 0), at + out * 0.395 + V(0, top - 0.18, 0), at + out * 0.25 + V(0, top + 0.24, 0), at + out * 0.108 + V(0, top + 0.66 + jitter(0, 0.14), 0)], 9)
        b.tube('bench', stave, np.linspace(0.034, 0.023, 9), 6, tint(0.86) * jitter(0.8, 1.1), lobes=0.06)
    for y, color, turns in zip(bands, (HEMP, MADDER, HEMP), (6, 3, 5)):
        b.lash(at + V(0, y, 0), UP, 0.415, turns, 0.018, color, 14)
    b.lash(at + V(0, top + 0.56, 0), UP, 0.128, 8, 0.014, HEMP, 11, tail=0.22)
    b.lash(at + V(0, top + 0.71, 0), UP, 0.122, 3, 0.014, MADDER, 11)
    return path


def saddle(at, pole_top, lean, brace):
    """Mast foot on the high wall: two cheeks clamp the stone, a knee brace runs along its top."""
    path = pole([at + V(0, 2.44, 0), at + V(0.015, 3.8, 0.01), at + lean + V(0, pole_top, 0)], 0.085, 0.058, 13)
    for x, outward in ((1.868, V(-1, 0, 0)), (2.535, V(1, 0, 0))):
        for dz in (-0.14, 0.14):
            b.board('timber', V(x, 1.92, at[2] + dz), V(x, 2.93, at[2] + dz * 0.9), outward, 0.12, 0.045, OLD, 0.008, rough=0.003)
    for y in (2.10, 2.72):
        for x in (1.828, 2.575):
            b.board('bench', V(x, y, at[2] - 0.29), V(x, y + jitter(-0.02, 0.02), at[2] + 0.29), V(1 if x > 2 else -1, 0, 0), 0.07, 0.035, tint(0.8), 0.007)
            for dz in (-0.14, 0.14):
                b.lathe('iron', V(x + (0.018 if x > 2 else -0.018), y, at[2] + dz), V(1 if x > 2 else -1, 0, 0), [(0.02, 0), (0.016, 0.012), (0.0, 0.016)], 6)
    for dz in (-0.235, 0.235):
        b.rope(V(1.84, 2.72, at[2] + dz), V(2.565, 2.72, at[2] + dz), -0.01, 0.014, 4, color=HEMP)
    b.lash(at + V(0, 2.84, 0), UP, 0.087, 6, 0.014, HEMP, 10)
    b.tube('timber', spline([at + V(0, 2.50, brace), at + V(0, 2.95, brace * 0.62), at + V(0.01, 3.52, brace * 0.12)], 7), np.linspace(0.05, 0.036, 7), 7, OLD, lobes=0.06)
    b.lash(at + V(0.01, 3.42, brace * 0.06), UP, 0.096, 6, 0.013, MADDER, 10, tail=0.16)
    return path


splinted_pillar(PILLAR_A, 2.70, 4.98, V(-0.05, 0, -0.03), (1.82, 2.12, 2.40))
splinted_pillar(PILLAR_B, 1.05, 4.52, V(-0.10, 0, 0.06), (0.36, 0.62, 0.84))
saddle(MAST, 5.06, V(0, 0, 0), 0.62)
saddle(EAST, 5.62, V(0.03, 0, 0.07), -0.58)

# Pole heads: a copper ferrule keeps rain out of the end grain. The low pole, first seen from the
# trail, also carries the valley's broken ring.
def ferrule(at, r):
    b.lathe('copper', at, UP, [(r * 1.12, -0.13), (r * 1.16, -0.12), (r * 1.06, -0.03), (r * 0.7, 0.02), (0, 0.045)], 9, tint(0.9), crease=50)


ferrule(PILLAR_A + V(-0.05, 4.98, -0.03), 0.056)
ferrule(EAST + V(0.03, 5.62, 0.07), 0.058)
head = PILLAR_B + V(-0.10, 4.52, 0.06)
ferrule(head, 0.056)
face, sweep = unit(V(0.55, 0, 0.83)), head + UP * 0.20
for a0, a1 in ((-1.35, 0.95), (1.42, 4.60)):
    a = np.linspace(a0, a1, 12 if a1 > 2 else 9)
    ring = np.stack([sweep + face * math.cos(x) * 0.148 + UP * math.sin(x) * 0.148 for x in a])
    b.tube('copper', ring, 0.021 * np.where((np.arange(len(a)) % (len(a) - 1)) == 0, 0.7, 1), 7, tint(0.95))
b.ball('ceramic', sweep, 0.034, tint(0.95), 8, 6, 1.9, axis=UP + face * 0.45)
b.tube('iron', [sweep - UP * 0.15, sweep - UP * 0.055], 0.010, 5)

NORTH = [V(-2.62, 4.55, -1.86), V(-0.3, 4.97, -1.93), V(2.72, 5.36, -1.93)]
RIDGE = [V(2.27, 5.20, -2.32), V(2.29, 5.20, -0.3), V(2.28, 5.38, 1.86)]
north = pole(NORTH, 0.060, 0.043, 18)
ridge = pole(RIDGE, 0.056, 0.042, 14)
b.lash(V(-2.03, 4.66, -1.81), V(1, 0.1, 0), 0.085, 5, 0.014, HEMP, 9, tail=0.3, cross=0.06)
b.lash(V(2.24, 5.02, -1.86), UP, 0.105, 7, 0.014, HEMP, 9, cross=0.05)
b.lash(V(2.24, 5.33, 1.30), V(0, 0, 1), 0.10, 6, 0.014, MADDER, 9, tail=0.24, cross=0.05)
b.lash(north[0] + unit(north[1] - north[0]) * 0.09, north[1] - north[0], 0.062, 6, 0.011, MADDER, 8)
b.lash(ridge[-1] - unit(ridge[-1] - ridge[-2]) * 0.09, ridge[-1] - ridge[-2], 0.046, 6, 0.011, MADDER, 8)


# --------------------------------------------------------------------------------- salvaged spools


def flange(centre, axis, r, thick, teeth=18, strip='ceramic', hole=0.3, color=1.0, bolts=True):
    """Machine reel cheek: shallow drive teeth round a dished plate."""
    def lobes(a):
        f = a / (2 * math.pi) * teeth % 1
        return 1.0 if f < 0.56 else 0.925
    rows = [(hole * r, thick * 0.7), (r * 0.52, thick * 0.7), (r * 0.58, thick * 0.35), (r * 0.86, thick * 0.35), (r * 0.90, thick), (r * 0.985, thick), (r, thick * 0.7), (r, -thick * 0.7), (r * 0.985, -thick), (hole * r, -thick)]
    vs = [0.1, 0.34, 0.4, 0.62, 0.7, 0.9, 0.97, 0.97, 0.9, 0.1]
    axis = unit(V(*axis))
    b.lathe(strip, centre, axis, rows[::-1], teeth * 2, color, lobes=None if teeth < 9 else lobes, crease=32, vs=vs[::-1], turns=3)
    for k in range(5 if bolts else 0):
        a = k / 5 * 6.283 + 0.3
        s = unit(np.cross(axis, UP if abs(axis[1]) < 0.9 else V(1, 0, 0)))
        o = (math.cos(a) * s + math.sin(a) * np.cross(axis, s)) * r * 0.42
        b.lathe('copper', centre + o + axis * thick * 0.7, axis, [(r * 0.06, 0), (r * 0.06, 0.012), (r * 0.035, 0.018), (0, 0.018)], 6, color)


def spool(centre, axis, r, wide, wound, teeth=18, bolts=True):
    axis, centre = unit(V(*axis)), V(*centre)
    flange(centre + axis * wide / 2, axis, r, 0.022, teeth, bolts=bolts)
    flange(centre - axis * wide / 2, -axis, r, 0.022, teeth, bolts=bolts)
    n = max(2, round(wide / 0.075))
    rows, vs = [], []
    for i in range(n):  # mirrored repeats keep the turns continuous across the strip
        for f in (0, 1):
            rows.append((wound * (1 + (0.02 * math.sin(i * 2.4 + f * 2.1))), (-0.5 + (i + f) / n) * (wide - 0.04)))
            vs.append((i + f) % 2)
    b.lathe('winding', centre, axis, rows, 22, vs=vs, turns=4)
    b.lathe('iron', centre, axis, [(r * 0.30, -wide / 2 - 0.05), (r * 0.30, -wide / 2), (r * 0.30, wide / 2), (r * 0.30, wide / 2 + 0.05)], 12, caps=(True, True))


# Mast crown: a Reedbinder's spool carried in its own paired tines. The shade hangs from it.
crown = V(2.18, 5.42, -1.8)
turn = unit(V(0.52, 0, 1))
for side in (-1, 1):
    o = turn * side
    b.tube('copper', spline([crown + o * 0.03 - UP * 0.56, crown + o * 0.16 - UP * 0.42, crown + o * 0.215 - UP * 0.08, crown + o * 0.20 + UP * 0.18, crown + o * 0.10 + UP * 0.36], 11), np.linspace(0.036, 0.011, 11), 7, tint(0.85))
    b.lathe('iron', crown + o * 0.17, o, [(0.05, 0), (0.05, 0.075), (0.03, 0.09), (0, 0.09)], 8)
b.lash(crown - UP * 0.50, UP, 0.072, 6, 0.013, MADDER, 9)
spool(crown, turn, 0.235, 0.25, 0.165, 14, bolts=False)


# ------------------------------------------------------------------------------------- the canopy

GORES, FINE = 7, 12
TIE_B, TIE_A, TIE_D = V(-1.84, 4.03, 1.60), V(-1.76, 4.52, -1.68), V(2.13, 5.19, 1.02)
CORNER_B = 4  # the seam that runs to the low pillar


def beam_at(points, axis, value):
    path = spline(points, 60)
    return np.array([np.interp(value, path[:, axis], path[:, k]) for k in range(3)])


def canopy_net(clear=4.42):
    """Tension net solved by force density: every seam and hem finds the line a stretched cloth would take."""
    ns, nr = GORES * FINE, 30
    fixed = {}
    for i in range(ns + 1):
        a = (i / ns) * math.pi / 2
        fixed[i, 0] = MAST + V(-math.sin(a) * 0.15, 5.10, math.cos(a) * 0.15)
    for j in range(1, nr + 1):
        f = j / nr
        scallop = abs(math.sin(f * math.pi * 7))
        east = lerp(fixed[0, 0], TIE_D, f)
        fixed[0, j] = east + V(-0.045 * scallop, -0.02 * scallop, 0)
        side = lerp(fixed[ns, 0], TIE_A, f)
        side[1] = lerp(side[1], beam_at(NORTH, 0, side[0])[1] - 0.17, math.sin(f * math.pi) * 0.9)
        scallop = abs(math.sin(f * math.pi * 9))
        fixed[ns, j] = side + V(0, -0.02 * scallop, 0.05 * scallop)
    fixed[CORNER_B * FINE, nr] = TIE_B
    free = {n: k for k, n in enumerate((i, j) for i in range(ns + 1) for j in range(nr + 1) if (i, j) not in fixed)}
    size = len(free)
    a, rhs = np.zeros((size, size)), np.zeros((size, 3))

    def link(p, q, force):
        for m, o in ((p, q), (q, p)):
            if m in free:
                a[free[m], free[m]] += force
                if o in free:
                    a[free[m], free[o]] -= force
                else:
                    rhs[free[m]] += force * fixed[o]

    for i in range(ns + 1):
        for j in range(nr + 1):
            if j < nr:
                link((i, j), (i, j + 1), 5.0 if i % FINE == 0 else 1.0)
            if i < ns:
                link((i, j), (i + 1, j), 150.0 if j == nr else 0.9 + 1.2 * (j / nr))
    base = np.linalg.solve(a, rhs)
    weight = np.linalg.solve(a, np.array([(0.15 + j / nr) for (_, j) in free])[:, None])[:, 0]
    middle = np.argmin(np.linalg.norm(base[:, [0, 2]], axis=1))
    load = (base[middle, 1] - clear) / weight[middle]
    base[:, 1] -= weight * load
    net = np.zeros((ns + 1, nr + 1, 3))
    for n, k in free.items():
        net[n] = base[k]
    for n, p in fixed.items():
        net[n] = p
    return net


net = canopy_net()


def relax_folds(net):
    """Cloth is not a soap film: gores belly between their seams and crease towards whatever holds them."""
    ns, nr = net.shape[0] - 1, net.shape[1] - 1
    normal = unit(np.cross(np.gradient(net, axis=1), np.gradient(net, axis=0)))
    normal *= np.sign(normal[..., 1:2])
    s = np.arange(ns + 1)[:, None] / FINE
    t = np.arange(nr + 1)[None] / nr
    f = s % 1
    move = -0.045 * np.sin(np.pi * f) * np.sin(np.pi * np.clip(t * 0.9, 0, 1)) ** 0.7
    move = move + 0.010 * np.sin(f * 4 * np.pi + np.floor(s) * 1.7) * (1 - t) ** 1.2 * np.minimum(1, t * 5)
    move = move + 0.030 * np.sin(s * 2 * np.pi * 1.5 + 0.8) * t ** 9
    for tie, reach in ((TIE_A, 1.0), (TIE_B, 1.15), (TIE_D, 0.9)):
        d = net - tie
        r = np.linalg.norm(d, axis=-1)
        angle = np.arctan2(d[..., 2], d[..., 0])
        move = move + 0.022 * np.cos(angle * 15) * np.exp(-(r / reach) ** 2 * 2.4) * np.minimum(1, r * 5)
    hold = np.minimum(1, np.minimum(s, GORES - s) * 3)
    return net + normal * (move * hold)[..., None]


net = relax_folds(net)
arc = np.concatenate([np.zeros((len(net), 1)), np.cumsum(np.linalg.norm(np.diff(net, axis=1), axis=2), axis=1)], axis=1)


def line(i, t):
    """Point a fraction t along net line i, measured on the cloth."""
    return np.stack([np.interp(np.asarray(t) * arc[i, -1], arc[i], net[i, :, k]) for k in range(3)], -1)


def surf(s, t):
    s = float(np.clip(s, 0, GORES)) * FINE
    i = min(int(s), len(net) - 2)
    return lerp(line(i, t), line(i + 1, t), s - i)


def length(s):
    return float(np.interp(s * FINE, np.arange(len(net)), arc[:, -1]))


hem = net[:, -1]
GORE_CLOTH = ['ochre', 'madder', 'sand', 'madder', 'ochre', 'madder', 'sand']
FADE = [0.95, 0.90, 0.97, 0.82, 0.90, 0.96, 0.88]
stain = {k: rng.uniform(0, 6.28, 6) for k in range(GORES)}


def weather(s, d, whole):
    """Dust under the crown, water marks rising from the hem, a slow bleach between."""
    g = np.minimum(np.floor(s), GORES - 1)
    wave = np.sin(s * 5.3 + 1.1) * 0.5 + np.sin(s * 11.7 + d * 2.1) * 0.5
    tone = 1 - 0.38 * np.exp(-d / 0.42) - 0.10 * np.exp(-((whole - d - 0.42 - wave * 0.07) / 0.05) ** 2) - 0.07 * (np.sin(d * 3.1 + s * 2.2) * 0.5 + 0.5)
    return tone * np.take(FADE, g.astype(int))


for g in range(GORES):
    ss = g + np.arange(FINE + 1) / FINE
    lines = [g * FINE + k for k in range(FINE + 1)]
    across = np.arange(FINE + 1) / FINE
    whole = np.array([arc[i, -1] for i in lines])
    cuts = np.concatenate([np.linspace(0, 1, 22)])
    drift = jitter(0, 1)
    warm = np.array([1, jitter(0.95, 1.0), jitter(0.9, 1.0)])

    def panel(strip, d, u, v):
        pos = np.stack([line(i, d[:, k] / whole[k]) for k, i in enumerate(lines)], 1)
        color = weather(ss[None] + 0 * d, d, whole[None])[..., None] * warm
        b.sheet(strip, pos, u, v, color, ao='none')

    field = cuts[:, None] * (whole - 0.30)
    panel(GORE_CLOTH[g], field, field / 2.3 + drift, across[None])
    for strip, inner, outer, rows in (('teeth', 0.30, 0.215, 2), ('border', 0.215, 0.0, 3)):
        k = np.linspace(0, 1, rows)[:, None]
        panel(strip, whole - lerp(inner, outer, k), (g + across)[None] * (1 if strip == 'border' else 1), k if strip == 'border' else 1 - k)


def on_cloth(strip, points, lift, u, v, color):
    """Lay a patch or tape on both faces of the cloth."""
    normal = unit(np.cross(np.gradient(points, axis=1), np.gradient(points, axis=0)))
    normal *= np.sign(normal[..., 1:2])
    b.sheet(strip, points + normal * lift, u, v, color, ao='none')
    b.sheet(strip, points - normal * lift, u, v, color, ao='none')


for s in range(GORES + 1):
    t = np.linspace(0.02, 1, 21)
    mid = surf(s, t)
    e = 0.06
    side = surf(s + e, t) - surf(s - e, t)
    wide = np.linalg.norm(side, axis=1, keepdims=True) / (2 * e if 0 < s < GORES else e)
    half = np.minimum(0.046, wide * 0.36)
    side = unit(side)
    points = np.stack([mid - side * half, mid, mid + side * half], 1)
    d = t * length(s)
    on_cloth('stitch', points, 0.009, d[:, None] / 1.35, np.array([0, 0.5, 1])[None], weather(s + 0 * d, d, length(s))[:, None, None] * tint(0.96))

# Mends: whatever was on the shelf, squared up by eye.
for s, t, w, h, strip, skew in ((1.42, 0.50, 0.46, 0.17, 'sand', 0.05), (3.55, 0.69, 0.40, 0.13, 'reed', -0.04), (4.38, 0.42, 0.42, 0.13, 'madder', 0.03), (5.5, 0.62, 0.34, 0.16, 'ochre', -0.05), (2.62, 0.80, 0.3, 0.1, 'reed', 0.02)):
    a = np.linspace(-0.5, 0.5, 6)
    points = np.array([[surf(s + v * w + u * skew, t + u * h + v * skew * 0.5) for v in a] for u in a])
    on_cloth(strip, points, 0.007, (a[:, None] + 0.5) * 0.24 + jitter(0, 1), (a[None] + 0.5), tint(0.93))

b.tube('rope', hem, 0.017, 5, HEMP, caps=False, scale=0.55)

# Cut pennons under the hem, no two lengths alike, each weighted with a punched copper disc.
PENNON = ['reed', 'ochre', 'madder', 'sand', 'madder', 'reed', 'ochre']
order, lowest = 0, 9.0
for g in range(GORES):
    for k in range(3):
        f0, f1 = (k + 0.06) / 3, (k + 0.94) / 3
        drop = (0.47 if k == 1 else 0.36) * jitter(0.88, 1.12)
        down = np.array([0, 0.3, 0.62, 0.86, 1.0])
        width = np.array([1, 0.96, 0.78, 0.44, 0.04])
        curl = jitter(-0.05, 0.05)
        rows = []
        for y, w in zip(down, width):
            f = 0.5 + (np.linspace(0, 1, 4) - 0.5) * w
            p = np.array([surf(g + lerp(f0, f1, x), 1.0) for x in f])
            out = unit(V(*(p[-1] - p[0]))) if w > 0.1 else V(0, 0, 0)
            away = np.cross(UP, out)
            p = p - UP * (0.012 + y * drop) + away * (curl * y * y + 0.014 * math.sin(y * 4 + order) * y)
            rows.append(p)
        strip = PENNON[order % len(PENNON)]
        tone = lerp(1.0, 0.82, down)[:, None, None] * jitter(0.82, 1.0)
        b.sheet(strip, np.array(rows), down[:, None] * drop / 2.3 + (0.11 if order % 2 else 0.62), lerp(0.5, np.linspace(0, 1, 4)[None], width[:, None]) * 0.9 + 0.05, tone, ao='none')
        tip = rows[-1].mean(0)
        lowest = min(lowest, tip[1] - 0.04)
        b.lathe('copper', tip - UP * 0.016, unit(rows[0][-1] - rows[0][0])[[2, 1, 0]] * V(-1, 0, 1), [(0, -0.005), (0.023, 0), (0, 0.005)], 7, ao='none')
        order += 1
for s in range(GORES + 1):
    long = jitter(0.34, 0.42)
    lowest = min(lowest, surf(s, 1.0)[1] - 0.01 - long)
    b.tassel(surf(s, 1.0) - UP * 0.01, long, (MADDER, OCHRE, CREAM, REED)[s % 4], 0.042)

# Laces over both beams, drawn one hole at a time.
for points, axis, s, holes in ((RIDGE, 2, 0, 15), (NORTH, 0, GORES, 19)):
    eyes = [surf(s, (k + 0.5) / holes) for k in range(holes)]
    for k, eye in enumerate(eyes):
        over = beam_at(points, axis, eye[axis] + (0.05 if k % 2 else -0.05))
        away = unit(V(over[0] - eye[0], 0, over[2] - eye[2]))
        loop = spline([eye - UP * 0.012, lerp(eye, over, 0.5) - UP * 0.03 + away * 0.01, over + away * 0.058, over + UP * 0.060, over - away * 0.056 + UP * 0.01, eye + UP * 0.014], 8)
        b.tube('rope', loop, 0.0095, 3, CREAM if k % 5 else MADDER, caps=False, scale=0.4, ao='none')

# Corner ties: a leather boss takes the strain, then three turns of rope and a proper knot.
for tie, anchor, s in ((TIE_A, PILLAR_A + V(-0.045, 4.55, -0.03), GORES), (TIE_B, PILLAR_B + V(-0.085, 4.13, 0.05), CORNER_B), (TIE_D, EAST + V(0.02, 5.22, 0.05), 0)):
    inward = unit(surf(np.clip(s, 0.5, GORES - 0.5) if s != CORNER_B else s, 0.82) - tie)
    across = unit(np.cross(inward, UP))
    normal = np.cross(across, inward)
    for face in (-1, 1):
        reach = np.array([-0.05, 0.05, 0.16, 0.27])
        wide = np.array([0.055, 0.095, 0.085, 0.015])
        p = np.array([[tie + inward * r + across * w * x + normal * face * 0.022 for x in (-1, 0, 1)] for r, w in zip(reach, wide)])
        uv = b.uv('leather', np.broadcast_to(reach[:, None] * 1.3, (4, 3)), np.broadcast_to(np.array([0, 0.5, 1.0]), (4, 3)))
        faces = quads(4, 3)
        b.add('leather', p.reshape(-1, 3), faces if face * normal.dot(np.cross(across, inward)) < 0 else faces[:, ::-1], uv.reshape(-1, 2), tint(0.95), 60, 'none')
    b.lathe('copper', tie, normal, [(0.020, -0.031), (0.040, -0.031), (0.040, 0.031), (0.020, 0.031)], 10, ao='none')
    for off in (-0.03, 0.0, 0.03):
        b.rope(tie - across * off * 0.4, anchor + UP * off * 1.2 - across * off, 0.004, 0.0125, 3)
    b.lash(anchor, UP, 0.064, 6, 0.0135, HEMP, 9, tail=0.34)

# Spare cloth falls from two corners and is tied back to its pole, to be let down when the weather turns.
def drape(at, high, low, waist, strip, r, turn):
    rows, m = 15, 25
    k, a = np.linspace(0, 1, rows), np.linspace(0, 2 * math.pi, m)
    y = lerp(high, low, k)
    size = np.interp(y, [low, lerp(low, waist, 0.55), waist, lerp(waist, high, 0.35), lerp(waist, high, 0.8), high], [0.98, 0.84, 0.56, 0.80, 0.70, 0.34]) * r
    pleat = np.array([1 + 0.30 * np.sin(a * 6 + t * 1.6 + turn) * (0.45 + 0.55 * min(1, s / r)) + 0.10 * np.sin(a * 3 - t * 2) for t, s in zip(k, size)])
    hang = np.array([[1 + 0.035 * math.sin(x * 3 + turn) * t for x in a] for t in k])
    pos = np.stack([at[0] + np.cos(a) * size[:, None] * pleat, high - (high - y[:, None]) * hang, at[2] - np.sin(a) * size[:, None] * pleat], -1)
    shade = np.clip(0.72 + 0.34 * (pleat - 0.72) / 0.56, 0.6, 1)[..., None]
    fold = np.abs((np.arange(m) / 6 + 0.3) % 2 - 1)
    b.sheet(strip, pos[:13], (high - y[:13, None]) / 2.3 + 0.35, fold[None], shade[:13])
    b.sheet('border', pos[12:], np.linspace(0, 2, m)[None], np.linspace(0, 1, 3)[:, None], shade[12:])
    b.lash(V(at[0], waist, at[2]), UP, r * 0.60, 5, 0.013, HEMP, 10, tail=0.26)


drape(PILLAR_B + V(0.07, 0, -0.10), 4.02, 1.86, 2.34, 'madder', 0.175, 0.4)
drape(EAST + V(-0.10, 0, -0.06), 5.16, 3.22, 3.66, 'ochre', 0.155, 2.0)

# Backstays on the two west poles lean against the pull of the cloth, tied off on their own pillars.
for top, foot in ((PILLAR_A + V(-0.05, 4.44, -0.03), PILLAR_A + V(-0.43, 2.14, -0.02)), (PILLAR_B + V(-0.09, 4.00, 0.05), PILLAR_B + V(-0.40, 0.66, 0.16))):
    b.rope(top, foot, 0.03, 0.013, 8)
    b.lash(lerp(top, foot, 0.86), foot - top, 0.014, 7, 0.011, MADDER, 7)

# Bare wire runs from the crown down onto the seams it pays for.
for s in (1, 3, 5, 6):
    b.rope(crown - UP * 0.16 + unit(surf(s, 0.3) - crown) * V(0.16, 0, 0.16), surf(s, 0.17) + UP * 0.012, 0.02, 0.007, 5, 4, strip='copper')


# -------------------------------------------------------------------------- hung goods on the frame


def skein(top, drop, color, axis=(0, 0, 1), r=0.030, wide=0.050):
    """A hank of dyed yarn doubled over a peg, tied once at the waist."""
    axis = V(*axis)
    top = V(*top)
    n = 14
    a = np.linspace(0, 2 * math.pi, n)
    spread = np.where(np.cos(a) > 0, 0.55, 1.15) * np.sin(a)
    path = top + axis * (spread * wide)[:, None] - UP * ((1 - np.cos(a)) / 2 * drop)[:, None]
    thick = r * (1 + 0.28 * (1 - np.cos(a)) / 2)
    b.tube('yarn', path, thick, 6, color * jitter(0.9, 1.05), caps=False, scale=0.5)
    b.lathe('yarn', top - UP * drop * 0.30, UP, [(wide * 0.92 + r * 0.35, -0.014), (wide * 0.98 + r * 0.35, 0), (wide * 0.92 + r * 0.35, 0.014)], 8, CREAM)


def reel(centre, axis, r, wide, strip, color=1.0, flange_color=1.0):
    """Small hand-turned reel, wound with wire or yarn."""
    centre, axis = V(*centre), unit(V(*axis))
    h, t = wide / 2, 0.012
    b.lathe('bench', centre, axis, [(0, -h - t), (r, -h - t), (r, -h), (r * 0.5, -h)], 12, flange_color, crease=30)
    b.lathe('bench', centre, axis, [(r * 0.5, h), (r, h), (r, h + t), (0, h + t)], 12, flange_color, crease=30)
    b.lathe(strip, centre, axis, [(r * 0.74, -h), (r * 0.84, -h * 0.4), (r * 0.84, h * 0.4), (r * 0.74, h)], 12, color)


# Drying arm over the stair head; the hanks end above anyone's reach.
arm = PILLAR_A + V(0.02, 3.98, 0.0)
pole([arm + V(0, 0, -0.16), arm + V(0.03, 0.03, 0.32), arm + V(0.02, 0.09, 0.86)], 0.032, 0.023, 7, 7)
b.lash(arm, V(0.2, 1, 0.3), 0.075, 6, 0.012, HEMP, 9, cross=0.04)
b.rope(PILLAR_A + V(-0.02, 4.38, 0), arm + V(0.02, 0.10, 0.74), 0.01, 0.010, 4)
for dz, drop, color in ((0.26, 0.66, MADDER), (0.42, 0.74, OCHRE), (0.58, 0.60, REED), (0.74, 0.70, CREAM)):
    skein(arm + V(0.03, 0.06 + dz * 0.05, dz), drop, color, (1, 0, 0.25))

# The maker's sign: a finished length bound round the tall pillar, facing the stair.
k = np.linspace(0, 1, 15)
a = np.linspace(-0.62, 0.62, 9) + 2.13
rows = []
for t in k:
    point = 0.20 * np.abs(np.linspace(-1, 1, 9)) * max(0, t - 0.45) / 0.55  # cut to a point below the ring
    r = 0.458 + 0.012 * np.sin(a * 9 + t * 2) * t
    rows.append(np.stack([PILLAR_A[0] + np.cos(a) * r, 2.34 - 1.62 * (t - point), PILLAR_A[2] + np.sin(a) * r], -1))
b.sheet('sign', np.array(rows), k[:, None] * 0.535, np.linspace(0, 1, 9)[None], lerp(1.0, 0.84, k)[:, None, None])
low = np.array(rows)[-1]
for i in range(0, 9, 2):
    b.tassel(low[i], 0.17, (MADDER, OCHRE)[i // 2 % 2], 0.02, cap=False)
rod = np.array([PILLAR_A + V(math.cos(x) * 0.468, 2.345, math.sin(x) * 0.468) for x in np.linspace(1.42, 2.84, 11)])
b.tube('copper', rod, 0.016, 6)
b.lash(PILLAR_A + V(0, 2.40, 0), UP, 0.44, 2, 0.013, HEMP, 18)


# ------------------------------------------------------------------------------------ the workbench

TOP = 0.86
for i, (x0, x1) in enumerate(((1.105, 1.36), (1.372, 1.64), (1.652, 1.89))):
    b.board('bench', V((x0 + x1) / 2, TOP - 0.03, -1.31 + jitter(0, 0.03)), V((x0 + x1) / 2, TOP - 0.03, 0.055 - jitter(0, 0.03)), UP, x1 - x0, 0.06, tint(0.95) * jitter(0.85, 1.05), 0.010, rough=0.002, segments=4)
for z in (-1.14, -0.10):
    for x, splay in ((1.20, -0.045), (1.79, 0.045)):
        b.board('timber', V(x + splay, 0, z), V(x, TOP - 0.06, z), V(0, 0, 1), 0.10, 0.09, OLD, 0.012, rough=0.004, segments=3)
    b.board('timber', V(1.15, 0.27, z), V(1.84, 0.27, z), UP, 0.06, 0.07, OLD, 0.008)
    b.lash(V(1.185, 0.28, z), UP, 0.068, 4, 0.012, HEMP, 9)
b.board('carved', V(1.145, TOP - 0.105, -1.27), V(1.145, TOP - 0.105, 0.03), V(-1, 0, 0), 0.085, 0.035, tint(0.98), 0.006, segments=2, v=1)
for x in (1.28, 1.44, 1.60, 1.76):
    b.board('timber', V(x, 0.32, -1.25), V(x, 0.32, 0.0), UP, 0.135, 0.026, OLD * jitter(0.8, 1.05), 0.006, rough=0.003)


def basket(centre, r, h, color=1.0, flare=1.22):
    centre = V(*centre)
    rows = [(r * 0.86, 0), (r * 1.0, h * 0.2), (r * lerp(1, flare, 0.6), h * 0.6), (r * flare, h)]
    b.lathe('basket', centre, UP, [(0, 0.004)] + rows, 18, color, vs=[0, 0.02, 0.3, 0.68, 1], turns=2)
    b.lathe('basket', centre, UP, [(r * flare - 0.016, h), (r * 0.9, h * 0.35), (0, h * 0.30)], 18, np.asarray(color) * 0.45, vs=[1, 0.4, 0], turns=2)
    a = np.linspace(0, 2 * math.pi, 23)
    b.tube('rope', centre + np.stack([np.cos(a) * (r * flare - 0.006), np.full(23, h), np.sin(a) * (r * flare - 0.006)], -1), 0.017, 6, tint(0.72), caps=False, scale=0.4)


basket((1.45, 0.335, -0.92), 0.165, 0.20, tint(0.95))
for x, y, z, r, color in ((1.37, 0.545, -0.99, 0.078, MADDER), (1.50, 0.55, -0.96, 0.074, CREAM), (1.40, 0.56, -0.84, 0.080, OCHRE), (1.53, 0.545, -0.83, 0.070, REED), (1.45, 0.63, -0.91, 0.068, DEEP)):
    b.ball('yarn', (x, y, z), r, color, 10, 6, axis=(jitter(-1, 1), 0.4, jitter(-1, 1)))
basket((1.42, 0.335, -0.40), 0.14, 0.15, tint(0.85))
for x, z, tilt in ((1.36, -0.44, 0.6), (1.48, -0.36, -0.5), (1.45, -0.48, 0.2)):
    reel((x, 0.53, z), (tilt, 0.8, 0.3), 0.055, 0.07, 'winding')
for i in range(3):  # coils kept from the last machine, hung to drain on the floor below
    a = np.linspace(0, 2 * math.pi, 19)
    r = 0.155 - i * 0.012
    b.tube('winding', V(1.47 + i * 0.01, 0.035 + i * 0.05, -0.64) + np.stack([np.cos(a) * r, 0.006 * np.sin(a * 2), np.sin(a) * r], -1), 0.026, 7, caps=False, scale=0.3)
b.board('ceramic', V(1.34, 0.02, -1.08), V(1.62, 0.20, -1.10), V(-0.5, 1, 0.2), 0.24, 0.028, tint(0.9), 0.008, bow=0.03, segments=4)
b.board('ceramic', V(1.38, 0.04, -0.92), V(1.64, 0.10, -0.98), V(-0.2, 1, 0.1), 0.18, 0.025, tint(0.8), 0.008, bow=0.02, segments=4)


def folded(x, y, z, deep, wide, layers, strip, color, turn=0.0):
    """One continuous length laid back and forth, so the folds show at the front."""
    t, path = 0.021, []
    for i in range(layers):
        ends = (-deep / 2, deep / 2) if i % 2 == 0 else (deep / 2, -deep / 2)
        path += [(ends[0], i * t), (lerp(*ends, 0.5), i * t + 0.002), (ends[1], i * t)]
        if i < layers - 1:
            path.append((ends[1] + math.copysign(0.009, ends[1]), (i + 0.5) * t))
    path = np.array(path)
    run = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(path, axis=0), axis=1))])
    c, s = math.cos(turn), math.sin(turn)
    k = np.array([-0.5, -0.49, 0, 0.49, 0.5])
    droop = np.array([-0.008, 0, 0.002, 0, -0.008])
    pos = np.array([[V(x + c * p + s * w * wide, y + 0.006 + q + e, z - s * p + c * w * wide) for w, e in zip(k, droop)] for p, q in path])
    b.sheet(strip, pos, run[:, None] / 2.3 + jitter(0, 1), (k + 0.5)[None], color, crease=50)
    return y + layers * t


h = folded(1.44, TOP, -1.12, 0.40, 0.27, 5, 'madder', tint(0.95), 0.04)
h = folded(1.45, h, -1.12, 0.37, 0.25, 4, 'ochre', tint(0.98), -0.06)
h = folded(1.43, h, -1.115, 0.34, 0.23, 2, 'reed', tint(0.95), 0.10)
STACK_TOP = h

for x, z, r, color in ((1.30, -0.86, 0.066, MADDER), (1.47, -0.80, 0.058, OCHRE), (1.33, -0.70, 0.052, REED)):
    b.lathe('clay', V(x, TOP, z), UP, [(0, 0.002), (r * 0.55, 0), (r * 0.9, r * 0.42), (r, r * 0.92), (r * 0.92, r * 0.92), (r * 0.82, r * 0.6)], 14, tint(jitter(0.8, 0.98)), vs=[0, 0.1, 0.4, 0.8, 0.9, 1])
    b.lathe('clay', V(x, TOP, z), UP, [(r * 0.86, r * 0.62), (r * 0.5, r * 0.72), (0, r * 0.80)], 12, color, vs=[0.1, 0.5, 0.9], crease=70)

# Spring shears, a reed comb, a mallet, two shuttles: everything within one reach.
y = TOP + 0.012
bow = np.array([V(1.36 + 0.035 * math.cos(a), y, -0.37 + 0.045 * math.sin(a)) for a in np.linspace(0.45, 5.83, 11)])
b.tube('iron', bow, 0.008, 5, tint(0.9))
b.board('iron', bow[0], V(1.60, y + 0.004, -0.385), UP, 0.034, 0.006, tint(0.95), 0.002, taper=0.25)
b.board('iron', bow[-1], V(1.60, y - 0.003, -0.345), UP, 0.034, 0.006, tint(0.95), 0.002, taper=0.25)
b.board('bench', V(1.19, y + 0.004, -0.52), V(1.19, y + 0.004, -0.30), UP, 0.055, 0.022, tint(0.9), 0.006)
for i in range(9):
    z = -0.51 + i * 0.025
    b.board('ceramic', V(1.212, y + 0.004, z), V(1.285, y + 0.002, z), UP, 0.010, 0.007, tint(0.95), 0.002, taper=0.5, segments=1)
b.lathe('bench', V(1.25, y + 0.028, -0.17), V(0.25, 0, 1), [(0, -0.062), (0.036, -0.062), (0.041, -0.04), (0.041, 0.04), (0.036, 0.062), (0, 0.062)], 10, tint(0.8), crease=35)
b.tube('bench', [V(1.25, y + 0.028, -0.17), V(1.36, y + 0.02, -0.20), V(1.49, y + 0.012, -0.235)], [0.014, 0.012, 0.016], 6, tint(0.95))
for x, z, turn, color in ((1.64, -0.62, 0.3, MADDER), (1.56, -0.50, -0.2, None)):
    d = unit(V(turn, 0, 1))
    b.lathe('bench', V(x, y + 0.008, z), d, [(0, -0.13), (0.014, -0.10), (0.027, -0.045), (0.027, 0.045), (0.014, 0.10), (0, 0.13)], 8, tint(0.9), crease=60)
    b.lathe('winding' if color is None else 'yarn', V(x, y + 0.008, z), d, [(0.026, -0.052), (0.033, -0.02), (0.033, 0.02), (0.026, 0.052)], 9, 1.0 if color is None else color)
for z, strip, color, r in ((-0.03, 'yarn', OCHRE, 0.060), (-0.16, 'winding', tint(1), 0.064), (-0.30, 'yarn', REED, 0.056)):
    reel((1.77, TOP + 0.064, z), UP, r, 0.10, strip, color, tint(0.9))

# The salvage itself, up on a cradle with a guard plate still bolted to it, paying out wire to the loom.
SPOOL = V(1.50, 0.60, 0.345)
spool(SPOOL, (0, 0, 1), 0.345, 0.34, 0.265, 22)
for z in (0.095, 0.580):
    for s in (-1, 1):
        b.board('timber', SPOOL * V(1, 0, 0) + V(s * 0.35, 0.0, z), SPOOL * V(1, 0, 0) + V(-s * 0.075, 0.73, z), V(0, 0, 1), 0.075, 0.036, OLD * jitter(0.9, 1.1), 0.007, rough=0.003)
    b.lash(V(1.50, 0.645, z), V(0, 0, 1), 0.060, 4, 0.011, MADDER, 9)
for x in (1.175, 1.825):
    b.board('timber', V(x, 0.055, 0.085), V(x, 0.055, 0.592), UP, 0.07, 0.05, OLD, 0.008)
a = np.linspace(0.35, 1.75, 9) + 0.3
guard = np.array([[SPOOL + V(math.cos(t) * r, math.sin(t) * r, z) for z in (-0.13, -0.11, 0.11, 0.13)] for t, r in zip(a, np.full(9, 0.385))])
guard[:, [0, 3]] -= np.array([[math.cos(t) * 0.02, math.sin(t) * 0.02, 0] for t in a])[:, None]
b.sheet('copper', guard[::-1], a[::-1, None] * 0.4, np.array([0, 0.1, 0.9, 1])[None], tint(0.92))
inner = (guard - SPOOL) * V(0.965, 0.965, 1) + SPOOL
b.sheet('copper', inner, a[:, None] * 0.4, np.array([0, 0.1, 0.9, 1])[None], tint(0.5))


# ------------------------------------------------------------------------------------ loom and wall

LEFT, RIGHT, LOW, HIGH = -1.24, 0.06, 0.94, 2.44


def loom_x(y):
    return lerp(1.735, 1.825, (y - LOW) / (HIGH - LOW))


for z in (LEFT, RIGHT):
    b.tube('timber', spline([V(1.765, TOP, z), V(loom_x(1.7) + 0.02, 1.7, z + 0.008), V(loom_x(2.5) + 0.02, 2.60, z)], 8), np.linspace(0.038, 0.030, 8), 8, OLD, lobes=0.06)
    b.lash(V(loom_x(HIGH) + 0.01, HIGH, z), V(0, 1, 0.4), 0.052, 5, 0.012, HEMP, 9, cross=0.03)
    b.lash(V(loom_x(LOW) + 0.01, LOW + 0.03, z), V(0, 1, 0.4), 0.056, 4, 0.012, MADDER, 9, cross=0.03)
b.tube('timber', [V(loom_x(HIGH), HIGH, LEFT - 0.15), V(loom_x(HIGH), HIGH + 0.012, -0.6), V(loom_x(HIGH), HIGH, RIGHT + 0.15)], 0.036, 8, tint(0.78), lobes=0.05)
b.lathe('winding', V(loom_x(HIGH), HIGH + 0.006, (LEFT + RIGHT) / 2), V(0, 0, 1), [(0.040, -0.53), (0.043, -0.50), (0.044, -0.25), (0.042, 0), (0.045, 0.25), (0.043, 0.50), (0.040, 0.53)], 10, vs=[0, 1, 0, 1, 0, 1, 0], turns=1)
b.tube('bench', [V(loom_x(LOW), LOW, LEFT - 0.07), V(loom_x(LOW), LOW, -0.6), V(loom_x(LOW), LOW, RIGHT + 0.07)], 0.032, 8, tint(0.85))

# The piece in progress. Its upper edge climbs in steps: tapestry is woven shape by shape.
steps = np.array([1.60, 1.66, 1.63, 1.71, 1.68, 1.74, 1.79, 1.76, 1.70, 1.73, 1.66, 1.69])
zs = np.repeat(np.linspace(LEFT + 0.10, RIGHT - 0.10, 13), 2)[1:-1] + np.tile([0.002, -0.002], 12)
edge = np.repeat(steps, 2)
rows = []
for t in np.linspace(0, 1, 9):
    ys = lerp(LOW + 0.035, edge, t)
    belly = 0.012 * np.sin(np.linspace(0, math.pi, 24)) * math.sin(t * math.pi)
    rows.append(np.stack([loom_x(ys) - 0.010 - belly, ys, zs], -1))
b.sheet('tapestry', np.array(rows), (0.84 - 0.68 * (zs - zs[0]) / (zs[-1] - zs[0]))[None], 1 - (np.array(rows)[..., 1] - LOW) / 0.90, tint(0.98))
b.lathe('tapestry', V(loom_x(LOW) - 0.005, LOW, (LEFT + RIGHT) / 2), V(0, 0, 1), [(0.040, -0.55), (0.044, -0.5), (0.044, 0.5), (0.040, 0.55)], 12, tint(0.85), vs=[0.02, 0.05, 0.95, 0.98], turns=1)
warps = 46
pos, faces = [], []
for i in range(warps):
    z = lerp(LEFT + 0.11, RIGHT - 0.11, i / (warps - 1))
    y0 = np.interp(z, zs, edge) - 0.02
    shed = 0.016 if i % 2 else -0.004
    ys = [y0, 2.05, HIGH - 0.01]
    xs = [loom_x(y0) - 0.008, loom_x(2.05) - 0.008 - shed, loom_x(HIGH) - 0.034]
    base = len(pos)
    for x, yy in zip(xs, ys):
        pos += [(x, yy, z - 0.0032), (x - 0.003, yy, z), (x, yy, z + 0.0032)]
    faces += [(base + 3 * r + c, base + 3 * r + c + 1, base + 3 * r + c + 4, base + 3 * r + c + 3) for r in range(2) for c in range(2)]
pos = np.array(pos)
b.add('copper', pos, np.array(faces), b.uv('copper', pos[:, 1], 0.5 + 0 * pos[:, 1]), tint(1), 80, 'out')
b.tube('bench', [V(loom_x(2.05) - 0.028, 2.05, LEFT - 0.05), V(loom_x(2.05) - 0.032, 2.045, -0.6), V(loom_x(2.05) - 0.028, 2.05, RIGHT + 0.05)], 0.016, 7, tint(0.95))
for z in np.linspace(LEFT + 0.2, RIGHT - 0.2, 6):
    b.lathe('yarn', V(loom_x(2.05) - 0.030, 2.048, z), V(0, 0, 1), [(0.018, -0.016), (0.022, 0), (0.018, 0.016)], 7, MADDER)
b.board('ceramic', V(loom_x(1.95) - 0.030, 1.935, -0.86), V(loom_x(1.95) - 0.030, 1.925, -0.22), V(-1, 0, 0), 0.060, 0.014, tint(0.95), 0.004)
b.rope(SPOOL + V(0.10, 0.262, -0.02), V(loom_x(HIGH) - 0.03, HIGH + 0.02, RIGHT - 0.10), 0.10, 0.006, 9, 4, strip='copper')

# Peg rail: dyed hanks, a coil of line, a tool roll.
b.board('carved', V(1.855, 2.24, 0.30), V(1.855, 2.25, 1.38), V(-1, 0, 0), 0.10, 0.04, tint(0.95), 0.007, segments=2, v=1)
for i, (z, drop, color) in enumerate(((0.40, 0.66, MADDER), (0.55, 0.58, CREAM), (0.70, 0.70, OCHRE), (0.85, 0.62, REED))):
    b.tube('bench', [V(1.845, 2.24, z), V(1.745, 2.275, z)], [0.014, 0.011], 6, tint(0.9))
    skein(V(1.785, 2.262, z), drop, color, (0.25, 0, 1), 0.031, 0.044)
b.tube('bench', [V(1.845, 2.24, 1.13), V(1.72, 2.275, 1.13)], [0.016, 0.012], 6, tint(0.9))
for i in range(4):
    a = np.linspace(0, 2 * math.pi, 18)
    r, drop = 0.135 + i * 0.006 * (-1) ** i, 0.24 + 0.012 * i
    b.tube('rope', V(1.835 - i * 0.021, 2.275 - drop, 1.13) + np.stack([0.008 * np.sin(a * 2 + i), np.cos(a) * drop, np.sin(a) * r * (1 - 0.25 * np.cos(a))], -1), 0.0125, 5, HEMP * jitter(0.85, 1.05), caps=False, scale=0.5)
b.lash(V(1.79, 2.07, 1.13), UP, 0.052, 4, 0.011, MADDER, 8)

# Copper bowl lamp bracket without a flame: a hand reel hangs in it, out of the wet.
b.tube('iron', spline([V(1.87, 2.05, 1.36), V(1.74, 2.10, 1.36), V(1.70, 2.00, 1.36), V(1.72, 1.93, 1.36)], 8), 0.009, 5, tint(0.9))
reel((1.755, 1.86, 1.36), (0, 0, 1), 0.085, 0.07, 'winding', 1.0, tint(0.85))

# ------------------------------------------------------------------------------------- soft ground

# A blanket over the low parapet, where somebody sits to eat.
x = np.linspace(-0.98, -0.34, 9)
path = spline([V(0, 0.27, -1.575), V(0, 0.50, -1.580), V(0, 0.72, -1.572), V(0, 0.766, -1.62), V(0, 0.765, -1.9), V(0, 0.764, -2.10)], 15)
run = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(path, axis=0), axis=1))])
wave = lambda i: 0.008 * np.sin(x * 19 + i * 0.5) * max(0, 1 - i / 7)
pos = np.array([np.stack([x + 0.012 * math.sin(i * 0.6) + 0.06 * p[2] + 0.1, np.full(9, p[1]) + (0.02 * (x + 0.6) if i == 0 else 0), p[2] + wave(i) + 0.008], -1) for i, p in enumerate(path)])
b.sheet('sand', pos, run[:, None] / 2.3 + 0.08, np.linspace(0, 1, 9)[None], tint(0.95))
for i in range(0, 9):
    b.tassel(pos[0, i] + V(0, 0.005, 0.004), 0.085, (MADDER, SAND)[i % 2], 0.014, cap=False)

# The mat she kneels on at the loom; two corners have given up lying flat.
u, w = np.linspace(-1, 1, 11), np.linspace(-1, 1, 15)
lift = lambda p, q: 0.014 + 0.05 * max(0, (-p + q) / 2 - 0.72) ** 1.3 * 3 + 0.05 * max(0, (-p - q) / 2 - 0.80) ** 1.3 * 3 + 0.003 * math.sin(p * 5 + q * 7)
turn = 0.07
pos = np.array([[V(0.56 + 0.40 * p * math.cos(turn) + 0.72 * q * math.sin(turn), lift(p, q), -0.52 - 0.40 * p * math.sin(turn) + 0.72 * q * math.cos(turn)) for q in w] for p in u])
worn = np.array([[1 - 0.16 * math.exp(-((p - 0.35) ** 2 + (q - 0.1) ** 2) * 3) for q in w] for p in u])[..., None]
b.sheet('sign', pos, 0.548 + (w * 0.5 + 0.5)[None] * 0.452, (u * 0.5 + 0.5)[:, None], worn * tint(0.92))
for end in (0, -1):
    for p in pos[:, end]:
        d = V(math.sin(turn), 0, math.cos(turn)) * (1 if end else -1)
        b.tube('yarn', [p, p + d * 0.05 - UP * 0.004, p + d * 0.095 + V(jitter(-0.01, 0.01), -p[1] + 0.008, 0)], [0.009, 0.012, 0.007], 3, CREAM, caps=False, scale=0.4, ao='none')


# ----------------------------------------------------------------------------------------- finish


def box(x0, x1, y0, y1, z0, z1):
    p = [(x, y, z) for x in (x0, x1) for y in (y0, y1) for z in (z0, z1)]
    return p, [(0, 1, 3, 2), (4, 6, 7, 5), (0, 4, 5, 1), (2, 3, 7, 6), (0, 2, 6, 4), (1, 5, 7, 3)]


def headroom(tree):
    """Lowest thing overhead, by ray, above every place a player can stand. Poles and bench excluded."""
    found = {}
    for name, (x0, x1, z0, z1, top) in {'floor': (-1.5, 0.95, -1.5, 2.1, 0.1), 'stair': (-3.2, -2.5, -0.6, 1.6, 0.1), 'parapet': (-1.1, 1.75, -2.1, -1.66, 1.6), 'high wall': (1.95, 2.45, -1.05, 0.55, 2.55)}.items():
        hits = [tree.ray_cast(Vector((x, top, z)), Vector((0, 1, 0)))[0] for x in np.linspace(x0, x1, 40) for z in np.linspace(z0, z1, 40)]
        found[name] = round(min((h[1] for h in hits if h), default=99), 2)
    return found


def occlusion():
    """Soft contact shading against the workshop itself and the masonry it stands on."""
    verts, faces = [], []
    solids = [box(-2.5, 2.5, -1, 0, -2.2, 2.2), box(1.9, 2.5, 0, 2.5, -2.2, 1.5), box(0.1, 1.9, 0, 1.55, -2.2, -1.6), box(-1.2, 0.1, 0, 0.75, -2.2, -1.6)]
    for at, top in ((PILLAR_A, 2.6), (PILLAR_B, 0.95)):
        solids.append(box(at[0] - 0.33, at[0] + 0.33, 0, top, at[2] - 0.33, at[2] + 0.33))
    for p, f in solids:
        faces += [tuple(len(verts) + i for i in q) for q in f]
        verts += p
    for parts in b.parts.values():
        for part in parts:
            faces += [tuple(len(verts) + i for i in (q[:3] if q[3] == q[0] else q)) for q in part['faces'].tolist()]
            verts += part['pos'].tolist()
    tree = BVHTree.FromPolygons(verts, faces)
    print('HEADROOM', json.dumps(headroom(tree)))
    golden = np.arange(28) + 0.5
    z = np.sqrt(1 - golden / 28)
    phi = golden * 2.399963
    dome = np.stack([np.cos(phi) * np.sqrt(1 - z * z), np.sin(phi) * np.sqrt(1 - z * z), z], -1)
    for parts in b.parts.values():
        for part in parts:
            if part['ao'] == 'none':
                continue
            normal = np.zeros_like(part['pos'])
            np.add.at(normal, part['faces'].ravel(), part['normal'].reshape(-1, 3))
            normal = unit(normal)
            s = unit(np.cross(normal, np.where(np.abs(normal[:, 1:2]) < 0.9, UP, V(1, 0, 0))))
            t = np.cross(normal, s)
            shade = []
            for face in ((1, -1) if part['ao'] == 'both' else (1,)):
                rays = dome[None, :, :1] * s[:, None] + dome[None, :, 1:2] * t[:, None] + dome[None, :, 2:] * normal[:, None] * face
                start = part['pos'] + normal * face * 0.007
                open_ = np.ones(len(start))
                for i, origin in enumerate(start):
                    o, lost = Vector(origin), 0.0
                    for ray in rays[i]:
                        d = tree.ray_cast(o, Vector(ray), 0.7)[3]
                        if d is not None:
                            lost += 1 - d / 0.7
                    open_[i] = 1 - lost / len(dome)
                shade.append(open_)
            part['color'] *= lerp(0.38, 1.0, np.clip(np.max(shade, 0) * 1.12, 0, 1) ** 1.25)[:, None]


occlusion()


def image(name, pixels, data):
    h, w = pixels.shape[:2]
    img = bpy.data.images.new(name, w, h, alpha=False, is_data=data)
    rgba = np.ones((h, w, 4), np.float32)
    rgba[..., :3] = pixels[::-1]
    img.pixels.foreach_set(rgba.ravel())
    img.update()
    img.pack()
    return img


def halve(n):
    """Half-size normals: keeps stitches and borders in relief, drops thread-level sparkle at a distance."""
    h, w = n.shape[:2]
    n = unit(n.reshape(h // 2, 2, w // 2, 2, 3).mean((1, 3)) * 2 - 1)
    return n * 0.5 + 0.5


def material(name, sheets, double):
    mat = bpy.data.materials.new(name)
    mat.use_backface_culling = not double
    tree = mat.node_tree
    nodes, links = tree.nodes, tree.links
    shader = next(n for n in nodes if n.type == 'BSDF_PRINCIPLED')
    base = nodes.new('ShaderNodeTexImage')
    base.image = sheets['color']
    dye = nodes.new('ShaderNodeVertexColor')
    dye.layer_name = 'Color'
    mix = nodes.new('ShaderNodeMix')
    mix.data_type, mix.blend_type = 'RGBA', 'MULTIPLY'
    mix.inputs['Factor'].default_value = 1
    links.new(base.outputs['Color'], mix.inputs[6])
    links.new(dye.outputs['Color'], mix.inputs[7])
    links.new(mix.outputs[2], shader.inputs['Base Color'])
    bump = nodes.new('ShaderNodeTexImage')
    bump.image = sheets['normal']
    relief = nodes.new('ShaderNodeNormalMap')
    links.new(bump.outputs['Color'], relief.inputs['Color'])
    links.new(relief.outputs['Normal'], shader.inputs['Normal'])
    if 'orm' in sheets:
        orm = nodes.new('ShaderNodeTexImage')
        orm.image = sheets['orm']
        split = nodes.new('ShaderNodeSeparateColor')
        links.new(orm.outputs['Color'], split.inputs['Color'])
        links.new(split.outputs['Green'], shader.inputs['Roughness'])
        links.new(split.outputs['Blue'], shader.inputs['Metallic'])
    else:
        shader.inputs['Roughness'].default_value = 0.94
    return mat


def mesh(name, parts, mat):
    pos = np.concatenate([p['pos'] for p in parts])
    base = np.cumsum([0] + [len(p['pos']) for p in parts[:-1]])
    faces = np.concatenate([p['faces'] + o for p, o in zip(parts, base)])
    normal = np.concatenate([p['normal'] for p in parts]).reshape(-1, 3)
    uv = np.concatenate([p['uv'] for p in parts])
    color = np.clip(np.concatenate([p['color'] for p in parts]), 0, 1)
    tri = faces[:, 3] == faces[:, 0]
    use = np.ones(faces.size, bool)
    use[3::4] = ~tri
    me = bpy.data.meshes.new(name)
    me.from_pydata(np.stack([pos[:, 0], -pos[:, 2], pos[:, 1]], -1).tolist(), [], [q[:3] if t else q for q, t in zip(faces.tolist(), tri)])
    loops = faces.ravel()[use]
    me.uv_layers.new(name='UVMap').data.foreach_set('uv', uv[loops].astype(np.float32).ravel())
    layer = me.color_attributes.new('Color', 'FLOAT_COLOR', 'POINT')
    layer.data.foreach_set('color', np.concatenate([color, np.ones((len(color), 1))], 1).astype(np.float32).ravel())
    me.materials.append(mat)
    n = normal[use]
    # Free corner normals: the encoded kind drifts per corner and would split every smooth vertex.
    free = me.attributes.new('custom_normal', 'FLOAT_VECTOR', 'CORNER')
    free.data.foreach_set('vector', np.stack([n[:, 0], -n[:, 2], n[:, 1]], -1).astype(np.float32).ravel())
    me.update()
    ob = bpy.data.objects.new(name, me)
    bpy.context.scene.collection.objects.link(ob)
    return ob


for ob in list(bpy.data.objects):
    bpy.data.objects.remove(ob)
cloth_rgb, cloth_normal = textures.cloth_sheet()
hard_rgb, hard_normal, hard_orm = textures.hard_sheet()
cloth = material('waystation-cloth', {'color': image('cloth-color', cloth_rgb, False), 'normal': image('cloth-normal', halve(cloth_normal), True)}, True)
hard = material('waystation-hard', {'color': image('hard-color', hard_rgb, False), 'normal': image('hard-normal', hard_normal, True), 'orm': image('hard-orm', hard_orm, True)}, False)
mesh('waystation-cloth', b.parts['cloth'], cloth)
mesh('waystation-hard', b.parts['hard'], hard)

os.makedirs(os.path.dirname(OUT), exist_ok=True)
os.makedirs(os.path.dirname(BLEND), exist_ok=True)
bpy.context.preferences.filepaths.save_version = 0
bpy.ops.wm.save_as_mainfile(filepath=BLEND, compress=True)
DRAFT = OUT[:-4] + '.draft.glb'
bpy.ops.export_scene.gltf(filepath=DRAFT, export_format='GLB', export_image_format='WEBP', export_image_quality=80, export_yup=True,
                          export_animations=False, export_skins=False, export_morph=False, export_lights=False, export_cameras=False, export_extras=False)

# ------------------------------------------------------------------------------------------ report

def repack(path):
    """Shrink what the exporter writes wide: byte normals (KHR_mesh_quantization) and byte vertex colours."""
    with open(path, 'rb') as f:
        data = f.read()
    size = struct.unpack_from('<I', data, 12)[0]
    gltf, blob = json.loads(data[20:20 + size]), data[28 + size:]
    swap = {}
    for m in gltf['meshes']:
        for p in m['primitives']:
            for key in ('NORMAL', 'COLOR_0'):
                accessor = gltf['accessors'][p['attributes'][key]]
                view = gltf['bufferViews'][accessor['bufferView']]
                kind = {5126: np.float32, 5123: np.uint16}[accessor['componentType']]
                wide = {'VEC3': 3, 'VEC4': 4}[accessor['type']]
                raw = np.frombuffer(blob, kind, accessor['count'] * wide, view.get('byteOffset', 0)).reshape(-1, wide).astype(float)
                if key == 'NORMAL':
                    out = np.zeros((len(raw), 4), np.int8)
                    out[:, :3] = np.round(unit(raw) * 127)
                    accessor.update(componentType=5120, normalized=True)
                    view['byteStride'] = 4
                else:
                    out = np.full((len(raw), 4), 255, np.uint8)
                    out[:, :3] = np.round(raw[:, :3] / (65535 if kind is np.uint16 else 1) * 255)
                    accessor.update(componentType=5121, normalized=True, type='VEC4')
                accessor.pop('min', None)
                accessor.pop('max', None)
                swap[accessor['bufferView']] = out.tobytes()
    packed = b''
    for i, view in enumerate(gltf['bufferViews']):
        start = view.get('byteOffset', 0)
        chunk = swap.get(i, blob[start:start + view['byteLength']])
        view.update(byteOffset=len(packed), byteLength=len(chunk))
        packed += chunk + bytes(-len(chunk) % 4)
    gltf['buffers'][0]['byteLength'] = len(packed)
    for key in ('extensionsUsed', 'extensionsRequired'):
        gltf[key] = sorted({*gltf.get(key, []), 'KHR_mesh_quantization'})
    head = json.dumps(gltf, separators=(',', ':')).encode()
    head += b' ' * (-len(head) % 4)
    data = struct.pack('<4sIIII', b'glTF', 2, 28 + len(head) + len(packed), len(head), 0x4E4F534A) + head + struct.pack('<II', len(packed), 0x004E4942) + packed
    with open(path, 'wb') as f:
        f.write(data)
    return data, gltf


def write_canopy(path):
    """Coarse copy of the cloth for the game's camera collision."""
    grid = net[::6, ::5]
    rows = ',\n'.join('  ' + ', '.join(f'{x + 0.0:.3f}'.rstrip('0').rstrip('.') for x in row.ravel()) for row in np.round(grid, 3) + 0.0)
    with open(path, 'w', encoding='utf8', newline='\n') as f:
        f.write('// Generated by art/waystation/build.py together with waystation.glb. Do not edit by hand.\n'
                '// Regenerate with the Blender command in art/waystation/README.md.\n\n'
                '/** Points per row, from the mast out to the hem. */\n'
                f'export const CANOPY_COLUMNS = {grid.shape[1]}\n\n'
                '/** Shade cloth as rows of XYZ in waystation space: origin on the floor, Y up, metres, before the site yaw. */\n'
                f'export const CANOPY_POINTS = new Float32Array([\n{rows},\n])\n')


data, gltf = repack(DRAFT)
os.replace(DRAFT, OUT)
write_canopy(os.path.join(ROOT, 'packages', 'shared', 'src', 'waystationCanopy.ts'))

count = lambda key: sum(gltf['accessors'][p[key] if key == 'indices' else p['attributes'][key]]['count'] for m in gltf['meshes'] for p in m['primitives'])
net_y = net[..., 1]
inside = (np.abs(net[..., 0]) < 1.7) & (np.abs(net[..., 2]) < 1.5)
wall = net[..., 0] > 1.75
corners = [gltf['accessors'][p['attributes']['POSITION']] for m in gltf['meshes'] for p in m['primitives']]
report = {
    'bytes': len(data), 'draws': sum(len(m['primitives']) for m in gltf['meshes']), 'triangles': count('indices') // 3, 'vertices': count('POSITION'),
    'images': {i['name']: gltf['bufferViews'][i['bufferView']]['byteLength'] for i in gltf['images']},
    'min': np.min([c['min'] for c in corners], 0).round(3).tolist(), 'max': np.max([c['max'] for c in corners], 0).round(3).tolist(),
    'extensions': gltf.get('extensionsUsed', []), 'canopy over floor': round(float(net_y[inside].min()), 3), 'canopy over wall': round(float(net_y[wall].min()), 3),
    'lowest pennon or tassel': round(float(lowest), 3), 'bench stack top': round(STACK_TOP, 3),
}
print('WAYSTATION', json.dumps(report, indent=1))
