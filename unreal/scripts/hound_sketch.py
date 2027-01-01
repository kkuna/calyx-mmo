"""Cheap CPU look at posed frames from hound_check.py: lit point splats, no GPU, a few seconds.
python scripts/hound_sketch.py <out.png>. Needs numpy only; assets/hound/work/color.rgb is the colour map as raw 2048 px RGB."""
import json, os, sys
import struct, zlib
import numpy as np
A = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', 'assets', 'hound'); man = json.load(open(A + '/export/hound_parts.json')); blob = open(A + '/export/hound_parts.bin', 'rb').read(); D = json.load(open(A + '/work/frames.json'))
tex = np.fromfile(A + '/work/color.rgb', np.uint8).reshape(2048, 2048, 3) / 255.; flat = dict(Steel=(.5, .5, .5), Dark=(.2, .21, .23), Rubber=(.13, .13, .14), Copper=(.75, .45, .3), Spring=(.9, .35, .1), Eye=(.1, 1, .85), Spark=(1, .6, .2)); parts = {}
for n, e in man['parts'].items():
    P, N, C = [], [], []
    for s in e['sections']:
        v = np.frombuffer(blob, '<f4', s['vertices'] * 8, s['offset']).reshape(-1, 8); t = np.frombuffer(blob, '<u4', s['triangles'] * 3, s['offset'] + s['vertices'] * 32).reshape(-1, 3); q = v[t]
        fn = np.cross(q[:, 1, :3] - q[:, 0, :3], q[:, 2, :3] - q[:, 0, :3]); good = (fn * q[:, :, 3:6].sum(1)).sum(1); a = np.linalg.norm(fn, axis=1); bad = a[good > 0].sum() / max(a.sum(), 1e-9)
        if bad > .03: print('WINDING', n, s['material'], f'{bad:.1%} of area faces the wrong way')
        k = np.maximum(1, (a * 1.3).astype(int)); k = np.minimum(k, 400); i = np.repeat(np.arange(len(t)), k); r = np.random.default_rng(1).random((len(i), 2)); f = r.sum(1) > 1; r[f] = 1 - r[f]; b = np.stack([1 - r.sum(1), r[:, 0], r[:, 1]], 1); w = (q[i] * b[:, :, None]).sum(1)
        P.append(w[:, :3]); N.append(w[:, 3:6]); uv = (w[:, 6:8] % 1 * 2047).astype(int); C.append(tex[uv[:, 1], uv[:, 0]] if s['material'] == 'Hound' else np.tile(flat[s['material']], (len(w), 1)))
    parts[n] = tuple(map(np.concatenate, (P, N, C)))
def rot(q, v): u = np.array(q[:3]); t = 2 * np.cross(u, v); return v + q[3] * t + np.cross(u, t)
def draw(f, d, W=640, H=430, S=1.9):
    d = np.array(d, float); d /= np.linalg.norm(d); r = np.cross([0, 0, 1], d); r /= np.linalg.norm(r); u = np.cross(d, r); r = -r   # Unreal is left-handed
    im = np.full((H * W, 3), .62); z = np.full(H * W, -1e9)
    for m, p in zip(D['mesh'], f['p']):
        if not p[9]: continue
        v, n, c = parts[m]; v = rot(p[3:7], v * [p[7], p[8], p[8]]) + p[:3]; n = rot(p[3:7], n); k = n @ d > 0; v, n, c = v[k], n[k], c[k]
        x = (W / 2 + v @ r * S).astype(int); y = (H * .62 - (v @ u - 60 * u[2]) * S).astype(int); ok = (x >= 0) & (x < W) & (y >= 0) & (y < H); i = (y * W + x)[ok]; q = (v @ d)[ok]; L = (.35 + .75 * np.clip(n @ [.35, -.45, .82], 0, 1))[ok, None] * c[ok]; o = np.argsort(q); i, q, L = i[o], q[o], L[o]; g = np.zeros(H * W, int) - 1; g[i] = np.arange(len(i)); h = g >= 0; j = g[h]; s = q[j] > z[h]; idx = np.where(h)[0][s]; z[idx] = q[j][s]; im[idx] = L[j][s]
    return (np.clip(im, 0, 1).reshape(H, W, 3) * 255).astype(np.uint8)
def at(s, t): return min((f for f in D['frames'] if f['s'] == s), key=lambda f: abs(f['t'] - t))
side, q = (0, 1, .12), (1, .9, .4); cells = [(at('idle', 0), side), (at('idle', 0), q), (at('idle', 0), (1, 0, .1)), (at('trot', 2.5), side), (at('attack', 1.05), q), (at('attack', 1.38), q), (at('broken', 1.9), q), (at('stun', 1.8), side), (at('death', 2.3), side)]
ims = [draw(*c) for c in cells]; S = np.concatenate([np.concatenate(ims[i:i + 3], 1) for i in (0, 3, 6)]); H, W = S.shape[:2]
ch = lambda k, b: struct.pack('>I', len(b)) + k + b + struct.pack('>I', zlib.crc32(k + b)); open(sys.argv[1], 'wb').write(b'\x89PNG\r\n\x1a\n' + ch(b'IHDR', struct.pack('>IIBBBBB', W, H, 8, 2, 0, 0, 0)) + ch(b'IDAT', zlib.compress(b''.join(b'\0' + r.tobytes() for r in S), 6)) + ch(b'IEND', b''))
