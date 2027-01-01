"""Small mesh kit for the waystation build. Everything is authored in glTF space: X right, Y up, metres."""
import math

import numpy as np

import textures

LAYOUT = {'cloth': textures.layout(textures.CLOTH), 'hard': textures.layout(textures.HARD)}
HOME = {name: (sheet, span) for sheet, strips in LAYOUT.items() for name, span in strips.items()}
PIXELS = dict(textures.CLOTH + textures.HARD)
SCALE = {'cloth': 1.28, 'hard': 1.5}  # metres covered by one horizontal repeat

V = lambda *p: np.array(p, float)


def unit(a):
    a = np.asarray(a, float)
    return a / np.maximum(np.linalg.norm(a, axis=-1, keepdims=True), 1e-12)


def lerp(a, b, t):
    return a + (b - a) * t


def tint(*c):
    """sRGB dye to the linear multiplier glTF vertex colours use."""
    c = np.array(c if len(c) == 3 else (c[0],) * 3, float)
    return np.where(c <= 0.04045, c / 12.92, ((c + 0.055) / 1.055) ** 2.4)


class Build:
    """Collects parts for the two sheets, with crease-aware normals computed per part."""

    def __init__(self, seed):
        self.rng = np.random.default_rng(seed)
        self.parts = {'cloth': [], 'hard': []}

    def jitter(self, a, b):
        return float(self.rng.uniform(a, b))

    def add(self, strip, pos, faces, uv, color=1.0, crease=40, ao='out'):
        pos, faces, uv = np.asarray(pos, float), np.asarray(faces, int), np.asarray(uv, float)
        color = np.broadcast_to(np.asarray(color, float), pos.shape).copy()
        # Quads that collapse at a pole or a point become triangles, written (a, b, c, a).
        same = lambda i, j: np.linalg.norm(pos[faces[:, i]] - pos[faces[:, j]], axis=1) < 1e-6
        ab, bc, cd = same(0, 1), same(1, 2), same(2, 3)
        faces = np.where(ab[:, None], faces[:, [0, 2, 3, 0]], np.where(bc[:, None], faces[:, [0, 1, 3, 0]], np.where(cd[:, None], faces[:, [0, 1, 2, 0]], faces)))
        faces = faces[~(same(0, 1) | same(1, 2) | same(0, 2))]
        self.parts[HOME[strip][0]].append(dict(pos=pos, faces=faces, uv=uv, color=color, normal=corner_normals(pos, faces, crease), ao=ao))

    def uv(self, strip, u, v):
        v0, v1 = HOME[strip][1]
        return np.stack([np.asarray(u, float), v0 + (v1 - v0) * np.clip(v, 0, 1)], -1)

    # ---------------------------------------------------------------------------------------- shapes

    def sheet(self, strip, pos, u, v, color=1.0, ao='both', crease=80):
        """Grid of points (n, m, 3); u, v broadcast to (n, m)."""
        n, m = pos.shape[:2]
        uv = self.uv(strip, np.broadcast_to(u, (n, m)), np.broadcast_to(v, (n, m)))
        color = np.broadcast_to(np.asarray(color, float), (n, m, 3))
        self.add(strip, pos.reshape(-1, 3), quads(n, m), uv.reshape(-1, 2), color.reshape(-1, 3), crease, ao)

    def tube(self, strip, path, radius, sides=8, color=1.0, caps=True, lobes=0.0, scale=None, wrap=1.0, up=None, arc=1.0, crease=50, ao='out'):
        """Round section along a path. `arc` below 1 keeps only the outward part, for rope laid on a surface."""
        path = np.asarray(path, float)
        n = len(path)
        radius = np.broadcast_to(np.asarray(radius, float), (n,))
        t, s, b = frames(path, up)
        k = np.arange(sides + 1)
        a = (k / sides - 0.5) * 2 * math.pi * arc
        wobble = 1 + lobes * np.sin(a * 2 + self.jitter(0, 6)) + lobes * 0.7 * np.sin(a * 3 + self.jitter(0, 6))
        wobble[-1] = wobble[0] if arc == 1 else wobble[-1]
        ring = np.cos(a)[None, :, None] * s[:, None] + np.sin(a)[None, :, None] * b[:, None]
        pos = path[:, None] + ring * (radius[:, None] * wobble[None])[..., None]
        along = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(path, axis=0), axis=1))])
        u = along[:, None] / (scale or SCALE[HOME[strip][0]]) + self.jitter(0, 1)
        v = np.broadcast_to(k / sides * wrap, (n, sides + 1))
        uv = self.uv(strip, np.broadcast_to(u, v.shape), v)
        color = np.asarray(color, float)
        if color.ndim == 2:
            color = color[:, None]
        color = np.broadcast_to(color, pos.shape)
        self.add(strip, pos.reshape(-1, 3), quads(n, sides + 1), uv.reshape(-1, 2), color.reshape(-1, 3), crease, ao)
        if caps and arc == 1:
            for i, flip in ((0, False), (n - 1, True)):
                p = np.concatenate([path[i][None] + t[i] * (0.12 if flip else -0.12) * radius[i], pos[i, :-1]])
                f = np.array([(0, 1 + j, 1 + (j + 1) % sides, 0) for j in range(sides)])
                q = self.uv(strip, np.concatenate([[0], np.cos(a[:-1])]) * radius[i] / 1.5, 0.5 + np.concatenate([[0], np.sin(a[:-1])]) * 0.3)
                self.add(strip, p, f if flip else f[:, [0, 2, 1, 0]], q, color[i].mean(0) * 0.72, 30, ao)

    def board(self, strip, p0, p1, up, wide, thick, color=1.0, chamfer=0.006, bow=0.0, rough=0.0, taper=1.0, segments=3, v=None):
        """Hewn plank from p0 to p1. `up` faces its broad side; every face samples its own run of grain."""
        segments = segments if bow else min(segments, 2) if rough else 1
        p0, p1 = np.asarray(p0, float), np.asarray(p1, float)
        t = unit(p1 - p0)
        side = unit(np.cross(t, np.asarray(up, float)))
        up = np.cross(side, t)
        w, h, c = wide / 2, thick / 2, min(chamfer, wide * 0.3, thick * 0.3)
        section = [(-w + c, h), (w - c, h), (w, h - c), (w, -h + c), (w - c, -h), (-w + c, -h), (-w, -h + c), (-w, h - c)]
        k = np.linspace(0, 1, segments + 1)
        centre = p0 + (p1 - p0) * k[:, None] + up * (bow * 4 * k * (1 - k))[:, None]
        size = lerp(1, taper, k)
        drift = self.rng.uniform(-rough, rough, (segments + 1, 8, 2))
        pts = np.array([[centre[i] + side * (x * size[i] + drift[i, j, 0]) + up * (y * (0.4 + 0.6 * size[i]) + drift[i, j, 1]) for j, (x, y) in enumerate(section)] for i in range(segments + 1)])
        scale = SCALE[HOME[strip][0]]
        span = scale * PIXELS[strip] / textures.W
        length = np.linalg.norm(p1 - p0)
        pos, faces, uv, shift = [], [], [], self.jitter(0, 1)
        for j in range(8):
            j2 = (j + 1) % 8
            run = min(1, np.linalg.norm(np.subtract(section[j], section[j2])) / span)
            a = self.jitter(0, 1 - run) if v is None or j not in (0, 4) else 0
            run = run if v is None or j not in (0, 4) else 1
            base = len(pos)
            for i in range(segments + 1):
                pos += [pts[i, j], pts[i, j2]]
                uv += [(k[i] * length / scale + shift + j * 0.13, a), (k[i] * length / scale + shift + j * 0.13, a + run)]
            faces += [(base + 2 * i, base + 2 * i + 1, base + 2 * i + 3, base + 2 * i + 2) for i in range(segments)]
        uv = np.array(uv)
        self.add(strip, pos, faces, self.uv(strip, uv[:, 0], uv[:, 1]), color, 25)
        for i, flip in ((0, False), (segments, True)):
            p = np.concatenate([centre[i][None], pts[i]])
            f = np.array([(0, 1 + j, 1 + (j + 1) % 8, 0) for j in range(8)])
            q = self.uv(strip, np.concatenate([[0], [x / 6 for x, _ in section]]), np.concatenate([[0.5], [0.5 + y / max(h, 1e-3) * 0.25 for _, y in section]]))
            self.add(strip, p, f if flip else f[:, [0, 2, 1, 0]], q, np.asarray(color, float) * 0.7, 20)

    def lathe(self, strip, centre, axis, profile, sides=14, color=1.0, scale=None, lobes=None, crease=45, caps=(False, False), ao='out', vs=None, turns=None):
        """Revolve (radius, height) pairs about `axis`. `lobes(angle)` scales the radius; `vs` overrides V per row."""
        axis = unit(np.asarray(axis, float))
        s = unit(np.cross(axis, V(0.3, 0.1, 1) if abs(axis[1]) > 0.9 else V(0, 1, 0)))
        b = np.cross(axis, s)
        profile = np.asarray(profile, float)
        a = np.arange(sides + 1) / sides * 2 * math.pi
        rim = np.ones(sides + 1) if lobes is None else np.array([lobes(x % (2 * math.pi - 1e-9)) for x in a])
        ring = np.cos(a)[:, None] * s + np.sin(a)[:, None] * b
        pos = np.asarray(centre, float) + profile[:, None, :1] * rim[None, :, None] * ring[None] + profile[:, None, 1:] * axis
        run = np.concatenate([[0], np.cumsum(np.linalg.norm(np.diff(profile, axis=0), axis=1))])
        v = (run / max(run[-1], 1e-9) if vs is None else np.asarray(vs, float))[:, None]
        u = a / (2 * math.pi) * (turns or max(1, round(2 * math.pi * profile[:, 0].max() / (scale or SCALE[HOME[strip][0]]) * 4) / 4)) + self.jitter(0, 1)
        shape = (len(profile), sides + 1)
        uv = self.uv(strip, np.broadcast_to(u, shape), np.broadcast_to(v, shape))
        color = np.asarray(color, float)
        if color.ndim == 2:
            color = color[:, None]
        color = np.broadcast_to(color, pos.shape)
        self.add(strip, pos.reshape(-1, 3), quads(*shape), uv.reshape(-1, 2), color.reshape(-1, 3), crease, ao)
        for end, want in zip((0, -1), caps):
            if want:
                p = np.concatenate([[np.asarray(centre, float) + axis * profile[end, 1]], pos[end, :-1]])
                f = np.array([(0, 1 + j, 1 + (j + 1) % sides, 0) for j in range(sides)])
                q = self.uv(strip, np.concatenate([[0], np.cos(a[:-1]) * 0.1]), np.concatenate([[0.5], 0.5 + np.sin(a[:-1]) * 0.4]))
                self.add(strip, p, f if end else f[:, [0, 2, 1, 0]], q, color[end, 0], 20, ao)

    def ball(self, strip, centre, r, color=1.0, sides=10, rows=6, squash=1.0, axis=(0, 1, 0)):
        k = np.linspace(0, math.pi, rows + 1)
        self.lathe(strip, centre, axis, np.stack([np.sin(k) * r, -np.cos(k) * r * squash], -1), sides, color, crease=80)

    def rope(self, p0, p1, sag=0.0, r=0.012, segments=8, sides=5, color=1.0, strip='rope'):
        k = np.linspace(0, 1, segments + 1)[:, None]
        path = lerp(np.asarray(p0, float), np.asarray(p1, float), k) - V(0, 1, 0) * sag * 4 * k * (1 - k)
        self.tube(strip, path, r, sides, color, caps=False, scale=0.55)

    def lash(self, centre, axis, radius, turns=5, r=0.012, color=1.0, steps=8, tail=0.0, cross=0.0):
        """Rope wound round a round member, laid as the visible outer half of the cord."""
        axis, centre = unit(np.asarray(axis, float)), np.asarray(centre, float)
        s = unit(np.cross(axis, V(0.3, 0.2, 1)))
        b = np.cross(axis, s)
        n = turns * steps
        a = np.arange(n + 1) / steps * 2 * math.pi + self.jitter(0, 6)
        h = (np.arange(n + 1) / n - 0.5) * turns * r * 1.9 + self.rng.normal(0, r * 0.13, n + 1)
        out = np.cos(a)[:, None] * s + np.sin(a)[:, None] * b
        path = centre + out * (radius + r * 0.45 + self.rng.normal(0, r * 0.1, n + 1)[:, None]) + axis * h[:, None] + axis * (np.sin(a) * cross)[:, None]
        self.tube('rope', path, r * 1.06, 2, color, caps=False, scale=0.55, up=out, arc=0.60, crease=130)
        if tail:
            end = path[-1] + out[-1] * r
            k = np.linspace(0, 1, 5)[:, None]
            self.tube('rope', end + V(0, -tail, 0) * k + out[-1] * 0.05 * np.sin(k * 3), np.linspace(r, r * 1.25, 5), 4, color, scale=0.55)

    def tassel(self, top, length, color, r=0.03, cap=True):
        top = np.asarray(top, float)
        rows = np.array([(0.25, 0), (0.62, 0.12), (0.5, 0.2), (0.82, 0.55), (1.0, 1.0), (0.1, 0.94)])
        pos = np.stack([rows[:, 0] * r, -rows[:, 1] * length], -1)
        # Strands run down the tassel, so U follows its length.
        sides = 7
        a = np.arange(sides + 1) / sides * 2 * math.pi
        ragged = 1 + 0.16 * np.sin(a * 3 + self.jitter(0, 6))
        p = top + np.stack([pos[:, :1] * np.cos(a) * ragged, np.broadcast_to(pos[:, 1:], (6, sides + 1)), pos[:, :1] * np.sin(a) * ragged], -1)
        shade = np.array([0.9, 1, 0.8, 1, 0.92, 0.4])[:, None, None]
        uv = self.uv('yarn', np.broadcast_to(rows[:, 1:] * length / 0.5, (6, sides + 1)), np.broadcast_to(np.arange(sides + 1) / sides, (6, sides + 1)))
        self.add('yarn', p.reshape(-1, 3), quads(6, sides + 1), uv.reshape(-1, 2), np.broadcast_to(color * shade, p.shape).reshape(-1, 3), 60, 'none')
        if cap:
            self.lathe('copper', top - V(0, length * 0.17, 0), (0, 1, 0), [(r * 0.72, -0.012), (r * 0.78, 0), (r * 0.72, 0.012)], 7, ao='none')


def quads(n, m):
    i, j = np.meshgrid(np.arange(n - 1), np.arange(m - 1), indexing='ij')
    a = (i * m + j).ravel()
    return np.stack([a, a + 1, a + m + 1, a + m], -1)


def frames(path, up=None):
    """Tangents plus a twist-free side and back vector per point, or sides steered by `up`."""
    t = unit(np.gradient(path, axis=0))
    if up is not None:
        up = np.broadcast_to(np.asarray(up, float), path.shape)
        s = unit(up - t * (up * t).sum(1, keepdims=True))
        return t, s, np.cross(t, s)
    s = np.zeros_like(t)
    guess = V(0, 1, 0) if abs(t[0, 1]) < 0.9 else V(1, 0, 0)
    for i in range(len(t)):
        guess = unit(guess - t[i] * guess.dot(t[i]))
        s[i] = guess
    return t, s, np.cross(t, s)


def spline(points, n):
    """Catmull-Rom through the given points."""
    p = np.asarray(points, float)
    p = np.concatenate([[2 * p[0] - p[1]], p, [2 * p[-1] - p[-2]]])
    k = np.linspace(0, len(p) - 3 - 1e-9, n)
    i = k.astype(int)
    f = (k - i)[:, None]
    a, b, c, d = p[i], p[i + 1], p[i + 2], p[i + 3]
    return 0.5 * (2 * b + (c - a) * f + (2 * a - 5 * b + 4 * c - d) * f ** 2 + (3 * b - a - 3 * c + d) * f ** 3)


def corner_normals(pos, faces, crease):
    """Area-weighted normals, smoothed only across edges flatter than `crease` degrees."""
    a, b, c, d = (pos[faces[:, k]] for k in range(4))
    area = np.cross(c - a, d - b)
    tri = faces[:, 3] == faces[:, 0]
    area[tri] = np.cross(b - a, c - a)[tri]
    flat = unit(area)
    _, weld = np.unique(np.round(pos, 5), axis=0, return_inverse=True)
    weld = weld.ravel()[faces]
    owner = np.repeat(np.arange(len(faces)), 4)
    key = weld.ravel()
    extra = np.tile([False, False, False, True], len(faces)) & np.repeat(tri, 4)
    order = np.argsort(key[~extra], kind='stable')
    k, o = key[~extra][order], owner[~extra][order]
    start = np.searchsorted(k, np.arange(key.max() + 1))
    count = np.bincount(k, minlength=key.max() + 1)
    table = np.full((key.max() + 1, count.max()), -1)
    table[k, np.arange(len(k)) - start[k]] = o
    near = table[key]
    same = (flat[near] * flat[owner][:, None]).sum(-1) > math.cos(math.radians(crease))
    total = (area[near] * ((near >= 0) & same)[..., None]).sum(1)
    return unit(total).reshape(len(faces), 4, 3)
