"""Compiles the layout block of EmeraldReach.cpp on its own and writes what it says to assets/reach/layout/.

With --old it only writes the first region's own heights, which valley_ground.py needs before the valley's ground exists.

Plain Python, needs the MSVC the project already builds with. Run after any change to that block, then
rerun reach_build.py if the terrain or creek moved. Nothing here starts Unreal.
"""
import glob, json, os, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
CPP = os.path.join(ROOT, 'Calyx', 'Source', 'Calyx', 'EmeraldReach.cpp')
REAL = CPP  # meadow_layout.py may point CPP at another version. The headers beside it stay these
OUT = os.path.join(ROOT, 'assets', 'reach', 'layout')
VALLEY = os.path.join(ROOT, 'Calyx', 'Content', 'Hunt', 'Valley', 'Valley.ground')

SHIM = r'''
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <algorithm>
#include <vector>
typedef int32_t int32; typedef uint32_t uint32; typedef uint16_t uint16; typedef uint8_t uint8; typedef int8_t int8;
#define TEXT(X) X
#define PI (3.1415926535897932f)
struct FVector2D { double X, Y; constexpr FVector2D(double A = 0, double B = 0) : X(A), Y(B) {}
  FVector2D operator+(const FVector2D& O) const { return {X + O.X, Y + O.Y}; } FVector2D operator-(const FVector2D& O) const { return {X - O.X, Y - O.Y}; }
  FVector2D operator*(double S) const { return {X * S, Y * S}; } double Size() const { return std::sqrt(X * X + Y * Y); } };
struct FVector { double X, Y, Z; constexpr FVector(double A = 0, double B = 0, double C = 0) : X(A), Y(B), Z(C) {} FVector(const FVector2D& P, double C) : X(P.X), Y(P.Y), Z(C) {}
  FVector operator*(double S) const { return {X * S, Y * S, Z * S}; } };
struct FRotator { double Pitch, Yaw, Roll; constexpr FRotator(double P = 0, double Y = 0, double R = 0) : Pitch(P), Yaw(Y), Roll(R) {} };
template <class T> using TArray = std::vector<T>;
struct FMath {
  template <class T> static T Max3(T A, T B, T C) { return Max(A, Max(B, C)); }
  template <class T> static T Clamp(T X, T A, T B) { return X < A ? A : X < B ? X : B; }
  template <class T> static T Min(T A, T B) { return A < B ? A : B; } template <class T> static T Max(T A, T B) { return A > B ? A : B; }
  template <class T> static T Lerp(T A, T B, float T_) { return (T)(A + T_ * (B - A)); } template <class T> static T Square(T A) { return A * A; }
  static double Sqrt(double X) { return std::sqrt(X); }
  static float Sin(float X) { return std::sin(X); } static double Sin(double X) { return std::sin(X); } static float Cos(float X) { return std::cos(X); }
  static double Floor(double X) { return std::floor(X); } static float Abs(float X) { return std::fabs(X); } static double Abs(double X) { return std::fabs(X); }
  static float Atan2(float A, float B) { return std::atan2(A, B); } static float Pow(float A, float B) { return std::pow(A, B); }
  static float DegreesToRadians(float X) { return X * PI / 180.f; } static float RadiansToDegrees(float X) { return X * 180.f / PI; } };
'''
MAIN = r'''
static std::vector<uint8_t> Whole; // the whole valley, in the order valley_ground.py writes it
const Valley::FMap& Valley::Map() {
  static FMap M; const size_t N = (size_t)Cols * Rows;
  if (!M.Z && Whole.size() > 12 + 4 * N) { M.Z = (const uint16*)(Whole.data() + 12); M.Edge = (const int8*)(Whole.data() + 12 + 2 * N); M.Road = Whole.data() + 12 + 3 * N; }
  return M; }
int main(int Args, char** A) {
  if (Args == 2) { // the first region's own heights at the valley's points
    FILE* F = fopen(A[1], "wb"); for (int J = 0; J < Valley::Rows; ++J) for (int I = 0; I < Valley::Cols; ++I) { float H = Reach::Height(FVector2D(Valley::West + I * Valley::Step, Valley::North + J * Valley::Step)); fwrite(&H, 4, 1, F); }
    fclose(F); return 0; }
  if (FILE* F = fopen(A[6], "rb")) { fseek(F, 0, SEEK_END); Whole.resize(ftell(F)); fseek(F, 0, SEEK_SET); fread(Whole.data(), 1, Whole.size(), F); fclose(F); } else { puts("Valley.ground is missing"); return 1; }
  FILE* F = fopen(A[1], "wb"); // placements: kind, location, rotation, scale
  Reach::Layout([F](Reach::EKind K, const FVector& P, const FRotator& R, const FVector& S) { float V[10] = { (float)K, (float)P.X, (float)P.Y, (float)P.Z, (float)R.Pitch, (float)R.Yaw, (float)R.Roll, (float)S.X, (float)S.Y, (float)S.Z }; fwrite(V, 4, 10, F); });
  fclose(F);
  F = fopen(A[2], "wb"); // solid edge pieces
  for (const Reach::FSpot& E : Reach::Edge()) { float V[9] = { (float)E.Kind, (float)E.At.X, (float)E.At.Y, (float)E.At.Z, (float)E.Rot.Yaw, E.Scale, (float)E.Half.X, (float)E.Half.Y, (float)E.Half.Z }; fwrite(V, 4, 9, F); }
  fclose(F);
  std::vector<float> X, Y; // ground axes: even near the play space, then stretching to the west. The valley's 2 m ground begins at all four sides
  float Step = 75, Far = 6000; while (Far + Step * 1.045f < -Valley::PatchWest) { Step *= 1.045f; Far += Step; X.insert(X.begin(), -Far); }
  X.insert(X.begin(), (float)Valley::PatchWest); for (int I = -80; I <= 80; ++I) { X.push_back(I * 75.f); Y.push_back(I * 75.f); }
  F = fopen(A[3], "wb"); float N[2] = { (float)X.size(), (float)Y.size() }; fwrite(N, 4, 2, F); fwrite(X.data(), 4, X.size(), F); fwrite(Y.data(), 4, Y.size(), F);
  for (float V : Y) for (float U : X) { FVector2D P(U, V); float W[3] = { Reach::Shaped(P), Reach::Worn(P), Reach::CreekDistance(P) }; fwrite(W, 4, 3, F); }
  fclose(F);
  F = fopen(A[4], "wb"); // polar heights so the mountains start exactly where the ground ends
  for (int R = 0; R < 12; ++R) for (int T = 0; T < 720; ++T) { float Q = 15500.f + R * 250.f, W = T * PI / 360.f; float H = Reach::Height(FVector2D(std::cos(W) * Q, std::sin(W) * Q)); fwrite(&H, 4, 1, F); }
  fclose(F);
  F = fopen(A[5], "wb"); // water cells
  for (int J = -260; J < 260; ++J) for (int I = -60; I < 260; ++I) { FVector2D P(I * 60.f, J * 60.f); float V[2] = { Valley::InPatch(P) ? Reach::CreekDistance(P) : 1e6f, Reach::Surface(P) }; fwrite(V, 4, 2, F); }
  fclose(F);
  return 0; }
'''

def block():
    s = open(CPP, encoding='utf-8').read()
    with open(os.path.join(os.path.dirname(CPP), 'WestReach.h'), encoding='utf-8') as header:
        west = header.read().split('// >>> west layout')[1].split('// <<< west layout')[0]
    with open(os.path.join(os.path.dirname(CPP), 'SunreachTown.h'), encoding='utf-8') as header:
        west += header.read().split('// >>> town layout')[1].split('// <<< town layout')[0]
    with open(os.path.join(os.path.dirname(CPP), 'CalyxValley.h'), encoding='utf-8') as header:
        west += header.read().split('// >>> valley layout')[1].split('// <<< valley layout')[0]
    with open(os.path.join(os.path.dirname(REAL), 'ReachPlanting.inl'), encoding='utf-8') as rules:
        return west + s.split('// >>> layout')[1].split('// <<< layout')[0].replace('#include "ReachPlanting.inl"', rules.read())

def kinds():
    body = block().split('enum EKind : int32')[1].split('{')[1].split('}')[0]
    return [k.strip() for k in body.replace('\n', ' ').split(',') if k.strip() and 'KindCount' not in k]

def msvc():
    cl = sorted(glob.glob(r'C:\Program Files*\Microsoft Visual Studio\*\*\VC\Tools\MSVC\*\bin\Hostx64\x64\cl.exe'))[-1]
    vc = os.path.abspath(os.path.join(os.path.dirname(cl), *['..'] * 3))
    kit = r'C:\Program Files (x86)\Windows Kits\10'
    ver = sorted(os.listdir(kit + r'\Include'))[-1]
    env = dict(os.environ)
    env['INCLUDE'] = ';'.join([vc + r'\include'] + [rf'{kit}\Include\{ver}\{d}' for d in ('ucrt', 'shared', 'um')])
    env['LIB'] = ';'.join([vc + r'\lib\x64', rf'{kit}\Lib\{ver}\ucrt\x64', rf'{kit}\Lib\{ver}\um\x64'])
    return cl, env

def main():
    os.makedirs(OUT, exist_ok=True)
    src, exe = os.path.join(OUT, 'layout.cpp'), os.path.join(OUT, 'layout.exe')
    with open(src, 'w', encoding='utf-8') as f: f.write(SHIM + block() + MAIN)
    cl, env = msvc()
    r = subprocess.run([cl, '/nologo', '/O2', '/EHsc', '/std:c++20', '/Fe' + exe, '/Fo' + OUT + '\\', src], env=env, capture_output=True, text=True, cwd=OUT)
    if r.returncode: sys.exit(r.stdout + r.stderr)
    files = [os.path.join(OUT, n + '.bin') for n in ('places', 'edge', 'ground', 'ring', 'water')]
    if '--old' in sys.argv: subprocess.run([exe, os.path.join(OUT, 'old.bin')], check=True); return
    subprocess.run([exe] + files + [VALLEY], check=True)
    import array
    a = array.array('f'); a.frombytes(open(files[0], 'rb').read())
    names, count = kinds(), {}
    for i in range(0, len(a), 10): k = names[int(a[i])]; count[k] = count.get(k, 0) + 1
    json.dump(dict(kinds=names, count=count), open(os.path.join(OUT, 'layout.json'), 'w'), indent=1)
    print(json.dumps(count))

if __name__ == '__main__': main()
