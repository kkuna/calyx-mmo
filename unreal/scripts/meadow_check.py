"""Offline checks for the meadow. Starts neither Unreal nor its build tool. Run meadow_build.py first.

python scripts/meadow_check.py [source.cpp]     all of them, side by side, in under a minute
  mesh     sound geometry, colours the runtime repaint understands, no red outside the poppies
  layout   plant budget, clear paths, height beside the machine, triangles in view against the older meshes
  import   runs meadow_import.py against the stand-in editor of reach_check.py
  cpp      compiles EmeraldReach.cpp for syntax against the real engine headers, writing nothing
"""
import array, inspect, math, os, struct, subprocess, sys, types
from concurrent.futures import ThreadPoolExecutor
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); sys.path.insert(0, HERE); import reach_check as RC, meadow_layout as ML
MEADOW, REACH = (os.path.join(ROOT, 'assets', d) for d in ('meadow', 'reach')); WORK = os.path.join(MEADOW, 'work'); REAL = RC.L.CPP; BUDGET = 72369  # plants before this pass
os.makedirs(os.path.join(WORK, 'layout'), exist_ok=True)
def path(name, lod): return os.path.join(MEADOW if 'Meadow' in name else REACH, 'mesh', f'{name}.lod{lod}.reach')
def read(name, lod):
    d = open(path(name, lod), 'rb').read(); nv, nt = struct.unpack_from('<II', d, 24); o = 32; out = []
    for w in (3, 3, 2, 4): a = array.array('f'); a.frombytes(d[o:o + nv * w * 4]); o += nv * w * 4; out.append(list(zip(*[iter(a)] * w)))
    t = array.array('I'); t.frombytes(d[o:o + nt * 12]); return out + [list(zip(*[iter(t)] * 3))]
def mesh(_):
    names = sorted({f.split('.')[0] for f in os.listdir(os.path.join(MEADOW, 'mesh'))}); assert len(names) == 12, names; notes = []
    for n in names:
        tri = []; tops = []
        for lod in range(3):
            p, nn, uv, c, t = read(n, lod); tri.append(len(t)); tops.append(max(x[2] for x in p)); assert all(math.isfinite(v) for x in p + nn for v in x) and max(map(max, t)) < len(p), n
            assert all(.98 < math.hypot(*x) < 1.02 for x in nn) and min(x[2] for x in p) > -3 and max(x[2] for x in p) < 112, (n, 'normals or height')
            assert all(0 <= v <= 1 for x in c for v in x) and max(x[3] for x in c if 1) > .8, (n, 'colour or wind'); assert all(k[3] < .12 for q, k in zip(p, c) if q[2] < 1), (n, 'a root sways')
            red = sum(k[0] * 255 > 110 and k[0] > k[1] * 1.5 for k in c); assert (red > 0) == ('Poppy' in n), (n, lod, 'red vertices', red)
        assert tri[0] > tri[1] > tri[2] and max(tops) - min(tops) < (24 if 'Blade' not in n else 40), (n, tri, tops); notes.append(f"{n[9:]} {'/'.join(map(str, tri))}")
    return 'triangles per LOD: ' + ', '.join(notes)
def layout(cpp):
    kinds, meshes, rows = ML.main(cpp, 'check'); first = kinds.index('GrassA'); plants = [r for r in rows if r[0] >= first]; assert len(plants) <= BUDGET, len(plants); tri = {}; top = {}
    def tris(m, l):
        while (m, l) not in tri:
            if os.path.exists(path(m, l)): tri[m, l] = len(read(m, l)[4])
            else: l -= 1
        return tri[m, l]
    def height(m): return top.setdefault(m, max(x[2] for x in read(m, 0)[0]))
    ways = [((1740, 60), (2780, 180)), ((330, -1540), (330, -1880)), ((330, -1880), (215, -2240)), ((4450, 275), (4560, 500))]; near = 1e9; tall = [0, 0]
    def seg(x, y, a, b): dx, dy = b[0] - a[0], b[1] - a[1]; q = min(1, max(0, ((x - a[0]) * dx + (y - a[1]) * dy) / (dx * dx + dy * dy))); return math.hypot(x - a[0] - q * dx, y - a[1] - q * dy)
    views = {'opening': (-1400, 48, 0), 'gate': (180, -949, -85), 'creek': (2167, -736, -15)}; sums = {v: [0, 0] for v in views}
    for r in plants:
        k = kinds[int(r[0])]; m = meshes[k][int(r[10])]; old = 'SM_Reach' + k; x, y = r[1:3]; near = min([near] + [seg(x, y, *w) for w in ways])
        if math.hypot(x - 300, y) < 500: tall = [max(tall[0], height(old) * r[9]), max(tall[1], height(m) * r[9])]
        for v, (ex, ey, yaw) in views.items():
            d = math.hypot(x - ex, y - ey)
            if d > 6400 or math.cos(math.radians(yaw)) * (x - ex) + math.sin(math.radians(yaw)) * (y - ey) < d * .75: continue
            for i, q in enumerate((old, m)): sums[v][i] += tris(q, sum(d > s * 100 for s in ML.switch(q)))
    assert near >= 54.9, near; assert tall[1] <= tall[0] * 1.15 + 4, tall; assert all(b < 2 * a for a, b in sums.values()), sums
    return f'{len(plants)} plants of {BUDGET}; paths clear by {near:.0f} cm; beside the machine at most {tall[1]:.0f} cm (older meshes {tall[0]:.0f}); thousand triangles in view, older > new: ' + ', '.join(f'{v} {a / 1000:.0f} > {b / 1000:.0f}' for v, (a, b) in sums.items())
def importer(_):
    src = inspect.getsource(RC.importer); end = src.index('    dxc = sorted'); src = src[:end] + "    assert 'COMPLETE' in log[-1] and ' 0 problems' in log[-1], log[-3:]; return log[-1] + f', LODs {len(tris)}x{len(next(iter(tris.values())))}'\n"
    def swap(a, b): nonlocal src; assert a in src, 'reach_check.py changed: ' + a; src = src.replace(a, b)
    swap("'reach_import.py'", "'meadow_import.py'"); swap('made = {}', "made = {'/Game/Hunt/Reach/Materials/M_ReachPlant': object()}"); swap("u.get_editor_subsystem = lambda c: Thing('Sub')", 'u.get_editor_subsystem = lambda c: Sizes()')
    class Sizes: # remembers what it was told, as the editor does
        kept = {}
        def set_lod_screen_sizes(s, m, v): s.kept[id(m)] = v; return True
        def get_lod_screen_sizes(s, m): return s.kept[id(m)]
    g = RC.__dict__; g['Sizes'] = Sizes; exec(src, g); return g['importer']()
def cpp(source):
    RC.L.CPP = source; RC.ART = WORK; src = inspect.getsource(RC.cpp); a = """/I"{os.path.dirname(L.CPP)}"\\n"""; assert a in src; src = src.replace(a, a + '/I"' + os.path.dirname(REAL).replace('\\', '\\\\') + '"\\n').replace('EmeraldReach.cpp(', os.path.basename(source) + '('); exec(src, RC.__dict__); return RC.cpp()
if __name__ == '__main__':
    todo = {'mesh': mesh, 'layout': layout, 'import': importer, 'cpp': cpp}; args = sys.argv[1:]; one = args.pop(0) if args and args[0] in todo else None; source = os.path.abspath(args[0]) if args else REAL
    if one: print(todo[one](source)); sys.exit()
    with ThreadPoolExecutor(4) as ex: done = {k: ex.submit(subprocess.run, [sys.executable, '-B', os.path.abspath(__file__), k, source], capture_output=True, text=True) for k in todo}
    for k, f in done.items(): r = f.result(); print(('PASS ' if r.returncode == 0 else 'FAIL ') + k + ': ' + (r.stdout.strip() if r.returncode == 0 else (r.stdout + r.stderr)[-2500:]))
    sys.exit(any(f.result().returncode for f in done.values()))
