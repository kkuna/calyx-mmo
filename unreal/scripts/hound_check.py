"""Offline proof for the Scrap-Hound rig. Needs numpy and the MSVC toolset, never Unreal.
  python scripts/hound_check.py [--write-pivots]
1. Compares the pivot table in ScrapHoundVisualComponent.cpp with the exported manifest (or rewrites it).
2. Compiles the code between RIG BEGIN and RIG END against tiny stand-ins for FVector, FQuat and FTransform.
3. Plays gait, telegraph, swipe, break, stun and death, then measures them on the real vertices.
Writes assets/hound/work/frames.json for hound_sketch.py."""
import json, math, os, re, subprocess, sys, glob
import numpy as np
ROOT = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')); A = os.path.join(ROOT, 'assets', 'hound'); W = os.path.join(A, 'work')
CPP = os.path.join(ROOT, 'Calyx', 'Source', 'Calyx', 'ScrapHoundVisualComponent.cpp')
man = json.load(open(os.path.join(A, 'export', 'hound_parts.json'))); blob = open(os.path.join(A, 'export', 'hound_parts.bin'), 'rb').read()
src = open(CPP, encoding='utf-8').read()
names = [n.strip() for n in re.search(r'enum EPart : int32\s*\{(.*?)NumParts', src, re.S).group(1).replace('\n', ' ').split(',') if n.strip()]
MESH = {'EyeL': 'Eye', 'EyeR': 'Eye', 'SleeveL': 'PistonSleeve', 'SleeveR': 'PistonSleeve', 'RodL': 'PistonRod', 'RodR': 'PistonRod'}


def pivot(n):
    if n == 'EyeL': return man['eyes'][0]
    if n == 'EyeR': return man['eyes'][1]
    if n in ('Spring', 'SpringStub'): return man['springAt']
    return man['parts'][MESH.get(n, n)]['pivot']


table = [(n, MESH.get(n, n), [round(v + 0.0, 2) + 0.0 for v in pivot(n)]) for n in names]
fmt = lambda v: f'{v:.2f}'.replace('-0.00', '0.00')
rows = ''.join('\t\t{ TEXT("%s"), FVector(%s) }, // %s\n' % (m, ', '.join(map(fmt, p)), n) for n, m, p in table)
block = '// PIVOTS BEGIN\n\tstatic const FPartInfo Info[NumParts] = {\n' + rows + '\t};\n\t// PIVOTS END'
if '--write-pivots' in sys.argv:
    src = re.sub(r'// PIVOTS BEGIN.*?// PIVOTS END', lambda _: block, src, flags=re.S); open(CPP, 'w', encoding='utf-8', newline='\n').write(src)
fails = []
def check(ok, text): print(('ok    ' if ok else 'FAIL  ') + text); ok or fails.append(text)
check(block in src, 'pivot table in the component matches the exported meshes')
check(0 < man['triangles'] < 500000, f"{man['triangles']} triangles in {len(man['parts'])} meshes")

STUB = r'''
#define _USE_MATH_DEFINES
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <initializer_list>
typedef int32_t int32; typedef uint32_t uint32; typedef wchar_t TCHAR;
#define TEXT(x) L##x
struct FVector { double X, Y, Z; FVector(double x, double y, double z) : X(x), Y(y), Z(z) {} explicit FVector(double f) : X(f), Y(f), Z(f) {}
 FVector operator+(const FVector& o) const { return {X+o.X,Y+o.Y,Z+o.Z}; } FVector operator-(const FVector& o) const { return {X-o.X,Y-o.Y,Z-o.Z}; } FVector operator*(double s) const { return {X*s,Y*s,Z*s}; }
 double SizeSquared() const { return X*X+Y*Y+Z*Z; } double Size() const { return sqrt(SizeSquared()); } FVector GetSafeNormal() const { double l = Size(); return l > 1e-8 ? *this*(1/l) : FVector(0,0,0); } };
inline FVector operator*(double s, const FVector& v) { return v*s; }
inline FVector Cr(const FVector& a, const FVector& b) { return {a.Y*b.Z-a.Z*b.Y, a.Z*b.X-a.X*b.Z, a.X*b.Y-a.Y*b.X}; }
struct FQuat { double X, Y, Z, W; FQuat(double x, double y, double z, double w) : X(x), Y(y), Z(z), W(w) {} FQuat(const FVector& a, double r) { double s = sin(r/2); X=a.X*s; Y=a.Y*s; Z=a.Z*s; W=cos(r/2); }
 FQuat operator*(const FQuat& q) const { return {W*q.X+X*q.W+Y*q.Z-Z*q.Y, W*q.Y-X*q.Z+Y*q.W+Z*q.X, W*q.Z+X*q.Y-Y*q.X+Z*q.W, W*q.W-X*q.X-Y*q.Y-Z*q.Z}; }
 FVector RotateVector(const FVector& v) const { FVector q(X,Y,Z); FVector t = Cr(q,v)*2; return v + t*W + Cr(q,t); } FQuat Inverse() const { return {-X,-Y,-Z,W}; }
 FQuat GetNormalized() const { double l = sqrt(X*X+Y*Y+Z*Z+W*W); return {X/l,Y/l,Z/l,W/l}; }
 static FQuat FindBetweenNormals(const FVector& a, const FVector& b) { FVector c = Cr(a,b); return FQuat(c.X,c.Y,c.Z,1+a.X*b.X+a.Y*b.Y+a.Z*b.Z).GetNormalized(); } };
struct FTransform { FQuat R; FVector T, S; FTransform() : R(0,0,0,1), T(0,0,0), S(1,1,1) {} FTransform(const FQuat& r, const FVector& t, const FVector& s = FVector(1,1,1)) : R(r), T(t), S(s) {}
 FVector TransformPosition(const FVector& p) const { return R.RotateVector(FVector(p.X*S.X,p.Y*S.Y,p.Z*S.Z)) + T; } FVector InverseTransformPosition(const FVector& p) const { FVector q = R.Inverse().RotateVector(p-T); return {q.X/S.X,q.Y/S.Y,q.Z/S.Z}; }
 const FQuat& GetRotation() const { return R; } const FVector& GetLocation() const { return T; } void SetScale3D(const FVector& s) { S = s; } };
struct FMath { template<class T> static T Clamp(T v, T a, T b) { return v<a?a:v>b?b:v; } template<class T> static T Max(T a, T b) { return a>b?a:b; } template<class T> static T Min(T a, T b) { return a<b?a:b; } template<class T> static T Abs(T a) { return a<0?-a:a; }
 template<class T> static T Lerp(T a, T b, float t) { return a + (b-a)*t; } static float DegreesToRadians(float d) { return d*0.01745329252f; } static float RadiansToDegrees(float d) { return d*57.29577951f; }
 static float Frac(float x) { return x-floorf(x); } static float Exp(float x) { return expf(x); } static float RoundToFloat(float x) { return floorf(x+.5f); } static int32 CeilToInt(float x) { return (int32)ceilf(x); } static float Pow(float a, float b) { return powf(a,b); }
 static float Sin(float x) { return sinf(x); } static float Cos(float x) { return cosf(x); } static float Acos(float x) { return acosf(x); } static float Atan2(float a, float b) { return atan2f(a,b); } static double Atan2(double a, double b) { return atan2(a,b); } static float Sqrt(float x) { return sqrtf(x); } static double Sqrt(double x) { return sqrt(x); } };
'''
MAIN = r'''
static void Frame(const FHoundRig& R, const FTransform& W, const char* Name, float t) {
 printf("{\"s\":\"%s\",\"t\":%.4f,\"w\":[%.4f,%.4f,%.4f,%.6f],\"eye\":[%.3f,%.3f,%.3f,%.3f],\"sw\":[%d,%d,%d,%d],\"sc\":[", Name, t, W.T.X, W.T.Y, W.T.Z, 2*atan2(W.R.Z, W.R.W), R.Eye, R.Alert, R.Scan, R.Heat, R.Legs[0].bSwing, R.Legs[1].bSwing, R.Legs[2].bSwing, R.Legs[3].bSwing);
 FVector c = R.SpringCentre(); printf("%.3f,%.3f,%.3f],\"k\":[", c.X, c.Y, c.Z); bool f = true;
 for (const auto& B : R.Bits) if (B.Life > 0) { printf("%s[%.1f,%.1f,%.1f,%.0f,%.0f,%.0f]", f ? "" : ",", B.P.X, B.P.Y, B.P.Z, B.V.X, B.V.Y, B.V.Z); f = false; }
 printf("],\"p\":[");
 for (int i = 0; i < Hound::NumParts; ++i) { const FTransform& P = R.Pose[i]; printf("%s[%.4f,%.4f,%.4f,%.6f,%.6f,%.6f,%.6f,%.4f,%.4f,%d]", i ? "," : "", P.T.X, P.T.Y, P.T.Z, P.R.X, P.R.Y, P.R.Z, P.R.W, P.S.X, P.S.Y, (int)R.bShow[i]); }
 printf("]}\n"); }
template<class F> static void Play(const char* Name, float Len, F Step, bool bBrokenStart = false) {
 FHoundRig R; FTransform W; float X = 0, Y = 0, A = 0; const float Dt = 1.f/60; R.Update(W, 0, 0, 0, 0, 0, 0, bBrokenStart); Frame(R, W, Name, 0);
 for (int i = 1; i <= (int)(Len*60); ++i) { float t = i*Dt, sp = 0, turn = 0, w = 0, s = 0, st = 0, d = 0; bool b = bBrokenStart; Step(R, i, t, sp, turn, w, s, st, d, b); A += turn*Dt*0.01745329f; X += cosf(A)*sp*Dt; Y += sinf(A)*sp*Dt;
  W = FTransform(FQuat(FVector(0,0,1), A), FVector(X, Y, 0)); R.Update(W, Dt, sp, w, s, st, d, b); Frame(R, W, Name, t); } }
#define ARGS FHoundRig& R, int i, float t, float& sp, float& turn, float& w, float& s, float& st, float& d, bool& b
static float C(float x) { return x < 0 ? 0 : x > 1 ? 1 : x; }
int main() {
 Play("idle", 4, [](ARGS) {});
 Play("walk", 4, [](ARGS) { sp = 110*C(t*2); });
 Play("trot", 4, [](ARGS) { sp = 380*C(t); });
 Play("run", 3, [](ARGS) { sp = 560*C(t); });
 Play("turn", 4, [](ARGS) { sp = t < 2 ? 160.f : 0.f; turn = 90; });
 Play("attack", 2.6f, [](ARGS) { w = t < 1.1f ? C(t/1.1f) : 0; s = t >= 1.1f ? C((t-1.1f)/1.1f) : 0; if (s >= 1) s = 0; });
 Play("broken", 3.6f, [](ARGS) { b = t > .3f; if (i == 19) R.Hit(true); float u = t - 1.2f; w = u > 0 && u < 1 ? u : 0; s = u >= 1 ? C((u-1)/.7f) : 0; if (s >= 1) s = 0; });
 Play("hit", 1.2f, [](ARGS) { if (i == 6) R.Hit(false); if (i == 36) R.Hit(true); });
 Play("stun", 3, [](ARGS) { st = t > .2f && t < 2.2f; });
 Play("death", 2.4f, [](ARGS) { d = C((t-.2f)/1.6f); sp = t < .2f ? 200.f : 0.f; });
}
'''
rig = src[src.index('// RIG BEGIN'):src.index('// RIG END')]
open(os.path.join(W, 'rig.cpp'), 'w').write(STUB + rig + MAIN)
vc = sorted(glob.glob(r'C:\Program Files*\Microsoft Visual Studio\*\*\VC\Auxiliary\Build\vcvars64.bat'))[-1]
open(os.path.join(W, 'rig.bat'), 'w').write(f'@call "{vc}" >nul\n@cl /nologo /std:c++20 /O2 /W4 /wd4244 /wd4305 /wd4100 /wd4189 /wd4505 /EHsc rig.cpp /Fe:rig.exe\n')
r = subprocess.run(['cmd', '/c', os.path.join(W, 'rig.bat')], cwd=W, capture_output=True, text=True); print((r.stdout + r.stderr).strip()[-3000:])
if r.returncode: sys.exit('rig did not compile')
frames = [json.loads(l) for l in subprocess.run([os.path.join(W, 'rig.exe')], capture_output=True, text=True, check=True).stdout.splitlines()]
json.dump(dict(names=names, mesh=[MESH.get(n, n) for n in names], frames=frames), open(os.path.join(W, 'frames.json'), 'w'))

# ---- measure on real vertices
def verts(part):
    v = [np.frombuffer(blob, '<f4', s['vertices'] * 8, s['offset']).reshape(-1, 8)[:, :3] for s in man['parts'][part]['sections']]; v = np.concatenate(v); return np.concatenate([v[::max(1, len(v) // 1500)], v[v.argmin(0)], v[v.argmax(0)]])
V = [verts(MESH.get(n, n)) for n in names]
def rot(q, v): u = np.array(q[:3]); t = 2 * np.cross(u, v); return v + q[3] * t + np.cross(u, t)
def world(f, i): p = f['p'][i]; return rot(p[3:7], V[i] * [p[7], p[8], p[8]]) + p[:3]
I = {n: i for i, n in enumerate(names)}; legs = ['FrontL', 'FrontR', 'RearL', 'RearR']; skip = {I['Spring'], I['SpringStub']}
flat = np.array([v for f in frames for p in f['p'] for v in p]); check(np.isfinite(flat).all(), f'{len(frames)} frames, every transform finite')
rest = frames[0]; pts = np.concatenate([world(rest, i) for i in range(len(names)) if i != I['SpringStub']]); lo, hi = pts.min(0), pts.max(0)
print('      rest box', lo.round(1), hi.round(1)); body = rest['p'][0][:3]
check(290 < hi[0] - lo[0] < 335, f'snout to tail {hi[0] - lo[0]:.0f} cm'); check(135 < hi[2] < 165, f'height {hi[2]:.0f} cm')
check(abs(body[2] - 95) < 6, f'torso centre at {np.round(body, 1)}'); check(np.linalg.norm(np.array(rest['sc']) - [112, 0, 90]) < 8, f'jaw spring centre at {rest["sc"]}')
for s in dict.fromkeys(f['s'] for f in frames):
    F = [f for f in frames if f['s'] == s]; low = min((world(f, i)[:, 2].min(), names[i], f['t']) for f in F[::3] for i in range(len(names)) if i not in skip)
    slide = gap = jump = 0; who = ''
    for a, b in zip(F, F[1:]):
        for k, L in enumerate(legs):
            i = I[L + '_Foot']
            if not a['sw'][k] and not b['sw'][k] and s not in ('death',):
                def sole(f, x):
                    c = rot(f['p'][i][3:7], np.array([x, 0, -25.8])) + f['p'][i][:3]; y = f['w'][3]; return np.array([math.cos(y) * c[0] - math.sin(y) * c[1] + f['w'][0], math.sin(y) * c[0] + math.cos(y) * c[1] + f['w'][1], c[2]])
                slide = max(slide, min(np.linalg.norm(sole(a, x) - sole(b, x)) for x in ((35, -13) if k < 2 else (31, -18))))  # one edge of the sole stays put
        for i in range(len(names)):
            if i in skip: continue
            d = np.linalg.norm(np.array(a['p'][i][:3]) - b['p'][i][:3])
            if d > jump: jump, who = d, f'{names[i]} at {b["t"]:.2f}'
    steps = [sum(1 for a, b in zip(F, F[1:]) if b['sw'][k] and not a['sw'][k]) for k in range(4)]; air = max(sum(f['sw']) for f in F)
    sc = np.array([f['sc'] for f in F])
    print(f'      {s:7s} lowest {low[0]:5.1f} {low[1]} at {low[2]:.2f}s | planted toe slip {slide:.2f} cm/frame | fastest pivot {jump:.1f} cm/frame ({who}) | steps {steps} max feet up {air} | spring x {sc[:, 0].min():.0f}..{sc[:, 0].max():.0f} y {sc[:, 1].min():.0f}..{sc[:, 1].max():.0f} z {sc[:, 2].min():.0f}..{sc[:, 2].max():.0f}')
    check(low[0] > -4, f'{s}: nothing sinks through the floor'); check(slide < 1.2, f'{s}: planted feet hold'); limit = (20 if s == 'attack' else 15) + 2.0 * max(np.linalg.norm(np.subtract(b['w'][:2], a['w'][:2])) for a, b in zip(F, F[1:]))  # a swinging foot outruns the body; the strike whips the head at 10 m/s
    check(jump < limit, f'{s}: no pops (limit {limit:.0f})')
print('ALL CHECKS PASS' if not fails else f'{len(fails)} FAILED: ' + '; '.join(fails)); sys.exit(bool(fails))
