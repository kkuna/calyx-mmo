"""Compiles the layout block of EmeraldReach.cpp on its own and writes what it says to assets/reach/layout/.

Plain Python, needs the MSVC the project already builds with. Run after any change to that block, then
rerun reach_build.py if the terrain or creek moved. Nothing here starts Unreal.
"""
import glob, json, os, subprocess, sys
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
CPP = os.path.join(ROOT, 'Calyx', 'Source', 'Calyx', 'EmeraldReach.cpp')
OUT = os.path.join(ROOT, 'assets', 'reach', 'layout')

SHIM = r'''
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <algorithm>
#include <vector>
typedef int32_t int32; typedef uint32_t uint32;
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
int main(int, char** A) {
  FILE* F = fopen(A[1], "wb"); // placements: kind, location, rotation, scale
  Reach::Layout([F](Reach::EKind K, const FVector& P, const FRotator& R, const FVector& S) { float V[10] = { (float)K, (float)P.X, (float)P.Y, (float)P.Z, (float)R.Pitch, (float)R.Yaw, (float)R.Roll, (float)S.X, (float)S.Y, (float)S.Z }; fwrite(V, 4, 10, F); });
  fclose(F);
  F = fopen(A[2], "wb"); // solid edge pieces
  for (const Reach::FSpot& E : Reach::Edge()) { float V[9] = { (float)E.Kind, (float)E.At.X, (float)E.At.Y, (float)E.At.Z, (float)E.Rot.Yaw, E.Scale, (float)E.Half.X, (float)E.Half.Y, (float)E.Half.Z }; fwrite(V, 4, 9, F); }
  fclose(F);
  std::vector<float> C; for (int I = 0; I <= 80; ++I) C.push_back(I * 75.f); // ground axis: even near the play space, then stretching
  float Step = 75; while (C.back() < 17500) { Step *= 1.045f; C.push_back(C.back() + Step); }
  std::vector<float> G; for (size_t I = C.size() - 1; I > 0; --I) G.push_back(-C[I]); G.insert(G.end(), C.begin(), C.end());
  F = fopen(A[3], "wb"); float N = (float)G.size(); fwrite(&N, 4, 1, F); fwrite(G.data(), 4, G.size(), F);
  for (float Y : G) for (float X : G) { FVector2D P(X, Y); float V[3] = { Reach::Height(P), Reach::Worn(P), Reach::CreekDistance(P) }; fwrite(V, 4, 3, F); }
  fclose(F);
  F = fopen(A[4], "wb"); // polar heights so the mountains start exactly where the ground ends
  for (int R = 0; R < 12; ++R) for (int T = 0; T < 720; ++T) { float Q = 15500.f + R * 250.f, W = T * PI / 360.f; float H = Reach::Height(FVector2D(std::cos(W) * Q, std::sin(W) * Q)); fwrite(&H, 4, 1, F); }
  fclose(F);
  F = fopen(A[5], "wb"); // water cells
  for (int J = -260; J < 260; ++J) for (int I = -60; I < 260; ++I) { FVector2D P(I * 60.f, J * 60.f); float V[2] = { Reach::CreekDistance(P), Reach::Height(P) }; fwrite(V, 4, 2, F); }
  fclose(F);
  return 0; }
'''

def block():
    s = open(CPP, encoding='utf-8').read()
    with open(os.path.join(os.path.dirname(CPP), 'WestReach.h'), encoding='utf-8') as header:
        west = header.read().split('// >>> west layout')[1].split('// <<< west layout')[0]
    with open(os.path.join(os.path.dirname(CPP), 'SunreachTown.h'), encoding='utf-8') as header:
        west += header.read().split('// >>> town layout')[1].split('// <<< town layout')[0]
    return west + s.split('// >>> layout')[1].split('// <<< layout')[0]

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
    subprocess.run([exe] + files, check=True)
    import array
    a = array.array('f'); a.frombytes(open(files[0], 'rb').read())
    names, count = kinds(), {}
    for i in range(0, len(a), 10): k = names[int(a[i])]; count[k] = count.get(k, 0) + 1
    json.dump(dict(kinds=names, count=count), open(os.path.join(OUT, 'layout.json'), 'w'), indent=1)
    print(json.dumps(count))

if __name__ == '__main__': main()
