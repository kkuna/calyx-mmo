"""Read Manny's reference skeleton straight out of the .uasset, so Blender can match it without opening Unreal.

python scripts/seeker_refpose.py            -> assets/seeker/source/manny_refpose.json
Component-space transforms are in Unreal's axes: centimetres, +Y forward, +X the character's left, +Z up.
"""
import json, struct, sys
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
SRC = ROOT / 'Calyx/Content/Characters/Mannequins/Meshes/SKM_Manny_Simple.uasset'
OUT = ROOT / 'assets/seeker/source/manny_refpose.json'

def names(b):
    for at in range(20, 4000):
        count, off = struct.unpack_from('<ii', b, at)
        if not (100 < count < 20000 and 100 < off < len(b) - 100): continue
        out, p = [], off
        try:
            for _ in range(count):
                n, = struct.unpack_from('<i', b, p); p += 4
                if n > 0: s = b[p:p + n - 1].decode('ascii'); p += n
                elif n < 0: s = b[p:p - 2 * n - 2].decode('utf-16le'); p += -2 * n
                else: raise ValueError
                if len(s) > 1024: raise ValueError
                out.append(s); p += 4
            if 'pelvis' in out: return out
        except Exception: pass
    raise SystemExit('name table not found')

def qmul(a, b):
    ax, ay, az, aw = a; bx, by, bz, bw = b
    return (aw*bx+ax*bw+ay*bz-az*by, aw*by-ax*bz+ay*bw+az*bx, aw*bz+ax*by-ay*bx+az*bw, aw*bw-ax*bx-ay*by-az*bz)
def qrot(q, v):
    x, y, z, w = q; t = [2*(y*v[2]-z*v[1]), 2*(z*v[0]-x*v[2]), 2*(x*v[1]-y*v[0])]
    return (v[0]+w*t[0]+y*t[2]-z*t[1], v[1]+w*t[1]+z*t[0]-x*t[2], v[2]+w*t[2]+x*t[1]-y*t[0])

def main():
    b = SRC.read_bytes(); N = names(b); root = N.index('root'); best = None
    at = -1
    while True:
        at = b.find(struct.pack('<iii', root, 0, -1), at + 1)
        if at < 0: break
        count, = struct.unpack_from('<i', b, at - 4)
        if not 20 < count < 400: continue
        for exported in (True, False):
            p, bones = at, []
            try:
                for i in range(count):
                    idx, num, parent = struct.unpack_from('<iii', b, p); p += 12
                    if exported:
                        n, = struct.unpack_from('<i', b, p); p += 4
                        if not 0 <= n < 200: raise ValueError
                        p += n
                    if not -1 <= parent < max(i, 1): raise ValueError
                    bones.append((N[idx] + (f'_{num-1}' if num else ''), parent))
                m, = struct.unpack_from('<i', b, p); p += 4
                if m != count: raise ValueError
                poses = []
                for i in range(count):
                    v = struct.unpack_from('<10d', b, p); p += 80
                    if abs(sum(c*c for c in v[:4]) - 1) > 1e-3: raise ValueError
                    poses.append(v)
                best = (bones, poses); break
            except (ValueError, IndexError, struct.error): continue
        if best: break
    if not best: raise SystemExit('reference skeleton not found')
    out, cs = [], []
    for (name, parent), v in zip(*best):
        q, t, s = v[:4], v[4:7], v[7:]
        if parent < 0: Q, T = q, t
        else:
            PQ, PT = cs[parent]; r = qrot(PQ, t); Q, T = qmul(PQ, q), tuple(PT[k] + r[k] for k in range(3))
        cs.append((Q, T)); out.append(dict(name=name, parent=parent, q=list(Q), t=list(T), local_q=list(q), local_t=list(t), s=list(s)))
    OUT.parent.mkdir(parents=True, exist_ok=True); OUT.write_text(json.dumps(out, indent=0))
    for o in out: print(f"{o['name']:<22}{out[o['parent']]['name'] if o['parent']>=0 else '-':<20}" + ' '.join(f'{x:8.2f}' for x in o['t']) + '  s ' + ' '.join(f'{x:.3g}' for x in o['s']))
main()
