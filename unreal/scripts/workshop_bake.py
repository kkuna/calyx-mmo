"""Finds the meadow's height under the workshop's loose stones, and fits its camera panels to the shade cloth.

    python scripts/workshop_bake.py            rewrite the baked block in WeaverWorkshop.cpp and assets/workshop/site.json
    python scripts/workshop_bake.py --check    change nothing, fail if the terrain has moved since

Plain Python and the MSVC the project already builds with, about 2 seconds. Reads Reach::Height straight out of
EmeraldReach.cpp through reach_layout.py. Run it after any change to the terrain near the workshop, then
assets/workshop/export_workshop.ts, which drops the fallen stones onto the same ground. Nothing here starts Unreal.
"""
import json, math, os, re, subprocess, sys, tempfile
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); sys.path.insert(0, HERE)
import reach_layout as L
CPP = os.path.join(ROOT, 'Calyx', 'Source', 'Calyx', 'WeaverWorkshop.cpp'); SITE = os.path.join(ROOT, 'assets', 'workshop', 'site.json')
CANOPY = os.path.join(os.path.dirname(ROOT), 'packages', 'shared', 'src', 'waystationCanopy.ts')
FLOOR = (200., -2850., 165.)
LOOSE = {'DrumGround': (-4.9, -2.2), 'StoneGroundA': (4.3, 1.3), 'StoneGroundB': (3.7, 3.3), 'StoneGroundC': (-4.2, 3.3)}  # web metres

def heights(points):
    """Reach::Height at each point, compiled from the source as it stands."""
    body = 'int main() { double X, Y; while (scanf("%lf %lf", &X, &Y) == 2) printf("%.3f\\n", (double)Reach::Height(FVector2D(X, Y))); }'
    with tempfile.TemporaryDirectory() as d:
        src, exe = os.path.join(d, 'h.cpp'), os.path.join(d, 'h.exe'); open(src, 'w', encoding='utf-8').write(L.SHIM + L.block() + body); cl, env = L.msvc()
        r = subprocess.run([cl, '/nologo', '/O2', '/EHsc', '/std:c++20', '/Fe' + exe, '/Fo' + d + '\\', src], env=env, capture_output=True, text=True, cwd=d)
        if r.returncode: sys.exit(r.stdout + r.stderr)
        out = subprocess.run([exe], input=''.join('%f %f\n' % p for p in points), capture_output=True, text=True, check=True).stdout
    return [float(x) for x in out.split()]

dot = lambda a, b: sum(x * y for x, y in zip(a, b)); add = lambda a, b, k=1: tuple(x + k * y for x, y in zip(a, b))
cross = lambda a, b: (a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0])
def unit(a): n = math.sqrt(dot(a, a)); return tuple(x / n for x in a)
def plane(ps):
    """Least squares z = a x + b y + c, as (a, b, centroid)."""
    n = len(ps); m = tuple(sum(p[k] for p in ps) / n for k in range(3)); q = [add(p, m, -1) for p in ps]; s = lambda i, j: sum(p[i] * p[j] for p in q)
    d = s(0, 0) * s(1, 1) - s(0, 1) ** 2; return (s(0, 2) * s(1, 1) - s(1, 2) * s(0, 1)) / d, (s(1, 2) * s(0, 0) - s(0, 2) * s(0, 1)) / d, m
def axes(pitch, yaw, roll):
    """FRotationMatrix, so the check below uses Unreal's own convention."""
    sp, cp, sy, cy, sr, cr = (f(math.radians(v)) for v in (pitch, yaw, roll) for f in (math.sin, math.cos))
    return (cp * cy, cp * sy, sp), (sr * sp * cy - cr * sy, sr * sp * sy + cr * cy, -sr * cp), (-(cr * sp * cy + sr * sy), cy * sr - cr * sp * sy, cr * cp)
def slab(ps, along, thick):
    """A thin box lying in the plane through ps, turned to run `along`."""
    a, b, m = plane(ps); n = unit((-a, -b, 1)); x = unit(add(along, n, -dot(along, n))); y = cross(n, x)
    lo, hi = zip(*((min(dot(add(p, m, -1), e) for p in ps), max(dot(add(p, m, -1), e) for p in ps)) for e in (x, y)))
    c = add(add(m, x, (lo[0] + hi[0]) / 2), y, (lo[1] + hi[1]) / 2)
    pitch, yaw = math.atan2(x[2], math.hypot(x[0], x[1])), math.atan2(x[1], x[0]); side = (-math.sin(yaw), math.cos(yaw), 0); roll = math.atan2(dot(n, side), dot(y, side))
    rot = tuple(math.degrees(v) for v in (pitch, yaw, roll)); got = axes(*rot); assert all(abs(u - v) < 1e-6 for e, g in zip((x, y, n), got) for u, v in zip(e, g)), 'rotation convention'
    return c, rot, ((hi[0] - lo[0]) / 2, (hi[1] - lo[1]) / 2, thick)

def ground():
    points = [(FLOOR[0] + 100 * v, FLOOR[1] - 100 * u) for u, v in LOOSE.values()]; return dict(zip(LOOSE, heights(points)))
def canopy():
    text = open(CANOPY, encoding='utf-8').read(); cols = int(re.search(r'CANOPY_COLUMNS = (\d+)', text).group(1)); v = [float(x) for x in re.findall(r'-?\d+(?:\.\d+)?', text.split('Float32Array([')[1].split('])')[0])]
    ps = [(FLOOR[0] + 100 * v[i + 2], FLOOR[1] - 100 * v[i], FLOOR[2] + 100 * v[i + 1]) for i in range(0, len(v), 3)]; rows = len(ps) // cols; cut = lambda n, k: [round((n - 1) * i / k) for i in range(k + 1)]; out = []; off = 0
    rs, cs = cut(rows, 5), cut(cols, 3)
    for r0, r1 in zip(rs, rs[1:]):
        for c0, c1 in zip(cs, cs[1:]):
            part = [ps[r * cols + c] for r in range(r0, r1 + 1) for c in range(c0, c1 + 1)]; a, b, m = plane(part); off = max(off, max(abs(m[2] + a * (p[0] - m[0]) + b * (p[1] - m[1]) - p[2]) for p in part))
            out.append(slab(part, add(ps[r0 * cols + c1], ps[r0 * cols + c0], -1), 4))
    return out, off
def block():
    loose = ground(); panels, off = canopy(); num = lambda v: ('%.1f' % v).replace('-0.0', '0.0')
    row = lambda s: '\t{ ' + ', '.join('{%s}' % ', '.join(num(v) for v in part) for part in s) + ' },\n'
    text = '// >>> baked by scripts/workshop_bake.py from Reach::Height and the web canopy. Do not edit by hand.\n'
    text += '/** Height of the meadow where each loose piece lies. */\nconstexpr float ' + ', '.join('%s = %s' % (k, num(v) + 'f') for k, v in loose.items()) + ';\n'
    text += '/** The shade cloth, for the camera only. */\nconst FSlab Canopy[] = {\n' + ''.join(map(row, panels)) + '};\n// <<< baked'
    return text, loose, off, len(panels)

if __name__ == '__main__':
    text, loose, off, np = block(); src = open(CPP, encoding='utf-8').read(); head, rest = src.split('// >>> baked', 1); tail = rest.split('// <<< baked', 1)[1]; fresh = head + text + tail
    nums = lambda s: [float(x) for x in re.findall(r'-?\d+\.\d+', s)]
    print('meadow heights %s, %d canopy panels within %.1f cm of the cloth' % (', '.join('%.0f' % v for v in loose.values()), np, off))
    if '--check' in sys.argv:
        old, new = nums(rest.split('// <<< baked')[0]), nums(text); drift = max((abs(a - b) for a, b in zip(old, new)), default=0)
        if len(old) != len(new) or drift > 1: sys.exit('STALE: the terrain or the canopy has moved (by up to %.1f). Run workshop_bake.py, then export_workshop.ts' % drift)
        print('baked block is current'); sys.exit()
    open(CPP, 'w', encoding='utf-8', newline='\n').write(fresh); json.dump(dict(floor=FLOOR, ground=loose), open(SITE, 'w'), indent=1); print('wrote', CPP)
