"""All icons on the dark tile the sheet uses, at 200 and at 64 pixels. Writes assets/icons/preview/contact.png.

Same Python as icon_build.py, from unreal/: scripts/icon_preview.py [name ...]"""
import sys; from pathlib import Path; sys.path.insert(0, str(Path(__file__).resolve().parent)); from icon_build import *
names = [n for n in (sys.argv[1:] or JOBS) if (OUT / f'{n}.png').is_file()]; S = 200; cols = 8
def read(p):
    import struct, zlib; b = p.read_bytes(); w, h, _, kind = struct.unpack('>IIBB', b[16:26]); ch = {2: 3, 6: 4}[kind]; i = 8; z = b''
    while i < len(b): n = struct.unpack('>I', b[i:i + 4])[0]; z += b[i + 8:i + 8 + n] if b[i + 4:i + 8] == b'IDAT' else b''; i += n + 12
    raw = np.frombuffer(zlib.decompress(z), np.uint8).reshape(h, 1 + w * ch); assert (raw[:, 0] == 2).all(); return np.cumsum(raw[:, 1:].astype(np.uint32), 0).astype(np.uint8).reshape(h, w, ch) / 255.
def scale(im, s):
    k = im.shape[0]; e = (np.arange(s + 1) * k / s); pre = np.dstack([im[..., :3] * im[..., 3:], im[..., 3:]]); c = np.zeros((k + 1, k + 1, 4)); c[1:, 1:] = pre.cumsum(0).cumsum(1)
    def at(y, x): i, j = np.minimum(y.astype(int), k - 1), np.minimum(x.astype(int), k - 1); fy, fx = (y - i)[:, None, None], (x - j)[None, :, None]; g = lambda a, b: c[np.ix_(a, b)]; return (g(i, j) * (1 - fx) + g(i, j + 1) * fx) * (1 - fy) + (g(i + 1, j) * (1 - fx) + g(i + 1, j + 1) * fx) * fy
    q = at(e, e); return (q[1:, 1:] - q[:-1, 1:] - q[1:, :-1] + q[:-1, :-1]) * (s / k) ** 2 / 1
def tile(im, s):
    q = scale(im, s); q /= max(1, 1); y, x = np.mgrid[0:s, 0:s] / s - .5; g = np.clip(1 - np.hypot(x, y + .1) * 1.5, 0, 1)[..., None]; bg = np.array((.06, .055, .06)) + g * np.array((.13, .12, .11)); return bg * (1 - q[..., 3:]) + q[..., :3]
ims = [read(OUT / f'{n}.png') for n in names]
def grid(s): t = [tile(i, s) for i in ims]; t += [np.zeros((s, s, 3))] * (-len(t) % cols); return np.vstack([np.hstack(t[i:i + cols]) for i in range(0, len(t), cols)])
a, b = grid(S), grid(64); pad = np.zeros((b.shape[0], a.shape[1], 3)); pad[:, :b.shape[1]] = b; (ART / 'preview').mkdir(parents=True, exist_ok=True); wk.write_png(ART / 'preview/contact.png', np.vstack([a, pad])); print(names)
