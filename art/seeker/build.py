"""Turns the Tripo sculpt of the Seeker into the head the game loads. See README.md for the commands.

    blender ... --python art/seeker/build.py -- shape     clean mesh, lids, lashes, texture layout  (~20 s)
    blender ... --python art/seeker/build.py -- bake      colour and relief from the full sculpt    (~40 s)
    blender ... --python art/seeker/build.py -- paint     retouching, shading and the final GLB     (~20 s)

Coordinates are the game's: metres, Y up, feet at 0, facing -Z, the character's right at +X. Blender's own
Z-up frame is only used where a Blender operator needs it.
"""
import json
import math
import os
import struct
import sys

import bpy
import numpy as np
from mathutils import Vector
from mathutils.bvhtree import BVHTree
from mathutils.kdtree import KDTree

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, '..', '..'))
RAW = os.path.join(ROOT, '.artifacts', 'seeker-head', 'raw')
WORK = os.path.join(ROOT, '.artifacts', 'seeker-head', 'work')
OUT = os.path.join(ROOT, 'apps', 'client', 'public', 'models', 'seeker-head.glb')
SHEET = 2048

# ------------------------------------------------------------------------------------------ placement

SCALE = 0.2823  # puts chin and crown where the rig's old head had them
CHIN = (-0.346, 1.556)

# These four are also in apps/client/src/entities/seeker/skeleton.ts. Change them together.
EYE = np.array([0.0321, 1.6737, -0.0612])
GLOBE = 0.0135
BULGE = 1.08
LID_TURN = math.radians(37)

TRIANGLES = 17000
SIDES = 72


def to_game(p):
    p = np.stack([p[:, 2] * SCALE, CHIN[1] + (p[:, 1] - CHIN[0]) * SCALE, -p[:, 0] * SCALE], -1)
    # The sculpted neck runs straight down from the ears. Hers narrows beneath the jaw.
    slim = smooth(1.606, 1.566, p[:, 1]) * smooth(-0.052, -0.03, p[:, 2])
    p[:, 0] *= 1 - 0.1 * slim
    p[:, 2] = lerp(p[:, 2], NECK_AXIS + (p[:, 2] - NECK_AXIS) * 0.94, slim)
    return p


to_blender = lambda p: np.stack([p[:, 0], -p[:, 2], p[:, 1]], -1)
unit = lambda a: a / np.maximum(np.linalg.norm(a, axis=-1, keepdims=True), 1e-12)
lerp = lambda a, b, t: a + (b - a) * t


def smooth(a, b, x):
    t = np.clip((np.asarray(x, float) - a) / (b - a), 0, 1)
    return t * t * (3 - 2 * t)


def load_mesh(kind):
    read = lambda name, t, n: np.fromfile(os.path.join(RAW, f'{kind}.{name}'), t).reshape(-1, n)
    return to_game(read('position', np.float32, 3).astype(float)), read('uv', np.float32, 2).astype(float), read('index', np.uint32, 3).astype(np.int64)


def load_image(path):
    image = bpy.data.images.load(path)
    image.colorspace_settings.name = 'Non-Color'
    w, h = image.size
    data = np.empty(w * h * image.channels, np.float32)
    image.pixels.foreach_get(data)
    return data.reshape(h, w, image.channels)[::-1, :, :3].copy()


def sample(image, uv):
    h, w = image.shape[:2]
    return image[np.clip((uv[:, 1] * h).astype(int), 0, h - 1), np.clip((uv[:, 0] * w).astype(int), 0, w - 1)]


# -------------------------------------------------------------------------------------------- cutting

# Upper edge of the sculpted scarf by bearing from straight ahead, degrees. The neck is kept above it.
SCARF = np.array([[0, 1.5435], [20, 1.5495], [40, 1.5585], [60, 1.5675], [80, 1.573], [100, 1.5785], [120, 1.5815], [180, 1.5825]])
NECK_AXIS = 0.03


def neck_line(p, lift=0.0018):
    bearing = np.degrees(np.arctan2(p[:, 0], -(p[:, 2] - NECK_AXIS)))
    return np.interp(np.abs(bearing), SCARF[:, 0], SCARF[:, 1]) + lift


def keep_largest(faces, count):
    """Labels connected vertices by repeated minimum and keeps the biggest island."""
    label = np.arange(count)
    while True:
        low = label[faces].min(1)
        new = label.copy()
        for k in range(3):
            np.minimum.at(new, faces[:, k], low)
        new = new[new]
        if np.array_equal(new, label):
            break
        label = new
    names, size = np.unique(label[faces[:, 0]], return_counts=True)
    return faces[label[faces[:, 0]] == names[size.argmax()]]


def compact(p, faces, *extra):
    used = np.unique(faces)
    index = np.full(len(p), -1)
    index[used] = np.arange(len(used))
    return (p[used], index[faces], *(e[used] for e in extra))


def edges_of(faces):
    e = np.sort(np.concatenate([faces[:, [0, 1]], faces[:, [1, 2]], faces[:, [2, 0]]]), 1)
    return np.unique(e, axis=0, return_counts=True)


def spread(values, edges, rounds, amount=0.5, back=0.0):
    """Smooths per-vertex values along edges. With `back` it is Taubin's filter, which keeps the large form."""
    a, b = edges.T
    n = len(values)
    flat = values.reshape(n, -1)
    degree = np.maximum(np.bincount(np.concatenate([a, b]), minlength=n), 1)[:, None]
    amount, back = (np.broadcast_to(np.asarray(k, float).reshape(-1, 1), (n, 1)) for k in (amount, back))
    for r in range(rounds * (2 if back.any() else 1)):
        mean = np.stack([np.bincount(a, flat[b, c], n) + np.bincount(b, flat[a, c], n) for c in range(flat.shape[1])], -1) / degree
        flat = flat + (mean - flat) * (back if r % 2 and back.any() else amount)
    return flat.reshape(values.shape)


# ------------------------------------------------------------------------------------------------ eyes

# The opening of the character's right eye in millimetres from the globe's axis, outward and up, traced from the sculpt.
UPPER = np.array([[13.4, -2.0], [12.2, -1.0], [10.6, 0.25], [8.4, 1.25], [6.0, 1.95], [3.0, 2.35], [0.0, 2.4], [-3.0, 2.1], [-6.0, 1.3], [-9.0, 0.0], [-12.0, -2.1], [-14.6, -4.4], [-16.2, -6.0]]) / 1000
LOWER = np.array([[-16.2, -6.0], [-14.8, -6.05], [-12.4, -5.5], [-9.0, -5.15], [-5.0, -5.5], [-1.0, -5.9], [3.0, -5.8], [6.5, -5.2], [9.4, -4.3], [11.8, -3.15], [13.4, -2.0]]) / 1000
# Everything inside this oval is rebuilt: lid skin, both rows of sculpted lashes and the fused eye.
OVAL = dict(at=(0.0020, -0.0026), r=(0.0218, 0.0124), n=2.3)


def resample(points, count):
    """Evenly spaced points along a smooth curve through `points`."""
    t = np.linspace(0, 1, len(points))
    k = np.linspace(0, 1, 400)
    i = np.clip((k * (len(points) - 1)).astype(int), 0, len(points) - 2)
    u = (k * (len(points) - 1) - i)[:, None]
    pad = np.concatenate([[2 * points[0] - points[1]], points, [2 * points[-1] - points[-2]]])
    a, b, c, d = pad[i], pad[i + 1], pad[i + 2], pad[i + 3]
    fine = 0.5 * (2 * b + (c - a) * u + (2 * a - 5 * b + 4 * c - d) * u * u + (3 * b - a - 3 * c + d) * u ** 3)
    s = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(fine, axis=0), axis=1))])
    want = np.linspace(0, s[-1], count)
    return np.stack([np.interp(want, s, fine[:, c]) for c in range(points.shape[1])], -1)


def outline(grow=0.0):
    a = np.linspace(0, 2 * math.pi, SIDES, endpoint=False)
    c, s = np.cos(a), np.sin(a)
    n = 2 / OVAL['n']
    return np.stack([OVAL['at'][0] + (OVAL['r'][0] + grow) * np.sign(c) * np.abs(c) ** n, OVAL['at'][1] + (OVAL['r'][1] + grow) * np.sign(s) * np.abs(s) ** n], -1)


def in_oval(x, y):
    return (np.abs((x - OVAL['at'][0]) / OVAL['r'][0]) ** OVAL['n'] + np.abs((y - OVAL['at'][1]) / OVAL['r'][1]) ** OVAL['n']) < 1


def shifted(a, dx, dy, fill):
    out = np.full_like(a, fill)
    h, w = a.shape
    out[max(0, dy):h + min(0, dy), max(0, dx):w + min(0, dx)] = a[max(0, -dy):h + min(0, -dy), max(0, -dx):w + min(0, -dx)]
    return out


def disc(a, r, pick, fill):
    out = a.copy()
    for dy in range(-r, r + 1):
        for dx in range(-r, r + 1):
            if dx * dx + dy * dy <= r * r + 1:
                out = pick(out, shifted(a, dx, dy, fill))
    return out


def relax(a, free, rounds):
    for _ in range(rounds):
        mean = (np.roll(a, 1, 0) + np.roll(a, -1, 0) + np.roll(a, 1, 1) + np.roll(a, -1, 1)) / 4
        a = np.where(free, mean, a)
    return a


class LidSurface:
    """How far the lids stand forward of the eye, read from the sculpt with the lashes taken off."""
    STEP = 0.00025

    def __init__(self, tree, side):
        self.x = np.arange(-0.028, 0.032, self.STEP)
        self.y = np.arange(-0.022, 0.020, self.STEP)
        depth = np.zeros((len(self.y), len(self.x)))
        ahead = Vector((0, 0, 1))
        for j, y in enumerate(self.y):
            for i, x in enumerate(self.x):
                hit = tree.ray_cast(Vector((side * (EYE[0] + x), EYE[1] + y, -0.3)), ahead)[0]
                depth[j, i] = EYE[2] - hit.z if hit else 0
        gx, gy = np.meshgrid(self.x, self.y)
        rim = np.concatenate([resample(UPPER, 40), resample(LOWER, 40)[1:-1]])
        open_ = np.zeros_like(gx, bool)
        for k in range(len(rim)):
            (ax, ay), (bx, by) = rim[k], rim[(k + 1) % len(rim)]
            open_ ^= ((ay > gy) != (by > gy)) & (gx < (bx - ax) * (gy - ay) / (by - ay + 1e-12) + ax)
        open_ = disc(open_, 7, np.logical_or, False)
        depth = relax(np.where(open_, 0.0165, depth), open_, 900)
        depth = disc(disc(depth, 7, np.minimum, 1), 7, np.maximum, -1)
        self.depth = relax(depth, np.ones_like(open_), 5)

    def __call__(self, x, y):
        u, v = np.clip((x - self.x[0]) / self.STEP, 0, len(self.x) - 1.01), np.clip((y - self.y[0]) / self.STEP, 0, len(self.y) - 1.01)
        i, j = u.astype(int), v.astype(int)
        u, v, d = u - i, v - j, self.depth
        return (d[j, i] * (1 - u) + d[j, i + 1] * u) * (1 - v) + (d[j + 1, i] * (1 - u) + d[j + 1, i + 1] * u) * v


# Rings of the rebuilt lids, from the edge (0) to the oval (1).
ROWS = np.array([0, 0.05, 0.13, 0.24, 0.36, 0.47, 0.57, 0.68, 0.83, 1])


def build_lids(surface):
    """One eye in globe space: x outward, y up, z forward. Returns ring positions (rows, sides, 3) and lid weights."""
    half = SIDES // 2
    edge = np.concatenate([resample(UPPER, half + 1)[:-1], resample(LOWER, half + 1)[:-1]])
    outer = outline()
    flat = edge[None] + (outer - edge)[None] * ROWS[:, None, None]
    z = surface(flat[..., 0], flat[..., 1])
    # The edge itself rides on the globe with room for the cornea to pass beneath.
    clear = GLOBE * BULGE + 0.0011
    across = np.hypot(flat[..., 0], flat[..., 1])
    ride = np.sqrt(np.maximum(clear ** 2 - across ** 2, 0))
    near = smooth(0.42, 0.0, ROWS)[:, None]
    z = np.maximum(lerp(z, np.maximum(ride, np.minimum(z, ride + 0.0009)), near), np.where(near > 0, ride, 0))
    rings = np.concatenate([flat, z[..., None]], -1)

    # How far each point of the upper edge must turn about the hinge to meet the lower one.
    up, low = rings[0, :half + 1], rings[0, [0, *range(SIDES - 1, half - 1, -1)]]
    meet_y = np.interp(up[::-1, 0], low[::-1, 0], low[::-1, 1])[::-1]
    meet_z = np.interp(up[::-1, 0], low[::-1, 0], low[::-1, 2])[::-1]
    turn = np.arctan2(up[:, 1], up[:, 2]) - np.arctan2(meet_y, meet_z)
    need = np.clip(turn / LID_TURN, 0, 1)
    need[[0, half]] = 0
    weight = np.zeros(rings.shape[:2])
    weight[:, :half + 1] = need * smooth(0.6, 0.1, ROWS)[:, None]

    # Inside: the wet edge meets the globe, then tucks behind it so no gap opens as the eye turns.
    q = rings[0]
    far = np.linalg.norm(q, axis=1, keepdims=True)
    wet = q / far * (GLOBE + 0.0002)
    wide = unit(q * [1.16, 1.16, 1]) * (GLOBE - 0.0013)
    inner = np.stack([lerp(q, wet, 0.5), wet, wide])
    return rings, weight, inner


def lashes(rings, weight, rng):
    """Tapered three-sided hairs along both lid edges. Returns triangles' corner positions and lid weights."""
    half = SIDES // 2
    tri, lid, facing = [], [], []

    def hair(at, w, tangent, out, up, length, width, curl):
        spine = [at + (out * math.sin(a) + up * (1 - math.cos(a)) * curl) * length / 1.25 for a in np.linspace(0, 1.25, 5)]
        cross, round_ = [], []
        for k, c in enumerate(spine):
            ahead = unit(spine[min(k + 1, 4)] - spine[max(k - 1, 0)])
            s = unit(tangent - ahead * (tangent @ ahead))
            n = np.cross(ahead, s)
            r = width * (1 - (k / 4) ** 1.6) + 0.000012
            round_.append([s, n * 0.86 - s * 0.5, -n * 0.86 - s * 0.5])
            cross.append([c + v * r for v in round_[-1]])
        for (a, b), (c, d) in zip(zip(cross, cross[1:]), zip(round_, round_[1:])):
            for i in range(3):
                j = (i + 1) % 3
                tri.extend([[a[i], a[j], b[i]], [a[j], b[j], b[i]]])
                facing.extend([[c[i], c[j], d[i]], [c[j], d[j], d[i]]])
                lid.extend([w, w])

    for count, first, last, base, rise, width in ((58, 0.025, 0.86, 0.0064, 1.0, 0.000115), (34, 0.10, 0.80, 0.0032, -0.75, 0.00008)):
        upper = rise > 0
        for k in range(count):
            t = lerp(first, last, (k + rng.uniform(-0.35, 0.35)) / (count - 1))
            f = np.clip(t, 0, 1) * half
            i = int(min(f, half - 1))
            u = f - i
            ids = [i, i + 1] if upper else [(-i) % SIDES, (-i - 1) % SIDES]
            # Rooted a touch outside the edge, on the lid's front corner.
            row = lerp(rings[0], rings[1], 0.4)
            at, w = lerp(row[ids[0]], row[ids[1]], u), lerp(weight[0, ids[0]], weight[0, ids[1]], u)
            tangent = unit(rings[0, ids[0]] - rings[0, ids[1]])
            fan = lerp(0.85, -0.5, t) + rng.normal(0, 0.09)
            out = unit(unit(at) * [0.5, 0.4, 1] + np.array([fan, 0.34 * rise, 0]))
            up = unit(np.array([0.22 * fan, rise, 0.0]))
            size = base * (1 - 0.45 * abs(t - 0.28) ** 1.1 - 0.35 * t) * rng.uniform(0.78, 1.08)
            hair(at, w, tangent, out, up, size, width * rng.uniform(0.85, 1.15), 1.05)
    return np.array(tri), np.array(facing), np.array(lid)


# --------------------------------------------------------------------------------------------- joining


def border_loop(p, faces, near):
    """The open edge made of vertices that satisfy `near`, in order."""
    e, n = edges_of(faces)
    e = e[(n == 1) & near(p[e[:, 0]]) & near(p[e[:, 1]])]
    link = {}
    for a, b in e.tolist():
        link.setdefault(a, []).append(b)
        link.setdefault(b, []).append(a)
    best, seen = [], set()
    for start in link:
        if start in seen:
            continue
        loop, here, before = [start], start, None
        seen.add(start)
        while True:
            step = [v for v in link[here] if v != before and v not in seen]
            if not step:
                break
            before, here = here, step[0]
            seen.add(here)
            loop.append(here)
        if len(loop) > len(best):
            best = loop
    return np.array(best)


def zip_loops(a, angle_a, b, angle_b):
    """Triangles between two closed loops, advancing whichever is behind in angle."""
    def ordered(loop, angle):
        if np.sum(np.sign((np.diff(angle) + math.pi) % (2 * math.pi) - math.pi)) < 0:
            loop, angle = loop[::-1], angle[::-1]
        start = np.argmin(angle % (2 * math.pi))
        loop, angle = np.roll(loop, -start), np.roll(angle, -start) % (2 * math.pi)
        angle = np.maximum.accumulate(angle)
        return np.append(loop, loop[0]), np.append(angle, angle[0] + 2 * math.pi)
    a, angle_a = ordered(a, angle_a)
    b, angle_b = ordered(b, angle_b)
    out, i, j = [], 0, 0
    while i < len(a) - 1 or j < len(b) - 1:
        if j == len(b) - 1 or (i < len(a) - 1 and angle_a[i + 1] <= angle_b[j + 1]):
            out.append([a[i], a[i + 1], b[j]])
            i += 1
        else:
            out.append([a[i], b[j + 1], b[j]])
            j += 1
    return np.array(out)


def grid_faces(first, rows, sides):
    i, j = np.meshgrid(np.arange(sides), np.arange(rows - 1))
    a, b = first + j * sides + i, first + j * sides + (i + 1) % sides
    c, d = a + sides, b + sides
    return np.concatenate([np.stack([a, b, c], -1).reshape(-1, 3), np.stack([b, d, c], -1).reshape(-1, 3)])


def make_object(name, p, faces):
    mesh = bpy.data.meshes.new(name)
    mesh.vertices.add(len(p))
    mesh.vertices.foreach_set('co', to_blender(p).astype(np.float32).ravel())
    mesh.loops.add(faces.size)
    mesh.loops.foreach_set('vertex_index', faces.astype(np.int32).ravel())
    mesh.polygons.add(len(faces))
    mesh.polygons.foreach_set('loop_start', np.arange(len(faces), dtype=np.int32) * 3)
    mesh.update(calc_edges=True)
    mesh.shade_smooth()
    ob = bpy.data.objects.new(name, mesh)
    bpy.context.scene.collection.objects.link(ob)
    return ob


def read_object(ob):
    mesh = ob.data
    mesh.calc_loop_triangles()
    p = np.empty(len(mesh.vertices) * 3, np.float32)
    mesh.vertices.foreach_get('co', p)
    p = p.reshape(-1, 3).astype(float)
    f = np.empty(len(mesh.loop_triangles) * 3, np.int32)
    mesh.loop_triangles.foreach_get('vertices', f)
    return np.stack([p[:, 0], p[:, 2], -p[:, 1]], -1), f.reshape(-1, 3).astype(np.int64)


def select_only(ob):
    for o in bpy.context.scene.objects:
        o.select_set(False)
    ob.select_set(True)
    bpy.context.view_layer.objects.active = ob


def clear():
    for ob in list(bpy.data.objects):
        bpy.data.objects.remove(ob)


# ---------------------------------------------------------------------------------------- stage: shape


def eye_space(p):
    """Side of the face and position relative to that side's globe, outward and up."""
    side = np.where(p[:, 0] < 0, -1, 1)
    return side, np.stack([p[:, 0] * side - EYE[0], p[:, 1] - EYE[1], EYE[2] - p[:, 2]], -1)


def near_eye(p):
    _, q = eye_space(p)
    return in_oval(q[:, 0], q[:, 1]) & (p[:, 2] < -0.03)


def stage_shape():
    clear()
    p, uv, faces = load_mesh('mid')
    light = sample(load_image(os.path.join(RAW, 'color.jpg')), uv) @ [0.3, 0.59, 0.11]
    trees = BVHTree.FromPolygons(p.tolist(), faces.tolist())
    lids = {side: LidSurface(trees, side) for side in (1, -1)}

    # Loose hairs are sculpted as wires that cross the scalp. Rebuilding from volume melts them into one clean skin.
    ob = make_object('solid', p, faces)
    ob.data.remesh_voxel_size = 0.001
    ob.data.use_remesh_preserve_volume = False
    select_only(ob)
    bpy.ops.object.voxel_remesh()
    source = KDTree(len(p))
    for i, v in enumerate(p.tolist()):
        source.insert(v, i)
    source.balance()
    p, faces = read_object(ob)
    bpy.data.objects.remove(ob)
    light = light[[source.find(v)[1] for v in p.tolist()]]

    # Scarf and jacket go; the cut is levelled so the neck can be continued from it.
    below = p[:, 1] < neck_line(p)
    faces = faces[~below[faces].any(1)]
    faces = keep_largest(faces, len(p))
    p, faces, light = compact(p, faces, light)
    edges, uses = edges_of(faces)

    hair = spread(smooth(0.34, 0.22, light), edges, 12)
    brow = (np.abs(np.abs(p[:, 0]) - 0.034) < 0.03) & (np.abs(p[:, 1] - 1.692) < 0.016) & (p[:, 2] < -0.04)
    # The sculptor cut every line of the portrait as a deep crease. Skin keeps its form and loses those.
    sharp = np.zeros(len(p))
    for x, y, rx, ry in ((0, 1.598, 0.030, 0.016), (0, 1.630, 0.022, 0.012)):
        sharp = np.maximum(sharp, smooth(1.35, 0.8, np.hypot((p[:, 0] - x) / rx, (p[:, 1] - y) / ry)) * (p[:, 2] < -0.05))
    sharp = np.maximum(sharp, smooth(0.056, 0.063, np.abs(p[:, 0])) * (np.abs(p[:, 1] - 1.653) < 0.036) * (np.abs(p[:, 2] - 0.0155) < 0.024))
    side, q = eye_space(p)
    # Lash roots reach past the oval, so the skin round it is laid back onto the cleaned surface as well.
    for s in (1, -1):
        reach = np.hypot((q[:, 0] - OVAL['at'][0]) / OVAL['r'][0], (q[:, 1] - OVAL['at'][1]) / OVAL['r'][1])
        mine = (side == s) & (p[:, 2] < -0.03) & (reach < 1.6) & (q[:, 1] < 0.014) & (q[:, 0] > -0.012)
        bare = lids[s](q[mine, 0], q[mine, 1])
        p[mine, 2] = EYE[2] - lerp(q[mine, 2], np.minimum(q[mine, 2], bare), smooth(1.6, 1.3, reach[mine]) * smooth(-0.012, -0.004, q[mine, 0]))
    _, q = eye_space(p)
    # Outer corners, where the longest lashes ran into the temple, are drawn taut from the skin around them.
    taut = smooth(2.0, 1.6, np.hypot((q[:, 0] - OVAL['at'][0]) / OVAL['r'][0], (q[:, 1] + 0.004) / 0.0135)) * smooth(0.006, 0.014, q[:, 0]) * (p[:, 2] < -0.02)
    p = spread(p, edges, 130, 0.5 * taut)
    p = spread(p, edges, 260, 0.5 * smooth(1.25, 0.7, np.hypot((q[:, 0] - 0.0255) / 0.0115, (q[:, 1] + 0.001) / 0.0125)) * (p[:, 2] < -0.005))
    # Brow hairs were modelled as a thick ledge. The bone stays, the ledge goes.
    p = spread(p, edges, 30, 0.5 * spread(brow.astype(float), edges, 8))
    _, q = eye_space(p)
    sharp = np.maximum(sharp, 0.6 * smooth(1.5, 0.9, np.hypot((q[:, 0] - 0.002) / 0.026, (q[:, 1] + 0.002) / 0.016)) * (p[:, 2] < -0.03))
    skin = np.clip(1 - np.where(brow, 0, hair) - sharp, 0, 1)
    skin = spread(skin, edges, 6)
    p = spread(p, edges, 5, 0.45)
    p = spread(p, edges, 45, 0.5 * skin, -0.52 * skin)

    # Open the eyes along the oval and bring the ragged edge onto it.
    hole = near_eye(p)
    faces = faces[~hole[faces].any(1)]
    faces = keep_largest(faces, len(p))
    p, faces, hair, skin = compact(p, faces, hair, skin)
    edges, uses = edges_of(faces)
    rim = np.unique(edges[uses == 1])
    side, q = eye_space(p)
    lip = rim[(p[rim, 2] < -0.03) & (np.abs(q[rim, 0]) < 0.03) & (np.abs(q[rim, 1]) < 0.022)]
    d = q[lip, :2] - OVAL['at']
    reach = (np.abs(d[:, 0] / OVAL['r'][0]) ** OVAL['n'] + np.abs(d[:, 1] / OVAL['r'][1]) ** OVAL['n']) ** (1 / OVAL['n'])
    fit = d / reach[:, None] * 1.045 + OVAL['at']
    p[lip, 0], p[lip, 1] = side[lip] * (fit[:, 0] + EYE[0]), fit[:, 1] + EYE[1]
    low = rim[p[rim, 1] < neck_line(p[rim]) + 0.004]
    p[low, 1] = neck_line(p[low])

    ob = make_object('head', p, faces)
    group = ob.vertex_groups.new(name='thin')
    brow = (np.abs(np.abs(p[:, 0]) - 0.034) < 0.032) & (np.abs(p[:, 1] - 1.692) < 0.018) & (p[:, 2] < -0.04)
    face = smooth(-0.02, -0.05, p[:, 2]) * np.where(brow, 1, 1 - hair)
    ear = (np.abs(p[:, 0]) > 0.062) & (np.abs(p[:, 1] - 1.653) < 0.036) & (np.abs(p[:, 2] - 0.0155) < 0.024)
    for level in np.unique(w := np.round(np.clip(0.62 - 0.22 * face - 0.16 * ear, 0.1, 1), 1)):
        group.add(np.nonzero(w == level)[0].tolist(), float(level), 'REPLACE')
    for share in (0.2, TRIANGLES / (len(faces) * 0.2)):
        thin = ob.modifiers.new('thin', 'DECIMATE')
        thin.ratio, thin.vertex_group, thin.vertex_group_factor = share, 'thin', 1.0
        select_only(ob)
        bpy.ops.object.modifier_apply(modifier=thin.name)
    p, faces = read_object(ob)
    faces = keep_largest(faces, len(p))
    p, faces = compact(p, faces)
    bpy.data.objects.remove(ob)
    print('THINNED', len(faces), 'triangles')

    lid, ring, kind = np.zeros(len(p)), np.full((len(p), 2), -1.0), np.zeros(len(p), int)
    hairs = []
    rng = np.random.default_rng(2718)
    spin = np.arange(SIDES) / SIDES

    def attach(points, weight, row, kind_):
        nonlocal p, lid, ring, kind
        first = len(p)
        p = np.concatenate([p, points.reshape(-1, 3)])
        lid = np.concatenate([lid, weight.ravel()])
        ring = np.concatenate([ring, np.stack([np.broadcast_to(row[:, None], points.shape[:2]), np.broadcast_to(spin, points.shape[:2])], -1).reshape(-1, 2)])
        kind = np.concatenate([kind, np.full(points.shape[0] * SIDES, kind_)])
        return first

    for s in (1, -1):
        world = lambda q: np.stack([s * (EYE[0] + q[..., 0]), EYE[1] + q[..., 1], EYE[2] - q[..., 2]], -1)
        rings, weight, inner = build_lids(lids[s])
        loop = border_loop(p, faces, lambda v: (v[:, 2] < -0.03) & (v[:, 0] * s > 0) & (v[:, 1] > 1.64))
        _, q = eye_space(p[loop])
        bearing = lambda v: np.arctan2((v[:, 1] - OVAL['at'][1]) / OVAL['r'][1], (v[:, 0] - OVAL['at'][0]) / OVAL['r'][0])
        # The outer rings ease onto the skin around them, which has been smoothed since the lids were measured.
        order = np.argsort(bearing(q))
        step_ = np.interp(bearing(rings[-1]), bearing(q)[order], q[order, 2], period=2 * math.pi) - rings[-1][:, 2]
        for _ in range(4):
            step_ = (np.roll(step_, 1) + 2 * step_ + np.roll(step_, -1)) / 4
        rings[..., 2] += step_ * smooth(0.5, 1, ROWS)[:, None]
        first = attach(world(rings), weight, ROWS, 1)
        last = first + (len(ROWS) - 1) * SIDES
        faces = np.concatenate([faces, grid_faces(first, len(ROWS), SIDES), zip_loops(loop, bearing(q), np.arange(last, last + SIDES), bearing(rings[-1]))])
        # The wet edge moves with the lid but has its own corner, so it stays crisp.
        wet = np.concatenate([rings[:1], inner])
        first = attach(world(wet), np.broadcast_to(weight[:1], wet.shape[:2]), np.array([0, 1, 2, 3.0]), 2)
        faces = np.concatenate([faces, grid_faces(first, 4, SIDES)])
        tri, facing, w = lashes(rings, weight, rng)
        facing = facing * [s, 1, -1]
        # Mirroring into the head turns one side's triangles inside out.
        turn_ = slice(None, None, -1 if s > 0 else 1)
        hairs.append((world(tri)[:, turn_], w, facing[:, turn_]))

    # The neck runs on below the cut, under the scarf the game gives her.
    loop = border_loop(p, faces, lambda v: v[:, 1] < neck_line(v) + 0.006)
    top = p[loop]
    turn = lambda v: np.arctan2(v[:, 2] - 0.018, v[:, 0])
    want = np.linspace(-math.pi, math.pi, SIDES, endpoint=False)
    order = np.argsort(turn(top))
    at = np.stack([np.interp(want, turn(top)[order], top[order, c], period=2 * math.pi) for c in range(3)], -1)
    levels = [0.09, 0.2, 0.32, 0.45, 0.58, 0.71, 0.85, 1]
    rows = []
    for t in levels:
        # Narrowest below the jaw, then out into the slope of the shoulders. Two cords run down to the breastbone.
        y = lerp(at[:, 1], 1.458, t)
        rx, rz, cz = (np.interp(y, [1.455, 1.47, 1.485, 1.5, 1.52, 1.545, 1.585], v) for v in (
            [0.080, 0.0715, 0.0615, 0.0535, 0.0478, 0.0462, 0.0465], [0.055, 0.0535, 0.051, 0.049, 0.0475, 0.047, 0.047], [0.012, 0.012, 0.012, 0.0125, 0.0135, 0.0145, 0.017]))
        front = np.abs(np.degrees(np.angle(np.exp(1j * (want + math.pi / 2)))))
        cord = np.interp(y, [1.48, 1.58], [17, 72])
        k = 1 + 0.055 * np.exp(-((front - cord) / 11) ** 2) * smooth(1.6, 1.55, y) - 0.05 * np.exp(-(front / 13) ** 2) * smooth(1.515, 1.49, y)
        ring_ = np.stack([np.cos(want) * rx * k, y, cz + np.sin(want) * rz * k], -1)
        rows.append(lerp(at * [1, 0, 1] + y[:, None] * [0, 1, 0], ring_, smooth(0, 0.42, t)))
    rows = np.stack(rows)
    first = attach(rows, np.zeros(rows.shape[:2]), 1 + np.array(levels), 3)
    faces = np.concatenate([faces, grid_faces(first, len(levels), SIDES), zip_loops(loop, turn(top), np.arange(first, first + SIDES), want)])

    # Consistent outward winding, then the texture layout.
    ob = make_object('head', p, faces)
    select_only(ob)
    bpy.ops.object.mode_set(mode='EDIT')
    bpy.ops.mesh.select_all(action='SELECT')
    bpy.ops.mesh.normals_make_consistent(inside=False)
    bpy.ops.object.mode_set(mode='OBJECT')
    p2, faces = read_object(ob)
    assert len(p2) == len(p)
    centre = np.array([0, 1.68, 0.01])
    normal = np.cross(p[faces[:, 1]] - p[faces[:, 0]], p[faces[:, 2]] - p[faces[:, 0]])
    main = kind[faces].max(1) != 2
    if np.sum(normal[main] * (p[faces[main]].mean(1) - centre)) < 0:
        faces[main] = faces[main][:, ::-1]
    # The wet edges look toward the middle of the opening.
    for s in (1, -1):
        wet = (kind[faces].min(1) == 2) & (p[faces[:, 0], 0] * s > 0)
        aim = np.array([s * EYE[0], EYE[1] - 0.002, EYE[2] - 0.03]) - p[faces[wet]].mean(1)
        n = np.cross(p[faces[wet, 1]] - p[faces[wet, 0]], p[faces[wet, 2]] - p[faces[wet, 0]])
        flip = np.sum(n * aim) < 0
        if flip:
            faces[wet] = faces[wet][:, ::-1]
    bpy.data.objects.remove(ob)

    ob = make_object('head', p, faces)
    zone = layout(ob, p, faces, kind)
    uv = np.empty(faces.size * 2, np.float32)
    ob.data.uv_layers[0].data.foreach_get('uv', uv)
    uv = uv.reshape(-1, 3, 2)
    a, b = uv[:, 1] - uv[:, 0], uv[:, 2] - uv[:, 0]
    sheet = np.abs(a[:, 0] * b[:, 1] - a[:, 1] * b[:, 0]) / 2
    real = np.linalg.norm(np.cross(p[faces[:, 1]] - p[faces[:, 0]], p[faces[:, 2]] - p[faces[:, 0]]), axis=1) / 2
    density = np.sqrt(sheet / np.maximum(real, 1e-12)) * SHEET / 1000
    used, front = zone < 3, (p[faces].mean(1)[:, 2] < -0.05) & (zone == 0) & (kind[faces].max(1) == 0)
    print('LAYOUT used', round(float(sheet[used].sum()), 3), 'pixels per mm: face', np.percentile(density[front], [5, 50, 95]).round(2), 'all', np.percentile(density[used], [5, 50, 95]).round(2))
    os.makedirs(WORK, exist_ok=True)
    np.savez(os.path.join(WORK, 'shape.npz'), p=p, faces=faces, uv=uv, lid=lid, ring=ring, kind=kind,
             lash=np.concatenate([h[0] for h in hairs]), lash_lid=np.concatenate([h[1] for h in hairs]), lash_normal=np.concatenate([h[2] for h in hairs]))
    e, n = edges_of(faces)
    print('SHAPE', len(faces), 'triangles,', len(p), 'points,', sum(len(h[0]) for h in hairs), 'in lashes,', int((n > 2).sum()), 'bad edges')


def layout(ob, p, faces, kind):
    """One piece for face and scalp, opened up the back where the tied hair covers the seam; the ears lie apart."""
    mesh = ob.data
    mesh.uv_layers.new(name='UVMap')
    middle = p[faces].mean(1)
    ear = (((middle[:, 1] - 1.653) / 0.036) ** 2 + ((middle[:, 2] - 0.0155) / 0.0235) ** 2 < 1) & (np.abs(middle[:, 0]) > 0.055)
    wet = kind[faces].min(1) == 2
    zone = np.where(wet, 3, np.where(ear, np.where(middle[:, 0] > 0, 1, 2), 0))
    # Seam: faces left and right of the middle behind the crown.
    back = (middle[:, 2] > 0.02) & ((middle[:, 2] > 0.066) | (middle[:, 1] < 1.70))
    half = np.where(back, np.where(middle[:, 0] > 0, 1, 2), 0)
    owners = {}
    for f, tri in enumerate(faces.tolist()):
        for a, b in ((0, 1), (1, 2), (2, 0)):
            owners.setdefault((min(tri[a], tri[b]), max(tri[a], tri[b])), []).append(f)
    for edge in mesh.edges:
        f = owners[tuple(sorted(edge.vertices))]
        edge.use_seam = bool(len(f) != 2 or zone[f[0]] != zone[f[1]] or half[f[0]] * half[f[1]] == 2)
    select_only(ob)

    def choose(mask):
        bpy.ops.object.mode_set(mode='OBJECT')
        mesh.polygons.foreach_set('select', mask)
        bpy.ops.object.mode_set(mode='EDIT')

    bpy.ops.object.mode_set(mode='EDIT')
    bpy.ops.mesh.select_mode(type='FACE')
    choose(zone == 0)
    bpy.ops.uv.unwrap(method='MINIMUM_STRETCH', fill_holes=True, iterations=60, margin=0)
    choose((zone == 1) | (zone == 2))
    bpy.ops.uv.smart_project(angle_limit=math.radians(70), island_margin=0.004)
    choose(zone < 3)
    bpy.ops.uv.select_all(action='SELECT')
    bpy.ops.uv.average_islands_scale()
    bpy.ops.uv.pack_islands(rotate=True, margin_method='ADD', margin=0.004, shape_method='CONCAVE')
    bpy.ops.object.mode_set(mode='OBJECT')
    return zone


# ----------------------------------------------------------------------------------------- stage: bake


def sheet_image(name, size):
    image = bpy.data.images.new(name, size, size, alpha=False, float_buffer=True, is_data=True)
    image.colorspace_settings.name = 'Non-Color'
    return image


def stage_bake(what):
    clear()
    shape = np.load(os.path.join(WORK, 'shape.npz'))
    p, faces, uv = shape['p'], shape['faces'], shape['uv']
    low = make_object('low', p, faces)
    low.data.uv_layers.new(name='UVMap').data.foreach_set('uv', uv.astype(np.float32).ravel())
    full, full_uv, full_faces = load_mesh('full')
    gone = full[:, 1] < neck_line(full, 0.0012)
    full_faces = full_faces[~gone[full_faces].any(1)]
    full, full_faces, full_uv = compact(full, full_faces, full_uv)
    high = make_object('high', full, full_faces)
    flipped = np.stack([full_uv[:, 0], 1 - full_uv[:, 1]], -1)
    high.data.uv_layers.new(name='UVMap').data.foreach_set('uv', flipped[full_faces].astype(np.float32).ravel())

    scene = bpy.context.scene
    scene.render.engine = 'CYCLES'
    scene.cycles.device = 'CPU'
    scene.cycles.samples = 1 if what == 'color' else 4
    scene.view_settings.view_transform = 'Raw'
    target = bpy.data.materials.new('target')
    node = target.node_tree.nodes.new('ShaderNodeTexImage')
    node.image = sheet_image(what, SHEET)
    target.node_tree.nodes.active = node
    low.data.materials.append(target)
    source = bpy.data.materials.new('source')
    high.data.materials.append(source)
    tree = source.node_tree
    if what == 'color':
        texture = tree.nodes.new('ShaderNodeTexImage')
        texture.image = bpy.data.images.load(os.path.join(RAW, 'color.jpg'))
        texture.image.colorspace_settings.name = 'Non-Color'
        glow = tree.nodes.new('ShaderNodeEmission')
        tree.links.new(texture.outputs['Color'], glow.inputs['Color'])
        tree.links.new(glow.outputs[0], next(n for n in tree.nodes if n.type == 'OUTPUT_MATERIAL').inputs['Surface'])
    for o in scene.objects:
        o.select_set(True)
    bpy.context.view_layer.objects.active = low
    bpy.ops.object.bake(type='EMIT' if what == 'color' else 'NORMAL', use_selected_to_active=True, cage_extrusion=0.003, max_ray_distance=0.008, margin=0, use_clear=True)
    data = np.empty(SHEET * SHEET * 4, np.float32)
    node.image.pixels.foreach_get(data)
    np.save(os.path.join(WORK, what + '.npy'), data.reshape(SHEET, SHEET, 4)[::-1, :, :3].astype(np.float32))
    print('BAKED', what)


# ---------------------------------------------------------------------------------------- stage: paint


def raster(uv, values, size):
    """Draws per-corner values into the sheet. Returns the picture and which pixels were covered."""
    out = np.zeros((size, size, values.shape[-1]), np.float32)
    hit = np.zeros((size, size), bool)
    xy = np.stack([uv[..., 0] * size, (1 - uv[..., 1]) * size], -1) - 0.5
    for (a, b, c), v in zip(xy, values):
        x0, y0 = np.floor(np.minimum(np.minimum(a, b), c)).astype(int).clip(0, size - 1)
        x1, y1 = np.ceil(np.maximum(np.maximum(a, b), c)).astype(int).clip(0, size - 1)
        area = (b[0] - a[0]) * (c[1] - a[1]) - (b[1] - a[1]) * (c[0] - a[0])
        if abs(area) < 1e-9:
            continue
        gx, gy = np.meshgrid(np.arange(x0, x1 + 1), np.arange(y0, y1 + 1))
        u = ((gx - a[0]) * (c[1] - a[1]) - (gy - a[1]) * (c[0] - a[0])) / area
        w = ((b[0] - a[0]) * (gy - a[1]) - (b[1] - a[1]) * (gx - a[0])) / area
        inside = (u >= -0.02) & (w >= -0.02) & (u + w <= 1.02)
        if inside.any():
            u, w = u[inside, None], w[inside, None]
            out[gy[inside], gx[inside]] = v[0] * (1 - u - w) + v[1] * u + v[2] * w
            hit[gy[inside], gx[inside]] = True
    return out, hit


def bleed(image, known, rounds):
    """Grows colour past the edges of the layout so mip levels never pull in the background."""
    image, known = image.copy(), known.copy()
    for _ in range(rounds):
        total, count = np.zeros_like(image), np.zeros(known.shape, np.float32)
        for dx, dy in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            k = np.roll(known, (dy, dx), (0, 1))
            total += np.roll(image, (dy, dx), (0, 1)) * k[..., None]
            count += k
        new = ~known & (count > 0)
        image[new] = total[new] / count[new, None]
        known |= new
    return image


def blur(a, r):
    """Three box passes, close to a Gaussian of width r."""
    for axis in (0, 1):
        for _ in range(3):
            pad = [(0, 0)] * a.ndim
            pad[axis] = (r + 1, r)
            c = np.cumsum(np.pad(a, pad, mode='edge'), axis=axis, dtype=np.float64)
            hi, lo = [slice(None)] * a.ndim, [slice(None)] * a.ndim
            hi[axis], lo[axis] = slice(2 * r + 1, None), slice(None, -2 * r - 1)
            a = ((c[tuple(hi)] - c[tuple(lo)]) / (2 * r + 1)).astype(np.float32)
    return a


to_linear = lambda c: np.where(c <= 0.04045, c / 12.92, ((np.maximum(c, 0) + 0.055) / 1.055) ** 2.4)
to_srgb = lambda c: np.where(c <= 0.0031308, c * 12.92, 1.055 * np.maximum(c, 1e-9) ** (1 / 2.4) - 0.055)
LUMA = np.array([0.3, 0.59, 0.11])

# Linear colours shared with the vertex-coloured body in palette.ts.
ARM = to_linear(np.array([0xa9, 0x71, 0x4f]) / 255)
TAIL = to_linear(np.array([0x45, 0x33, 0x2a]) / 255)


def corner_normals(p, faces):
    n = np.cross(p[faces[:, 1]] - p[faces[:, 0]], p[faces[:, 2]] - p[faces[:, 0]])
    total = np.zeros_like(p)
    for k in range(3):
        np.add.at(total, faces[:, k], n)
    return unit(total)


def occlusion(p, normal, faces):
    """How open each point is to the sky and surroundings, 0 to 1, eyes included."""
    points, tris = [p], [faces]
    count = len(p)
    for s in (1, -1):
        a, t = np.meshgrid(np.linspace(0, 1.7, 9), np.linspace(0, 2 * math.pi, 16, endpoint=False), indexing='ij')
        ball = np.stack([np.sin(a) * np.cos(t), np.sin(a) * np.sin(t), -np.cos(a)], -1).reshape(-1, 3) * (GLOBE - 0.0002) + EYE * [s, 1, 1]
        points.append(ball)
        tris.append(grid_faces(count, 9, 16))
        count += len(ball)
    tree = BVHTree.FromPolygons(np.concatenate(points).tolist(), np.concatenate(tris).tolist())
    k = np.arange(44)
    y = 1 - (2 * k + 1) / 44
    dirs = np.stack([np.cos(k * 2.399963) * np.sqrt(1 - y * y), y, np.sin(k * 2.399963) * np.sqrt(1 - y * y)], -1)
    out = np.ones(len(p))
    for i, (o, n) in enumerate(zip(p, normal)):
        facing = dirs @ n
        use = facing > 0.1
        start = Vector(o + n * 0.0006)
        seen = total = 0.0
        for d, f in zip(dirs[use], facing[use]):
            far = tree.ray_cast(start, Vector(d), 0.045)[3]
            total += f
            seen += f if far is None else f * 0.75 * (far / 0.045)
        out[i] = seen / total
    return out


def stage_paint():
    shape = np.load(os.path.join(WORK, 'shape.npz'))
    p, faces, uv, lid, ring, kind = (shape[k] for k in ('p', 'faces', 'uv', 'lid', 'ring', 'kind'))
    color, relief = np.load(os.path.join(WORK, 'color.npy')), np.load(os.path.join(WORK, 'normal.npy'))
    rng = np.random.default_rng(99)
    wet = kind[faces].min(1) == 2

    # Where each pixel lies on the head, and on the rebuilt lids which ring and bearing it has.
    spin = ring[faces][..., 1].copy()
    wrap = (spin.max(1) - spin.min(1)) > 0.5
    spin[wrap] = np.where(spin[wrap] < 0.5, spin[wrap] + 1, spin[wrap])
    patch = (kind[faces].min(1) == 1).astype(float)
    throat = (kind[faces].max(1) == 3).astype(float)
    row = np.where(kind[faces] == 0, 1.0, ring[faces][..., 0])
    info = np.concatenate([p[faces], row[..., None], spin[..., None], np.repeat(patch[:, None, None], 3, 1), np.repeat(throat[:, None, None], 3, 1)], -1)
    where, known = raster(uv[~wet], info[~wet], SHEET)
    x, y, z, row, spin, patch, throat = np.moveaxis(where, -1, 0)
    patch, throat = patch > 0.5, throat > 0.5
    side = np.where(x < 0, -1, 1)
    ex, ey = x * side - EYE[0], y - EYE[1]

    linear = to_linear(color)
    missed = known & ~patch & ~throat & (color.sum(-1) < 0.02)
    good = known & ~missed & ~patch & ~throat
    linear = np.where((missed | patch | throat)[..., None], 0, linear).astype(np.float32)
    light = to_srgb(linear) @ LUMA

    # --- skin: matched to the arms, and its blush brought down from stage make-up to weather
    hairy = np.where(good, smooth(0.40, 0.24, light), 0).astype(np.float32)
    face = good & (light > 0.42) & (z < -0.03)
    base = np.median(linear[face], 0)
    level = linear * (ARM * 1.06 / base)
    cover = blur((good & (hairy < 0.2)).astype(np.float32), 14)[..., None]
    broad = blur(np.where((good & (hairy < 0.2))[..., None], level, 0), 14) / np.maximum(cover, 1e-3)
    lips = smooth(1.15, 0.85, np.hypot(x / 0.029, (y - 1.5985) / 0.0135)) * (z < -0.05)
    grey = (broad @ LUMA)[..., None]
    arm = ARM / (ARM @ LUMA)
    calm = lerp(broad, grey * lerp(arm, broad / np.maximum(grey, 1e-4), 0.55), (1 - lips)[..., None])
    # Lift the painted-in studio shading a little; the game lights the form itself.
    calm = calm * (np.median(grey[face]) / np.maximum(calm @ LUMA, 1e-3)[..., None]) ** (0.3 * (1 - lips))[..., None]
    skin = level * np.where(cover > 0.05, calm / np.maximum(broad, 1e-3), 1)

    # --- hair: the same dark brown as the tied tail, keeping the strands drawn in the sculpt
    strand = linear @ LUMA
    mean = blur(np.where(good, strand, 0), 20) / np.maximum(blur(good.astype(np.float32), 20), 1e-3)
    tone = np.clip(strand / np.maximum(mean, 1e-4), 0.35, 2.4) ** 0.8
    painted = TAIL * 0.62 * tone[..., None]
    brow = smooth(0.0625, 0.0575, np.abs(x)) * (np.abs(y - 1.692) < 0.018) * (z < -0.03)
    # Brows are fine hair over skin: brown, and thinner toward their edges than the portrait's heavy strokes.
    painted = lerp(painted, lerp(linear * [1.25, 1.1, 1.0], np.array([0.062, 0.034, 0.021]), 0.6), brow[..., None])
    out = lerp(skin, painted, (hairy * lerp(1, 0.5 + 0.38 * blur(hairy, 7), brow))[..., None])

    # --- neck below the cut: the skin just above it, run downward
    step = np.clip((np.arctan2(z - 0.018, x) / (2 * math.pi) % 1) * 256, 0, 255.99).astype(int)
    strip = good & (y < neck_line(where[..., :3].reshape(-1, 3)).reshape(y.shape) + 0.010) & (hairy < 0.5)
    collar = np.stack([np.bincount(step[strip], out[strip][:, c], 256) for c in range(3)], -1) / np.maximum(np.bincount(step[strip], minlength=256), 1)[:, None]
    bare = np.bincount(step[strip], minlength=256) < 6
    collar[bare] = ARM * 0.8
    for _ in range(40):
        collar = (np.roll(collar, 1, 0) + collar * 2 + np.roll(collar, -1, 0)) / 4
    # Both sides of the cut share one colour; at the nape the hair thins out over it.
    above = y - neck_line(where[..., :3].reshape(-1, 3)).reshape(y.shape)
    out = lerp(out, collar[step], (good * (1 - hairy) * smooth(0.011, 0.003, above))[..., None])
    out[throat] = lerp(collar[step[throat]], ARM * 0.9, smooth(1.1, 1.7, row[throat])[:, None])
    fuzz = smooth(0.02, 0.045, z) * np.where(throat, smooth(1.3, 1.0, row), good * (1 - hairy) * smooth(0.02, 0.01, above))
    out = lerp(out, out * [0.5, 0.45, 0.43], 0.8 * fuzz[..., None])

    # Creases painted beside the outer corners go the way of the modelled ones.
    temple = good * smooth(1.25, 0.75, np.hypot((ex - 0.0255) / 0.0115, (ey + 0.001) / 0.0125)) * (z < -0.005) * (1 - hairy)
    plain = (good & (hairy < 0.2)).astype(np.float32)
    flat = blur(np.where(plain[..., None] > 0, out, 0).astype(np.float32), 16) / np.maximum(blur(plain, 16), 1e-3)[..., None]
    out = lerp(out, flat, 0.8 * temple[..., None])

    # --- lids: skin tone carried in from around the oval, then the colour an eye socket has
    speck = blur(rng.normal(0, 1, (SHEET, SHEET)).astype(np.float32), 1)
    speck = speck / speck.std()
    blotch = blur(rng.normal(0, 1, (SHEET, SHEET)).astype(np.float32), 9)
    blotch = blotch / blotch.std()
    for s in (1, -1):
        mine = patch & (side == s)
        q = np.hypot((ex - OVAL['at'][0]) / OVAL['r'][0], (ey - OVAL['at'][1]) / OVAL['r'][1])
        near = good & (side == s) & (z < -0.03) & (q > 1.0) & (q < 1.35) & (hairy < 0.05) & (light > 0.3)
        bearing = np.arctan2((ey - OVAL['at'][1]) / OVAL['r'][1], (ex - OVAL['at'][0]) / OVAL['r'][0]) / (2 * math.pi) % 1
        slot = np.minimum((bearing * 90).astype(int), 89)
        count = np.bincount(slot[near], minlength=90)
        around = np.stack([np.bincount(slot[near], out[near][:, c], 90) for c in range(3)], -1)
        for _ in range(6):
            around = np.roll(around, 1, 0) + 2 * around + np.roll(around, -1, 0)
            count = np.roll(count, 1) + 2 * count + np.roll(count, -1)
        around = around / np.maximum(count, 1)[:, None]
        f = bearing[mine] * 90 - 0.5
        i = np.floor(f).astype(int)
        t = (f - i)[:, None]
        tone = around[i % 90] * (1 - t) + around[(i + 1) % 90] * t
        r, a = row[mine], spin[mine] % 1
        upper = smooth(0.0, 0.05, a) * smooth(0.5, 0.45, a)
        average = around.mean(0)
        tone = lerp(average, tone, smooth(0.1, 0.9, r)[:, None])
        # Thin lid skin is a little darker and ruddier; the crease and the lash line draw the eye's shape.
        tone = tone * lerp(1, np.array([0.80, 0.68, 0.68]), (smooth(0.75, 0.25, r) * (0.45 + 0.4 * upper))[:, None])
        crease = np.exp(-((r - 0.53) / 0.055) ** 2) * upper
        tone = tone * lerp(1, np.array([0.50, 0.38, 0.36]), (0.75 * crease)[:, None])
        bag = np.exp(-((r - 0.78) / 0.12) ** 2) * (1 - upper) * smooth(0.55, 0.65, a) * smooth(0.98, 0.9, a)
        tone = tone * lerp(1, np.array([0.84, 0.76, 0.77]), (0.5 * bag)[:, None])
        line = smooth(0.15, 0.02, r) * (upper * (0.95 - 0.35 * smooth(0.25, 0.48, a)) + (1 - upper) * 0.42 * smooth(0.55, 0.8, a))
        tone = tone * (1 + 0.035 * speck[mine] + 0.03 * blotch[mine])[:, None]
        tone = lerp(tone, np.array([0.016, 0.0085, 0.007]), np.clip(line, 0, 1)[:, None])
        out[mine] = tone

    # Ease the join between painted lid and sculpted skin.
    seam = patch & (row > 0.9) | (good & (np.hypot((ex - OVAL['at'][0]) / OVAL['r'][0], (ey - OVAL['at'][1]) / OVAL['r'][1]) < 1.14) & (z < -0.03))
    cover = blur((patch | good).astype(np.float32), 5)[..., None]
    soft = blur(np.where((patch | good)[..., None], out, 0).astype(np.float32), 5) / np.maximum(cover, 1e-3)
    out = np.where((seam & (hairy < 0.1))[..., None], lerp(out, soft, 0.75), out)
    out = out * (1 + 0.022 * speck * (1 - hairy))[..., None]
    done = known & ~missed
    out = bleed(np.clip(out, 0, 1).astype(np.float32), done, 24)
    out[~bleed(done[..., None].astype(np.float32), done, 24)[..., 0].astype(bool)] = TAIL * 0.5

    # --- relief: hair keeps its strands, skin only a trace of the sculptor's creases
    n = relief * 2 - 1
    n[~good] = [0, 0, 1]
    fine = lerp(0.26, 0.9, hairy)
    fine = np.where(lips > 0.3, 0.55, fine)
    fine = lerp(fine, np.minimum(fine, 0.4), brow)
    fine = np.where(np.abs(x) > 0.06, np.maximum(fine, 0.5), fine)
    q = np.hypot((ex - OVAL['at'][0]) / OVAL['r'][0], (ey - OVAL['at'][1]) / OVAL['r'][1])
    fine = np.where(z < -0.03, fine * smooth(1.0, 1.25, q), fine)
    n[..., :2] *= fine[..., None]
    n[..., 2] = np.sqrt(np.maximum(1 - (n[..., :2] ** 2).sum(-1), 0.05))
    n = bleed(n.astype(np.float32), known, 24)
    n = unit(n.reshape(SHEET // 2, 2, SHEET // 2, 2, 3).mean((1, 3)))

    # Two swatches in a free corner: wet flesh for the lid edges, and lash black.
    free = bleed(known[..., None].astype(np.float32), known, 24)[..., 0] > 0
    spot = None
    for cy in range(24, SHEET - 24, 16):
        for cx in range(24, SHEET - 60, 16):
            if not free[cy - 20:cy + 20, cx - 20:cx + 56].any():
                spot = (cx, cy)
                break
        if spot:
            break
    cx, cy = spot
    out[cy - 20:cy + 20, cx - 20:cx + 18] = np.array([0.30, 0.118, 0.088])
    out[cy - 20:cy + 20, cx + 18:cx + 56] = np.array([0.0075, 0.005, 0.0045])
    flesh, black = (np.array([(cx + d + 0.5) / SHEET, 1 - (cy + 0.5) / SHEET]) for d in (0, 37))
    uv = uv.copy()
    uv[wet] = flesh

    normal = corner_normals(p, faces)
    shade = occlusion(p, normal, faces)
    edges, _ = edges_of(faces)
    shade = spread(shade, edges, 2)
    print('SHADE', np.percentile(shade, [1, 10, 50, 90]).round(2))

    lash, lash_lid, lash_normal = shape['lash'], shape['lash_lid'], shape['lash_normal']
    corner = dict(
        position=np.concatenate([p[faces].reshape(-1, 3), lash.reshape(-1, 3)]),
        normal=np.concatenate([normal[faces].reshape(-1, 3), lash_normal.reshape(-1, 3)]),
        uv=np.concatenate([uv.reshape(-1, 2), np.broadcast_to(black, (lash.shape[0] * 3, 2))]),
        lid=np.concatenate([lid[faces].ravel(), np.repeat(lash_lid, 3)]),
        shade=np.concatenate([shade[faces].ravel(), np.full(lash.shape[0] * 3, 0.2)]),
    )
    write_glb(corner, out, n)


def encode(name, pixels, quality):
    h, w = pixels.shape[:2]
    image = bpy.data.images.new(name, w, h, alpha=False, is_data=True)
    image.colorspace_settings.name = 'Non-Color'
    rgba = np.ones((h, w, 4), np.float32)
    rgba[..., :3] = np.clip(pixels[::-1], 0, 1)
    image.pixels.foreach_set(rgba.ravel())
    path = os.path.join(WORK, name + '.webp')
    image.file_format = 'WEBP'
    image.save(filepath=path, quality=quality)
    png = os.path.join(WORK, name + '.png')
    image.file_format = 'PNG'
    image.save(filepath=png)
    with open(path, 'rb') as f:
        return f.read()


def write_glb(corner, color, relief):
    """Writes the file directly, packed: byte normals and weights, short texture coordinates."""
    pos = corner['position'].astype(np.float32)
    nor = np.zeros((len(pos), 4), np.int8)
    nor[:, :3] = np.round(unit(corner['normal']) * 127)
    tex = np.round(np.clip(np.stack([corner['uv'][:, 0], 1 - corner['uv'][:, 1]], -1), 0, 1) * 65535).astype(np.uint16)
    lid = np.zeros((len(pos), 4), np.uint8)
    lid[:, 0] = np.round(np.clip(corner['lid'], 0, 1) * 255)
    shade = np.zeros((len(pos), 4), np.uint8)
    shade[:, 0] = np.round(np.clip(corner['shade'], 0, 1) * 255)
    key = np.concatenate([np.round(pos * 1e6).astype(np.int64), nor, tex, lid, shade], 1)
    _, first, index = np.unique(key, axis=0, return_index=True, return_inverse=True)
    # Number points in the order triangles use them, which suits the vertex cache and compresses better.
    index = index.ravel()
    _, seen = np.unique(index, return_index=True)
    order = np.argsort(seen)
    rank = np.empty(len(order), np.int64)
    rank[order] = np.arange(len(order))
    index, first = rank[index], first[order]
    assert len(first) < 65536
    chunks = [('pos', pos[first].tobytes()), ('nor', nor[first].tobytes()), ('tex', tex[first].tobytes()), ('lid', lid[first].tobytes()), ('shade', shade[first].tobytes()),
              ('index', index.astype(np.uint16).tobytes()), ('color', encode('seeker-head-color', to_srgb(color), 88)), ('normal', encode('seeker-head-normal', relief * 0.5 + 0.5, 86))]
    views, blob = [], b''
    for name, data in chunks:
        view = dict(buffer=0, byteOffset=len(blob), byteLength=len(data))
        if name in ('nor', 'lid', 'shade'):
            view['byteStride'] = 4
        views.append(view)
        blob += data + bytes(-len(data) % 4)
    n = len(first)
    accessor = lambda view, kind, shape, count=n, **more: dict(bufferView=view, componentType=kind, type=shape, count=count, **more)
    gltf = dict(
        asset=dict(version='2.0', generator='art/seeker/build.py'),
        extensionsUsed=['EXT_texture_webp', 'KHR_mesh_quantization'], extensionsRequired=['EXT_texture_webp', 'KHR_mesh_quantization'],
        scene=0, scenes=[dict(nodes=[0])], nodes=[dict(name='seeker-head', mesh=0)],
        meshes=[dict(name='seeker-head', primitives=[dict(attributes=dict(POSITION=0, NORMAL=1, TEXCOORD_0=2, _LID=3, _SHADE=4), indices=5, material=0)])],
        materials=[dict(name='seeker-head', pbrMetallicRoughness=dict(baseColorTexture=dict(index=0), metallicFactor=0, roughnessFactor=0.55), normalTexture=dict(index=1))],
        textures=[dict(sampler=0, extensions=dict(EXT_texture_webp=dict(source=i))) for i in (0, 1)],
        samplers=[dict(magFilter=9729, minFilter=9987, wrapS=33071, wrapT=33071)],
        images=[dict(name=name, mimeType='image/webp', bufferView=i) for name, i in (('color', 6), ('normal', 7))],
        accessors=[
            accessor(0, 5126, 'VEC3', min=pos[first].min(0).tolist(), max=pos[first].max(0).tolist()),
            accessor(1, 5120, 'VEC3', normalized=True), accessor(2, 5123, 'VEC2', normalized=True),
            accessor(3, 5121, 'SCALAR', normalized=True), accessor(4, 5121, 'SCALAR', normalized=True),
            accessor(5, 5123, 'SCALAR', len(index)),
        ],
        bufferViews=views, buffers=[dict(byteLength=len(blob))],
    )
    head = json.dumps(gltf, separators=(',', ':')).encode()
    head += b' ' * (-len(head) % 4)
    data = struct.pack('<4sIIII', b'glTF', 2, 28 + len(head) + len(blob), len(head), 0x4E4F534A) + head + struct.pack('<II', len(blob), 0x004E4942) + blob
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    with open(OUT, 'wb') as f:
        f.write(data)
    print('SEEKER HEAD', json.dumps(dict(bytes=len(data), triangles=len(index) // 3, vertices=n, **{name: len(d) for name, d in chunks})))


if __name__ == '__main__':
    args = sys.argv[sys.argv.index('--') + 1:]
    if args[0] == 'shape':
        stage_shape()
    elif args[0] == 'bake':
        stage_bake(args[1])
    elif args[0] == 'paint':
        stage_paint()
    else:
        raise SystemExit('Say which stage to run: shape, bake color, bake normal or paint')
