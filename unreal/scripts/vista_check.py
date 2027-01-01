"""Offline checks for the vista. Starts neither Unreal nor its build tool. Run vista_layout.py first.

python scripts/vista_check.py           all of them, side by side, in under a minute
  place    nothing on the ground inside 49 m, overlays out of reach, table rows sane, constants in step with EmeraldReach.cpp
  import   runs vista_import.py against the stand-in editor of reach_check.py, and compiles every HLSL snippet
  cpp      compiles ReachVista.cpp for syntax against the real engine headers, writing nothing
"""
import inspect, math, os, re, subprocess, sys
from concurrent.futures import ThreadPoolExecutor
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); sys.path.insert(0, HERE); import reach_check as RC
VISTA = os.path.join(ROOT, 'assets', 'vista'); WORK = os.path.join(VISTA, 'work'); CPP = os.path.join(ROOT, 'Calyx', 'Source', 'Calyx', 'ReachVista.cpp'); os.makedirs(os.path.join(WORK, 'layout'), exist_ok=True)
def place():
    s, e = open(CPP, encoding='utf-8').read(), open(RC.L.CPP, encoding='utf-8').read(); names = re.findall(r'TEXT\("(SM_\w+)"\)', s.split('// >>> kinds')[1].split('// <<< kinds')[0]); rows = [[int(v) for v in m.split(',')] for m in re.findall(r'\{([-\d,]+)\}', s.split('// >>> baked')[1].split('// <<< baked')[0])]
    num = lambda t, p: [float(x) for x in re.search(p, t).groups()]
    assert num(s, r'SpanOrigin\((\d+), (\d+)') == num(e, r'SpanOrigin\((\d+), (\d+)') and num(s, r'SpanAlong\(([\d.]+), (-[\d.]+)') == num(e, r'SpanDir\(([\d.]+), (-[\d.]+)') and num(s, r'FallAt\((\d+), (\d+)') == num(e, r'FallBase\((\d+), (\d+)'), 'the aqueduct moved in EmeraldReach.cpp'
    low, high = 1e9, 1e9; B = {}
    for n in names: RC.ART = VISTA if 'Vista' in n else os.path.join(ROOT, 'assets', 'reach'); B[n] = RC.bounds(n)
    for k, x, y, z, yaw, pitch, roll, wide, tall in rows:
        lo, hi = B[names[k]]; w = wide / 100; a = math.radians(yaw); near = math.inf
        for i in range(13): # a footprint of points is close enough for shapes this small
            for j in range(13): u, v = (lo[0] + (hi[0] - lo[0]) * i / 12) * w, (lo[1] + (hi[1] - lo[1]) * j / 12) * w; near = min(near, math.hypot(x + u * math.cos(a) - v * math.sin(a), y + u * math.sin(a) + v * math.cos(a)))
        if near < 4900: high = min(high, z + lo[2] * tall / 100)
        else: low = min(low, near)
    assert high > 700, f'a piece inside 49 m comes down to {high:.0f} cm'
    assert low >= 4900; return f'{len(rows)} pieces; ground pieces start {low / 100:.1f} m out; everything nearer hangs on the aqueduct, at least {high / 100:.1f} m up'
def importer():
    src = inspect.getsource(RC.importer)
    def swap(a, b): nonlocal src; assert a in src, 'reach_check.py changed: ' + a; src = src.replace(a, b)
    swap("'reach_import.py'", "'vista_import.py'"); swap('made = {}', 'made = Seeded()'); swap("('Time', ", "('Time', 'DepthFade', 'ScalarParameter', ")
    base = open(RC.UE + r'\Source\Runtime\Engine\Public\Materials\MaterialExpressionParameter.h', errors='ignore').read(); assert 'ParameterName;' in base; swap('in {snake(x) for x in exp(s.kind[18:])}', "in {snake(x) for x in exp(s.kind[18:])} | {'parameter_name'}") # inherited, so not in the class's own header
    class Seeded(dict): # what reach_import.py would have left in the project
        def get(s, k, d=None):
            m = re.match(r'/Game/Hunt/Reach/Textures/(\w+)$', k); return object() if m and os.path.exists(os.path.join(ROOT, 'assets', 'reach', 'tex', m.group(1) + '.png')) else dict.get(s, k, d)
    RC.ART = WORK; g = RC.__dict__; g['Seeded'] = Seeded; exec(src, g); m = open(RC.UE + r'\Source\Runtime\Engine\Public\MaterialDomain.h', errors='ignore').read(); assert 'MD_DeferredDecal' in m; return g['importer']()
def cpp():
    src = inspect.getsource(RC.cpp); src = src.replace('EmeraldReach.cpp(', 'ReachVista.cpp('); RC.L.CPP = CPP; RC.ART = WORK; exec(src, RC.__dict__); return RC.cpp()
if __name__ == '__main__':
    todo = {'place': place, 'import': importer, 'cpp': cpp}
    if len(sys.argv) == 2: print(todo[sys.argv[1]]()); sys.exit()
    with ThreadPoolExecutor(3) as ex: done = {k: ex.submit(subprocess.run, [sys.executable, '-B', os.path.abspath(__file__), k], capture_output=True, text=True) for k in todo}
    for k, f in done.items(): r = f.result(); print(('PASS ' if r.returncode == 0 else 'FAIL ') + k + ': ' + (r.stdout.strip() if r.returncode == 0 else (r.stdout + r.stderr)[-2500:]))
    sys.exit(any(f.result().returncode for f in done.values()))
