"""Offline checks for the Sower, side by side in about 15 seconds. Starts neither Unreal nor its build tool.

    python scripts/sower_check.py [contract | motion | import | cpp]
  contract  the joints, lengths and part names in the C++ match the model, and the legs stand as modelled
  motion    plays the real SowerMotion.h through walks, slopes, charges, breaks and falls, and measures it
  import    runs sower_import.py against a stand-in editor that knows the 5.9 headers, and compiles its shaders
  cpp       compiles SowerVisualComponent.cpp for syntax against the real engine headers, writing nothing

sower_preview.py uses play() and draw_sheets() from here, so the pictures show the same motion.
"""
import array, json, math, os, re, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); sys.path.insert(0, HERE)
import reach_layout as L
SOURCE = os.path.join(ROOT, 'Calyx', 'Source', 'Calyx'); ART = os.path.join(ROOT, 'assets', 'sower')
MOTION = os.path.join(SOURCE, 'SowerMotion.h')
CODE = os.path.join(SOURCE, 'SowerVisualComponent.cpp'); head = open(CODE[:-3] + 'h', encoding='utf-8').read()
man = json.load(open(os.path.join(ART, 'sower.json')))
LEGS = ('FL', 'FR', 'RL', 'RR'); NAMES = ['Body', 'Drum', 'Neck1', 'Neck2', 'Head', 'EarL', 'EarR', 'Plow', 'Guard', 'Fuel', 'Spent', 'Boom', 'CombL', 'CombM', 'CombR'] + [b + l for l in LEGS for b in ('Upper', 'Shank', 'Spring', 'Hoof')]
mesh_of = lambda part: re.sub(r'^(Shank[FR])[LR]$', r'\1', re.sub(r'^(Spring|Hoof)[FR][LR]$', r'\1', part))

# ------------------------------------------------------------------ the rig, played
# Every scene moves an actor as the game would and writes one row of doubles per frame.
MAIN = r'''
#include <cstdio>
#include <chrono>
#include <cstring>
#include <cstdlib>
#include <vector>
using namespace SowerRig;
static int Hills = 0;
static double Surface(double X, double Y) { return Hills == 1 ? 55*sin(X/260) + 35*sin(Y/210 + 1) : Hills == 2 ? X*.36 : 0; }
int main(int argc, char** argv) {
 const char* S = argv[1]; const double Fps = atof(argv[2]); auto Is = [&](const char* N) { return !strcmp(S, N); }; std::vector<double> Out; static Rig A; Input In; V3 P{ 120, -80, 0 }; double Yaw = 0, Seconds = 8; In.Time = 3;
 Hills = Is("hills") || Is("hillrun") ? 1 : Is("climb") ? 2 : 0;
 if (Is("rest")) { Seconds = .02; const double Seed = Hash(std::floor(P.X*.1) + std::floor(P.Y*.1)*1.7); In.Time = 11*(5.72 - Seed) - 1/Fps; }
 if (Is("tend")) { Seconds = 11; const double Seed = Hash(std::floor(P.X*.1) + std::floor(P.Y*.1)*1.7); In.Time = 11*(5 - Seed); }
 if (Is("fight")) Seconds = 17; if (Is("odd")) Seconds = 40; if (Is("start")) Seconds = 9; if (Is("late")) Seconds = 3; if (Is("bridge")) Hills = 1;
 if (Is("bench")) { In.Dt = 1./60; In.Speed = 300; const auto T0 = std::chrono::steady_clock::now(); for (int i = 0; i < 200000; ++i) { P.X += 5; In.At = P; In.At.Z = Surface(P.X, P.Y); In.Time += In.Dt; A.Update(In, [](double X, double Y) { return Surface(X, Y); }); } printf("%.2f", std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - T0).count() / 200000); return 0; }
 const int Frames = (int)(Seconds*Fps); double Clock = In.Time, Broke = 0;
 for (int i = 0; i < Frames; ++i) { double Dt = 1/Fps; const double t = i*Dt; double v = 0, w = 0, side = 0; In.Alert = In.Paw = In.Charge = In.Hurt = In.Down = 0;
  if (Is("walk") || Is("hills") || Is("climb")) v = 120; if (Is("trot")) v = 290; if (Is("bound") || Is("hillrun")) v = 620, In.Alert = 1;
  if (Is("circle")) v = 260, w = 70; if (Is("spin")) w = 90*sin(t*.8) , In.Alert = 1; if (Is("alert")) In.Alert = Smooth(.5, .8, t); if (Is("strafe")) side = 130;
  if (Is("start")) v = t < 1 ? 0 : t < 3 ? 120 : t < 4.5 ? 300 : t < 6 ? 640 : t < 6.3 ? 640*(6.3-t)/.3 : 0;
  if (Is("fight")) { In.Alert = t > .6 ? 1 : 0; if (t > 1.5 && t < 3.15) In.Paw = (t-1.5)/1.65; else if (t >= 3.15 && t < 4) { In.Charge = (t-3.15)/.85 + .001; v = 950*Smooth(0, .2, In.Charge)*(1 - Smooth(.85, 1, In.Charge)); }
   if (t > 5) { In.bNoPlow = true; In.Hurt = Clamp(1-(t-5)*4, 0, 1); } if (t > 5.9 && t < 10) { v = 520; w = t < 7.4 ? 110 : 0; } if (t > 11) { In.bNoFuel = true; if (t < 11.3) In.Hurt = 1; } if (t > 12.5) In.Down = 1; }
  if (Is("paw")) { Seconds = 3; In.Alert = 1; In.Paw = Clamp(t/1.65, 0, 1); if (t > 1.65) In.Paw = 1; } if (Is("fall")) { In.Alert = 1; if (t > 1) In.Down = Clamp((t-1)/.5, 0, 1); if (t > 5) In.Down = Clamp(1-(t-5)/.6, 0, 1); }
  if (Is("late")) { In.bNoPlow = In.bNoFuel = true; In.Down = argc > 3; In.Hurt = 1; }
  if (Is("odd")) { const int k = (i/70) % 8; Dt = i % 50 == 7 ? .25 : i % 50 == 9 ? 0 : i % 3 ? .004 : .03; In.Speed = k == 1 ? 900 : k == 2 ? -50 : 0; In.Alert = k == 3 ? 2 : 0; In.Paw = k == 4 ? .5 : 0; In.Charge = k == 5 ? 1.2 : 0; In.Hurt = i % 9 ? 0 : 1; In.Down = k == 6 ? sin(i) : 0; In.bNoPlow = i % 300 > 150; In.bNoFuel = i % 400 > 300; w = k == 7 ? 2000*sin(i) : 0; if (i % 500 == 499) P = V3{ -P.X, P.Y + 900, 0 }; v = In.Speed; }
  Yaw += w*Deg*Dt; P = P + V3{ cos(Yaw)*v - sin(Yaw)*side, sin(Yaw)*v + cos(Yaw)*side, 0 }*Dt; P.Z = Is("bridge") ? 300 : Surface(P.X, P.Y); Clock += Dt;
  In.Dt = Dt; In.Yaw = Yaw; In.Turn = w; In.Speed = Is("odd") ? In.Speed : sqrt(v*v + side*side); In.Time = Clock + (i % 7)*.004; In.At = P;
  if (Is("steps")) { /* a correction arrives only on every third frame */ v = 300; static V3 Held; P = V3{ t*300, 0, 0 }; if (i % 3 == 0) Held = P; In.At = Held; In.Speed = 300; }
  A.Update(In, [](double X, double Y) { return Surface(X, Y); });
  Out.insert(Out.end(), { t, In.At.X, In.At.Y, In.At.Z, Yaw });
  for (const Frame& F : A.Part) for (const V3& V : { F.X, F.Y, F.Z, F.P }) Out.insert(Out.end(), { V.X, V.Y, V.Z });
  for (bool b : A.bShown) Out.push_back(b);
  for (int k = 0; k < 4; ++k) { const auto& F = A.Feet[k]; Out.insert(Out.end(), { F.At.X, F.At.Y, F.At.Z, double(F.bUp), Surface(Part4(A, k).X, Part4(A, k).Y), A.Short[k] }); }
  Out.insert(Out.end(), { A.Eyes, A.Cell, A.Ember, A.Anger, A.Flash, A.Sow, A.SeedDrop, A.Pace }); }
 FILE* F = fopen(argv[argc-1], "wb"); fwrite(Out.data(), 8, Out.size(), F); fclose(F); return 0; }
'''.replace('int main(', 'static V3 Part4(const Rig& A, int k) { return A.Part[Leg0 + k*4 + 3].P; }\nint main(', 1)
N = len(NAMES); WIDE = 5 + N * 12 + N + 24 + 8
class Player:
    """Compiles SowerMotion.h once, then plays scenes from it."""
    def __init__(s):
        s.tmp = tempfile.TemporaryDirectory(); d = s.tmp.name; cpp, s.exe = os.path.join(d, 'r.cpp'), os.path.join(d, 'r.exe')
        open(cpp, 'w', encoding='utf-8').write(open(MOTION, encoding='utf-8').read().replace('#pragma once', '') + MAIN); cl, env = L.msvc()
        r = subprocess.run([cl, '/nologo', '/EHsc', '/O2', '/W4', '/w14456', '/w14457', '/w14458', '/w14459', '/wd4127', '/wd4996', '/std:c++20', '/utf-8', '/Fe' + s.exe, '/Fo' + d + '\\', cpp], env=env, capture_output=True, text=True, cwd=d)
        cut = open(cpp, encoding='utf-8').read().split('#include <cstdio>')[0].count('\n'); s.warnings = [x for x in r.stdout.splitlines() if 'warning' in x and int(re.search(r'\((\d+)', x).group(1)) < cut]
        assert r.returncode == 0, r.stdout + r.stderr
    def play(s, scene, fps=60, *more):
        out = os.path.join(s.tmp.name, '%s%s%s.bin' % (scene, fps, len(more))); subprocess.run([s.exe, scene, str(fps), *more, out], check=True); a = array.array('d'); a.frombytes(open(out, 'rb').read()); rows = []
        for i in range(0, len(a), WIDE):
            r = a[i:i + WIDE]; k = 5 + N * 12; f = k + N; e = f + 24
            rows.append(dict(t=r[0], at=tuple(r[1:4]), yaw=r[4], m={n: tuple(r[5 + j * 12:17 + j * 12]) for j, n in enumerate(NAMES)}, shown={n: bool(r[k + j]) for j, n in enumerate(NAMES)},
                feet=[dict(zip(('x', 'y', 'z', 'up', 'ground', 'short'), r[f + j * 6:f + j * 6 + 6])) for j in range(4)], **dict(zip(('eyes', 'cell', 'ember', 'anger', 'flash', 'sow', 'drop', 'pace'), r[e:e + 8]))))
        return rows
def put(m, p): return tuple(m[9 + k] + sum(m[a * 3 + k] * p[a] for a in range(3)) for k in range(3))
def local(r, p): dx, dy, c, s = p[0] - r['at'][0], p[1] - r['at'][1], math.cos(r['yaw']), math.sin(r['yaw']); return (dx * c + dy * s, dy * c - dx * s, p[2] - r['at'][2])

def contract():
    src = open(MOTION, encoding='utf-8').read(); block = re.search(r'Pivot\[Leg0\] = \{ (.*?) \};', src).group(1); got = [tuple(map(float, x.split(','))) for x in re.findall(r'\{ ([^{}]+) \}', block)]
    for n, p in zip(NAMES, got): assert math.dist(p, man['joints'][n]) < .01, (n, p, man['joints'][n])
    num = lambda n: float(re.search(r'\b%s = (-?[\d.]+)' % n, src).group(1))
    for n in ('UpperF', 'UpperR', 'ShankF', 'ShankR', 'Spring', 'Ankle', 'FootF', 'FootR'): assert num(n) == man['lengths'][n], n
    for n in ('Shoulder', 'Hip'): assert [float(x) for x in re.search(n + r'\{ (.*?) \}', src).group(1).split(',')] == man['joints'][n], n
    enum = re.search(r'enum EPart : int32_t \{ (.*?), Leg0', src).group(1).split(', '); assert enum == NAMES[:15] and {mesh_of(n) for n in NAMES} | {'Seeds'} == set(man['parts'])
    r = Player().play('rest')[0]; far = 0
    for n in NAMES:
        if not r['shown'][n] or n.startswith(('Neck', 'Head', 'Ear', 'Drum', 'Comb', 'Boom', 'Plow')): continue
        want, have = man['rest'][n], r['m'][n]; here = [*(local(dict(r, at=(0, 0, 0)), have[i:i + 3]) for i in (0, 3, 6)), local(r, have[9:12])]
        for p in ((0, 0, 0), (0, 0, -40), (10, 0, 0), (0, 10, 0)): far = max(far, math.dist(put(want, p), put([x for a in here for x in a], p)))
    assert far < 1.5, 'the legs stand %.2f cm from the model' % far
    assert re.findall(r'TEXT\("(\w+)"\)', re.search(r'PartMesh\[\] = \{(.*?)\};', open(CODE, encoding='utf-8').read(), re.S).group(1)) == [mesh_of(n) for n in NAMES]
    return '%d parts, %d triangles, standing within %.1f cm of the model' % (N, man['triangles'] - man['parts']['Spent']['triangles'], far)

def measure(rows, skip=0):
    """What can look wrong: planted feet that slide, legs too short for their feet, hooves in the soil, and parts that jump."""
    slip = short = sink = jump = 0; where = {}
    def worst(k, v, now, r, n):
        if v > now: where[k] = '%s at %.2fs' % (n, r['t']); return v
        return now
    for p, q in zip(rows, rows[1:]):
        if q['t'] < skip: continue
        dt = max(q['t'] - p['t'], 1e-4)
        for k in range(4):
            a, b = p['feet'][k], q['feet'][k]
            if not a['up'] and not b['up']: slip = worst('slip', math.hypot(a['x'] - b['x'], a['y'] - b['y']), slip, q, LEGS[k])
            if not b['up']: short = worst('short', b['short'], short, q, LEGS[k])
            sink = worst('sink', b['ground'] + 7.5 - 1.5 - q['m']['Hoof' + LEGS[k]][11], sink, q, LEGS[k])
        for n in NAMES:
            if p['shown'][n] and q['shown'][n] and n != 'Plow': jump = worst('jump', math.dist(local(p, p['m'][n][9:]), local(q, q['m'][n][9:])) / dt, jump, q, n)
    return dict(slip=slip, short=short, sink=sink, jump=jump, where=where)
def motion():
    P = Player(); say = []; assert not P.warnings, '\n'.join(P.warnings[:10])
    for scene, fps, limits in (('tend', 60, (.01, .1, .5, 210)), ('alert', 60, (.01, .1, .5, 160)), ('walk', 60, (.01, 1, 1, 620)), ('trot', 60, (.01, 2, 1, 900)), ('bound', 60, (.01, 4, 1.5, 1900)), ('bound', 30, (.01, 4, 1.5, 1900)), ('circle', 60, (.01, 4, 1, 950)), ('spin', 60, (.01, 3, 1, 740)), ('strafe', 60, (.01, 6, 1, 700)), ('start', 60, (.01, 8, 1.5, 2000)),
                               ('hills', 60, (.01, 4, 2, 620)), ('climb', 60, (.01, 6, 2, 820)), ('hillrun', 60, (.01, 8, 4, 2100)), ('bridge', 60, (.01, .1, 999, 130)), ('steps', 60, (.01, 12, 1.5, 1900)), ('fight', 60, (.01, 9, 2, 2600)), ('paw', 60, (.01, 2, 1, 760)), ('fall', 60, (.01, 6, 2, 900))):
        m = measure(P.play(scene, fps), .5); say.append('%s@%d slip %.2f short %.1f sink %.1f fastest %.0f  %s' % (scene, fps, m['slip'], m['short'], m['sink'], m['jump'], m['where']))
        m['ok'] = all(m[k] <= x for k, x in zip(('slip', 'short', 'sink', 'jump'), limits)); say[-1] = ('  ' if m['ok'] else '! ') + say[-1]
    # a late visitor sees the damage already done: no plow in the air, a cold cartridge, a body lying still
    for more in ((), ('down',)):
        r = P.play('late', 60, *more); assert not any(x['shown']['Plow'] or x['shown']['Fuel'] for x in r) and max(x['ember'] for x in r) == 0
        if more: assert math.dist(r[0]['m']['Body'][9:], r[-1]['m']['Body'][9:]) < 1.5, 'a late visitor sees it fall'
    f = P.play('fight'); loose = [x for x in f if x['t'] > 5 and x['shown']['Plow']]; assert len(loose) > 300 and max(x['m']['Plow'][11] for x in loose) > 110
    edge = [put(r['m']['Plow'], (x, y, z))[2] for r in P.play('paw') if r['t'] > 1 for x, y, z in ((58, 0, -49), (48, 28, -44), (48, -28, -44), (6, 49, -22))]; low = min(edge)
    r = next(x for x in P.play('paw') if x['t'] > 1); box = [local(r, put(r['m']['Plow'], (x, y, z))) for x in (-4, 64) for y in (-49, 49) for z in (-49, 31)]; mid = [sum(p[k] for p in box) / 8 for k in range(3)]; tilt = math.degrees(math.asin(r['m']['Plow'][2]))
    blob = open(os.path.join(ART, 'sower.bin'), 'rb').read()
    for scene, t in (('fall', 4), ('fight', 16.5)):
        r = min(P.play(scene), key=lambda r: abs(r['t'] - t)); lie = {}
        for n in NAMES:
            if r['shown'][n]: q = man['parts'][mesh_of(n)]; a = array.array('f'); a.frombytes(blob[q['offset']:q['offset'] + q['vertices'] * 72]); lie[n] = round(min(put(r['m'][n], a[i:i + 3])[2] for i in range(0, len(a), 18)))
        say.append('%s lying at %s' % ('! ' if min(lie.values()) < -10 or lie['Head'] > 8 or lie['Body'] > 8 else '  ', lie))
    odd = P.play('odd', 60); assert all(math.isfinite(v) for x in odd for m in x['m'].values() for v in m); span = max(math.dist(x['m'][n][9:], x['at']) for x in odd for n in NAMES if n != 'Plow'); assert span < 330, span
    assert all(x[0] == ' ' for x in say) and low > 4, '\n'.join(say) + '\nlowest plow edge %.1f' % low
    return '\n'.join(say) + '\none pose takes %s microseconds before the terrain lookups' % subprocess.run([P.exe, 'bench', '60', 'none'], capture_output=True, text=True, check=True).stdout + '\nlowered plow: box centre (%.0f, %.0f, %.0f), pitch %.0f, lowest edge %.1f cm. Rough input stays within %.0f cm' % (*mid, tilt, low, span)

def importer():
    import types
    path = os.path.join(HERE, 'reach_check.py'); text = open(path, encoding='utf-8').read(); tmp = tempfile.mkdtemp()
    def swap(a, b):
        nonlocal text
        assert a in text, a; text = text.replace(a, b)
    swap("'reach_import.py'", "'sower_import.py'"); swap("os.path.join(ART, 'layout', 'snippets.hlsl')", repr(os.path.join(tmp, 's.hlsl'))); swap("os.path.join(ART, 'layout', 'triangles.json')", repr(os.path.join(tmp, 't.json')))
    swap("['UVs'] if 'TextureSample' in e.kind else []", "['Input'] if e.kind.endswith('Transform') else []"); swap("def connect(a, o, b, p): assert", "def connect(a, o, b, p):\n        p = p or pins(b)[0]; assert"); swap("o in outs.get(a.kind[18:], ('',))", "o in (outs.get(a.kind[18:]) or ('', 'return', *[x.d['output_name'] for x in a.d.get('additional_outputs', [])]))")
    swap("open(pub + r'\\Public\\Materials\\MaterialExpressionTextureBase.h', encoding='utf-8', errors='ignore').read())", "''.join(open(pub + r'\\Public\\Materials\\MaterialExpression%s.h' % x, encoding='utf-8', errors='ignore').read() for x in ('TextureBase', 'Parameter', 'TextureSampleParameter')))")
    swap("(MSM|BLEND|", "(TRANSFORMSOURCE|TRANSFORM|MSM|BLEND|"); swap("r'\\Public\\Materials\\MaterialExpressionCustom.h', ", "r'\\Public\\Materials\\MaterialExpressionCustom.h', r'\\Public\\Materials\\MaterialExpressionTransform.h', ")
    swap("lambda e, o, p: o in outs.get(e.kind[18:], ('',))", "lambda e, o, p: o in (outs.get(e.kind[18:]) or ('', 'return', *[x.d['output_name'] for x in e.d.get('additional_outputs', [])]))")
    swap("k in ('Time', 'PerInstanceRandom', 'TwoSidedSign', 'Constant')", "k in ('Time', 'ScalarParameter', 'Constant')"); swap("if k == 'Custom': return int(e.d['output_type'][-1])", "if k == 'Custom': return next((int(x.d['output_type'][-1]) for x in e.d.get('additional_outputs', []) if x.d['output_name'] == o), int(e.d['output_type'][-1]))\n        if k in ('TextureObject', 'TextureObjectParameter'): return 9")
    swap("u.CustomInput = lambda: Thing('CustomInput')", "u.CustomInput = lambda: Thing('CustomInput'); u.CustomOutput = lambda: Thing('CustomOutput')"); swap("build(d, path, o): tris", "build(d, path, o): built.append(path); tris"); swap("    shaders = []\n", "    shaders = []; built = []\n")
    swap("made[path] = Thing('StaticMesh')", "made[path] = Thing('StaticMesh'); made[path].get_bounding_box = lambda: types.SimpleNamespace(min=types.SimpleNamespace(**dict(zip('xyz', (min(v[i] for v in d.d['v']) for i in range(3))))), max=types.SimpleNamespace(**dict(zip('xyz', (max(v[i] for v in d.d['v']) for i in range(3))))))"); swap("dm.d['t'] = ", "dm.d['v'] = b.d['vertices']; dm.d['t'] = ")
    # textures reach a Custom node as an object with its sampler, and further outputs are written through
    cut = text.index("    with open(src, 'w') as f:"); end = text.index("    r = subprocess.run([dxc", cut)
    text = text[:cut] + '''    with open(src, 'w') as f:
        f.write('Texture2D Map : register(t0); SamplerState Smp : register(s0);\\n'); calls = []
        for i, e in enumerate(shaders):
            assert set(e.d['wires']) == set(pins(e)); W = e.d['wires']; more = [(x.d['output_name'], int(x.d['output_type'][-1])) for x in e.d.get('additional_outputs', [])]
            sig = ['Texture2D %s, SamplerState %sSampler' % (k, k) if w == 9 else T[w] + ' ' + k for k, w in W.items()] + ['inout %s %s' % (T[w], k) for k, w in more]
            f.write('%s f%d(%s) {\\n%s\\n}\\n' % (T[int(e.d['output_type'][-1])], i, ', '.join(sig), e.d['code']))
            calls.append(' '.join('%s %s%d = 0;' % (T[w], k, i) for k, w in more) + ' o += f%d(%s);' % (i, ', '.join(['Map, Smp' if w == 9 else 'p.' + 'xyz'[:w] for w in W.values()] + [k + str(i) for k, _ in more])) + ' '.join(' o += %s%d;' % (k, i) for k, _ in more))
        f.write('float4 main(float4 p : SV_Position) : SV_Target { float3 o = 0; ' + ' '.join(calls) + ' return float4(o, 1); }\\n')
''' + text[end:]
    mod = types.ModuleType('stand_in'); mod.__dict__.update(__file__=path); exec(compile(text, 'stand_in', 'exec'), mod.__dict__); out = mod.importer(); assert '%d meshes' % len(man['parts']) in out, out
    import shutil; shutil.rmtree(tmp, ignore_errors=True); return out

def cpp():
    """As reach_check.py does it. The generated header is the Scrap-Hound's with the names changed, since only Unreal's own tool can write the real one."""
    UE = r'C:\Program Files\Epic Games\UE_5.9\Engine'; trial = os.path.join(ROOT, 'Calyx', 'Intermediate', 'Build', 'Win64'); cl, env = L.msvc(); dirs = os.path.join(trial, 'x64', 'UnrealEditor', 'Development', 'Calyx'); shared = open(os.path.join(dirs, 'Calyx.Shared.rsp'), encoding='utf-8').read(); pch = os.path.join(trial, 'x64', 'CalyxEditor', 'Development', 'UnrealEd', 'SharedPCH.UnrealEd.Project.ValApi.ValExpApi.Cpp20.h')
    gen = open(os.path.join(trial, 'UnrealEditor', 'Inc', 'Calyx', 'UHT', 'ScrapHoundVisualComponent.generated.h'), encoding='utf-8').read(); old = re.search(r'_h_(\d+)_GENERATED_BODY', gen).group(1); line = next(i for i, x in enumerate(head.splitlines(), 1) if 'GENERATED_BODY()' in x)
    gen = re.sub(r'_h_\d+_PROLOG', '_h_%d_PROLOG' % next(i for i, x in enumerate(head.splitlines(), 1) if x.startswith('UCLASS')), gen).replace('_h_%s_' % old, '_h_%d_' % line).replace('ScrapHoundVisualComponent', 'SowerVisualComponent').replace('USceneComponent', 'UActorComponent')
    with tempfile.TemporaryDirectory() as d:
        open(os.path.join(d, 'SowerVisualComponent.generated.h'), 'w', encoding='utf-8').write(gen); rsp = os.path.join(d, 'check.rsp')
        with open(rsp, 'w', encoding='utf-8') as f: f.write(f'"{CODE}"\n/Zs\n/I"{d}"\n/I"{SOURCE}"\n/FI"{pch}"\n/FI"{os.path.join(dirs, "Definitions.Calyx.h")}"\n' + (f'/Yu"{pch}"\n/Fp"{pch}.pch"\n' if os.path.exists(pch + '.pch') else '') + shared.replace('\n/c\n', '\n') + '\n/nologo\n/TP\n/GR-\n/std:c++20\n/wd5054\n')
        r = subprocess.run([cl, '@' + rsp], cwd=UE + r'\Source', env=env, capture_output=True, text=True, errors='ignore', timeout=100)
    bad = [x for x in (r.stdout + r.stderr).splitlines() if 'error' in x or 'SowerVisualComponent.cpp(' in x]; assert r.returncode == 0, '\n'.join(bad[:25] or [r.stdout[-1500:]]); return 'no errors' + (', but:\n' + '\n'.join(bad[:10]) if bad else ' or warnings')

def draw_sheets(V, names):
    """Called by sower_preview.py inside Blender. V is that script."""
    import numpy as np
    P = Player(); made = {}
    def scene(n, *more):
        if (n, more) not in made: made[n, more] = P.play(n, 60, *more)
        return made[n, more]
    def tile(r, eye=(40, -560, 140), to=(-15, 0, 112), fov=38, W=640, H=420, height=V.FLAT):
        c, s = math.cos(r['yaw']), math.sin(r['yaw']); turn = lambda p: (r['at'][0] + p[0] * c - p[1] * s, r['at'][1] + p[0] * s + p[1] * c, r['at'][2] + p[2]); f = {}
        for n in NAMES:
            if r['shown'][n]: lamp = dict(Fuel=r['cell'], Spent=r['ember']).get(n, r['eyes']); f[n] = dict(m=r['m'][n], look=(lamp, r['anger'] if n not in ('Fuel', 'Spent', 'Plow') else 0, r['flash']))
        f['Seeds'] = ((*r['at'], r['yaw']), (r['t'] + 3, r['sow'], r['pace'], r['drop'])); near = np.round(np.array(r['at'][:2]) / 50) * 50
        land = V.ground(lambda x, y: height(x + near[0], y + near[1]), 14000, 600); land[:, :2] += near
        return V.draw(f, land, turn(eye), turn(to), fov, W, H, 2, r['t'] + 3)
    at = lambda n, t, *more: min(scene(n, *more), key=lambda r: abs(r['t'] - t)); hills = lambda x, y: 55 * np.sin(x / 260) + 35 * np.sin(y / 210 + 1)
    Q, BACK = (350, -430, 160), (-420, -370, 170)
    if 'poses' in names:
        V.sheet('poses', [tile(at('tend', 1.6), Q), tile(at('tend', 6.2), Q), tile(at('tend', 8.7), Q), tile(at('alert', 2), Q), tile(at('paw', 1.0), Q), tile(at('fight', 3.5), Q), tile(at('fight', 5.35), Q), tile(at('fight', 6.6), BACK), tile(at('fight', 8.6), BACK)], 3)
    if 'death' in names:
        V.sheet('death', [tile(at('fall', 1.35), Q), tile(at('fall', 1.7), Q), tile(at('fall', 4), Q), tile(at('fall', 4), (-60, 480, 160)), tile(at('fight', 15), Q), tile(at('fight', 15), BACK)], 3)
    for n, rate, t0 in (('walk', 120 / 120.4, 3), ('trot', 290 / 191.8, 3), ('bound', 620 / 330.4, 3)):
        if n in names: V.sheet(n, [tile(at(n, t0 + i / 8 / rate), W=560, H=380) for i in range(8)], 4)
    if 'paw' in names: V.sheet('paw', [tile(at('fight', 1.5 + 1.65 * u), (200, 470, 100)) for u in (.15, .26, .32, .36, .5, .95)] + [tile(at('fight', 3.15 + .85 * u), (310, -400, 110)) for u in (.25, .6, .95)], 3)
    if 'slope' in names: V.sheet('slope', [tile(at('hills', t), height=hills) for t in (1, 2, 3, 4, 5, 6)], 3)

if __name__ == '__main__':
    todo = dict(contract=contract, motion=motion, **{'import': importer}, cpp=cpp)
    if len(sys.argv) == 2: print(todo[sys.argv[1]]()); sys.exit()
    with ThreadPoolExecutor(4) as ex: done = {k: ex.submit(subprocess.run, [sys.executable, '-B', os.path.abspath(__file__), k], capture_output=True, text=True) for k in todo}
    for k, f in done.items(): r = f.result(); print(('PASS ' if r.returncode == 0 else 'FAIL ') + k + ': ' + (r.stdout.strip() if r.returncode == 0 else (r.stdout + r.stderr)[-2600:]))
    sys.exit(any(f.result().returncode for f in done.values()))
