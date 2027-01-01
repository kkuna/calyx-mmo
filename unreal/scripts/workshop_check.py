"""Offline checks for the weaver's workshop, about 3 seconds. Starts neither Unreal nor its build tool.

    python scripts/workshop_check.py
  ground   the heights baked for the loose stones still follow Reach::Height
  walk     a hunter's capsule goes from the clearing through the gate to the loom and explores round the terrace
  fit      every visible stone has a collider under it, and every collider has stone to its top
  cpp      compiles WeaverWorkshop.cpp for syntax against the real engine headers, writing nothing
"""
import array, collections, json, math, os, re, struct, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); sys.path.insert(0, HERE)
import reach_layout as L
SOURCE = os.path.join(ROOT, 'Calyx', 'Source', 'Calyx'); CPP = os.path.join(SOURCE, 'WeaverWorkshop.cpp'); ART = os.path.join(ROOT, 'assets', 'workshop')
RADIUS, HALF, STEP, SLOPE = 38, 92, 45, math.cos(math.radians(44.765))  # CalyxCharacter's capsule and the engine's default step and slope

DUMP = r'''
void Put(const char* K, const WeaverWorkshop::FSlab& S) { printf("[\"%s\",[%f,%f,%f],[%f,%f,%f],[%f,%f,%f]],\n", K, S.At.X, S.At.Y, S.At.Z, S.Rot.Pitch, S.Rot.Yaw, S.Rot.Roll, S.Half.X, S.Half.Y, S.Half.Z); }
int main() { using namespace WeaverWorkshop; printf("[");
  for (const FPiece& P : Blocks) Put("block", Block(P, P.Base, P.Top));
  Put("stair", Stair()); for (const FRound& R : Rounds) Put(R.Radius < 0.2f ? "post" : "round", Shaft(R, 0));
  for (int I = 0; I < 3; ++I) Put("loose", LooseStone(I)); Put("round", Shaft(Drum, DrumLift()));
  for (const FSlab& S : Canopy) Put("canopy", S);
  for (const Reach::FSpot& E : Reach::Edge()) { if (E.Half.X > 0) Put("stone", FSlab{ FVector(E.At.X, E.At.Y, E.Half.Z), FRotator(0, E.Rot.Yaw, 0), E.Half });
    if (E.Kind == Reach::Gate) for (int I = 0; I < 2; ++I) { // the two piers, as ReachSolids() builds them
      const float X = I ? 176.f : -178.f, A = E.Rot.Yaw * 0.0174532925; Put("stone", FSlab{ FVector(E.At.X + X * std::cos(A), E.At.Y + X * std::sin(A), I ? 39 : 155), FRotator(0, E.Rot.Yaw, 0), FVector(I ? 58 : 60, 44, I ? 79 : 195) }); } }
  const FVector P = At(LoomU, LoomV, 0); printf("[\"loom\",[%f,%f,%f],[0,0,0],[0,0,0]]]", P.X, P.Y, P.Z); }'''
_all = []
def dump():
    """What the game will build, from the very code that builds it."""
    if _all: return _all
    own = open(CPP, encoding='utf-8').read().split('// >>> layout')[1].split('// <<< layout')[0]
    with tempfile.TemporaryDirectory() as d:
        src, exe = os.path.join(d, 'w.cpp'), os.path.join(d, 'w.exe'); open(src, 'w', encoding='utf-8').write(L.SHIM + 'typedef char TCHAR;\n' + L.block() + '\nnamespace WeaverWorkshop {\n' + own + '}\n' + DUMP); cl, env = L.msvc()
        r = subprocess.run([cl, '/nologo', '/EHsc', '/std:c++20', '/Fe' + exe, '/Fo' + d + '\\', src], env=env, capture_output=True, text=True, cwd=d); assert r.returncode == 0, r.stdout + r.stderr
        _all.extend(dict(kind=k, at=a, rot=q, half=h) for k, a, q, h in json.loads(subprocess.run([exe], capture_output=True, text=True, check=True).stdout))
    return _all
def solids(): return [s for s in dump() if s['kind'] not in ('loom', 'stone')]
def loom(): return next(s for s in dump() if s['kind'] == 'loom')['at']
def frame(s):
    sp, cp, sy, cy, sr, cr = (f(math.radians(v)) for v in s['rot'] for f in (math.sin, math.cos))
    return s['at'], ((cp * cy, cp * sy, sp), (sr * sp * cy - cr * sy, sr * sp * sy + cr * cy, -sr * cp), (-(cr * sp * cy + sr * sy), cy * sr - cr * sp * sy, cr * cp)), s['half']
class Solid:
    def __init__(s, d): s.kind = d['kind']; s.c, s.ax, s.h = frame(d); s.reach = math.sqrt(sum(x * x for x in s.h)); s.round = s.kind in ('round', 'post')
    def local(s, p): q = [p[k] - s.c[k] for k in range(3)]; return [sum(a[k] * q[k] for k in range(3)) for a in s.ax]
    def distance(s, p):
        if s.round: z = max(0, abs(p[2] - s.c[2]) - s.h[2] + s.h[0]); return max(0, math.hypot(p[0] - s.c[0], p[1] - s.c[1], z) - s.h[0])
        return math.hypot(*(max(0, abs(v) - h) for v, h in zip(s.local(p), s.h)))
    def top(s, x, y):
        """Height of the walkable upper face above a spot, or None."""
        n = s.ax[2]
        if s.round or n[2] < SLOPE: return None
        z = s.c[2] + n[2] * s.h[2] + (s.h[2] * (n[0] ** 2 + n[1] ** 2) - n[0] * (x - s.c[0]) - n[1] * (y - s.c[1])) / n[2]; q = s.local((x, y, z))
        return z if abs(q[0]) <= s.h[0] + .01 and abs(q[1]) <= s.h[1] + .01 else None

X0, Y0, NX, NY, GRID = -600, -3560, 81, 103, 20
class Meadow:
    """Reach::Height, which is also the collision ground."""
    def __init__(s): import workshop_bake; s.z = workshop_bake.heights([(X0 + i * GRID, Y0 + j * GRID) for j in range(NY) for i in range(NX)])
    def __call__(s, x, y): u, v = (x - X0) / GRID, (y - Y0) / GRID; i, j = int(u), int(v); u -= i; v -= j; g = lambda a, b: s.z[(j + b) * NX + i + a]; return (g(0, 0) * (1 - u) + g(1, 0) * u) * (1 - v) + (g(0, 1) * (1 - u) + g(1, 1) * u) * v
def stand(W, ground, x, y, z):
    """Floor height reached when a hunter whose feet are at z moves to x, y. None when something is in the way."""
    near = [s for s in W if math.hypot(x - s.c[0], y - s.c[1]) < s.reach + 60]; tops = [t for t in [ground(x, y)] + [s.top(x, y) for s in near] if t is not None and t <= z + STEP]
    if not tops: return None
    feet = max(tops); base = max(feet, z) if feet < z - STEP else feet
    for s in near:  # the body above step height
        if s.kind != 'stair' and any(s.distance((x, y, base + STEP + RADIUS * .5 + k * 21)) < RADIUS - 1 for k in range(5)): return None
    return feet
def walk():
    W = [Solid(s) for s in dump() if s['kind'] not in ('canopy', 'loom')]; ground = Meadow(); seat = loom(); gaps = []
    def path(points, z):
        """Straight runs in 4 cm steps. Returns final height and the largest rise and fall in one step."""
        rise = fall = 0
        for a, b in zip(points, points[1:]):
            n = math.ceil(math.dist(a, b) / 4)
            for i in range(1, n + 1):
                x, y = a[0] + (b[0] - a[0]) * i / n, a[1] + (b[1] - a[1]) * i / n; f = stand(W, ground, x, y, z); assert f is not None, 'blocked at %.0f %.0f, feet at %.0f' % (x, y, z); rise, fall = max(rise, f - z), max(fall, z - f); z = f
        return z, rise, fall
    way = [(330, -1540), (330, -1880), (240, -2240), (250, -2700), tuple(seat[:2])]  # the trodden path in EmeraldReach.cpp, then up
    z, rise, _ = path(way, 0); assert abs(z - 165) < .5, z; assert rise < 5, 'the stair jolts by %.1f cm' % rise
    z, _, drop = path(way[::-1], 165); assert abs(z) < 1 and drop < 5, (z, drop)
    for side in (-75, 75): z, r, _ = path([(250 + side, -2250), (250 + side, -2580), (250, -2680)], 0); assert abs(z - 165) < .5 and r < 5, (side, z, r)
    for s in W:
        if s.kind == 'stair' or s.top(*seat[:2]) is not None: continue
        gaps.append(min(s.distance((seat[0], seat[1], seat[2] + RADIUS + k * 18)) for k in range(7)) - RADIUS); assert gaps[-1] > 15, (s.kind, s.c, gaps[-1])
    # explore everything reachable without jumping
    CELL = 20; start = (16, -85); seen = {start: 0.}; todo = collections.deque([start])
    while todo:
        i, j = todo.popleft(); z = seen[(i, j)]
        for di, dj in ((1, 0), (-1, 0), (0, 1), (0, -1)):
            q = (i + di, j + dj)
            if q in seen or not (-520 < q[0] * CELL < 920 and -3480 < q[1] * CELL < -1650): continue
            f = stand(W, ground, q[0] * CELL, q[1] * CELL, z)
            if f is not None: seen[q] = f; todo.append(q)
    spots = [(i * CELL, j * CELL, z) for (i, j), z in seen.items()]; deck = sum(abs(z - 165) < 1 and -2600 > y > -3100 and -20 < x < 420 for x, y, z in spots); assert deck > 120, deck
    for name, x, y in (('left of the terrace', -180, -2900), ('right of the terrace', 560, -2900), ('behind it', 160, -3200)): assert any(abs(a - x) < 25 and abs(b - y) < 25 for a, b, _ in spots), 'cannot reach ' + name
    for x, y, z in spots: assert z >= ground(x, y) - .1, 'under the meadow at %d %d' % (x, y)
    # wherever a hunter can step or fall, they can get back to the clearing
    for (i, j) in [(round(a / CELL), round(b / CELL)) for a, b in ((-180, -2900), (560, -2900), (160, -3200))]:
        back = {(i, j): ground(i * CELL, j * CELL)}; todo = collections.deque(back)
        while todo and start not in back:
            p = todo.popleft()
            for di, dj in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                q = (p[0] + di, p[1] + dj)
                if q in back or q not in seen: continue
                f = stand(W, ground, q[0] * CELL, q[1] * CELL, back[p])
                if f is not None: back[q] = f; todo.append(q)
        assert start in back, 'no way back from %d %d' % (i * CELL, j * CELL)
    return 'through the gate to the loom and back, stair rises %.1f cm in 4 at most, %.0f cm clear around the hunter at the loom, %d spots explored, no dead ends' % (rise, min(gaps), len(spots))
def fit():
    import workshop_bake; rows = list(range(-67, -44)); heights = dict(zip(rows, workshop_bake.heights([(200, 50 * k) for k in rows])))  # buried stone needs no collider
    W = [Solid(s) for s in solids() if s['kind'] in ('block', 'stair', 'round', 'loose')]; d = open(os.path.join(ART, 'mesh', 'SM_WorkshopStone.lod0.reach'), 'rb').read(); nv = struct.unpack_from('<I', d, 24)[0]; a = array.array('f'); a.frombytes(d[32:32 + nv * 12])
    P = [(a[i] + 200, a[i + 1] - 2850, a[i + 2] + 165) for i in range(0, len(a), 3)]; P = [p for p in P if p[2] > heights.get(round(p[1] / 50), 0)]; far = [min(s.distance(p) for s in W) for p in P]
    bad = [p for p, x in zip(P, far) if x > 16]; assert len(bad) < .01 * len(P), '%d of %d stone corners stand clear of every collider, such as %s' % (len(bad), len(P), bad[:3]); tops = []
    for s in W:
        if s.kind == 'stair' or (s.kind == 'block' and s.h[2] * 2 > 160 + 1e-3 and s.h[0] < 90 and s.h[1] < 12): continue
        q = [s.local(p) for p in P]; inside = [v[2] for v in q if abs(v[0]) < s.h[0] + 3 and abs(v[1]) < s.h[1] + 3 and v[2] < s.h[2] + 12]
        if s.c[2] > 165 and abs(s.c[1] + 3000) < 12 and not s.round: continue  # bench: checked against the frame below
        tops.append(abs(max(inside) - s.h[2])); assert tops[-1] < 16, (s.kind, s.c, tops[-1])
    d = open(os.path.join(ART, 'mesh', 'SM_WorkshopFrame.lod0.reach'), 'rb').read(); nv = struct.unpack_from('<I', d, 24)[0]; a = array.array('f'); a.frombytes(d[32:32 + nv * 12]); F = [(a[i], a[i + 1], a[i + 2]) for i in range(0, len(a), 3)]
    bench = collections.Counter(round(z) for x, y, z in F if abs(x + 36) < 80 and abs(y + 130) < 20 and 85 < z < 105); assert bench and any(abs(z - 98) < 9 for z in bench), bench
    return 'stone within %.0f cm of its colliders, tops within %.0f cm' % (sorted(far)[int(.99 * len(far))], max(tops))
def ground():
    r = subprocess.run([sys.executable, '-B', os.path.join(HERE, 'workshop_bake.py'), '--check'], capture_output=True, text=True); assert r.returncode == 0, r.stdout + r.stderr; return ' '.join(r.stdout.split('\n')).strip()
def cpp():
    """As reach_check.py does it, with the flags of the last real build."""
    UE = r'C:\Program Files\Epic Games\UE_5.9\Engine'; trial = os.path.join(ROOT, 'Calyx', 'Intermediate', 'Build', 'Win64'); cl, env = L.msvc(); dirs = os.path.join(trial, 'x64', 'UnrealEditor', 'Development', 'Calyx'); shared = open(os.path.join(dirs, 'Calyx.Shared.rsp'), encoding='utf-8').read(); pch = os.path.join(trial, 'x64', 'CalyxEditor', 'Development', 'UnrealEd', 'SharedPCH.UnrealEd.Project.ValApi.ValExpApi.Cpp20.h')
    with tempfile.TemporaryDirectory() as d:
        rsp = os.path.join(d, 'check.rsp')
        with open(rsp, 'w', encoding='utf-8') as f: f.write(f'"{CPP}"\n/Zs\n/I"{SOURCE}"\n/FI"{pch}"\n/FI"{os.path.join(dirs, "Definitions.Calyx.h")}"\n' + (f'/Yu"{pch}"\n/Fp"{pch}.pch"\n' if os.path.exists(pch + '.pch') else '') + shared.replace('\n/c\n', '\n') + '\n/nologo\n/TP\n/GR-\n/std:c++20\n/wd5054\n')
        r = subprocess.run([cl, '@' + rsp], cwd=UE + r'\Source', env=env, capture_output=True, text=True, errors='ignore', timeout=100)
    bad = [x for x in (r.stdout + r.stderr).splitlines() if 'error' in x or 'WeaverWorkshop.cpp(' in x]; assert r.returncode == 0, '\n'.join(bad[:25] or [r.stdout[-1500:]]); return 'no errors' + (', but:\n' + '\n'.join(bad[:10]) if bad else ' or warnings')
if __name__ == '__main__':
    todo = dict(ground=ground, walk=walk, fit=fit, cpp=cpp)
    if len(sys.argv) == 2: print(todo[sys.argv[1]]()); sys.exit()
    with ThreadPoolExecutor(4) as ex: done = {k: ex.submit(subprocess.run, [sys.executable, '-B', os.path.abspath(__file__), k], capture_output=True, text=True) for k in todo}
    for k, f in done.items(): r = f.result(); print(('PASS ' if r.returncode == 0 else 'FAIL ') + k + ': ' + (r.stdout.strip() if r.returncode == 0 else (r.stdout + r.stderr)[-1800:]))
    sys.exit(any(f.result().returncode for f in done.values()))
