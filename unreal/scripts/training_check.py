"""Offline checks for the training automaton, side by side in about 10 seconds. Starts neither Unreal nor its build tool.

    python scripts/training_check.py
  contract  sizes, radius and timing in the header match packages/shared/src/combat/training.ts, and every part has a mesh
  motion    the C++ rig plays the same round as the browser's, bone for bone, and survives long frames and odd input
  import    runs training_import.py against a stand-in editor that knows the 5.9 headers, and compiles its shaders
  cpp       compiles TrainingVisualComponent.cpp for syntax against the real engine headers, writing nothing
"""
import json, math, os, re, subprocess, sys, tempfile
from concurrent.futures import ThreadPoolExecutor
sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); sys.path.insert(0, HERE)
import reach_layout as L
SOURCE = os.path.join(ROOT, 'Calyx', 'Source', 'Calyx'); CPP = os.path.join(SOURCE, 'TrainingVisualComponent.cpp'); ART = os.path.join(ROOT, 'assets', 'training')
src = open(CPP, encoding='utf-8').read(); head = open(CPP[:-3] + 'h', encoding='utf-8').read(); man = json.load(open(os.path.join(ART, 'training.json')))

def contract():
    c = man['contract']; num = lambda n: float(re.search(r'\b%s = ([\d.]+?)f?;' % n, head).group(1)); z = lambda n: float(re.search(n + r'\(0, 0, (\d+)\)', head).group(1))
    for got, want in ((z('BodyCentre'), c['bodyHeight'] * 100), (num('BodyRadius'), c['bodyRadius'] * 100), (z('CrownCentre'), c['weakHeight'] * 100), (num('CrownRadius'), c['weakRadius'] * 100), (num('TelegraphRadius'), c['pulseRadius'] * 100), (num('WindupSeconds'), c['windupMs'] / 1000)): assert abs(got - want) < 1e-4, (got, want)
    used = re.findall(r'\{ TEXT\("(\w+)"\), ', src); assert set(used) | {'Ring'} == set(man['parts']), set(used) ^ set(man['parts']); assert len(used) == 28 and used[17] == 'Lamp' and used[3] == 'Ties'
    half, imp = re.search(r'HeightHalf = ([\d.]+)f', src).group(1), open(os.path.join(HERE, 'training_import.py'), encoding='utf-8').read(); cells = int(re.search(r'HeightCells = (\d+)', src).group(1))
    assert '370 / %d + .5' % (2 * float(half)) in imp and '(at * %d + .5) / %d' % (cells - 1, cells) in imp and max(man['parts']['Ring']['max'][:2]) < float(half)
    return '%d parts, %d triangles, strike radius %.0f cm' % (len(used), man['triangles'], num('TelegraphRadius'))

STUB = r'''
#include <cmath>
#include <cstdio>
#include <cstdint>
typedef int32_t int32;
#define UE_DOUBLE_PI 3.141592653589793238
struct FVector { double X = 0, Y = 0, Z = 0; FVector() {} FVector(double x, double y, double z) : X(x), Y(y), Z(z) {} explicit FVector(double f) : X(f), Y(f), Z(f) {}
 FVector operator+(const FVector& o) const { return {X+o.X,Y+o.Y,Z+o.Z}; } FVector operator-(const FVector& o) const { return {X-o.X,Y-o.Y,Z-o.Z}; } FVector operator*(double s) const { return {X*s,Y*s,Z*s}; }
 FVector operator^(const FVector& b) const { return {Y*b.Z-Z*b.Y, Z*b.X-X*b.Z, X*b.Y-Y*b.X}; } double SizeSquared() const { return X*X+Y*Y+Z*Z; } double Size() const { return sqrt(SizeSquared()); } FVector Unit() const { return *this*(1/Size()); } };
struct FQuat { double X, Y, Z, W; FQuat(double x, double y, double z, double w) : X(x), Y(y), Z(z), W(w) {} FQuat(const FVector& a, double r) { double s = sin(r/2); X=a.X*s; Y=a.Y*s; Z=a.Z*s; W=cos(r/2); }
 FQuat operator*(const FQuat& q) const { return {W*q.X+X*q.W+Y*q.Z-Z*q.Y, W*q.Y-X*q.Z+Y*q.W+Z*q.X, W*q.Z+X*q.Y-Y*q.X+Z*q.W, W*q.W-X*q.X-Y*q.Y-Z*q.Z}; }
 FVector RotateVector(const FVector& v) const { FVector q(X,Y,Z); FVector t = (q^v)*2; return v + t*W + (q^t); } };
struct FTransform { FQuat R; FVector T, S; FTransform() : R(0,0,0,1), S(1,1,1) {} FTransform(const FQuat& r, const FVector& t, const FVector& s = FVector(1,1,1)) : R(r), T(t), S(s) {}
 FVector TransformPosition(const FVector& p) const { return R.RotateVector(FVector(p.X*S.X,p.Y*S.Y,p.Z*S.Z)) + T; } const FQuat& GetRotation() const { return R; } const FVector& GetLocation() const { return T; } const FVector& GetScale3D() const { return S; } };
struct FRotationMatrix { FVector A, B, C; static FRotationMatrix MakeFromXZ(const FVector& X, const FVector& Z) { FRotationMatrix M; M.A = X.Unit(); M.B = (Z.Unit() ^ M.A).Unit(); M.C = M.A ^ M.B; return M; }
 FQuat ToQuat() const { const double m[3][3] = {{A.X,B.X,C.X},{A.Y,B.Y,C.Y},{A.Z,B.Z,C.Z}}, t = m[0][0]+m[1][1]+m[2][2]; if (t > 0) { double s = sqrt(t+1)*2; return {(m[2][1]-m[1][2])/s,(m[0][2]-m[2][0])/s,(m[1][0]-m[0][1])/s,s/4}; }
  int i = m[1][1] > m[0][0] ? 1 : 0; if (m[2][2] > m[i][i]) i = 2; int j = (i+1)%3, k = (i+2)%3; double s = sqrt(1+m[i][i]-m[j][j]-m[k][k])*2, q[3]; q[i] = s/4; q[j] = (m[j][i]+m[i][j])/s; q[k] = (m[k][i]+m[i][k])/s; return {q[0],q[1],q[2],(m[k][j]-m[j][k])/s}; } };
struct FMath { static double Abs(double a) { return fabs(a); } static double Min(double a, double b) { return a<b?a:b; } static double Max(double a, double b) { return a>b?a:b; } static double Exp(double a) { return exp(a); } static double Sin(double a) { return sin(a); } static double Cos(double a) { return cos(a); } static double Sqrt(double a) { return sqrt(a); } };
'''
MAIN = r'''
typedef FAutomatonRig R;
static void Put(const R& A, int i, bool bWeb) { printf("{\"i\":%d,\"lamp\":%.6f,\"cell\":%.6f,\"anger\":%.6f,\"flash\":%.6f,\"alarm\":%.4f,\"reach\":%.4f,\"wave\":%.4f,\"bones\":[", i, A.LampOn, A.Cell, A.Anger, A.Flash, A.Alarm, A.Reach, A.Wave);
 for (int b = 0; b < R::NumBones; ++b) { FTransform T = bWeb ? A.Bones[b] : R::ToUnreal(A.Bones[b]); FVector P[4] = { T.TransformPosition(FVector(1,0,0)), T.TransformPosition(FVector(0,1,0)), T.TransformPosition(FVector(0,0,1)), T.T }; printf("%s[", b ? "," : ""); for (int k = 0; k < 4; ++k) printf("%s%.6f,%.6f,%.6f", k ? "," : "", P[k].X, P[k].Y, P[k].Z); printf("]"); } printf("]}\n"); }
int main(int argc, char** argv) { const double Dt = 1.0/60; const int Kind = argv[1][0] - '0'; R A;
 if (Kind < 2) for (int i = 0; i < 840; ++i) { const double t = i*Dt; const bool due = i >= 150 && i < 219; double down = i < 440 ? 0 : t < 11 ? 1 : 1 - (t-11)/1.1; if (down < 0) down = 0; if (i == 60) { A.Travel = FVector(0,0,-1); A.bCrown = false; } if (i == 90) { A.Travel = FVector(1,0,-1); A.bCrown = true; }
   // the browser counts one frame further into the windup, and the ages jitter as a corrected server clock would
   const double jit = (i % 7) * .008; A.Present(Dt, due ? ((i-150)*Dt + Dt)/1.15 : 0, i >= 219 ? (i-219)*Dt + jit : -1, down, i >= 90 ? (i-90)*Dt + jit : i >= 60 ? (i-60)*Dt + jit : -1, i > 260 && i < 380); if (i % 5 == 0) Put(A, i, Kind == 0); }
 else for (int i = 0; i < 4000; ++i) { const double D = i % 50 == 7 ? .1 : i % 50 == 9 ? 0 : i % 3 ? .004 : .03; const int s = (i / 90) % 6; A.FootZ[1] = .06; A.FloorZ[0] = .1; if (i % 40 == 0) { A.Travel = FVector(sin(i), 0, cos(i)); A.Power = 9; A.bCrown = i % 80 == 0; }
   A.Present(D, s == 1 ? 1.4 : s == 2 ? .5 : 0, s == 3 ? 0 : 99, s == 5 ? .5 + .5 * sin(i) : 0, i % 40 ? 1 : 0, s == 4); Put(A, i, true); } }
'''
def rig(d, kinds):
    cpp, exe = os.path.join(d, 'r.cpp'), os.path.join(d, 'r.exe'); open(cpp, 'w', encoding='utf-8').write(STUB + src[src.index('// RIG BEGIN'):src.index('// RIG END')] + MAIN); cl, env = L.msvc()
    r = subprocess.run([cl, '/nologo', '/EHsc', '/O2', '/std:c++20', '/utf-8', '/Fe' + exe, '/Fo' + d + '\\', cpp], env=env, capture_output=True, text=True, cwd=d); assert r.returncode == 0, r.stdout + r.stderr
    return [[json.loads(x) for x in subprocess.run([exe, str(k)], capture_output=True, text=True, check=True).stdout.splitlines()] for k in kinds]
def motion():
    with tempfile.TemporaryDirectory() as d: web, ue, rough = rig(d, (0, 1, 2))
    want = json.load(open(os.path.join(ART, 'parity.json'))); assert len(want) == len(web); far = light = 0
    for a, u, b in zip(want, web, ue):
        light = max(light, *(abs(a[k] - u[k]) for k in ('lamp', 'cell', 'anger', 'flash')))
        for i in range(1, 25):
            m, g, h = a['bones'][i], u['bones'][i], b['bones'][i]; pts = [[m[12 + k] + m[c * 4 + k] for k in range(3)] for c in range(3)] + [m[12:15]]
            far = max(far, max(math.dist(p, g[c * 3:c * 3 + 3]) for c, p in enumerate(pts)))
            # Unreal's X, Y, Z are the browser's Z, -X, Y
            for c, (k, s) in enumerate(((2, 1), (0, -1), (1, 1))): p = [pts[3][n] + s * m[k * 4 + n] for n in range(3)]; q = h[c * 3:c * 3 + 3]; o = h[9:12]; d3 = [(q[n] - o[n]) for n in range(3)]; e = [(p[n] - pts[3][n]) for n in range(3)]; assert math.dist(d3, (e[2], -e[0], e[1])) < .02 and math.dist(o, (pts[3][2] * 100, -pts[3][0] * 100, pts[3][1] * 100)) < 2, (a['i'], i)
    assert far < .01 and light < .01, 'bones differ by %.1f mm, lights by %.3f' % (far * 1000, light)
    alive = [f for f in rough]; assert all(math.isfinite(x) for f in alive for b in f['bones'] for x in b); span = max(math.dist(b[9:12], (0, 1, 0)) for f in alive for b in f['bones'][1:]); assert span < 1.9, span
    strikes = sum(1 for p, q in zip(web, web[1:]) if q['wave'] < p['wave']); assert strikes == 1, strikes
    full = max(f['reach'] for f in web); assert full > .97 and max(f['alarm'] for f in web) == 1
    return 'bones within %.1f mm of the browser over 14 seconds, lights within %.3f, one strike despite a jittering clock, rough input stays within %.2f m' % (far * 1000, light, span)

def importer():
    import types
    path = os.path.join(HERE, 'reach_check.py'); text = open(path, encoding='utf-8').read(); tmp = tempfile.mkdtemp()
    def swap(a, b):
        nonlocal text
        assert a in text, a; text = text.replace(a, b)
    swap("'reach_import.py'", "'training_import.py'"); swap("os.path.join(ART, 'layout', 'snippets.hlsl')", repr(os.path.join(tmp, 's.hlsl'))); swap("os.path.join(ART, 'layout', 'triangles.json')", repr(os.path.join(tmp, 't.json')))
    swap("['UVs'] if 'TextureSample' in e.kind else []", "['Input'] if e.kind.endswith('Transform') else []"); swap("def connect(a, o, b, p): assert", "def connect(a, o, b, p):\n        p = p or pins(b)[0]; assert"); swap("o in outs.get(a.kind[18:], ('',))", "o in (outs.get(a.kind[18:]) or ('', 'return', *[x.d['output_name'] for x in a.d.get('additional_outputs', [])]))")
    swap("open(pub + r'\\Public\\Materials\\MaterialExpressionTextureBase.h', encoding='utf-8', errors='ignore').read())", "''.join(open(pub + r'\\Public\\Materials\\MaterialExpression%s.h' % x, encoding='utf-8', errors='ignore').read() for x in ('TextureBase', 'Parameter', 'TextureSampleParameter')))")
    swap("(MSM|BLEND|", "(TRANSFORMSOURCE|TRANSFORM|MSM|BLEND|"); swap("r'\\Public\\Materials\\MaterialExpressionCustom.h', ", "r'\\Public\\Materials\\MaterialExpressionCustom.h', r'\\Public\\Materials\\MaterialExpressionTransform.h', ")
    swap("lambda e, o, p: o in outs.get(e.kind[18:], ('',))", "lambda e, o, p: o in (outs.get(e.kind[18:]) or ('', 'return', *[x.d['output_name'] for x in e.d.get('additional_outputs', [])]))")
    swap("k in ('Time', 'PerInstanceRandom', 'TwoSidedSign', 'Constant')", "k in ('Time', 'ScalarParameter')"); swap("if k == 'Custom': return int(e.d['output_type'][-1])", "if k == 'Custom': return next((int(x.d['output_type'][-1]) for x in e.d.get('additional_outputs', []) if x.d['output_name'] == o), int(e.d['output_type'][-1]))\n        if k in ('TextureObject', 'TextureObjectParameter'): return 9")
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
    gen = re.sub(r'_h_\d+_PROLOG', '_h_%d_PROLOG' % next(i for i, x in enumerate(head.splitlines(), 1) if x.startswith('UCLASS')), gen).replace('_h_%s_' % old, '_h_%d_' % line).replace('ScrapHoundVisualComponent', 'TrainingVisualComponent').replace('USceneComponent', 'UActorComponent')
    with tempfile.TemporaryDirectory() as d:
        open(os.path.join(d, 'TrainingVisualComponent.generated.h'), 'w', encoding='utf-8').write(gen); rsp = os.path.join(d, 'check.rsp')
        with open(rsp, 'w', encoding='utf-8') as f: f.write(f'"{CPP}"\n/Zs\n/I"{d}"\n/I"{SOURCE}"\n/FI"{pch}"\n/FI"{os.path.join(dirs, "Definitions.Calyx.h")}"\n' + (f'/Yu"{pch}"\n/Fp"{pch}.pch"\n' if os.path.exists(pch + '.pch') else '') + shared.replace('\n/c\n', '\n') + '\n/nologo\n/TP\n/GR-\n/std:c++20\n/wd5054\n')
        r = subprocess.run([cl, '@' + rsp], cwd=UE + r'\Source', env=env, capture_output=True, text=True, errors='ignore', timeout=100)
    bad = [x for x in (r.stdout + r.stderr).splitlines() if 'error' in x or 'TrainingVisualComponent.cpp(' in x]; assert r.returncode == 0, '\n'.join(bad[:25] or [r.stdout[-1500:]]); return 'no errors' + (', but:\n' + '\n'.join(bad[:10]) if bad else ' or warnings')
if __name__ == '__main__':
    todo = dict(contract=contract, motion=motion, **{'import': importer}, cpp=cpp)
    if len(sys.argv) == 2: print(todo[sys.argv[1]]()); sys.exit()
    with ThreadPoolExecutor(4) as ex: done = {k: ex.submit(subprocess.run, [sys.executable, '-B', os.path.abspath(__file__), k], capture_output=True, text=True) for k in todo}
    for k, f in done.items(): r = f.result(); print(('PASS ' if r.returncode == 0 else 'FAIL ') + k + ': ' + (r.stdout.strip() if r.returncode == 0 else (r.stdout + r.stderr)[-1800:]))
    sys.exit(any(f.result().returncode for f in done.values()))
